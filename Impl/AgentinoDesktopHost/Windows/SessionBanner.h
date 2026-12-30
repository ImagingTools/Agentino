#pragma once

#include <windows.h>

#include <functional>
#include <string>

namespace desktophost
{

/**
	Strip at the top of the primary screen while the session is allowed: who is connected and a
	button to end the session. Excluded from capture, so it does not cover the operator's view;
	can be dragged aside.
*/
class SessionBanner
{
public:
	using DisconnectHandler = std::function<void()>;

	SessionBanner(std::string operatorName, DisconnectHandler handler);
	~SessionBanner();

	SessionBanner(const SessionBanner&) = delete;
	SessionBanner& operator=(const SessionBanner&) = delete;

	bool Show();
	void SetConnected(bool connected);

private:
	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
	void Layout();
	std::wstring Text() const;

	const std::string m_operatorName; ///< UTF-8
	DisconnectHandler m_handler;
	bool m_connected = false;

	HWND m_window = nullptr;
	HWND m_button = nullptr;
	HFONT m_font = nullptr;
	HBRUSH m_background = nullptr;
	UINT m_dpi = 96;
};

} // namespace desktophost
