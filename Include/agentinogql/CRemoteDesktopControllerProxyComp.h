// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMap>
#include <QtCore/QMutex>

// ACF includes
#include <iprm/IEnableableParam.h>
#include <iprm/IParamsSet.h>

// ImtCore includes
#include <imtauth/ISecurityAuditLog.h>
#include <imtclientgql/TClientRequestManagerCompWrap.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/RemoteDesktop_fwd.h>

// Agentino includes
#include <agentinodata/IRemoteDesktopIceServerProvider.h>


namespace agentinogql
{


/**
	Server side proxy for the remote desktop feature.

	Forwards every request to the agent named by the \c clientid header, like
	\ref CTerminalControllerProxyComp, and adds what only the server can decide:
	- TLS: a session is refused unless the server runs with TLS (\c SslConfiguration,
	  parameter \c EnableSsl) or \c AllowWithoutTls is enabled (on by default for now; to be
	  turned off on servers reachable from outside the local network). Signaling
	  carries the DTLS fingerprints of the peers: over plain HTTP anyone on the path could
	  replace them and read the screen.
	- The operator name shown to the user comes from the authenticated user, never from the
	  GUI.
	- The STUN and TURN servers of the session (\c IceServers), TURN ones with short-lived
	  credentials: none from the GUI is taken.
	- Session ownership: only the user who opened a session may use it (fail-closed, as for
	  the terminal). A new session of the same user on the same agent replaces the user's
	  earlier one there (a closed tab or a lost network leaves it waiting on the agent);
	  a session of another user still blocks it.
	- Security audit: opened, refused and closed sessions (\c SecurityAuditLog).

	\ingroup RemoteDesktop
*/
class CRemoteDesktopControllerProxyComp:
			public imtclientgql::TClientRequestManagerCompWrap<
										sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase>
{
public:
	typedef imtclientgql::TClientRequestManagerCompWrap<
				sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase> BaseClass;

	I_BEGIN_COMPONENT(CRemoteDesktopControllerProxyComp);
		I_ASSIGN(m_sslConfigurationCompPtr, "SslConfiguration", "SSL configuration of the server; its parameter 'EnableSsl' tells whether clients connect over TLS", false, "SslConfiguration");
		I_ASSIGN(m_allowWithoutTlsCompPtr, "AllowWithoutTls", "If enabled, remote desktop sessions are allowed on a server without TLS (test setups only)", false, "AllowWithoutTls");
		I_ASSIGN(m_securityAuditLogCompPtr, "SecurityAuditLog", "Audit log of opened, refused and closed remote desktop sessions", false, "SecurityAuditLog");
		I_ASSIGN(m_iceServersCompPtr, "IceServers", "STUN and TURN servers of the sessions, so that computers in other networks are reached; not set: the local network only", false, "IceServers");
	I_END_COMPONENT;

	/**
		\return true if \p userId opened the session \p sessionId and it was not closed since.
		Used by the subscription proxy as well.
	*/
	static bool IsSessionOwner(const QByteArray& sessionId, const QByteArray& userId);

protected:
	// reimplemented (sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase)
	virtual sdl::V1_0::agentino::CRemoteDesktopEventsResponse OnGetRemoteDesktopEvents(
				const sdl::V1_0::agentino::CGetRemoteDesktopEventsGqlRequest& getRemoteDesktopEventsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse OnOpenRemoteDesktopSession(
				const sdl::V1_0::agentino::COpenRemoteDesktopSessionGqlRequest& openRemoteDesktopSessionRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CSendRemoteDesktopSignalResponse OnSendRemoteDesktopSignal(
				const sdl::V1_0::agentino::CSendRemoteDesktopSignalGqlRequest& sendRemoteDesktopSignalRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse OnCloseRemoteDesktopSession(
				const sdl::V1_0::agentino::CCloseRemoteDesktopSessionGqlRequest& closeRemoteDesktopSessionRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;

private:
	template <class SdlResponse>
	SdlResponse ForwardToAgent(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const;

	bool IsTlsSatisfied() const;
	bool CheckSessionOwnership(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const;
	/**
		Closes on the agent \p agentId the sessions the user of \p gqlRequest opened there
		earlier. They stay known as replaced, so the window that had one still reads its end;
		only the last replaced one per user and agent is kept. Errors of the agent are logged
		only: the session may be gone already.
	*/
	void CloseEarlierSessionsOfUser(const imtgql::CGqlRequest& gqlRequest, const QByteArray& agentId) const;
	void ReportAudit(
				const imtgql::CGqlRequest& gqlRequest,
				const QByteArray& eventId,
				bool success,
				const QString& details) const;

	static QByteArray ExtractSessionId(const imtgql::CGqlRequest& gqlRequest);
	static QByteArray ExtractUserId(const imtgql::CGqlRequest& gqlRequest);
	static QString ExtractUserName(const imtgql::CGqlRequest& gqlRequest);

private:
	I_REF(iprm::IParamsSet, m_sslConfigurationCompPtr);
	I_REF(iprm::IEnableableParam, m_allowWithoutTlsCompPtr);
	I_REF(imtauth::ISecurityAuditLog, m_securityAuditLogCompPtr);
	I_REF(agentinodata::IRemoteDesktopIceServerProvider, m_iceServersCompPtr);

	struct SessionOwner
	{
		QByteArray userId;
		QByteArray agentId;
		bool replaced = false; // closed for a new session of the same user
	};

	// Shared by all instances (one per request handler worker), as in the terminal proxy.
	static QMutex s_sessionOwnersMutex;
	static QMap<QByteArray, SessionOwner> s_sessionOwners; // sessionId -> owner
};


} // namespace agentinogql
