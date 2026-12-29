#pragma once

#include "../Platform.h"

#include <windows.h>

#include <functional>

namespace desktophost
{

/**
	Message loop of the main thread with a hidden top-level window: tasks of other threads come as
	window messages, and only a top-level window gets WM_QUERYENDSESSION / WM_ENDSESSION on log off.
*/
class WinMainLoop: public IMainLoop
{
public:
	explicit WinMainLoop(std::function<void()> endSession);
	~WinMainLoop() override;

	/// Creates the window; false if this process has no desktop to create it on.
	bool Create();
	/// Dialog window whose keyboard navigation the loop serves (IsDialogMessage); null for none.
	void SetDialogWindow(HWND window);

	// reimplemented (IMainLoop)
	void Post(std::function<void()> task) override;
	void StartTimer(unsigned intervalMs, std::function<void()> tick) override;
	void StopTimer() override;
	void Run() override;
	void Quit() override;

private:
	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	bool HandleMessage(UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result);

	std::function<void()> m_endSession;
	std::function<void()> m_tick;
	HWND m_window = nullptr;
	HWND m_dialog = nullptr;
};

} // namespace desktophost
