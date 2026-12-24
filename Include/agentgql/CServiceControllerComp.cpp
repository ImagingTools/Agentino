// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CServiceControllerComp.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Services.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/ImtBaseTypes.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/ImtCollection.h>


// Qt includes
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QMutexLocker>
#include <QtCore/QSaveFile>

// ACF includes
#include <icomp/IComponent.h>
#include <ifile/IFileNameParam.h>
#include <istd/CClassInfo.h>

// ImtCore includes
#include <imtcom/CServerConnectionInterfaceParam.h>

// Agentino includes
#include <agentgql/CServiceConfiguratorRunner.h>
#include <agentgql/CSettingsConfiguratorConnectionCollection.h>
#include <agentgql/CSettingsResourcesArchive.h>
#include <agentinodata/agentinodata.h>
#include <agentinodata/CServiceInfo.h>

#if defined(Q_OS_WIN)
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	include <windows.h>
#	ifdef _MSC_VER
#		pragma comment(lib, "Advapi32.lib")
#	endif
#else
#	include <pwd.h>
#	include <unistd.h>
#endif


#undef StartService


namespace agentgql
{


namespace
{


/// A recovery file of a master key is a small JSON document; a larger one is no recovery file
const qsizetype s_maxRecoveryDocumentSize = 64 * 1024;

/// As the configurator of a service asks for it
const qsizetype s_minRecoveryPassphraseLength = 12;


void Wipe(QByteArray& data)
{
	volatile char* dataPtr = data.data();
	for (qsizetype index = 0; index < data.size(); ++index){
		dataPtr[index] = 0;
	}

	data.clear();
}


/**
	The account the agent runs under: the master keys it writes are protected for this account.
*/
QString GetAgentAccountName()
{
#if defined(Q_OS_WIN)
	wchar_t name[257];
	DWORD size = DWORD(sizeof(name) / sizeof(name[0]));
	if (::GetUserNameW(name, &size) && size > 0){
		// the size includes the terminating null
		return QString::fromWCharArray(name, int(size) - 1);
	}

	return qEnvironmentVariable("USERNAME");
#else
	const passwd* userPtr = ::getpwuid(::geteuid());
	if (userPtr != nullptr && userPtr->pw_name != nullptr){
		return QString::fromLocal8Bit(userPtr->pw_name);
	}

	return qEnvironmentVariable("USER");
#endif
}


} // anonymous namespace



// protected methods

// reimplemented (sdl::V1_0::agentino::CServicesGqlHandlerCompBase)

sdl::V1_0::agentino::CServiceStatusResponse CServiceControllerComp::OnStartService(
			const sdl::V1_0::agentino::CStartServiceGqlRequest& startServiceRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceStatusResponse response;

	if (!m_serviceControllerCompPtr.IsValid()){
		Q_ASSERT_X(false, "Attribute 'ServiceController' was not set", "CServiceControllerComp");

		return response;
	}

	sdl::V1_0::agentino::StartServiceRequestArguments arguments = startServiceRequest.GetRequestedArguments();

	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	response.status = sdl::V1_0::agentino::ServiceStatus::UNDEFINED;

	if (!arguments.input->serviceId.has_value()){
		errorMessage = QString("Unable to start service with empty ID");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}
	QByteArray serviceId = *arguments.input->serviceId;
	if (!m_serviceControllerCompPtr->StartService(serviceId)){
		return response;
	}

	agentinodata::IServiceStatusInfo::ServiceStatus state =  m_serviceControllerCompPtr->GetServiceStatus(serviceId);
	response.status = state == agentinodata::IServiceStatusInfo::SS_RUNNING ?
			sdl::V1_0::agentino::ServiceStatus::RUNNING :
			sdl::V1_0::agentino::ServiceStatus::STARTING;

	return response;
}


sdl::V1_0::agentino::CServiceStatusResponse CServiceControllerComp::OnStopService(
			const sdl::V1_0::agentino::CStopServiceGqlRequest& stopServiceRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceStatusResponse response;

	if (!m_serviceControllerCompPtr.IsValid()){
		Q_ASSERT_X(false, "Attribute 'ServiceController' was not set", "CServiceControllerComp");

		return response;
	}

	sdl::V1_0::agentino::StopServiceRequestArguments arguments = stopServiceRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	response.status = sdl::V1_0::agentino::ServiceStatus::STOPPING;

	if (!arguments.input->serviceId.has_value()){
		errorMessage = QString("Unable to stop service with empty ID");
		return response;
	}

	QByteArray serviceId = *arguments.input->serviceId;
	if (!m_serviceControllerCompPtr->StopService(serviceId)){
		errorMessage = QString("Unable to stop service '%1'").arg(QString::fromUtf8(serviceId));
		// Still report current supervisor state (may already be Stopped).
	}

	// Never C-cast IServiceStatusInfo ↔ SDL ServiceStatus (ordinals can drift).
	const agentinodata::IServiceStatusInfo::ServiceStatus state =
				m_serviceControllerCompPtr->GetServiceStatus(serviceId);
	switch (state){
	case agentinodata::IServiceStatusInfo::SS_RUNNING:
		response.status = sdl::V1_0::agentino::ServiceStatus::RUNNING;
		break;
	case agentinodata::IServiceStatusInfo::SS_STARTING:
		response.status = sdl::V1_0::agentino::ServiceStatus::STARTING;
		break;
	case agentinodata::IServiceStatusInfo::SS_STOPPING:
		response.status = sdl::V1_0::agentino::ServiceStatus::STOPPING;
		break;
	case agentinodata::IServiceStatusInfo::SS_NOT_RUNNING:
		response.status = sdl::V1_0::agentino::ServiceStatus::NOT_RUNNING;
		break;
	case agentinodata::IServiceStatusInfo::SS_RUNNING_IMPOSSIBLE:
		response.status = sdl::V1_0::agentino::ServiceStatus::RUNNING_IMPOSSIBLE;
		break;
	default:
		response.status = sdl::V1_0::agentino::ServiceStatus::UNDEFINED;
		break;
	}

	return response;
}


sdl::V1_0::agentino::CClearServiceLogPayload CServiceControllerComp::OnClearServiceLog(
			const sdl::V1_0::agentino::CClearServiceLogGqlRequest& clearServiceLogRequest,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CClearServiceLogPayload response;

	if (!m_serviceCollectionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Service collection is not configured");
		return response;
	}

	sdl::V1_0::agentino::ClearServiceLogRequestArguments arguments = clearServiceLogRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		errorMessage = QStringLiteral("ClearServiceLog request has no service id");
		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	const QByteArray headerServiceId = gqlRequest.GetHeader("serviceid");
	if (!headerServiceId.isEmpty() && headerServiceId != serviceId){
		errorMessage = QStringLiteral("ClearServiceLog request service id does not match the routing header");
		return response;
	}

	imtbase::IObjectCollection::DataPtr dataPtr;
	if (!m_serviceCollectionCompPtr->GetObjectData(serviceId, dataPtr)){
		errorMessage = QStringLiteral("Service '%1' was not found in the service repository")
				.arg(QString::fromUtf8(serviceId));
		return response;
	}

	const agentinodata::CServiceInfo* serviceInfoPtr = dynamic_cast<const agentinodata::CServiceInfo*>(dataPtr.GetPtr());
	if (serviceInfoPtr == nullptr){
		errorMessage = QStringLiteral("Service '%1' has an invalid descriptor")
				.arg(QString::fromUtf8(serviceId));
		return response;
	}

	const QByteArray serviceName = m_serviceCollectionCompPtr->GetElementInfo(
			serviceId, imtbase::IObjectCollection::EIT_NAME).toByteArray();
	const QFileInfo fileInfo(serviceInfoPtr->GetServicePath());
	const QString pluginPath = fileInfo.path() + "/Plugins";

	QMutexLocker pluginMapLocker(&m_pluginMapMutex);

	// The log the settings resources of the service give: cleared without the plugin
	QString logFilePath;
	QString resourcesErrorMessage;
	if (FindServiceLogFile(serviceId, QString::fromUtf8(serviceInfoPtr->GetServicePath()), logFilePath, resourcesErrorMessage)){
		istd::TUniqueInterfacePtr<imtbase::IObjectCollection> messageCollection = CreateLogRepository(m_serviceLogRepositoryFactPtr, logFilePath, errorMessage);
		if (!messageCollection.IsValid()){
			// Without a message the service has not written its log yet: nothing to clear
			response.success = errorMessage.isEmpty();

			return response;
		}

		response.success = messageCollection->RemoveElementSet(nullptr);
		if (!response.success){
			errorMessage = QStringLiteral("Unable to clear log for service '%1'")
					.arg(QString::fromUtf8(serviceId));
		}

		return response;
	}

	if (!resourcesErrorMessage.isEmpty()){
		SendWarningMessage(0, QStringLiteral("The log of the service '%1' is cleared with its plugin, its settings resources are not read: %2")
					.arg(QString::fromUtf8(serviceId), resourcesErrorMessage), "CServiceControllerComp");
	}

	if (!m_pluginMap.contains(serviceName)){
		istd::TDelPtr<PluginManager>& pluginManagerPtr = m_pluginMap[serviceName];
		pluginManagerPtr.SetPtr(new PluginManager(
				IMT_CREATE_PLUGIN_INSTANCE_FUNCTION_NAME(ServiceLog),
				IMT_DESTROY_PLUGIN_INSTANCE_FUNCTION_NAME(ServiceLog),
				nullptr));
		if (!pluginManagerPtr->LoadPluginDirectory(pluginPath, "plugin", "ServiceLog")){
			errorMessage = QStringLiteral("Unable to load service-log plugins from '%1'").arg(pluginPath);
			m_pluginMap.remove(serviceName);
			return response;
		}
	}

	for (const auto& pluginData : m_pluginMap[serviceName]->m_plugins){
		imtservice::IObjectCollectionPlugin* pluginPtr = pluginData.pluginPtr;
		if (pluginPtr == nullptr || pluginPtr->GetPluginName() != fileInfo.baseName() + "Log"){
			continue;
		}

		istd::TUniqueInterfacePtr<imtbase::IObjectCollection> messageCollection =
				pluginPtr->GetObjectCollectionFactory()->CreateInstance();
		response.success = messageCollection.IsValid() && messageCollection->RemoveElementSet(nullptr);
		if (!response.success){
			errorMessage = QStringLiteral("Unable to clear log for service '%1'")
					.arg(QString::fromUtf8(serviceId));
		}
		return response;
	}

	errorMessage = QStringLiteral("Service log plugin was not found for service '%1'")
			.arg(QString::fromUtf8(serviceId));
	return response;
}


sdl::V1_0::imtbase::CRemovedNotificationPayload CServiceControllerComp::OnServicesRemove(
			const sdl::V1_0::agentino::CServicesRemoveGqlRequest& removeServiceRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::imtbase::CRemovedNotificationPayload response;

	if (!m_serviceCollectionCompPtr.IsValid()){
		errorMessage = QString("Unable to remove service(s). Component reference 'ServiceCollection' was not set");
		SendCriticalMessage(0, errorMessage);

		return response;
	}

	sdl::V1_0::agentino::ServicesRemoveRequestArguments arguments = removeServiceRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->elementIds.has_value()){
		errorMessage = QString("Unable to remove service(s). Error: Element-IDs not provided");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	QByteArrayList elementIds = arguments.input->elementIds->ToList();
	if (elementIds.isEmpty()){
		errorMessage = QString("Unable to remove service(s). Error: Element-IDs not provided");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	imtbase::ICollectionInfo::Ids allElementIds = m_serviceCollectionCompPtr->GetElementIds();
	for (const QByteArray& elementId: elementIds){
		if (!allElementIds.contains(elementId)){
			errorMessage = QString("Unable to remove service. Service with ID '%1' does not exists").arg(qPrintable(elementId));
			SendErrorMessage(0, errorMessage, "CServiceControllerComp");

			return response;
		}
	}

	if (m_serviceControllerCompPtr.IsValid()){
		for (const QByteArray& elementId: elementIds){
			agentinodata::IServiceStatusInfo::ServiceStatus status = m_serviceControllerCompPtr->GetServiceStatus(elementId);
			if (status == agentinodata::IServiceStatusInfo::SS_RUNNING || status == agentinodata::IServiceStatusInfo::SS_STARTING){
				if (!m_serviceControllerCompPtr->StopService(elementId)){
					errorMessage = QString("Unable to remove service. Service with ID '%1' cannot be stopped").arg(qPrintable(elementId));
					SendErrorMessage(0, errorMessage, "CServiceControllerComp");

					return response;
				}
			}
		}
	}

	if (!m_serviceCollectionCompPtr->RemoveElements(elementIds, nullptr)){
		errorMessage = QString("Unable to remove service(s). Error: Can't remove object with ID: '%1'").arg(qPrintable(elementIds.join(';')));
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	response.elementIds.Emplace();
	response.elementIds->FromList(elementIds);

	return response;
}


sdl::V1_0::agentino::CServiceStatusResponse CServiceControllerComp::OnGetServiceStatus(
			const sdl::V1_0::agentino::CGetServiceStatusGqlRequest& getServiceStatusRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceStatusResponse response;
	if (!m_serviceControllerCompPtr.IsValid()){
		Q_ASSERT_X(false, "Attribute 'ServiceController' was not set", "CServiceControllerComp");

		return response;
	}

	sdl::V1_0::agentino::GetServiceStatusRequestArguments arguments = getServiceStatusRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	if (!arguments.input->id.has_value()){
		errorMessage = QString("Unable to start service with empty ID");

		return response;
	}


	QByteArray serviceId = *arguments.input->id;
	agentinodata::IServiceStatusInfo::ServiceStatus state =  m_serviceControllerCompPtr->GetServiceStatus(serviceId);
	response.status = (sdl::V1_0::agentino::ServiceStatus) state;

	return response;
}


sdl::V1_0::agentino::CUpdateConnectionUrlResponse CServiceControllerComp::OnUpdateConnectionUrl(
			const sdl::V1_0::agentino::CUpdateConnectionUrlGqlRequest& updateConnectionUrlRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CUpdateConnectionUrlResponse response;
	if (!m_connectionCollectionProviderCompPtr.IsValid()){
		return response;
	}

	response.succesful = false;
	sdl::V1_0::agentino::UpdateConnectionUrlRequestArguments arguments = updateConnectionUrlRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	if (!arguments.input->serviceId.has_value()){
		errorMessage = QString("ServiceId is invalid");

		return response;
	}

	QByteArray serviceId = *arguments.input->serviceId;
	QByteArray connectionId = *arguments.input->connectionId;
	sdl::V1_0::imtbase::CServerConnectionParam connectionParam = *arguments.input->connectionParam;

	imtcom::CServerConnectionInterfaceParam serverConnectionParam;
	serverConnectionParam.RegisterProtocol(imtcom::IServerConnectionInterface::PT_HTTP);
	serverConnectionParam.RegisterProtocol(imtcom::IServerConnectionInterface::PT_WEBSOCKET);

	if (!agentinodata::GetServerConnectionParamFromRepresentation(serverConnectionParam, connectionParam)){
		errorMessage = QString("ServerConnectionParam is invalid");

		return response;
	}

	imtservice::IConnectionCollectionSharedPtr connectionCollectionPtr = m_connectionCollectionProviderCompPtr->GetConnectionCollectionByServiceId(serviceId);
	if (connectionCollectionPtr.IsValid()){
		bool ok = connectionCollectionPtr->SetServerConnectionInterface(connectionId, serverConnectionParam);

		response.succesful = ok;
	}

	return response;
}


sdl::V1_0::agentino::CSetOutputConnectionResponse CServiceControllerComp::OnSetOutputConnection(
			const sdl::V1_0::agentino::CSetOutputConnectionGqlRequest& setOutputConnectionRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CSetOutputConnectionResponse response;
	response.succesful = false;

	if (!m_serviceCollectionCompPtr.IsValid() || !m_connectionCollectionProviderCompPtr.IsValid()){
		Q_ASSERT_X(false, "Attributes 'ServiceCollection'/'ConnectionCollectionProvider' were not set", "CServiceControllerComp");
		errorMessage = QString("Service collection or connection collection provider is not available");

		return response;
	}

	sdl::V1_0::agentino::SetOutputConnectionRequestArguments arguments = setOutputConnectionRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value() || !arguments.input->connectionId.has_value()){
		errorMessage = QString("SetOutputConnection input is invalid");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	const QByteArray connectionId = *arguments.input->connectionId;

	imtbase::IObjectCollection::DataPtr serviceDataPtr;
	if (!m_serviceCollectionCompPtr->GetObjectData(serviceId, serviceDataPtr)){
		errorMessage = QString("Service '%1' was not found").arg(QString::fromUtf8(serviceId));

		return response;
	}

	agentinodata::IServiceInfo* serviceInfoPtr = dynamic_cast<agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
	if (serviceInfoPtr == nullptr){
		errorMessage = QString("Service '%1' has no service info").arg(QString::fromUtf8(serviceId));

		return response;
	}

	imtbase::IObjectCollection* dependantConnectionsPtr = serviceInfoPtr->GetDependantServiceConnections();
	if (dependantConnectionsPtr == nullptr){
		errorMessage = QString("Service '%1' has no output connections").arg(QString::fromUtf8(serviceId));

		return response;
	}

	imtbase::IObjectCollection::DataPtr connectionDataPtr;
	if (!dependantConnectionsPtr->GetObjectData(connectionId, connectionDataPtr)){
		errorMessage = QString("Output connection '%1' was not found").arg(QString::fromUtf8(connectionId));

		return response;
	}

	imtservice::CUrlConnectionLinkParam* linkParamPtr =
				dynamic_cast<imtservice::CUrlConnectionLinkParam*>(connectionDataPtr.GetPtr());
	if (linkParamPtr == nullptr){
		errorMessage = QString("Output connection '%1' has an unexpected type").arg(QString::fromUtf8(connectionId));

		return response;
	}

	QString dependantConnectionId;
	if (arguments.input->dependantConnectionId.has_value()){
		dependantConnectionId = *arguments.input->dependantConnectionId;
	}

	sdl::V1_0::agentino::COutputConnection outputConnectionRepresentation;
	outputConnectionRepresentation.dependantConnectionId = dependantConnectionId;

	if (arguments.input->connectionParam.has_value()){
		// Pre-resolved by the server proxy, which can see producers across the whole fleet.
		outputConnectionRepresentation.connectionParam = *arguments.input->connectionParam;
	}
	else if (!dependantConnectionId.isEmpty()){
		// No pre-resolved param (e.g. a direct call to this agent): fall back to resolving
		// against this agent's own services only, same as OnAvailableConnections.
		QList<sdl::V1_0::agentino::CDependantConnectionInfo> candidates;
		agentinodata::AppendAvailableConnectionsFromServiceCollection(
					*m_serviceCollectionCompPtr.GetPtr(), connectionId, candidates);

		bool found = false;
		for (const sdl::V1_0::agentino::CDependantConnectionInfo& candidate : candidates){
			if (candidate.id.has_value() && QString::fromUtf8(*candidate.id) == dependantConnectionId){
				outputConnectionRepresentation.connectionParam = candidate.connectionParam;
				found = true;

				break;
			}
		}

		if (!found){
			errorMessage = QString("Producer connection '%1' is not available").arg(dependantConnectionId);

			return response;
		}
	}
	else{
		// Clearing the selection.
		sdl::V1_0::imtbase::CServerConnectionParam clearedParam;
		clearedParam.host = QStringLiteral("localhost");
		clearedParam.httpPort = -1;
		clearedParam.wsPort = -1;
		outputConnectionRepresentation.connectionParam = clearedParam;
	}

	if (!agentinodata::GetUrlConnectionLinkFromRepresentation(*linkParamPtr, outputConnectionRepresentation)){
		errorMessage = QString("Invalid connection parameters");

		return response;
	}

	dependantConnectionsPtr->SetObjectData(connectionId, *linkParamPtr);
	m_serviceCollectionCompPtr->SetObjectData(serviceId, *serviceInfoPtr);

	imtservice::IConnectionCollectionSharedPtr connectionCollectionPtr =
				m_connectionCollectionProviderCompPtr->GetConnectionCollectionByServiceId(serviceId);
	if (connectionCollectionPtr.IsValid()){
		connectionCollectionPtr->SetServerConnectionInterface(connectionId, *linkParamPtr);
	}

	response.succesful = true;
	response.connectionParam = outputConnectionRepresentation.connectionParam;

	return response;
}


sdl::V1_0::agentino::CAvailableConnectionsPayload CServiceControllerComp::OnAvailableConnections(
			const sdl::V1_0::agentino::CAvailableConnectionsGqlRequest& availableConnectionsRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CAvailableConnectionsPayload response;
	response.outputConnections.Emplace();

	const sdl::V1_0::agentino::AvailableConnectionsRequestArguments arguments =
				availableConnectionsRequest.GetRequestedArguments();
	if (!arguments.input.has_value()
				|| !arguments.input->connectionUsageIds.has_value()
				|| !m_serviceCollectionCompPtr.IsValid()){
		return response;
	}

	QList<sdl::V1_0::agentino::COutputConnectionCandidates> groups;
	const QByteArrayList usageIds = (*arguments.input->connectionUsageIds).ToList();
	for (const QByteArray& usageId : usageIds){
		QList<sdl::V1_0::agentino::CDependantConnectionInfo> candidates;
		agentinodata::AppendAvailableConnectionsFromServiceCollection(
					*m_serviceCollectionCompPtr.GetPtr(), usageId, candidates);

		sdl::V1_0::agentino::COutputConnectionCandidates group;
		group.connectionUsageId = usageId;
		group.candidates.Emplace();
		group.candidates->FromList(candidates);
		groups << group;
	}

	response.outputConnections->FromList(groups);

	return response;
}


sdl::V1_0::agentino::CPluginInfo CServiceControllerComp::OnLoadPlugin(
			const sdl::V1_0::agentino::CLoadPluginGqlRequest& loadPluginRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CPluginInfo response;
	if (!m_connectionCollectionProviderCompPtr.IsValid()){
		Q_ASSERT(false);
		errorMessage = QString("Unable to load plugin. Error: Component reference 'ConnectionCollectionProvider' was not set");

		return response;
	}

	sdl::V1_0::agentino::LoadPluginRequestArguments arguments = loadPluginRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->servicePath.has_value()){
		errorMessage = QString("Unable to load plugin. Error: Service path is invalid");
		return response;
	}


	QString servicePath = *arguments.input->servicePath;
	imtservice::IConnectionCollectionSharedPtr connectionCollectionPtr = m_connectionCollectionProviderCompPtr->GetConnectionCollectionByServicePath(servicePath);
	if (connectionCollectionPtr.IsValid()){
		sdl::V1_0::agentino::CPluginInfo pluginRepresentation;
		if (!agentinodata::GetRepresentationFromConnectionCollection(*connectionCollectionPtr, pluginRepresentation)){
			errorMessage = QString("Unable to load plugin. Error: Service path is invalid");

			return response;
		}

		response = pluginRepresentation;
		response.servicePath = servicePath;

		// Candidate lists are not filled here — the editor asks for them lazily via the
		// AvailableConnections query once the output slots are known.
	}
	else{
		// GetConnectionCollectionByServicePath() has no error-message out-param, so recover
		// the most likely reason here instead of silently returning a response with the
		// required 'servicePath' field unset - that used to fail JSON serialization further
		// up the call chain with a generic "Internal error. Unable to create response for
		// command-ID: 'LoadPlugin'" instead of a message that actually explains the problem.
		QFileInfo fileInfo(servicePath);
		if (!fileInfo.exists()){
			errorMessage = QString("Unable to load plugin. Error: Service path '%1' does not exist").arg(servicePath);
		}
		else{
			// Same derivation as CServiceCollectionControllerComp::GetConnectionCollectionByServicePath()
			// (pluginPath / expected plugin name) - repeated here only to explain to the user
			// where we actually looked, since that method has no error out-param.
			// The settings come from SettingsConfigurator.qml of the settings resources first, from the plug-in else.
			const QString pluginPath = fileInfo.dir().absoluteFilePath(QStringLiteral("Plugins"));
			errorMessage = QString("Unable to load plugin. Error: '%1' has no SettingsConfigurator.qml in its settings resources (%4) "
									"and no connection settings plugin found next to it. "
									"Searched '%2' for a plugin named '%3Settings'.")
						.arg(servicePath, pluginPath, fileInfo.baseName(), QDir::toNativeSeparators(CSettingsResourcesArchive::GetArchivePath(servicePath)));
		}

		return response;
	}

	return response;
}


sdl::V1_0::agentino::CServiceSettingsPayload CServiceControllerComp::OnGetServiceSettings(
			const sdl::V1_0::agentino::CGetServiceSettingsGqlRequest& getServiceSettingsRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceSettingsPayload response;
	response.exists = false;

	sdl::V1_0::agentino::GetServiceSettingsRequestArguments arguments = getServiceSettingsRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	if (!arguments.input->serviceId.has_value()){
		errorMessage = QString("Unable to get service settings with empty ID");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	QString settingsPath = GetServiceSettingsFilePath(serviceId, errorMessage);
	if (settingsPath.isEmpty()){
		if (!errorMessage.isEmpty()){
			SendErrorMessage(0, errorMessage, "CServiceControllerComp");
		}

		return response;
	}

	response.path = settingsPath;

	QFileInfo fileInfo(settingsPath);
	if (!fileInfo.exists()){
		// No settings file yet: this is not an error, the editor can create one.
		response.exists = false;
		response.content = QString();

		return response;
	}

	QFile file(settingsPath);
	if (!file.open(QIODevice::ReadOnly)){
		errorMessage = QString("Unable to read service settings file '%1'").arg(settingsPath);
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	QByteArray rawContent = file.readAll();
	file.close();

	response.exists = true;
	response.content = QString::fromUtf8(rawContent);

	return response;
}


sdl::V1_0::agentino::CServiceSettingsPayload CServiceControllerComp::OnUpdateServiceSettings(
			const sdl::V1_0::agentino::CUpdateServiceSettingsGqlRequest& updateServiceSettingsRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceSettingsPayload response;
	response.exists = false;

	sdl::V1_0::agentino::UpdateServiceSettingsRequestArguments arguments = updateServiceSettingsRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	if (!arguments.input->serviceId.has_value()){
		errorMessage = QString("Unable to update service settings with empty ID");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	QString content;
	if (arguments.input->content.has_value()){
		content = *arguments.input->content;
	}

	QString settingsPath = GetServiceSettingsFilePath(serviceId, errorMessage);
	if (settingsPath.isEmpty()){
		if (!errorMessage.isEmpty()){
			SendErrorMessage(0, errorMessage, "CServiceControllerComp");
		}

		return response;
	}

	response.path = settingsPath;

	QFileInfo fileInfo(settingsPath);
	QDir settingsDir = fileInfo.absoluteDir();
	if (!settingsDir.exists()){
		if (!settingsDir.mkpath(QStringLiteral("."))){
			errorMessage = QString("Unable to create directory for service settings file '%1'").arg(settingsPath);
			SendErrorMessage(0, errorMessage, "CServiceControllerComp");

			return response;
		}
	}

	// Write atomically through a temporary file, so a failed write never
	// corrupts the existing settings file.
	QSaveFile saveFile(settingsPath);
	if (!saveFile.open(QIODevice::WriteOnly)){
		errorMessage = QString("Unable to open service settings file '%1' for writing").arg(settingsPath);
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	QByteArray rawContent = content.toUtf8();
	if (saveFile.write(rawContent) != rawContent.size() || !saveFile.commit()){
		errorMessage = QString("Unable to write service settings file '%1'").arg(settingsPath);
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	response.exists = true;
	response.content = content;

	return response;
}


sdl::V1_0::agentino::CServiceConfiguratorPayload CServiceControllerComp::OnGetServiceConfigurator(
			const sdl::V1_0::agentino::CGetServiceConfiguratorGqlRequest& getServiceConfiguratorRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CServiceConfiguratorPayload response;
	response.successful = false;

	sdl::V1_0::agentino::GetServiceConfiguratorRequestArguments arguments = getServiceConfiguratorRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		response.message = QString("Unable to get the configurator of a service with empty ID");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	QString message;
	QString servicePath;
	QString configuratorMessage;
	const QString configuratorPath = GetServiceConfiguratorPath(serviceId, servicePath, configuratorMessage);
	if (servicePath.isEmpty()){
		response.message = configuratorMessage;

		return response;
	}

	// The GUI of the settings from the settings resources of the service, else as the configurator gives it
	QString viewQml;
	if (!ReadSettingsView(servicePath, viewQml, message)){
		SendErrorMessage(0, QString("Unable to get the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	CServiceSchemaSettings schemaSettings;
	bool hasSchema = false;
	if (!ReadSchemaSettings(serviceId, servicePath, schemaSettings, hasSchema, message)){
		SendErrorMessage(0, QString("Unable to get the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	// Settings described by a schema and the GUI of the settings in the settings resources need no configurator
	const bool isConfiguratorNeeded = !hasSchema || viewQml.isEmpty();
	if (configuratorPath.isEmpty() && isConfiguratorNeeded){
		response.message = configuratorMessage;

		return response;
	}

	response.configuratorPath = configuratorPath;

	QJsonObject settings;
	QString qml;
	if (!configuratorPath.isEmpty() && !CServiceConfiguratorRunner::ExportSettings(
				configuratorPath,
				servicePath,
				GetConfiguratorSettingsFilePath(serviceId),
				settings,
				qml,
				message,
				!viewQml.isEmpty())){
		SendErrorMessage(0, QString("Unable to get the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	if (!viewQml.isEmpty()){
		qml = viewQml;
	}

	// The settings of the schema are put into those of the configurator, replacing parameters of the same ID
	if (hasSchema){
		QJsonObject values;
		if (!LoadSchemaValues(schemaSettings, values, message)
					|| !schemaSettings.GetScript().MergeRepresentation(values, settings, settings, message)){
			SendErrorMessage(0, QString("Unable to get the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

			response.message = message;

			return response;
		}
	}

	if (qml.isEmpty()){
		message = QString("The service '%1' has no GUI of its settings: neither its settings resources nor its configurator '%2' give it")
					.arg(QString::fromUtf8(serviceId), configuratorPath);
		SendErrorMessage(0, message, "CServiceControllerComp");

		response.message = message;

		return response;
	}

	response.qml = qml;
	response.settings = QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact));
	response.successful = true;

	return response;
}


sdl::V1_0::agentino::CServiceConfiguratorPayload CServiceControllerComp::OnUpdateServiceConfiguratorSettings(
			const sdl::V1_0::agentino::CUpdateServiceConfiguratorSettingsGqlRequest& updateServiceConfiguratorSettingsRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CServiceConfiguratorPayload response;
	response.successful = false;

	sdl::V1_0::agentino::UpdateServiceConfiguratorSettingsRequestArguments arguments = updateServiceConfiguratorSettingsRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		response.message = QString("Unable to save the settings of a service with empty ID");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	const QString settingsJson = arguments.input->settings.has_value() ? *arguments.input->settings : QString();
	const bool isWhileRunning = arguments.input->whileRunning.has_value() && *arguments.input->whileRunning;
	QJsonParseError parseError;
	const QJsonDocument settingsDocument = QJsonDocument::fromJson(settingsJson.toUtf8(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !settingsDocument.isObject()){
		response.message = QString("The settings of the service '%1' are not a JSON object: %2").arg(QString::fromUtf8(serviceId), parseError.errorString());

		return response;
	}

	QString message;
	QString servicePath;
	QString configuratorMessage;
	const QString configuratorPath = GetServiceConfiguratorPath(serviceId, servicePath, configuratorMessage);
	if (servicePath.isEmpty()){
		response.message = configuratorMessage;

		return response;
	}

	// The settings resources come from the same ImtCore as the import of the configurator
	QByteArray viewData;
	QString archiveMessage;
	const bool hasSettingsView = CSettingsResourcesArchive::ReadFile(
				servicePath,
				CSettingsResourcesArchive::s_settingsViewFileName,
				viewData,
				archiveMessage) == CSettingsResourcesArchive::RR_FOUND;

	CServiceSchemaSettings schemaSettings;
	bool hasSchema = false;
	if (!ReadSchemaSettings(serviceId, servicePath, schemaSettings, hasSchema, message)){
		SendErrorMessage(0, QString("Unable to save the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	if (configuratorPath.isEmpty() && (!hasSchema || !hasSettingsView)){
		response.message = configuratorMessage;

		return response;
	}

	response.configuratorPath = configuratorPath;

	// The settings of the schema are checked first: refused values change nothing
	const QJsonObject representation = settingsDocument.object();
	QJsonObject schemaValues;
	QMap<QByteArray, QByteArray> secrets;
	QJsonObject configuratorRepresentation = representation;
	QStringList restartPaths;
	bool isRestartKnown = false;
	if (hasSchema){
		if (!LoadSchemaValues(schemaSettings, schemaValues, message)
					|| !schemaSettings.GetScript().ApplyRepresentation(representation, schemaValues, secrets, message, &restartPaths, &isRestartKnown)
					|| !schemaSettings.GetScript().RemoveRepresentation(representation, configuratorRepresentation, message)){
			SendErrorMessage(0, QString("Unable to save the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

			response.message = message;

			return response;
		}
	}

	// Parameters of the configurator are written to the settings file of the service: the running service does not
	// take them, and it may write the file itself
	const bool hasConfiguratorParameters = !configuratorRepresentation.value(QStringLiteral("parameters")).toArray().isEmpty();
	if (isWhileRunning){
		QString restartReason;
		if (!hasSchema){
			restartReason = QStringLiteral("its settings have no schema");
		}
		else if (hasConfiguratorParameters){
			restartReason = QStringLiteral("parameters out of its schema are changed");
		}
		else if (!isRestartKnown){
			restartReason = QStringLiteral("the model of its settings does not tell the parameters needing a restart");
		}
		else if (!restartPaths.isEmpty()){
			restartReason = QStringLiteral("it takes %1 only when it is started").arg(restartPaths.join(QStringLiteral(", ")));
		}

		if (!restartReason.isEmpty()){
			SendVerboseMessage(QString("The settings of the running service '%1' are not saved, it needs a restart: %2")
						.arg(QString::fromUtf8(serviceId), restartReason), "CServiceControllerComp");

			response.restartRequired = true;

			return response;
		}
	}

	// Nothing for the configurator: it only reads the settings, so the file of a running service is not written
	QJsonObject currentSettings;
	QString configuratorQml;
	if (!configuratorPath.isEmpty() && !hasConfiguratorParameters
				&& !CServiceConfiguratorRunner::ExportSettings(
							configuratorPath,
							servicePath,
							GetConfiguratorSettingsFilePath(serviceId),
							currentSettings,
							configuratorQml,
							message,
							hasSettingsView)){
		SendErrorMessage(0, QString("Unable to save the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	if (!configuratorPath.isEmpty() && hasConfiguratorParameters
				&& !CServiceConfiguratorRunner::ImportSettings(
							configuratorPath,
							servicePath,
							GetConfiguratorSettingsFilePath(serviceId),
							configuratorRepresentation,
							currentSettings,
							message,
							hasSettingsView)){
		SendErrorMessage(0, QString("Unable to save the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	if (hasSchema){
		if (!SaveSchemaValues(schemaSettings, schemaValues, secrets, message)
					|| !schemaSettings.GetScript().MergeRepresentation(schemaValues, currentSettings, currentSettings, message)){
			message = configuratorPath.isEmpty()
						? message
						: QString("%1 (the other settings were saved by the configurator)").arg(message);
			SendErrorMessage(0, QString("Unable to save the settings of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

			response.message = message;

			return response;
		}
	}

	// E.g. a port of the service or its tracing level was changed in the settings of the schema
	if (hasSchema){
		UpdateServiceCopy(serviceId);
	}

	response.settings = QString::fromUtf8(QJsonDocument(currentSettings).toJson(QJsonDocument::Compact));
	response.successful = true;

	return response;
}


sdl::V1_0::agentino::CUpdateServiceVersionResponse CServiceControllerComp::OnUpdateServiceVersion(
			const sdl::V1_0::agentino::CUpdateServiceVersionGqlRequest& updateServiceVersionRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CUpdateServiceVersionResponse response;
	response.started = false;

	if (!m_serviceVersionInstallerCompPtr.IsValid()){
		errorMessage = QString("Unable to update the service version. Error: Attribute 'ServiceVersionInstaller' was not set");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	sdl::V1_0::agentino::UpdateServiceVersionRequestArguments arguments = updateServiceVersionRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	const QByteArray serviceId = arguments.input->serviceId.has_value() ? *arguments.input->serviceId : QByteArray();
	const QString version = arguments.input->version.has_value() ? *arguments.input->version : QString();
	const QStringList archiveUrls = arguments.input->urls.has_value() ? arguments.input->urls->ToList() : QStringList();
	const QByteArray installationId = arguments.input->installationId.has_value() ? *arguments.input->installationId : QByteArray();

	QString startError;
	if (!m_serviceVersionInstallerCompPtr->StartServiceVersionUpdate(serviceId, version, archiveUrls, installationId, startError)){
		errorMessage = QString("Unable to update the service '%1' to the version '%2'. Error: %3")
					.arg(QString::fromUtf8(serviceId), version, startError);
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	response.started = true;

	return response;
}


sdl::V1_0::agentino::CCancelServiceVersionUpdateResponse CServiceControllerComp::OnCancelServiceVersionUpdate(
			const sdl::V1_0::agentino::CCancelServiceVersionUpdateGqlRequest& cancelServiceVersionUpdateRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CCancelServiceVersionUpdateResponse response;
	response.cancelled = false;

	if (!m_serviceVersionInstallerCompPtr.IsValid()){
		errorMessage = QString("Unable to cancel the update of the service version. Error: Attribute 'ServiceVersionInstaller' was not set");
		SendErrorMessage(0, errorMessage, "CServiceControllerComp");

		return response;
	}

	const sdl::V1_0::agentino::CancelServiceVersionUpdateRequestArguments arguments = cancelServiceVersionUpdateRequest.GetRequestedArguments();
	if (!arguments.input.has_value()){
		Q_ASSERT_X(false, "Version 1.0 is invalid", "CServiceControllerComp");

		return response;
	}

	const QByteArray serviceId = arguments.input->serviceId.has_value() ? *arguments.input->serviceId : QByteArray();
	const QByteArray installationId = arguments.input->installationId.has_value() ? *arguments.input->installationId : QByteArray();

	// The answer says why an update is not cancelled: it is no error of the request.
	QString message;
	const IServiceVersionInstaller::CancelResult result = m_serviceVersionInstallerCompPtr->CancelServiceVersionUpdate(serviceId, installationId, message);

	response.cancelled = (result == IServiceVersionInstaller::CR_CANCELLED);
	response.found = (result != IServiceVersionInstaller::CR_NOT_FOUND);
	if (!message.isEmpty()){
		response.message = message;
	}

	return response;
}


sdl::V1_0::agentino::CServiceSecretStorePayload CServiceControllerComp::OnGetServiceSecretStore(
			const sdl::V1_0::agentino::CGetServiceSecretStoreGqlRequest& getServiceSecretStoreRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CServiceSecretStorePayload response;
	response.successful = false;
	response.exists = false;
	response.account = GetAgentAccountName();

	sdl::V1_0::agentino::GetServiceSecretStoreRequestArguments arguments = getServiceSecretStoreRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		response.message = QString("Unable to get the secret store of a service with empty ID");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	QString storeFilePath;
	QString masterKeyFilePath;
	bool hasSecretStore = false;
	QString message;
	if (!GetServiceSecretStoreFiles(serviceId, storeFilePath, masterKeyFilePath, hasSecretStore, message)
				|| (hasSecretStore && !ReadServiceSecretStoreStatus(storeFilePath, masterKeyFilePath, response, message))){
		SendErrorMessage(0, QString("Unable to get the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;

		return response;
	}

	response.successful = true;

	return response;
}


sdl::V1_0::agentino::CServiceSecretStorePayload CServiceControllerComp::OnImportServiceMasterKeyRecovery(
			const sdl::V1_0::agentino::CImportServiceMasterKeyRecoveryGqlRequest& importServiceMasterKeyRecoveryRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CServiceSecretStorePayload response;
	response.successful = false;
	response.exists = false;

	const QString accountName = GetAgentAccountName();
	response.account = accountName;

	sdl::V1_0::agentino::ImportServiceMasterKeyRecoveryRequestArguments arguments = importServiceMasterKeyRecoveryRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		response.message = QString("Unable to restore the master key of a service with empty ID");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	QByteArray passphrase = arguments.input->passphrase.has_value() ? arguments.input->passphrase->toUtf8() : QByteArray();
	const QByteArray recoveryDocument = arguments.input->recoveryDocument.has_value() ? arguments.input->recoveryDocument->toUtf8() : QByteArray();
	const bool replaceUnusableKey = arguments.input->replaceUnusableKey.has_value() && *arguments.input->replaceUnusableKey;

	QString storeFilePath;
	QString masterKeyFilePath;
	bool hasSecretStore = false;
	QString keptKeyFilePath;
	QString message;
	bool isImported = false;
	if (recoveryDocument.isEmpty() || recoveryDocument.size() > s_maxRecoveryDocumentSize){
		message = QString("The file is no recovery file of a master key");
	}
	else if (GetServiceSecretStoreFiles(serviceId, storeFilePath, masterKeyFilePath, hasSecretStore, message)){
		if (!hasSecretStore){
			message = QString("The service has no secret store: the schema of its settings gives none");
		}
		else{
			isImported = ImportServiceMasterKey(storeFilePath, masterKeyFilePath, recoveryDocument, passphrase, replaceUnusableKey, keptKeyFilePath, message);
		}
	}

	Wipe(passphrase);

	if (!isImported){
		SendErrorMessage(0, QString("Unable to restore the master key of the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;
	}
	else{
		const QString keptText = keptKeyFilePath.isEmpty()
					? QString()
					: QString("; the key file the account could not use is kept as '%1'").arg(QDir::toNativeSeparators(keptKeyFilePath));
		SendInfoMessage(0, QString("The master key of the secret store of the service '%1' was restored from a recovery file for the account '%2'%3")
					.arg(QString::fromUtf8(serviceId), accountName, keptText), "CServiceControllerComp");

		response.successful = true;
		if (!keptKeyFilePath.isEmpty()){
			response.message = QString("The key file the agent could not use is kept as '%1'").arg(QDir::toNativeSeparators(keptKeyFilePath));
		}
	}

	// The state after the import, also after a failed one: the page shows it
	QString statusMessage;
	if (hasSecretStore && !ReadServiceSecretStoreStatus(storeFilePath, masterKeyFilePath, response, statusMessage)){
		SendWarningMessage(0, QString("Unable to get the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), statusMessage), "CServiceControllerComp");
	}

	return response;
}


sdl::V1_0::agentino::CServiceSecretStorePayload CServiceControllerComp::OnExportServiceMasterKeyRecovery(
			const sdl::V1_0::agentino::CExportServiceMasterKeyRecoveryGqlRequest& exportServiceMasterKeyRecoveryRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CServiceSecretStorePayload response;
	response.successful = false;
	response.exists = false;
	response.account = GetAgentAccountName();

	sdl::V1_0::agentino::ExportServiceMasterKeyRecoveryRequestArguments arguments = exportServiceMasterKeyRecoveryRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		response.message = QString("Unable to export the master key of a service with empty ID");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	const bool isPassphraseLongEnough = arguments.input->passphrase.has_value() && (arguments.input->passphrase->length() >= s_minRecoveryPassphraseLength);
	QByteArray passphrase = arguments.input->passphrase.has_value() ? arguments.input->passphrase->toUtf8() : QByteArray();

	QString storeFilePath;
	QString masterKeyFilePath;
	bool hasSecretStore = false;
	QString message;
	QByteArray recoveryDocument;
	QByteArray keyId;
	if (!isPassphraseLongEnough){
		message = QString("The passphrase of the recovery file must have at least %1 characters").arg(s_minRecoveryPassphraseLength);
	}
	else if (GetServiceSecretStoreFiles(serviceId, storeFilePath, masterKeyFilePath, hasSecretStore, message)){
		ServiceSecretStore store;
		if (!hasSecretStore){
			message = QString("The service has no secret store: the schema of its settings gives none");
		}
		else if (CreateServiceSecretStore(storeFilePath, masterKeyFilePath, store, message)){
			const imtcrypt::ISecretStoreMaintenance::Status status = store.maintenancePtr->GetStatus();
			if (!status.isKeyAvailable){
				message = status.isKeyMissing
							? QString("The secret store has no master key yet: it is created with the first secret")
							: QString("The account of the agent cannot use the master key: %1").arg(status.problem);
			}
			else if (store.maintenancePtr->ExportRecovery(passphrase, recoveryDocument, message)){
				keyId = status.keyId;
			}
		}
	}

	Wipe(passphrase);

	if (recoveryDocument.isEmpty()){
		SendErrorMessage(0, QString("Unable to export the master key of the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;
	}
	else{
		SendInfoMessage(0, QString("A recovery file of the master key %1 of the secret store of the service '%2' was exported")
					.arg(QString::fromLatin1(keyId), QString::fromUtf8(serviceId)), "CServiceControllerComp");

		response.successful = true;
		response.recoveryDocument = QString::fromUtf8(recoveryDocument);
	}

	QString statusMessage;
	if (hasSecretStore && !ReadServiceSecretStoreStatus(storeFilePath, masterKeyFilePath, response, statusMessage)){
		SendWarningMessage(0, QString("Unable to get the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), statusMessage), "CServiceControllerComp");
	}

	return response;
}


sdl::V1_0::agentino::CServiceSecretStorePayload CServiceControllerComp::OnRotateServiceMasterKey(
			const sdl::V1_0::agentino::CRotateServiceMasterKeyGqlRequest& rotateServiceMasterKeyRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	sdl::V1_0::agentino::CServiceSecretStorePayload response;
	response.successful = false;
	response.exists = false;

	const QString accountName = GetAgentAccountName();
	response.account = accountName;

	sdl::V1_0::agentino::RotateServiceMasterKeyRequestArguments arguments = rotateServiceMasterKeyRequest.GetRequestedArguments();
	if (!arguments.input.has_value() || !arguments.input->serviceId.has_value()){
		response.message = QString("Unable to replace the master key of a service with empty ID");

		return response;
	}

	const QByteArray serviceId = *arguments.input->serviceId;
	response.serviceId = serviceId;

	QString storeFilePath;
	QString masterKeyFilePath;
	bool hasSecretStore = false;
	QString message;
	QByteArray oldKeyId;
	QByteArray newKeyId;
	bool isRotated = false;
	if (GetServiceSecretStoreFiles(serviceId, storeFilePath, masterKeyFilePath, hasSecretStore, message)){
		if (!hasSecretStore){
			message = QString("The service has no secret store: the schema of its settings gives none");
		}
		else{
			// A running service keeps the key it read: it could read no secret after the rotation
			const QStringList runningServices = GetRunningServicesOfSecretStore(storeFilePath);
			ServiceSecretStore store;
			if (!runningServices.isEmpty()){
				message = QString("Stop the services that use the secret store first: %1").arg(runningServices.join(", "));
			}
			else if (CreateServiceSecretStore(storeFilePath, masterKeyFilePath, store, message)){
				const imtcrypt::ISecretStoreMaintenance::Status status = store.maintenancePtr->GetStatus();
				if (!status.isKeyAvailable){
					message = status.isKeyMissing
								? QString("The secret store has no master key yet: it is created with the first secret")
								: QString("The account of the agent cannot use the master key: %1").arg(status.problem);
				}
				else{
					oldKeyId = status.keyId;
					isRotated = store.maintenancePtr->RotateMasterKey(newKeyId, message);
				}
			}
		}
	}

	if (!isRotated){
		SendErrorMessage(0, QString("Unable to replace the master key of the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), message), "CServiceControllerComp");

		response.message = message;
	}
	else{
		SendInfoMessage(0, QString("The master key %1 of the secret store of the service '%2' was replaced by %3 for the account '%4'")
					.arg(QString::fromLatin1(oldKeyId), QString::fromUtf8(serviceId), QString::fromLatin1(newKeyId), accountName),
					"CServiceControllerComp");

		response.successful = true;
	}

	QString statusMessage;
	if (hasSecretStore && !ReadServiceSecretStoreStatus(storeFilePath, masterKeyFilePath, response, statusMessage)){
		SendWarningMessage(0, QString("Unable to get the secret store of the service '%1': %2").arg(QString::fromUtf8(serviceId), statusMessage), "CServiceControllerComp");
	}

	return response;
}


// private methods

QString CServiceControllerComp::GetConfiguratorSettingsFilePath(const QByteArray& serviceId) const
{
	// Without it the configurator works with its own settings file, as before the settings file was given to it
	QString errorMessage;

	return GetServiceSettingsFilePath(serviceId, errorMessage);
}


QString CServiceControllerComp::GetServiceSettingsFilePath(const QByteArray& serviceId, QString& errorMessage) const
{
	if (!m_serviceCollectionCompPtr.IsValid()){
		errorMessage = QString("Attribute 'ServiceCollection' was not set");

		return QString();
	}

	agentinodata::IServiceInfo* serviceInfoPtr = nullptr;
	imtbase::IObjectCollection::DataPtr serviceDataPtr;
	if (m_serviceCollectionCompPtr->GetObjectData(serviceId, serviceDataPtr)){
		serviceInfoPtr = dynamic_cast<agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
	}

	if (serviceInfoPtr == nullptr){
		errorMessage = QString("Service '%1' was not found").arg(QString::fromUtf8(serviceId));

		return QString();
	}

	QByteArray settingsPath = serviceInfoPtr->GetServiceSettingsPath();
	if (settingsPath.isEmpty()){
		errorMessage = QString("Service '%1' has no settings path configured").arg(QString::fromUtf8(serviceId));

		return QString();
	}

	QByteArray servicePath = serviceInfoPtr->GetServicePath();

	QFileInfo settingsFileInfo(QString::fromUtf8(settingsPath));
	if (!settingsFileInfo.isAbsolute()){
		// Relative paths are resolved against the service directory
		if (servicePath.isEmpty()){
			errorMessage = QString("Service '%1' has no path configured, cannot resolve relative settings path").arg(QString::fromUtf8(serviceId));

			return QString();
		}

		QDir serviceDir(QFileInfo(QString::fromUtf8(servicePath)).absolutePath());
		settingsFileInfo.setFile(serviceDir, QString::fromUtf8(settingsPath));
	}

	QString resolvedSettingsPath = QDir::cleanPath(settingsFileInfo.absoluteFilePath());

	return resolvedSettingsPath;
}


bool CServiceControllerComp::ReadSettingsView(const QString& servicePath, QString& qml, QString& errorMessage) const
{
	qml.clear();

	QByteArray data;
	const CSettingsResourcesArchive::ReadResult result = CSettingsResourcesArchive::ReadFile(
				servicePath,
				CSettingsResourcesArchive::s_settingsViewFileName,
				data,
				errorMessage);
	if (result == CSettingsResourcesArchive::RR_ERROR){
		return false;
	}

	if (result == CSettingsResourcesArchive::RR_FOUND){
		qml = QString::fromUtf8(data);
	}

	return true;
}


bool CServiceControllerComp::ReadSchemaSettings(
			const QByteArray& serviceId,
			const QString& servicePath,
			CServiceSchemaSettings& settings,
			bool& hasSchema,
			QString& errorMessage) const
{
	if (!settings.ReadScripts(servicePath, hasSchema, errorMessage)){
		return false;
	}

	if (!hasSchema){
		return true;
	}

	// The location of the settings: the settings file of the service without the relative path of the schema
	const QString settingsPath = GetServiceSettingsFilePath(serviceId, errorMessage);
	if (settingsPath.isEmpty()){
		return false;
	}

	return settings.SetSettingsFilePath(settingsPath, errorMessage);
}


bool CServiceControllerComp::LoadSchemaValues(const CServiceSchemaSettings& settings, QJsonObject& values, QString& errorMessage) const
{
	QStringList warnings;
	if (!settings.LoadValues(values, warnings, errorMessage)){
		return false;
	}

	for (const QString& warning : warnings){
		SendWarningMessage(0, QString("%1: %2").arg(QDir::toNativeSeparators(settings.GetFilePath()), warning), "CServiceControllerComp");
	}

	return true;
}


bool CServiceControllerComp::SaveSchemaValues(
			const CServiceSchemaSettings& settings,
			const QJsonObject& values,
			const QMap<QByteArray, QByteArray>& secrets,
			QString& errorMessage) const
{
	// Serialized first: a refused value writes no secret
	QByteArray fileContent;
	if (!settings.GetScript().SerializeValues(values, fileContent, errorMessage)){
		return false;
	}

	if (!WriteServiceSecrets(settings, secrets, errorMessage)){
		return false;
	}

	return settings.WriteFile(fileContent, errorMessage);
}


bool CServiceControllerComp::WriteServiceSecrets(const CServiceSchemaSettings& settings, const QMap<QByteArray, QByteArray>& secrets, QString& errorMessage) const
{
	if (secrets.isEmpty()){
		return true;
	}

	const QString storeFile = settings.GetScript().GetSecretStoreFilePath();
	const QString masterKeyFile = settings.GetScript().GetMasterKeyFilePath();
	if (storeFile.isEmpty() || masterKeyFile.isEmpty()){
		errorMessage = QString("The schema of the settings of the service gives no secret store");

		return false;
	}

	const QDir locationDir(settings.GetLocation());
	const QString storeFilePath = QDir::cleanPath(locationDir.absoluteFilePath(storeFile));
	const QString masterKeyFilePath = QDir::cleanPath(locationDir.absoluteFilePath(masterKeyFile));

	ServiceSecretStore store;
	if (!CreateServiceSecretStore(storeFilePath, masterKeyFilePath, store, errorMessage)){
		errorMessage = QString("%1: the secrets of the service cannot be saved").arg(errorMessage);

		return false;
	}

	for (auto iterator = secrets.constBegin(); iterator != secrets.constEnd(); ++iterator){
		if (!store.storePtr->SetSecret(iterator.key(), iterator.value())){
			errorMessage = QString("Unable to save the secret '%1' in the secret store '%2' of the service: the store or its master key '%3' cannot be used by the account '%4' of the agent. A key made by another account is restored from a recovery file on the page \"Secret Store\" of the service")
						.arg(QString::fromUtf8(iterator.key()), QDir::toNativeSeparators(storeFilePath), QDir::toNativeSeparators(masterKeyFilePath), GetAgentAccountName());

			return false;
		}
	}

	return true;
}


bool CServiceControllerComp::CreateServiceSecretStore(
			const QString& storeFilePath,
			const QString& masterKeyFilePath,
			ServiceSecretStore& store,
			QString& errorMessage) const
{
	if (!m_serviceSecretStoreFactPtr.IsValid()){
		errorMessage = QString("The agent has no secret store for the services (ServiceSecretStoreFactory)");

		return false;
	}

	store.componentPtr = m_serviceSecretStoreFactPtr.CreateComponent();
	icomp::IComponent* componentPtr = store.componentPtr.get();
	store.storePtr = m_serviceSecretStoreFactPtr.ExtractInterface(componentPtr);
	store.maintenancePtr = (componentPtr != nullptr)
				? static_cast<imtcrypt::ISecretStoreMaintenance*>(componentPtr->GetInterface(istd::CClassInfo::GetInfo<imtcrypt::ISecretStoreMaintenance>()))
				: nullptr;
	ifile::IFileNameParam* storeFilePtr = (componentPtr != nullptr)
				? static_cast<ifile::IFileNameParam*>(componentPtr->GetInterface(istd::CClassInfo::GetInfo<ifile::IFileNameParam>(), "StoreFile"))
				: nullptr;
	ifile::IFileNameParam* masterKeyFilePtr = (componentPtr != nullptr)
				? static_cast<ifile::IFileNameParam*>(componentPtr->GetInterface(istd::CClassInfo::GetInfo<ifile::IFileNameParam>(), "MasterKeyFile"))
				: nullptr;
	if (store.storePtr == nullptr || store.maintenancePtr == nullptr || storeFilePtr == nullptr || masterKeyFilePtr == nullptr){
		errorMessage = QString("The secret store of the services (ServiceSecretStoreFactory) has no store, no maintenance of the store or no files StoreFile and MasterKeyFile");

		return false;
	}

	storeFilePtr->SetPath(storeFilePath);
	masterKeyFilePtr->SetPath(masterKeyFilePath);

	return true;
}


bool CServiceControllerComp::GetServiceSecretStoreFiles(
			const QByteArray& serviceId,
			QString& storeFilePath,
			QString& masterKeyFilePath,
			bool& hasSecretStore,
			QString& errorMessage) const
{
	hasSecretStore = false;

	QString servicePath;
	QString configuratorMessage;
	GetServiceConfiguratorPath(serviceId, servicePath, configuratorMessage);
	if (servicePath.isEmpty()){
		errorMessage = configuratorMessage;

		return false;
	}

	CServiceSchemaSettings settings;
	bool hasSchema = false;
	if (!ReadSchemaSettings(serviceId, servicePath, settings, hasSchema, errorMessage)){
		return false;
	}

	if (!hasSchema){
		return true;
	}

	const QString storeFile = settings.GetScript().GetSecretStoreFilePath();
	const QString masterKeyFile = settings.GetScript().GetMasterKeyFilePath();
	if (storeFile.isEmpty() || masterKeyFile.isEmpty()){
		return true;
	}

	const QDir locationDir(settings.GetLocation());
	storeFilePath = QDir::cleanPath(locationDir.absoluteFilePath(storeFile));
	masterKeyFilePath = QDir::cleanPath(locationDir.absoluteFilePath(masterKeyFile));
	hasSecretStore = true;

	return true;
}


QStringList CServiceControllerComp::GetRunningServicesOfSecretStore(const QString& storeFilePath) const
{
	QStringList retVal;
	if (!m_serviceCollectionCompPtr.IsValid() || !m_serviceControllerCompPtr.IsValid()){
		return retVal;
	}

	const imtbase::ICollectionInfo::Ids serviceIds = m_serviceCollectionCompPtr->GetElementIds();
	for (const QByteArray& serviceId : serviceIds){
		const agentinodata::IServiceStatusInfo::ServiceStatus status = m_serviceControllerCompPtr->GetServiceStatus(serviceId);
		if ((status != agentinodata::IServiceStatusInfo::SS_RUNNING) && (status != agentinodata::IServiceStatusInfo::SS_STARTING)){
			continue;
		}

		QString otherStoreFilePath;
		QString otherMasterKeyFilePath;
		bool hasSecretStore = false;
		QString errorMessage;
		if (!GetServiceSecretStoreFiles(serviceId, otherStoreFilePath, otherMasterKeyFilePath, hasSecretStore, errorMessage) || !hasSecretStore){
			continue;
		}

		if (QFileInfo(otherStoreFilePath) == QFileInfo(storeFilePath)){
			const QString name = m_serviceCollectionCompPtr->GetElementInfo(serviceId, imtbase::ICollectionInfo::EIT_NAME).toString();
			retVal.append(name.isEmpty() ? QString::fromUtf8(serviceId) : QString("'%1'").arg(name));
		}
	}

	return retVal;
}


bool CServiceControllerComp::ReadServiceSecretStoreStatus(
			const QString& storeFilePath,
			const QString& masterKeyFilePath,
			sdl::V1_0::agentino::CServiceSecretStorePayload& payload,
			QString& errorMessage) const
{
	ServiceSecretStore store;
	if (!CreateServiceSecretStore(storeFilePath, masterKeyFilePath, store, errorMessage)){
		return false;
	}

	const imtcrypt::ISecretStoreMaintenance::Status status = store.maintenancePtr->GetStatus();

	payload.exists = true;
	payload.storeFile = QDir::toNativeSeparators(storeFilePath);
	payload.masterKeyFile = QDir::toNativeSeparators(masterKeyFilePath);
	payload.readable = status.isReadable;
	payload.secretCount = status.secretCount;
	payload.keyAvailable = status.isKeyAvailable;
	payload.keyMissing = status.isKeyMissing;
	// The key file is there, but the account of the agent cannot use it: e.g. it was made by another account
	payload.keyUnusable = status.isReadable && !status.isKeyAvailable && !status.isKeyMissing && QFileInfo::exists(masterKeyFilePath);
	payload.keyId = QString::fromLatin1(status.keyId);
	payload.foreignKeyIds = QString::fromLatin1(status.foreignKeyIds.join(", "));
	payload.keyProtection = status.keyProtection;
	payload.problem = status.problem;

	return true;
}


bool CServiceControllerComp::ImportServiceMasterKey(
			const QString& storeFilePath,
			const QString& masterKeyFilePath,
			const QByteArray& recoveryDocument,
			const QByteArray& passphrase,
			bool replaceUnusableKey,
			QString& keptKeyFilePath,
			QString& errorMessage) const
{
	keptKeyFilePath.clear();

	ServiceSecretStore store;
	if (!CreateServiceSecretStore(storeFilePath, masterKeyFilePath, store, errorMessage)){
		return false;
	}

	const imtcrypt::ISecretStoreMaintenance::Status status = store.maintenancePtr->GetStatus();
	if (!status.isReadable){
		errorMessage = QString("The secret store '%1' cannot be read: %2").arg(QDir::toNativeSeparators(storeFilePath), status.problem);

		return false;
	}

	if (status.isKeyAvailable){
		errorMessage = QString("The secret store has a master key the agent can use (%1): it is not replaced").arg(QString::fromLatin1(status.keyId));

		return false;
	}

	if (status.isKeyMissing){
		return store.maintenancePtr->ImportRecovery(recoveryDocument, passphrase, errorMessage);
	}

	if (!QFileInfo::exists(masterKeyFilePath)){
		errorMessage = status.problem;

		return false;
	}

	if (!replaceUnusableKey){
		errorMessage = QString("The master key file '%1' cannot be used by the account of the agent: %2")
					.arg(QDir::toNativeSeparators(masterKeyFilePath), status.problem);

		return false;
	}

	// The key is written to a new file next to the key file first: the store is without a key file only between the
	// two renames, a service saving a secret meanwhile would make a new key
	const QString newKeyFilePath = masterKeyFilePath + QStringLiteral(".import");
	if (QFileInfo::exists(newKeyFilePath) && !QFile::remove(newKeyFilePath)){
		errorMessage = QString("Unable to remove the file '%1' left by an earlier import").arg(QDir::toNativeSeparators(newKeyFilePath));

		return false;
	}

	{
		ServiceSecretStore importStore;
		if (!CreateServiceSecretStore(storeFilePath, newKeyFilePath, importStore, errorMessage)){
			return false;
		}

		if (!importStore.maintenancePtr->ImportRecovery(recoveryDocument, passphrase, errorMessage)){
			QFile::remove(newKeyFilePath);

			return false;
		}
	}

	const QString keptFilePath = QString("%1.unusable-%2").arg(masterKeyFilePath, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
	if (!QFile::rename(masterKeyFilePath, keptFilePath)){
		QFile::remove(newKeyFilePath);
		errorMessage = QString("Unable to rename the master key file '%1' the agent cannot use").arg(QDir::toNativeSeparators(masterKeyFilePath));

		return false;
	}

	if (!QFile::rename(newKeyFilePath, masterKeyFilePath)){
		// The old key file gets its name back
		QFile::rename(keptFilePath, masterKeyFilePath);
		QFile::remove(newKeyFilePath);
		errorMessage = QString("Unable to put the restored master key into the file '%1'").arg(QDir::toNativeSeparators(masterKeyFilePath));

		return false;
	}

	keptKeyFilePath = keptFilePath;

	return true;
}


void CServiceControllerComp::UpdateServiceCopy(const QByteArray& serviceId) const
{
	if (!m_serviceCollectionCompPtr.IsValid() || !m_connectionCollectionProviderCompPtr.IsValid()){
		return;
	}

	// Reads the settings of the service again if they changed
	imtservice::IConnectionCollectionSharedPtr connectionCollectionPtr =
				m_connectionCollectionProviderCompPtr->GetConnectionCollectionByServiceId(serviceId);
	if (!connectionCollectionPtr.IsValid()){
		return;
	}

	imtbase::IObjectCollection::DataPtr serviceDataPtr;
	if (!m_serviceCollectionCompPtr->GetObjectData(serviceId, serviceDataPtr)){
		return;
	}

	agentinodata::IServiceInfo* serviceInfoPtr = dynamic_cast<agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
	if (serviceInfoPtr == nullptr){
		return;
	}

	bool isChanged = agentinodata::UpdateServiceFromConnectionCollection(*serviceInfoPtr, *connectionCollectionPtr);

	// The SSL switched in the settings of the service
	const CSettingsConfiguratorConnectionCollection* settingsConfiguratorCollectionPtr =
				dynamic_cast<const CSettingsConfiguratorConnectionCollection*>(connectionCollectionPtr.GetPtr());
	if ((settingsConfiguratorCollectionPtr != nullptr) && settingsConfiguratorCollectionPtr->UpdateSecureModes(*serviceInfoPtr)){
		isChanged = true;
	}

	if (isChanged && !m_serviceCollectionCompPtr->SetObjectData(serviceId, *serviceInfoPtr)){
		SendErrorMessage(0, QString("Unable to update the connections of the service '%1' in the services of the agent").arg(QString::fromUtf8(serviceId)), "CServiceControllerComp");
	}
}


QString CServiceControllerComp::GetServiceConfiguratorPath(const QByteArray& serviceId, QString& servicePath, QString& errorMessage) const
{
	servicePath.clear();

	if (!m_serviceCollectionCompPtr.IsValid()){
		errorMessage = QString("Attribute 'ServiceCollection' was not set");

		return QString();
	}

	const agentinodata::IServiceInfo* serviceInfoPtr = nullptr;
	imtbase::IObjectCollection::DataPtr serviceDataPtr;
	if (m_serviceCollectionCompPtr->GetObjectData(serviceId, serviceDataPtr)){
		serviceInfoPtr = dynamic_cast<const agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
	}

	if (serviceInfoPtr == nullptr){
		errorMessage = QString("Service '%1' was not found").arg(QString::fromUtf8(serviceId));

		return QString();
	}

	servicePath = QString::fromUtf8(serviceInfoPtr->GetServicePath());
	if (servicePath.isEmpty()){
		errorMessage = QString("Service '%1' has no path configured").arg(QString::fromUtf8(serviceId));

		return QString();
	}

	// The configurator is named after the service type (Puma: PumaServerConfigurator), else after the service
	const QStringList names = QStringList() << serviceInfoPtr->GetServiceTypeId() << serviceInfoPtr->GetServiceName();
	const QString configuratorPath = CServiceConfiguratorRunner::FindConfigurator(servicePath, names);
	if (configuratorPath.isEmpty()){
		QStringList fileNames;
		for (const QString& name : names){
			if (!name.isEmpty() && !fileNames.contains(CServiceConfiguratorRunner::GetConfiguratorFileName(name))){
				fileNames << CServiceConfiguratorRunner::GetConfiguratorFileName(name);
			}
		}

		errorMessage = fileNames.isEmpty()
					? QString("The service '%1' has neither a type nor a name to find its configurator").arg(QString::fromUtf8(serviceId))
					: QString("No configurator of the service was found in '%1' (looked for %2)")
								.arg(QDir::toNativeSeparators(QFileInfo(servicePath).absolutePath()), fileNames.join(QStringLiteral(", ")));

		return QString();
	}

	return configuratorPath;
}


} // namespace agentgql


