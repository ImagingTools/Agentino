#include "X11Capture.h"

#include "../Clock.h"
#include "../Log.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xdamage.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>

#include <sys/ipc.h>
#include <sys/shm.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <format>
#include <thread>

namespace desktophost
{

namespace x11
{

namespace
{

// Code of the last X error of the calling thread; Xlib reports errors to one handler.
thread_local int t_lastError = 0;

int OnError(Display* display, XErrorEvent* event)
{
	char text[256] = {};
	XGetErrorText(display, event->error_code, text, sizeof(text));
	Log("X error: {} (request {}.{})", text, static_cast<int>(event->request_code), static_cast<int>(event->minor_code));
	t_lastError = event->error_code;
	return 0;
}

int OnIoError(Display*)
{
	// Xlib ends the process after this: the X server is gone (log out).
	Log("Connection to the X server lost");
	return 0;
}

} // namespace

void InitProcess()
{
	XInitThreads();
	XSetErrorHandler(OnError);
	XSetIOErrorHandler(OnIoError);
}

std::string DisplayName()
{
	const char* display = std::getenv("DISPLAY");
	return display != nullptr ? display : "";
}

bool IsWaylandSession()
{
	const char* waylandDisplay = std::getenv("WAYLAND_DISPLAY");
	const char* sessionType = std::getenv("XDG_SESSION_TYPE");
	return (waylandDisplay != nullptr && *waylandDisplay != '\0') || (sessionType != nullptr && std::strcmp(sessionType, "wayland") == 0);
}

} // namespace x11

namespace
{

/// How often the whole image is compared although XDamage reported nothing.
constexpr double FullCheckIntervalMs = 2000.0;

} // namespace

struct X11Capture::SharedMemory
{
	XShmSegmentInfo info{};
	bool attached = false;
};

X11Capture::X11Capture(int fps)
	:m_intervalTicks(static_cast<int64_t>(1000.0 / std::max(fps, 1) / clock::TicksToMs(1)))
{
}

X11Capture::~X11Capture()
{
	Close();
	Disconnect();
}

bool X11Capture::Connect(std::string& error)
{
	if (m_display != nullptr){
		return true;
	}
	m_display = XOpenDisplay(nullptr);
	if (m_display == nullptr){
		error = std::format("cannot open the X display '{}'", x11::DisplayName());
		return false;
	}
	m_root = DefaultRootWindow(m_display);

	int eventBase = 0;
	int errorBase = 0;
	m_hasXFixes = XFixesQueryExtension(m_display, &eventBase, &errorBase) != False;
	if (m_hasXFixes){
		int major = 4;
		int minor = 0;
		XFixesQueryVersion(m_display, &major, &minor);
	}
	m_hasShm = XShmQueryExtension(m_display) != False;
	int damageEventBase = 0;
	int damageErrorBase = 0;
	m_hasDamage = m_hasXFixes && XDamageQueryExtension(m_display, &damageEventBase, &damageErrorBase) != False;
	if (m_hasDamage){
		int major = 1;
		int minor = 1;
		XDamageQueryVersion(m_display, &major, &minor);
	}
	return true;
}

void X11Capture::Disconnect()
{
	if (m_display != nullptr){
		XCloseDisplay(m_display);
		m_display = nullptr;
	}
}

std::vector<OutputDescription> X11Capture::QueryOutputs()
{
	std::vector<OutputDescription> result;
	int count = 0;
	XRRMonitorInfo* monitors = XRRGetMonitors(m_display, m_root, True, &count);
	for (int i = 0; monitors != nullptr && i < count; ++i){
		const XRRMonitorInfo& monitor = monitors[i];
		char* name = XGetAtomName(m_display, monitor.name);
		OutputDescription output;
		output.deviceName = name != nullptr ? name : std::format("Monitor {}", i + 1);
		output.desktopRect = {monitor.x, monitor.y, monitor.x + monitor.width, monitor.y + monitor.height};
		output.primary = monitor.primary != 0;
		result.push_back(std::move(output));
		if (name != nullptr){
			XFree(name);
		}
	}
	if (monitors != nullptr){
		XRRFreeMonitors(monitors);
	}

	if (result.empty()){
		// No RandR 1.5: the whole screen.
		const int screen = DefaultScreen(m_display);
		OutputDescription output;
		output.deviceName = "Screen";
		output.desktopRect = {0, 0, DisplayWidth(m_display, screen), DisplayHeight(m_display, screen)};
		output.primary = true;
		result.push_back(std::move(output));
	}
	return result;
}

std::vector<OutputDescription> X11Capture::EnumerateOutputs()
{
	std::string error;
	if (x11::IsWaylandSession() || !Connect(error)){
		return {};
	}
	return QueryOutputs();
}

IScreenCapture::OpenResult X11Capture::Open(int monitorIndex, std::string& error)
{
	Close();

	if (x11::IsWaylandSession()){
		error = "Wayland session: an X client sees only the windows of Xwayland";
		return OpenResult::Unsupported;
	}
	if (x11::DisplayName().empty()){
		error = "no X display (DISPLAY is not set)";
		return OpenResult::Unsupported;
	}
	if (!Connect(error)){
		// The X server of the session may come up later.
		return OpenResult::Failed;
	}

	const int screen = DefaultScreen(m_display);
	const Visual* visual = DefaultVisual(m_display, screen);
	if (DefaultDepth(m_display, screen) < 24 || visual->red_mask != 0xFF0000 || visual->green_mask != 0x00FF00 || visual->blue_mask != 0x0000FF){
		error = std::format("unsupported pixel format (depth {})", DefaultDepth(m_display, screen));
		return OpenResult::Unsupported;
	}

	const std::vector<OutputDescription> outputs = QueryOutputs();
	if (monitorIndex < 0 || monitorIndex >= static_cast<int>(outputs.size())){
		error = std::format("Monitor {} not found ({} outputs)", monitorIndex, outputs.size());
		return OpenResult::Failed;
	}
	const OutputDescription& output = outputs[static_cast<size_t>(monitorIndex)];
	m_desktopRect = output.desktopRect;

	const bool shared = m_hasShm && CreateImage();
	m_frame.assign(static_cast<size_t>(Width()) * Height() * 4, 0);
	m_nextGrabTicks = clock::TicksNow();
	m_nextFullCheckTicks = m_nextGrabTicks;
	if (m_hasDamage && !m_damageUnreliable){
		CreateDamage();
	}

	// Once per change: the pipeline opens the capture again while no encoder starts.
	std::string description = std::format("Capturing {} of X display '{}' ({}x{} at {},{}, {}{})",
				output.deviceName, x11::DisplayName(), Width(), Height(), m_desktopRect.left, m_desktopRect.top,
				shared ? "shared memory" : "XGetImage", m_damage != 0 ? ", XDamage" : "");
	if (description != m_openedDescription){
		Log("{}", description);
		m_openedDescription = std::move(description);
	}
	return OpenResult::Opened;
}

bool X11Capture::CreateImage()
{
	const int screen = DefaultScreen(m_display);
	m_shm = std::make_unique<SharedMemory>();
	m_image = XShmCreateImage(m_display, DefaultVisual(m_display, screen), static_cast<unsigned>(DefaultDepth(m_display, screen)),
				ZPixmap, nullptr, &m_shm->info, static_cast<unsigned>(Width()), static_cast<unsigned>(Height()));
	if (m_image == nullptr || m_image->bits_per_pixel != 32){
		DestroyImage();
		return false;
	}

	m_shm->info.shmid = shmget(IPC_PRIVATE, static_cast<size_t>(m_image->bytes_per_line) * m_image->height, IPC_CREAT | 0600);
	if (m_shm->info.shmid < 0){
		DestroyImage();
		return false;
	}
	m_shm->info.shmaddr = static_cast<char*>(shmat(m_shm->info.shmid, nullptr, 0));
	m_image->data = m_shm->info.shmaddr;
	m_shm->info.readOnly = False;

	x11::t_lastError = 0;
	const bool attached = m_shm->info.shmaddr != reinterpret_cast<char*>(-1) && XShmAttach(m_display, &m_shm->info) != False;
	XSync(m_display, False);
	// Removed once both sides have detached; nothing is left behind if the helper crashes.
	shmctl(m_shm->info.shmid, IPC_RMID, nullptr);
	if (!attached || x11::t_lastError != 0){
		// E.g. a remote X server: no shared memory with it.
		DestroyImage();
		return false;
	}
	m_shm->attached = true;
	return true;
}

void X11Capture::DestroyImage()
{
	if (m_shm && m_shm->attached){
		XShmDetach(m_display, &m_shm->info);
		XSync(m_display, False);
	}
	if (m_image != nullptr){
		m_image->data = nullptr; // not allocated by Xlib
		XDestroyImage(m_image);
		m_image = nullptr;
	}
	if (m_shm && m_shm->info.shmaddr != nullptr && m_shm->info.shmaddr != reinterpret_cast<char*>(-1)){
		shmdt(m_shm->info.shmaddr);
	}
	m_shm.reset();
}

void X11Capture::CreateDamage()
{
	x11::t_lastError = 0;
	m_damage = XDamageCreate(m_display, m_root, XDamageReportNonEmpty);
	m_damageRegion = XFixesCreateRegion(m_display, nullptr, 0);
	XSync(m_display, False);
	if (x11::t_lastError != 0){
		DestroyDamage();
	}
}

void X11Capture::DestroyDamage()
{
	if (m_damage != 0){
		XDamageDestroy(m_display, m_damage);
		m_damage = 0;
	}
	if (m_damageRegion != 0){
		XFixesDestroyRegion(m_display, m_damageRegion);
		m_damageRegion = 0;
	}
	// Notifications still queued say nothing any more.
	while (m_display != nullptr && XPending(m_display) > 0){
		XEvent event;
		XNextEvent(m_display, &event);
	}
}

void X11Capture::CollectDamage(std::vector<Rect>& damaged)
{
	// The notifications only say that something changed; the region says where.
	while (XPending(m_display) > 0){
		XEvent event;
		XNextEvent(m_display, &event);
	}
	XDamageSubtract(m_display, m_damage, None, m_damageRegion);

	int count = 0;
	XRectangle* rectangles = XFixesFetchRegion(m_display, m_damageRegion, &count);
	Rect bounds{Width(), Height(), 0, 0};
	for (int i = 0; rectangles != nullptr && i < count; ++i){
		const XRectangle& rectangle = rectangles[i];
		Rect part{
			std::max(0, rectangle.x - m_desktopRect.left),
			std::max(0, rectangle.y - m_desktopRect.top),
			std::min(Width(), rectangle.x + rectangle.width - m_desktopRect.left),
			std::min(Height(), rectangle.y + rectangle.height - m_desktopRect.top)};
		if (part.Width() <= 0 || part.Height() <= 0){
			continue; // another monitor
		}
		damaged.push_back(part);
		bounds = {std::min(bounds.left, part.left), std::min(bounds.top, part.top), std::max(bounds.right, part.right), std::max(bounds.bottom, part.bottom)};
	}
	if (rectangles != nullptr){
		XFree(rectangles);
	}
	// Many small pieces (text scrolling, animations): one rectangle around them is cheaper.
	if (damaged.size() > 64){
		damaged.assign(1, bounds);
	}
}

void X11Capture::Close()
{
	DestroyDamage();
	DestroyImage();
	m_hasFrame = false;
	m_cursorSerial = 0;
	m_cursorVisible = false;
	m_cursorX = -1;
	m_cursorY = -1;
}

IScreenCapture::Result X11Capture::Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor)
{
	presentTicks = 0;
	if (m_display == nullptr || m_frame.empty()){
		return Result::Error;
	}

	int64_t now = clock::TicksNow();
	if (now < m_nextGrabTicks){
		const double waitMs = std::min(static_cast<double>(timeoutMs), clock::TicksToMs(m_nextGrabTicks - now));
		std::this_thread::sleep_for(std::chrono::microseconds(static_cast<int64_t>(waitMs * 1000.0)));
		now = clock::TicksNow();
	}
	ReadCursor(cursor);
	if (now < m_nextGrabTicks){
		return Result::NoNewFrame;
	}
	// Keep the cadence, but don't catch up after a pause.
	m_nextGrabTicks = std::max(m_nextGrabTicks + m_intervalTicks, now);

	bool changed = false;
	bool grabbed = false;
	if (m_damage != 0){
		std::vector<Rect> damaged;
		CollectDamage(damaged);
		const bool hadFrame = m_hasFrame;
		const bool fullCheck = !hadFrame || now >= m_nextFullCheckTicks;
		if (fullCheck){
			m_nextFullCheckTicks = now + static_cast<int64_t>(FullCheckIntervalMs / clock::TicksToMs(1));
			grabbed = Grab(nullptr, changed);
			if (grabbed && changed && damaged.empty() && hadFrame){
				// A change without damage (or one still on its way); several in a row: damage is not to be trusted here.
				if (++m_damageMisses >= 3){
					Log("XDamage misses changes of the screen: comparing every image instead");
					m_damageUnreliable = true;
					DestroyDamage();
				}
			}
			else if (!damaged.empty()){
				m_damageMisses = 0;
			}
		}
		else if (damaged.empty()){
			return Result::NoNewFrame;
		}
		else{
			grabbed = Grab(&damaged, changed);
		}
	}
	else{
		grabbed = Grab(nullptr, changed);
	}
	if (!grabbed){
		// Mostly a new screen layout (RandR): the monitor is outside the screen now.
		return Result::AccessLost;
	}
	if (!changed){
		return Result::NoNewFrame;
	}
	presentTicks = now;
	return Result::NewFrame;
}

