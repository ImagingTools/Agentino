#include "SessionHub.h"

#include "BitrateControl.h"

#include "Clock.h"
#include "Log.h"

#include <algorithm>
#include <cmath>

namespace desktophost
{

namespace
{

std::string Base64(const std::vector<uint8_t>& data)
{
	static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string result;
	result.reserve((data.size() + 2) / 3 * 4);
	size_t i = 0;
	for (; i + 2 < data.size(); i += 3){
		const uint32_t value = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
		result += alphabet[(value >> 18) & 63];
		result += alphabet[(value >> 12) & 63];
		result += alphabet[(value >> 6) & 63];
		result += alphabet[value & 63];
	}
	if (i + 1 == data.size()){
		const uint32_t value = data[i] << 16;
		result += alphabet[(value >> 18) & 63];
		result += alphabet[(value >> 12) & 63];
		result += "==";
	}
	else if (i + 2 == data.size()){
		const uint32_t value = (data[i] << 16) | (data[i + 1] << 8);
		result += alphabet[(value >> 18) & 63];
		result += alphabet[(value >> 12) & 63];
		result += alphabet[(value >> 6) & 63];
		result += '=';
	}
	return result;
}

double Round(double value, double precision)
{
	return std::round(value / precision) * precision;
}

} // namespace

SessionHub::SessionHub(const Options& options, InputInjector& input)
	:m_options(options),
	m_input(input),
	m_targetBitrate(options.startBitrate)
{
	SetIceServers(options.iceServers);
	// The clipboard may hold passwords: it goes only to an operator who may control the computer.
	if (options.clipboard && !options.viewOnly){
		m_clipboard = platform::CreateClipboard([this](const std::string& text) { OnRemoteClipboardText(text); }, options.dryInput);
	}
}

void SessionHub::SetIceServers(const std::vector<IceServer>& servers)
{
	std::vector<IceServer> valid;
	std::string urls;
	for (const IceServer& server : servers){
		std::string error;
		if (PeerSession::IsValidIceServer(server, error)){
			valid.push_back(server);
			// The URLs hold no credentials, they come apart
			urls += (urls.empty() ? "" : ", ") + server.url;
		}
		else{
			Log("ICE server '{}' left out: {}", server.url, error);
		}
	}
	if (!servers.empty()){
		Log("ICE servers: {}", urls.empty() ? std::string("none") : urls);
	}

	std::lock_guard lock(m_mutex);
	m_iceServers = std::move(valid);
}

SessionHub::~SessionHub()
{
	Stop();
}

void SessionHub::SetSignalSender(PeerSession::SignalSender sender)
{
	m_signalSender = std::move(sender);
}

void SessionHub::SetConnectionListener(ConnectionListener listener)
{
	m_connectionListener = std::move(listener);
}

void SessionHub::OnViewerSignal(const nlohmann::json& message)
{
	if (!message.is_object()){
		return;
	}
	const std::string type = message.value("type", "");
	if (type == "hello"){
		std::shared_ptr<PeerSession> previous;
		std::shared_ptr<PeerSession> session;
		{
			std::lock_guard lock(m_mutex);
			const auto it = m_sessions.find(m_currentSessionId);
			if (it != m_sessions.end()){
				previous = it->second;
			}
			const int id = m_nextSessionId++;
			session = std::make_shared<PeerSession>(id, m_signalSender, m_options, m_iceServers, *this);
			m_sessions[id] = session;
			m_currentSessionId = id;
		}
		if (previous){
			Log("Viewer {}: replaced by a new connection", previous->Id());
			previous->Close();
			OnSessionClosed(previous->Id());
		}
		Log("Viewer {}: signaling started", session->Id());
		session->Start();
		return;
	}

	std::shared_ptr<PeerSession> session;
	{
		std::lock_guard lock(m_mutex);
		const auto it = m_sessions.find(m_currentSessionId);
		if (it != m_sessions.end()){
			session = it->second;
		}
	}
	if (session){
		session->OnSignal(message);
	}
	else{
		Log("Signal '{}' without a session: ignored", type);
	}
}

void SessionHub::Stop()
{
	if (m_clipboard){
		m_clipboard->Stop();
	}
	for (const auto& session : Snapshot()){
		session->Close();
	}
	std::lock_guard lock(m_mutex);
	m_sessions.clear();
	m_closedSessions.clear();
	m_currentSessionId = 0;
}

void SessionHub::AttachPipeline(CaptureEncodePipeline* pipeline)
{
	m_pipeline = pipeline;
}

void SessionHub::CollectClosedSessions()
{
	std::vector<std::shared_ptr<PeerSession>> closed;
	{
		std::lock_guard lock(m_mutex);
		closed.swap(m_closedSessions);
	}
	closed.clear(); // destroys the sessions outside of the lock and of any session callback
}

void SessionHub::OnRemoteClipboardText(const std::string& text)
{
	const std::string message = nlohmann::json{{"t", "clip"}, {"text", text}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
	const std::vector<std::shared_ptr<PeerSession>> sessions = Snapshot();
	Log("Clipboard: {} characters to {} viewer(s)", text.size(), sessions.size());
	for (const auto& session : sessions){
		session->SendControl(message);
	}
}

std::vector<std::shared_ptr<PeerSession>> SessionHub::Snapshot()
{
	std::lock_guard lock(m_mutex);
	std::vector<std::shared_ptr<PeerSession>> result;
	result.reserve(m_sessions.size());
	for (const auto& [id, session] : m_sessions){
		result.push_back(session);
	}
	return result;
}

std::shared_ptr<PeerSession> SessionHub::Find(int sessionId)
{
	std::lock_guard lock(m_mutex);
	const auto it = m_sessions.find(sessionId);
	return it != m_sessions.end() ? it->second : nullptr;
}

void SessionHub::OnVideoFormat(const VideoFormat& format)
{
	nlohmann::json monitors = nlohmann::json::array();
	for (const OutputDescription& output : format.monitors){
		const Rect& rect = output.desktopRect;
		monitors.push_back({
					{"name", output.deviceName},
					{"x", rect.left},
					{"y", rect.top},
					{"w", rect.Width()},
					{"h", rect.Height()},
					{"primary", output.primary},
		});
	}

	const std::string message = nlohmann::json{
		{"t", "format"},
		{"w", format.width},
		{"h", format.height},
		{"cw", format.captureWidth},
		{"ch", format.captureHeight},
		{"capture", format.capture},
		{"encoder", format.encoder},
		{"hw", format.hardware},
		{"viewOnly", m_options.viewOnly},
		{"monitor", format.monitor},
		{"monitors", monitors},
	}.dump();

	{
		std::lock_guard lock(m_mutex);
		m_formatMessage = message;
		m_captureWidth = std::max(1, format.captureWidth);
		m_captureHeight = std::max(1, format.captureHeight);
	}
	m_input.SetTargetRect(format.desktopRect);

	for (const auto& session : Snapshot()){
		session->SendControl(message);
	}
}

void SessionHub::OnEncodedFrame(EncodedFrame&& frame)
{
	const std::vector<std::shared_ptr<PeerSession>> sessions = Snapshot();
	if (sessions.empty()){
		return;
	}

	const double captureWallMs = clock::WallMsFromTicks(frame.captureTicks);
	const auto rtpTimestamp = static_cast<uint32_t>(static_cast<uint64_t>(captureWallMs * 90.0) & 0xFFFFFFFFULL);
	const uint64_t captureNtp = clock::NtpFromWallMs(captureWallMs);

	for (const auto& session : sessions){
		session->SendFrame(frame, rtpTimestamp, captureNtp);
	}

	// Per-frame timing for the viewer's glass-to-glass measurement.
	const std::string timing = nlohmann::json{
		{"t", "f"},
		{"r", rtpTimestamp},
		{"c", captureWallMs},
		{"e", Round(frame.encodeMs, 0.01)},
		{"h", Round(clock::WallNowMs() - captureWallMs, 0.01)},
		{"k", frame.keyFrame},
		{"s", frame.data.size()},
	}.dump();
	for (const auto& session : sessions){
		session->SendFast(timing);
	}
}

void SessionHub::OnCursor(const CursorUpdate& cursor)
{
	int captureWidth = 1;
	int captureHeight = 1;
	{
		std::lock_guard lock(m_mutex);
		captureWidth = m_captureWidth;
		captureHeight = m_captureHeight;
	}

	std::string shapeMessage;
	if (cursor.shapeChanged && cursor.width <= 256 && cursor.height <= 256){
		shapeMessage = nlohmann::json{
			{"t", "cursor"},
			{"w", cursor.width},
			{"h", cursor.height},
			{"hx", cursor.hotX},
			{"hy", cursor.hotY},
			{"cw", captureWidth},
			{"d", Base64(cursor.rgba)},
		}.dump();
		std::lock_guard lock(m_mutex);
		m_cursorShapeMessage = shapeMessage;
	}

	std::string positionMessage;
	if (cursor.positionChanged){
		positionMessage = nlohmann::json{
			{"t", "cp"},
			{"x", Round(static_cast<double>(cursor.x) / captureWidth, 0.00001)},
			{"y", Round(static_cast<double>(cursor.y) / captureHeight, 0.00001)},
			{"v", cursor.visible},
		}.dump();
	}

	for (const auto& session : Snapshot()){
		if (!shapeMessage.empty()){
			session->SendControl(shapeMessage);
		}
		if (!positionMessage.empty()){
			session->SendFast(positionMessage);
		}
	}
}

void SessionHub::OnPipelineStats(const PipelineStats& stats)
{
	const std::vector<std::shared_ptr<PeerSession>> sessions = Snapshot();

	m_sendBps = stats.kbps * 1000.0;
	EvaluateBitrate(true);

	for (const auto& session : sessions){
		session->SendControl(nlohmann::json{
			{"t", "stats"},
			{"capFps", Round(stats.captureFps, 0.1)},
			{"encFps", Round(stats.encodedFps, 0.1)},
			{"kbps", Round(stats.kbps, 1)},
			{"encMs", Round(stats.encodeMsAvg, 0.01)},
			{"encMaxMs", Round(stats.encodeMsMax, 0.01)},
			{"keyFrames", stats.keyFrames},
			{"refined", stats.refinedFrames},
			{"keepAlive", stats.keepAliveFrames},
			{"target", stats.targetBitrate},
			{"remb", session->Remb()},
		}.dump());
	}

	m_refinedFramesLogged += stats.refinedFrames;
	m_keepAliveFramesLogged += stats.keepAliveFrames;
	if (!sessions.empty() && ++m_statsCounter % 5 == 0){
		Log("stats: capture {:.0f} fps, encode {:.0f} fps, {:.0f} kbps (target {}), encode {:.1f}/{:.1f} ms avg/max, refined {}, keep-alive {} in 5 s, viewers {}",
					stats.captureFps,
					stats.encodedFps,
					stats.kbps,
					stats.targetBitrate / 1000,
					stats.encodeMsAvg,
					stats.encodeMsMax,
					m_refinedFramesLogged,
					m_keepAliveFramesLogged,
					sessions.size());
		m_refinedFramesLogged = 0;
		m_keepAliveFramesLogged = 0;
	}
}

void SessionHub::OnSessionTrackOpen(int sessionId)
{
	m_lastKeyFrameTicks = 0; // a new viewer always gets a key frame at once
	OnKeyFrameRequest(sessionId, "new viewer");
}

void SessionHub::OnSessionControlOpen(int sessionId)
{
	// Not before: until a viewer is connected (and the user allowed it) nothing leaves the computer.
	if (m_clipboard && !m_clipboardStarted.exchange(true)){
		m_clipboard->Start();
	}
	std::string format;
	std::string cursorShape;
	{
		std::lock_guard lock(m_mutex);
		format = m_formatMessage;
		cursorShape = m_cursorShapeMessage;
	}
	if (auto session = Find(sessionId)){
		if (!format.empty()){
			session->SendControl(format);
		}
		if (!cursorShape.empty()){
			session->SendControl(cursorShape);
		}
	}
}

void SessionHub::OnSessionClosed(int sessionId)
{
	{
		std::lock_guard lock(m_mutex);
		const auto it = m_sessions.find(sessionId);
		if (it == m_sessions.end()){
			return;
		}
		m_closedSessions.push_back(it->second);
		m_sessions.erase(it);
		m_feedback.erase(sessionId);
		if (sessionId == m_currentSessionId){
			m_currentSessionId = 0;
		}
	}
	Log("Viewer {}: disconnected", sessionId);
	m_input.ReleaseAll();
	if (m_connected.exchange(false) && m_connectionListener){
		m_connectionListener(false);
	}
}

void SessionHub::OnSessionConnectionChanged(int sessionId, bool connected)
{
	{
		std::lock_guard lock(m_mutex);
		if (sessionId != m_currentSessionId){
			return; // a replaced session going down
		}
	}
	// Every state change of the peer connection lands here ("connecting" included): act on changes.
	if (m_connected.exchange(connected) == connected){
		return;
	}
	if (!connected){
		m_input.ReleaseAll();
	}
	if (m_connectionListener){
		m_connectionListener(connected);
	}
}

void SessionHub::OnKeyFrameRequest(int sessionId, const char* reason)
{
	const int requests = ++m_keyFrameRequests;

	// Bursts of PLI during packet loss would otherwise produce a key frame per request.
	const int64_t now = clock::TicksNow();
	const int64_t last = m_lastKeyFrameTicks;
	if (last != 0 && clock::TicksToMs(now - last) < 300.0){
		return;
	}
	m_lastKeyFrameTicks = now;

	// Every key frame made, the first 100 of a session; then every 20th (long packet loss)
	const int keyFrames = ++m_keyFramesMade;
	if (keyFrames <= 100 || keyFrames % 20 == 0){
		Log("Viewer {}: key frame requested ({}), {} key frames and {} requests so far", sessionId, reason, keyFrames, requests);
	}

	if (m_pipeline){
		m_pipeline->RequestKeyFrame();
	}
}

void SessionHub::OnRemb(int /*sessionId*/, unsigned int /*bitrate*/)
{
	EvaluateBitrate(false);
}

void SessionHub::OnViewerMessage(int sessionId, const nlohmann::json& message)
{
	const std::string type = message.value("t", "");
	if (type == "mm" || type == "md" || type == "mu" || type == "wh" || type == "kd" || type == "ku"){
		// Clicks only (not keys, not moves): enough to see whether input arrives at all.
		if (type == "md" || type == "mu"){
			Log("Viewer {}: input: button {} {} at {:.3f},{:.3f}{}",
						sessionId,
						message.value("b", 0),
						type == "md" ? "down" : "up",
						message.value("x", 0.0),
						message.value("y", 0.0),
						m_options.viewOnly ? " (view only: ignored)" : "");
		}
		if (!m_options.viewOnly){
			m_input.Handle(message);
		}
	}
	else if (type == "fb"){
		{
			std::lock_guard lock(m_mutex);
			m_feedback[sessionId] = {message.value("q", 0.0), message.value("kbps", 0.0), message.value("loss", 0.0), clock::TicksNow()};
		}
		EvaluateBitrate(false);
	}
	else if (type == "release"){
		m_input.ReleaseAll();
	}
	else if (type == "key"){
		OnKeyFrameRequest(sessionId, "viewer button");
	}
	else if (type == "clip"){
		const std::string text = message.value("text", "");
		if (m_clipboard && text.size() <= MaxClipboardTextBytes){
			Log("Viewer {}: clipboard: {} bytes", sessionId, text.size());
			m_clipboard->SetText(text);
		}
		else{
			Log("Viewer {}: clipboard ignored{}", sessionId, m_clipboard ? " (too large)" : " (view only or off)");
		}
	}
	else if (type == "monitor"){
		// Watching another screen changes nothing on the remote machine, so view-only viewers
		// may do it too. All viewers share one capture and see the switch together.
		const int index = message.value("index", -1);
		Log("Viewer {}: monitor {}", sessionId, index);
		m_input.ReleaseAll();
		if (m_pipeline){
			m_pipeline->SetMonitor(index);
		}
	}
	else if (type == "report" && message.contains("report")){
		Log("Viewer {}: report: {}", sessionId, message["report"].dump());
	}
}

void SessionHub::EvaluateBitrate(bool tick)
{
	if (!m_options.adaptiveBitrate){
		return;
	}
	std::lock_guard bitrateLock(m_bitrateMutex);

	const int64_t now = clock::TicksNow();
	const double sinceDecreaseMs = m_lastDecreaseTicks != 0 ? clock::TicksToMs(now - m_lastDecreaseTicks) : 1e9;

	uint32_t current = 0;
	bool haveFeedback = false;
	double worstQueueMs = 0;
	double worstLoss = 0;
	double worstKbps = 0; // received rate of the most congested viewer
	{
		std::lock_guard lock(m_mutex);
		current = m_targetBitrate;
		double worstScore = -1;
		for (const auto& [id, feedback] : m_feedback){
			if (clock::TicksToMs(now - feedback.ticks) > 1500){
				continue; // stale
			}
			haveFeedback = true;
			worstQueueMs = std::max(worstQueueMs, feedback.queueMs);
			worstLoss = std::max(worstLoss, feedback.lossRatio);
			const double score = feedback.queueMs / 40.0 + feedback.lossRatio / 0.10;
			if (score > worstScore){
				worstScore = score;
				worstKbps = feedback.kbps;
			}
		}
	}

	auto probeUp = [&](const std::string& detail) {
		if (tick && current < m_options.maxBitrate && sinceDecreaseMs > 2000){
			ApplyBitrate(IncreasedBitrate(current, m_recoveryBitrate, m_options.maxBitrate), "probe up", detail);
		}
	};
	auto decrease = [&](uint32_t target, std::string_view reason, const std::string& detail) {
		// The rate before a series of decreases is what the probing returns to quickly.
		if (sinceDecreaseMs > 5000){
			m_recoveryBitrate = current;
		}
		ApplyBitrate(target, reason, detail);
		m_lastDecreaseTicks = now;
	};

	if (haveFeedback){
		const std::string detail = std::format(
					"queue {:.0f} ms, loss {:.1f}%, received {:.0f} kbps, sending {:.0f} kbps",
					worstQueueMs,
					worstLoss * 100,
					worstKbps,
					m_sendBps.load() / 1000);
		// Loss thresholds as in GCC: random loss (Wi-Fi) below 10% must not pin the bitrate down.
		if (worstQueueMs > 40.0 || worstLoss > 0.10){
			if (sinceDecreaseMs > 500){
				const uint32_t target = DecreasedBitrate(current, worstKbps, m_sendBps.load() / 1000, worstLoss, m_options.minBitrate, m_options.maxBitrate);
				if (target < current){
					decrease(target, worstLoss > 0.10 ? "loss" : "queueing delay", detail);
				}
			}
		}
		else if (worstQueueMs < 15.0 && worstLoss < 0.02){
			probeUp(detail);
		}
		return;
	}

	// Fallback: REMB.
	unsigned int lowestRemb = 0;
	for (const auto& session : Snapshot()){
		const unsigned int remb = session->Remb();
		if (remb != 0 && (lowestRemb == 0 || remb < lowestRemb)){
			lowestRemb = remb;
		}
	}
	if (lowestRemb == 0){
		return;
	}
	const std::string detail = std::format("REMB {} kbps, sending {:.0f} kbps", lowestRemb / 1000, m_sendBps.load() / 1000);

	// Chrome's estimator ramps up from a low start value (REMB < incoming rate then, but rising);
	// on overuse it drops to ~0.85 x incoming. So congestion = falling REMB below our send rate.
	const unsigned int previousRemb = m_lastLowestRemb;
	m_lastLowestRemb = lowestRemb;
	const bool falling = previousRemb != 0 && lowestRemb < previousRemb * 0.97;
	if (falling && lowestRemb < m_sendBps.load()){
		const auto target = static_cast<uint32_t>(std::clamp(
					lowestRemb * m_options.rembFactor,
					static_cast<double>(m_options.minBitrate),
					static_cast<double>(m_options.maxBitrate)));
		if (target < current){
			decrease(target, "REMB falling", detail);
		}
	}
	else{
		probeUp(detail);
	}
}

void SessionHub::ApplyBitrate(uint32_t target, std::string_view reason, const std::string& detail)
{
	{
		std::lock_guard lock(m_mutex);
		m_targetBitrate = target;
	}

	const bool increase = reason == "probe up";
	if (!increase || ++m_increaseLogCounter % 10 == 1 || target == m_options.maxBitrate){
		Log("bitrate: {} -> target {} kbps ({})", reason, target / 1000, detail);
	}
	if (!increase){
		m_increaseLogCounter = 0;
	}

	if (m_pipeline){
		m_pipeline->SetTargetBitrate(target);
	}
	for (const auto& session : Snapshot()){
		session->SetPacingBitrate(target * m_options.pacingFactor);
	}
}

} // namespace desktophost
