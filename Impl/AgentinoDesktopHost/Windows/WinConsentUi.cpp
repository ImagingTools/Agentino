#include "WinConsentUi.h"

#include "../Log.h"

namespace desktophost
{

WinConsentUi::WinConsentUi(WinMainLoop& loop)
	:m_loop(loop)
{
}

WinConsentUi::~WinConsentUi()
{
	CloseConfirmation();
	CloseBanner();
}

bool WinConsentUi::AskConfirmation(const std::string& operatorName, bool viewOnly, int timeoutSec, std::function<void(Answer)> handler)
{
	WinMainLoop& loop = m_loop;
	m_confirm = std::make_unique<ConfirmWindow>(operatorName, viewOnly, timeoutSec,
				[&loop, handler](ConfirmWindow::Result result) {
					const Answer answer = result == ConfirmWindow::Result::Allowed ? Answer::Allowed
								: result == ConfirmWindow::Result::Denied ? Answer::Denied
								: Answer::TimedOut;
					// Handled outside of the window procedure: the handler destroys the window.
					loop.Post([handler, answer] { handler(answer); });
				});
	if (!m_confirm->Show()){
		Log("Confirmation window: error {}", GetLastError());
		m_confirm.reset();
		return false;
	}
	m_loop.SetDialogWindow(m_confirm->Handle());
	return true;
}

void WinConsentUi::CloseConfirmation()
{
	m_loop.SetDialogWindow(nullptr);
	m_confirm.reset();
}

bool WinConsentUi::ShowBanner(const std::string& operatorName, std::function<void()> disconnect)
{
	WinMainLoop& loop = m_loop;
	m_banner = std::make_unique<SessionBanner>(operatorName, [&loop, disconnect] {
		loop.Post(disconnect);
	});
	if (!m_banner->Show()){
		Log("Session banner: error {}", GetLastError());
		m_banner.reset();
		return false;
	}
	return true;
}

void WinConsentUi::SetBannerConnected(bool connected)
{
	if (m_banner){
		m_banner->SetConnected(connected);
	}
}

void WinConsentUi::CloseBanner()
{
	m_banner.reset();
}

} // namespace desktophost
