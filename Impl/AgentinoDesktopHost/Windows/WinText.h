#pragma once

#include <windows.h>

#include <string>

namespace desktophost
{

/// UTF-16 of Windows -> UTF-8.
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

/// UTF-8 -> UTF-16 of Windows.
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
