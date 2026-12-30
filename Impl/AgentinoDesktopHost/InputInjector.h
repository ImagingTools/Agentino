#pragma once

#include "Platform.h"

#include <nlohmann/json.hpp>

#include <memory>
#include <mutex>
#include <set>
#include <string>

namespace desktophost
{

/**
	Injects viewer input through the input backend of the platform.

	Mouse positions come normalized (0..1) relative to the captured output and are mapped to
	the virtual desktop. Keys come as KeyboardEvent.code and go to the backend as the physical
	key (USB HID usage), so the keyboard layout of the remote machine applies. Held keys and
	buttons are tracked to be released when a viewer disconnects (no stuck modifiers).
*/
class InputInjector
{
public:
	/// \param backend Null while dry: events are only logged.
	InputInjector(std::unique_ptr<IInputBackend> backend, bool dryRun);

	void SetTargetRect(const Rect& rect);
	void Handle(const nlohmann::json& message);
	void ReleaseAll();

private:
	void MouseMove(double x, double y);
	void MouseButton(int button, bool down);
	void Wheel(int deltaX, int deltaY);
	void Key(const std::string& code, bool down);

	std::mutex m_mutex;
	const std::unique_ptr<IInputBackend> m_backend;
	const bool m_dryRun;
	Rect m_targetRect;
	std::set<std::string> m_pressedKeys;
	std::set<int> m_pressedButtons;
	int m_droppedMoves = 0;
};

} // namespace desktophost
