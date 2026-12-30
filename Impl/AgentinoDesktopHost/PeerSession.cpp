#include "PeerSession.h"

#include "Clock.h"
#include "Log.h"

#include <algorithm>
#include <random>
#include <sstream>

namespace desktophost
{

namespace
{

constexpr int H264PayloadType = 102;
constexpr int PlayoutDelayExtensionId = 1;
constexpr int AbsCaptureTimeExtensionId = 2;
constexpr int AbsSendTimeExtensionId = 3;

template <class T>
std::string ToString(const T& value)
{
	std::ostringstream stream;
	stream << value;
	return stream.str();
}

/// "host", "srflx", "prflx" or "relay"; "name" when the address is a host name (browsers hide
/// their local addresses behind mDNS names "<uuid>.local"), "tcp" when not UDP.
std::string DescribeCandidate(const rtc::Candidate& candidate)
{
	std::string kind;
	switch (candidate.type()){
	case rtc::Candidate::Type::Host:
		kind = "host";
		break;
	case rtc::Candidate::Type::ServerReflexive:
		kind = "srflx";
		break;
	case rtc::Candidate::Type::PeerReflexive:
		kind = "prflx";
		break;
	case rtc::Candidate::Type::Relayed:
		kind = "relay";
		break;
	default:
		kind = "unknown";
		break;
	}
	if (!candidate.isResolved()){
		kind += " name";
	}
	if (candidate.transportType() != rtc::Candidate::TransportType::Udp){
		kind += " tcp";
	}
	return kind;
}

std::string JoinKinds(const std::vector<std::string>& kinds)
{
	if (kinds.empty()){
		return "none";
	}
	std::string text;
	for (const std::string& kind : kinds){
		text += text.empty() ? kind : ", " + kind;
	}
	return text;
}

/// Shorter waits are a viewer that went away at once, not a connection that cannot be made.
constexpr double NoConnectionHintAfterMs = 5000;

uint32_t RandomSsrc()
{
	std::random_device device;
	return device() | 1u;
}

bool IsRtp(const rtc::Message& message)
{
	if (message.type != rtc::Message::Binary || message.size() < 12){
		return false;
	}
	const auto first = std::to_integer<uint8_t>(message[0]);
	const auto second = std::to_integer<uint8_t>(message[1]);
	return (first >> 6) == 2 && !(second >= 200 && second <= 206); // not RTCP
}

/**
	Adds the abs-send-time RTP header extension (6.18 fixed point seconds) to every RTP packet.
	Chrome's receive-side estimator (the one that sends REMB) measures queueing delay with it;
	libdatachannel doesn't write it. Placed right before the pacer/link: the stamp is the time
	the packet leaves the sender's chain. A copy is stamped, so NACK retransmissions of the
	stored packet go without a stale stamp.
*/
class AbsSendTimeStamper final: public rtc::MediaHandler
{
public:
	explicit AbsSendTimeStamper(int extensionId): m_extensionId(extensionId) {}

	void outgoing(rtc::message_vector& messages, const rtc::message_callback&) override
	{
		for (rtc::message_ptr& message : messages){
			if (message && IsRtp(*message)){
				message = Stamp(*message);
			}
		}
	}

private:
	rtc::message_ptr Stamp(const rtc::Message& packet) const
	{
		std::vector<std::byte> data(packet.begin(), packet.end());
		auto byteAt = [&data](size_t i) { return std::to_integer<uint8_t>(data[i]); };
		auto setByte = [&data](size_t i, unsigned value) { data[i] = static_cast<std::byte>(value & 0xFF); };

		const size_t headerEnd = 12 + static_cast<size_t>(byteAt(0) & 0x0F) * 4;
		const auto value = static_cast<uint32_t>(static_cast<uint64_t>(clock::WallNowMs() / 1000.0 * (1 << 18)) & 0xFFFFFF);
		const std::byte element[4] = {
			static_cast<std::byte>((m_extensionId << 4) | 2), // one-byte header: id, length - 1
			static_cast<std::byte>(value >> 16),
			static_cast<std::byte>(value >> 8),
			static_cast<std::byte>(value),
		};

		if ((byteAt(0) & 0x10) != 0){
			if (data.size() < headerEnd + 4){
				return std::make_shared<rtc::Message>(packet);
			}
			const unsigned profile = (byteAt(headerEnd) << 8) | byteAt(headerEnd + 1);
			unsigned words = (byteAt(headerEnd + 2) << 8) | byteAt(headerEnd + 3);
			const size_t insertAt = headerEnd + 4 + words * 4;
			if (profile != 0xBEDE || data.size() < insertAt){
				return std::make_shared<rtc::Message>(packet); // two-byte form: not used with our ids
			}
			data.insert(data.begin() + static_cast<std::ptrdiff_t>(insertAt), std::begin(element), std::end(element));
			++words;
			setByte(headerEnd + 2, words >> 8);
			setByte(headerEnd + 3, words);
		}
		else{
			setByte(0, byteAt(0) | 0x10);
			const std::byte block[4] = {std::byte{0xBE}, std::byte{0xDE}, std::byte{0x00}, std::byte{0x01}};
			data.insert(data.begin() + static_cast<std::ptrdiff_t>(headerEnd), std::begin(element), std::end(element));
			data.insert(data.begin() + static_cast<std::ptrdiff_t>(headerEnd), std::begin(block), std::end(block));
		}

		return rtc::make_message(data.begin(), data.end(), packet.type, packet.stream, packet.reliability);
	}

