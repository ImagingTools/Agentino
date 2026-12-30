#include "ScreenCaptureKitCapture.h"

#include "../Clock.h"
#include "../Log.h"

#import <CoreMedia/CoreMedia.h>
#import <Foundation/Foundation.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>

@interface AgentinoStreamOutput: NSObject <SCStreamOutput, SCStreamDelegate>
- (instancetype)initWithState:(std::shared_ptr<desktophost::ScreenCaptureKitCapture::State>)state;
@end

namespace desktophost
{

struct ScreenCaptureKitCapture::State
{
	std::mutex mutex;
	std::condition_variable changed;
	CVPixelBufferRef latest = nullptr; ///< Retained.
	uint64_t sequence = 0;
	int64_t presentTicks = 0;
	bool stopped = false;
	std::string stopReason;

	// Owned here while the stream runs (the stream keeps its delegate weakly).
	SCStream* stream = nil;
	AgentinoStreamOutput* output = nil;
	dispatch_queue_t queue = nil;

	~State()
	{
		if (latest != nullptr){
			CVPixelBufferRelease(latest);
		}
	}
};

} // namespace desktophost

@implementation AgentinoStreamOutput
{
	std::shared_ptr<desktophost::ScreenCaptureKitCapture::State> _state;
}

- (instancetype)initWithState:(std::shared_ptr<desktophost::ScreenCaptureKitCapture::State>)state
{
	self = [super init];
	if (self != nil){
		_state = std::move(state);
	}
	return self;
}

- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer ofType:(SCStreamOutputType)type
{
	(void)stream;
	if (type != SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sampleBuffer)){
		return;
	}

	// Only complete images: "idle" means the screen did not change, "blank" or "suspended" no image.
	CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, false);
	if (attachments == nullptr || CFArrayGetCount(attachments) == 0){
		return;
	}
	NSDictionary* info = (__bridge NSDictionary*)CFArrayGetValueAtIndex(attachments, 0);
	NSNumber* status = info[SCStreamFrameInfoStatus];
	if (status == nil || status.integerValue != SCFrameStatusComplete){
		return;
	}

	CVImageBufferRef image = CMSampleBufferGetImageBuffer(sampleBuffer);
	if (image == nullptr){
		return;
	}
	CVPixelBufferRetain(image);
	{
		std::lock_guard lock(_state->mutex);
		if (_state->latest != nullptr){
			CVPixelBufferRelease(_state->latest);
		}
		_state->latest = image;
		++_state->sequence;
		_state->presentTicks = desktophost::clock::TicksNow();
	}
	_state->changed.notify_all();
}

- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error
{
	(void)stream;
	{
		std::lock_guard lock(_state->mutex);
		_state->stopped = true;
		const char* text = error.localizedDescription.UTF8String;
		_state->stopReason = text != nullptr ? text : "stopped";
	}
	_state->changed.notify_all();
}

@end

