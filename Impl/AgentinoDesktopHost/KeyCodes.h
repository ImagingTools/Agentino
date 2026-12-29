#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace desktophost
{

/**
	A physical key: the viewer sends KeyboardEvent.code, the platforms inject their own codes.
	The USB HID usage (page 7) ties them together: the platform layer gets only the usage.
*/
struct KeyInfo
{
	const char* code;          ///< KeyboardEvent.code, e.g. "KeyA".
	uint16_t usage;            ///< USB HID usage, page 7 (keyboard).
	uint16_t windowsScanCode;  ///< Set 1 scan code for SendInput; 0: not injected on Windows.
	bool windowsExtended;      ///< KEYEVENTF_EXTENDEDKEY (E0 prefix).
	uint16_t evdevCode;        ///< Linux input event code (KEY_*); an X11 keycode is this + 8. 0: none.
	int macKeyCode;            ///< macOS virtual key code (kVK_*); -1: none.
};

/// The key of KeyboardEvent.code, null when it is not known.
const KeyInfo* FindKeyByCode(std::string_view code);
/// The key of a USB HID usage, null when it is not known.
const KeyInfo* FindKeyByUsage(uint16_t usage);
/// All known keys (tests).
const std::vector<KeyInfo>& AllKeys();

} // namespace desktophost