bool X11Capture::Grab(const std::vector<Rect>* damaged, bool& changed)
{
	XImage* image = m_image;
	if (image != nullptr){
		if (!XShmGetImage(m_display, m_root, image, m_desktopRect.left, m_desktopRect.top, AllPlanes)){
			return false;
		}
	}
	else{
		x11::t_lastError = 0;
		image = XGetImage(m_display, m_root, m_desktopRect.left, m_desktopRect.top,
					static_cast<unsigned>(Width()), static_cast<unsigned>(Height()), AllPlanes, ZPixmap);
		if (image == nullptr){
			return false;
		}
		if (image->bits_per_pixel != 32){
			XDestroyImage(image);
			return false;
		}
	}

	const size_t frameRowBytes = static_cast<size_t>(Width()) * 4;
	const bool everything = !m_hasFrame;
	changed = everything;
	const Rect whole{0, 0, Width(), Height()};
	const std::vector<Rect> wholeList{whole};
	const std::vector<Rect>& parts = damaged != nullptr && !everything ? *damaged : wholeList;
	for (const Rect& part : parts){
		const size_t offset = static_cast<size_t>(part.left) * 4;
		const size_t bytes = static_cast<size_t>(part.Width()) * 4;
		for (int y = part.top; y < part.bottom; ++y){
			const char* source = image->data + static_cast<size_t>(y) * image->bytes_per_line + offset;
			uint8_t* target = m_frame.data() + static_cast<size_t>(y) * frameRowBytes + offset;
			if (everything || std::memcmp(target, source, bytes) != 0){
				std::memcpy(target, source, bytes);
				changed = true;
			}
		}
	}
	m_hasFrame = true;

	if (image != m_image){
		XDestroyImage(image);
	}
	return true;
}

