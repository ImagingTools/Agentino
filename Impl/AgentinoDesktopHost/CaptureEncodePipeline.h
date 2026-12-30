#pragma once

#include "DesktopCapture.h"
#include "H264Encoder.h"
#include "Options.h"
#include "VideoConverter.h"

#include <atomic>
#include <string>
#include <thread>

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

private:
	void Run();
	bool Initialize();
	void Teardown();
	void OnEncoded(EncodedFrame&& frame);
	void PublishStats(double elapsedMs);

	const Options& m_options;
	Listener& m_listener;

	std::thread m_thread;
	std::atomic<bool> m_running{false};
	std::atomic<bool> m_keyFrameRequested{true};
	std::atomic<uint32_t> m_targetBitrate;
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
