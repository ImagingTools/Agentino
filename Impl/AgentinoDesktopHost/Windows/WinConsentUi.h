#pragma once

#include "ConfirmWindow.h"
#include "SessionBanner.h"
#include "WinMainLoop.h"

#include "../Platform.h"

#include <memory>

namespace desktophost
{

/// The confirmation window and the session banner of Windows (see ConfirmWindow, SessionBanner).
class WinConsentUi: public IConsentUi
{
public:
	explicit WinConsentUi(WinMainLoop& loop);
	~WinConsentUi() override;

	// reimplemented (IConsentUi)
	bool AskConfirmation(const std::string& operatorName, bool viewOnly, int timeoutSec, std::function<void(Answer)> handler) override;
	void CloseConfirmation() override;
	bool ShowBanner(const std::string& operatorName, std::function<void()> disconnect) override;
	void SetBannerConnected(bool connected) override;
	void CloseBanner() override;

private:
	WinMainLoop& m_loop;
	std::unique_ptr<ConfirmWindow> m_confirm;
	std::unique_ptr<SessionBanner> m_banner;
};

} // namespace desktophost
