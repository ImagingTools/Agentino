#pragma once

#include "FramePacer.h"
#include "H264Encoder.h"
#include "Options.h"

#include <nlohmann/json.hpp>
#include <rtc/rtc.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace desktophost
{

/**
	One viewer: PeerConnection with a send-only H.264 track and two data channels. Signaling
	(welcome, offer, answer, candidates) goes through a callback: the agent relays it between
	this process and the viewer through the Agentino server. The channels:
	- "control": reliable, ordered. Keys, buttons, wheel, ping/pong, format, statistics, cursor shape.
	- "fast": unordered, no retransmits. Mouse moves, cursor position, per-frame timing.

	The host creates the offer when started. The viewer is authenticated by the Agentino server.
*/
class PeerSession: public std::enable_shared_from_this<PeerSession>
{
public:
	class Host
	{
	public:
		virtual ~Host() = default;
		virtual void OnSessionTrackOpen(int sessionId) = 0;
		virtual void OnSessionConnectionChanged(int sessionId, bool connected) = 0;
		virtual void OnSessionControlOpen(int sessionId) = 0;
		virtual void OnSessionClosed(int sessionId) = 0;
		virtual void OnKeyFrameRequest(int sessionId, const char* reason) = 0;
		virtual void OnRemb(int sessionId, unsigned int bitrate) = 0;
		virtual void OnViewerMessage(int sessionId, const nlohmann::json& message) = 0;
	};

	using SignalSender = std::function<void(const nlohmann::json& message)>;

	/// \param iceServers Servers of this connection, checked with \ref IsValidIceServer.
	PeerSession(int id, SignalSender sendSignal, const Options& options, std::vector<IceServer> iceServers, Host& host);

	/// True when libdatachannel takes the URL of the server; the viewer is not sent the others.
	static bool IsValidIceServer(const IceServer& server, std::string& error);
	~PeerSession();

	/// Sends "welcome" and the offer.
	void Start();
	void Close();
	/// Answer or ICE candidate from the viewer.
	void OnSignal(const nlohmann::json& message);

	int Id() const { return m_id; }
	unsigned int Remb() const { return m_remb; }

	void SendFrame(const EncodedFrame& frame, uint32_t rtpTimestamp, uint64_t captureNtp);
	void SendControl(const std::string& message);
	void SendFast(const std::string& message);
	void SetPacingBitrate(double bitsPerSecond);

private:
	void CreatePeerConnection();
	void SendSignaling(const nlohmann::json& message);
	void NotifyClosed();

	const int m_id;
	const Options& m_options;
	const std::vector<IceServer> m_iceServers;
	Host& m_host;

	const SignalSender m_sendSignal;
	std::shared_ptr<rtc::PeerConnection> m_peerConnection;
	std::shared_ptr<rtc::Track> m_track;
	std::shared_ptr<rtc::DataChannel> m_control;
	std::shared_ptr<rtc::DataChannel> m_fast;
	std::shared_ptr<FramePacer> m_pacing;
	std::mutex m_mutex;

	std::atomic<bool> m_waitingKeyFrame{true};
	std::atomic<bool> m_closedNotified{false};
	std::atomic<unsigned int> m_remb{0};
};

} // namespace desktophost
