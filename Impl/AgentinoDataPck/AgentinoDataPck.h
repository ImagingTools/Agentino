// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <icomp/TModelCompWrap.h>
#include <icomp/TMakeComponentWrap.h>

// Agentino includes
#include <agentinodata/CServiceInfo.h>
#include <agentinodata/CServiceCompositeInfoComp.h>
#include <agentinodata/CAgentServiceCompositeInfoComp.h>
#include <agentinodata/CAgentInfo.h>
#include <agentinodata/CTerminalSessionManagerComp.h>
#include <agentinodata/CRemoteDesktopSessionManagerComp.h>
#include <agentinodata/CAgentServiceManagerComp.h>
#include <agentinodata/CServiceStatusInfo.h>
#include <agentinodata/CAgentStatusInfo.h>
#include <agentinodata/CProcessHostComp.h>
#include <agentinodata/CServiceSupervisorComp.h>
#include <agentinodata/CServiceTypeCatalogComp.h>
#include <agentinodata/CTopologyGroup.h>
#include <agentinodata/CTopologyView.h>
#include <agentinodata/CServiceVersionInfo.h>
#include <agentinodata/CServiceVersionFolders.h>
#include <agentinodata/CServiceAutoUpdates.h>
#include <agentinodata/CServiceVersionUpdatesComp.h>


/**
	AgentinoGqlPck package
*/
namespace AgentinoDataPck
{


typedef icomp::TMakeComponentWrap<
					agentinodata::CIdentifiableServiceInfo,
					agentinodata::IServiceInfo,
					iser::ISerializable,
					istd::IChangeable> ServiceInfo;
typedef icomp::TModelCompWrap<agentinodata::CServiceCompositeInfoComp> ServiceCompositeInfo;
typedef icomp::TModelCompWrap<agentinodata::CAgentServiceCompositeInfoComp> AgentServiceCompositeInfo;
typedef icomp::TMakeComponentWrap<
					agentinodata::CIdentifiableAgentInfo,
					agentinodata::IAgentInfo,
					iser::ISerializable,
					istd::IChangeable> AgentInfo;
typedef icomp::TModelCompWrap<agentinodata::CServiceSupervisorComp> ServiceController;
typedef icomp::TModelCompWrap<agentinodata::CTerminalSessionManagerComp> TerminalSessionManager;
typedef icomp::TModelCompWrap<agentinodata::CRemoteDesktopSessionManagerComp> RemoteDesktopSessionManager;
typedef icomp::TModelCompWrap<agentinodata::CAgentServiceManagerComp> AgentServiceManager;
typedef icomp::TMakeComponentWrap<
					agentinodata::CServiceStatusInfo,
					agentinodata::IServiceStatusInfo,
					iser::ISerializable,
					istd::IChangeable> ServiceStatusInfo;
typedef icomp::TMakeComponentWrap<
					agentinodata::CAgentStatusInfo,
					agentinodata::IAgentStatusInfo,
					iser::ISerializable,
					istd::IChangeable> AgentStatusInfo;
typedef icomp::TModelCompWrap<agentinodata::CProcessHostComp> ProcessHost;
typedef icomp::TModelCompWrap<agentinodata::CServiceTypeCatalogComp> ServiceTypeCatalog;
typedef icomp::TMakeComponentWrap<
					agentinodata::CTopologyGroup,
					i2d::IObject2d,
					iser::ISerializable,
					istd::IChangeable> TopologyGroup;
typedef icomp::TMakeComponentWrap<
					agentinodata::CTopologyView,
					iser::IObject,
					iser::ISerializable,
					istd::IChangeable> TopologyView;
typedef icomp::TMakeComponentWrap<
					agentinodata::CServiceVersionInfo,
					agentinodata::IServiceVersionInfo,
					iser::ISerializable,
					istd::IChangeable> ServiceVersionInfo;
// A model: FileAutoPersistence stores it on every change.
typedef icomp::TModelCompWrap<icomp::TMakeComponentWrap<
					agentinodata::CServiceVersionFolders,
					agentinodata::IServiceVersionFolders,
					iser::ISerializable,
					istd::IChangeable>> ServiceVersionFolders;
// A model: FileAutoPersistence stores the folders looked into and the new versions on every change.
typedef icomp::TModelCompWrap<agentinodata::CServiceVersionUpdatesComp> ServiceVersionUpdates;
// A model: FileAutoPersistence stores the automatic updates of the services on every change.
typedef icomp::TModelCompWrap<icomp::TMakeComponentWrap<
					agentinodata::CServiceAutoUpdates,
					agentinodata::IServiceAutoUpdates,
					iser::ISerializable,
					istd::IChangeable>> ServiceAutoUpdates;


} // namespace AgentinoDataPck

