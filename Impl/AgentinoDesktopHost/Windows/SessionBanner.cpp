#include "SessionBanner.h"

#include "Ui.h"
#include "WinText.h"

#include "../Strings.h"

#include <algorithm>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace desktophost
{

namespace
{

constexpr wchar_t ClassName[] = L"AgentinoDesktopHostBanner";
constexpr int DisconnectId = 100;
constexpr COLORREF BackgroundColor = RGB(255, 200, 61);
constexpr COLORREF BorderColor = RGB(201, 143, 0);
constexpr COLORREF TextColor = RGB(32, 32, 32);

// Layout at 96 DPI.
constexpr int Height = 40;
constexpr int Padding = 14;
constexpr int ButtonWidth = 110;
constexpr int ButtonHeight = 28;

} // namespace

SessionBanner::SessionBanner(std::string operatorName, DisconnectHandler handler)
	:m_operatorName(std::move(operatorName)),
	m_handler(std::move(handler))
{
}

SessionBanner::~SessionBanner()
{
	if (m_window != nullptr){
		SetWindowLongPtrW(m_window, GWLP_USERDATA, 0);
		DestroyWindow(m_window);
	}
	if (m_font != nullptr){
		DeleteObject(m_font);
	}
	if (m_background != nullptr){
		DeleteObject(m_background);
	}
}

bool SessionBanner::Show()
{
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW windowClass = {sizeof(windowClass)};
	if (!GetClassInfoExW(instance, ClassName, &windowClass)){
		windowClass.lpfnWndProc = WindowProc;
		windowClass.hInstance = instance;
		windowClass.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
		windowClass.lpszClassName = ClassName;
		if (RegisterClassExW(&windowClass) == 0){
			return false;
		}
	}

	m_dpi = ui::PrimaryMonitorDpi();
	m_font = ui::CreateMessageFont(m_dpi, true);
	m_background = CreateSolidBrush(BackgroundColor);

	m_window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, ClassName, L"Agentino", WS_POPUP,
				0, 0, 100, 100, nullptr, nullptr, instance, this);
	if (m_window == nullptr){
		return false;
	}
	m_button = CreateWindowExW(0, L"BUTTON", Widen(Strings::Get().disconnect).c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
				0, 0, 10, 10, m_window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(DisconnectId)), instance, nullptr);
	SendMessageW(m_button, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), FALSE);

	// Windows 10 2004+; older systems show the banner in the stream, which is harmless.
	SetWindowDisplayAffinity(m_window, WDA_EXCLUDEFROMCAPTURE);

	Layout();
	ShowWindow(m_window, SW_SHOWNOACTIVATE);
	return true;
}

void SessionBanner::SetConnected(bool connected)
{
	if (m_connected == connected){
		return;
	}
	m_connected = connected;
	if (m_window != nullptr){
		Layout();
	}
}

std::wstring SessionBanner::Text() const
{
	const Strings& strings = Strings::Get();
	const std::string operatorName = m_operatorName.empty() ? strings.unknownOperator : m_operatorName;
	return Widen(Format(m_connected ? strings.bannerText : strings.bannerWaiting, "{operator}", operatorName));
}

void SessionBanner::Layout()
{
	auto scale = [this](int value) { return ui::Scale(value, m_dpi); };
	const std::wstring text = Text();
	const int textWidth = ui::MeasureTextWidth(m_font, text.c_str());
	const int width = scale(Padding) + textWidth + scale(Padding) + scale(ButtonWidth) + scale(Padding) / 2;
	const int height = scale(Height);

	// Keep the position once shown (the user may have moved the banner), only resize.
	RECT current = {};
	const bool visible = IsWindowVisible(m_window) != FALSE;
	if (visible){
		GetWindowRect(m_window, &current);
		SetWindowPos(m_window, HWND_TOPMOST, current.left, current.top, width, height, SWP_NOACTIVATE);
	}
	else{
		const RECT work = ui::PrimaryWorkArea();
		SetWindowPos(m_window, HWND_TOPMOST, work.left + (work.right - work.left - width) / 2, work.top, width, height, SWP_NOACTIVATE);
	}
	const int buttonHeight = scale(ButtonHeight);
	SetWindowPos(m_button, nullptr, width - scale(Padding) / 2 - scale(ButtonWidth), (height - buttonHeight) / 2,
				scale(ButtonWidth), buttonHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	InvalidateRect(m_window, nullptr, TRUE);
}

LRESULT CALLBACK SessionBanner::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE){
		auto* self = static_cast<SessionBanner*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
		self->m_window = window;
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}
	auto* self = reinterpret_cast<SessionBanner*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	if (self == nullptr){
		return DefWindowProcW(window, message, wParam, lParam);
	}
	return self->HandleMessage(message, wParam, lParam);
}

LRESULT SessionBanner::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message){
	case WM_COMMAND:
		if (LOWORD(wParam) == DisconnectId && m_handler){
			DisconnectHandler handler = m_handler; // may destroy this object
			handler();
			return 0;
		}
		break;
	case WM_NCHITTEST:{
		// Drag by any point outside the button.
		const LRESULT hit = DefWindowProcW(m_window, message, wParam, lParam);
		return hit == HTCLIENT ? HTCAPTION : hit;
	}
	case WM_PAINT:{
		PAINTSTRUCT paint;
		HDC dc = BeginPaint(m_window, &paint);
		RECT rect;
		GetClientRect(m_window, &rect);
		FillRect(dc, &rect, m_background);

		HBRUSH border = CreateSolidBrush(BorderColor);
		FrameRect(dc, &rect, border);
		DeleteObject(border);

		HGDIOBJ oldFont = SelectObject(dc, m_font);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, TextColor);
		RECT textRect = rect;
		textRect.left += ui::Scale(Padding, m_dpi);
		const std::wstring text = Text();
		DrawTextW(dc, text.c_str(), -1, &textRect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
		SelectObject(dc, oldFont);
		EndPaint(m_window, &paint);
		return 0;
	}
	case WM_ERASEBKGND:
		return 1;
	case WM_CLOSE:
		return 0; // Alt+F4 must not hide the indicator; "Disconnect" ends the session
	}
	return DefWindowProcW(m_window, message, wParam, lParam);
}

} // namespace desktophost
