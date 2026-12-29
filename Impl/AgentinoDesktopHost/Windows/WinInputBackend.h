#pragma once

#include "../Platform.h"

#include <windows.h>

namespace desktophost
{

/**
	Input with SendInput: keys as scan codes, the pointer in absolute coordinates of the virtual desktop.

	Input reaches the lock, logon and UAC screens only from a thread on their desktop (see
	InputDesktop): a helper with the SYSTEM token follows the input desktop. One with the user's
	token sends nothing to the secure desktop and to elevated windows (UIPI).
*/
class WinInputBackend: public IInputBackend
{
public:
	// reimplemented (IInputBackend)
	void MoveTo(double x, double y) override;
	void Button(int button, bool down) override;
	void Wheel(int deltaX, int deltaY) override;
	void Key(uint16_t usage, bool down) override;

private:
	void Send(INPUT* inputs, UINT count, const char* what);
};

} // namespace desktophost
