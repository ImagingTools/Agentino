// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QStringList>

// ACF includes
#include <icomp/CComponentBase.h>
#include <ilog/TLoggerCompWrap.h>
#include <iprm/ITextParam.h>

// Agentino includes
#include <agentinodata/IRemoteDesktopIceServerProvider.h>


namespace agentinogql
{


/**
	The STUN and TURN servers of the remote desktop sessions, from the settings of the server.

	\c IceServers lists the servers, separated by spaces, commas or new lines:
	- \c stun:host[:port] - finds the public address of each side;
	- \c turn:host[:port][?transport=udp|tcp] or \c turns:host[:port] - relays the media when no
	  direct path works. A TURN server gets short-lived credentials made with \c TurnSecret, the
	  shared secret of the TURN server (coturn: \c use-auth-secret and \c static-auth-secret,
	  the "TURN REST API"): the user name is "<expiry>:<user>", the password the Base64 of the
	  HMAC-SHA1 of the user name with the secret. Fixed credentials may be given in the URL
	  instead: \c turn:user:password@host:port (user and password percent-encoded).

	A TURN server with neither is left out. The credentials go to the agent, the helper and the
	browser of the operator for the session only; the secret stays on the server.

	\ingroup RemoteDesktop
*/
class CRemoteDesktopIceServersComp:
			public ilog::CLoggerComponentBase,
			virtual public agentinodata::IRemoteDesktopIceServerProvider
{
public:
	typedef ilog::CLoggerComponentBase BaseClass;
	typedef agentinodata::IRemoteDesktopController::IceServer IceServer;

	I_BEGIN_COMPONENT(CRemoteDesktopIceServersComp);
		I_REGISTER_INTERFACE(agentinodata::IRemoteDesktopIceServerProvider);
		I_ASSIGN(m_serversCompPtr, "IceServers", "STUN and TURN servers separated by spaces, commas or new lines: stun:host[:port], turn:host[:port][?transport=udp|tcp], turns:host[:port], turn:user:password@host[:port] for fixed credentials; none: the local network only", false, "IceServers");
		I_ASSIGN(m_turnSecretCompPtr, "TurnSecret", "Shared secret of the TURN servers (coturn static-auth-secret): short-lived credentials of a session are made with it", false, "TurnSecret");
		I_ASSIGN(m_credentialLifetimeAttrPtr, "CredentialLifetime", "Seconds the TURN credentials of a session stay valid; a session that lasts longer loses the relay", true, 86400);
	I_END_COMPONENT;

	// reimplemented (agentinodata::IRemoteDesktopIceServerProvider)
	virtual QList<IceServer> GetIceServers(const QByteArray& userId) const override;

	/**
		Servers of \p text, TURN ones with credentials.
		\param expiry Unix time the credentials made with \p secret end at.
		\param problems Filled with the reasons servers are left out, without credentials.
	*/
	static QList<IceServer> ParseServers(
				const QString& text,
				const QByteArray& secret,
				const QByteArray& userId,
				qint64 expiry,
				QStringList& problems);

	/**
		Credentials of the TURN REST API: \p username "<expiry>:<userId>", \p credential the Base64
		of the HMAC-SHA1 of the user name with \p secret.
	*/
	static void MakeTurnCredentials(
				const QByteArray& secret,
				const QByteArray& userId,
				qint64 expiry,
				QString& username,
				QString& credential);

private:
	I_REF(iprm::ITextParam, m_serversCompPtr);
	I_REF(iprm::ITextParam, m_turnSecretCompPtr);
	I_ATTR(int, m_credentialLifetimeAttrPtr);
};


} // namespace agentinogql


