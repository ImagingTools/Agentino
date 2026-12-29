#include "InputDesktop.h"
#include "WinText.h"

#include "../Log.h"

#include <windows.h>
#include <versionhelpers.h>
#include <wtsapi32.h>

#include <mutex>
#include <vector>

#pragma comment(lib, "wtsapi32.lib")

namespace desktophost::inputdesktop
{

namespace
{

// Everything the capture and input threads do on a desktop (reading it, SendInput, the hooks of
// Desktop Duplication).
constexpr ACCESS_MASK DesktopAccess = DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS | DESKTOP_CREATEWINDOW
			| DESKTOP_CREATEMENU | DESKTOP_HOOKCONTROL | DESKTOP_JOURNALRECORD | DESKTOP_JOURNALPLAYBACK
			| DESKTOP_ENUMERATE | DESKTOP_SWITCHDESKTOP | GENERIC_READ | GENERIC_WRITE;

std::wstring DesktopName(HDESK desktop)
{
	if (desktop == nullptr){
		return {};
	}
	DWORD needed = 0;
	GetUserObjectInformationW(desktop, UOI_NAME, nullptr, 0, &needed);
	if (needed == 0){
		return {};
	}
	std::vector<wchar_t> buffer(needed / sizeof(wchar_t) + 1, L'\0');
	if (!GetUserObjectInformationW(desktop, UOI_NAME, buffer.data(), static_cast<DWORD>(buffer.size() * sizeof(wchar_t)), &needed)){
		return {};
	}
	return buffer.data();
}

/**
	True for the first call with a name after a call with another one, of any thread.
	Every capture and input thread follows the input desktop on its own, so a switch is logged
	once and not once per thread.
*/
bool IsNewForProcess(std::wstring& last, const std::wstring& name)
{
	static std::mutex mutex;
	const std::lock_guard<std::mutex> lock(mutex);
	if (last == name){
		return false;
	}
	last = name;
	return true;
}

std::wstring s_followedName;
std::wstring s_failedName;

} // namespace

std::wstring Name()
{
	const HDESK desktop = OpenInputDesktop(0, FALSE, GENERIC_READ);
	if (desktop == nullptr){
		return {};
	}
	std::wstring name = DesktopName(desktop);
	CloseDesktop(desktop);
	return name;
}

bool IsUserDesktop()
{
	return _wcsicmp(Name().c_str(), L"Default") == 0;
}

bool IsSessionLocked()
{
	// Windows 7 and Server 2008 R2 report the lock state the other way round; the helper needs
	// Windows 8 or newer anyway (Desktop Duplication).
	if (!IsWindows8OrGreater()){
		return false;
	}

	DWORD sessionId = 0;
	if (!ProcessIdToSessionId(GetCurrentProcessId(), &sessionId)){
		return false;
	}
	LPWSTR buffer = nullptr;
	DWORD bytes = 0;
	if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, sessionId, WTSSessionInfoEx, &buffer, &bytes) || buffer == nullptr){
		return false;
	}
	bool locked = false;
	const auto* info = reinterpret_cast<const WTSINFOEXW*>(buffer);
	if (bytes >= sizeof(WTSINFOEXW) && info->Level == 1){
		locked = info->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
	}
	WTSFreeMemory(buffer);
	return locked;
}

bool AttachThread()
{
	// The desktop this thread was switched to last; the one it started on is not ours to close.
	thread_local HDESK attached = nullptr;

	const HDESK input = OpenInputDesktop(0, FALSE, DesktopAccess);
	if (input == nullptr){
		return false;
	}

	const std::wstring inputName = DesktopName(input);
	const std::wstring threadName = DesktopName(GetThreadDesktop(GetCurrentThreadId()));
	if (!inputName.empty() && _wcsicmp(inputName.c_str(), threadName.c_str()) == 0){
		CloseDesktop(input);
		return true;
	}

	if (!SetThreadDesktop(input)){
		// Callers retry often: the same failure is logged once, for all threads.
		const DWORD error = GetLastError();
		if (IsNewForProcess(s_failedName, inputName)){
			Log("Cannot switch a thread to the desktop '{}': error {}", Narrow(inputName), error);
		}
		CloseDesktop(input);
		return false;
	}

	if (attached != nullptr){
		CloseDesktop(attached);
	}
	attached = input;
	if (IsNewForProcess(s_followedName, inputName)){
		Log("Following the input desktop '{}'", Narrow(inputName));
		// A later failure on the desktop is news again
		IsNewForProcess(s_failedName, std::wstring());
	}
	return true;
}

std::wstring SessionUserName()
{
	DWORD sessionId = 0;
	if (!ProcessIdToSessionId(GetCurrentProcessId(), &sessionId)){
		return {};
	}
	LPWSTR buffer = nullptr;
	DWORD bytes = 0;
	if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, sessionId, WTSUserName, &buffer, &bytes) || buffer == nullptr){
		return {};
	}
	std::wstring name = buffer;
	WTSFreeMemory(buffer);
	return name;
}

bool IsLocalSystem()
{
	HANDLE token = nullptr;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)){
		return false;
	}
	BYTE buffer[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)] = {};
	DWORD size = 0;
	bool retVal = false;
	if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size)){
		retVal = IsWellKnownSid(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, WinLocalSystemSid) != FALSE;
	}
	CloseHandle(token);
	return retVal;
}

} // namespace desktophost::inputdesktop
