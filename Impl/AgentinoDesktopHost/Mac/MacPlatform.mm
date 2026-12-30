// Platform layer of macOS: ScreenCaptureKit, VideoToolbox (OpenH264 as the fallback), Quartz
// events, the general pasteboard and AppKit. The process is a launch agent of launchd in the
// session of a user or at the login window (see Posix/LaunchAgentClient.h).

#include "../Log.h"
#include "../OpenH264Encoder.h"
#include "../Options.h"
#include "../Platform.h"
#include "CgInputBackend.h"
#include "MacClipboard.h"
#include "MacConsentUi.h"
#include "MacMainLoop.h"
#include "ScreenCaptureKitCapture.h"
#include "VideoToolboxEncoder.h"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>

#include <cstdio>
#include <cstdlib>
#include <pthread.h>
#include <pwd.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace desktophost::platform
{

namespace
{

/// Set by the entry point for a launch agent of the login window.
bool IsLoginWindow()
{
	const char* sessionType = std::getenv("AGENTINO_SESSION_TYPE");
	return sessionType != nullptr && std::string(sessionType) == "loginwindow";
}

std::string SystemVersion()
{
	char version[64] = {};
	size_t size = sizeof(version);
	if (sysctlbyname("kern.osproductversion", version, &size, nullptr, 0) != 0){
		return "unknown";
	}
	return version;
}

/// Properties of the session of the window server of this process, null outside of one.
NSDictionary* SessionDictionary()
{
	CFDictionaryRef session = CGSessionCopyCurrentDictionary();
	return session != nullptr ? (__bridge_transfer NSDictionary*)session : nil;
}

} // namespace

void InitProcess()
{
	[NSApplication sharedApplication];
	// No icon in the Dock, no menu bar: only the windows of the session.
	[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
}

void ShutdownProcess()
{
}

void InitWorkerThread()
{
	pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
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
	std::fputs("AgentinoDesktopHost is started by the Agentino agent (or by launchd for it) and cannot be run on its own.\n", stderr);
}

std::unique_ptr<IMainLoop> CreateMainLoop(std::function<void()> endSession)
{
	auto loop = std::make_unique<MacMainLoop>(std::move(endSession));
	if (!loop->Create()){
		return nullptr;
	}
	return loop;
}

std::unique_ptr<IConsentUi> CreateConsentUi(IMainLoop& loop)
{
	return std::make_unique<MacConsentUi>(loop);
}

std::vector<std::unique_ptr<IScreenCapture>> CreateScreenCaptures(const Options& options)
{
	std::vector<std::unique_ptr<IScreenCapture>> result;
	if (options.capture == "auto" || options.capture == "sck"){
		result.push_back(std::make_unique<ScreenCaptureKitCapture>(options.fps));
	}
	return result;
}

std::vector<std::unique_ptr<IVideoEncoder>> CreateVideoEncoders(const Options& options)
{
	std::vector<std::unique_ptr<IVideoEncoder>> result;
	if (options.encoder == "auto" || options.encoder == "videotoolbox"){
		result.push_back(std::make_unique<VideoToolboxEncoder>());
	}
	if (options.encoder == "auto" || options.encoder == "openh264"){
		result.push_back(std::make_unique<OpenH264Encoder>(options.openH264Library));
	}
	return result;
}

std::unique_ptr<IInputBackend> CreateInputBackend()
{
	if (!AXIsProcessTrusted()){
		Log("Input: the Accessibility permission is not given to this program, macOS drops the events");
	}
	return std::make_unique<CgInputBackend>();
}

std::unique_ptr<IClipboard> CreateClipboard(IClipboard::TextHandler handler, bool dryRun)
{
	return std::make_unique<MacClipboard>(std::move(handler), dryRun);
}

bool CheckPermissions(bool input, std::string& missing)
{
	missing.clear();
	// Asking opens the question of the system (once) or adds the program to the list of the
	// settings, where the user at the computer turns it on.
	if (!CGPreflightScreenCaptureAccess()){
		CGRequestScreenCaptureAccess();
		missing = "Screen Recording";
	}
	if (input && !AXIsProcessTrusted()){
		NSDictionary* options = @{(__bridge NSString*)kAXTrustedCheckOptionPrompt: @YES};
		AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
		missing += missing.empty() ? "Accessibility" : ", Accessibility";
	}
	return missing.empty();
}

std::string SessionUserName()
{
	// At the login window nobody is logged on who could confirm.
	if (IsLoginWindow() || getuid() == 0){
		return {};
	}
	const passwd* user = getpwuid(getuid());
	return user != nullptr && user->pw_name != nullptr ? user->pw_name : "";
}

bool IsUserScreen(std::string& screenName)
{
	if (IsLoginWindow()){
		screenName = "login window";
		return false;
	}
	@autoreleasepool {
		NSDictionary* session = SessionDictionary();
		if (session == nil){
			screenName = "no session of the window server";
			return false;
		}
		NSNumber* onConsole = session[(__bridge NSString*)kCGSessionOnConsoleKey];
		if (onConsole != nil && !onConsole.boolValue){
			// Fast user switching: the screen shows the session of another user.
			screenName = "session of another user";
			return false;
		}
		NSNumber* locked = session[@"CGSSessionScreenIsLocked"];
		if (locked != nil && locked.boolValue){
			screenName = "lock screen";
			return false;
		}
	}
	return true;
}

std::string DescribeProcess()
{
	return std::format("as uid {}, {}, macOS {}",
				static_cast<unsigned>(getuid()),
				IsLoginWindow() ? "login window" : "session of a user",
				SystemVersion());
}

} // namespace desktophost::platform
