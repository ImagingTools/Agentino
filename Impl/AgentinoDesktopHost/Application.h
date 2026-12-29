#pragma once

#include <string>
#include <vector>

namespace desktophost
{

enum ExitCode
{
	ExitOk = 0,
	ExitBadArguments = 2,
	ExitNoChannel = 3,
	ExitNoDesktop = 4
};

/**
	The helper, the same on every platform; the entry point of the platform calls it.

	Lifetime: confirmation (unless --no-confirmation; refused when nobody is logged on or the
	screen is locked) -> capture and the session banner ->
	exit on "close" from the agent, end of input, the banner's "Disconnect", refusal, log off, or
	after --idle-timeout seconds without a connected viewer.

	\param arguments Command line without the program name, UTF-8.
	\return Exit code of the process.
*/
int RunHelper(const std::vector<std::string>& arguments);

} // namespace desktophost
