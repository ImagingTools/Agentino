#include "ConfirmWindow.h"

#include "Ui.h"
#include "WinText.h"

#include "../Strings.h"

namespace desktophost
{

namespace
{

constexpr wchar_t ClassName[] = L"AgentinoDesktopHostConfirm";
constexpr int AllowId = 100;
constexpr int DenyId = IDCANCEL; // Escape and the close button land here as well
constexpr UINT_PTR CountdownTimer = 1;

// Layout at 96 DPI.
constexpr int ClientWidth = 460;
constexpr int Margin = 22;
constexpr int ButtonWidth = 130;
constexpr int ButtonHeight = 32;
constexpr int Gap = 10;

} // namespace

ConfirmWindow::ConfirmWindow(std::string operatorName, bool viewOnly, int timeoutSec, ResultHandler handler)
	:m_operatorName(std::move(operatorName)),
	m_viewOnly(viewOnly),
	m_timeoutSec(timeoutSec),
	m_handler(std::move(handler)),
	m_secondsLeft(timeoutSec)
{
}

ConfirmWindow::~ConfirmWindow()
{
	m_finished = true; // destroying the window is not an answer
	Close();
	if (m_font != nullptr){
		DeleteObject(m_font);
	}
	if (m_headingFont != nullptr){
		DeleteObject(m_headingFont);
	}
	if (m_background != nullptr){
		DeleteObject(m_background);
	}
}

bool ConfirmWindow::Show()
{
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW windowClass = {sizeof(windowClass)};
	if (!GetClassInfoExW(instance, ClassName, &windowClass)){
		windowClass.lpfnWndProc = WindowProc;
		windowClass.hInstance = instance;
		windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		windowClass.hIcon = LoadIconW(nullptr, IDI_QUESTION);
		windowClass.lpszClassName = ClassName;
		if (RegisterClassExW(&windowClass) == 0){
			return false;
		}
	}

	const UINT dpi = ui::PrimaryMonitorDpi();
	m_font = ui::CreateMessageFont(dpi);
	m_headingFont = ui::CreateMessageFont(dpi, true, 130);
	m_background = CreateSolidBrush(GetSysColor(COLOR_WINDOW));

	const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
	const DWORD exStyle = WS_EX_TOPMOST | WS_EX_APPWINDOW | WS_EX_DLGMODALFRAME;
	m_window = CreateWindowExW(exStyle, ClassName, Widen(Strings::Get().confirmTitle).c_str(), style,
				0, 0, 100, 100, nullptr, nullptr, instance, this);
	if (m_window == nullptr){
		return false;
	}
	CreateControls();

	ShowWindow(m_window, SW_SHOWNORMAL);
	SetFocus(m_denyButton);
	MessageBeep(MB_ICONQUESTION);
	// Started by a service: the process usually has no right to take the foreground.
	if (!SetForegroundWindow(m_window)){
		FLASHWINFO flash = {sizeof(flash), m_window, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0};
		FlashWindowEx(&flash);
	}
	SetTimer(m_window, CountdownTimer, 1000, nullptr);
	return true;
}

void ConfirmWindow::Close()
{
	if (m_window != nullptr){
		KillTimer(m_window, CountdownTimer);
		const HWND window = m_window;
		m_window = nullptr;
		SetWindowLongPtrW(window, GWLP_USERDATA, 0); // no more messages to this object
		DestroyWindow(window);
	}
}

void ConfirmWindow::CreateControls()
{
	const Strings& strings = Strings::Get();
	const UINT dpi = ui::PrimaryMonitorDpi();
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	auto scale = [dpi](int value) { return ui::Scale(value, dpi); };

	const std::string operatorName = m_operatorName.empty() ? strings.unknownOperator : m_operatorName;
	const int width = scale(ClientWidth);
	const int textWidth = width - 2 * scale(Margin);
	const std::wstring text = ui::WrapText(m_font, Widen(Format(m_viewOnly ? strings.confirmView : strings.confirmControl, "{operator}", operatorName)), textWidth);
	const std::wstring headingText = ui::WrapText(m_headingFont, Widen(strings.confirmHeading), textWidth);
	const int headingHeight = ui::MeasureTextHeight(m_headingFont, headingText.c_str(), textWidth);
	const int textHeight = ui::MeasureTextHeight(m_font, text.c_str(), textWidth);

	int y = scale(Margin);
	HWND heading = CreateWindowExW(0, L"STATIC", headingText.c_str(), WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
				scale(Margin), y, textWidth, headingHeight, m_window, nullptr, instance, nullptr);
	SendMessageW(heading, WM_SETFONT, reinterpret_cast<WPARAM>(m_headingFont), FALSE);
	y += headingHeight + scale(12);

	HWND label = CreateWindowExW(0, L"STATIC", text.c_str(), WS_CHILD | WS_VISIBLE | SS_NOPREFIX,
				scale(Margin), y, textWidth, textHeight, m_window, nullptr, instance, nullptr);
	SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), FALSE);
	y += textHeight + scale(Margin);

	const int buttonWidth = scale(ButtonWidth);
	const int buttonHeight = scale(ButtonHeight);
	const int denyX = width - scale(Margin) - buttonWidth;
	const int allowX = denyX - scale(Gap) - buttonWidth;

	HWND allow = CreateWindowExW(0, L"BUTTON", Widen(strings.allow).c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
				allowX, y, buttonWidth, buttonHeight, m_window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(AllowId)), instance, nullptr);
	SendMessageW(allow, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), FALSE);

	m_denyButton = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
				denyX, y, buttonWidth, buttonHeight, m_window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(DenyId)), instance, nullptr);
	SendMessageW(m_denyButton, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), FALSE);
	UpdateCountdown();
	y += buttonHeight + scale(Margin);

	// Window size from the client size, centered on the primary work area.
	RECT rect = {0, 0, width, y};
	AdjustWindowRectExForDpi(&rect, static_cast<DWORD>(GetWindowLongPtrW(m_window, GWL_STYLE)), FALSE,
				static_cast<DWORD>(GetWindowLongPtrW(m_window, GWL_EXSTYLE)), dpi);
	const RECT work = ui::PrimaryWorkArea();
	const int windowWidth = rect.right - rect.left;
	const int windowHeight = rect.bottom - rect.top;
	SetWindowPos(m_window, HWND_TOPMOST,
				work.left + (work.right - work.left - windowWidth) / 2,
				work.top + (work.bottom - work.top - windowHeight) / 2,
				windowWidth, windowHeight, SWP_NOACTIVATE);
}

