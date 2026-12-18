#pragma once

#include <windows.h>

#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

namespace desktophost
{

/**
	Where log lines go. stdout is the signaling channel to the agent, so main() sets a sink that
	sends each line as a {"t":"log"} message; the agent writes it to its own log. Without a sink
	(tests, early start) lines go to the debugger output.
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
		OutputDebugStringA(("AgentinoDesktopHost: " + text + "\n").c_str());
	}
}

inline std::string HrToString(long hr)
{
	return std::format("0x{:08X}", static_cast<unsigned long>(hr));
}

inline std::string Narrow(const std::wstring& text)
{
	if (text.empty()){
		return {};
	}
	const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
	std::string result(static_cast<size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
	return result;
}

inline std::wstring Widen(const std::string& text)
{
	if (text.empty()){
		return {};
	}
	const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
	std::wstring result(static_cast<size_t>(size), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
	return result;
}

} // namespace desktophost