	const int m_extensionId;
};

/// Test only: drops outgoing RTP packets at random (RTCP passes).
class LossEmulator final: public rtc::MediaHandler
{
public:
	explicit LossEmulator(double percent): m_probability(percent / 100.0) {}

	void outgoing(rtc::message_vector& messages, const rtc::message_callback&) override
	{
		std::lock_guard lock(m_mutex);
		std::erase_if(messages, [this](const rtc::message_ptr& message) {
			if (!message || message->size() < 2){
				return false;
			}
			const auto packetType = std::to_integer<uint8_t>((*message)[1]);
			if (packetType >= 200 && packetType <= 206){
				return false; // RTCP
			}
			return m_distribution(m_random) < m_probability;
		});
	}

private:
	std::mutex m_mutex;
	std::mt19937 m_random{std::random_device{}()};
	std::uniform_real_distribution<double> m_distribution{0.0, 1.0};
	const double m_probability;
};

} // namespace

PeerSession::PeerSession(int id, SignalSender sendSignal, const Options& options, std::vector<IceServer> iceServers, Host& host)
	:m_id(id),
	m_options(options),
	m_iceServers(std::move(iceServers)),
	m_host(host),
	m_sendSignal(std::move(sendSignal))
{
}

bool PeerSession::IsValidIceServer(const IceServer& server, std::string& error)
{
	try {
		const rtc::IceServer parsed(server.url);
		if (parsed.type == rtc::IceServer::Type::Turn && (server.username.empty() || server.credential.empty())){
			error = "a TURN server without credentials";
			return false;
		}
	}
	catch (const std::exception& exception){
		error = exception.what();
		return false;
	}

	return true;
}

PeerSession::~PeerSession()
{
	Close();
}

void PeerSession::Start()
{
	// The form of RTCIceServer of the browser
	nlohmann::json iceServers = nlohmann::json::array();
	for (const IceServer& server : m_iceServers){
		nlohmann::json item = {{"urls", server.url}};
		if (!server.username.empty()){
			item["username"] = server.username;
			item["credential"] = server.credential;
		}
		iceServers.push_back(std::move(item));
	}
	m_startTicks = clock::TicksNow();
	SendSignaling({{"type", "welcome"}, {"session", m_id}, {"viewOnly", m_options.viewOnly}, {"iceServers", std::move(iceServers)}});
	CreatePeerConnection();
}

void PeerSession::Close()
{
	std::shared_ptr<rtc::PeerConnection> peerConnection;
	{
		std::lock_guard lock(m_mutex);
		peerConnection = m_peerConnection;
	}
	if (peerConnection && !m_everConnected){
		LogNoConnection("closed while connecting");
	}
	try{
		if (peerConnection){
			peerConnection->close();
		}
	}
	catch (const std::exception& exception){
		Log("Viewer {}: close: {}", m_id, exception.what());
	}
}

void PeerSession::NotifyClosed()
{
	if (!m_closedNotified.exchange(true)){
		m_host.OnSessionClosed(m_id);
	}
}

void PeerSession::NoteCandidate(bool remote, const rtc::Candidate& candidate)
{
	std::lock_guard lock(m_mutex);
	(remote ? m_remoteCandidates : m_localCandidates).push_back(DescribeCandidate(candidate));
}

void PeerSession::LogNoConnection(const char* reason)
{
	if (m_noConnectionLogged.exchange(true)){
		return;
	}

	const int64_t startTicks = m_startTicks;
	const double waitedMs = startTicks != 0 ? clock::TicksToMs(clock::TicksNow() - startTicks) : 0.0;
	if (waitedMs < NoConnectionHintAfterMs){
		Log("Viewer {}: {} after {:.1f} s", m_id, reason, waitedMs / 1000.0);
		return;
	}

	std::string local;
	std::string remote;
	{
		std::lock_guard lock(m_mutex);
		local = JoinKinds(m_localCandidates);
		remote = JoinKinds(m_remoteCandidates);
	}
	Log("Viewer {}: no connection, {} after {:.0f} s; candidates of the viewer: {}; of this computer: {}",
				m_id, reason, waitedMs / 1000.0, remote, local);
	Log("Viewer {}: the checks of the viewer did not reach this computer or the answers did not reach the viewer."
				" Check that the firewall lets AgentinoDesktopHost receive UDP; a viewer in another network needs a TURN server", m_id);
}

void PeerSession::SendSignaling(const nlohmann::json& message)
{
	if (m_sendSignal){
		m_sendSignal(message);
	}
}

void PeerSession::OnSignal(const nlohmann::json& message)
{
	if (!message.is_object()){
		return;
	}
	const std::string type = message.value("type", "");

	std::shared_ptr<rtc::PeerConnection> peerConnection;
	{
		std::lock_guard lock(m_mutex);
		peerConnection = m_peerConnection;
	}
	if (!peerConnection){
		return;
	}

	try{
		if (type == "answer"){
			peerConnection->setRemoteDescription(rtc::Description(message.value("sdp", ""), "answer"));
		}
		else if (type == "candidate"){
			const std::string text = message.value("candidate", "");
			if (!text.empty()){
				rtc::Candidate candidate(text, message.value("mid", ""));
				// A name that cannot be resolved is dropped by libdatachannel without a word:
				// the line shows what the viewer offered.
				Log("Viewer {}: candidate of the viewer: {}", m_id, std::string(candidate));
				NoteCandidate(true, candidate);
				peerConnection->addRemoteCandidate(std::move(candidate));
			}
		}
	}
	catch (const std::exception& exception){
		Log("Viewer {}: signaling '{}' failed: {}", m_id, type, exception.what());
	}
}

void PeerSession::CreatePeerConnection()
{
	std::weak_ptr<PeerSession> weak = weak_from_this();
	const int id = m_id;

	rtc::Configuration configuration;
	for (const IceServer& server : m_iceServers){
		// Checked by IsValidIceServer before; the credentials may hold any character, so they
		// are set apart from the URL
		rtc::IceServer iceServer(server.url);
		if (iceServer.type == rtc::IceServer::Type::Turn){
			iceServer.username = server.username;
			iceServer.password = server.credential;
		}
		configuration.iceServers.push_back(std::move(iceServer));
	}
	configuration.disableAutoNegotiation = true;

	auto peerConnection = std::make_shared<rtc::PeerConnection>(configuration);

	peerConnection->onLocalDescription([weak](rtc::Description description) {
		if (auto self = weak.lock()){
			self->SendSignaling({{"type", description.typeString()}, {"sdp", std::string(description)}});
		}
	});
	peerConnection->onLocalCandidate([weak](rtc::Candidate candidate) {
		if (auto self = weak.lock()){
			self->NoteCandidate(false, candidate);
			self->SendSignaling({{"type", "candidate"}, {"candidate", std::string(candidate)}, {"mid", candidate.mid()}});
		}
	});
	peerConnection->onStateChange([weak, id](rtc::PeerConnection::State state) {
		Log("Viewer {}: peer connection {}", id, ToString(state));
		auto self = weak.lock();
		if (!self){
			return;
		}
		if (state == rtc::PeerConnection::State::Failed && !self->m_everConnected){
			self->LogNoConnection("ICE failed");
		}
		if (state == rtc::PeerConnection::State::Connected){
			self->m_everConnected = true;
			std::shared_ptr<rtc::PeerConnection> connection;
			{
				std::lock_guard lock(self->m_mutex);
				connection = self->m_peerConnection;
			}
			rtc::Candidate local;
			rtc::Candidate remote;
			if (connection && connection->getSelectedCandidatePair(&local, &remote)){
				Log("Viewer {}: route {} <-> {}", id, std::string(local), std::string(remote));
			}
		}
		self->m_host.OnSessionConnectionChanged(id, state == rtc::PeerConnection::State::Connected);
		if (state == rtc::PeerConnection::State::Failed || state == rtc::PeerConnection::State::Closed){
			self->NotifyClosed();
		}
	});

	// Video: send-only H.264. Level 5.2 so that 1080p60 and larger are within the signaled level.
	const uint32_t ssrc = RandomSsrc();
	const std::string cname = "desktop";
	rtc::Description::Video video("video", rtc::Description::Direction::SendOnly);
	video.addH264Codec(H264PayloadType, "profile-level-id=42e034;packetization-mode=1;level-asymmetry-allowed=1");
	video.addSSRC(ssrc, cname, "desktop", "video");
	video.addExtMap(rtc::Description::Entry::ExtMap(PlayoutDelayExtensionId, "http://www.webrtc.org/experiments/rtp-hdrext/playout-delay"));
	video.addExtMap(rtc::Description::Entry::ExtMap(AbsCaptureTimeExtensionId, "http://www.webrtc.org/experiments/rtp-hdrext/abs-capture-time"));
	if (m_options.absSendTime){
		video.addExtMap(rtc::Description::Entry::ExtMap(AbsSendTimeExtensionId, "http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time"));
	}

	auto rtpConfig = std::make_shared<rtc::RtpPacketizationConfig>(ssrc, cname, static_cast<uint8_t>(H264PayloadType), rtc::H264RtpPacketizer::ClockRate);
	rtpConfig->playoutDelayId = PlayoutDelayExtensionId;
	rtpConfig->playoutDelayMin = 0;
	rtpConfig->playoutDelayMax = static_cast<uint16_t>(m_options.playoutDelayMaxMs / 10); // 10 ms units
	rtpConfig->absCaptureTimeId = AbsCaptureTimeExtensionId;

	auto packetizer = std::make_shared<rtc::H264RtpPacketizer>(rtc::NalUnit::Separator::StartSequence, rtpConfig, 1200);
	packetizer->addToChain(std::make_shared<rtc::RtcpSrReporter>(rtpConfig));
	packetizer->addToChain(std::make_shared<rtc::RtcpNackResponder>(1024));
	packetizer->addToChain(std::make_shared<rtc::PliHandler>([weak, id]() {
		if (auto self = weak.lock()){
			self->m_host.OnKeyFrameRequest(id, "PLI");
		}
	}));
	packetizer->addToChain(std::make_shared<rtc::RembHandler>([weak, id](unsigned int bitrate) {
		if (auto self = weak.lock()){
			self->m_remb = bitrate;
			self->m_host.OnRemb(id, bitrate);
		}
	}));
	// A pacer sends through the transport itself: handlers after it in the chain are
	// never called. So the emulators come first and only one pacer is the last one.
	if (m_options.absSendTime){
		packetizer->addToChain(std::make_shared<AbsSendTimeStamper>(AbsSendTimeExtensionId));
	}
	if (m_options.emulateLossPercent > 0){
		packetizer->addToChain(std::make_shared<LossEmulator>(m_options.emulateLossPercent));
	}
	// The pacer reports frames through the fast channel, created below. It holds the channel
	// weakly and not the session: the session owns the track, the track owns the pacer.
	auto fastChannel = std::make_shared<std::weak_ptr<rtc::DataChannel>>();
	std::shared_ptr<FramePacer> pacing;
	if (m_options.emulateLinkKbps > 0){
		// A router queue: link rate + 150 ms of buffer, new packets are dropped when it is full.
		// It also paces, so the regular pacing is not used then.
		const double linkBps = m_options.emulateLinkKbps * 1000.0;
		// The queue of PacingHandler counts packets, a router counts bytes: frames are often
		// split into many small slices, so size it for small packets.
		const auto queuePackets = std::max<size_t>(100, static_cast<size_t>(linkBps * 0.15 / 8 / 200));
		auto link = std::make_shared<rtc::PacingHandler>(linkBps, std::chrono::milliseconds(2), queuePackets);
		link->onOverflow([id, drops = std::make_shared<std::atomic<int>>(0)]() {
			if ((*drops)++ % 100 == 0){
				Log("Viewer {}: emulated link queue overflow ({} drops)", id, drops->load());
			}
		});
		packetizer->addToChain(link);
	}
	else if (m_options.pacing){
		pacing = std::make_shared<FramePacer>(m_options.startBitrate * m_options.pacingFactor, [fastChannel](uint32_t rtpTimestamp, double delayMs) {
			// "fp": the frame's last packet left our pacer after delayMs. The viewer subtracts it
			// from its queueing delay signal.
			const std::shared_ptr<rtc::DataChannel> channel = fastChannel->lock();
			try{
				if (channel && channel->isOpen()){
					channel->send(std::format(R"({{"t":"fp","r":{},"p":{:.2f}}})", rtpTimestamp, delayMs));
				}
			}
			catch (const std::exception&){
			}
		});
		packetizer->addToChain(pacing);
	}

	auto track = peerConnection->addTrack(video);
	track->setMediaHandler(packetizer);
	track->onOpen([weak, id]() {
		if (auto self = weak.lock()){
			Log("Viewer {}: video track open", id);
			self->m_waitingKeyFrame = true;
			self->m_host.OnSessionTrackOpen(id);
		}
	});

	auto handleChannelMessage = [weak, id](rtc::message_variant data) {
		auto self = weak.lock();
		const auto* text = std::get_if<std::string>(&data);
		if (!self || text == nullptr){
			return;
		}
		const nlohmann::json message = nlohmann::json::parse(*text, nullptr, false);
		if (message.is_discarded() || !message.is_object()){
			return;
		}
		// A field of an unexpected type throws; the message is dropped, the session goes on.
		try{
			if (message.value("t", "") == "ping"){
				self->SendControl(nlohmann::json{{"t", "pong"}, {"c", message.value("c", 0.0)}, {"h", clock::WallNowMs()}}.dump());
				return;
			}
			self->m_host.OnViewerMessage(id, message);
		}
		catch (const nlohmann::json::exception& exception){
			Log("Viewer {}: malformed message ignored: {}", id, exception.what());
		}
	};

	auto control = peerConnection->createDataChannel("control");
	control->onOpen([weak, id]() {
		if (auto self = weak.lock()){
			self->m_host.OnSessionControlOpen(id);
		}
	});
	control->onMessage(handleChannelMessage);

	rtc::DataChannelInit fastInit;
	fastInit.reliability.unordered = true;
	fastInit.reliability.maxRetransmits = 0;
	auto fast = peerConnection->createDataChannel("fast", fastInit);
	fast->onMessage(handleChannelMessage);
	*fastChannel = fast; // before the offer: no frame can reach the pacer earlier

	{
		std::lock_guard lock(m_mutex);
		m_peerConnection = peerConnection;
		m_track = track;
		m_control = control;
		m_fast = fast;
		m_pacing = pacing;
	}

	peerConnection->setLocalDescription(rtc::Description::Type::Offer);
}

void PeerSession::SendFrame(const EncodedFrame& frame, uint32_t rtpTimestamp, uint64_t captureNtp)
{
	std::shared_ptr<rtc::Track> track;
	{
		std::lock_guard lock(m_mutex);
		track = m_track;
	}
	if (!track || !track->isOpen()){
		return;
	}
	if (m_waitingKeyFrame){
		if (!frame.keyFrame){
			return;
		}
		m_waitingKeyFrame = false;
	}

	rtc::FrameInfo info(rtpTimestamp);
	info.isKeyFrame = frame.keyFrame;
	info.absCaptureTimeNtp = captureNtp;
	try{
		track->sendFrame(frame.data.data(), frame.data.size(), info);
	}
	catch (const std::exception& exception){
		Log("Viewer {}: sendFrame failed: {}", m_id, exception.what());
	}
}

void PeerSession::SendControl(const std::string& message)
{
	std::shared_ptr<rtc::DataChannel> channel;
	{
		std::lock_guard lock(m_mutex);
		channel = m_control;
	}
	try{
		if (channel && channel->isOpen()){
			channel->send(message);
		}
	}
	catch (const std::exception&){
	}
}

void PeerSession::SendFast(const std::string& message)
{
	std::shared_ptr<rtc::DataChannel> channel;
	{
		std::lock_guard lock(m_mutex);
		channel = m_fast;
	}
	try{
		if (channel && channel->isOpen()){
			channel->send(message);
		}
	}
	catch (const std::exception&){
	}
}

void PeerSession::SetPacingBitrate(double bitsPerSecond)
{
	std::shared_ptr<FramePacer> pacing;
	{
		std::lock_guard lock(m_mutex);
		pacing = m_pacing;
	}
	if (pacing){
		pacing->SetBitrate(bitsPerSecond);
	}
}

} // namespace desktophost
