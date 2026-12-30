#include "Strings.h"

#include <windows.h>

namespace desktophost
{

namespace
{

Strings Russian()
{
	Strings s;
	s.confirmTitle = L"Agentino: удалённый доступ";
	s.confirmHeading = L"Запрос удалённого доступа";
	s.confirmControl = L"{operator} хочет подключиться к этому компьютеру: видеть экран и управлять мышью и клавиатурой.";
	s.confirmView = L"{operator} хочет подключиться к этому компьютеру и видеть экран.";
	s.unknownOperator = L"Оператор Agentino";
	s.allow = L"Разрешить";
	s.deny = L"Отклонить ({seconds})";
	s.bannerText = L"Идёт удалённый сеанс: {operator}";
	s.bannerWaiting = L"Ожидание подключения: {operator}";
	s.disconnect = L"Отключить";
	return s;
}

Strings German()
{
	Strings s;
	s.confirmTitle = L"Agentino: Remotezugriff";
	s.confirmHeading = L"Anfrage für Remotezugriff";
	s.confirmControl = L"{operator} möchte sich mit diesem Computer verbinden, den Bildschirm sehen und Maus und Tastatur steuern.";
	s.confirmView = L"{operator} möchte sich mit diesem Computer verbinden und den Bildschirm sehen.";
	s.unknownOperator = L"Ein Agentino-Operator";
	s.allow = L"Zulassen";
	s.deny = L"Ablehnen ({seconds})";
	s.bannerText = L"Remotesitzung aktiv: {operator}";
	s.bannerWaiting = L"Warten auf Verbindung: {operator}";
	s.disconnect = L"Trennen";
	return s;
}

Strings English()
{
	Strings s;
	s.confirmTitle = L"Agentino: remote access";
	s.confirmHeading = L"Remote access request";
	s.confirmControl = L"{operator} wants to connect to this computer, see the screen and control the mouse and keyboard.";
	s.confirmView = L"{operator} wants to connect to this computer and see the screen.";
	s.unknownOperator = L"An Agentino operator";
	s.allow = L"Allow";
	s.deny = L"Deny ({seconds})";
	s.bannerText = L"Remote session in progress: {operator}";
	s.bannerWaiting = L"Waiting for the connection: {operator}";
	s.disconnect = L"Disconnect";
	return s;
}

} // namespace

const Strings& Strings::Get()
{
	static const Strings strings = [] {
		switch (PRIMARYLANGID(GetUserDefaultUILanguage())){
		case LANG_RUSSIAN:
			return Russian();
		case LANG_GERMAN:
			return German();
		default:
			return English();
		}
	}();
	return strings;
}

std::wstring Format(std::wstring text, const std::wstring& key, const std::wstring& value)
{
	for (size_t position = text.find(key); position != std::wstring::npos; position = text.find(key, position + value.size())){
		text.replace(position, key.size(), value);
	}
	return text;
}

} // namespace desktophost
