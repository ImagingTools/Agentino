#include "InputInjector.h"

#include "Clock.h"
#include "InputDesktop.h"
#include "Log.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace desktophost
{

namespace
{

struct ScanCode
{
	WORD code;
	bool extended;
};

const std::unordered_map<std::string, ScanCode>& ScanCodes()
{
	static const std::unordered_map<std::string, ScanCode> table = {
		{"Escape", {0x01, false}},
		{"Digit1", {0x02, false}}, {"Digit2", {0x03, false}}, {"Digit3", {0x04, false}}, {"Digit4", {0x05, false}},
		{"Digit5", {0x06, false}}, {"Digit6", {0x07, false}}, {"Digit7", {0x08, false}}, {"Digit8", {0x09, false}},
		{"Digit9", {0x0A, false}}, {"Digit0", {0x0B, false}},
		{"Minus", {0x0C, false}}, {"Equal", {0x0D, false}}, {"Backspace", {0x0E, false}}, {"Tab", {0x0F, false}},
		{"KeyQ", {0x10, false}}, {"KeyW", {0x11, false}}, {"KeyE", {0x12, false}}, {"KeyR", {0x13, false}},
		{"KeyT", {0x14, false}}, {"KeyY", {0x15, false}}, {"KeyU", {0x16, false}}, {"KeyI", {0x17, false}},
		{"KeyO", {0x18, false}}, {"KeyP", {0x19, false}},
		{"BracketLeft", {0x1A, false}}, {"BracketRight", {0x1B, false}}, {"Enter", {0x1C, false}},
		{"ControlLeft", {0x1D, false}},
		{"KeyA", {0x1E, false}}, {"KeyS", {0x1F, false}}, {"KeyD", {0x20, false}}, {"KeyF", {0x21, false}},
		{"KeyG", {0x22, false}}, {"KeyH", {0x23, false}}, {"KeyJ", {0x24, false}}, {"KeyK", {0x25, false}},
		{"KeyL", {0x26, false}},
		{"Semicolon", {0x27, false}}, {"Quote", {0x28, false}}, {"Backquote", {0x29, false}},
		{"ShiftLeft", {0x2A, false}}, {"Backslash", {0x2B, false}},
		{"KeyZ", {0x2C, false}}, {"KeyX", {0x2D, false}}, {"KeyC", {0x2E, false}}, {"KeyV", {0x2F, false}},
		{"KeyB", {0x30, false}}, {"KeyN", {0x31, false}}, {"KeyM", {0x32, false}},
		{"Comma", {0x33, false}}, {"Period", {0x34, false}}, {"Slash", {0x35, false}}, {"ShiftRight", {0x36, false}},
		{"NumpadMultiply", {0x37, false}}, {"AltLeft", {0x38, false}}, {"Space", {0x39, false}},
		{"CapsLock", {0x3A, false}},
		{"F1", {0x3B, false}}, {"F2", {0x3C, false}}, {"F3", {0x3D, false}}, {"F4", {0x3E, false}},
		{"F5", {0x3F, false}}, {"F6", {0x40, false}}, {"F7", {0x41, false}}, {"F8", {0x42, false}},
		{"F9", {0x43, false}}, {"F10", {0x44, false}}, {"F11", {0x57, false}}, {"F12", {0x58, false}},
		{"NumLock", {0x45, false}}, {"ScrollLock", {0x46, false}},
		{"Numpad7", {0x47, false}}, {"Numpad8", {0x48, false}}, {"Numpad9", {0x49, false}}, {"NumpadSubtract", {0x4A, false}},
		{"Numpad4", {0x4B, false}}, {"Numpad5", {0x4C, false}}, {"Numpad6", {0x4D, false}}, {"NumpadAdd", {0x4E, false}},
		{"Numpad1", {0x4F, false}}, {"Numpad2", {0x50, false}}, {"Numpad3", {0x51, false}},
		{"Numpad0", {0x52, false}}, {"NumpadDecimal", {0x53, false}},
		{"IntlBackslash", {0x56, false}}, {"IntlRo", {0x73, false}}, {"IntlYen", {0x7D, false}},
		{"NumpadEnter", {0x1C, true}}, {"ControlRight", {0x1D, true}}, {"NumpadDivide", {0x35, true}},
		{"PrintScreen", {0x37, true}}, {"AltRight", {0x38, true}},
		{"Home", {0x47, true}}, {"ArrowUp", {0x48, true}}, {"PageUp", {0x49, true}}, {"ArrowLeft", {0x4B, true}},
		{"ArrowRight", {0x4D, true}}, {"End", {0x4F, true}}, {"ArrowDown", {0x50, true}}, {"PageDown", {0x51, true}},
		{"Insert", {0x52, true}}, {"Delete", {0x53, true}},
		{"MetaLeft", {0x5B, true}}, {"MetaRight", {0x5C, true}}, {"ContextMenu", {0x5D, true}},
	};
	return table;
}

} // namespace

InputInjector::InputInjector(bool dryRun)
	:m_dryRun(dryRun)
{
}

void InputInjector::SetTargetRect(const RECT& rect)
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

	const double pixelX = m_targetRect.left + x * (m_targetRect.right - m_targetRect.left - 1);
	const double pixelY = m_targetRect.top + y * (m_targetRect.bottom - m_targetRect.top - 1);

	const int virtualLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
	const int virtualTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
	const int virtualWidth = std::max(2, GetSystemMetrics(SM_CXVIRTUALSCREEN));
	const int virtualHeight = std::max(2, GetSystemMetrics(SM_CYVIRTUALSCREEN));

	INPUT input{};
	input.type = INPUT_MOUSE;
	input.mi.dx = static_cast<LONG>(std::lround((pixelX - virtualLeft) * 65535.0 / (virtualWidth - 1)));
	input.mi.dy = static_cast<LONG>(std::lround((pixelY - virtualTop) * 65535.0 / (virtualHeight - 1)));
	input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;

	if (m_dryRun){
		// Moves are too frequent for the log.
		if (++m_droppedMoves % 60 == 1){
			Log("input (dry): move to {:.0f},{:.0f}", pixelX, pixelY);
		}
		return;
	}
	Send(&input, 1, "move");
}

