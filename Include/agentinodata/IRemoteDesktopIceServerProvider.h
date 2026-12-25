// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QList>

// ACF includes
#include <istd/IPolymorphic.h>

// Agentino includes
#include <agentinodata/IRemoteDesktopController.h>


namespace agentinodata
{


/**
	The STUN and TURN servers of the remote desktop sessions, so that computers in different
	networks reach each other: STUN finds the public address of each side, a TURN server relays
	the media when no direct path works.

	\ingroup RemoteDesktop
*/
class IRemoteDesktopIceServerProvider: virtual public istd::IPolymorphic
{
public:
	/**
		Servers of the peer connection of a new session, TURN ones with credentials for it.
		\param userId The operator who opens the session, part of the TURN user name, so that the
					logs of the TURN server tell whose session it was.
	*/
	virtual QList<IRemoteDesktopController::IceServer> GetIceServers(const QByteArray& userId) const = 0;
};


} // namespace agentinodata


