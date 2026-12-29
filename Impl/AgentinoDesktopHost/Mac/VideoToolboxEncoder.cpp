#include "VideoToolboxEncoder.h"

#include "../Clock.h"
#include "../Log.h"
#include "ScreenCaptureKitCapture.h"

#include <cstring>
#include <iterator>
#include <vector>

namespace desktophost
{

namespace
{

constexpr std::byte StartCode[] = {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{1}};
/// Submitted frames remembered for the encoding time; the rest is dropped (lost callbacks).
constexpr size_t MaxSubmitted = 64;

void AppendNal(std::vector<std::byte>& data, const uint8_t* nal, size_t size)
{
	data.insert(data.end(), std::begin(StartCode), std::end(StartCode));
	const auto* bytes = reinterpret_cast<const std::byte*>(nal);
	data.insert(data.end(), bytes, bytes + size);
}

} // namespace

VideoToolboxEncoder::~VideoToolboxEncoder()
{
	Shutdown();
}

std::string VideoToolboxEncoder::Name() const
{
	return "VideoToolbox H.264";
}

bool VideoToolboxEncoder::IsHardware() const
{
	return m_hardware;
}

bool VideoToolboxEncoder::SetProperty(CFStringRef key, CFTypeRef value)
{
	return VTSessionSetProperty(m_session, key, value) == noErr;
}

bool VideoToolboxEncoder::SetNumber(CFStringRef key, int32_t value)
{
	CFNumberRef number = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &value);
	const bool result = SetProperty(key, number);
	CFRelease(number);
	return result;
}

bool VideoToolboxEncoder::Init(IScreenCapture& /*capture*/, const Config& config, FrameHandler handler, std::string& error)
{
	Shutdown();
	m_config = config;
	m_handler = std::move(handler);

	// The low latency rate control: no frame reordering, no waiting for the next frames.
	CFMutableDictionaryRef specification = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFDictionarySetValue(specification, kVTVideoEncoderSpecification_EnableLowLatencyRateControl, kCFBooleanTrue);
	bool lowLatency = true;
	OSStatus status = VTCompressionSessionCreate(kCFAllocatorDefault, config.width, config.height, kCMVideoCodecType_H264,
				specification, nullptr, nullptr, &VideoToolboxEncoder::OnEncoded, this, &m_session);
	CFRelease(specification);
	if (status != noErr){
		lowLatency = false;
		status = VTCompressionSessionCreate(kCFAllocatorDefault, config.width, config.height, kCMVideoCodecType_H264,
					nullptr, nullptr, nullptr, &VideoToolboxEncoder::OnEncoded, this, &m_session);
	}
	if (status != noErr || m_session == nullptr){
		m_session = nullptr;
		error = std::format("VideoToolbox: no H.264 session for {}x{} ({})", config.width, config.height, int(status));
		return false;
	}

	SetProperty(kVTCompressionPropertyKey_RealTime, kCFBooleanTrue);
	// The viewer offers Constrained Baseline (profile-level-id 42e034).
	if (!SetProperty(kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_ConstrainedBaseline_AutoLevel)){
		SetProperty(kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_Baseline_AutoLevel);
	}
	SetProperty(kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse);
	SetNumber(kVTCompressionPropertyKey_AverageBitRate, int32_t(config.bitrate));
	SetNumber(kVTCompressionPropertyKey_ExpectedFrameRate, int32_t(config.fps));
	// Key frames when the pipeline asks for them (a new viewer, a loss), otherwise once an hour.
	SetNumber(kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, 3600);
	SetNumber(kVTCompressionPropertyKey_MaxKeyFrameInterval, int32_t(config.fps) * 3600);

	status = VTCompressionSessionPrepareToEncodeFrames(m_session);
	if (status != noErr){
		error = std::format("VideoToolbox: the session cannot start ({})", int(status));
		Shutdown();
		return false;
	}

	CFBooleanRef usingHardware = nullptr;
	if (VTSessionCopyProperty(m_session, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder, kCFAllocatorDefault, &usingHardware) == noErr
				&& usingHardware != nullptr){
		m_hardware = CFBooleanGetValue(usingHardware);
		CFRelease(usingHardware);
	}

	m_bitrate = config.bitrate;
	m_appliedBitrate = config.bitrate;
	m_lastTimestampUs = -1;
	m_errorLogged = false;
	Log("Encoder: {} ({}x{}, {} fps, {} kbps, {}{})", Name(), config.width, config.height, config.fps, config.bitrate / 1000,
				m_hardware ? "hardware" : "software", lowLatency ? ", low latency" : "");
	return true;
}

