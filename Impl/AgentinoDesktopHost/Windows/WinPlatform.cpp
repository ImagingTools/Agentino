// Platform layer of Windows (see Platform.h).

#include "ClipboardBridge.h"
#include "DxgiCapture.h"
#include "GdiCapture.h"
#include "InputDesktop.h"
#include "MfVideoEncoder.h"
#include "WinConsentUi.h"
#include "WinInputBackend.h"
#include "WinMainLoop.h"
#include "WinText.h"

#include "../Log.h"
#include "../OpenH264Encoder.h"
#include "../Options.h"
#include "../Platform.h"

#include <windows.h>
#include <mfapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <timeapi.h>

#include <format>

namespace desktophost::platform
{

void InitProcess()
{
	// FramePacer works in 1 ms steps; the default 15.6 ms timer resolution delays packets.
	timeBeginPeriod(1);
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	MFStartup(MF_VERSION, MFSTARTUP_FULL);
}

void ShutdownProcess()
{
	MFShutdown();
	CoUninitialize();
	timeEndPeriod(1);
}

void InitWorkerThread()
{
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
}

void ExitWorkerThread()
{
	CoUninitialize();
}

std::vector<std::string> CommandLineArguments(int /*argc*/, char** /*argv*/)
{
	// The command line of the process in UTF-16: argv of main() would be in the ANSI code page.
	std::vector<std::string> result;
	int count = 0;
	wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	if (arguments == nullptr){
		return result;
	}
	for (int i = 1; i < count; ++i){ // without the program name
		result.push_back(Narrow(arguments[i]));
	}
	LocalFree(arguments);
	return result;
}

void ReportStartedWithoutAgent()
{
	MessageBoxW(nullptr,
				L"AgentinoDesktopHost is started by the Agentino agent and cannot be run on its own.",
				L"AgentinoDesktopHost",
				MB_ICONINFORMATION | MB_OK);
}

std::unique_ptr<IMainLoop> CreateMainLoop(std::function<void()> endSession)
{
	auto loop = std::make_unique<WinMainLoop>(std::move(endSession));
	if (!loop->Create()){
		Log("Cannot create the window of the main loop: {}", GetLastError());
		return nullptr;
	}
	return loop;
}

std::unique_ptr<IConsentUi> CreateConsentUi(IMainLoop& loop)
{
	auto* winLoop = dynamic_cast<WinMainLoop*>(&loop);
	if (winLoop == nullptr){
		return nullptr;
	}
	return std::make_unique<WinConsentUi>(*winLoop);
}

std::vector<std::unique_ptr<IScreenCapture>> CreateScreenCaptures(const Options& options)
{
	// Desktop Duplication first; GDI where it is not supported (no WDDM driver, some remote sessions).
	std::vector<std::unique_ptr<IScreenCapture>> result;
	if (options.capture == "auto" || options.capture == "dxgi"){
		result.push_back(std::make_unique<DxgiCapture>());
	}
	if (options.capture == "auto" || options.capture == "gdi"){
		result.push_back(std::make_unique<GdiCapture>(options.fps));
	}
	return result;
}

std::vector<std::unique_ptr<IVideoEncoder>> CreateVideoEncoders(const Options& options)
{
	// Media Foundation takes the DXGI image only; OpenH264 takes any image in memory.
	std::vector<std::unique_ptr<IVideoEncoder>> result;
	if (options.encoder == "auto" || options.encoder == "mf"){
		result.push_back(std::make_unique<MfVideoEncoder>(options.forceSoftwareEncoder));
	}
	if (options.encoder == "auto" || options.encoder == "openh264"){
		result.push_back(std::make_unique<OpenH264Encoder>(options.openH264Library));
	}
	return result;
}

std::unique_ptr<IInputBackend> CreateInputBackend()
{
	return std::make_unique<WinInputBackend>();
}

bool CheckPermissions(bool /*input*/, std::string& /*missing*/)
{
	return true;
}

std::unique_ptr<IClipboard> CreateClipboard(IClipboard::TextHandler handler, bool dryRun)
{
	return std::make_unique<ClipboardBridge>(std::move(handler), dryRun);
}

std::string SessionUserName()
{
	return Narrow(inputdesktop::SessionUserName());
}

bool IsUserScreen(std::string& screenName)
{
	screenName = Narrow(inputdesktop::Name());
	if (inputdesktop::IsSessionLocked()){
		screenName = std::format("the lock screen (input desktop '{}')", screenName);
		return false;
	}
	return inputdesktop::IsUserDesktop();
}

std::string DescribeProcess()
{
	DWORD sessionId = 0;
	ProcessIdToSessionId(GetCurrentProcessId(), &sessionId);
	return std::format("in session {} as {}, input desktop '{}'{}",
				sessionId,
				inputdesktop::IsLocalSystem() ? "LocalSystem" : "the user",
				Narrow(inputdesktop::Name()),
				inputdesktop::IsSessionLocked() ? ", session locked" : "");
}

} // namespace desktophost::platform
