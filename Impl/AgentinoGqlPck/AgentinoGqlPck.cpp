// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "AgentinoGqlPck.h"


// ACF includes
#include <icomp/export.h>

// ImtCore includes
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/ImtCollection.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/DocumentRevision.h>


namespace AgentinoGqlPck
{


I_EXPORT_PACKAGE(
			"AgentinoGqlPck",
			"Agentino's graphql based components",
			IM_PROJECT("Agentino") IM_COMPANY("ImagingTools") "Agentino");

I_EXPORT_COMPONENT(
			ServiceSubscriberController,
			"Service subscriber controller",
			"GraphQl Service Subscriber Controller");

I_EXPORT_COMPONENT(
			AgentCollectionController,
			"Agent collection controller",
			"GraphQl Agent Collection Controller");

I_EXPORT_COMPONENT(
			AgentChangeObserver,
			"The single server-side observer of agent changes (status, collection, connection)",
			"Agent Change Observer");

I_EXPORT_COMPONENT(
			ServiceControllerProxy,
			"Service controller proxy",
			"Service Controller Proxy");

I_EXPORT_COMPONENT(
			TerminalControllerProxy,
			"Remote terminal controller proxy",
			"Remote Terminal Controller Proxy");

I_EXPORT_COMPONENT(
			FileSystemControllerProxy,
			"File system controller proxy forwarding browse requests to an agent by clientid",
			"File System Controller Proxy Folder Browser");

I_EXPORT_COMPONENT(
			SecretParamRepresentationController,
			"Representation of a secret parameter as a password: shown hidden, sent back",
			"Secret Password Parameter Representation Controller");

I_EXPORT_COMPONENT(
			VersionRepositorySettingsController,
			"Settings of the version repository for the settings page (GetVersionRepositorySettings, SetVersionRepositorySettings)",
			"Version Repository Settings Controller");

I_EXPORT_COMPONENT(
			SynchronizedTextParam,
			"Read-only copy of a text parameter of the settings, safe to read in the worker threads of the server",
			"Synchronized Text Parameter Copy Settings Thread");

I_EXPORT_COMPONENT(
			SynchronizedServerConnection,
			"Read-only copy of a server connection of the settings, safe to read in the worker threads of the server",
			"Synchronized Server Connection Copy Settings Thread");

I_EXPORT_COMPONENT(
			ServiceVersionFileSystem,
			"File system of the folders of the service versions: the version repository when its server is set, otherwise the disk of this server",
			"Service Version File System Repository Disk");

I_EXPORT_COMPONENT(
			VersionRepositoryFileSystem,
			"File system of the version repository with errors an administrator can act on: no connection, a refused sign-in, not found, an error of the repository",
			"Version Repository File System Errors Administrator");

I_EXPORT_COMPONENT(
			TopologyController,
			"Topology controller",
			"Topology controller");

I_EXPORT_COMPONENT(
			ServiceUpdateController,
			"Service types installed on the agents with the number of agents using them (Update page)",
			"Service Update Controller");

I_EXPORT_COMPONENT(
			ServiceAutoUpdateScheduler,
			"Makes the automatic updates of the services when their time comes (Update page, column Auto-update)",
			"Service Auto Update Scheduler Automatic");

I_EXPORT_COMPONENT(
			ServiceVersionInstallationTracker,
			"Installations of the versions of the services on the agents and their states (Update page)",
			"Service Version Installation Tracker Update Install");

I_EXPORT_COMPONENT(
			ServiceVersionCollectionController,
			"Versions of a service type uploaded to the server, with the agents they are installed on (Update page)",
			"Service Version Collection Controller");

I_EXPORT_COMPONENT(
			ServiceCollectionSubscriberController,
			"Service collection subscriber controller",
			"Service Collection Subscriber Controller");

I_EXPORT_COMPONENT(
			MirroredServiceCollectionController,
			"Read surface over the server-side mirror of an agent's services",
			"Mirrored Service Collection Controller");

I_EXPORT_COMPONENT(
			ServiceStatusCollectionSubscriberController,
			"Service status collection subscriber controller",
			"Service Status Collection Subscriber Controller");

I_EXPORT_COMPONENT(
			ModelChangePublisher,
			"Tells the subscribers that the observed model has changed (thread-safe, e.g. the new versions of the services)",
			"Model Change Publisher Subscription Notifier");

I_EXPORT_COMPONENT(
			AgentsSubscriberProxyController,
			"Agent subscriber proxy controller",
			"Agent Subscriber Proxy Controller");

I_EXPORT_COMPONENT(
			AgentinoGqlRemoteRepresentationController,
			"Retranslate requests from argentina to agent",
			"Agentino Retranslate Request Controller");

I_EXPORT_COMPONENT(
			AgentinoRemoteVisualStatusController,
			"Agentino remote visual status controller",
			"Agentino Remote Visual Status Controller");

I_EXPORT_COMPONENT(
			AgentinoRemoteDocumentRevisionController,
			"Agentino remote document revision controller",
			"Agentino Remote Document Revision Controller");

I_EXPORT_COMPONENT(
			EnrollmentStore,
			"Durable agent enrollment store, gate and controller",
			"Agent Enrollment Store");

I_EXPORT_COMPONENT(
			EnrollmentGqlController,
			"GraphQL enrollment admin (approve/reject/revoke/list)",
			"Enrollment GraphQL Controller");

I_EXPORT_COMPONENT(
			AgentEnrollmentRecord,
			"One agent's enrollment record (EnrollmentStore's RecordCollection item)",
			"Agent Enrollment Record");

I_EXPORT_COMPONENT(
			TerminalOutputSubscriberProxy,
			"Terminal output subscriber proxy",
			"Terminal Output Subscriber Proxy");

I_EXPORT_COMPONENT(
			RemoteDesktopControllerProxy,
			"Remote desktop controller proxy",
			"Remote Desktop Controller Proxy");

I_EXPORT_COMPONENT(
			RemoteDesktopIceServers,
			"STUN and TURN servers of the remote desktop sessions, TURN ones with short-lived credentials",
			"Remote Desktop ICE STUN TURN Servers Credentials");

I_EXPORT_COMPONENT(
			RemoteDesktopEventsSubscriberProxy,
			"Remote desktop events subscriber proxy",
			"Remote Desktop Events Subscriber Proxy");


} // namespace AgentinoGqlPck


