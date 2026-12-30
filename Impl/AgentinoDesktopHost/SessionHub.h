#pragma once

#include "CaptureEncodePipeline.h"
#include "InputInjector.h"
#include "Options.h"
#include "PeerSession.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace desktophost
{

/**
	Owns the viewer session, fans encoded frames and cursor updates out to it, adapts the
	encoder bitrate to the viewer feedback and routes viewer input to the injector. Unless
	view-only, the text of the clipboard goes both ways from the first viewer on.

	Signaling arrives from the agent (see OnViewerSignal) and leaves through the signal sender.
	One viewer at a time: a new "hello" replaces the current session, so a viewer that reloads
	its page or reconnects simply starts over.
*/
class SessionHub: public CaptureEncodePipeline::Listener, public PeerSession::Host
{
public:
	/// Called from libdatachannel threads.
	using ConnectionListener = std::function<void(bool connected)>;

	SessionHub(const Options& options, InputInjector& input);
	~SessionHub() override;

	void SetSignalSender(PeerSession::SignalSender sender);
	void SetConnectionListener(ConnectionListener listener);
	void AttachPipeline(CaptureEncodePipeline* pipeline);

	/**
		Servers of the connections made from now on, in place of those of the command line.
		Servers libdatachannel does not take are left out and logged (without credentials).
	*/
	void SetIceServers(const std::vector<IceServer>& servers);

	/// Signaling message of the viewer, relayed by the agent: hello, answer or candidate.
	void OnViewerSignal(const nlohmann::json& message);
	void Stop();

	bool IsConnected() const { return m_connected; }

	/// Drops closed sessions; called from the main thread, never from a session callback.
	void CollectClosedSessions();

	// reimplemented (CaptureEncodePipeline::Listener)
	void OnVideoFormat(const VideoFormat& format) override;
	void OnEncodedFrame(EncodedFrame&& frame) override;
	void OnCursor(const CursorUpdate& cursor) override;
	void OnPipelineStats(const PipelineStats& stats) override;

	// reimplemented (PeerSession::Host)
	void OnSessionTrackOpen(int sessionId) override;
	void OnSessionConnectionChanged(int sessionId, bool connected) override;
	void OnSessionControlOpen(int sessionId) override;
	void OnSessionClosed(int sessionId) override;
	void OnKeyFrameRequest(int sessionId, const char* reason) override;
	void OnRemb(int sessionId, unsigned int bitrate) override;
	void OnViewerMessage(int sessionId, const nlohmann::json& message) override;

private:
	std::vector<std::shared_ptr<PeerSession>> Snapshot();
	void OnRemoteClipboardText(const std::string& text);
	std::shared_ptr<PeerSession> Find(int sessionId);
	/**
		Bitrate control.

		Primary signal: viewer feedback ("fb" every 250 ms: growth of the send->receive delay over
		its 10 s minimum, the received rate and the share of lost + NACKed packets). Queue over
		40 ms or loss over 10% -> target = 0.85 x received rate x (1 - loss), at most every 500 ms,
		but at most -30% per step while the encoder sends far less than the target (static screen,
		see \ref DecreasedBitrate); queue under 15 ms and loss under 2% -> +5% per second (\p tick)
		up to the maximum, +25% below half of the rate before the decreases (\ref IncreasedBitrate),
		2 s after the last decrease; in between: hold (loss thresholds as in GCC). Loss is needed
		because a link congested from the start has no uncongested delay to compare with.

		Fallback without feedback: REMB. It is not the link capacity: without congestion Chrome
		reports ~1.5x the incoming rate, so a static screen would drive the bitrate down. Only a
		falling REMB below the rate we send counts as congestion.
	*/
	void EvaluateBitrate(bool tick);
	void ApplyBitrate(uint32_t target, std::string_view reason, const std::string& detail);

	struct Feedback
	{
		double queueMs = 0;
		double kbps = 0;
		double lossRatio = 0; ///< Lost + NACKed packets / packets, last second.
		int64_t ticks = 0;
	};

	const Options& m_options;
	InputInjector& m_input;
	CaptureEncodePipeline* m_pipeline = nullptr;
	PeerSession::SignalSender m_signalSender;
	ConnectionListener m_connectionListener;
	std::unique_ptr<IClipboard> m_clipboard; // null while view-only or without --clipboard
	std::atomic<bool> m_clipboardStarted{false};

	std::mutex m_mutex;
	std::vector<IceServer> m_iceServers; // guarded by m_mutex
	std::map<int, std::shared_ptr<PeerSession>> m_sessions;
	std::vector<std::shared_ptr<PeerSession>> m_closedSessions;
	int m_nextSessionId = 1;
	int m_currentSessionId = 0; // guarded by m_mutex; the session signaling goes to
	std::atomic<bool> m_connected{false};

	std::string m_formatMessage;
	std::string m_cursorShapeMessage;
	int m_captureWidth = 1;
	int m_captureHeight = 1;
	uint32_t m_targetBitrate = 0;
	std::atomic<double> m_sendBps{0};
	std::map<int, Feedback> m_feedback; // guarded by m_mutex

	std::mutex m_bitrateMutex; // serializes EvaluateBitrate (pipeline and data channel threads)
	unsigned int m_lastLowestRemb = 0;
	int64_t m_lastDecreaseTicks = 0;
	uint32_t m_recoveryBitrate = 0; // target before the last series of decreases
	int m_increaseLogCounter = 0;
	std::atomic<int> m_statsCounter{0};
	int m_refinedFramesLogged = 0; // OnPipelineStats only (the pipeline thread)
	int m_keepAliveFramesLogged = 0;
	std::atomic<int> m_keyFrameRequests{0};
	std::atomic<int> m_keyFramesMade{0};
	std::atomic<int64_t> m_lastKeyFrameTicks{0};
};

} // namespace desktophost
