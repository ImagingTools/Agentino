#pragma once

#include <string>

namespace desktophost
{

/// User-visible texts (UTF-8) in the language of the user interface: Russian, German or English.
struct Strings
{
	std::string confirmTitle;
	std::string confirmHeading;
	std::string confirmControl;   ///< "{operator}" is replaced with the operator name.
	std::string confirmView;      ///< The same for a view-only session.
	std::string unknownOperator;
	std::string allow;
	std::string deny;             ///< "{seconds}" is replaced with the countdown.
	std::string bannerText;       ///< "{operator}".
	std::string bannerWaiting;    ///< Accepted, the viewer is not connected yet.
	std::string disconnect;

	static const Strings& Get();
	/// Texts of a language ("ru", "de"; any other: English).
	static Strings ForLanguage(const std::string& language);
};

/**
	Two-letter code of the language of the user interface: the Windows UI language, elsewhere
	LC_ALL, LC_MESSAGES or LANG ("de_DE.UTF-8" -> "de").
*/
std::string UiLanguage();

/// Replaces every occurrence of \p key in \p text.
std::string Format(std::string text, const std::string& key, const std::string& value);

} // namespace desktophost
