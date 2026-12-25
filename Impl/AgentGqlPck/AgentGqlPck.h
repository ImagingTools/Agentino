// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <icomp/TModelCompWrap.h>
#include <icomp/TMakeComponentWrap.h>

// Agentino includes
#include <agentgql/TVisualStatusControllerCompWrap.h>
#include <agentgql/TDocumentRevisionControllerCompWrap.h>
#include <agentgql/CServiceCollectionControllerComp.h>
#include <agentgql/CServiceControllerComp.h>
#include <agentgql/CTerminalControllerComp.h>
#include <agentgql/CAgentIdentityComp.h>
#include <agentgql/CAgentRegistrationClientComp.h>
#include <agentgql/CAgentLogControllerComp.h>
#include <agentgql/CMessageCollectionControllerComp.h>
#include <agentgql/CAgentMessageCollectionControllerComp.h>
#include <agentgql/CAgentSettingsControllerComp.h>
#include <agentgql/CServiceLogSubscriberControllerComp.h>
#include <agentgql/CTerminalOutputPublisherComp.h>
#include <agentgql/CRemoteDesktopControllerComp.h>
#include <agentgql/CRemoteDesktopEventsPublisherComp.h>
#include <agentgql/CAgentGqlRemoteRepresentationControllerComp.h>
#include <agentgql/CAgentConnectionSubscriberControllerComp.h>
#include <agentgql/CAgentServicesRemoteSubscriberProxyComp.h>
#include <agentgql/CAgentTopologyControllerComp.h>
#include <agentgql/CAgentServiceCollectionSyncClientComp.h>
#include <agentgql/CServiceVersionInstallerComp.h>


/**
	AgentGqlPck package
*/
namespace AgentGqlPck
{


typedef agentgql::CServiceCollectionControllerComp ServiceCollectionController;
typedef agentgql::CServiceControllerComp ServiceController;
typedef agentgql::CTerminalControllerComp TerminalController;
typedef agentgql::CAgentIdentityComp AgentIdentity;
typedef agentgql::CAgentRegistrationClientComp AgentRegistrationClient;
typedef agentgql::CAgentLogControllerComp AgentLogController;
typedef agentgql::CMessageCollectionControllerComp MessageCollectionController;
typedef agentgql::CAgentMessageCollectionControllerComp AgentMessageCollectionController;
typedef agentgql::CAgentSettingsControllerComp AgentSettingsController;
typedef agentgql::CServiceLogSubscriberControllerComp ServiceLogSubscriberController;
typedef agentgql::CTerminalOutputPublisherComp TerminalOutputPublisher;
typedef agentgql::CRemoteDesktopControllerComp RemoteDesktopController;
typedef agentgql::CRemoteDesktopEventsPublisherComp RemoteDesktopEventsPublisher;
typedef agentgql::CAgentGqlRemoteRepresentationControllerComp AgentGqlRemoteRepresentationController;
typedef agentgql::CAgentConnectionSubscriberControllerComp AgentConnectionSubscriberController;
typedef agentgql::CAgentServicesRemoteSubscriberProxyComp AgentServicesRemoteSubscriberProxy;
typedef agentgql::CAgentTopologyControllerComp AgentTopologyController;
typedef agentgql::CAgentServiceCollectionSyncClientComp AgentServiceCollectionSyncClient;
typedef agentgql::CServiceVersionInstallerComp ServiceVersionInstaller;
typedef agentgql::TVisualStatusControllerCompWrap<AgentGqlRemoteRepresentationController> AgentRemoteVisualStatusController;
typedef agentgql::TDocumentRevisionControllerCompWrap<AgentGqlRemoteRepresentationController> AgentRemoteDocumentRevisionController;


} // namespace AgentGqlPck

