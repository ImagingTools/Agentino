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

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <map>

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

/**
	Properties of the logind session of the helper (XDG_SESSION_ID, set by pam_systemd and
	passed on by the agent), as loginctl prints them; empty when they cannot be read.
*/
std::map<std::string, std::string> SessionProperties()
{
	std::map<std::string, std::string> result;
	const std::string id = Environment("XDG_SESSION_ID");
	// Goes to the shell of popen: session ids are letters and digits only (e.g. 2, c1).
	if (id.empty() || id.size() > 32 || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) != 0; })){
		return result;
	}
	const std::string command = "loginctl show-session " + id + " -p LockedHint -p Class -p Type 2>/dev/null";
	FILE* pipe = popen(command.c_str(), "r");
	if (pipe == nullptr){
		return result;
	}
	char line[256];
	while (std::fgets(line, sizeof(line), pipe) != nullptr){
		std::string text(line);
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r')){
			text.pop_back();
		}
		const size_t separator = text.find('=');
		if (separator != std::string::npos){
			result[text.substr(0, separator)] = text.substr(separator + 1);
		}
	}
	pclose(pipe);
	return result;
}

/// The login screen (display manager) rather than a user session.
bool IsGreeterSession()
{
	const std::string sessionClass = Environment("XDG_SESSION_CLASS");
	if (!sessionClass.empty()){
		return sessionClass == "greeter";
	}
	const std::map<std::string, std::string> properties = SessionProperties();
	const auto found = properties.find("Class");
	return found != properties.end() && found->second == "greeter";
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

bool CheckPermissions(bool /*input*/, std::string& /*missing*/)
{
	return true;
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
	// The account of the display manager (lightdm, gdm) is nobody who could confirm.
	if (IsGreeterSession()){
		return {};
	}
	const passwd* user = getpwuid(getuid());
	return user != nullptr && user->pw_name != nullptr ? user->pw_name : "";
}

bool IsUserScreen(std::string& screenName)
{
	if (IsGreeterSession()){
		screenName = "login screen";
		return false;
	}
	// The lock screen of X11 desktops is a window of the screen locker on the same display:
	// logind knows about it from the lockers that report it (GNOME, KDE, light-locker...).
	const std::map<std::string, std::string> properties = SessionProperties();
	const auto locked = properties.find("LockedHint");
	if (locked != properties.end() && locked->second == "yes"){
		screenName = "lock screen";
		return false;
	}
	screenName = std::format("X display '{}'", x11::DisplayName());
	return true;
}

std::string DescribeProcess()
{
	return std::format("as uid {}, display '{}', session {} ({}, {})",
				static_cast<unsigned>(getuid()),
				x11::DisplayName(),
				Environment("XDG_SESSION_ID"),
				Environment("XDG_SESSION_TYPE"),
				IsGreeterSession() ? "login screen" : "user");
}

} // namespace desktophost::platform
