#pragma once

#include <string>
#include <vector>

namespace desktophost::launchagent
{

/**
	The protocol of a helper started by launchd (see LaunchAgentClient.h) without the socket:
	portable, so that it is tested on every platform.

	helper -> agent: {"t":"hello","version":1,"pid":...,"uid":...,"session":"aqua"|"loginwindow"}
	agent -> helper: {"t":"start","args":["--operator","...",...]}
*/
struct Arguments
{
	std::string socketPath;
	std::string sessionType = "aqua"; ///< "aqua" (desktop of a user) or "loginwindow".
};

/**
	Takes "--agent-socket PATH [--session-type aqua|loginwindow]" from the command line.
	\return False when the helper was not started as a launch agent (\p arguments unchanged);
	true otherwise, with \p error set if the arguments are wrong.
*/
bool ParseArguments(const std::vector<std::string>& commandLine, Arguments& arguments, std::string& error);

/// The hello of the helper, one line without the line end.
std::string HelloLine(const Arguments& arguments, long long pid, long long uid);

enum class AgentLine
{
	Start,     ///< The agent starts a session; \p sessionArguments are set.
	Other,     ///< Another message (e.g. a keep-alive of a later agent): wait for the next line.
	Malformed  ///< Not the protocol of the agent; \p error says why.
};

/// One line of the agent while the helper waits.
AgentLine ParseAgentLine(const std::string& line, std::vector<std::string>& sessionArguments, std::string& error);

} // namespace desktophost::launchagent
