// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Agentino includes
#include <agentinodata/IRemoteDesktopController.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/RemoteDesktop_fwd.h>


namespace agentgql
{


/**
	Agent side GraphQL resolver for the remote desktop feature.

	Thin per-request adapter, delegates to the persistent
	\ref agentinodata::CRemoteDesktopSessionManagerComp (same split as the terminal).

	Only the handlers of the connection to the Agentino server get the session manager (the
	server authenticates the operators and checks their permissions). The handlers of the
	agent's own HTTP and WebSocket ports go without it, and every command is refused there.

	\ingroup RemoteDesktop
*/
class CRemoteDesktopControllerComp: public sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase
{
public:
	typedef sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase BaseClass;

	I_BEGIN_COMPONENT(CRemoteDesktopControllerComp);
		I_ASSIGN(m_sessionManagerCompPtr, "RemoteDesktopSessionManager", "Remote desktop session manager running the helper processes; not set, the remote desktop is not available", false, "RemoteDesktopSessionManager");
	I_END_COMPONENT;

	/** Wire representation of a session event, shared with the publisher. */
	static sdl::V1_0::agentino::RemoteDesktopState ToWireState(agentinodata::IRemoteDesktopController::SessionState state);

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

protected:
	I_REF(agentinodata::IRemoteDesktopController, m_sessionManagerCompPtr);
};


} // namespace agentgql
