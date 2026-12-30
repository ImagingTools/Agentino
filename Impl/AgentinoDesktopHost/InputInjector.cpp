#include "InputInjector.h"

#include "KeyCodes.h"
#include "Log.h"

#include <algorithm>

namespace desktophost
{

InputInjector::InputInjector(std::unique_ptr<IInputBackend> backend, bool dryRun)
	:m_backend(std::move(backend)),
	m_dryRun(dryRun || m_backend == nullptr)
{
}

void InputInjector::SetTargetRect(const Rect& rect)
{
	std::lock_guard lock(m_mutex);
	m_targetRect = rect;
}

void InputInjector::Handle(const nlohmann::json& message)
{
	const std::string type = message.value("t", "");
	std::lock_guard lock(m_mutex);

	if (type == "mm"){
		MouseMove(message.value("x", 0.0), message.value("y", 0.0));
	}
	else if (type == "md" || type == "mu"){
		if (message.contains("x")){
			MouseMove(message.value("x", 0.0), message.value("y", 0.0));
		}
		MouseButton(message.value("b", 0), type == "md");
	}
	else if (type == "wh"){
		Wheel(message.value("dx", 0), message.value("dy", 0));
	}
	else if (type == "kd" || type == "ku"){
		Key(message.value("code", ""), type == "kd");
	}
}

void InputInjector::ReleaseAll()
{
	std::lock_guard lock(m_mutex);
	const std::set<std::string> keys = m_pressedKeys;
	for (const std::string& code : keys){
		Key(code, false);
	}
	const std::set<int> buttons = m_pressedButtons;
	for (int button : buttons){
		MouseButton(button, false);
	}
}

void InputInjector::MouseMove(double x, double y)
{
	x = std::clamp(x, 0.0, 1.0);
	y = std::clamp(y, 0.0, 1.0);

	const double pixelX = m_targetRect.left + x * (m_targetRect.Width() - 1);
	const double pixelY = m_targetRect.top + y * (m_targetRect.Height() - 1);

	if (m_dryRun){
		// Moves are too frequent for the log.
		if (++m_droppedMoves % 60 == 1){
			Log("input (dry): move to {:.0f},{:.0f}", pixelX, pixelY);
		}
		return;
	}
	m_backend->MoveTo(pixelX, pixelY);
}

void InputInjector::MouseButton(int button, bool down)
{
	if (button < 0 || button > 4){
		return;
	}

	if (down){
		m_pressedButtons.insert(button);
	}
	else{
		m_pressedButtons.erase(button);
	}

	if (m_dryRun){
		Log("input (dry): button {} {}", button, down ? "down" : "up");
		return;
	}
	m_backend->Button(button, down);
}

void InputInjector::Wheel(int deltaX, int deltaY)
{
	if (deltaX == 0 && deltaY == 0){
		return;
	}

	if (m_dryRun){
		Log("input (dry): wheel {},{}", deltaX, deltaY);
		return;
	}
	m_backend->Wheel(deltaX, deltaY);
}

void InputInjector::Key(const std::string& code, bool down)
{
	const KeyInfo* key = FindKeyByCode(code);
	if (key == nullptr){
		Log("input: unmapped key code '{}'", code);
		return;
	}

	if (down){
		m_pressedKeys.insert(code);
	}
	else{
		m_pressedKeys.erase(code);
	}

	if (m_dryRun){
		Log("input (dry): key {} {}", code, down ? "down" : "up");
		return;
	}
	m_backend->Key(key->usage, down);
}

} // namespace desktophost