namespace desktophost
{

namespace
{

constexpr int64_t SystemWaitNs = 5 * int64_t(NSEC_PER_SEC);

Rect ToRect(CGRect bounds)
{
	Rect rect;
	rect.left = int(bounds.origin.x);
	rect.top = int(bounds.origin.y);
	rect.right = rect.left + int(bounds.size.width);
	rect.bottom = rect.top + int(bounds.size.height);
	return rect;
}

std::string Describe(NSError* error)
{
	if (error == nil){
		return "no answer of the system";
	}
	const char* text = error.localizedDescription.UTF8String;
	return std::string(text != nullptr ? text : "unknown error") + " (" + std::to_string(long(error.code)) + ")";
}

} // namespace

ScreenCaptureKitCapture::ScreenCaptureKitCapture(int fps)
	:m_fps(std::max(1, fps))
{
}

ScreenCaptureKitCapture::~ScreenCaptureKitCapture()
{
	Close();
}

std::string ScreenCaptureKitCapture::Name() const
{
	return "ScreenCaptureKit";
}

std::vector<CGDirectDisplayID> ScreenCaptureKitCapture::Displays()
{
	uint32_t count = 0;
	if (CGGetActiveDisplayList(0, nullptr, &count) != kCGErrorSuccess || count == 0){
		return {};
	}
	std::vector<CGDirectDisplayID> displays(count);
	if (CGGetActiveDisplayList(count, displays.data(), &count) != kCGErrorSuccess){
		return {};
	}
	displays.resize(count);

	const CGDirectDisplayID mainDisplay = CGMainDisplayID();
	std::stable_partition(displays.begin(), displays.end(), [mainDisplay](CGDirectDisplayID display) {
		return display == mainDisplay;
	});
	return displays;
}

std::vector<OutputDescription> ScreenCaptureKitCapture::EnumerateOutputs()
{
	std::vector<OutputDescription> result;
	int index = 0;
	for (CGDirectDisplayID display : Displays()){
		OutputDescription output;
		output.adapterName = "";
		output.deviceName = std::string(CGDisplayIsBuiltin(display) ? "Built-in display" : "Display") + " " + std::to_string(++index);
		output.desktopRect = ToRect(CGDisplayBounds(display));
		output.primary = CGDisplayIsMain(display) != 0;
		result.push_back(output);
	}
	return result;
}

IScreenCapture::OpenResult ScreenCaptureKitCapture::Open(int monitorIndex, std::string& error)
{
	Close();

	if (!CGPreflightScreenCaptureAccess()){
		error = "the Screen Recording permission is not given to this program";
		return OpenResult::Failed;
	}

	const std::vector<CGDirectDisplayID> displays = Displays();
	if (monitorIndex < 0 || size_t(monitorIndex) >= displays.size()){
		error = "no monitor " + std::to_string(monitorIndex);
		return OpenResult::Failed;
	}
	const CGDirectDisplayID displayId = displays[size_t(monitorIndex)];

	@autoreleasepool {
		__block SCShareableContent* content = nil;
		__block NSError* contentError = nil;
		dispatch_semaphore_t contentReady = dispatch_semaphore_create(0);
		[SCShareableContent getShareableContentExcludingDesktopWindows:NO
												   onScreenWindowsOnly:YES
													 completionHandler:^(SCShareableContent* shareable, NSError* failure) {
			content = shareable;
			contentError = failure;
			dispatch_semaphore_signal(contentReady);
		}];
		if (dispatch_semaphore_wait(contentReady, dispatch_time(DISPATCH_TIME_NOW, SystemWaitNs)) != 0 || content == nil){
			error = "the displays are not available: " + Describe(contentError);
			return OpenResult::Failed;
		}

		SCDisplay* display = nil;
		for (SCDisplay* candidate in content.displays){
			if (candidate.displayID == displayId){
				display = candidate;
				break;
			}
		}
		if (display == nil){
			error = "the display " + std::to_string(displayId) + " is not available for capture";
			return OpenResult::Failed;
		}

		// The image in pixels of the display, not in points (Retina).
		int width = int(display.width);
		int height = int(display.height);
		if (CGDisplayModeRef mode = CGDisplayCopyDisplayMode(displayId)){
			width = int(CGDisplayModeGetPixelWidth(mode));
			height = int(CGDisplayModeGetPixelHeight(mode));
			CGDisplayModeRelease(mode);
		}
		if (width <= 0 || height <= 0){
			error = "the display has no size";
			return OpenResult::Failed;
		}

		SCContentFilter* filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]];
		SCStreamConfiguration* configuration = [[SCStreamConfiguration alloc] init];
		configuration.width = size_t(width);
		configuration.height = size_t(height);
		configuration.pixelFormat = kCVPixelFormatType_32BGRA;
		configuration.minimumFrameInterval = CMTimeMake(1, int32_t(m_fps));
		configuration.showsCursor = YES;
		configuration.queueDepth = 5;

		auto state = std::make_shared<State>();
		AgentinoStreamOutput* output = [[AgentinoStreamOutput alloc] initWithState:state];
		SCStream* stream = [[SCStream alloc] initWithFilter:filter configuration:configuration delegate:output];
		dispatch_queue_t queue = dispatch_queue_create("de.imagingtools.agentino.capture", DISPATCH_QUEUE_SERIAL);

		NSError* addError = nil;
		if (![stream addStreamOutput:output type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:&addError]){
			error = "no output of the stream: " + Describe(addError);
			return OpenResult::Failed;
		}

