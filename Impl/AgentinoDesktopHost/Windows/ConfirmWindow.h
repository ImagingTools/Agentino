#pragma once

#include <windows.h>

#include <functional>
#include <string>

namespace desktophost
{

/**
	Asks the local user whether the operator may connect. Topmost, with a countdown; no answer,
	Escape, Enter on the default button or closing the window all mean "deny". The remote side
	sees nothing until the user allows: capture starts only after that.
*/
class ConfirmWindow
{
public:
	enum class Result
	{
		Allowed,
		Denied,
		TimedOut
	};
	using ResultHandler = std::function<void(Result result)>;

	ConfirmWindow(std::string operatorName, bool viewOnly, int timeoutSec, ResultHandler handler);
	~ConfirmWindow();

	ConfirmWindow(const ConfirmWindow&) = delete;
	ConfirmWindow& operator=(const ConfirmWindow&) = delete;

	bool Show();
	void Close();
	HWND Handle() const { return m_window; }

private:
	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
	void CreateControls();
	void UpdateCountdown();
	void Finish(Result result);

	const std::string m_operatorName; ///< UTF-8
	const bool m_viewOnly;
	const int m_timeoutSec;
	ResultHandler m_handler;

	HWND m_window = nullptr;
	HWND m_denyButton = nullptr;
	HFONT m_font = nullptr;
	HFONT m_headingFont = nullptr;
	HBRUSH m_background = nullptr;
	int m_secondsLeft = 0;
	bool m_finished = false;
};

} // namespace desktophost
