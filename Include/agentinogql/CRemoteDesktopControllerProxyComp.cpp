// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CRemoteDesktopControllerProxyComp.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/RemoteDesktop.h>


// Qt includes
#include <QtCore/QMutexLocker>

// ImtCore includes
#include <imtauth/IUserInfo.h>
#include <imtgql/CGqlRequest.h>
#include <imtgql/IGqlContext.h>
#include <imtservergql/imtservergql.h>


namespace agentinogql
{


namespace
{


const QByteArray s_auditSessionOpened = QByteArrayLiteral("RemoteDesktopSessionOpened");
const QByteArray s_auditSessionRefused = QByteArrayLiteral("RemoteDesktopSessionRefused");
const QByteArray s_auditSessionClosed = QByteArrayLiteral("RemoteDesktopSessionClosed");


} // namespace


QMutex CRemoteDesktopControllerProxyComp::s_sessionOwnersMutex;
QMap<QByteArray, CRemoteDesktopControllerProxyComp::SessionOwner> CRemoteDesktopControllerProxyComp::s_sessionOwners;


// public static methods

bool CRemoteDesktopControllerProxyComp::IsSessionOwner(const QByteArray& sessionId, const QByteArray& userId)
{
	QMutexLocker locker(&s_sessionOwnersMutex);

	const auto it = s_sessionOwners.constFind(sessionId);

	return it != s_sessionOwners.constEnd() && it->userId == userId;
}


// protected methods

// reimplemented (sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase)

sdl::V1_0::agentino::CRemoteDesktopEventsResponse CRemoteDesktopControllerProxyComp::OnGetRemoteDesktopEvents(
			const sdl::V1_0::agentino::CGetRemoteDesktopEventsGqlRequest& /*getRemoteDesktopEventsRequest*/,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	if (!CheckSessionOwnership(gqlRequest, errorMessage)){
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");

		return sdl::V1_0::agentino::CRemoteDesktopEventsResponse();
	}

	sdl::V1_0::agentino::CRemoteDesktopEventsResponse retVal =
				ForwardToAgent<sdl::V1_0::agentino::CRemoteDesktopEventsResponse>(gqlRequest, errorMessage);

	// The agent reports the session as ended (or unknown): forget its owner.
	if (errorMessage.isEmpty() && retVal.active.HasValue() && !retVal.active.GetValue()){
		QMutexLocker locker(&s_sessionOwnersMutex);
		s_sessionOwners.remove(ExtractSessionId(gqlRequest));
	}

	return retVal;
}


sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse CRemoteDesktopControllerProxyComp::OnOpenRemoteDesktopSession(
			const sdl::V1_0::agentino::COpenRemoteDesktopSessionGqlRequest& /*openRemoteDesktopSessionRequest*/,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	const QByteArray agentId = gqlRequest.GetHeader(QByteArrayLiteral("clientid"));

	if (!IsTlsSatisfied()){
		errorMessage = QStringLiteral(
					"Remote desktop requires TLS on the server. Enable SSL in the server settings "
					"(or, for test setups only, allow remote desktop without TLS)");
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");
		ReportAudit(gqlRequest, s_auditSessionRefused, false, QStringLiteral("Refused for the agent '%1': the server runs without TLS").arg(QString::fromUtf8(agentId)));

		return sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse();
	}

	// The name shown to the user on the agent machine is the authenticated one, whatever the
	// GUI sent.
	imtgql::CGqlRequest agentRequest(gqlRequest.GetRequestType());
	if (!agentRequest.CopyFrom(gqlRequest)){
		errorMessage = QStringLiteral("Unable to open remote desktop session: request could not be prepared");
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");

		return sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse();
	}
	// Only the wish for a view-only session comes from the GUI, the rest is set here.
	const imtgql::CGqlParamObject* inputPtr = gqlRequest.GetParamObject("input");
	imtgql::CGqlParamObject input;
	input.InsertParam("operatorName", QVariant(ExtractUserName(gqlRequest)));

	// Control needs its own permission; without it the session is view-only, whatever was asked.
	bool viewOnly = inputPtr != nullptr && inputPtr->GetParamArgumentValue("viewOnly").toBool();
	if (!viewOnly){
		QString refusalReason;
		if (!imtservergql::CheckPermissions(gqlRequest, m_checkPermissionCompPtr.GetPtr(), {QByteArrayLiteral("/AgentinoManagement/AgentManagement/RemoteDesktopControl")}, refusalReason)){
			viewOnly = true;
			SendInfoMessage(0, QStringLiteral("Remote desktop: view only, %1").arg(refusalReason), "CRemoteDesktopControllerProxyComp");
		}
	}
	input.InsertParam("viewOnly", QVariant(viewOnly));

	// Without confirmation only for an operator with its permission; the agent still needs the
	// local policy of the computer. A value sent by the GUI is replaced.
	QString unattendedRefusal;
	const bool unattendedRequested = imtservergql::CheckPermissions(
				gqlRequest, m_checkPermissionCompPtr.GetPtr(), {QByteArrayLiteral("/AgentinoManagement/AgentManagement/RemoteDesktopUnattended")}, unattendedRefusal);
	input.InsertParam("unattended", QVariant(unattendedRequested));

	// The servers of the connection come from the settings of the server. None: the field is left
	// out, an agent of a version without it takes the request as before.
	QList<imtgql::CGqlParamObject> iceServers;
	if (m_iceServersCompPtr.IsValid()){
		for (const agentinodata::IRemoteDesktopController::IceServer& server: m_iceServersCompPtr->GetIceServers(ExtractUserId(gqlRequest))){
			imtgql::CGqlParamObject item;
			item.InsertParam("url", QVariant(server.url));
			if (!server.username.isEmpty()){
				item.InsertParam("username", QVariant(server.username));
				item.InsertParam("credential", QVariant(server.credential));
			}
			iceServers.append(item);
		}
	}
	if (!iceServers.isEmpty()){
		input.InsertParam("iceServers", iceServers);
	}
	agentRequest.AddParam("input", input);

	// The agent serves one session at a time. One the same operator left behind (tab closed,
	// network lost) would refuse the new one until its idle timeout.
	CloseEarlierSessionsOfUser(gqlRequest, agentId);

	sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse retVal =
				ForwardToAgent<sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse>(agentRequest, errorMessage);

	const bool started = errorMessage.isEmpty() && retVal.sessionId.HasValue() && !retVal.sessionId.GetValue().isEmpty();
	const bool unattended = started && retVal.unattended.HasValue() && retVal.unattended.GetValue();
	if (started){
		QMutexLocker locker(&s_sessionOwnersMutex);
		s_sessionOwners.insert(retVal.sessionId.GetValue(), SessionOwner{ExtractUserId(gqlRequest), agentId});
	}

	ReportAudit(
				gqlRequest,
				started ? s_auditSessionOpened : s_auditSessionRefused,
				started,
				started
							? QStringLiteral("Session '%1' requested on the agent '%2'%3%4").arg(
										QString::fromUtf8(retVal.sessionId.GetValue()),
										QString::fromUtf8(agentId),
										viewOnly ? QStringLiteral(" (view only)") : QString(),
										unattended ? QStringLiteral(" (unattended, without confirmation)") : QString())
							: QStringLiteral("Not started on the agent '%1': %2").arg(QString::fromUtf8(agentId), errorMessage));

	return retVal;
}


sdl::V1_0::agentino::CSendRemoteDesktopSignalResponse CRemoteDesktopControllerProxyComp::OnSendRemoteDesktopSignal(
			const sdl::V1_0::agentino::CSendRemoteDesktopSignalGqlRequest& /*sendRemoteDesktopSignalRequest*/,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	if (!CheckSessionOwnership(gqlRequest, errorMessage)){
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");

		return sdl::V1_0::agentino::CSendRemoteDesktopSignalResponse();
	}

	return ForwardToAgent<sdl::V1_0::agentino::CSendRemoteDesktopSignalResponse>(gqlRequest, errorMessage);
}


sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse CRemoteDesktopControllerProxyComp::OnCloseRemoteDesktopSession(
			const sdl::V1_0::agentino::CCloseRemoteDesktopSessionGqlRequest& /*closeRemoteDesktopSessionRequest*/,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	if (!CheckSessionOwnership(gqlRequest, errorMessage)){
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");

		return sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse();
	}

	sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse retVal =
				ForwardToAgent<sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse>(gqlRequest, errorMessage);

	const QByteArray sessionId = ExtractSessionId(gqlRequest);
	{
		QMutexLocker locker(&s_sessionOwnersMutex);
		s_sessionOwners.remove(sessionId);
	}

	ReportAudit(gqlRequest, s_auditSessionClosed, errorMessage.isEmpty(), QStringLiteral("Session '%1' closed by the operator").arg(QString::fromUtf8(sessionId)));

	return retVal;
}


// private methods

template <class SdlResponse>
SdlResponse CRemoteDesktopControllerProxyComp::ForwardToAgent(
			const imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	if (gqlRequest.GetHeader(QByteArrayLiteral("clientid")).isEmpty()){
		errorMessage = QStringLiteral(
					"Unable to serve remote desktop request. Error: request header 'clientid' (agent id) is missing");
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");

		return SdlResponse();
	}

	// Permissions are checked by the base (CreateResponse -> CheckPermissions) before this.
	SdlResponse retVal = SendModelRequest<SdlResponse>(gqlRequest, errorMessage);
	if (!errorMessage.isEmpty()){
		SendErrorMessage(0, errorMessage, "CRemoteDesktopControllerProxyComp");

		return SdlResponse();
	}

	return retVal;
}


bool CRemoteDesktopControllerProxyComp::IsTlsSatisfied() const
{
	if (m_allowWithoutTlsCompPtr.IsValid() && m_allowWithoutTlsCompPtr->IsEnabled()){
		return true;
	}

	if (!m_sslConfigurationCompPtr.IsValid()){
		return false;
	}

	const iprm::IEnableableParam* enableSslPtr =
				dynamic_cast<const iprm::IEnableableParam*>(m_sslConfigurationCompPtr->GetParameter("EnableSsl"));

	return enableSslPtr != nullptr && enableSslPtr->IsEnabled();
}


bool CRemoteDesktopControllerProxyComp::CheckSessionOwnership(
			const imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	const QByteArray sessionId = ExtractSessionId(gqlRequest);
	if (sessionId.isEmpty()){
		errorMessage = QStringLiteral("Remote desktop session ID is missing");

		return false;
	}

	QMutexLocker locker(&s_sessionOwnersMutex);

	const auto it = s_sessionOwners.constFind(sessionId);
	if (it == s_sessionOwners.constEnd()){
		errorMessage = QStringLiteral("Unknown or expired remote desktop session");

		return false;
	}
	if (it->userId != ExtractUserId(gqlRequest)){
		errorMessage = QStringLiteral("This remote desktop session belongs to another user");

		return false;
	}

	return true;
}


void CRemoteDesktopControllerProxyComp::CloseEarlierSessionsOfUser(
			const imtgql::CGqlRequest& gqlRequest,
			const QByteArray& agentId) const
{
	const QByteArray userId = ExtractUserId(gqlRequest);
	if (userId.isEmpty() || agentId.isEmpty()){
		return;
	}

	QList<QByteArray> sessionIds;
	{
		QMutexLocker locker(&s_sessionOwnersMutex);

		for (auto it = s_sessionOwners.begin(); it != s_sessionOwners.end();){
			if (it->userId != userId || it->agentId != agentId){
				++it;
			}
			else if (it->replaced){
				// Replaced before: its window had the time to read its end.
				it = s_sessionOwners.erase(it);
			}
			else{
				sessionIds.append(it.key());
				it->replaced = true;
				++it;
			}
		}
	}

	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();
	for (const QByteArray& sessionId: sessionIds){
		// The same user and headers (agent id) as the request that opens the new session.
		imtgql::CGqlRequest closeRequest(imtgql::IGqlRequest::RT_MUTATION);
		if (gqlContextPtr != nullptr){
			imtgql::IGqlContextUniquePtr contextCopyPtr;
			contextCopyPtr.MoveCastedPtr(gqlContextPtr->CloneMe());
			if (contextCopyPtr.IsValid()){
				closeRequest.SetGqlContext(imtgql::IGqlContextSharedPtr::CreateFromUnique(std::move(contextCopyPtr)));
			}
		}

		sdl::V1_0::agentino::CloseRemoteDesktopSessionRequestArguments arguments;
		arguments.input.emplace().sessionId = sessionId;

		QString errorMessage;
		if (!sdl::V1_0::agentino::CCloseRemoteDesktopSessionGqlRequest::SetupGqlRequest(closeRequest, arguments)){
			errorMessage = QStringLiteral("request could not be prepared");
		}
		else{
			closeRequest.AddSimpleField(QByteArrayLiteral("closed"));
			ForwardToAgent<sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse>(closeRequest, errorMessage);
		}

		ReportAudit(
					gqlRequest,
					s_auditSessionClosed,
					errorMessage.isEmpty(),
					errorMessage.isEmpty()
								? QStringLiteral("Session '%1' closed: replaced by a new session of the same operator").arg(QString::fromUtf8(sessionId))
								: QStringLiteral("Session '%1' replaced by a new session of the same operator, closing it on the agent failed: %2").arg(QString::fromUtf8(sessionId), errorMessage));
	}
}


void CRemoteDesktopControllerProxyComp::ReportAudit(
			const imtgql::CGqlRequest& gqlRequest,
			const QByteArray& eventId,
			bool success,
			const QString& details) const
{
	const QString userName = ExtractUserName(gqlRequest);
	SendInfoMessage(0, QStringLiteral("Remote desktop: %1 (%2)").arg(details, userName), "CRemoteDesktopControllerProxyComp");

	if (!m_securityAuditLogCompPtr.IsValid()){
		return;
	}

	imtauth::ISecurityAuditLog::Event event;
	event.eventId = eventId;
	event.outcome = success ? imtauth::ISecurityAuditLog::O_SUCCESS : imtauth::ISecurityAuditLog::O_FAILURE;
	event.severity = success ? imtauth::ISecurityAuditLog::S_INFO : imtauth::ISecurityAuditLog::S_WARNING;
	event.actorId = ExtractUserId(gqlRequest);
	event.subjectId = gqlRequest.GetHeader(QByteArrayLiteral("clientid"));
	event.details = details;

	m_securityAuditLogCompPtr->ReportSecurityEvent(event);
}


QByteArray CRemoteDesktopControllerProxyComp::ExtractSessionId(const imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::CGqlParamObject* inputPtr = gqlRequest.GetParamObject("input");
	if (inputPtr == nullptr){
		return QByteArray();
	}

	return inputPtr->GetParamArgumentValue("sessionId").toByteArray();
}


QByteArray CRemoteDesktopControllerProxyComp::ExtractUserId(const imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();

	return gqlContextPtr != nullptr ? gqlContextPtr->GetUserId() : QByteArray();
}


QString CRemoteDesktopControllerProxyComp::ExtractUserName(const imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();
	if (gqlContextPtr == nullptr){
		return QString();
	}

	const imtauth::IUserInfo* userInfoPtr = gqlContextPtr->GetUserInfo();
	if (userInfoPtr != nullptr && !userInfoPtr->GetName().isEmpty()){
		return userInfoPtr->GetName();
	}

	return QString::fromUtf8(gqlContextPtr->GetUserId());
}


} // namespace agentinogql
