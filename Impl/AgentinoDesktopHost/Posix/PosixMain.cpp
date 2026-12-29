// Entry point of AgentinoDesktopHost on Linux and macOS. The agent talks to it over stdin/stdout:
// on Linux it starts the helper with pipes; on macOS launchd starts it as a launch agent that
// waits on the socket of the agent first (LaunchAgentClient).

#include "../Application.h"
#include "../Platform.h"
#include "LaunchAgentClient.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
	// The agent gone must not end the process on the next write.
	std::signal(SIGPIPE, SIG_IGN);

	std::vector<std::string> arguments = desktophost::platform::CommandLineArguments(argc, argv);

	desktophost::launchagent::Arguments launchAgent;
	std::string error;
	if (desktophost::launchagent::ParseArguments(arguments, launchAgent, error)){
		if (!error.empty()){
			std::fprintf(stderr, "AgentinoDesktopHost: %s\n", error.c_str());
			return desktophost::ExitBadArguments;
		}
		if (!desktophost::launchagent::WaitForSession(launchAgent, arguments)){
			return desktophost::ExitNoChannel;
		}
		// The platform layer tells the login window from the desktop of a user by it.
		setenv("AGENTINO_SESSION_TYPE", launchAgent.sessionType.c_str(), 1);
	}

	return desktophost::RunHelper(arguments);
}
