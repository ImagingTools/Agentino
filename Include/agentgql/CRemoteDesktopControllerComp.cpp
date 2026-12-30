// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CRemoteDesktopControllerComp.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/RemoteDesktop.h>


namespace agentgql
{


// public static methods

sdl::V1_0::agentino::RemoteDesktopState CRemoteDesktopControllerComp::ToWireState(
			agentinodata::IRemoteDesktopController::SessionState state)
{
	switch (state){
	case agentinodata::IRemoteDesktopController::SS_WAITING_CONFIRMATION:
		return sdl::V1_0::agentino::RemoteDesktopState::WAITING_CONFIRMATION;
	case agentinodata::IRemoteDesktopController::SS_ACCEPTED:
		return sdl::V1_0::agentino::RemoteDesktopState::ACCEPTED;
	case agentinodata::IRemoteDesktopController::SS_CONNECTED:
		return sdl::V1_0::agentino::RemoteDesktopState::CONNECTED;
	case agentinodata::IRemoteDesktopController::SS_DISCONNECTED:
		return sdl::V1_0::agentino::RemoteDesktopState::DISCONNECTED;
	case agentinodata::IRemoteDesktopController::SS_REJECTED:
		return sdl::V1_0::agentino::RemoteDesktopState::REJECTED;
	case agentinodata::IRemoteDesktopController::SS_CLOSED:
		return sdl::V1_0::agentino::RemoteDesktopState::CLOSED;
	case agentinodata::IRemoteDesktopController::SS_STARTING:
	default:
		return sdl::V1_0::agentino::RemoteDesktopState::STARTING;
	}
}


// protected methods

// reimplemented (sdl::V1_0::agentino::CRemoteDesktopGqlHandlerCompBase)

sdl::V1_0::agentino::CRemoteDesktopEventsResponse CRemoteDesktopControllerComp::OnGetRemoteDesktopEvents(
			const sdl::V1_0::agentino::CGetRemoteDesktopEventsGqlRequest& getRemoteDesktopEventsRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CRemoteDesktopEventsResponse response;

	if (!m_sessionManagerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to read remote desktop events. Error: attribute 'RemoteDesktopSessionManager' was not set");

		return response;
	}

	const sdl::V1_0::agentino::GetRemoteDesktopEventsRequestArguments arguments = getRemoteDesktopEventsRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->sessionId.has_value()){
		errorMessage = QStringLiteral("Unable to read remote desktop events. Error: session ID is missing");

		return response;
	}

	const QByteArray sessionId = *arguments.input->sessionId;
	const qint64 fromSequence = arguments.input->fromSequence.has_value() ? qMax(0, int(*arguments.input->fromSequence)) : 0;

	qint64 nextSequence = fromSequence;
	agentinodata::IRemoteDesktopController::SessionState state = agentinodata::IRemoteDesktopController::SS_CLOSED;
	bool active = false;
	const QList<agentinodata::IRemoteDesktopController::Event> events =
				m_sessionManagerCompPtr->GetEvents(sessionId, fromSequence, nextSequence, state, active);

	QList<sdl::V1_0::agentino::CRemoteDesktopEvent> eventList;
	for (const agentinodata::IRemoteDesktopController::Event& event: events){
		sdl::V1_0::agentino::CRemoteDesktopEvent item;
		item.sequence = int(event.sequence);
		if (event.kind == agentinodata::IRemoteDesktopController::EK_SIGNAL){
			item.kind = sdl::V1_0::agentino::RemoteDesktopEventKind::SIGNAL;
			item.data = event.data;
		}
		else{
			item.kind = sdl::V1_0::agentino::RemoteDesktopEventKind::STATE;
			item.state = ToWireState(event.state);
			item.reason = event.reason;
		}

		eventList << item;
	}

	response.sessionId = sessionId;
	response.events.Emplace();
	response.events->FromList(eventList);
	response.nextSequence = int(nextSequence);
	response.state = ToWireState(state);
	response.active = active;

