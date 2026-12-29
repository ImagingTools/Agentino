#pragma once

#include "../Platform.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Xlib types, without its macros (None, Status, Bool...) in every file that includes this one.
typedef struct _XDisplay Display;
typedef struct _XImage XImage;

namespace desktophost
{

namespace x11
{

/// Once per process before any X connection: thread support of Xlib, errors logged instead of exiting.
void InitProcess();

/// The X display of the session (DISPLAY), empty when there is none.
std::string DisplayName();

/// True in a Wayland session: an X client sees only the windows of Xwayland there.
bool IsWaylandSession();

} // namespace x11

/**
	Capture of an X11 screen: XShmGetImage (shared memory; XGetImage over the connection where
	that is not available), monitors from RandR, the cursor from XFixes. At the frame rate it
	takes the damage the X server reports (XDamage) and reads the screen only when the monitor
	was damaged; only the damaged rectangles are compared and copied. Every two seconds the
	whole image is compared as well: where the damage misses changes several times (some
	compositors, OpenGL), the capture falls back to comparing every image.

	Unsupported in a Wayland session (the portal capture is needed there) and on displays that
	are not 24/32-bit true color.
*/
class X11Capture: public IScreenCapture
{
public:
	explicit X11Capture(int fps);
	~X11Capture() override;

	// reimplemented (IScreenCapture)
	std::string Name() const override { return "X11"; }
	std::vector<OutputDescription> EnumerateOutputs() override;
	OpenResult Open(int monitorIndex, std::string& error) override;
	void Close() override;
	Result Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor) override;
	bool HasFrame() const override { return m_hasFrame; }
	int Width() const override { return m_desktopRect.Width(); }
	int Height() const override { return m_desktopRect.Height(); }
	Rect DesktopRect() const override { return m_desktopRect; }
	CpuFrame LatestCpuFrame() override;

private:
	bool Connect(std::string& error);
	void Disconnect();
	std::vector<OutputDescription> QueryOutputs();
	bool CreateImage();
	void DestroyImage();
	/// \param damaged Rectangles of the monitor to compare; null: the whole image.
	bool Grab(const std::vector<Rect>* damaged, bool& changed);
	void CreateDamage();
	void DestroyDamage();
	/// Takes the damage reported since the last call: the rectangles that meet the monitor, in its coordinates.
	void CollectDamage(std::vector<Rect>& damaged);
	void ReadCursor(CursorUpdate& cursor);

	const int64_t m_intervalTicks;

	Display* m_display = nullptr;
	unsigned long m_root = 0;
	bool m_hasXFixes = false;
	bool m_hasShm = false;
	bool m_hasDamage = false;
	bool m_damageUnreliable = false; ///< Missed changes: every image is compared instead.

	Rect m_desktopRect;
	std::string m_openedDescription;
	struct SharedMemory; // XShmSegmentInfo, a typedef of an unnamed struct
	XImage* m_image = nullptr; ///< Shared memory image; null when XGetImage is used.
	std::unique_ptr<SharedMemory> m_shm;

	std::vector<uint8_t> m_frame; ///< The latest image that was reported, BGRX.
	bool m_hasFrame = false;
	int64_t m_nextGrabTicks = 0;

	unsigned long m_damage = 0;        ///< Damage object of the root window, 0 without XDamage.
	unsigned long m_damageRegion = 0;  ///< XFixes region the damage is moved into.
	int64_t m_nextFullCheckTicks = 0;
	int m_damageMisses = 0;

	unsigned long m_cursorSerial = 0;
	bool m_cursorVisible = false;
	int m_cursorX = -1;
	int m_cursorY = -1;
};

} // namespace desktophost
