#include "Strings.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <cstdlib>
#endif
#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace desktophost
{

namespace
{

Strings Russian()
{
	Strings s;
	s.confirmTitle = "Agentino: удалённый доступ";
	s.confirmHeading = "Запрос удалённого доступа";
	s.confirmControl = "{operator} хочет подключиться к этому компьютеру: видеть экран и управлять мышью и клавиатурой.";
	s.confirmView = "{operator} хочет подключиться к этому компьютеру и видеть экран.";
	s.unknownOperator = "Оператор Agentino";
	s.allow = "Разрешить";
	s.deny = "Отклонить ({seconds})";
	s.bannerText = "Идёт удалённый сеанс: {operator}";
	s.bannerWaiting = "Ожидание подключения: {operator}";
	s.disconnect = "Отключить";
	return s;
}

Strings German()
{
	Strings s;
	s.confirmTitle = "Agentino: Remotezugriff";
	s.confirmHeading = "Anfrage für Remotezugriff";
	s.confirmControl = "{operator} möchte sich mit diesem Computer verbinden, den Bildschirm sehen und Maus und Tastatur steuern.";
	s.confirmView = "{operator} möchte sich mit diesem Computer verbinden und den Bildschirm sehen.";
	s.unknownOperator = "Ein Agentino-Operator";
	s.allow = "Zulassen";
	s.deny = "Ablehnen ({seconds})";
	s.bannerText = "Remotesitzung aktiv: {operator}";
	s.bannerWaiting = "Warten auf Verbindung: {operator}";
	s.disconnect = "Trennen";
	return s;
}

Strings English()
{
	Strings s;
	s.confirmTitle = "Agentino: remote access";
	s.confirmHeading = "Remote access request";
	s.confirmControl = "{operator} wants to connect to this computer, see the screen and control the mouse and keyboard.";
	s.confirmView = "{operator} wants to connect to this computer and see the screen.";
	s.unknownOperator = "An Agentino operator";
	s.allow = "Allow";
	s.deny = "Deny ({seconds})";
	s.bannerText = "Remote session in progress: {operator}";
	s.bannerWaiting = "Waiting for the connection: {operator}";
	s.disconnect = "Disconnect";
	return s;
}

} // namespace

const Strings& Strings::Get()
{
	static const Strings strings = ForLanguage(UiLanguage());
	return strings;
}

Strings Strings::ForLanguage(const std::string& language)
{
	if (language == "ru"){
		return Russian();
	}
	if (language == "de"){
		return German();
	}
	return English();
}

std::string UiLanguage()
{
#if defined(_WIN32)
	switch (PRIMARYLANGID(GetUserDefaultUILanguage())){
	case LANG_RUSSIAN:
		return "ru";
	case LANG_GERMAN:
		return "de";
	default:
		return "en";
	}
#else
#if defined(__APPLE__)
	// The first preferred language of the user, e.g. "ru-RU"; launchd jobs often have no LANG.
	if (CFArrayRef languages = CFLocaleCopyPreferredLanguages()){
		std::string language;
		if (CFArrayGetCount(languages) > 0){
			const auto first = static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, 0));
			char buffer[16] = {};
			if (CFStringGetCString(first, buffer, sizeof(buffer), kCFStringEncodingUTF8)){
				language.assign(buffer);
			}
		}
		CFRelease(languages);
		if (language.size() >= 2){
			return language.substr(0, 2);
		}
	}
#endif
	for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}){
		const char* value = std::getenv(variable);
		if (value != nullptr && value[0] != '\0'){
			const std::string locale(value);
			// "C" and "POSIX" mean no language
			if (locale.size() >= 2 && locale != "C" && locale.rfind("C.", 0) != 0 && locale != "POSIX"){
				return locale.substr(0, 2);
			}
		}
	}
	return "en";
#endif
}

std::string Format(std::string text, const std::string& key, const std::string& value)
{
	for (size_t position = text.find(key); position != std::string::npos; position = text.find(key, position + value.size())){
		text.replace(position, key.size(), value);
	}
	return text;
}

} // namespace desktophost
