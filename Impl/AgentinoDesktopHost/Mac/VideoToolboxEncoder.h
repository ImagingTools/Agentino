#pragma once

#include "../Platform.h"

#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <VideoToolbox/VideoToolbox.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>

namespace desktophost
{

/**
	H.264 encoder of VideoToolbox: in hardware on every Mac, in its low latency mode where the
	system has it (macOS 11.3+). Constrained Baseline, no B-frames, key frames only when asked for.

	Takes the image of ScreenCaptureKit as it is (CVPixelBuffer); the image of any other capture is
	copied from memory. A smaller encoded size is scaled by VTPixelTransferSession. The output comes
	on a thread of VideoToolbox, converted to Annex-B (with SPS and PPS before every key frame).
*/
class VideoToolboxEncoder: public IVideoEncoder
{
public:
	VideoToolboxEncoder() = default;
	~VideoToolboxEncoder() override;

	// reimplemented (IVideoEncoder)
	bool Init(IScreenCapture& capture, const Config& config, FrameHandler handler, std::string& error) override;
	void Shutdown() override;
	bool Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame) override;
	void SetBitrate(uint32_t bitrate) override;
	std::string Name() const override;
	bool IsHardware() const override;

private:
	static void OnEncoded(void* outputRefCon, void* sourceFrameRefCon, OSStatus status, VTEncodeInfoFlags flags, CMSampleBufferRef sample);
	void Deliver(CMSampleBufferRef sample, int64_t captureTicks);
	/// The image to encode at the encoded size, retained; null on failure.
	CVPixelBufferRef MakeInput(IScreenCapture& capture);
	bool SetProperty(CFStringRef key, CFTypeRef value);
	bool SetNumber(CFStringRef key, int32_t value);

	VTCompressionSessionRef m_session = nullptr;
	VTPixelTransferSessionRef m_transfer = nullptr;
	Config m_config;
	FrameHandler m_handler;
	bool m_hardware = false;
	std::atomic<uint32_t> m_bitrate{0};
	uint32_t m_appliedBitrate = 0;
	int64_t m_lastTimestampUs = -1;
	std::atomic<bool> m_errorLogged{false};

	/// Capture ticks -> ticks of submission, for the encoding time.
	std::mutex m_submittedMutex;
	std::map<int64_t, int64_t> m_submitted;
};

} // namespace desktophost
