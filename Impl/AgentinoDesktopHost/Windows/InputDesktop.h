#pragma once

#include <string>

namespace desktophost
{

/**
	The input desktop of the session: "Default" for the user's desktop, "Winlogon" for the logon
	and lock screens and the secure UAC prompt, "Screen-saver" for a secured screen saver.

	Desktop Duplication and SendInput work only from a thread attached to the input desktop. A
	helper started with the SYSTEM token can open every desktop of its session; one started with
	the user's token cannot open "Winlogon", and the picture stops there until the user is back.
*/
namespace inputdesktop
{

/// Name of the input desktop, empty when this process may not open it.
std::wstring Name();

/// True when the input desktop is the user's desktop ("Default").
bool IsUserDesktop();

/**
	True when Windows reports the session of this process as locked. The lock screen of Windows
	10/11 may leave the input desktop "Default" for a process of the user, so the name of the input
	desktop alone does not tell a locked computer.
*/
bool IsSessionLocked();

/**
	Attaches the calling thread to the input desktop when it is on another one.
	The thread must own no windows and no hooks (SetThreadDesktop). The handle of the desktop
	left is closed, except the one the thread started on.
	\return True when the thread is on the input desktop now.
*/
bool AttachThread();

/// Name of the user logged on to the session of this process, empty at the logon screen.
std::wstring SessionUserName();

/// True when this process runs as LocalSystem.
bool IsLocalSystem();

} // namespace inputdesktop

} // namespace desktophost