void VideoToolboxEncoder::Shutdown()
{
	if (m_session != nullptr){
		VTCompressionSessionCompleteFrames(m_session, kCMTimeInvalid);
		VTCompressionSessionInvalidate(m_session);
		CFRelease(m_session);
		m_session = nullptr;
	}
	if (m_transfer != nullptr){
		VTPixelTransferSessionInvalidate(m_transfer);
		CFRelease(m_transfer);
		m_transfer = nullptr;
	}
	std::lock_guard lock(m_submittedMutex);
	m_submitted.clear();
}

void VideoToolboxEncoder::SetBitrate(uint32_t bitrate)
{
	m_bitrate = bitrate;
}

CVPixelBufferRef VideoToolboxEncoder::MakeInput(IScreenCapture& capture)
{
	CVPixelBufferRef source = nullptr;
	if (auto* screenCaptureKit = dynamic_cast<ScreenCaptureKitCapture*>(&capture)){
		source = screenCaptureKit->CopyLatestPixelBuffer();
	}
	else{
		const CpuFrame frame = capture.LatestCpuFrame();
		if (frame.data == nullptr){
			return nullptr;
		}
		if (CVPixelBufferCreate(kCFAllocatorDefault, size_t(frame.width), size_t(frame.height), kCVPixelFormatType_32BGRA, nullptr, &source) != kCVReturnSuccess){
			return nullptr;
		}
		CVPixelBufferLockBaseAddress(source, 0);
		auto* target = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(source));
		const size_t targetStride = CVPixelBufferGetBytesPerRow(source);
		for (int row = 0; row < frame.height; ++row){
			std::memcpy(target + size_t(row) * targetStride, frame.data + size_t(row) * size_t(frame.stride), size_t(frame.width) * 4);
		}
		CVPixelBufferUnlockBaseAddress(source, 0);
	}
	if (source == nullptr){
		return nullptr;
	}

	if (int(CVPixelBufferGetWidth(source)) == m_config.width && int(CVPixelBufferGetHeight(source)) == m_config.height){
		return source;
	}

	// Scaled (and converted) into an image of the pool of the session, which has the encoded size.
	CVPixelBufferPoolRef pool = VTCompressionSessionGetPixelBufferPool(m_session);
	CVPixelBufferRef scaled = nullptr;
	if (pool == nullptr || CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &scaled) != kCVReturnSuccess){
		CVPixelBufferRelease(source);
		return nullptr;
	}
	if (m_transfer == nullptr && VTPixelTransferSessionCreate(kCFAllocatorDefault, &m_transfer) != noErr){
		m_transfer = nullptr;
	}
	const OSStatus status = m_transfer != nullptr ? VTPixelTransferSessionTransferImage(m_transfer, source, scaled) : OSStatus(-1);
	CVPixelBufferRelease(source);
	if (status != noErr){
		CVPixelBufferRelease(scaled);
		return nullptr;
	}
	return scaled;
}

bool VideoToolboxEncoder::Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame)
{
	if (m_session == nullptr){
		return false;
	}

	const uint32_t bitrate = m_bitrate;
	if (bitrate != m_appliedBitrate && bitrate > 0){
		SetNumber(kVTCompressionPropertyKey_AverageBitRate, int32_t(bitrate));
		m_appliedBitrate = bitrate;
	}

	CVPixelBufferRef input = MakeInput(capture);
	if (input == nullptr){
		if (!m_errorLogged.exchange(true)){
			Log("VideoToolbox: no image of {}x{} to encode", m_config.width, m_config.height);
		}
		return false;
	}

	// Presentation times must grow.
	int64_t timestampUs = static_cast<int64_t>(clock::TicksToMs(captureTicks) * 1000.0);
	if (timestampUs <= m_lastTimestampUs){
		timestampUs = m_lastTimestampUs + 1;
	}
	m_lastTimestampUs = timestampUs;

	CFDictionaryRef frameProperties = nullptr;
	if (keyFrame){
		const void* keys[] = {kVTEncodeFrameOptionKey_ForceKeyFrame};
		const void* values[] = {kCFBooleanTrue};
		frameProperties = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	}

	{
		std::lock_guard lock(m_submittedMutex);
		if (m_submitted.size() >= MaxSubmitted){
			m_submitted.erase(m_submitted.begin());
		}
		m_submitted[captureTicks] = clock::TicksNow();
	}

	VTEncodeInfoFlags flags = 0;
	const OSStatus status = VTCompressionSessionEncodeFrame(m_session, input, CMTimeMake(timestampUs, 1000000), kCMTimeInvalid,
				frameProperties, reinterpret_cast<void*>(static_cast<intptr_t>(captureTicks)), &flags);
	CVPixelBufferRelease(input);
	if (frameProperties != nullptr){
		CFRelease(frameProperties);
	}
	if (status != noErr){
		if (!m_errorLogged.exchange(true)){
			Log("VideoToolbox: encoding failed ({})", int(status));
		}
		return false;
	}
	return true;
}

