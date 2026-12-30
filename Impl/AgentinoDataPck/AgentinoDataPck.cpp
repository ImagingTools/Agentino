// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "AgentinoDataPck.h"


// ACF includes
#include <icomp/export.h>


namespace AgentinoDataPck
{


I_EXPORT_PACKAGE(
			"AgentinoDataPck",
			"Agentino domain data components",
			IM_PROJECT("Agentino") IM_COMPANY("ImagingTools") "Agentino");

I_EXPORT_COMPONENT(
			ServiceInfo,
			"Service information",
			"Service Information");

I_EXPORT_COMPONENT(
			ServiceCompositeInfo,
			"Service composed information",
			"Service Composed Information");

I_EXPORT_COMPONENT(
			AgentServiceCompositeInfo,
			"Agent local service composed information",
			"Agent Local Service Composed Information");

I_EXPORT_COMPONENT(
			AgentInfo,
			"Agent information",
			"Agent Information");

I_EXPORT_COMPONENT(
			ServiceController,
			"Event-sourced service supervisor (IServiceController)",
			"Agent Service Controller / Supervisor");

I_EXPORT_COMPONENT(
			TerminalSessionManager,
			"Remote terminal session manager",
			"Remote Terminal Session Manager");

I_EXPORT_COMPONENT(
			RemoteDesktopSessionManager,
			"Remote desktop session manager: runs AgentinoDesktopHost in the user session",
			"Remote Desktop Session Manager");

I_EXPORT_COMPONENT(
			AgentServiceManager,
			"ServiceManager role over agent nested service mirrors (R1.4 split)",
			"Agent Service Manager");

I_EXPORT_COMPONENT(
			ServiceStatusInfo,
			"Service status info",
			"Service Status Info");

I_EXPORT_COMPONENT(
			AgentStatusInfo,
			"Agent status info",
			"Agent Status Info");

I_EXPORT_COMPONENT(
			ProcessHost,
			"Supervised child process host",
			"Process Host");

I_EXPORT_COMPONENT(
			ServiceTypeCatalog,
			"Service-type plugin catalog (load once per type)",
			"Service Type Catalog");

I_EXPORT_COMPONENT(
			TopologyGroup,
			"User-defined group of the service topology",
			"Topology Group Composite");

I_EXPORT_COMPONENT(
			TopologyView,
			"User-defined view (grouping) of the service topology",
			"Topology View Grouping");

I_EXPORT_COMPONENT(
			ServiceVersionInfo,
			"Version of a service type uploaded to the server",
			"Service Version Info");

I_EXPORT_COMPONENT(
			ServiceVersionFolders,
			"Folders on the server the versions of the services are chosen in, per service type and operating system",
			"Service Version Folders");

I_EXPORT_COMPONENT(
			ServiceVersionUpdates,
			"New versions of the services: the folders of the versions looked into for new folders when they change (the disk of this server is watched, the version repository tells its changes by a subscription)",
			"Service Version Updates New Folders");

I_EXPORT_COMPONENT(
			ServiceAutoUpdates,
			"Automatic updates of the services: per service type and operating system family, the agents, the time of day and the period in days",
			"Service Auto Update Automatic Schedule");



} // namespace AgentinoDataPck