void InputInjector::MouseButton(int button, bool down)
{
	INPUT input{};
	input.type = INPUT_MOUSE;
	switch (button){
	case 0:
		input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
		break;
	case 1:
		input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
		break;
	case 2:
		input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
		break;
	case 3:
	case 4:
		input.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
		input.mi.mouseData = button == 3 ? XBUTTON1 : XBUTTON2;
		break;
	default:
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
	Send(&input, 1, "button");
}

void InputInjector::Wheel(int deltaX, int deltaY)
{
	INPUT inputs[2]{};
	UINT count = 0;
	if (deltaY != 0){
		inputs[count].type = INPUT_MOUSE;
		inputs[count].mi.dwFlags = MOUSEEVENTF_WHEEL;
		inputs[count].mi.mouseData = static_cast<DWORD>(deltaY);
		++count;
	}
	if (deltaX != 0){
		inputs[count].type = INPUT_MOUSE;
		inputs[count].mi.dwFlags = MOUSEEVENTF_HWHEEL;
		inputs[count].mi.mouseData = static_cast<DWORD>(deltaX);
		++count;
	}
	if (count == 0){
		return;
	}

	if (m_dryRun){
		Log("input (dry): wheel {},{}", deltaX, deltaY);
		return;
	}
	Send(inputs, count, "wheel");
}

void InputInjector::Key(const std::string& code, bool down)
{
	const auto& table = ScanCodes();
	const auto it = table.find(code);
	if (it == table.end()){
		Log("input: unmapped key code '{}'", code);
		return;
	}

	if (down){
		m_pressedKeys.insert(code);
	}
	else{
		m_pressedKeys.erase(code);
	}

	INPUT input{};
	input.type = INPUT_KEYBOARD;
	input.ki.wScan = it->second.code;
	input.ki.dwFlags = KEYEVENTF_SCANCODE;
	if (it->second.extended){
		input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
	}
	if (!down){
		input.ki.dwFlags |= KEYEVENTF_KEYUP;
	}

	if (m_dryRun){
		Log("input (dry): key {} {}", code, down ? "down" : "up");
		return;
	}
	Send(&input, 1, "key");
}

void InputInjector::Send(INPUT* inputs, UINT count, const char* what)
{
	// Input reaches the lock, logon and UAC screens only from a thread on their desktop. The
	// events come on the threads of the data channels: each follows the input desktop, checked
	// at most every 100 ms and again when an event is refused.
	thread_local int64_t lastDesktopCheckQpc = 0;
	const int64_t nowQpc = clock::QpcNow();
	if (lastDesktopCheckQpc == 0 || clock::QpcToMs(nowQpc - lastDesktopCheckQpc) > 100.0){
		inputdesktop::AttachThread();
		lastDesktopCheckQpc = nowQpc;
	}

	if (SendInput(count, inputs, sizeof(INPUT)) == count){
		return;
	}
	if (inputdesktop::AttachThread() && SendInput(count, inputs, sizeof(INPUT)) == count){
		return;
	}

	static int blockedCount = 0;
	// Typical reasons: the secure desktop for a helper with the user's token, or an elevated
	// foreground window (UIPI) for the same.
	if (blockedCount++ % 100 == 0){
		Log("SendInput({}) blocked: error {} ({} times so far)", what, GetLastError(), blockedCount);
	}
}

} // namespace desktophost
