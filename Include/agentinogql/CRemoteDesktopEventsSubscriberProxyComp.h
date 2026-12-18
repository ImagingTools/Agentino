// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Agentino includes
#include <agentinogql/CTerminalOutputSubscriberProxyComp.h>


namespace agentinogql
{


/**
	Server-side bridge for \c OnRemoteDesktopEventsChanged.

	The relay of \ref CTerminalOutputSubscriberProxyComp (one agent subscription per GUI
	subscription, pushes go to that GUI subscription only), with a stricter ownership check:
	only the user who opened the session (\ref CRemoteDesktopControllerProxyComp) may
	subscribe to its events.

	\ingroup RemoteDesktop
*/
class CRemoteDesktopEventsSubscriberProxyComp: public CTerminalOutputSubscriberProxyComp
{
public:
	typedef CTerminalOutputSubscriberProxyComp BaseClass;

	I_BEGIN_COMPONENT(CRemoteDesktopEventsSubscriberProxyComp);
	I_END_COMPONENT;

protected:
	// reimplemented (imtgql::IGqlSubscriberController)
	virtual bool RegisterSubscription(
				const QByteArray& subscriptionId,
				const imtgql::CGqlRequest& gqlRequest,
				const imtrest::IRequest& networkRequest,
				QString& errorMessage) override;
};


} // namespace agentinogql
