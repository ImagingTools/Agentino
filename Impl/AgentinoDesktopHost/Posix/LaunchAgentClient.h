#pragma once

#include <string>
#include <vector>

namespace desktophost::launchagent
{

/**
	The helper started by launchd as a launch agent (macOS) instead of by the agent: the agent
	service cannot start a process in the graphical session of a user there, launchd keeps one
	helper waiting in every session (the user's desktop and the login window).

	The waiting helper connects to the Unix socket of the agent and says who it is:
	  helper -> agent: {"t":"hello","version":1,"pid":...,"uid":...,"session":"aqua"|"loginwindow"}
	When the agent starts a session on this screen:
	  agent -> helper: {"t":"start","args":["--operator","...",...]}
	From then on the socket is the standard input and output of the helper: the same protocol as
	with the pipes of the other platforms (StdioChannel). After the session the process exits and
	launchd starts a new waiting one.

	Only a socket of root is accepted: the owner of the socket, of its folder and of the process on
	the other end. The agent checks in turn that the process on its end runs its own helper.
*/
struct Arguments
{
	std::string socketPath;
	std::string sessionType = "aqua"; ///< "aqua" (desktop of a user) or "loginwindow".
};

/**
	Takes "--agent-socket PATH [--session-type aqua|loginwindow]" from the command line.
	\return False when the helper was not started as a launch agent (\p arguments unchanged).
*/
bool ParseArguments(const std::vector<std::string>& commandLine, Arguments& arguments, std::string& error);

/**
	Waits, connecting again whenever the agent is not there or goes away, until the agent starts a
	session; then the connection becomes the standard input and output.
	\param sessionArguments The arguments of the session, as the agent passes them on the other platforms.
	\return False on an error that does not pass by waiting (the process should exit).
*/
bool WaitForSession(const Arguments& arguments, std::vector<std::string>& sessionArguments);

} // namespace desktophost::launchagent
