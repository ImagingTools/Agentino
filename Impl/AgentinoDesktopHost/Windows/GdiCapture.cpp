#include "GdiCapture.h"

#include "InputDesktop.h"
#include "WinText.h"

#include "../Clock.h"
#include "../Log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <thread>

namespace desktophost
{

namespace
{

struct MonitorEntry
{
	std::wstring device;
	RECT rect{};
	bool primary = false;
};

BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM context)
{
	MONITORINFOEXW info{};
	info.cbSize = sizeof(info);
	if (GetMonitorInfoW(monitor, &info)){
		auto* entries = reinterpret_cast<std::vector<MonitorEntry>*>(context);
		entries->push_back({info.szDevice, info.rcMonitor, (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
	}
	return TRUE;
}

std::vector<MonitorEntry> Monitors()
{
	std::vector<MonitorEntry> result;
	EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&result));
	return result;
}

/// Name of the graphics adapter that drives the display device, e.g. \\.\DISPLAY1.
std::string AdapterName(const std::wstring& device)
{
	DISPLAY_DEVICEW display{};
	display.cb = sizeof(display);
	for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &display, 0); ++i){
		if (device == display.DeviceName){
			return Narrow(display.DeviceString);
		}
		display.cb = sizeof(display);
	}
	return {};
}

Rect ToRect(const RECT& rect)
{
	return {rect.left, rect.top, rect.right, rect.bottom};
}

/// 32-bit top-down DIB section.
HBITMAP CreateBitmap32(HDC dc, int width, int height, uint8_t*& bits)
{
	BITMAPINFO info{};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = width;
	info.bmiHeader.biHeight = -height;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void* pixels = nullptr;
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
	bits = static_cast<uint8_t*>(pixels);
	return bitmap;
}

} // namespace

GdiCapture::GdiCapture(int fps)
	:m_intervalTicks(static_cast<int64_t>(1000.0 / std::max(fps, 1) / clock::TicksToMs(1)))
{
}

GdiCapture::~GdiCapture()
{
	Close();
}

std::vector<OutputDescription> GdiCapture::EnumerateOutputs()
{
	std::vector<OutputDescription> result;
	for (const MonitorEntry& monitor : Monitors()){
		result.push_back({AdapterName(monitor.device), Narrow(monitor.device), ToRect(monitor.rect), monitor.primary});
	}
	return result;
}

IScreenCapture::OpenResult GdiCapture::Open(int monitorIndex, std::string& error)
{
	Close();

	// The logon, lock or UAC screen is drawn only on its own desktop.
	if (!inputdesktop::AttachThread()){
		error = "the input desktop cannot be opened";
		return OpenResult::Failed;
	}
	m_desktopName = inputdesktop::Name();

	const std::vector<MonitorEntry> monitors = Monitors();
	if (monitors.empty()){
		error = "no monitors";
		return OpenResult::Unsupported;
	}
	if (monitorIndex < 0 || monitorIndex >= static_cast<int>(monitors.size())){
		error = std::format("Monitor {} not found ({} outputs)", monitorIndex, monitors.size());
		return OpenResult::Failed;
	}
	m_desktopRect = ToRect(monitors[static_cast<size_t>(monitorIndex)].rect);

	m_screenDc = GetDC(nullptr);
	m_memoryDc = m_screenDc != nullptr ? CreateCompatibleDC(m_screenDc) : nullptr;
	m_bitmap = m_memoryDc != nullptr ? CreateBitmap32(m_memoryDc, Width(), Height(), m_bits) : nullptr;
	if (m_bitmap == nullptr){
		error = std::format("cannot create the image of the screen: error {}", GetLastError());
		Close();
		return OpenResult::Failed;
	}
	m_previousBitmap = SelectObject(m_memoryDc, m_bitmap);

	m_frame.assign(static_cast<size_t>(Width()) * Height() * 4, 0);
	m_nextGrabTicks = clock::TicksNow();
	m_nextDesktopCheckTicks = m_nextGrabTicks;
	// Once per change: the pipeline opens the capture again while no encoder starts.
	std::string description = std::format("Capturing {} with GDI ({}x{} at {},{})", Narrow(monitors[static_cast<size_t>(monitorIndex)].device),
				Width(), Height(), m_desktopRect.left, m_desktopRect.top);
	if (description != m_openedDescription){
		Log("{}", description);
		m_openedDescription = std::move(description);
	}
	return OpenResult::Opened;
}

void GdiCapture::Close()
{
	if (m_memoryDc != nullptr){
		if (m_previousBitmap != nullptr){
			SelectObject(m_memoryDc, m_previousBitmap);
		}
		DeleteDC(m_memoryDc);
	}
	if (m_bitmap != nullptr){
		DeleteObject(m_bitmap);
	}
	if (m_screenDc != nullptr){
		ReleaseDC(nullptr, m_screenDc);
	}
	m_memoryDc = nullptr;
	m_bitmap = nullptr;
	m_previousBitmap = nullptr;
	m_screenDc = nullptr;
	m_bits = nullptr;
	m_hasFrame = false;
	m_cursorHandle = nullptr;
	m_cursorVisible = false;
	m_cursorX = -1;
	m_cursorY = -1;
}