void ConfirmWindow::UpdateCountdown()
{
	const std::wstring text = Widen(Format(Strings::Get().deny, "{seconds}", std::to_string(m_secondsLeft)));
	SetWindowTextW(m_denyButton, text.c_str());
}

void ConfirmWindow::Finish(Result result)
{
	if (m_finished){
		return;
	}
	m_finished = true;
	if (m_window != nullptr){
		KillTimer(m_window, CountdownTimer);
		ShowWindow(m_window, SW_HIDE);
	}
	// The handler may destroy this object: nothing after the call.
	ResultHandler handler = m_handler;
	handler(result);
}

LRESULT CALLBACK ConfirmWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE){
		auto* self = static_cast<ConfirmWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
		self->m_window = window;
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}
	auto* self = reinterpret_cast<ConfirmWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	if (self == nullptr){
		return DefWindowProcW(window, message, wParam, lParam);
	}
	return self->HandleMessage(message, wParam, lParam);
}

LRESULT ConfirmWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message){
	case WM_COMMAND:
		switch (LOWORD(wParam)){
		case AllowId:
			Finish(Result::Allowed);
			return 0;
		case DenyId:
		case IDOK: // Enter outside of a button: the default answer
			Finish(Result::Denied);
			return 0;
		}
		break;
	case WM_TIMER:
		if (wParam == CountdownTimer){
			if (--m_secondsLeft <= 0){
				Finish(Result::TimedOut);
			}
			else{
				UpdateCountdown();
			}
			return 0;
		}
		break;
	case WM_CTLCOLORSTATIC:
		SetBkColor(reinterpret_cast<HDC>(wParam), GetSysColor(COLOR_WINDOW));
		SetTextColor(reinterpret_cast<HDC>(wParam), GetSysColor(COLOR_WINDOWTEXT));
		return reinterpret_cast<LRESULT>(m_background);
	case WM_ERASEBKGND:{
		RECT rect;
		GetClientRect(m_window, &rect);
		FillRect(reinterpret_cast<HDC>(wParam), &rect, m_background);
		return 1;
	}
	case WM_CLOSE:
		Finish(Result::Denied);
		return 0;
	}
	return DefWindowProcW(m_window, message, wParam, lParam);
}

} // namespace desktophost