		__block NSError* startError = nil;
		__block bool startAnswered = false;
		dispatch_semaphore_t started = dispatch_semaphore_create(0);
		[stream startCaptureWithCompletionHandler:^(NSError* failure) {
			startError = failure;
			startAnswered = true;
			dispatch_semaphore_signal(started);
		}];
		if (dispatch_semaphore_wait(started, dispatch_time(DISPATCH_TIME_NOW, SystemWaitNs)) != 0 || !startAnswered || startError != nil){
			error = "the capture does not start: " + Describe(startError);
			// The stream and its output go with the state; the output holds the state.
			return OpenResult::Failed;
		}

		state->stream = stream;
		state->output = output;
		state->queue = queue;
		m_state = state;
		m_width = width;
		m_height = height;
		m_desktopRect = ToRect(CGDisplayBounds(displayId));
		m_lastSequence = 0;
	}
	return OpenResult::Opened;
}

void ScreenCaptureKitCapture::Close()
{
	if (!m_state){
		return;
	}
	@autoreleasepool {
		SCStream* stream = m_state->stream;
		if (stream != nil){
			dispatch_semaphore_t stopped = dispatch_semaphore_create(0);
			[stream stopCaptureWithCompletionHandler:^(NSError* failure) {
				(void)failure;
				dispatch_semaphore_signal(stopped);
			}];
			dispatch_semaphore_wait(stopped, dispatch_time(DISPATCH_TIME_NOW, 2 * int64_t(NSEC_PER_SEC)));
		}
		// The output holds the state: break the cycle.
		m_state->stream = nil;
		m_state->output = nil;
		m_state->queue = nil;
	}
	m_state.reset();
	m_lastSequence = 0;
	m_cpuCopy.clear();
}

IScreenCapture::Result ScreenCaptureKitCapture::Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor)
{
	(void)cursor; // drawn into the image
	if (!m_state){
		return Result::Error;
	}

	std::unique_lock lock(m_state->mutex);
	m_state->changed.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] {
		return m_state->stopped || m_state->sequence != m_lastSequence;
	});
	if (m_state->stopped){
		Log("ScreenCaptureKit stopped the capture: {}", m_state->stopReason);
		return Result::AccessLost;
	}
	if (m_state->sequence == m_lastSequence){
		return Result::NoNewFrame;
	}
	m_lastSequence = m_state->sequence;
	presentTicks = m_state->presentTicks;
	return Result::NewFrame;
}

bool ScreenCaptureKitCapture::HasFrame() const
{
	return m_lastSequence > 0;
}

int ScreenCaptureKitCapture::Width() const
{
	return m_width;
}

int ScreenCaptureKitCapture::Height() const
{
	return m_height;
}

Rect ScreenCaptureKitCapture::DesktopRect() const
{
	return m_desktopRect;
}

CVPixelBufferRef ScreenCaptureKitCapture::CopyLatestPixelBuffer() const
{
	if (!m_state){
		return nullptr;
	}
	std::lock_guard lock(m_state->mutex);
	if (m_state->latest != nullptr){
		CVPixelBufferRetain(m_state->latest);
	}
	return m_state->latest;
}

CpuFrame ScreenCaptureKitCapture::LatestCpuFrame()
{
	CVPixelBufferRef buffer = CopyLatestPixelBuffer();
	if (buffer == nullptr){
		return {};
	}

	CpuFrame frame;
	const int width = int(CVPixelBufferGetWidth(buffer));
	const int height = int(CVPixelBufferGetHeight(buffer));
	if (CVPixelBufferGetPixelFormatType(buffer) == kCVPixelFormatType_32BGRA && width == m_width && height == m_height
				&& CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess){
		const auto* source = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
		const size_t sourceStride = CVPixelBufferGetBytesPerRow(buffer);
		m_cpuStride = width * 4;
		m_cpuCopy.resize(size_t(m_cpuStride) * size_t(height));
		for (int row = 0; row < height; ++row){
			std::memcpy(m_cpuCopy.data() + size_t(row) * size_t(m_cpuStride), source + size_t(row) * sourceStride, size_t(m_cpuStride));
		}
		CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);

		frame.data = m_cpuCopy.data();
		frame.width = width;
		frame.height = height;
		frame.stride = m_cpuStride;
	}
	CVPixelBufferRelease(buffer);
	return frame;
}

} // namespace desktophost
