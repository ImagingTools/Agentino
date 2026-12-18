#pragma once

#include <windows.h>

#include <string>

namespace desktophost::ui
{

inline int Scale(int value, UINT dpi)
{
	return MulDiv(value, static_cast<int>(dpi), 96);
}

/// Windows message font for \p dpi, optionally bold and enlarged.
inline HFONT CreateMessageFont(UINT dpi, bool bold = false, int percent = 100)
{
	NONCLIENTMETRICSW metrics = {sizeof(metrics)};
	if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)){
		return static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
	}
	LOGFONTW font = metrics.lfMessageFont;
	font.lfHeight = MulDiv(font.lfHeight, percent, 100);
	if (bold){
		font.lfWeight = FW_SEMIBOLD;
	}
	return CreateFontIndirectW(&font);
}

/// DPI of the primary monitor: the windows of the helper are placed there.
inline UINT PrimaryMonitorDpi()
{
	HDC screen = GetDC(nullptr);
	const UINT dpi = static_cast<UINT>(GetDeviceCaps(screen, LOGPIXELSX));
	ReleaseDC(nullptr, screen);
	return dpi;
}

inline RECT PrimaryWorkArea()
{
	MONITORINFO info = {sizeof(info)};
	GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
	return info.rcWork;
}

/**
	\p text with line breaks between words so that no line is wider than \p width.
	The static control's own wrapping broke Cyrillic words in the middle.
*/
inline std::wstring WrapText(HFONT font, const std::wstring& text, int width)
{
	HDC dc = GetDC(nullptr);
	HGDIOBJ old = SelectObject(dc, font);
	auto lineWidth = [dc](const std::wstring& line) {
		SIZE size = {};
		GetTextExtentPoint32W(dc, line.c_str(), static_cast<int>(line.size()), &size);
		return static_cast<int>(size.cx);
	};

	std::wstring result;
	std::wstring line;
	size_t start = 0;
	while (start <= text.size()){
		size_t end = text.find(L' ', start);
		if (end == std::wstring::npos){
			end = text.size();
		}
		const std::wstring word = text.substr(start, end - start);
		const std::wstring candidate = line.empty() ? word : line + L' ' + word;
		if (!line.empty() && lineWidth(candidate) > width){
			result += line + L'\n';
			line = word;
		}
		else{
			line = candidate;
		}
		start = end + 1;
	}
	result += line;

	SelectObject(dc, old);
	ReleaseDC(nullptr, dc);
	return result;
}

/// Height of \p text (lines already broken) in \p font.
inline int MeasureTextHeight(HFONT font, const wchar_t* text, int width)
{
	HDC dc = GetDC(nullptr);
	HGDIOBJ old = SelectObject(dc, font);
	RECT rect = {0, 0, width, 0};
	DrawTextW(dc, text, -1, &rect, DT_CALCRECT | DT_NOPREFIX);
	SelectObject(dc, old);
	ReleaseDC(nullptr, dc);
	return rect.bottom - rect.top;
}

inline int MeasureTextWidth(HFONT font, const wchar_t* text)
{
	HDC dc = GetDC(nullptr);
	HGDIOBJ old = SelectObject(dc, font);
	RECT rect = {0, 0, 0, 0};
	DrawTextW(dc, text, -1, &rect, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
	SelectObject(dc, old);
	ReleaseDC(nullptr, dc);
	return rect.right - rect.left;
}

} // namespace desktophost::ui
