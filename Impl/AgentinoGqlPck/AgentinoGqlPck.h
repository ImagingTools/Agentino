// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <icomp/TModelCompWrap.h>
#include <icomp/TMakeComponentWrap.h>

// Agentino includes
#include <agentgql/TVisualStatusControllerCompWrap.h>
#include <agentgql/TDocumentRevisionControllerCompWrap.h>
#include <agentinogql/CServiceSubscriberControllerComp.h>
#include <agentinogql/CServiceControllerProxyComp.h>
#include <agentinogql/CTerminalControllerProxyComp.h>
#include <agentinogql/CFileSystemControllerProxyComp.h>
#include <agentinogql/CSecretParamRepresentationControllerComp.h>
#include <agentinogql/CVersionRepositorySettingsControllerComp.h>
#include <agentinogql/CSynchronizedTextParamComp.h>
#include <agentinogql/CSynchronizedServerConnectionComp.h>
#include <agentinogql/CServiceVersionFileSystemComp.h>
#include <agentinogql/CVersionRepositoryFileSystemComp.h>
#include <agentinogql/CAgentCollectionControllerComp.h>
#include <agentinogql/CAgentChangeObserverComp.h>
#include <agentinogql/CTopologyControllerComp.h>
#include <agentinogql/CServiceUpdateControllerComp.h>
#include <agentinogql/CServiceAutoUpdateSchedulerComp.h>
#include <agentinogql/CServiceVersionInstallationTrackerComp.h>
#include <agentinogql/CServiceVersionCollectionControllerComp.h>
#include <agentinogql/CServiceCollectionSubscriberControllerComp.h>
#include <agentinogql/CMirroredServiceCollectionControllerComp.h>
#include <agentinogql/CServiceStatusCollectionSubscriberControllerComp.h>
#include <agentinogql/CModelChangePublisherComp.h>
#include <agentinogql/CAgentsSubscriberProxyControllerComp.h>
#include <agentinogql/CTerminalOutputSubscriberProxyComp.h>
#include <agentinogql/CRemoteDesktopControllerProxyComp.h>
#include <agentinogql/CRemoteDesktopIceServersComp.h>
#include <agentinogql/CRemoteDesktopEventsSubscriberProxyComp.h>
#include <agentinogql/CAgentinoGqlRemoteRepresentationControllerComp.h>
#include <agentinogql/CEnrollmentStoreComp.h>
#include <agentinogql/CEnrollmentGqlControllerComp.h>
#include <agentinogql/CAgentEnrollmentRecord.h>


/**
	AgentinoGqlPck package
*/
namespace AgentinoGqlPck
{


typedef agentinogql::CServiceSubscriberControllerComp ServiceSubscriberController;
typedef agentinogql::CServiceControllerProxyComp ServiceControllerProxy;
typedef agentinogql::CTerminalControllerProxyComp TerminalControllerProxy;
typedef agentinogql::CFileSystemControllerProxyComp FileSystemControllerProxy;
typedef agentinogql::CSecretParamRepresentationControllerComp SecretParamRepresentationController;
typedef agentinogql::CVersionRepositorySettingsControllerComp VersionRepositorySettingsController;
typedef agentinogql::CSynchronizedTextParamComp SynchronizedTextParam;
typedef icomp::TModelCompWrap<agentinogql::CSynchronizedServerConnectionComp> SynchronizedServerConnection;
typedef agentinogql::CServiceVersionFileSystemComp ServiceVersionFileSystem;
typedef agentinogql::CVersionRepositoryFileSystemComp VersionRepositoryFileSystem;
typedef agentinogql::CAgentCollectionControllerComp AgentCollectionController;
typedef icomp::TModelCompWrap<agentinogql::CAgentChangeObserverComp> AgentChangeObserver;
typedef agentinogql::CTopologyControllerComp TopologyController;
typedef agentinogql::CServiceUpdateControllerComp ServiceUpdateController;
typedef agentinogql::CServiceAutoUpdateSchedulerComp ServiceAutoUpdateScheduler;
typedef icomp::TModelCompWrap<agentinogql::CServiceVersionInstallationTrackerComp> ServiceVersionInstallationTracker;
typedef agentinogql::CServiceVersionCollectionControllerComp ServiceVersionCollectionController;
typedef agentinogql::CServiceCollectionSubscriberControllerComp ServiceCollectionSubscriberController;
typedef agentinogql::CMirroredServiceCollectionControllerComp MirroredServiceCollectionController;
typedef agentinogql::CServiceStatusCollectionSubscriberControllerComp ServiceStatusCollectionSubscriberController;
typedef agentinogql::CModelChangePublisherComp ModelChangePublisher;
typedef agentinogql::CAgentsSubscriberProxyControllerComp AgentsSubscriberProxyController;
typedef agentinogql::CTerminalOutputSubscriberProxyComp TerminalOutputSubscriberProxy;
typedef agentinogql::CRemoteDesktopControllerProxyComp RemoteDesktopControllerProxy;
typedef agentinogql::CRemoteDesktopIceServersComp RemoteDesktopIceServers;
typedef agentinogql::CRemoteDesktopEventsSubscriberProxyComp RemoteDesktopEventsSubscriberProxy;
typedef agentinogql::CAgentinoGqlRemoteRepresentationControllerComp AgentinoGqlRemoteRepresentationController;
typedef agentgql::TVisualStatusControllerCompWrap<AgentinoGqlRemoteRepresentationController> AgentinoRemoteVisualStatusController;
typedef agentgql::TDocumentRevisionControllerCompWrap<AgentinoGqlRemoteRepresentationController> AgentinoRemoteDocumentRevisionController;
typedef icomp::TModelCompWrap<agentinogql::CEnrollmentStoreComp> EnrollmentStore;
typedef agentinogql::CEnrollmentGqlControllerComp EnrollmentGqlController;
typedef icomp::TMakeComponentWrap<
					agentinogql::CAgentEnrollmentRecord,
					agentinogql::IAgentEnrollmentRecord,
					iser::ISerializable,
					istd::IChangeable> AgentEnrollmentRecord;


} // namespace AgentinoGqlPck

