// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "AgentGqlPck.h"


// ACF includes
#include <icomp/export.h>

// ImtCore includes
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/ImtCollection.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/DocumentRevision.h>


namespace AgentGqlPck
{


I_EXPORT_PACKAGE(
			"AgentGqlPck",
			"Agent's graphql based components",
			IM_PROJECT("Agentino") IM_COMPANY("ImagingTools") "Agentino");

I_EXPORT_COMPONENT(
			ServiceCollectionController,
			"Service collection controller",
			"GraphQl Service Collection Controller");

I_EXPORT_COMPONENT(
			ServiceController,
			"Service controller for manage the service",
			"GraphQl Service Controller");

I_EXPORT_COMPONENT(
			TerminalController,
			"Remote terminal controller",
			"GraphQl Remote Terminal Controller");

I_EXPORT_COMPONENT(
			AgentIdentity,
			"Agent id of this installation, bound to the computer",
			"Agent Identity Id Machine Binding");

I_EXPORT_COMPONENT(
			AgentRegistrationClient,
			"Announces this agent to the central server on every (re)connect",
			"Agent Registration Client");

I_EXPORT_COMPONENT(
			AgentLogController,
			"Agent log controller",
			"Agent Log Controller");

I_EXPORT_COMPONENT(
			MessageCollectionController,
			"Message collection controller",
			"Message Collection Controller");

I_EXPORT_COMPONENT(
			AgentMessageCollectionController,
			"Agent message collection controller",
			"Agent Message Collection Controller");

I_EXPORT_COMPONENT(
			AgentSettingsController,
			"Agent settings controller",
			"Agent Settings Controller");

I_EXPORT_COMPONENT(
			ServiceLogSubscriberController,
			"Service log subscriber controller",
			"Service Log Subscriber Controller");

I_EXPORT_COMPONENT(
			AgentGqlRemoteRepresentationController,
			"Retranslate requests from argent to servicies",
			"Agentino Retranslate Request Controller");

I_EXPORT_COMPONENT(
			AgentConnectionSubscriberController,
			"Agent connection subscriber controller",
			"Agent Connection Subscriber Controller");

I_EXPORT_COMPONENT(
			AgentServicesRemoteSubscriberProxy,
			"Agent services remote subscriber controller",
			"Agent Services Remote Subscriber Controller");

I_EXPORT_COMPONENT(
			AgentTopologyController,
			"Agent local topology controller",
			"Agent Local Topology Controller");

I_EXPORT_COMPONENT(
			AgentRemoteVisualStatusController,
			"Agent remote visual status controller",
			"Agent Remote Visual Status Controller");

I_EXPORT_COMPONENT(
			AgentRemoteDocumentRevisionController,
			"Agent remote document revision controller",
			"Agent Remote Document Revision Controller");

I_EXPORT_COMPONENT(
			AgentServiceCollectionSyncClient,
			"Pushes local service-collection changes to the central server over WebSocket",
			"Agent Service Collection Sync Client");

I_EXPORT_COMPONENT(
			ServiceVersionInstaller,
			"Updates the services to the versions uploaded to the server: download, stop, unpack, start",
			"Service Version Installer Update Install");

I_EXPORT_COMPONENT(
			TerminalOutputPublisher,
			"Terminal output publisher",
			"Terminal Output Publisher");

I_EXPORT_COMPONENT(
			RemoteDesktopController,
			"Remote desktop controller",
			"GraphQl Remote Desktop Controller");

I_EXPORT_COMPONENT(
			RemoteDesktopEventsPublisher,
			"Remote desktop events publisher",
			"Remote Desktop Events Publisher");


} // namespace AgentGqlPck


