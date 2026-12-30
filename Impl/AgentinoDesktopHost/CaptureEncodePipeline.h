#pragma once

#include "DesktopCapture.h"
#include "H264Encoder.h"
#include "Options.h"
#include "VideoConverter.h"

#include <atomic>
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
	RECT desktopRect{};     ///< Captured output in virtual desktop coordinates.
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
	uint32_t targetBitrate = 0;
};

class CaptureEncodePipeline
{
public:
	class Listener
	{
	public:
		virtual ~Listener() = default;
		virtual void OnVideoFormat(const VideoFormat& format) = 0;
		/// Called from the encoder thread (MF work queue) or the capture thread.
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

private:
	void Run();
	bool Initialize();
	void Teardown();
	/// Requested index, or the primary output when it is negative or no longer exists.
	static int ResolveMonitor(int requested, const std::vector<OutputDescription>& outputs);
	void OnEncoded(EncodedFrame&& frame);
	void PublishStats(double elapsedMs);

	const Options& m_options;
	Listener& m_listener;

	std::thread m_thread;
	std::atomic<bool> m_running{false};
	std::atomic<bool> m_keyFrameRequested{true};
	std::atomic<uint32_t> m_targetBitrate;
	std::atomic<int> m_monitor;
	std::atomic<bool> m_monitorChanged{false};
	uint32_t m_appliedBitrate = 0;

	DesktopCapture m_capture;
	VideoConverter m_converter;
	H264Encoder m_encoder;
	bool m_initialized = false;
	std::string m_lastInitError;

	// Statistics, reset every second.
	int m_capturedFrames = 0;
	std::atomic<int> m_encodedFrames{0};
	std::atomic<int64_t> m_encodedBytes{0};
	std::atomic<int> m_keyFrames{0};
	std::atomic<int64_t> m_encodeUsSum{0};
	std::atomic<int64_t> m_encodeUsMax{0};
};

} // namespace desktophost