CpuFrame X11Capture::LatestCpuFrame()
{
	if (!m_hasFrame){
		return {};
	}
	return {m_frame.data(), Width(), Height(), Width() * 4};
}

void X11Capture::ReadCursor(CursorUpdate& cursor)
{
	int rootX = 0;
	int rootY = 0;
	XFixesCursorImage* image = m_hasXFixes ? XFixesGetCursorImage(m_display) : nullptr;
	if (image != nullptr){
		rootX = image->x;
		rootY = image->y;
	}
	else{
		Window root = 0;
		Window child = 0;
		int windowX = 0;
		int windowY = 0;
		unsigned mask = 0;
		if (!XQueryPointer(m_display, m_root, &root, &child, &rootX, &rootY, &windowX, &windowY, &mask)){
			return;
		}
	}

	const int x = rootX - m_desktopRect.left;
	const int y = rootY - m_desktopRect.top;
	const bool visible = x >= 0 && y >= 0 && x < Width() && y < Height();
	if (visible != m_cursorVisible || (visible && (x != m_cursorX || y != m_cursorY))){
		cursor.positionChanged = true;
		cursor.visible = visible;
		cursor.x = x;
		cursor.y = y;
		m_cursorVisible = visible;
		m_cursorX = x;
		m_cursorY = y;
	}

	if (image == nullptr){
		return;
	}
	if (visible && image->cursor_serial != m_cursorSerial && image->width > 0 && image->height > 0 && image->width <= 256 && image->height <= 256){
		m_cursorSerial = image->cursor_serial;
		cursor.shapeChanged = true;
		cursor.width = image->width;
		cursor.height = image->height;
		cursor.hotX = image->xhot;
		cursor.hotY = image->yhot;
		const size_t count = static_cast<size_t>(image->width) * image->height;
		cursor.rgba.resize(count * 4);
		for (size_t i = 0; i < count; ++i){
			// ARGB, premultiplied, in the low 32 bits of an unsigned long.
			const unsigned long pixel = image->pixels[i];
			const unsigned alpha = (pixel >> 24) & 0xFF;
			const auto unpremultiply = [alpha](unsigned long value) {
				return static_cast<uint8_t>(alpha == 0 ? 0 : std::min<unsigned long>(255, value * 255 / alpha));
			};
			uint8_t* target = &cursor.rgba[i * 4];
			target[0] = unpremultiply((pixel >> 16) & 0xFF);
			target[1] = unpremultiply((pixel >> 8) & 0xFF);
			target[2] = unpremultiply(pixel & 0xFF);
			target[3] = static_cast<uint8_t>(alpha);
		}
	}
	XFree(image);
}

} // namespace desktophost
