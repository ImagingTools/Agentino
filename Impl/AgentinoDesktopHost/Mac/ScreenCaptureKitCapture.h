#pragma once

#include "../Platform.h"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreVideo/CoreVideo.h>

#include <memory>
#include <vector>

namespace desktophost
{

/**
	Capture of one display with ScreenCaptureKit (macOS 12.3+). The system delivers a new image
	(CVPixelBuffer, 32-bit BGRA) only when the screen changed, at most \p fps per second; the
	cursor is drawn into the image, macOS gives no shape of the cursor of other programs.

	Coordinates: Width() and Height() are pixels of the image; DesktopRect() is in points of the
	global display space (that of CGDisplayBounds and of CGEvent), which is what the input needs.

	Needs the Screen Recording permission (CGPreflightScreenCaptureAccess).
*/
class ScreenCaptureKitCapture: public IScreenCapture
{
public:
	explicit ScreenCaptureKitCapture(int fps);
	~ScreenCaptureKitCapture() override;

	// reimplemented (IScreenCapture)
	std::string Name() const override;
	std::vector<OutputDescription> EnumerateOutputs() override;
	OpenResult Open(int monitorIndex, std::string& error) override;
	void Close() override;
	Result Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor) override;
	bool HasFrame() const override;
	int Width() const override;
	int Height() const override;
	Rect DesktopRect() const override;
	CpuFrame LatestCpuFrame() override;

	/// The latest image, retained for the caller (CVPixelBufferRelease); null before the first one.
	CVPixelBufferRef CopyLatestPixelBuffer() const;

	/// Active displays in the order of the monitor indexes: the main display first.
	static std::vector<CGDirectDisplayID> Displays();

	struct State; // shared with the callbacks of ScreenCaptureKit

private:
	int m_fps;
	std::shared_ptr<State> m_state;
	int m_width = 0;
	int m_height = 0;
	Rect m_desktopRect;
	uint64_t m_lastSequence = 0;
	std::vector<uint8_t> m_cpuCopy;
	int m_cpuStride = 0;
};

} // namespace desktophost