void VideoToolboxEncoder::OnEncoded(void* outputRefCon, void* sourceFrameRefCon, OSStatus status, VTEncodeInfoFlags flags, CMSampleBufferRef sample)
{
	auto* self = static_cast<VideoToolboxEncoder*>(outputRefCon);
	const auto captureTicks = static_cast<int64_t>(reinterpret_cast<intptr_t>(sourceFrameRefCon));
	if (status != noErr || sample == nullptr || (flags & kVTEncodeInfo_FrameDropped) != 0){
		if (status != noErr && !self->m_errorLogged.exchange(true)){
			Log("VideoToolbox: a frame failed ({})", int(status));
		}
		std::lock_guard lock(self->m_submittedMutex);
		self->m_submitted.erase(captureTicks);
		return;
	}
	self->Deliver(sample, captureTicks);
}

void VideoToolboxEncoder::Deliver(CMSampleBufferRef sample, int64_t captureTicks)
{
	EncodedFrame encoded;
	encoded.captureTicks = captureTicks;

	// A sync sample (no "not sync" attachment) is a key frame.
	encoded.keyFrame = true;
	CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sample, false);
	if (attachments != nullptr && CFArrayGetCount(attachments) > 0){
		const auto attachment = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(attachments, 0));
		const void* notSync = nullptr;
		if (CFDictionaryGetValueIfPresent(attachment, kCMSampleAttachmentKey_NotSync, &notSync) && notSync != nullptr
					&& CFBooleanGetValue(static_cast<CFBooleanRef>(notSync))){
			encoded.keyFrame = false;
		}
	}

	CMFormatDescriptionRef format = CMSampleBufferGetFormatDescription(sample);
	size_t parameterSetCount = 0;
	int nalLengthSize = 4;
	if (format == nullptr
				|| CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, 0, nullptr, nullptr, &parameterSetCount, &nalLengthSize) != noErr){
		return;
	}
	if (encoded.keyFrame){
		for (size_t index = 0; index < parameterSetCount; ++index){
			const uint8_t* parameterSet = nullptr;
			size_t size = 0;
			if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, index, &parameterSet, &size, nullptr, nullptr) == noErr){
				AppendNal(encoded.data, parameterSet, size);
			}
		}
	}

	// The sample has NAL units with a big-endian length before each (AVCC): start codes instead.
	CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);
	if (block == nullptr || nalLengthSize < 1 || nalLengthSize > 4){
		return;
	}
	const size_t total = CMBlockBufferGetDataLength(block);
	std::vector<uint8_t> avcc(total);
	if (CMBlockBufferCopyDataBytes(block, 0, total, avcc.data()) != kCMBlockBufferNoErr){
		return;
	}
	const auto lengthSize = size_t(nalLengthSize);
	size_t offset = 0;
	while (offset + lengthSize <= total){
		size_t length = 0;
		for (size_t i = 0; i < lengthSize; ++i){
			length = (length << 8) | avcc[offset + i];
		}
		offset += lengthSize;
		if (length > total - offset){
			break;
		}
		AppendNal(encoded.data, avcc.data() + offset, length);
		offset += length;
	}

	{
		std::lock_guard lock(m_submittedMutex);
		const auto found = m_submitted.find(captureTicks);
		if (found != m_submitted.end()){
			encoded.encodeMs = clock::TicksToMs(clock::TicksNow() - found->second);
			m_submitted.erase(found);
		}
	}

	if (!encoded.data.empty() && m_handler){
		m_handler(std::move(encoded));
	}
}

} // namespace desktophost
