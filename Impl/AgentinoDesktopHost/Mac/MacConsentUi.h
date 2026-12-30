#pragma once

#include "../Platform.h"

#include <functional>
#include <memory>
#include <string>

namespace desktophost
{

/**
	The question to the user and the banner of the session on macOS (AppKit), on every space and
	over full-screen programs:
	- the question is a panel in the middle of the screen, "Deny" is the default button (Return
	  and Escape deny), it counts the seconds down;
	- the banner is a small panel at the top of the main screen with "Disconnect"; it never
	  takes the focus from the program of the user.
*/
class MacConsentUi: public IConsentUi
{
public:
	explicit MacConsentUi(IMainLoop& loop);
	~MacConsentUi() override;

	// reimplemented (IConsentUi)
	bool AskConfirmation(const std::string& operatorName, bool viewOnly, int timeoutSec, std::function<void(Answer)> handler) override;
	void CloseConfirmation() override;
	bool ShowBanner(const std::string& operatorName, std::function<void()> disconnect) override;
	void SetBannerConnected(bool connected) override;
	void CloseBanner() override;

	struct Windows; // AppKit objects

private:
	void Respond(Answer answer);
	void UpdateDenyTitle();
	void UpdateBannerText();
	std::string OperatorName() const;

	IMainLoop& m_loop;
	std::unique_ptr<Windows> m_windows;
	std::function<void(Answer)> m_answerHandler;
	std::function<void()> m_disconnect;
	std::string m_operatorName;
	int m_secondsLeft = 0;
	bool m_connected = false;
};

} // namespace desktophost