IScreenCapture::Result GdiCapture::Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor)
{
	presentTicks = 0;
	if (m_bitmap == nullptr){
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

	if (now >= m_nextDesktopCheckTicks){
		m_nextDesktopCheckTicks = now + m_intervalTicks * 8;
		if (inputdesktop::Name() != m_desktopName){
			return Result::AccessLost;
		}
	}

	bool changed = false;
	if (!Grab(changed)){
		return Result::AccessLost;
	}
	if (!changed){
		return Result::NoNewFrame;
	}
	presentTicks = now;
	return Result::NewFrame;
}

bool GdiCapture::Grab(bool& changed)
{
	// CAPTUREBLT: layered windows too (most of the modern ones).
	if (!BitBlt(m_memoryDc, 0, 0, Width(), Height(), m_screenDc, m_desktopRect.left, m_desktopRect.top, SRCCOPY | CAPTUREBLT)){
		return false;
	}
	GdiFlush();

	const size_t size = m_frame.size();
	changed = !m_hasFrame || std::memcmp(m_frame.data(), m_bits, size) != 0;
	if (changed){
		std::memcpy(m_frame.data(), m_bits, size);
		m_hasFrame = true;
	}
	return true;
}

CpuFrame GdiCapture::LatestCpuFrame()
{
	if (!m_hasFrame){
		return {};
	}
	return {m_frame.data(), Width(), Height(), Width() * 4};
}

void GdiCapture::ReadCursor(CursorUpdate& cursor)
{
	CURSORINFO info{};
	info.cbSize = sizeof(info);
	if (!GetCursorInfo(&info)){
		return;
	}

	const bool showing = (info.flags & CURSOR_SHOWING) != 0;
	const int x = info.ptScreenPos.x - m_desktopRect.left;
	const int y = info.ptScreenPos.y - m_desktopRect.top;
	const bool visible = showing && x >= 0 && y >= 0 && x < Width() && y < Height();
	if (visible != m_cursorVisible || (visible && (x != m_cursorX || y != m_cursorY))){
		cursor.positionChanged = true;
		cursor.visible = visible;
		cursor.x = x;
		cursor.y = y;
		m_cursorVisible = visible;
		m_cursorX = x;
		m_cursorY = y;
	}

	if (visible && info.hCursor != nullptr && info.hCursor != m_cursorHandle){
		if (ReadCursorShape(info.hCursor, cursor)){
			m_cursorHandle = info.hCursor;
		}
	}
}

bool GdiCapture::ReadCursorShape(HCURSOR handle, CursorUpdate& cursor)
{
	ICONINFO icon{};
	if (!GetIconInfo(handle, &icon)){
		return false;
	}
	BITMAP mask{};
	BITMAP color{};
	GetObjectW(icon.hbmMask, sizeof(mask), &mask);
	const bool hasColor = icon.hbmColor != nullptr && GetObjectW(icon.hbmColor, sizeof(color), &color) != 0;
	const int width = hasColor ? color.bmWidth : mask.bmWidth;
	const int height = hasColor ? color.bmHeight : mask.bmHeight / 2;
	if (icon.hbmMask != nullptr){
		DeleteObject(icon.hbmMask);
	}
	if (icon.hbmColor != nullptr){
		DeleteObject(icon.hbmColor);
	}
	if (width <= 0 || height <= 0 || width > 256 || height > 256){
		return false;
	}

	// Drawn once on black and once on white: the difference gives the transparency, so color,
	// alpha-blended and monochrome cursors all come out the same way.
	HDC dc = CreateCompatibleDC(m_screenDc);
	uint8_t* onBlack = nullptr;
	uint8_t* onWhite = nullptr;
	HBITMAP black = CreateBitmap32(dc, width, height, onBlack);
	HBITMAP white = CreateBitmap32(dc, width, height, onWhite);
	bool result = false;
	if (dc != nullptr && black != nullptr && white != nullptr){
		const size_t size = static_cast<size_t>(width) * height * 4;
		const HGDIOBJ previous = SelectObject(dc, black);
		std::memset(onBlack, 0x00, size);
		DrawIconEx(dc, 0, 0, handle, width, height, 0, nullptr, DI_NORMAL);
		SelectObject(dc, white);
		std::memset(onWhite, 0xFF, size);
		DrawIconEx(dc, 0, 0, handle, width, height, 0, nullptr, DI_NORMAL);
		SelectObject(dc, previous);
		GdiFlush();

		cursor.shapeChanged = true;
		cursor.width = width;
		cursor.height = height;
		cursor.hotX = static_cast<int>(icon.xHotspot);
		cursor.hotY = static_cast<int>(icon.yHotspot);
		cursor.rgba.assign(size, 0);
		for (size_t i = 0; i < size; i += 4){
			uint8_t* target = &cursor.rgba[i];
			const int difference = std::max({onWhite[i] - onBlack[i], onWhite[i + 1] - onBlack[i + 1], onWhite[i + 2] - onBlack[i + 2]});
			if (difference < 0){
				// Inverts the screen: can't be shown in a CSS cursor, drawn black (as with DXGI).
				target[3] = 0xFF;
				continue;
			}
			const int alpha = 255 - difference;
			if (alpha == 0){
				continue;
			}
			// Color on black is premultiplied by alpha.
			target[0] = static_cast<uint8_t>(std::min(255, onBlack[i + 2] * 255 / alpha));
			target[1] = static_cast<uint8_t>(std::min(255, onBlack[i + 1] * 255 / alpha));
			target[2] = static_cast<uint8_t>(std::min(255, onBlack[i] * 255 / alpha));
			target[3] = static_cast<uint8_t>(alpha);
		}
		result = true;
	}
	if (black != nullptr){
		DeleteObject(black);
	}
	if (white != nullptr){
		DeleteObject(white);
	}
	if (dc != nullptr){
		DeleteDC(dc);
	}
	return result;
}

} // namespace desktophost
