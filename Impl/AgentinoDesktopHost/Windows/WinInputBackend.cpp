#include "WinInputBackend.h"

#include "InputDesktop.h"

#include "../Clock.h"
#include "../KeyCodes.h"
#include "../Log.h"

#include <algorithm>
#include <cmath>

namespace desktophost
{

void WinInputBackend::MoveTo(double x, double y)
{
	const int virtualLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
	const int virtualTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
	const int virtualWidth = std::max(2, GetSystemMetrics(SM_CXVIRTUALSCREEN));
	const int virtualHeight = std::max(2, GetSystemMetrics(SM_CYVIRTUALSCREEN));

	INPUT input{};
	input.type = INPUT_MOUSE;
	input.mi.dx = static_cast<LONG>(std::lround((x - virtualLeft) * 65535.0 / (virtualWidth - 1)));
	input.mi.dy = static_cast<LONG>(std::lround((y - virtualTop) * 65535.0 / (virtualHeight - 1)));
	input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
	Send(&input, 1, "move");
}

void WinInputBackend::Button(int button, bool down)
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
	Send(&input, 1, "button");
}

void WinInputBackend::Wheel(int deltaX, int deltaY)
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
	if (count != 0){
		Send(inputs, count, "wheel");
	}
}

void WinInputBackend::Key(uint16_t usage, bool down)
{
	const KeyInfo* key = FindKeyByUsage(usage);
	if (key == nullptr || key->windowsScanCode == 0){
		Log("input: key {} is not injected on Windows", key != nullptr ? std::string(key->code) : std::to_string(usage));
		return;
	}

	INPUT input{};
	input.type = INPUT_KEYBOARD;
	input.ki.wScan = key->windowsScanCode;
	input.ki.dwFlags = KEYEVENTF_SCANCODE;
	if (key->windowsExtended){
		input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
	}
	if (!down){
		input.ki.dwFlags |= KEYEVENTF_KEYUP;
	}
	Send(&input, 1, "key");
}

void WinInputBackend::Send(INPUT* inputs, UINT count, const char* what)
{
	// Input reaches the lock, logon and UAC screens only from a thread on their desktop. The
	// events come on the threads of the data channels: each follows the input desktop, checked
	// at most every 100 ms and again when an event is refused.
	thread_local int64_t lastDesktopCheckTicks = 0;
	const int64_t nowTicks = clock::TicksNow();
	if (lastDesktopCheckTicks == 0 || clock::TicksToMs(nowTicks - lastDesktopCheckTicks) > 100.0){
		inputdesktop::AttachThread();
		lastDesktopCheckTicks = nowTicks;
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
