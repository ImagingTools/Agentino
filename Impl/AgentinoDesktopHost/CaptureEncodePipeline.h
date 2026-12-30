#pragma once

#include "H264SliceQp.h"
#include "Options.h"
#include "Platform.h"

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace desktophost
{

struct VideoFormat
{
	int width = 0;          ///< Encoded size.
	int height = 0;
	int captureWidth = 0;   ///< Desktop size.
	int captureHeight = 0;
	Rect desktopRect;       ///< Captured output in virtual desktop coordinates.
	std::string capture;
	std::string encoder;
	bool hardware = false;
	int monitor = 0;        ///< Index of the captured output in \ref monitors.
	std::vector<OutputDescription> monitors;
};

struct PipelineStats
{
	double captureFps = 0;  ///< New desktop images per second.
	double encodedFps = 0;
	double kbps = 0;
	double encodeMsAvg = 0;
	double encodeMsMax = 0;
	int keyFrames = 0;
	int refinedFrames = 0;  ///< Frames of a still screen encoded again (see StaticRefinement).
	int keepAliveFrames = 0; ///< Frames of a still screen sent so that the browser does not ask for a key frame.
	uint32_t targetBitrate = 0;
};

/**
	Capture -> encoder on a thread of its own.

	Captures and encoders come from the platform in the order to try them (see
	platform::CreateScreenCaptures). Every start takes the first capture that opens: one that
	does not work on this computer at all is skipped, one that fails for now (another desktop
	is shown) is tried again. Then the first encoder that takes the images of that capture.
*/
class CaptureEncodePipeline
{
public:
	class Listener
	{
	public:
		virtual ~Listener() = default;

		virtual void OnVideoFormat(const VideoFormat& format) = 0;
		/// Called from the encoder thread or the capture thread.
		virtual void OnEncodedFrame(EncodedFrame&& frame) = 0;
		virtual void OnCursor(const CursorUpdate& cursor) = 0;
		virtual void OnPipelineStats(const PipelineStats& stats) = 0;
	};

	CaptureEncodePipeline(const Options& options, Listener& listener);
	~CaptureEncodePipeline();

	void Start();
	void Stop();

	void RequestKeyFrame();
	void SetTargetBitrate(uint32_t bitrate);
	/// Captures another output from now on; a negative index means the primary monitor.
	void SetMonitor(int monitorIndex);

	/// Requested index, or the primary output when it is negative or no longer exists.
	static int ResolveMonitor(int requested, const std::vector<OutputDescription>& outputs);

private:
	void Run();
	bool Initialize();
	/// Opens the first capture that works; null if none does now.
	IScreenCapture* OpenCapture(int& monitor, std::vector<OutputDescription>& outputs);
	/// The first encoder that takes the images of \p capture; null if none does.
	IVideoEncoder* StartEncoder(IScreenCapture& capture, const IVideoEncoder::Config& config);
	void Teardown();
	void OnEncoded(EncodedFrame&& frame);
	void PublishStats(double elapsedMs);
	/// Logs \p error once until it changes.
	void LogInitError(const std::string& error);

	const Options& m_options;
	Listener& m_listener;

	std::thread m_thread;
	std::atomic<bool> m_running{false};
	std::atomic<bool> m_keyFrameRequested{true};
	std::atomic<uint32_t> m_targetBitrate;
	std::atomic<int> m_monitor;
	std::atomic<bool> m_monitorChanged{false};
	uint32_t m_appliedBitrate = 0;

	std::vector<std::unique_ptr<IScreenCapture>> m_captures;
	std::vector<std::unique_ptr<IVideoEncoder>> m_encoders;
	IScreenCapture* m_capture = nullptr; // open, from m_captures
	IVideoEncoder* m_encoder = nullptr;  // started, from m_encoders
	std::string m_lastInitError;

	// Statistics, reset every second.
	int m_capturedFrames = 0;
	std::atomic<int> m_encodedFrames{0};
	std::atomic<int64_t> m_encodedBytes{0};
	std::atomic<int> m_keyFrames{0};
	int m_refinedFrames = 0;
	int m_keepAliveFrames = 0;
	/// Size and QP (-1: unknown) of the latest encoded frame, for StaticRefinement.
	std::atomic<int64_t> m_lastFrameBytes{0};
	std::atomic<int> m_lastFrameQp{-1};
	/// The slice QP changed between frames: it tells something (Quick Sync keeps it at 26 and varies the QP of the macroblocks).
	std::atomic<bool> m_sliceQpVaries{false};
	H264SliceQp m_qpReader; // OnEncoded only
	int m_refinementsLogged = 0;
	std::atomic<int64_t> m_encodeUsSum{0};
	std::atomic<int64_t> m_encodeUsMax{0};
};

} // namespace desktophost
