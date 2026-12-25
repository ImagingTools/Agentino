#pragma once

#include <string>

namespace desktophost
{

/// User-visible texts in the language of the Windows UI (Russian, German or English).
struct Strings
{
	std::wstring confirmTitle;
	std::wstring confirmHeading;
	std::wstring confirmControl;   ///< "{operator}" is replaced with the operator name.
	std::wstring confirmView;      ///< The same for a view-only session.
	std::wstring unknownOperator;
	std::wstring allow;
	std::wstring deny;             ///< "{seconds}" is replaced with the countdown.
	std::wstring bannerText;       ///< "{operator}".
	std::wstring bannerWaiting;    ///< Accepted, the viewer is not connected yet.
	std::wstring disconnect;

	static const Strings& Get();
};

/// Replaces every occurrence of \p key in \p text.
std::wstring Format(std::wstring text, const std::wstring& key, const std::wstring& value);

} // namespace desktophost
