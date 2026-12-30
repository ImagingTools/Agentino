// Entry point of AgentinoDesktopHost on Windows: a GUI program (no console window), the agent
// talks to it over the redirected standard handles.

#include "../Application.h"
#include "../Platform.h"

#include <windows.h>

// Common controls 6: themed buttons of the confirmation window and the session banner.
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	// Physical pixels everywhere: DXGI output size, cursor position and SendInput mapping.
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	return desktophost::RunHelper(desktophost::platform::CommandLineArguments(0, nullptr));
}
