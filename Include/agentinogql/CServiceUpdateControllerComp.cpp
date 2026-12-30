// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceUpdateControllerComp.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Updates.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Services.h>


// STL includes
#include <algorithm>
#include <memory>

// Qt includes
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSet>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

// ImtCore includes
#include <imtcom/CRequestSender.h>
#include <imtgql/CGqlContext.h>
#include <imtgql/CGqlRequest.h>
#include <imthttp/CHttpRequest.h>

// Agentino includes
#include <agentinodata/CServiceVersionInfo.h>
#include <agentinodata/IServiceInfo.h>
#include <agentinogql/CServiceVersionCollectionControllerComp.h>
#include <agentinogql/CServiceVersionPaths.h>
#include <agentinogql/CVersionInfoFile.h>


namespace agentinogql
{


// Operating system families shown on the "Update" page, in the order of the panel.
static const QString s_windowsFamily = QStringLiteral("Windows");
static const QString s_linuxFamily = QStringLiteral("Linux");
static const QString s_macOsFamily = QStringLiteral("macOS");
static const QString s_otherFamily = QStringLiteral("Other");

// Suffix of the archives of a version: the files of the folder of the version sent to the agents.
static const QString s_archiveSuffix = QStringLiteral(".zip");

// The file of the information of a version downloaded from the version repository (a short text) and the time it is waited for.
static const qint64 s_maxArchiveEntrySize = 1024 * 1024;
static const int s_archiveEntryTimeout = 15000;

// The reason of a refusal of the storage of the version repository, and the one of a file missing from the archive.
static const QByteArray s_storageErrorHeader = QByteArrayLiteral("X-Storage-Error");
static const QByteArray s_archiveEntryNotFoundError = QByteArrayLiteral("archive-entry-not-found");


// public methods

// reimplemented (imtrest::IHttpFileResolver)

imthttp::IProtocolEngine::StatusCode CServiceUpdateControllerComp::ResolveFile(const imthttp::CHttpRequest& request, FileDescription& file) const
{
	if (!m_serviceVersionCollectionCompPtr.IsValid()){
		SendErrorMessage(0, QStringLiteral("Unable to send the archive of a service version. Error: Component reference 'ServiceVersionCollection' was not set"), "CServiceUpdateControllerComp");

		return imthttp::IProtocolEngine::SC_INTERNAL_ERROR;
	}

	// The path of the request: <FileCommandId>/<version ID>/<file name> (decoded).
	QString requestPath = QString::fromUtf8(request.GetCommandId());
	while (requestPath.startsWith(QLatin1Char('/'))){
		requestPath.remove(0, 1);
	}

	const QString commandPrefix = GetFileCommandId() + QLatin1Char('/');
	if (!requestPath.startsWith(commandPrefix)){
		return imthttp::IProtocolEngine::SC_NOT_FOUND;
	}

	const QStringList parts = requestPath.mid(commandPrefix.length()).split(QLatin1Char('/'));
	if (parts.count() != 2 || parts[0].isEmpty() || !IsArchiveFileName(parts[1])){
		return imthttp::IProtocolEngine::SC_NOT_FOUND;
	}

	const QByteArray versionId = parts[0].toUtf8();
	const QString fileName = parts[1];

	// The archives are given to the approved agents installing the versions (header 'clientid').
	const QByteArray agentId = request.GetHeaderValue(QByteArrayLiteral("clientid"));
	if (agentId.isEmpty()){
		SendWarningMessage(
					0,
					QStringLiteral("The archive '%1' of the service version '%2' was refused to %3: the request is not sent by an agent (header 'clientid')")
								.arg(fileName, QString::fromUtf8(versionId), request.GetRemoteAddress().toString()),
					"CServiceUpdateControllerComp");

		return imthttp::IProtocolEngine::SC_FORBIDDEN;
	}

	if (m_enrollmentControllerCompPtr.IsValid() && m_enrollmentControllerCompPtr->Get(agentId).status != EnrollmentStatus::Approved){
		SendWarningMessage(
					0,
					QStringLiteral("The archive '%1' of the service version '%2' was refused to the agent '%3': the agent is not approved")
								.arg(fileName, QString::fromUtf8(versionId), QString::fromUtf8(agentId)),
					"CServiceUpdateControllerComp");

		return imthttp::IProtocolEngine::SC_FORBIDDEN;
	}

	// Only the archives of the versions added to the server are given.
	imtbase::IObjectCollection::DataPtr versionDataPtr;
	const agentinodata::IServiceVersionInfo* versionInfoPtr = nullptr;
	if (m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
		versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
	}

	if (versionInfoPtr == nullptr){
		return imthttp::IProtocolEngine::SC_NOT_FOUND;
	}

	const QString folderPath = GetCleanPath(versionInfoPtr->GetPath());
	if (folderPath.isEmpty()){
		return imthttp::IProtocolEngine::SC_NOT_FOUND;
	}

	// A version of the version repository: the agent downloads the archive from the repository itself.
	if (!IsServerFolder(folderPath)){
		return RedirectToRepositoryFile(folderPath, fileName, versionId, agentId, file);
	}

	// A file of the folder itself: a link leading out of the folder is not followed.
	const QFileInfo fileInfo(QDir(folderPath), fileName);
	const QString canonicalFolderPath = QFileInfo(folderPath).canonicalFilePath();
	if (!fileInfo.isFile() || canonicalFolderPath.isEmpty() || !IsSamePath(fileInfo.canonicalPath(), canonicalFolderPath)){
		return imthttp::IProtocolEngine::SC_NOT_FOUND;
	}

	file.filePath = fileInfo.absoluteFilePath();
	file.dataTypeId = QByteArrayLiteral("application/zip");

	return imthttp::IProtocolEngine::SC_OK;
}


// reimplemented (agentinogql::IServiceAutoUpdateRunner)

bool CServiceUpdateControllerComp::RunServiceAutoUpdate(
			const QByteArray& serviceTypeId,
			const QString& operatingSystem,
			const QByteArrayList& agentIds,
			QString& errorMessage) const
{
	if (!m_agentCollectionCompPtr.IsValid() || !m_serviceManagerCompPtr.IsValid() || !m_serviceVersionCollectionCompPtr.IsValid() || !m_asyncApiClientCompPtr.IsValid()){
		errorMessage = QStringLiteral("Component references 'AgentCollection', 'ServiceManager', 'ServiceVersionCollection' or 'AsyncApiClient' were not set");

		return false;
	}

	const QString serviceType = QString::fromUtf8(serviceTypeId);

	QString latestVersion;
	// The services are updated to an approved (checked) version only.
	const QByteArray latestVersionId = GetLatestApprovedVersionId(serviceTypeId, operatingSystem, latestVersion);
	if (latestVersionId.isEmpty()){
		errorMessage = QStringLiteral("No approved version of the service '%1' is added for %2").arg(serviceType, operatingSystem);

		return false;
	}

	const imtbase::ICollectionInfo::Ids existingAgentIds = m_agentCollectionCompPtr->GetElementIds();

	// The services running an older version than the latest approved one; a service of unknown version is not updated:
	// it might run that version or a later one already.
	ServiceFilter serviceFilter;
	QByteArrayList targetAgentIds;
	for (const QByteArray& agentId : agentIds){
		if (!existingAgentIds.contains(agentId)){
			SendWarningMessage(
						0,
						QStringLiteral("Automatic update of the service '%1' (%2): the agent '%3' does not exist").arg(serviceType, operatingSystem, QString::fromUtf8(agentId)),
						"CServiceUpdateControllerComp");

			continue;
		}

		const QString agentName = m_agentCollectionCompPtr->GetElementInfo(agentId, imtbase::ICollectionInfo::EIT_NAME).toString();
		const QString agentText = agentName.isEmpty() ? QString::fromUtf8(agentId) : agentName;

		const QList<AgentService> services = GetAgentServicesOfType(agentId, serviceType);
		for (const AgentService& service : services){
			if (service.version.isEmpty()){
				SendWarningMessage(
							0,
							QStringLiteral("Automatic update of the service '%1' on the agent '%2' is skipped: the version it runs is not known")
										.arg(service.name, agentText),
							"CServiceUpdateControllerComp");

				continue;
			}

			if (CServiceVersionCollectionControllerComp::CompareVersions(latestVersion, service.version) <= 0){
				continue;
			}

			serviceFilter[agentId].insert(service.id);
		}

		if (serviceFilter.contains(agentId)){
			targetAgentIds << agentId;
		}
	}

	if (targetAgentIds.isEmpty()){
		SendInfoMessage(
					0,
					QStringLiteral("Automatic update of the service '%1' (%2): the services of the chosen agents run the latest approved version '%3' or a later one, or the version is not known")
								.arg(serviceType, operatingSystem, latestVersion),
					"CServiceUpdateControllerComp");

		return true;
	}

	SendInfoMessage(
				0,
				QStringLiteral("Automatic update of the service '%1' (%2) to the version '%3' on %4 agent(s)")
							.arg(serviceType, operatingSystem, latestVersion)
							.arg(targetAgentIds.count()),
				"CServiceUpdateControllerComp");

	// The installation goes on as one started by "Install": the result is in the log and the installation tracker.
	sdl::V1_0::agentino::CInstallServiceVersionPayload payload;
	if (!StartInstallation(latestVersionId, targetAgentIds, &serviceFilter, true, QString(), payload, errorMessage)){
		return false;
	}

	// The installation is listed in "Installation history" of the versions page of the service.
	if (payload.installationId.has_value() && !payload.installationId->isEmpty()){
		SendInfoMessage(
					0,
					QStringLiteral("Automatic update of the service '%1' (%2) to the version '%3': installation '%4'")
								.arg(serviceType, operatingSystem, latestVersion, QString::fromUtf8(*payload.installationId)),
					"CServiceUpdateControllerComp");
	}

	// Nobody sees the answer: why the installation was not started on a service (the agent is not approved any more,
	// runs on another operating system, the service is being updated ...) goes to the log.
	const QList<sdl::V1_0::agentino::CServiceVersionInstallation> installations = payload.installations.has_value()
				? payload.installations->ToList()
				: QList<sdl::V1_0::agentino::CServiceVersionInstallation>();
	for (const sdl::V1_0::agentino::CServiceVersionInstallation& installation : installations){
		if (installation.started.has_value() && *installation.started){
			continue;
		}

		const QString message = installation.message.has_value() ? *installation.message : QString();

		SendWarningMessage(
					0,
					QStringLiteral("Automatic update of the service '%1' to the version '%2' is not started on the agent '%3': %4")
								.arg(installation.serviceName.has_value() ? *installation.serviceName : serviceType,
									 latestVersion,
									 installation.agentName.has_value() ? *installation.agentName : QString(),
									 message),
					"CServiceUpdateControllerComp");
	}

	return true;
}


// protected methods

// reimplemented (sdl::V1_0::agentino::CUpdatesGqlHandlerCompBase)

sdl::V1_0::agentino::CServiceUpdateListPayload CServiceUpdateControllerComp::OnServiceUpdatesList(
			const sdl::V1_0::agentino::CServiceUpdatesListGqlRequest& serviceUpdatesListRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceUpdateListPayload payload;

	if (!m_agentCollectionCompPtr.IsValid() || !m_serviceManagerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the service list. Error: Component references 'AgentCollection' or 'ServiceManager' were not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::ServiceUpdatesListRequestArguments arguments = serviceUpdatesListRequest.GetRequestedArguments();

	QString operatingSystemFamily;
	const QString* operatingSystemFamilyPtr = nullptr;
	if (arguments.input.has_value() && arguments.input->operatingSystem.has_value()){
		operatingSystemFamily = *arguments.input->operatingSystem;
		operatingSystemFamilyPtr = &operatingSystemFamily;
	}

	QList<sdl::V1_0::agentino::CServiceUpdateItem> items;

	const QMap<QString, ServiceTypeSummary> serviceTypeSummaries = GetServiceTypeSummaries(operatingSystemFamilyPtr);
	const QMap<QString, QString> latestVersions = GetLatestVersions(operatingSystemFamilyPtr);
	for (QMap<QString, ServiceTypeSummary>::const_iterator iter = serviceTypeSummaries.constBegin(); iter != serviceTypeSummaries.constEnd(); ++iter){
		sdl::V1_0::agentino::CServiceUpdateItem item;
		item.id = iter.key().toUtf8();
		item.name = iter.key();
		item.agentCount = iter.value().agentCount;
		// Empty if no version of the service type is added for the family
		item.latestVersion = latestVersions.value(iter.key());
		item.status = GetServiceTypeStatus(iter.value());
		// The automatic updates are set for an operating system family: not for all of them or the unknown one.
		item.autoUpdate = !operatingSystemFamily.isEmpty() && IsAutoUpdateEnabled(iter.key(), operatingSystemFamily);

		items << item;
	}

	payload.items.Emplace();
	payload.items->FromList(items);

	return payload;
}


sdl::V1_0::agentino::CAgentOperatingSystemList CServiceUpdateControllerComp::OnAgentOperatingSystemsList(
			const sdl::V1_0::agentino::CAgentOperatingSystemsListGqlRequest& /*agentOperatingSystemsListRequest*/,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CAgentOperatingSystemList payload;

	if (!m_agentCollectionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the operating systems of the agents. Error: Component reference 'AgentCollection' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	bool hasUnknown = false;
	const QStringList families = GetOperatingSystemFamilies(hasUnknown);

	payload.names.Emplace();
	payload.names->FromList(families);
	payload.hasUnknown = hasUnknown;

	return payload;
}


sdl::V1_0::agentino::CServiceVersionFolder CServiceUpdateControllerComp::OnGetServiceVersionFolder(
			const sdl::V1_0::agentino::CGetServiceVersionFolderGqlRequest& getServiceVersionFolderRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionFolder payload;

	if (!m_serviceVersionFoldersCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the folder of the service versions. Error: Component reference 'ServiceVersionFolders' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::GetServiceVersionFolderRequestArguments arguments = getServiceVersionFolderRequest.GetRequestedArguments();

	QByteArray serviceTypeId;
	QString operatingSystem;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			operatingSystem = arguments.input->operatingSystem->trimmed();
		}
	}

	const QString folderPath = m_serviceVersionFoldersCompPtr->GetServiceFolder(serviceTypeId, operatingSystem);

	FillServiceVersionFolder(payload, serviceTypeId, operatingSystem, folderPath);

	return payload;
}


sdl::V1_0::agentino::CServiceVersionFolder CServiceUpdateControllerComp::OnSetServiceVersionFolder(
			const sdl::V1_0::agentino::CSetServiceVersionFolderGqlRequest& setServiceVersionFolderRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionFolder payload;

	if (!m_serviceVersionFoldersCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to set the folder of the service versions. Error: Component reference 'ServiceVersionFolders' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::SetServiceVersionFolderRequestArguments arguments = setServiceVersionFolderRequest.GetRequestedArguments();

	QByteArray serviceTypeId;
	QString operatingSystem;
	QString path;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			operatingSystem = arguments.input->operatingSystem->trimmed();
		}
		if (arguments.input->path.has_value()){
			path = QDir::cleanPath(QDir::fromNativeSeparators(arguments.input->path->trimmed()));
		}
	}

	if (serviceTypeId.isEmpty() || operatingSystem.isEmpty()){
		errorMessage = QStringLiteral("Unable to set the folder of the service versions. Error: The service type or the operating system is not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	if (path.isEmpty()){
		errorMessage = QStringLiteral("Unable to set the folder of the service versions. Error: The folder is not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	if (!m_serviceVersionFileSystemCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to set the folder of the service versions. Error: Component reference 'ServiceVersionFileSystem' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	// The folder is looked up where it was chosen: in the version repository or on the disk of the server
	imtfile::IFileSystemStructureProvider::FileSystemEntry folderEntry;
	QString fileSystemError;
	if (!m_serviceVersionFileSystemCompPtr->Stat(path, folderEntry, fileSystemError)){
		errorMessage = QStringLiteral("Unable to set the folder of the service versions. Error: %1").arg(fileSystemError);
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	if (folderEntry.type != imtfile::IFileSystemStructureProvider::FileSystemEntry::Type::Dir
				&& folderEntry.type != imtfile::IFileSystemStructureProvider::FileSystemEntry::Type::Drive){
		errorMessage = QStringLiteral("Unable to set the folder of the service versions. Error: '%1' is not a folder").arg(CServiceVersionPaths::GetDisplayPath(path));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	// The model is stored by its auto persistence on the change. ServiceVersionUpdates observes it: the new
	// folder is looked into at once, the versions found in it are not new.
	m_serviceVersionFoldersCompPtr->SetServiceFolder(serviceTypeId, operatingSystem, path);

	FillServiceVersionFolder(payload, serviceTypeId, operatingSystem, path);

	return payload;
}


sdl::V1_0::agentino::CServiceVersionUpdateList CServiceUpdateControllerComp::OnServiceVersionUpdatesList(
			const sdl::V1_0::agentino::CServiceVersionUpdatesListGqlRequest& serviceVersionUpdatesListRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& /*errorMessage*/) const
{
	const sdl::V1_0::agentino::ServiceVersionUpdatesListRequestArguments arguments = serviceVersionUpdatesListRequest.GetRequestedArguments();

	QByteArray serviceTypeId;
	QString operatingSystem;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			operatingSystem = arguments.input->operatingSystem->trimmed();
		}
	}

	// Without the component there are no new versions: the pages show no indication.
	return GetServiceVersionUpdateList(serviceTypeId, operatingSystem);
}


sdl::V1_0::agentino::CServiceVersionUpdateList CServiceUpdateControllerComp::OnSetServiceVersionUpdatesViewed(
			const sdl::V1_0::agentino::CSetServiceVersionUpdatesViewedGqlRequest& setServiceVersionUpdatesViewedRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	if (!m_serviceVersionUpdatesCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to set the new versions of the service seen. Error: Component reference 'ServiceVersionUpdates' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceVersionUpdateList();
	}

	const sdl::V1_0::agentino::SetServiceVersionUpdatesViewedRequestArguments arguments = setServiceVersionUpdatesViewedRequest.GetRequestedArguments();

	QByteArray serviceTypeId;
	QString operatingSystem;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			operatingSystem = arguments.input->operatingSystem->trimmed();
		}
	}

	if (serviceTypeId.isEmpty()){
		errorMessage = QStringLiteral("Unable to set the new versions of the service seen. Error: The service type is not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceVersionUpdateList();
	}

	// The state is stored by its auto persistence on the change.
	m_serviceVersionUpdatesCompPtr->SetUpdatesViewed(serviceTypeId, operatingSystem);

	return GetServiceVersionUpdateList();
}


sdl::V1_0::agentino::CInstallServiceVersionPayload CServiceUpdateControllerComp::OnInstallServiceVersion(
			const sdl::V1_0::agentino::CInstallServiceVersionGqlRequest& installServiceVersionRequest,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CInstallServiceVersionPayload payload;

	if (!m_agentCollectionCompPtr.IsValid() || !m_serviceManagerCompPtr.IsValid() || !m_serviceVersionCollectionCompPtr.IsValid() || !m_asyncApiClientCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to install the service version. Error: Component references 'AgentCollection', 'ServiceManager', 'ServiceVersionCollection' or 'AsyncApiClient' were not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::InstallServiceVersionRequestArguments arguments = installServiceVersionRequest.GetRequestedArguments();

	QByteArray versionId;
	QByteArrayList agentIds;
	if (arguments.input.has_value()){
		if (arguments.input->versionId.has_value()){
			versionId = *arguments.input->versionId;
		}
		if (arguments.input->agentIds.has_value()){
			agentIds = arguments.input->agentIds->ToList();
		}
	}

	StartInstallation(versionId, agentIds, nullptr, false, GetRequestUserName(gqlRequest), payload, errorMessage);

	return payload;
}


sdl::V1_0::agentino::CServiceAutoUpdate CServiceUpdateControllerComp::OnGetServiceAutoUpdate(
			const sdl::V1_0::agentino::CGetServiceAutoUpdateGqlRequest& getServiceAutoUpdateRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	if (!m_serviceAutoUpdatesCompPtr.IsValid() || !m_agentCollectionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the automatic update of the service. Error: Component references 'ServiceAutoUpdates' or 'AgentCollection' were not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceAutoUpdate();
	}

	const sdl::V1_0::agentino::GetServiceAutoUpdateRequestArguments arguments = getServiceAutoUpdateRequest.GetRequestedArguments();

	QByteArray serviceTypeId;
	QString operatingSystem;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			operatingSystem = arguments.input->operatingSystem->trimmed();
		}
	}

	if (serviceTypeId.isEmpty() || operatingSystem.isEmpty()){
		errorMessage = QStringLiteral("Unable to get the automatic update of the service. Error: The service type or the operating system is not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceAutoUpdate();
	}

	return GetServiceAutoUpdate(serviceTypeId, operatingSystem);
}


sdl::V1_0::agentino::CServiceAutoUpdate CServiceUpdateControllerComp::OnSetServiceAutoUpdate(
			const sdl::V1_0::agentino::CSetServiceAutoUpdateGqlRequest& setServiceAutoUpdateRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	if (!m_serviceAutoUpdatesCompPtr.IsValid() || !m_agentCollectionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to set the automatic update of the service. Error: Component references 'ServiceAutoUpdates' or 'AgentCollection' were not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceAutoUpdate();
	}

	const sdl::V1_0::agentino::SetServiceAutoUpdateRequestArguments arguments = setServiceAutoUpdateRequest.GetRequestedArguments();

	agentinodata::IServiceAutoUpdates::AutoUpdate autoUpdate;
	QString time;
	bool isPeriodSet = false;
	QList<sdl::V1_0::agentino::CServiceAutoUpdateAgentInput> agentInputs;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			autoUpdate.serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			autoUpdate.operatingSystem = arguments.input->operatingSystem->trimmed();
		}
		if (arguments.input->time.has_value()){
			time = arguments.input->time->trimmed();
		}
		if (arguments.input->periodDays.has_value()){
			autoUpdate.periodDays = *arguments.input->periodDays;
			isPeriodSet = true;
		}
		if (arguments.input->agents.has_value()){
			agentInputs = arguments.input->agents->ToList();
		}
	}

	if (autoUpdate.serviceTypeId.isEmpty() || autoUpdate.operatingSystem.isEmpty()){
		errorMessage = QStringLiteral("Unable to set the automatic update of the service. Error: The service type or the operating system is not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceAutoUpdate();
	}

	// The common time and period: the defaults of the agents (2:00 every day if they are not given).
	if (!time.isEmpty() && !ParseTimeOfDay(time, autoUpdate.timeMinutes)){
		errorMessage = QStringLiteral("Unable to set the automatic update of the service. Error: '%1' is not a time of day (HH:mm)").arg(time);
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceAutoUpdate();
	}

	if (isPeriodSet && (autoUpdate.periodDays < 1 || autoUpdate.periodDays > 365)){
		errorMessage = QStringLiteral("Unable to set the automatic update of the service. Error: The period must be 1 - 365 days, not %1").arg(autoUpdate.periodDays);
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return sdl::V1_0::agentino::CServiceAutoUpdate();
	}

	// The agents that do not exist (any more) are dropped: an automatic update without agents is turned off.
	const imtbase::ICollectionInfo::Ids existingAgentIds = m_agentCollectionCompPtr->GetElementIds();
	for (const sdl::V1_0::agentino::CServiceAutoUpdateAgentInput& agentInput : std::as_const(agentInputs)){
		agentinodata::IServiceAutoUpdates::AgentAutoUpdate agent;
		if (agentInput.id.has_value()){
			agent.agentId = *agentInput.id;
		}

		if (agent.agentId.isEmpty() || !existingAgentIds.contains(agent.agentId)){
			continue;
		}

		agent.timeMinutes = autoUpdate.timeMinutes;
		agent.periodDays = autoUpdate.periodDays;

		const QString agentTime = agentInput.time.has_value() ? agentInput.time->trimmed() : QString();
		if (!agentTime.isEmpty() && !ParseTimeOfDay(agentTime, agent.timeMinutes)){
			errorMessage = QStringLiteral("Unable to set the automatic update of the service. Error: '%1' is not a time of day (HH:mm) for the agent '%2'")
						.arg(agentTime, QString::fromUtf8(agent.agentId));
			SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

			return sdl::V1_0::agentino::CServiceAutoUpdate();
		}

		if (agentInput.periodDays.has_value()){
			agent.periodDays = *agentInput.periodDays;
			if (agent.periodDays < 1 || agent.periodDays > 365){
				errorMessage = QStringLiteral("Unable to set the automatic update of the service. Error: The period must be 1 - 365 days, not %1 for the agent '%2'")
							.arg(agent.periodDays)
							.arg(QString::fromUtf8(agent.agentId));
				SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

				return sdl::V1_0::agentino::CServiceAutoUpdate();
			}
		}

		autoUpdate.agents << agent;
	}

	// The model is stored by its auto persistence on the change; the scheduler reads it when the time comes.
	m_serviceAutoUpdatesCompPtr->SetAutoUpdate(autoUpdate);

	const sdl::V1_0::agentino::CServiceAutoUpdate payload = GetServiceAutoUpdate(autoUpdate.serviceTypeId, autoUpdate.operatingSystem);

	if (autoUpdate.agents.isEmpty()){
		SendInfoMessage(
					0,
					QStringLiteral("The automatic update of the service '%1' (%2) is turned off")
								.arg(QString::fromUtf8(autoUpdate.serviceTypeId), autoUpdate.operatingSystem),
					"CServiceUpdateControllerComp");
	}
	else{
		QStringList agentTexts;
		for (const agentinodata::IServiceAutoUpdates::AgentAutoUpdate& agent : std::as_const(autoUpdate.agents)){
			agentTexts << QStringLiteral("%1 at %2 every %3 day(s)")
						.arg(QString::fromUtf8(agent.agentId), FormatTimeOfDay(agent.timeMinutes))
						.arg(agent.periodDays);
		}

		SendInfoMessage(
					0,
					QStringLiteral("The automatic update of the service '%1' (%2) is set: %3; next update %4")
								.arg(QString::fromUtf8(autoUpdate.serviceTypeId), autoUpdate.operatingSystem, agentTexts.join(QStringLiteral(", ")))
								.arg(payload.nextRunTime.has_value() ? *payload.nextRunTime : QString()),
					"CServiceUpdateControllerComp");
	}

	return payload;
}


sdl::V1_0::agentino::CInstallServiceVersionPayload CServiceUpdateControllerComp::OnGetServiceVersionInstallation(
			const sdl::V1_0::agentino::CGetServiceVersionInstallationGqlRequest& getServiceVersionInstallationRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CInstallServiceVersionPayload payload;

	if (!m_installationTrackerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the installation of the service version. Error: Component reference 'InstallationTracker' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::GetServiceVersionInstallationRequestArguments arguments = getServiceVersionInstallationRequest.GetRequestedArguments();

	QByteArray installationId;
	if (arguments.input.has_value() && arguments.input->installationId.has_value()){
		installationId = *arguments.input->installationId;
	}

	IServiceVersionInstallationTracker::Installation installation;
	if (installationId.isEmpty() || !m_installationTrackerCompPtr->GetInstallation(installationId, installation)){
		errorMessage = QStringLiteral("Unable to get the installation of the service version. Error: The installation '%1' does not exist")
					.arg(QString::fromUtf8(installationId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	QList<sdl::V1_0::agentino::CServiceVersionInstallation> installations;
	for (const IServiceVersionInstallationTracker::ServiceInstallation& service : std::as_const(installation.services)){
		sdl::V1_0::agentino::CServiceVersionInstallation item;
		item.agentId = service.agentId;
		item.agentName = service.agentName;
		item.serviceId = service.serviceId;
		item.serviceName = service.serviceName;
		item.started = true;
		item.state = GetInstallationStateName(service.state);
		item.cancelling = service.cancelling;
		item.stage = service.stage;
		// Always set: -1 tells the web client the stage has no progress (an absent Int is 0 there).
		item.progress = service.progress;
		item.message = service.message;

		installations << item;
	}

	QList<sdl::V1_0::agentino::CServiceVersionInstallationLogEntry> logEntries;
	for (const IServiceVersionInstallationTracker::LogEntry& entry : std::as_const(installation.log)){
		sdl::V1_0::agentino::CServiceVersionInstallationLogEntry item;
		item.timestamp = entry.time.toUTC().toString(Qt::ISODateWithMs);
		item.agentId = entry.agentId;
		item.agentName = entry.agentName;
		item.serviceId = entry.serviceId;
		item.serviceName = entry.serviceName;
		item.eventType = GetLogEventTypeName(entry.type);
		item.stage = entry.stage;
		item.message = entry.message;

		logEntries << item;
	}

	payload.installationId = installation.installationId;
	payload.version = installation.version;
	payload.installations.Emplace();
	payload.installations->FromList(installations);
	payload.logEntries.Emplace();
	payload.logEntries->FromList(logEntries);

	return payload;
}


sdl::V1_0::agentino::CServiceVersionInstallationList CServiceUpdateControllerComp::OnServiceVersionInstallationsList(
			const sdl::V1_0::agentino::CServiceVersionInstallationsListGqlRequest& serviceVersionInstallationsListRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionInstallationList payload;

	if (!m_installationTrackerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the installations of the service versions. Error: Component reference 'InstallationTracker' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::ServiceVersionInstallationsListRequestArguments arguments = serviceVersionInstallationsListRequest.GetRequestedArguments();

	QByteArray serviceTypeId;
	QString operatingSystem;
	if (arguments.input.has_value()){
		if (arguments.input->serviceTypeId.has_value()){
			serviceTypeId = *arguments.input->serviceTypeId;
		}
		if (arguments.input->operatingSystem.has_value()){
			operatingSystem = arguments.input->operatingSystem->trimmed();
		}
	}

	QList<sdl::V1_0::agentino::CServiceVersionInstallationSummary> items;

	if (!serviceTypeId.isEmpty()){
		const QList<IServiceVersionInstallationTracker::Installation> installations = m_installationTrackerCompPtr->GetInstallations(serviceTypeId, operatingSystem);
		for (const IServiceVersionInstallationTracker::Installation& installation : installations){
			int runningCount = 0;
			int succeededCount = 0;
			int failedCount = 0;
			int cancelledCount = 0;
			for (const IServiceVersionInstallationTracker::ServiceInstallation& service : installation.services){
				switch (service.state){
				case IServiceVersionInstallationTracker::IS_RUNNING:
					runningCount++;
					break;

				case IServiceVersionInstallationTracker::IS_SUCCEEDED:
					succeededCount++;
					break;

				case IServiceVersionInstallationTracker::IS_FAILED:
					failedCount++;
					break;

				case IServiceVersionInstallationTracker::IS_CANCELLED:
					cancelledCount++;
					break;
				}
			}

			sdl::V1_0::agentino::CServiceVersionInstallationSummary item;
			item.installationId = installation.installationId;
			item.version = installation.version;
			item.operatingSystem = installation.operatingSystem;
			item.automatic = installation.automatic;
			item.userName = installation.userName;
			item.startTime = installation.startTime.toUTC().toString(Qt::ISODateWithMs);
			item.serviceCount = int(installation.services.count());
			item.runningCount = runningCount;
			item.succeededCount = succeededCount;
			item.failedCount = failedCount;
			item.cancelledCount = cancelledCount;

			items << item;
		}
	}

	payload.items.Emplace();
	payload.items->FromList(items);

	return payload;
}


sdl::V1_0::agentino::CCancelServiceVersionInstallationPayload CServiceUpdateControllerComp::OnCancelServiceVersionInstallation(
			const sdl::V1_0::agentino::CCancelServiceVersionInstallationGqlRequest& cancelServiceVersionInstallationRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CCancelServiceVersionInstallationPayload payload;
	payload.requested = false;

	if (!m_installationTrackerCompPtr.IsValid() || !m_asyncApiClientCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to cancel the installation of the service version. Error: Component references 'InstallationTracker' or 'AsyncApiClient' were not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::CancelServiceVersionInstallationRequestArguments arguments = cancelServiceVersionInstallationRequest.GetRequestedArguments();

	QByteArray installationId;
	QByteArray agentId;
	if (arguments.input.has_value()){
		if (arguments.input->installationId.has_value()){
			installationId = *arguments.input->installationId;
		}
		if (arguments.input->agentId.has_value()){
			agentId = *arguments.input->agentId;
		}
	}

	if (installationId.isEmpty() || agentId.isEmpty()){
		errorMessage = QStringLiteral("Unable to cancel the installation of the service version. Error: The installation or the agent is not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	// The services the agent may still cancel are marked as being cancelled until it answers.
	QList<QByteArray> serviceIds;
	QString cancelError;
	if (!m_installationTrackerCompPtr->RequestServiceInstallationCancel(installationId, agentId, serviceIds, cancelError)){
		// Not an error of the server: the installation has ended or gone too far meanwhile, the page says why.
		payload.message = cancelError;

		SendWarningMessage(
					0,
					QStringLiteral("The installation '%1' on the agent '%2' is not cancelled: %3")
								.arg(QString::fromUtf8(installationId), QString::fromUtf8(agentId), cancelError),
					"CServiceUpdateControllerComp");

		return payload;
	}

	for (const QByteArray& serviceId : std::as_const(serviceIds)){
		SendCancelServiceVersionUpdateRequest(agentId, serviceId, installationId);
	}

	SendInfoMessage(
				0,
				QStringLiteral("Cancellation of the installation '%1' requested on the agent '%2'").arg(QString::fromUtf8(installationId), QString::fromUtf8(agentId)),
				"CServiceUpdateControllerComp");

	payload.requested = true;

	return payload;
}


sdl::V1_0::agentino::CServiceVersionManifest CServiceUpdateControllerComp::OnGetServiceVersionManifest(
			const sdl::V1_0::agentino::CGetServiceVersionManifestGqlRequest& getServiceVersionManifestRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionManifest payload;

	if (!m_serviceVersionCollectionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the information of the service version. Error: Component reference 'ServiceVersionCollection' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::GetServiceVersionManifestRequestArguments arguments = getServiceVersionManifestRequest.GetRequestedArguments();

	QByteArray versionId;
	if (arguments.input.has_value() && arguments.input->versionId.has_value()){
		versionId = *arguments.input->versionId;
	}

	imtbase::IObjectCollection::DataPtr versionDataPtr;
	const agentinodata::IServiceVersionInfo* versionInfoPtr = nullptr;
	if (!versionId.isEmpty() && m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
		versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
	}

	if (versionInfoPtr == nullptr){
		errorMessage = QStringLiteral("Unable to get the information of the service version. Error: The version '%1' does not exist").arg(QString::fromUtf8(versionId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	payload.versionId = versionId;

	QStringList warnings;

	// The archives of the folder of the version, in the order of their names: the first one with the file counts. A folder
	// on the disk of this server is read here; the file of an archive of the version repository is extracted by the
	// repository and only it is downloaded (the download link of the archive with archiveType and archiveEntry).
	const QString folderPath = GetCleanPath(versionInfoPtr->GetPath());

	QByteArray data;
	QString archiveName;
	QString fileName;

	if (folderPath.isEmpty()){
		warnings << QStringLiteral("The folder of the version is not set");
	}
	else if (IsServerFolder(folderPath)){
		ReadServerVersionInfo(folderPath, data, archiveName, fileName, warnings);
	}
	else{
		ReadRepositoryVersionInfo(folderPath, data, archiveName, fileName, warnings);
	}

	CVersionInfoFile manifest;
	if (!archiveName.isEmpty()){
		manifest.Parse(data);
	}

	payload.archiveName = archiveName;
	payload.fileName = fileName;

	if (!archiveName.isEmpty()){
		payload.version = manifest.GetVersion();
		payload.releaseDate = manifest.GetReleaseDate();
		payload.dataCompatible = manifest.GetDataCompatible();
		payload.lastCompatibleVersion = manifest.GetLastCompatibleVersion();

		const auto toReferences = [](const QList<CVersionInfoFile::ServiceReference>& references){
			QList<sdl::V1_0::agentino::CServiceVersionReference> retVal;
			for (const CVersionInfoFile::ServiceReference& reference : references){
				sdl::V1_0::agentino::CServiceVersionReference item;
				item.service = reference.service;
				item.version = reference.version;

				retVal << item;
			}

			return retVal;
		};

		payload.dependencies.Emplace();
		payload.dependencies->FromList(toReferences(manifest.GetDependencies()));
		payload.dependents.Emplace();
		payload.dependents->FromList(toReferences(manifest.GetDependents()));
		payload.changes.Emplace();
		payload.changes->FromList(manifest.GetChanges());

		warnings << manifest.GetWarnings();
	}

	payload.warnings.Emplace();
	payload.warnings->FromList(warnings);

	return payload;
}


sdl::V1_0::agentino::CServiceVersionInstallationReportResponse CServiceUpdateControllerComp::OnReportServiceVersionInstallation(
			const sdl::V1_0::agentino::CReportServiceVersionInstallationGqlRequest& reportServiceVersionInstallationRequest,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionInstallationReportResponse response;
	response.accepted = false;

	if (!m_installationTrackerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to accept the result of the installation. Error: Component reference 'InstallationTracker' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	// The result is reported by the agent the service belongs to.
	const QByteArray agentId = GetRequestAgentId(gqlRequest);
	if (agentId.isEmpty()){
		errorMessage = QStringLiteral("Unable to accept the result of the installation. Error: The request is not sent by an agent (header 'clientid')");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	if (m_enrollmentControllerCompPtr.IsValid() && m_enrollmentControllerCompPtr->Get(agentId).status != EnrollmentStatus::Approved){
		errorMessage = QStringLiteral("Unable to accept the result of the installation. Error: The agent '%1' is not approved").arg(QString::fromUtf8(agentId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	const sdl::V1_0::agentino::ReportServiceVersionInstallationRequestArguments arguments = reportServiceVersionInstallationRequest.GetRequestedArguments();

	QByteArray installationId;
	QByteArray serviceId;
	bool succeeded = false;
	QString message;
	if (arguments.input.has_value()){
		if (arguments.input->installationId.has_value()){
			installationId = *arguments.input->installationId;
		}
		if (arguments.input->serviceId.has_value()){
			serviceId = *arguments.input->serviceId;
		}
		if (arguments.input->succeeded.has_value()){
			succeeded = *arguments.input->succeeded;
		}
		if (arguments.input->message.has_value()){
			message = *arguments.input->message;
		}
	}

	if (!m_installationTrackerCompPtr->FinishServiceInstallation(installationId, agentId, serviceId, succeeded, message)){
		errorMessage = QStringLiteral("Unable to accept the result of the installation. Error: The installation '%1' has no service '%2' of the agent '%3'")
					.arg(QString::fromUtf8(installationId), QString::fromUtf8(serviceId), QString::fromUtf8(agentId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	if (succeeded){
		SendInfoMessage(
					0,
					QStringLiteral("The agent '%1' has installed the version on the service '%2'").arg(QString::fromUtf8(agentId), QString::fromUtf8(serviceId)),
					"CServiceUpdateControllerComp");
	}
	else{
		SendWarningMessage(
					0,
					QStringLiteral("The agent '%1' has not installed the version on the service '%2'. Error: %3")
								.arg(QString::fromUtf8(agentId), QString::fromUtf8(serviceId), message),
					"CServiceUpdateControllerComp");
	}

	response.accepted = true;

	return response;
}


sdl::V1_0::agentino::CServiceVersionInstallationReportResponse CServiceUpdateControllerComp::OnReportServiceVersionInstallationStage(
			const sdl::V1_0::agentino::CReportServiceVersionInstallationStageGqlRequest& reportServiceVersionInstallationStageRequest,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionInstallationReportResponse response;
	response.accepted = false;

	if (!m_installationTrackerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to accept the stage of the installation. Error: Component reference 'InstallationTracker' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	// The stage is reported by the agent the service belongs to.
	const QByteArray agentId = GetRequestAgentId(gqlRequest);
	if (agentId.isEmpty()){
		errorMessage = QStringLiteral("Unable to accept the stage of the installation. Error: The request is not sent by an agent (header 'clientid')");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	if (m_enrollmentControllerCompPtr.IsValid() && m_enrollmentControllerCompPtr->Get(agentId).status != EnrollmentStatus::Approved){
		errorMessage = QStringLiteral("Unable to accept the stage of the installation. Error: The agent '%1' is not approved").arg(QString::fromUtf8(agentId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	const sdl::V1_0::agentino::ReportServiceVersionInstallationStageRequestArguments arguments = reportServiceVersionInstallationStageRequest.GetRequestedArguments();

	QByteArray installationId;
	QByteArray serviceId;
	QString stage;
	// Not reported: the stage has no progress, or the agent does not report it
	int progress = -1;
	if (arguments.input.has_value()){
		if (arguments.input->installationId.has_value()){
			installationId = *arguments.input->installationId;
		}
		if (arguments.input->serviceId.has_value()){
			serviceId = *arguments.input->serviceId;
		}
		if (arguments.input->stage.has_value()){
			stage = *arguments.input->stage;
		}
		if (arguments.input->progress.has_value()){
			progress = qBound(0, int(*arguments.input->progress), 100);
		}
	}

	// The stages the web client knows (ServiceVersionInstallation.stage of Updates.sdl).
	static const QStringList stages = {
		QStringLiteral("Download"), QStringLiteral("Unpack"), QStringLiteral("Stop"), QStringLiteral("Copy"), QStringLiteral("Start")
	};
	if (!stages.contains(stage)){
		errorMessage = QStringLiteral("Unable to accept the stage of the installation. Error: Unknown stage '%1'").arg(stage);
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	if (!m_installationTrackerCompPtr->SetServiceInstallationStage(installationId, agentId, serviceId, stage, progress)){
		errorMessage = QStringLiteral("Unable to accept the stage of the installation. Error: The installation '%1' has no service '%2' of the agent '%3'")
					.arg(QString::fromUtf8(installationId), QString::fromUtf8(serviceId), QString::fromUtf8(agentId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return response;
	}

	response.accepted = true;

	return response;
}


// public static methods

QString CServiceUpdateControllerComp::GetOperatingSystemFamily(const QString& operatingSystem)
{
	if (operatingSystem.trimmed().isEmpty()){
		return QString();
	}

	if (operatingSystem.contains(QStringLiteral("windows"), Qt::CaseInsensitive)){
		return s_windowsFamily;
	}

	static const QStringList macOsKeys = {
		QStringLiteral("macos"), QStringLiteral("mac os"), QStringLiteral("os x"), QStringLiteral("osx")
	};
	for (const QString& key : macOsKeys){
		if (operatingSystem.contains(key, Qt::CaseInsensitive)){
			return s_macOsFamily;
		}
	}

	// QSysInfo::prettyProductName() of a Linux system is PRETTY_NAME of /etc/os-release,
	// which does not always mention "Linux" (e.g. "Ubuntu 24.04 LTS").
	static const QStringList linuxKeys = {
		QStringLiteral("linux"), QStringLiteral("ubuntu"), QStringLiteral("debian"), QStringLiteral("fedora"),
		QStringLiteral("centos"), QStringLiteral("red hat"), QStringLiteral("rhel"), QStringLiteral("suse"),
		QStringLiteral("mint"), QStringLiteral("manjaro"), QStringLiteral("alpine"), QStringLiteral("rocky"),
		QStringLiteral("raspbian"), QStringLiteral("gentoo"), QStringLiteral("kali"), QStringLiteral("elementary"),
		QStringLiteral("pop!_os"), QStringLiteral("zorin"), QStringLiteral("astra")
	};
	for (const QString& key : linuxKeys){
		if (operatingSystem.contains(key, Qt::CaseInsensitive)){
			return s_linuxFamily;
		}
	}

	return s_otherFamily;
}


// reimplemented (imtservergql::CPermissibleGqlRequestHandlerComp)

bool CServiceUpdateControllerComp::CheckPermissions(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const
{
	// The agents report the installations over their connection to the server, which has no login;
	// the handlers accept a report only from an approved agent named by the header "clientid"
	const QByteArray commandId = gqlRequest.GetCommandId();
	if (commandId == sdl::V1_0::agentino::CReportServiceVersionInstallationGqlRequest::GetCommandId()
				|| commandId == sdl::V1_0::agentino::CReportServiceVersionInstallationStageGqlRequest::GetCommandId()){
		return true;
	}

	return BaseClass::CheckPermissions(gqlRequest, errorMessage);
}


// private methods

sdl::V1_0::agentino::CAgentServiceVersionList CServiceUpdateControllerComp::OnAgentServiceVersionsList(
			const sdl::V1_0::agentino::CAgentServiceVersionsListGqlRequest& agentServiceVersionsListRequest,
			const ::imtgql::CGqlRequest& /*gqlRequest*/,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CAgentServiceVersionList payload;

	if (!m_agentCollectionCompPtr.IsValid() || !m_serviceManagerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the versions of the services on the agents. Error: Component references 'AgentCollection' or 'ServiceManager' were not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::AgentServiceVersionsListRequestArguments arguments = agentServiceVersionsListRequest.GetRequestedArguments();

	QString serviceTypeId;
	if (arguments.input.has_value() && arguments.input->serviceTypeId.has_value()){
		serviceTypeId = QString::fromUtf8(*arguments.input->serviceTypeId);
	}

	QList<sdl::V1_0::agentino::CAgentServiceVersion> items;

	if (!serviceTypeId.isEmpty()){
		const imtbase::ICollectionInfo::Ids agentIds = m_agentCollectionCompPtr->GetElementIds();
		for (const QByteArray& agentId : agentIds){
			const QList<AgentService> services = GetAgentServicesOfType(agentId, serviceTypeId);
			for (const AgentService& service : services){
				sdl::V1_0::agentino::CAgentServiceVersion item;
				item.agentId = agentId;
				item.serviceId = service.id;
				item.serviceName = service.name;
				item.version = service.version;

				items << item;
			}
		}
	}

	payload.items.Emplace();
	payload.items->FromList(items);

	return payload;
}


sdl::V1_0::agentino::CServiceVersionApproval CServiceUpdateControllerComp::OnSetServiceVersionApproved(
			const sdl::V1_0::agentino::CSetServiceVersionApprovedGqlRequest& setServiceVersionApprovedRequest,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CServiceVersionApproval payload;

	if (!m_serviceVersionCollectionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to approve the service version. Error: Component reference 'ServiceVersionCollection' was not set");
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::SetServiceVersionApprovedRequestArguments arguments = setServiceVersionApprovedRequest.GetRequestedArguments();

	QByteArray versionId;
	bool approved = false;
	if (arguments.input.has_value()){
		if (arguments.input->versionId.has_value()){
			versionId = *arguments.input->versionId;
		}
		if (arguments.input->approved.has_value()){
			approved = *arguments.input->approved;
		}
	}

	imtbase::IObjectCollection::DataPtr versionDataPtr;
	const agentinodata::IServiceVersionInfo* versionInfoPtr = nullptr;
	if (!versionId.isEmpty() && m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
		versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
	}

	if (versionInfoPtr == nullptr){
		errorMessage = QStringLiteral("Unable to approve the service version. Error: The version '%1' does not exist").arg(QString::fromUtf8(versionId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return payload;
	}

	const QString version = versionInfoPtr->GetVersion();
	const QString serviceType = QString::fromUtf8(versionInfoPtr->GetServiceTypeId());
	const QString operatingSystem = versionInfoPtr->GetOperatingSystem();

	if (versionInfoPtr->IsApproved() != approved){
		agentinodata::CServiceVersionInfo newVersionInfo;
		newVersionInfo.CopyFrom(*versionInfoPtr);
		newVersionInfo.SetApproved(approved);

		if (!m_serviceVersionCollectionCompPtr->SetObjectData(versionId, newVersionInfo)){
			errorMessage = QStringLiteral("Unable to approve the version '%1' of the service '%2'. Error: The version could not be saved")
						.arg(version, serviceType);
			SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

			ReportVersionApprovalAudit(gqlRequest, versionId, *versionInfoPtr, approved, false);

			return payload;
		}

		ReportVersionApprovalAudit(gqlRequest, versionId, *versionInfoPtr, approved, true);

		const QString userName = GetRequestUserName(gqlRequest);

		SendInfoMessage(
					0,
					QStringLiteral("The version '%1' of the service '%2' (%3) is %4%5")
								.arg(version,
									 serviceType,
									 operatingSystem,
									 approved ? QStringLiteral("approved") : QStringLiteral("rejected"),
									 userName.isEmpty() ? QString() : QStringLiteral(" by '%1'").arg(userName)),
					"CServiceUpdateControllerComp");
	}

	payload.versionId = versionId;
	payload.version = version;
	payload.approved = approved;

	return payload;
}


bool CServiceUpdateControllerComp::StartInstallation(
			const QByteArray& versionId,
			const QByteArrayList& agentIds,
			const ServiceFilter* serviceFilterPtr,
			bool automatic,
			const QString& userName,
			sdl::V1_0::agentino::CInstallServiceVersionPayload& payload,
			QString& errorMessage) const
{
	imtbase::IObjectCollection::DataPtr versionDataPtr;
	const agentinodata::IServiceVersionInfo* versionInfoPtr = nullptr;
	if (!versionId.isEmpty() && m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
		versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
	}

	if (versionInfoPtr == nullptr){
		errorMessage = QStringLiteral("Unable to install the service version. Error: The version '%1' does not exist").arg(QString::fromUtf8(versionId));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return false;
	}

	const QString serviceTypeId = QString::fromUtf8(versionInfoPtr->GetServiceTypeId());
	const QString operatingSystem = versionInfoPtr->GetOperatingSystem();
	const QString version = versionInfoPtr->GetVersion();
	const QString path = GetCleanPath(versionInfoPtr->GetPath());

	if (path.isEmpty()){
		errorMessage = QStringLiteral("Unable to install the service version '%1'. Error: The folder of the version is not set").arg(version);
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return false;
	}

	// The archives of the folder of the version: on the disk of this server, otherwise in the version repository.
	QStringList archiveFileNames;
	if (IsServerFolder(path)){
		archiveFileNames = GetServerArchiveFileNames(path);
	}
	else{
		QString repositoryError;
		if (!GetRepositoryArchiveFileNames(path, archiveFileNames, repositoryError)){
			errorMessage = QStringLiteral("Unable to install the service version '%1'. Error: %2").arg(version, repositoryError);
			SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

			return false;
		}
	}

	// The agents download the archives of the version over HTTP: from this server, which redirects them to the
	// version repository for a version of the repository (see ResolveFile).
	const QStringList archiveUrls = GetArchiveUrls(versionId, archiveFileNames);
	if (archiveUrls.isEmpty()){
		errorMessage = QStringLiteral("Unable to install the service version '%1'. Error: The folder '%2' of the version has no archive (*.zip)")
					.arg(version, CServiceVersionPaths::GetDisplayPath(path));
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return false;
	}

	if (agentIds.isEmpty()){
		errorMessage = QStringLiteral("Unable to install the service version '%1'. Error: No agent was chosen").arg(version);
		SendErrorMessage(0, errorMessage, "CServiceUpdateControllerComp");

		return false;
	}

	const imtbase::ICollectionInfo::Ids existingAgentIds = m_agentCollectionCompPtr->GetElementIds();

	QList<sdl::V1_0::agentino::CServiceVersionInstallation> installations;
	// The installations to start: indexes in installations
	QList<int> targetIndexes;

	for (const QByteArray& agentId : agentIds){
		sdl::V1_0::agentino::CServiceVersionInstallation agentInstallation;
		agentInstallation.agentId = agentId;
		agentInstallation.started = false;

		if (!existingAgentIds.contains(agentId)){
			agentInstallation.agentName = QString::fromUtf8(agentId);
			agentInstallation.message = QStringLiteral("The agent does not exist");
			installations << agentInstallation;

			continue;
		}

		const QString agentName = m_agentCollectionCompPtr->GetElementInfo(agentId, imtbase::ICollectionInfo::EIT_NAME).toString();
		agentInstallation.agentName = agentName.isEmpty() ? QString::fromUtf8(agentId) : agentName;

		if (m_enrollmentControllerCompPtr.IsValid() && m_enrollmentControllerCompPtr->Get(agentId).status != EnrollmentStatus::Approved){
			agentInstallation.message = QStringLiteral("The agent is not approved");
			installations << agentInstallation;

			continue;
		}

		// A version is built for one operating system family: it is installed on the agents of that family only.
		const QString agentOperatingSystem = GetAgentOperatingSystemFamily(agentId);
		if (!operatingSystem.isEmpty() && agentOperatingSystem != operatingSystem){
			agentInstallation.message = agentOperatingSystem.isEmpty()
						? QStringLiteral("The version is built for %1, the agent did not report its operating system").arg(operatingSystem)
						: QStringLiteral("The version is built for %1, the agent runs on %2").arg(operatingSystem, agentOperatingSystem);
			installations << agentInstallation;

			continue;
		}

		const QList<AgentService> services = GetAgentServicesOfType(agentId, serviceTypeId);
		if (services.isEmpty()){
			agentInstallation.message = QStringLiteral("The agent has no service '%1'").arg(serviceTypeId);
			installations << agentInstallation;

			continue;
		}

		// Every service of the type on the agent is updated (only the chosen ones if they are given).
		for (const AgentService& service : services){
			if (serviceFilterPtr != nullptr && !serviceFilterPtr->value(agentId).contains(service.id)){
				continue;
			}

			sdl::V1_0::agentino::CServiceVersionInstallation installation = agentInstallation;
			installation.serviceId = service.id;
			installation.serviceName = service.name;

			// Another installation is running on the service: they would replace the same files.
			if (m_installationTrackerCompPtr.IsValid() && m_installationTrackerCompPtr->IsServiceUpdating(agentId, service.id)){
				installation.message = QStringLiteral("The service '%1' is being updated already").arg(service.name);
				installations << installation;

				continue;
			}

			targetIndexes << installations.count();
			installations << installation;
		}
	}

	// The installation is tracked: the agents report its result with its ID, the web client asks for its state.
	QByteArray installationId;
	if (!targetIndexes.isEmpty() && m_installationTrackerCompPtr.IsValid()){
		IServiceVersionInstallationTracker::Installation trackedInstallation;
		trackedInstallation.version = version;
		trackedInstallation.serviceTypeId = versionInfoPtr->GetServiceTypeId();
		trackedInstallation.operatingSystem = operatingSystem;
		trackedInstallation.automatic = automatic;
		trackedInstallation.userName = userName;

		for (int index : std::as_const(targetIndexes)){
			const sdl::V1_0::agentino::CServiceVersionInstallation& installation = installations[index];

			IServiceVersionInstallationTracker::ServiceInstallation trackedService;
			trackedService.agentId = *installation.agentId;
			trackedService.agentName = *installation.agentName;
			trackedService.serviceId = *installation.serviceId;
			trackedService.serviceName = *installation.serviceName;

			trackedInstallation.services << trackedService;
		}

		installationId = m_installationTrackerCompPtr->CreateInstallation(trackedInstallation);
	}

	for (int index : std::as_const(targetIndexes)){
		sdl::V1_0::agentino::CServiceVersionInstallation& installation = installations[index];
		const QByteArray agentId = *installation.agentId;
		const QByteArray serviceId = *installation.serviceId;
		const QString agentName = *installation.agentName;
		const QString serviceName = *installation.serviceName;

		QString sendError;
		if (SendUpdateServiceVersionRequest(agentId, serviceId, version, archiveUrls, installationId, sendError)){
			installation.started = true;
			installation.state = GetInstallationStateName(IServiceVersionInstallationTracker::IS_RUNNING);

			SendInfoMessage(
						0,
						QStringLiteral("Installation of the version '%1' of the service '%2' started on the agent '%3', archives: %4")
									.arg(version, serviceName, agentName, archiveUrls.join(QStringLiteral(", "))),
						"CServiceUpdateControllerComp");
		}
		else{
			installation.message = sendError;

			if (!installationId.isEmpty()){
				m_installationTrackerCompPtr->FinishServiceInstallation(installationId, agentId, serviceId, false, sendError);
			}

			SendErrorMessage(
						0,
						QStringLiteral("Unable to install the version '%1' of the service '%2' on the agent '%3'. Error: %4")
									.arg(version, serviceName, agentName, sendError),
						"CServiceUpdateControllerComp");
		}
	}

	payload.installationId = installationId;
	payload.version = version;
	payload.path = CServiceVersionPaths::GetDisplayPath(path);
	payload.urls.Emplace();
	payload.urls->FromList(archiveUrls);
	payload.installations.Emplace();
	payload.installations->FromList(installations);

	return true;
}


QString CServiceUpdateControllerComp::GetAgentOperatingSystemFamily(const QByteArray& agentId) const
{
	// The agent reports its OS with every announce; the enrollment store keeps the latest value.
	if (!m_enrollmentControllerCompPtr.IsValid()){
		return QString();
	}

	return GetOperatingSystemFamily(m_enrollmentControllerCompPtr->Get(agentId).os);
}


QStringList CServiceUpdateControllerComp::GetOperatingSystemFamilies(bool& hasUnknown) const
{
	hasUnknown = false;

	QSet<QString> families;

	const imtbase::ICollectionInfo::Ids agentIds = m_agentCollectionCompPtr->GetElementIds();
	for (const imtbase::ICollectionInfo::Id& agentId : agentIds){
		const QString family = GetAgentOperatingSystemFamily(agentId);
		if (family.isEmpty()){
			hasUnknown = true;
		}
		else{
			families.insert(family);
		}
	}

	QStringList retVal;
	for (const QString& family : {s_windowsFamily, s_linuxFamily, s_macOsFamily, s_otherFamily}){
		if (families.contains(family)){
			retVal << family;
		}
	}

	return retVal;
}


QMap<QString, CServiceUpdateControllerComp::ServiceTypeSummary> CServiceUpdateControllerComp::GetServiceTypeSummaries(
			const QString* operatingSystemFamilyPtr) const
{
	QMap<QString, ServiceTypeSummary> retVal;

	// The latest versions by the family of the agents (an empty family: of all the families), read once per family
	QMap<QString, QMap<QString, QString>> latestVersionsByFamily;

	const imtbase::ICollectionInfo::Ids agentIds = m_agentCollectionCompPtr->GetElementIds();
	for (const imtbase::ICollectionInfo::Id& agentId : agentIds){
		const QString agentFamily = GetAgentOperatingSystemFamily(agentId);
		if (operatingSystemFamilyPtr != nullptr && agentFamily != *operatingSystemFamilyPtr){
			continue;
		}

		imtbase::IObjectCollection* serviceCollectionPtr = m_serviceManagerCompPtr->GetServiceCollection(agentId);
		if (serviceCollectionPtr == nullptr){
			continue;
		}

		if (!latestVersionsByFamily.contains(agentFamily)){
			latestVersionsByFamily.insert(agentFamily, GetLatestVersions(&agentFamily));
		}

		const QMap<QString, QString>& latestVersions = latestVersionsByFamily[agentFamily];

		QSet<QString> agentServiceTypes;

		const imtbase::ICollectionInfo::Ids serviceIds = serviceCollectionPtr->GetElementIds();
		for (const imtbase::ICollectionInfo::Id& serviceId : serviceIds){
			imtbase::IObjectCollection::DataPtr serviceDataPtr;
			if (!serviceCollectionPtr->GetObjectData(serviceId, serviceDataPtr)){
				continue;
			}

			const agentinodata::IServiceInfo* serviceInfoPtr = dynamic_cast<const agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
			if (serviceInfoPtr == nullptr){
				continue;
			}

			QString serviceType = serviceInfoPtr->GetServiceTypeId();
			if (serviceType.isEmpty()){
				serviceType = serviceInfoPtr->GetServiceName();
			}

			if (serviceType.isEmpty()){
				continue;
			}

			agentServiceTypes.insert(serviceType);

			ServiceTypeSummary& summary = retVal[serviceType];
			summary.serviceCount++;

			const QString latestVersion = latestVersions.value(serviceType);
			const QString serviceVersion = serviceInfoPtr->GetServiceVersion().trimmed();
			if (latestVersion.isEmpty() || serviceVersion.isEmpty()){
				continue;
			}

			const int comparison = CServiceVersionCollectionControllerComp::CompareVersions(serviceVersion, latestVersion);
			if (comparison == 0){
				summary.latestCount++;
			}
			else if (comparison < 0){
				summary.outdatedCount++;
			}
		}

		for (const QString& serviceType : agentServiceTypes){
			retVal[serviceType].agentCount++;
		}
	}

	return retVal;
}


QString CServiceUpdateControllerComp::GetServiceTypeStatus(const ServiceTypeSummary& summary)
{
	if (summary.outdatedCount > 0){
		return QStringLiteral("Outdated");
	}

	if (summary.serviceCount > 0 && summary.latestCount == summary.serviceCount){
		return QStringLiteral("Latest");
	}

	return QString();
}


QMap<QString, QString> CServiceUpdateControllerComp::GetLatestVersions(const QString* operatingSystemFamilyPtr) const
{
	QMap<QString, QString> retVal;

	if (!m_serviceVersionCollectionCompPtr.IsValid()){
		return retVal;
	}

	// "Unknown" (an empty family): the agents did not report their operating system, the versions of all
	// the families are taken.
	const bool isFamilyFiltered = (operatingSystemFamilyPtr != nullptr) && !operatingSystemFamilyPtr->isEmpty();

	const imtbase::ICollectionInfo::Ids versionIds = m_serviceVersionCollectionCompPtr->GetElementIds();
	for (const imtbase::ICollectionInfo::Id& versionId : versionIds){
		imtbase::IObjectCollection::DataPtr versionDataPtr;
		if (!m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
			continue;
		}

		const agentinodata::IServiceVersionInfo* versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
		if (versionInfoPtr == nullptr){
			continue;
		}

		if (isFamilyFiltered && versionInfoPtr->GetOperatingSystem().compare(*operatingSystemFamilyPtr, Qt::CaseInsensitive) != 0){
			continue;
		}

		const QString serviceTypeId = QString::fromUtf8(versionInfoPtr->GetServiceTypeId());
		const QString version = versionInfoPtr->GetVersion().trimmed();
		if (serviceTypeId.isEmpty() || version.isEmpty()){
			continue;
		}

		QMap<QString, QString>::iterator latestIter = retVal.find(serviceTypeId);
		if (latestIter == retVal.end()){
			retVal.insert(serviceTypeId, version);
		}
		else if (CServiceVersionCollectionControllerComp::CompareVersions(version, latestIter.value()) > 0){
			latestIter.value() = version;
		}
	}

	return retVal;
}


QList<CServiceUpdateControllerComp::AgentService> CServiceUpdateControllerComp::GetAgentServicesOfType(
			const QByteArray& agentId,
			const QString& serviceTypeId) const
{
	QList<AgentService> retVal;

	if (serviceTypeId.isEmpty() || !m_serviceManagerCompPtr.IsValid()){
		return retVal;
	}

	imtbase::IObjectCollection* serviceCollectionPtr = m_serviceManagerCompPtr->GetServiceCollection(agentId);
	if (serviceCollectionPtr == nullptr){
		return retVal;
	}

	const imtbase::ICollectionInfo::Ids serviceIds = serviceCollectionPtr->GetElementIds();
	for (const imtbase::ICollectionInfo::Id& serviceId : serviceIds){
		imtbase::IObjectCollection::DataPtr serviceDataPtr;
		if (!serviceCollectionPtr->GetObjectData(serviceId, serviceDataPtr)){
			continue;
		}

		const agentinodata::IServiceInfo* serviceInfoPtr = dynamic_cast<const agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
		if (serviceInfoPtr == nullptr){
			continue;
		}

		// The same matching as on the "Update" page (GetServiceTypeSummaries).
		QString serviceType = serviceInfoPtr->GetServiceTypeId();
		if (serviceType.isEmpty()){
			serviceType = serviceInfoPtr->GetServiceName();
		}

		if (serviceType == serviceTypeId){
			AgentService service;
			service.id = serviceId;
			service.name = serviceInfoPtr->GetServiceName().isEmpty() ? QString::fromUtf8(serviceId) : serviceInfoPtr->GetServiceName();
			service.version = serviceInfoPtr->GetServiceVersion().trimmed();

			retVal << service;
		}
	}

	return retVal;
}


QByteArray CServiceUpdateControllerComp::GetLatestApprovedVersionId(const QByteArray& serviceTypeId, const QString& operatingSystem, QString& version) const
{
	QByteArray retVal;
	version.clear();

	if (!m_serviceVersionCollectionCompPtr.IsValid() || serviceTypeId.isEmpty() || operatingSystem.isEmpty()){
		return retVal;
	}

	const imtbase::ICollectionInfo::Ids versionIds = m_serviceVersionCollectionCompPtr->GetElementIds();
	for (const imtbase::ICollectionInfo::Id& versionId : versionIds){
		imtbase::IObjectCollection::DataPtr versionDataPtr;
		if (!m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
			continue;
		}

		const agentinodata::IServiceVersionInfo* versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
		if (versionInfoPtr == nullptr){
			continue;
		}

		// The same versions as GetLatestVersions takes for the family, the approved ones only.
		if (versionInfoPtr->GetServiceTypeId() != serviceTypeId || versionInfoPtr->GetOperatingSystem().compare(operatingSystem, Qt::CaseInsensitive) != 0){
			continue;
		}

		if (!versionInfoPtr->IsApproved()){
			continue;
		}

		const QString versionText = versionInfoPtr->GetVersion().trimmed();
		if (versionText.isEmpty()){
			continue;
		}

		if (retVal.isEmpty() || CServiceVersionCollectionControllerComp::CompareVersions(versionText, version) > 0){
			retVal = versionId;
			version = versionText;
		}
	}

	return retVal;
}


sdl::V1_0::agentino::CServiceAutoUpdate CServiceUpdateControllerComp::GetServiceAutoUpdate(const QByteArray& serviceTypeId, const QString& operatingSystem) const
{
	sdl::V1_0::agentino::CServiceAutoUpdate payload;
	payload.serviceTypeId = serviceTypeId;
	payload.operatingSystem = operatingSystem;

	agentinodata::IServiceAutoUpdates::AutoUpdate autoUpdate;
	const bool isSet = m_serviceAutoUpdatesCompPtr.IsValid()
				&& m_serviceAutoUpdatesCompPtr->GetAutoUpdate(serviceTypeId, operatingSystem, autoUpdate)
				&& !autoUpdate.agents.isEmpty();
	if (!isSet){
		// The defaults of the dialog: every day at 2:00
		autoUpdate = agentinodata::IServiceAutoUpdates::AutoUpdate();
	}

	// The chosen agents by ID; the earliest of their next updates
	QMap<QByteArray, agentinodata::IServiceAutoUpdates::AgentAutoUpdate> selectedAgents;
	QDateTime nextRunTime;
	for (const agentinodata::IServiceAutoUpdates::AgentAutoUpdate& agent : std::as_const(autoUpdate.agents)){
		selectedAgents.insert(agent.agentId, agent);

		if (agent.nextRunTime.isValid() && (!nextRunTime.isValid() || agent.nextRunTime < nextRunTime)){
			nextRunTime = agent.nextRunTime;
		}
	}

	payload.enabled = isSet;
	payload.time = FormatTimeOfDay(autoUpdate.timeMinutes);
	payload.periodDays = autoUpdate.periodDays;
	payload.nextRunTime = nextRunTime.isValid() ? nextRunTime.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();

	// The approved agents of the family having a service of the type (those the version can be installed on), and the
	// chosen agents that still exist (e.g. not approved any more): the user can remove them.
	QList<sdl::V1_0::agentino::CServiceAutoUpdateAgent> agents;

	if (m_agentCollectionCompPtr.IsValid()){
		const QString serviceType = QString::fromUtf8(serviceTypeId);

		const imtbase::ICollectionInfo::Ids agentIds = m_agentCollectionCompPtr->GetElementIds();
		for (const imtbase::ICollectionInfo::Id& agentId : agentIds){
			QMap<QByteArray, agentinodata::IServiceAutoUpdates::AgentAutoUpdate>::ConstIterator selectedIter = selectedAgents.constFind(agentId);
			const bool selected = selectedIter != selectedAgents.constEnd();
			if (!selected){
				if (m_enrollmentControllerCompPtr.IsValid() && m_enrollmentControllerCompPtr->Get(agentId).status != EnrollmentStatus::Approved){
					continue;
				}

				if (GetAgentOperatingSystemFamily(agentId) != operatingSystem || GetAgentServicesOfType(agentId, serviceType).isEmpty()){
					continue;
				}
			}

			const QString agentName = m_agentCollectionCompPtr->GetElementInfo(agentId, imtbase::ICollectionInfo::EIT_NAME).toString();

			sdl::V1_0::agentino::CServiceAutoUpdateAgent agent;
			agent.id = agentId;
			agent.name = agentName.isEmpty() ? QString::fromUtf8(agentId) : agentName;
			agent.selected = selected;
			// An agent not chosen has the common time and period of the service type.
			agent.time = FormatTimeOfDay(selected ? selectedIter->timeMinutes : autoUpdate.timeMinutes);
			agent.periodDays = selected ? selectedIter->periodDays : autoUpdate.periodDays;
			agent.nextRunTime = selected && selectedIter->nextRunTime.isValid()
						? selectedIter->nextRunTime.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))
						: QString();

			agents << agent;
		}
	}

	std::sort(agents.begin(), agents.end(), [](const sdl::V1_0::agentino::CServiceAutoUpdateAgent& agent1, const sdl::V1_0::agentino::CServiceAutoUpdateAgent& agent2){
		return QString::localeAwareCompare(*agent1.name, *agent2.name) < 0;
	});

	payload.agents.Emplace();
	payload.agents->FromList(agents);

	return payload;
}


bool CServiceUpdateControllerComp::IsAutoUpdateEnabled(const QString& serviceTypeId, const QString& operatingSystem) const
{
	if (!m_serviceAutoUpdatesCompPtr.IsValid()){
		return false;
	}

	agentinodata::IServiceAutoUpdates::AutoUpdate autoUpdate;

	return m_serviceAutoUpdatesCompPtr->GetAutoUpdate(serviceTypeId.toUtf8(), operatingSystem, autoUpdate) && !autoUpdate.agents.isEmpty();
}


bool CServiceUpdateControllerComp::SendUpdateServiceVersionRequest(
			const QByteArray& agentId,
			const QByteArray& serviceId,
			const QString& version,
			const QStringList& archiveUrls,
			const QByteArray& installationId,
			QString& errorMessage) const
{
	if (!m_asyncApiClientCompPtr.IsValid()){
		errorMessage = QStringLiteral("Component reference 'AsyncApiClient' was not set");

		return false;
	}

	// Machine-to-agent request: the agent is addressed by 'clientid' only, no user token is attached
	// (as for the GetService requests of the service mirror, see CServiceControllerProxyComp).
	imtgql::CGqlRequest gqlRequest(imtgql::IGqlRequest::RT_MUTATION);

	imtgql::CGqlContext* gqlContextPtr = new imtgql::CGqlContext();
	imtgql::IGqlContext::Headers headers;
	headers.insert(QByteArrayLiteral("clientid"), agentId);
	gqlContextPtr->SetHeaders(headers);
	gqlRequest.SetGqlContext(gqlContextPtr);

	sdl::V1_0::agentino::UpdateServiceVersionRequestArguments arguments;
	arguments.input.emplace();
	arguments.input->serviceId = serviceId;
	arguments.input->version = version;
	// The agent downloads the archives by these URLs over HTTP (see ResolveFile).
	arguments.input->urls.Emplace();
	arguments.input->urls->FromList(archiveUrls);
	// The agent reports the result of the update with it (ReportServiceVersionInstallation).
	if (!installationId.isEmpty()){
		arguments.input->installationId = installationId;
	}

	if (!sdl::V1_0::agentino::CUpdateServiceVersionGqlRequest::SetupGqlRequest(gqlRequest, arguments)){
		errorMessage = QStringLiteral("Unable to create the request 'UpdateServiceVersion'");

		return false;
	}

	gqlRequest.AddSimpleField(QByteArrayLiteral("started"));

	const QString agentIdText = QString::fromUtf8(agentId);
	const QString serviceIdText = QString::fromUtf8(serviceId);

	// The installation tracker is a component of the server: it outlives the handlers of this thread.
	IServiceVersionInstallationTracker* trackerPtr = (!installationId.isEmpty() && m_installationTrackerCompPtr.IsValid())
				? m_installationTrackerCompPtr.GetPtr()
				: nullptr;

	// The agent answers at once: the update goes on in the agent, which reports its result to the server
	// (ReportServiceVersionInstallation) and to its log. The continuation runs on the thread of this component.
	CServiceUpdateControllerComp* self = const_cast<CServiceUpdateControllerComp*>(this);
	m_asyncApiClientCompPtr->SendModelRequest<sdl::V1_0::agentino::CUpdateServiceVersionResponse>(gqlRequest)
				.then(self, [self, trackerPtr, installationId, agentId, serviceId, agentIdText, serviceIdText, version](
							const imtclientgql::IAsyncGqlClient::GqlModelResult<sdl::V1_0::agentino::CUpdateServiceVersionResponse>& result){
					const bool started = result && result.model.started.has_value() && *result.model.started;
					if (!started){
						const QString error = result.errorMessage.isEmpty() ? QStringLiteral("The update was refused") : result.errorMessage;

						// The agent will not report: the installation on the service has ended.
						if (trackerPtr != nullptr){
							trackerPtr->FinishServiceInstallation(installationId, agentId, serviceId, false, error);
						}

						self->SendErrorMessage(
									0,
									QStringLiteral("The agent '%1' did not start the installation of the version '%2' of the service '%3'. Error: %4")
												.arg(agentIdText, version, serviceIdText, error),
									"CServiceUpdateControllerComp");
					}
				});

	return true;
}


void CServiceUpdateControllerComp::SendCancelServiceVersionUpdateRequest(
			const QByteArray& agentId,
			const QByteArray& serviceId,
			const QByteArray& installationId) const
{
	// The installation tracker is a component of the server: it outlives the handlers of this thread.
	IServiceVersionInstallationTracker* trackerPtr = m_installationTrackerCompPtr.GetPtr();

	// Machine-to-agent request, as UpdateServiceVersion (SendUpdateServiceVersionRequest).
	imtgql::CGqlRequest gqlRequest(imtgql::IGqlRequest::RT_MUTATION);

	imtgql::CGqlContext* gqlContextPtr = new imtgql::CGqlContext();
	imtgql::IGqlContext::Headers headers;
	headers.insert(QByteArrayLiteral("clientid"), agentId);
	gqlContextPtr->SetHeaders(headers);
	gqlRequest.SetGqlContext(gqlContextPtr);

	sdl::V1_0::agentino::CancelServiceVersionUpdateRequestArguments arguments;
	arguments.input.emplace();
	arguments.input->serviceId = serviceId;
	arguments.input->installationId = installationId;

	if (!sdl::V1_0::agentino::CCancelServiceVersionUpdateGqlRequest::SetupGqlRequest(gqlRequest, arguments)){
		const QString error = QStringLiteral("Unable to create the request 'CancelServiceVersionUpdate'");
		SendErrorMessage(0, error, "CServiceUpdateControllerComp");

		trackerPtr->EndServiceInstallationCancel(installationId, agentId, serviceId, false, error);

		return;
	}

	gqlRequest.AddSimpleField(QByteArrayLiteral("cancelled"));
	gqlRequest.AddSimpleField(QByteArrayLiteral("found"));
	gqlRequest.AddSimpleField(QByteArrayLiteral("message"));

	const QString agentIdText = QString::fromUtf8(agentId);
	const QString serviceIdText = QString::fromUtf8(serviceId);

	// The continuation runs on the thread of this component.
	CServiceUpdateControllerComp* self = const_cast<CServiceUpdateControllerComp*>(this);
	m_asyncApiClientCompPtr->SendModelRequest<sdl::V1_0::agentino::CCancelServiceVersionUpdateResponse>(gqlRequest)
				.then(self, [self, trackerPtr, installationId, agentId, serviceId, agentIdText, serviceIdText](
							const imtclientgql::IAsyncGqlClient::GqlModelResult<sdl::V1_0::agentino::CCancelServiceVersionUpdateResponse>& result){
					if (!result){
						// The agent is not reachable: the update goes on there if it runs.
						const QString error = QStringLiteral("The agent did not answer: %1")
									.arg(result.errorMessage.isEmpty() ? QStringLiteral("unknown error") : result.errorMessage);
						trackerPtr->EndServiceInstallationCancel(installationId, agentId, serviceId, false, error);

						self->SendWarningMessage(
									0,
									QStringLiteral("The installation on the service '%1' of the agent '%2' is not cancelled. Error: %3").arg(serviceIdText, agentIdText, error),
									"CServiceUpdateControllerComp");

						return;
					}

					const bool cancelled = result.model.cancelled.has_value() && *result.model.cancelled;
					const bool found = !result.model.found.has_value() || *result.model.found;
					const QString message = result.model.message.has_value() ? *result.model.message : QString();

					if (cancelled){
						trackerPtr->EndServiceInstallationCancel(installationId, agentId, serviceId, true, QStringLiteral("Cancelled by the user"));
					}
					else if (!found){
						// The agent does not run the update (it has ended, or the agent was restarted): it is not waited for.
						trackerPtr->EndServiceInstallationCancel(installationId, agentId, serviceId, true, QStringLiteral("Cancelled by the user: the agent does not run the update"));
					}
					else{
						trackerPtr->EndServiceInstallationCancel(
									installationId,
									agentId,
									serviceId,
									false,
									message.isEmpty() ? QStringLiteral("The agent refused the cancellation") : message);
					}

					self->SendInfoMessage(
								0,
								QStringLiteral("The agent '%1' answered the cancellation of the installation on the service '%2': %3")
											.arg(agentIdText, serviceIdText, cancelled ? QStringLiteral("cancelled") : (found ? QStringLiteral("refused: ") + message : QStringLiteral("no such update"))),
								"CServiceUpdateControllerComp");
				});
}


QStringList CServiceUpdateControllerComp::GetServerArchiveFileNames(const QString& folderPath)
{
	QStringList retVal;

	// The archives of the folder itself (the subfolders are not given).
	const QFileInfoList entries = QDir(folderPath).entryInfoList(QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDir::Name);
	for (const QFileInfo& entry : entries){
		if (IsArchiveFileName(entry.fileName())){
			retVal << entry.fileName();
		}
	}

	return retVal;
}


bool CServiceUpdateControllerComp::GetRepositoryArchiveFileNames(const QString& folderPath, QStringList& fileNames, QString& errorMessage) const
{
	fileNames.clear();

	if (!m_serviceVersionFileSystemCompPtr.IsValid()){
		errorMessage = QStringLiteral("Component reference 'ServiceVersionFileSystem' was not set");

		return false;
	}

	// The archives of the folder itself, in the order of their names (the subfolders are not given).
	imtfile::IFileSystemStructureProvider::FileSystemQuery query;
	query.path = folderPath;
	query.extensions << QStringLiteral("zip");
	query.sortBy = imtfile::IFileSystemStructureProvider::SortBy::Name;

	imtfile::IFileSystemStructureProvider::FileSystemListing listing;
	if (!m_serviceVersionFileSystemCompPtr->GetEntries(query, listing, errorMessage)){
		return false;
	}

	for (const imtfile::IFileSystemStructureProvider::FileSystemEntry& entry : std::as_const(listing.entries)){
		if (entry.type == imtfile::IFileSystemStructureProvider::FileSystemEntry::Type::File && IsArchiveFileName(entry.name)){
			fileNames << entry.name;
		}
	}

	return true;
}


imthttp::IProtocolEngine::StatusCode CServiceUpdateControllerComp::RedirectToRepositoryFile(
			const QString& folderPath,
			const QString& fileName,
			const QByteArray& versionId,
			const QByteArray& agentId,
			FileDescription& file) const
{
	if (!m_serviceVersionDownloadLinksCompPtr.IsValid()){
		SendErrorMessage(
					0,
					QStringLiteral("Unable to send the archive '%1' of the service version '%2' from the version repository. Error: Component reference 'ServiceVersionDownloadLinks' was not set")
								.arg(fileName, QString::fromUtf8(versionId)),
					"CServiceUpdateControllerComp");

		return imthttp::IProtocolEngine::SC_INTERNAL_ERROR;
	}

	// A link of a file of the folder of the version: the name has no separators (IsArchiveFileName), the repository
	// finds the file by its path. The ticket of the link is valid for a short time: it is asked for when the agent
	// begins the download, not when the installation is started.
	const QString filePath = folderPath.endsWith(QLatin1Char('/')) ? folderPath + fileName : folderPath + QLatin1Char('/') + fileName;

	imtfile::IFileDownloadLinkProvider::DownloadLink link;
	QString error;
	if (!m_serviceVersionDownloadLinksCompPtr->GetDownloadLink(filePath, link, error)){
		SendErrorMessage(
					0,
					QStringLiteral("Unable to send the archive '%1' of the service version '%2' from the version repository to the agent '%3'. Error: %4")
								.arg(fileName, QString::fromUtf8(versionId), QString::fromUtf8(agentId), error),
					"CServiceUpdateControllerComp");

		return imthttp::IProtocolEngine::SC_BAD_GATEWAY;
	}

	// The agent downloads the archive from the storage agent of the repository (the ticket is in the URL). Not the
	// address of the link: it holds the ticket.
	SendInfoMessage(
				0,
				QStringLiteral("The archive '%1' of the service version '%2' is downloaded by the agent '%3' from the version repository")
							.arg(fileName, QString::fromUtf8(versionId), QString::fromUtf8(agentId)),
				"CServiceUpdateControllerComp");

	file.headers.insert(QByteArrayLiteral("Location"), QUrl(link.url).toEncoded());
	file.headers.insert(QByteArrayLiteral("Cache-Control"), QByteArrayLiteral("no-store"));

	return imthttp::IProtocolEngine::SC_TEMPORARY_REDIRECT;
}


void CServiceUpdateControllerComp::ReadServerVersionInfo(
			const QString& folderPath,
			QByteArray& data,
			QString& archiveName,
			QString& fileName,
			QStringList& warnings) const
{
	data.clear();
	archiveName.clear();
	fileName.clear();

	const QStringList archiveFileNames = GetServerArchiveFileNames(folderPath);
	for (const QString& archiveFileName : archiveFileNames){
		const QString archivePath = QDir(folderPath).absoluteFilePath(archiveFileName);

		QString entryName;
		QString readError;
		const CVersionInfoFile::ReadResult result = CVersionInfoFile::ReadFromArchive(archivePath, data, entryName, readError);
		if (result == CVersionInfoFile::RR_ERROR){
			warnings << QStringLiteral("%1: %2").arg(archiveFileName, readError);

			SendWarningMessage(
						0,
						QStringLiteral("Unable to read %1 of the archive '%2'. Error: %3")
									.arg(CVersionInfoFile::GetFileName(), QDir::toNativeSeparators(archivePath), readError),
						"CServiceUpdateControllerComp");

			continue;
		}

		if (result == CVersionInfoFile::RR_FOUND){
			archiveName = archiveFileName;
			fileName = entryName;

			return;
		}
	}

	data.clear();
}


void CServiceUpdateControllerComp::ReadRepositoryVersionInfo(
			const QString& folderPath,
			QByteArray& data,
			QString& archiveName,
			QString& fileName,
			QStringList& warnings) const
{
	data.clear();
	archiveName.clear();
	fileName.clear();

	const QString displayPath = CServiceVersionPaths::GetDisplayPath(folderPath);

	QStringList archiveFileNames;
	QString listError;
	if (!GetRepositoryArchiveFileNames(folderPath, archiveFileNames, listError)){
		warnings << QStringLiteral("The folder '%1' of the version cannot be read: %2").arg(displayPath, listError);

		return;
	}

	if (!m_serviceVersionDownloadLinksCompPtr.IsValid()){
		warnings << QStringLiteral("The archives of the version cannot be read: the download links of the version repository are not configured");

		SendErrorMessage(
					0,
					QStringLiteral("Unable to read %1 of the version '%2'. Error: Component reference 'ServiceVersionDownloadLinks' was not set")
								.arg(CVersionInfoFile::GetFileName(), displayPath),
					"CServiceUpdateControllerComp");

		return;
	}

	// The file at the root of the archive, as the name is given to the repository.
	const QString entryPath = CVersionInfoFile::GetFileName();

	for (const QString& archiveFileName : std::as_const(archiveFileNames)){
		const QString archivePath = folderPath.endsWith(QLatin1Char('/')) ? folderPath + archiveFileName : folderPath + QLatin1Char('/') + archiveFileName;

		// The link of the archive itself: its ticket is valid for a short time, so it is asked for right before the download.
		imtfile::IFileDownloadLinkProvider::DownloadLink link;
		QString linkError;
		if (!m_serviceVersionDownloadLinksCompPtr->GetDownloadLink(archivePath, link, linkError)){
			warnings << QStringLiteral("%1: %2").arg(archiveFileName, linkError);

			SendWarningMessage(
						0,
						QStringLiteral("Unable to get the download link of the archive '%1' of the version repository. Error: %2")
									.arg(archivePath, linkError),
						"CServiceUpdateControllerComp");

			continue;
		}

		QString downloadError;
		const ArchiveEntryResult result = DownloadArchiveEntry(link, entryPath, data, downloadError);
		if (result == AER_ERROR){
			warnings << QStringLiteral("%1: %2").arg(archiveFileName, downloadError);

			SendWarningMessage(
						0,
						QStringLiteral("Unable to read %1 of the archive '%2' of the version repository. Error: %3")
									.arg(CVersionInfoFile::GetFileName(), archivePath, downloadError),
						"CServiceUpdateControllerComp");

			continue;
		}

		if (result == AER_FOUND){
			archiveName = archiveFileName;
			fileName = entryPath;

			return;
		}
	}

	data.clear();
}


CServiceUpdateControllerComp::ArchiveEntryResult CServiceUpdateControllerComp::DownloadArchiveEntry(
			const imtfile::IFileDownloadLinkProvider::DownloadLink& link,
			const QString& entryPath,
			QByteArray& data,
			QString& errorMessage)
{
	data.clear();
	errorMessage.clear();

	QStringList linkUrls;
	if (!link.url.isEmpty()){
		linkUrls << link.url;
	}

	linkUrls << link.alternativeUrls;

	if (linkUrls.isEmpty()){
		errorMessage = QStringLiteral("The download link of the archive has no URL");

		return AER_ERROR;
	}

	for (const QString& linkUrl : std::as_const(linkUrls)){
		const QUrl url = CreateArchiveEntryUrl(linkUrl, entryPath);
		if (!url.isValid()){
			errorMessage = QStringLiteral("The download link of the archive is not a valid URL");

			continue;
		}

		QNetworkRequest request(url);
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

		std::unique_ptr<QNetworkReply> replyPtr(imtcom::CRequestSender::DoSyncGet(request, s_archiveEntryTimeout));
		if (!replyPtr){
			errorMessage = QStringLiteral("The request to the storage of the version repository could not be sent");

			continue;
		}

		const int statusCode = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const QByteArray storageError = replyPtr->rawHeader(s_storageErrorHeader);

		if (statusCode == 200 && replyPtr->error() == QNetworkReply::NoError){
			// The file is a short text: a larger one is not the file of the information of a version.
			const QByteArray content = replyPtr->read(s_maxArchiveEntrySize + 1);
			if (content.size() > s_maxArchiveEntrySize){
				errorMessage = QStringLiteral("The file '%1' in the archive is too large").arg(entryPath);

				return AER_ERROR;
			}

			data = content;

			return AER_FOUND;
		}

		// The archive is there, the file is not: the other URLs give the same archive.
		if (statusCode == 404 && storageError == s_archiveEntryNotFoundError){
			return AER_NOT_FOUND;
		}

		if (statusCode == 0){
			// Not answered (no connection, timeout): another URL of the same archive may answer.
			errorMessage = QStringLiteral("The storage of the version repository does not answer: %1").arg(replyPtr->errorString());

			continue;
		}

		errorMessage = storageError.isEmpty()
					? QStringLiteral("The storage of the version repository answered with the status %1").arg(statusCode)
					: QStringLiteral("The storage of the version repository answered with the status %1 (%2)").arg(statusCode).arg(QString::fromLatin1(storageError));

		// A failure of the storage: another URL may answer. A refusal (4xx) is the same for the other URLs.
		if (statusCode < 500){
			return AER_ERROR;
		}
	}

	return AER_ERROR;
}


QUrl CServiceUpdateControllerComp::CreateArchiveEntryUrl(const QString& linkUrl, const QString& entryPath)
{
	QUrl url(linkUrl, QUrl::StrictMode);
	if (!url.isValid()){
		return QUrl();
	}

	// The query of the link (its ticket) is kept as it is; the path of the file only in percent-encoding (a '+' that is
	// not encoded is refused by the storage).
	QString query = url.query(QUrl::FullyEncoded);
	if (!query.isEmpty()){
		query += QLatin1Char('&');
	}

	query += QStringLiteral("archiveType=zip&archiveEntry=");
	query += QString::fromLatin1(QUrl::toPercentEncoding(entryPath, QByteArrayLiteral("/")));

	url.setQuery(query, QUrl::StrictMode);

	return url;
}


QStringList CServiceUpdateControllerComp::GetArchiveUrls(const QByteArray& versionId, const QStringList& fileNames) const
{
	QStringList retVal;

	// The HTTP address of the server. Without it (or without its host) the agent gets the path of a URL
	// only and resolves it against the address of the server it is connected to.
	QUrl serverUrl;
	if (m_serverConnectionCompPtr.IsValid()){
		if (!m_serverConnectionCompPtr->GetUrl(imtcom::IServerConnectionInterface::PT_HTTP, serverUrl) || serverUrl.host().isEmpty()){
			serverUrl = QUrl();
		}
	}

	const QString commandId = GetFileCommandId();

	for (const QString& fileName : fileNames){
		QUrl url = serverUrl;
		url.setPath(QLatin1Char('/') + commandId + QLatin1Char('/') + QString::fromUtf8(versionId) + QLatin1Char('/') + fileName);
		url.setQuery(QString());
		url.setFragment(QString());

		// Percent-encoded: a name with spaces or other reserved characters stays one path segment.
		retVal << QString::fromLatin1(url.toEncoded());
	}

	return retVal;
}


QString CServiceUpdateControllerComp::GetFileCommandId() const
{
	QString commandId = m_fileCommandIdAttrPtr.IsValid() ? QString::fromUtf8(*m_fileCommandIdAttrPtr).trimmed() : QString();
	while (commandId.startsWith(QLatin1Char('/'))){
		commandId.remove(0, 1);
	}

	while (commandId.endsWith(QLatin1Char('/'))){
		commandId.chop(1);
	}

	return commandId;
}


sdl::V1_0::agentino::CServiceVersionUpdateList CServiceUpdateControllerComp::GetServiceVersionUpdateList(
			const QByteArray& serviceTypeId,
			const QString& operatingSystem) const
{
	QList<sdl::V1_0::agentino::CServiceVersionUpdate> items;

	if (m_serviceVersionUpdatesCompPtr.IsValid()){
		const QList<agentinodata::IServiceVersionUpdates::ServiceUpdate> updates = m_serviceVersionUpdatesCompPtr->GetServiceUpdates();
		for (const agentinodata::IServiceVersionUpdates::ServiceUpdate& update : updates){
			if (!serviceTypeId.isEmpty() && update.serviceTypeId != serviceTypeId){
				continue;
			}

			if (!operatingSystem.isEmpty() && update.operatingSystem != operatingSystem){
				continue;
			}

			sdl::V1_0::agentino::CServiceVersionUpdate item;
			item.serviceTypeId = update.serviceTypeId;
			item.operatingSystem = update.operatingSystem;
			item.newVersions.Emplace();
			item.newVersions->FromList(update.newVersions);

			items << item;
		}
	}

	sdl::V1_0::agentino::CServiceVersionUpdateList payload;
	payload.items.Emplace();
	payload.items->FromList(items);

	return payload;
}


bool CServiceUpdateControllerComp::ReadNotAddedVersions(
			const QByteArray& serviceTypeId,
			const QString& operatingSystem,
			const QString& folderPath,
			QStringList& notAddedVersions,
			QString& error) const
{
	notAddedVersions.clear();
	error.clear();

	if (serviceTypeId.isEmpty() || operatingSystem.isEmpty() || folderPath.isEmpty()){
		return false;
	}

	if (!m_serviceVersionFileSystemCompPtr.IsValid()){
		error = QStringLiteral("Component reference 'ServiceVersionFileSystem' was not set");

		return false;
	}

	// The folders of the versions are read where the versions are chosen and added now: in the version repository
	// or on the disk of this server, as the dialogs of the client browse them. A folder on the disk of this server
	// is not read when the repository is set: the versions in it cannot be added.
	imtfile::IFileSystemStructureProvider::FileSystemQuery query;
	query.path = folderPath;

	imtfile::IFileSystemStructureProvider::FileSystemListing listing;
	if (!m_serviceVersionFileSystemCompPtr->GetEntries(query, listing, error)){
		if (error.isEmpty()){
			error = QStringLiteral("The folder '%1' cannot be read").arg(CServiceVersionPaths::GetDisplayPath(folderPath));
		}

		return false;
	}

	QStringList folderNames;
	for (const imtfile::IFileSystemStructureProvider::FileSystemEntry& entry : listing.entries){
		if (entry.type == imtfile::IFileSystemStructureProvider::FileSystemEntry::Type::Dir){
			folderNames << entry.name;
		}
	}

	folderNames.sort(Qt::CaseInsensitive);

	// The versions already added for the family. AddServiceVersion refuses a version whose name is there,
	// the case ignored: the names are compared the same way.
	QSet<QString> addedVersions;
	if (m_serviceVersionCollectionCompPtr.IsValid()){
		const imtbase::ICollectionInfo::Ids versionIds = m_serviceVersionCollectionCompPtr->GetElementIds();
		for (const imtbase::ICollectionInfo::Id& versionId : versionIds){
			imtbase::IObjectCollection::DataPtr versionDataPtr;
			if (!m_serviceVersionCollectionCompPtr->GetObjectData(versionId, versionDataPtr)){
				continue;
			}

			const agentinodata::IServiceVersionInfo* versionInfoPtr = dynamic_cast<const agentinodata::IServiceVersionInfo*>(versionDataPtr.GetPtr());
			if (versionInfoPtr == nullptr
						|| versionInfoPtr->GetServiceTypeId() != serviceTypeId
						|| versionInfoPtr->GetOperatingSystem().compare(operatingSystem, Qt::CaseInsensitive) != 0){
				continue;
			}

			addedVersions.insert(versionInfoPtr->GetVersion().trimmed().toLower());
		}
	}

	for (const QString& folderName : folderNames){
		if (!addedVersions.contains(folderName.toLower())){
			notAddedVersions << folderName;
		}
	}

	return true;
}


void CServiceUpdateControllerComp::FillServiceVersionFolder(
			sdl::V1_0::agentino::CServiceVersionFolder& payload,
			const QByteArray& serviceTypeId,
			const QString& operatingSystem,
			const QString& folderPath) const
{
	QStringList notAddedVersions;
	QString error;
	const bool isAvailable = ReadNotAddedVersions(serviceTypeId, operatingSystem, folderPath, notAddedVersions, error);

	payload.serviceTypeId = serviceTypeId;
	payload.operatingSystem = operatingSystem;
	payload.path = CServiceVersionPaths::GetDisplayPath(folderPath);
	payload.available = isAvailable;
	payload.error = error;
	payload.notAddedVersions.Emplace();
	payload.notAddedVersions->FromList(notAddedVersions);
}


// private static methods

QByteArray CServiceUpdateControllerComp::GetRequestAgentId(const ::imtgql::CGqlRequest& gqlRequest)
{
	// The agent puts its ID into the header 'clientid' of its requests (the HTTP layer lowercases the names).
	QByteArray agentId = gqlRequest.GetHeader(QByteArrayLiteral("clientid"));
	if (!agentId.isEmpty()){
		return agentId;
	}

	const imtgql::IGqlContext* contextPtr = gqlRequest.GetRequestContext();
	if (contextPtr != nullptr){
		const imtgql::IGqlContext::Headers headers = contextPtr->GetHeaders();
		for (auto iter = headers.constBegin(); iter != headers.constEnd(); ++iter){
			if (QString::fromUtf8(iter.key()).compare(QStringLiteral("clientid"), Qt::CaseInsensitive) == 0){
				return iter.value();
			}
		}
	}

	return QByteArray();
}


QString CServiceUpdateControllerComp::GetInstallationStateName(IServiceVersionInstallationTracker::InstallationState state)
{
	switch (state){
	case IServiceVersionInstallationTracker::IS_SUCCEEDED:
		return QStringLiteral("Succeeded");

	case IServiceVersionInstallationTracker::IS_FAILED:
		return QStringLiteral("Failed");

	case IServiceVersionInstallationTracker::IS_CANCELLED:
		return QStringLiteral("Cancelled");

	default:
		return QStringLiteral("Running");
	}
}


QString CServiceUpdateControllerComp::GetLogEventTypeName(IServiceVersionInstallationTracker::LogEventType type)
{
	switch (type){
	case IServiceVersionInstallationTracker::LET_STAGE:
		return QStringLiteral("Stage");

	case IServiceVersionInstallationTracker::LET_SUCCEEDED:
		return QStringLiteral("Succeeded");

	case IServiceVersionInstallationTracker::LET_FAILED:
		return QStringLiteral("Failed");

	case IServiceVersionInstallationTracker::LET_CANCEL_REQUESTED:
		return QStringLiteral("CancelRequested");

	case IServiceVersionInstallationTracker::LET_CANCELLED:
		return QStringLiteral("Cancelled");

	case IServiceVersionInstallationTracker::LET_CANCEL_REFUSED:
		return QStringLiteral("CancelRefused");

	default:
		return QStringLiteral("Started");
	}
}


bool CServiceUpdateControllerComp::ParseTimeOfDay(const QString& time, int& timeMinutes)
{
	const QStringList parts = time.trimmed().split(QLatin1Char(':'));
	if (parts.count() != 2 || parts[0].isEmpty() || parts[0].length() > 2 || parts[1].length() != 2){
		return false;
	}

	bool isHoursValid = false;
	bool isMinutesValid = false;
	const int hours = parts[0].toInt(&isHoursValid);
	const int minutes = parts[1].toInt(&isMinutesValid);
	if (!isHoursValid || !isMinutesValid || hours < 0 || hours > 23 || minutes < 0 || minutes > 59){
		return false;
	}

	timeMinutes = hours * 60 + minutes;

	return true;
}


QString CServiceUpdateControllerComp::FormatTimeOfDay(int timeMinutes)
{
	return QStringLiteral("%1:%2").arg(timeMinutes / 60, 2, 10, QLatin1Char('0')).arg(timeMinutes % 60, 2, 10, QLatin1Char('0'));
}


QString CServiceUpdateControllerComp::GetRequestUserName(const ::imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();
	if (gqlContextPtr == nullptr){
		return QString();
	}

	const imtauth::IUserInfo* userInfoPtr = gqlContextPtr->GetUserInfo();
	if (userInfoPtr != nullptr && !userInfoPtr->GetName().isEmpty()){
		return userInfoPtr->GetName();
	}

	return QString::fromUtf8(gqlContextPtr->GetUserId());
}


QByteArray CServiceUpdateControllerComp::GetRequestUserId(const ::imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();
	if (gqlContextPtr == nullptr){
		return QByteArray();
	}

	// The login of the user, as in the other events of the audit log
	const imtauth::IUserInfo* userInfoPtr = gqlContextPtr->GetUserInfo();
	if (userInfoPtr != nullptr && !userInfoPtr->GetId().isEmpty()){
		return userInfoPtr->GetId();
	}

	return gqlContextPtr->GetUserId();
}


void CServiceUpdateControllerComp::ReportVersionApprovalAudit(
			const ::imtgql::CGqlRequest& gqlRequest,
			const QByteArray& versionId,
			const agentinodata::IServiceVersionInfo& versionInfo,
			bool approved,
			bool isSaved) const
{
	if (!m_securityAuditLogCompPtr.IsValid()){
		return;
	}

	// The time of the event is written by the audit log itself (UTC).
	imtauth::ISecurityAuditLog::Event event;
	event.eventId = approved ? QByteArrayLiteral("ServiceVersionApproved") : QByteArrayLiteral("ServiceVersionRejected");
	event.outcome = isSaved ? imtauth::ISecurityAuditLog::O_SUCCESS : imtauth::ISecurityAuditLog::O_FAILURE;
	event.actorId = GetRequestUserId(gqlRequest);
	event.subjectId = versionId;

	const QString userName = GetRequestUserName(gqlRequest);
	event.details = QStringLiteral("Version '%1' of the service '%2' (%3) %4%5")
				.arg(versionInfo.GetVersion(),
					 QString::fromUtf8(versionInfo.GetServiceTypeId()),
					 versionInfo.GetOperatingSystem(),
					 isSaved
						? (approved ? QStringLiteral("approved") : QStringLiteral("rejected"))
						: (approved ? QStringLiteral("not approved: it could not be saved") : QStringLiteral("not rejected: it could not be saved")),
					 userName.isEmpty() ? QString() : QStringLiteral(" by '%1'").arg(userName));

	m_securityAuditLogCompPtr->ReportSecurityEvent(event);
}


bool CServiceUpdateControllerComp::IsArchiveFileName(const QString& fileName)
{
	if (fileName.length() <= s_archiveSuffix.length() || !fileName.endsWith(s_archiveSuffix, Qt::CaseInsensitive)){
		return false;
	}

	// A name of a file of the folder itself: no path, no drive.
	return !fileName.contains(QLatin1Char('/')) && !fileName.contains(QLatin1Char('\\')) && !fileName.contains(QLatin1Char(':'));
}


QString CServiceUpdateControllerComp::GetCleanPath(const QString& path)
{
	const QString trimmedPath = path.trimmed();
	if (trimmedPath.isEmpty()){
		return QString();
	}

	return QDir::cleanPath(QDir::fromNativeSeparators(trimmedPath));
}


bool CServiceUpdateControllerComp::IsServerFolder(const QString& folderPath)
{
	return !folderPath.isEmpty() && QFileInfo(folderPath).isDir();
}


bool CServiceUpdateControllerComp::IsSamePath(const QString& path1, const QString& path2)
{
#ifdef Q_OS_WIN
	return path1.compare(path2, Qt::CaseInsensitive) == 0;
#else
	return path1 == path2;
#endif
}


} // namespace agentinogql
