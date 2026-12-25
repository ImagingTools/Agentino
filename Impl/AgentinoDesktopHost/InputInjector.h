#pragma once

#include <nlohmann/json.hpp>

#include <windows.h>

#include <mutex>
#include <set>
#include <string>

namespace desktophost
{

/**
	Injects viewer input with SendInput.

	Mouse positions come normalized (0..1) relative to the captured output and are mapped to
	the virtual desktop. Keys come as KeyboardEvent.code and are sent as scan codes, so the
	keyboard layout of the remote machine applies. Held keys and buttons are tracked to be
	released when a viewer disconnects (no stuck modifiers).

	Limits of a process in the user session (stage 2 solves them with a SYSTEM helper):
	no input into elevated windows (UIPI), none on the secure desktop (UAC, lock screen).
*/
class InputInjector
{
public:
	explicit InputInjector(bool dryRun);

	void SetTargetRect(const RECT& rect);
	void Handle(const nlohmann::json& message);
	void ReleaseAll();

private:
	void MouseMove(double x, double y);
	void MouseButton(int button, bool down);
	void Wheel(int deltaX, int deltaY);
	void Key(const std::string& code, bool down);
	void Send(INPUT* inputs, UINT count, const char* what);

	std::mutex m_mutex;
	const bool m_dryRun;
	RECT m_targetRect{};
	std::set<std::string> m_pressedKeys;
	std::set<int> m_pressedButtons;
	int m_droppedMoves = 0;
};

} // namespace desktophost
