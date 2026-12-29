#include "WinMainLoop.h"

#include <memory>

namespace desktophost
{

namespace
{

constexpr wchar_t ClassName[] = L"AgentinoDesktopHostController";
constexpr UINT WM_APP_TASK = WM_APP + 1; // lParam: std::function<void()>*, owned by the receiver
constexpr UINT_PTR TimerId = 1;

} // namespace

WinMainLoop::WinMainLoop(std::function<void()> endSession)
	:m_endSession(std::move(endSession))
{
}

WinMainLoop::~WinMainLoop()
{
	if (m_window != nullptr){
		KillTimer(m_window, TimerId);
		DestroyWindow(m_window);
		m_window = nullptr;
	}
	// Tasks posted after the end of the loop
	MSG message;
	while (PeekMessageW(&message, nullptr, WM_APP_TASK, WM_APP_TASK, PM_REMOVE)){
		delete reinterpret_cast<std::function<void()>*>(message.lParam);
	}
}

bool WinMainLoop::Create()
{
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW windowClass = {sizeof(windowClass)};
	windowClass.lpfnWndProc = WindowProc;
	windowClass.hInstance = instance;
	windowClass.lpszClassName = ClassName;
	if (RegisterClassExW(&windowClass) == 0){
		return false;
	}
	// A hidden top-level window rather than a message-only one: only top-level windows
	// get WM_QUERYENDSESSION / WM_ENDSESSION on log off.
	m_window = CreateWindowExW(WS_EX_TOOLWINDOW, ClassName, L"AgentinoDesktopHost", WS_POPUP,
				0, 0, 0, 0, nullptr, nullptr, instance, this);
	return m_window != nullptr;
}

void WinMainLoop::SetDialogWindow(HWND window)
{
	m_dialog = window;
}

void WinMainLoop::Post(std::function<void()> task)
{
	auto* owned = new std::function<void()>(std::move(task));
	if (m_window == nullptr || !PostMessageW(m_window, WM_APP_TASK, 0, reinterpret_cast<LPARAM>(owned))){
		delete owned;
	}
}

void WinMainLoop::StartTimer(unsigned intervalMs, std::function<void()> tick)
{
	m_tick = std::move(tick);
	SetTimer(m_window, TimerId, intervalMs, nullptr);
}

void WinMainLoop::StopTimer()
{
	if (m_window != nullptr){
		KillTimer(m_window, TimerId);
	}
	m_tick = nullptr;
}

void WinMainLoop::Run()
{
	MSG message;
	while (GetMessageW(&message, nullptr, 0, 0) > 0){
		if (m_dialog != nullptr && IsDialogMessageW(m_dialog, &message)){
			continue;
		}
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
}

void WinMainLoop::Quit()
{
	PostQuitMessage(0);
}

LRESULT CALLBACK WinMainLoop::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE){
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
	}
	auto* self = reinterpret_cast<WinMainLoop*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	if (self != nullptr){
		LRESULT result = 0;
		if (self->HandleMessage(message, wParam, lParam, result)){
			return result;
		}
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

bool WinMainLoop::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
	switch (message){
	case WM_APP_TASK:{
		const std::unique_ptr<std::function<void()>> task(reinterpret_cast<std::function<void()>*>(lParam));
		(*task)();
		return true;
	}
	case WM_TIMER:
		if (wParam == TimerId){
			if (m_tick){
				m_tick();
			}
			return true;
		}
		return false;
	case WM_QUERYENDSESSION:
		result = TRUE;
		return true;
	case WM_ENDSESSION:
		if (wParam != 0 && m_endSession){
			m_endSession();
		}
		return true;
	}
	return false;
}

} // namespace desktophost
