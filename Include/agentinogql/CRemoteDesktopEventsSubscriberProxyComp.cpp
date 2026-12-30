// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CRemoteDesktopEventsSubscriberProxyComp.h>


// ImtCore includes
#include <imtgql/CGqlRequest.h>
#include <imtgql/IGqlContext.h>

// Agentino includes
#include <agentinogql/CRemoteDesktopControllerProxyComp.h>


namespace agentinogql
{


// protected methods

// reimplemented (imtgql::IGqlSubscriberController)

bool CRemoteDesktopEventsSubscriberProxyComp::RegisterSubscription(
			const QByteArray& subscriptionId,
			const imtgql::CGqlRequest& gqlRequest,
			const imthttp::IRequest& networkRequest,
			QString& errorMessage)
{
	const imtgql::CGqlParamObject* inputPtr = gqlRequest.GetParamObject("input");
	const QByteArray sessionId = inputPtr != nullptr ? inputPtr->GetParamArgumentValue("sessionId").toByteArray() : QByteArray();
	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();
	const QByteArray userId = gqlContextPtr != nullptr ? gqlContextPtr->GetUserId() : QByteArray();

	if (sessionId.isEmpty() || !CRemoteDesktopControllerProxyComp::IsSessionOwner(sessionId, userId)){
		errorMessage = QStringLiteral("Unknown remote desktop session or it belongs to another user");
		SendErrorMessage(0, errorMessage, "CRemoteDesktopEventsSubscriberProxyComp");

		return false;
	}

	return BaseClass::RegisterSubscription(subscriptionId, gqlRequest, networkRequest, errorMessage);
}


} // namespace agentinogql