	return response;
}


sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse CRemoteDesktopControllerComp::OnOpenRemoteDesktopSession(
			const sdl::V1_0::agentino::COpenRemoteDesktopSessionGqlRequest& openRemoteDesktopSessionRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::COpenRemoteDesktopSessionResponse response;
	response.started = false;

	if (!m_sessionManagerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to open remote desktop session. Error: attribute 'RemoteDesktopSessionManager' was not set");

		return response;
	}

	const sdl::V1_0::agentino::OpenRemoteDesktopSessionRequestArguments arguments = openRemoteDesktopSessionRequest.GetRequestedArguments();

	agentinodata::IRemoteDesktopController::OpenOptions options;
	if (arguments.input.has_value()){
		options.viewOnly = arguments.input->viewOnly.has_value() && *arguments.input->viewOnly;
		if (arguments.input->operatorName.has_value()){
			options.operatorName = *arguments.input->operatorName;
		}
		options.unattended = arguments.input->unattended.has_value() && *arguments.input->unattended;
		if (arguments.input->iceServers.has_value()){
			istd::TNullableValue<imtsdl::TElementList<sdl::V1_0::agentino::CRemoteDesktopIceServerInput>> serverList = *arguments.input->iceServers;
			for (const istd::TNullableValue<sdl::V1_0::agentino::CRemoteDesktopIceServerInput>& server : *serverList.GetPtr()){
				if (!server.has_value() || !server->url.has_value() || server->url->isEmpty()){
					continue;
				}
				agentinodata::IRemoteDesktopController::IceServer iceServer;
				iceServer.url = *server->url;
				if (server->username.has_value()){
					iceServer.username = *server->username;
				}
				if (server->credential.has_value()){
					iceServer.credential = *server->credential;
				}
				options.iceServers.append(iceServer);
			}
		}
	}

	bool unattended = false;
	const QByteArray sessionId = m_sessionManagerCompPtr->OpenSession(options, unattended, errorMessage);

	response.sessionId = sessionId;
	response.started = !sessionId.isEmpty();
	response.unattended = unattended;

	return response;
}


sdl::V1_0::agentino::CSendRemoteDesktopSignalResponse CRemoteDesktopControllerComp::OnSendRemoteDesktopSignal(
			const sdl::V1_0::agentino::CSendRemoteDesktopSignalGqlRequest& sendRemoteDesktopSignalRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CSendRemoteDesktopSignalResponse response;
	response.accepted = false;

	if (!m_sessionManagerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to send remote desktop signal. Error: attribute 'RemoteDesktopSessionManager' was not set");

		return response;
	}

	const sdl::V1_0::agentino::SendRemoteDesktopSignalRequestArguments arguments = sendRemoteDesktopSignalRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->sessionId.has_value() || !arguments.input->data.has_value()){
		errorMessage = QStringLiteral("Unable to send remote desktop signal. Error: session ID or data is missing");

		return response;
	}

	response.accepted = m_sessionManagerCompPtr->SendSignal(*arguments.input->sessionId, *arguments.input->data);

	return response;
}


sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse CRemoteDesktopControllerComp::OnCloseRemoteDesktopSession(
			const sdl::V1_0::agentino::CCloseRemoteDesktopSessionGqlRequest& closeRemoteDesktopSessionRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CCloseRemoteDesktopSessionResponse response;
	response.closed = false;

	if (!m_sessionManagerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to close remote desktop session. Error: attribute 'RemoteDesktopSessionManager' was not set");

		return response;
	}

	const sdl::V1_0::agentino::CloseRemoteDesktopSessionRequestArguments arguments = closeRemoteDesktopSessionRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->sessionId.has_value()){
		errorMessage = QStringLiteral("Unable to close remote desktop session. Error: session ID is missing");

		return response;
	}

	response.closed = m_sessionManagerCompPtr->CloseSession(*arguments.input->sessionId);

	return response;
}


} // namespace agentgql
