// Entry point of AgentinoDesktopHost on Linux and macOS: the agent talks to it over stdin/stdout.

#include "../Application.h"
#include "../Platform.h"

int main(int argc, char** argv)
{
	return desktophost::RunHelper(desktophost::platform::CommandLineArguments(argc, argv));
}
