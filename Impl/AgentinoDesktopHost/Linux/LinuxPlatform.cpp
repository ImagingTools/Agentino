// Platform layer of Linux (see Platform.h). Stage 3a: X11 sessions. Not there yet: the Wayland
// capture (portal + PipeWire), and the confirmation window and session banner (the helper
// refuses sessions that need a confirmation until they are).

#include "X11Capture.h"
#include "X11Clipboard.h"
#include "X11InputBackend.h"

#include "../Log.h"
#include "../OpenH264Encoder.h"
#include "../Options.h"
#include "../Platform.h"
#include "../Posix/PosixMainLoop.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <format>

#include <pwd.h>
#include <unistd.h>

namespace desktophost::platform
{

namespace
{

std::string Environment(const char* name)
{
	const char* value = std::getenv(name);
	return value != nullptr ? value : "";
}

} // namespace

void InitProcess()
{
	// A viewer or the agent gone must not end the process on the next write.
	std::signal(SIGPIPE, SIG_IGN);
	x11::InitProcess();
}

void ShutdownProcess()
{
}

void InitWorkerThread()
{
}

void ExitWorkerThread()
{
}

std::vector<std::string> CommandLineArguments(int argc, char** argv)
{
	std::vector<std::string> result;
	for (int i = 1; i < argc; ++i){ // without the program name
		result.emplace_back(argv[i]);
	}
	return result;
}

void ReportStartedWithoutAgent()
{
	std::fputs("AgentinoDesktopHost is started by the Agentino agent and cannot be run on its own.\n", stderr);
}

std::unique_ptr<IMainLoop> CreateMainLoop(std::function<void()> endSession)
{
	auto loop = std::make_unique<PosixMainLoop>(std::move(endSession));
	if (!loop->Create()){
		return nullptr;
	}
	return loop;
}

std::unique_ptr<IConsentUi> CreateConsentUi(IMainLoop& /*loop*/)
{
	// Not yet: the toolkit of the window is still to be chosen (Qt Widgets or plain X11/GTK).
	return nullptr;
}

std::vector<std::unique_ptr<IScreenCapture>> CreateScreenCaptures(const Options& options)
{
	std::vector<std::unique_ptr<IScreenCapture>> result;
	if (options.capture == "auto" || options.capture == "x11"){
		result.push_back(std::make_unique<X11Capture>(options.fps));
	}
	return result;
}

std::vector<std::unique_ptr<IVideoEncoder>> CreateVideoEncoders(const Options& options)
{
	std::vector<std::unique_ptr<IVideoEncoder>> result;
	if (options.encoder == "auto" || options.encoder == "openh264"){
		result.push_back(std::make_unique<OpenH264Encoder>(options.openH264Library));
	}
	return result;
}

std::unique_ptr<IInputBackend> CreateInputBackend()
{
	if (x11::IsWaylandSession()){
		Log("Input: Wayland session, the X server would get the input of Xwayland only; not injected");
		return nullptr;
	}
	auto backend = std::make_unique<X11InputBackend>();
	std::string error;
	if (!backend->Connect(error)){
		Log("Input: {}; not injected", error);
		return nullptr;
	}
	return backend;
}

std::unique_ptr<IClipboard> CreateClipboard(IClipboard::TextHandler handler, bool dryRun)
{
	// In a Wayland session too: the compositor keeps the clipboard of Xwayland in step.
	if (x11::DisplayName().empty()){
		return nullptr;
	}
	return std::make_unique<X11Clipboard>(std::move(handler), dryRun);
}

std::string SessionUserName()
{
	const passwd* user = getpwuid(getuid());
	return user != nullptr && user->pw_name != nullptr ? user->pw_name : "";
}

bool IsUserScreen(std::string& screenName)
{
	// The lock screen of X11 desktops is a window of the screen saver, not another desktop:
	// not told apart yet.
	screenName = std::format("X display '{}'", x11::DisplayName());
	return true;
}

std::string DescribeProcess()
{
	return std::format("as uid {}, display '{}', session type '{}'",
				static_cast<unsigned>(getuid()),
				x11::DisplayName(),
				Environment("XDG_SESSION_TYPE"));
}

} // namespace desktophost::platform
