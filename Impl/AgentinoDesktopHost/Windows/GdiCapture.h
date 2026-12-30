#pragma once

#include "../Platform.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace desktophost
{

/**
	Screen capture with GDI (BitBlt): slower than Desktop Duplication, but it works where that
	does not (no WDDM driver, some virtual machines and remote sessions). Polls the screen at
	the frame rate and reports a new image only when it changed. The cursor is read with
	GetCursorInfo and drawn into RGBA for the viewer.

	Open() attaches the thread to the input desktop (see InputDesktop); a switch of the input
	desktop is reported as AccessLost.
*/
class GdiCapture: public IScreenCapture
{
public:
	explicit GdiCapture(int fps);
	~GdiCapture() override;

	// reimplemented (IScreenCapture)
	std::string Name() const override { return "GDI"; }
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
	bool Grab(bool& changed);
	void ReadCursor(CursorUpdate& cursor);
	bool ReadCursorShape(HCURSOR handle, CursorUpdate& cursor);

	const int64_t m_intervalTicks;

	Rect m_desktopRect;
	std::string m_openedDescription; ///< Logged by the last Open().
	std::wstring m_desktopName;
	HDC m_screenDc = nullptr;
	HDC m_memoryDc = nullptr;
	HBITMAP m_bitmap = nullptr;
	HGDIOBJ m_previousBitmap = nullptr;
	uint8_t* m_bits = nullptr; ///< Pixels of m_bitmap, top-down BGRX.

	std::vector<uint8_t> m_frame; ///< The latest image that was reported.
	bool m_hasFrame = false;
	int64_t m_nextGrabTicks = 0;
	int64_t m_nextDesktopCheckTicks = 0;

	HCURSOR m_cursorHandle = nullptr;
	bool m_cursorVisible = false;
	int m_cursorX = -1;
	int m_cursorY = -1;
};

} // namespace desktophost
