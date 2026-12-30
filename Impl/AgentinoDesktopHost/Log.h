#pragma once

#include <cstdio>
#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

#if defined(_WIN32)
extern "C" __declspec(dllimport) void __stdcall OutputDebugStringA(const char* text);
#endif

namespace desktophost
{

/**
	Where log lines go. stdout is the signaling channel to the agent, so the helper sets a sink that
	sends each line as a {"t":"log"} message; the agent writes it to its own log. Without a sink
	(tests, early start) lines go to the debugger output on Windows and to stderr elsewhere.
*/
inline std::function<void(const std::string&)>& LogSink()
{
	static std::function<void(const std::string&)> sink;
	return sink;
}

inline std::mutex& LogMutex()
{
	static std::mutex mutex;
	return mutex;
}

template <class... Args>
void Log(std::format_string<Args...> format, Args&&... args)
{
	const std::string text = std::format(format, std::forward<Args>(args)...);
	std::lock_guard lock(LogMutex());
	if (const auto& sink = LogSink()){
		sink(text);
	}
	else{
#if defined(_WIN32)
		OutputDebugStringA(("AgentinoDesktopHost: " + text + "\n").c_str());
#else
		std::fprintf(stderr, "AgentinoDesktopHost: %s\n", text.c_str());
#endif
	}
}

inline std::string HrToString(long hr)
{
	return std::format("0x{:08X}", static_cast<unsigned long>(hr));
}

} // namespace desktophost
