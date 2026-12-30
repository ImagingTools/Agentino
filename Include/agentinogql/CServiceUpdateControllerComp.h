// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

// ImtCore includes
#include <imtauth/ISecurityAuditLog.h>
#include <imtbase/IObjectCollection.h>
#include <imtclientgql/IAsyncGqlClient.h>
#include <imtcom/IServerConnectionInterface.h>
#include <imtfile/IFileDownloadLinkProvider.h>
#include <imtfile/IFileSystemStructureProvider.h>
#include <imtrest/IHttpFileResolver.h>

// Agentino includes
#include <agentinodata/IServiceAutoUpdates.h>
#include <agentinodata/IServiceManager.h>
#include <agentinodata/IServiceVersionFolders.h>
#include <agentinodata/IServiceVersionInfo.h>
#include <agentinodata/IServiceVersionUpdates.h>
#include <agentinogql/IEnrollmentController.h>
#include <agentinogql/IServiceAutoUpdateRunner.h>
#include <agentinogql/IServiceVersionInstallationTracker.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Updates_fwd.h>


namespace agentinogql
{


/**
	GraphQL surface of the "Update" page: the service types (software products) installed on the
	agents, with the number of agents using each of them, and the operating system families of the
	agents (Windows / Linux / macOS / Other) to filter them by. It also keeps the folders the versions
	of a service type for an operating system family are chosen in ("Set service folder" of the
	versions page, ServiceVersionFolders): folders of the file system of the versions, which is the
	version repository when its server is set in the settings, otherwise the disk of this server.

	New versions of the services (ServiceVersionUpdatesList, SetServiceVersionUpdatesViewed): the folders that
	have appeared in the folders of the versions, found by ServiceVersionUpdates, which looks into the folders
	when they change. The web client marks the services having them on the "Installations" page until it reports
	the versions page of the service opened. The dialog of "Add" of the versions page highlights every folder
	not added as a version yet instead (GetServiceVersionFolder, notAddedVersions).

	"Install" of the versions page (InstallServiceVersion): the server sends the URLs of the archives
	of the version (the *.zip files of its folder) to the chosen agents - an UpdateServiceVersion request
	(Services.sdl) for every service of the type of the version on each agent. The URL of an archive is
	<HTTP address of the server>/<FileCommandId>/<version ID>/<file name>. The agent downloads the
	archives over HTTP into the folder of the executable of the service, then stops the service, unpacks
	the archives there, starts it and removes the archives (agentgql::CServiceVersionInstallerComp).

	The archives are sent by a file servlet (imtrest::CHttpFileServletComp with the command
	"<FileCommandId>/*") that asks this component for the file (imtrest::IHttpFileResolver): only the
	archives of the versions added to the server are given, to the approved agents only (header
	'clientid' of the request).
	A version whose folder is not on the disk of this server is a version of the version repository: its archives
	are listed in the repository (ServiceVersionFileSystem) when the installation is started, and a request for an
	archive is answered with a redirect (307) to the download link of the file in the repository
	(ServiceVersionDownloadLinks), asked for at that moment - the ticket of the link is valid for a short time. The
	agent downloads the archive from the storage agent of the repository directly.

	The installation is kept by the installation tracker (IServiceVersionInstallationTracker, shared by the
	handlers of all worker threads): its ID is sent to the agents with UpdateServiceVersion, the agent
	reports the stages of the update (ReportServiceVersionInstallationStage: download, stop, unpack, copy,
	start) and its result (ReportServiceVersionInstallation) with it, the web client asks for the state of the
	installation (GetServiceVersionInstallation) until it has ended on every service. The versions page lists the
	installations of its service type kept by the tracker, by "Install" and by the automatic update
	(ServiceVersionInstallationsList, "Installation history").

	The information of a version (GetServiceVersionManifest) is read from the file version.info of the
	archive of the version, without unpacking the archive (CVersionInfoFile). For a version of the version repository
	the archive is not downloaded: the download link of the archive with archiveType=zip and archiveEntry=version.info
	in its query gives the file only (the storage of the repository extracts it).

	Automatic updates of the services ("Auto-update" of the "Update" page, GetServiceAutoUpdate / SetServiceAutoUpdate):
	per service type and operating system family the agents whose services of the type the server updates on its own,
	the time of day and the period (ServiceAutoUpdates). When the time comes the scheduler
	(CServiceAutoUpdateSchedulerComp) calls RunServiceAutoUpdate of an instance of this component created once for the
	server: the latest approved version of the service type added for the family ("Approve" of the versions page,
	IServiceVersionInfo::IsApproved) is installed on every service of the type of the chosen agents that runs an older
	version, as "Install" does.

	The approval of a version and its rejection (SetServiceVersionApproved) are written to the security audit log
	(SecurityAuditLog), if it is set: who (the ID of the user), when, the version, its service type and operating system
	family.

	The schema lives in Sdl/agentino/1.0/Updates.sdl.
*/
class CServiceUpdateControllerComp:
			public QObject,
			public sdl::V1_0::agentino::CUpdatesGqlHandlerCompBase,
			virtual public imtrest::IHttpFileResolver,
			virtual public IServiceAutoUpdateRunner
{
	Q_OBJECT
public:
	typedef sdl::V1_0::agentino::CUpdatesGqlHandlerCompBase BaseClass;

	I_BEGIN_COMPONENT(CServiceUpdateControllerComp);
		I_REGISTER_INTERFACE(imtrest::IHttpFileResolver);
		I_REGISTER_INTERFACE(IServiceAutoUpdateRunner);
		I_ASSIGN(m_agentCollectionCompPtr, "AgentCollection", "Agent collection", true, "AgentCollection");
		I_ASSIGN(m_serviceManagerCompPtr, "ServiceManager", "Per-agent service collections", true, "ServiceManager");
		I_ASSIGN(m_enrollmentControllerCompPtr, "EnrollmentController", "Enrollment records holding the operating systems reported by the agents", false, "EnrollmentStore");
		I_ASSIGN(m_serviceVersionFoldersCompPtr, "ServiceVersionFolders", "Folders the versions of the services are chosen in (GetServiceVersionFolder / SetServiceVersionFolder)", false, "ServiceVersionFolders");
		I_ASSIGN(m_serviceVersionUpdatesCompPtr, "ServiceVersionUpdates", "New versions of the services found in the folders of their versions (ServiceVersionUpdatesList / SetServiceVersionUpdatesViewed)", false, "ServiceVersionUpdates");
		I_ASSIGN(m_serviceVersionFileSystemCompPtr, "ServiceVersionFileSystem", "File system the folders of the versions are chosen in: the version repository or the disk of this server (SetServiceVersionFolder, the archives of a version of the repository)", false, "ServiceVersionFileSystem");
		I_ASSIGN(m_serviceVersionDownloadLinksCompPtr, "ServiceVersionDownloadLinks", "Download links of the archives of the versions of the version repository: the agents are redirected to them", false, "ServiceVersionDownloadLinks");
		I_ASSIGN(m_serviceVersionCollectionCompPtr, "ServiceVersionCollection", "Versions of the services uploaded to the server (InstallServiceVersion, the archives of the versions sent over HTTP)", false, "ServiceVersionCollection");
		I_ASSIGN(m_asyncApiClientCompPtr, "AsyncApiClient", "Asynchronous API client the update requests are sent to the agents with (header 'clientid')", false, "AsyncApiClient");
		I_ASSIGN(m_serverConnectionCompPtr, "ServerConnectionInterface", "Addresses of the server: the URLs of the archives of the versions are made of its HTTP address (without it the agents get the path of a URL only)", false, "ServerConnectionInterface");
		I_ASSIGN(m_fileCommandIdAttrPtr, "FileCommandId", "HTTP path the archives of the versions are sent at: the command of the file servlet without '/*'", true, "Agentino/ServiceVersions");
		I_ASSIGN(m_installationTrackerCompPtr, "InstallationTracker", "States of the installations of the versions, shared by the handlers of all threads (GetServiceVersionInstallation, ReportServiceVersionInstallation)", false, "InstallationTracker");
		I_ASSIGN(m_serviceAutoUpdatesCompPtr, "ServiceAutoUpdates", "Automatic updates of the services (GetServiceAutoUpdate / SetServiceAutoUpdate, the column 'Auto-update' of the 'Update' page)", false, "ServiceAutoUpdates");
		I_ASSIGN(m_securityAuditLogCompPtr, "SecurityAuditLog", "Audit log the approvals and the rejections of the versions are written to (SetServiceVersionApproved): who, when, which version", false, "SecurityAuditLog");
	I_END_COMPONENT;

	/**
		Get the family of the operating system (as reported by the agent): "Windows", "Linux", "macOS",
		or "Other" for an unrecognized one. Empty if the operating system is not known.
		The versions of the services (CServiceVersionCollectionControllerComp) are grouped by it as well.
	*/
	static QString GetOperatingSystemFamily(const QString& operatingSystem);

	// reimplemented (imtrest::IHttpFileResolver)
	virtual imthttp::IProtocolEngine::StatusCode ResolveFile(const imthttp::CHttpRequest& request, FileDescription& file) const override;

	// reimplemented (agentinogql::IServiceAutoUpdateRunner)
	virtual bool RunServiceAutoUpdate(
				const QByteArray& serviceTypeId,
				const QString& operatingSystem,
				const QByteArrayList& agentIds,
				QString& errorMessage) const override;

protected:
	// reimplemented (sdl::V1_0::agentino::CUpdatesGqlHandlerCompBase)
	virtual sdl::V1_0::agentino::CServiceUpdateListPayload OnServiceUpdatesList(
				const sdl::V1_0::agentino::CServiceUpdatesListGqlRequest& serviceUpdatesListRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CAgentOperatingSystemList OnAgentOperatingSystemsList(
				const sdl::V1_0::agentino::CAgentOperatingSystemsListGqlRequest& agentOperatingSystemsListRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionFolder OnGetServiceVersionFolder(
				const sdl::V1_0::agentino::CGetServiceVersionFolderGqlRequest& getServiceVersionFolderRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionFolder OnSetServiceVersionFolder(
				const sdl::V1_0::agentino::CSetServiceVersionFolderGqlRequest& setServiceVersionFolderRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionUpdateList OnServiceVersionUpdatesList(
				const sdl::V1_0::agentino::CServiceVersionUpdatesListGqlRequest& serviceVersionUpdatesListRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionUpdateList OnSetServiceVersionUpdatesViewed(
				const sdl::V1_0::agentino::CSetServiceVersionUpdatesViewedGqlRequest& setServiceVersionUpdatesViewedRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CInstallServiceVersionPayload OnInstallServiceVersion(
				const sdl::V1_0::agentino::CInstallServiceVersionGqlRequest& installServiceVersionRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CCancelServiceVersionInstallationPayload OnCancelServiceVersionInstallation(
				const sdl::V1_0::agentino::CCancelServiceVersionInstallationGqlRequest& cancelServiceVersionInstallationRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CInstallServiceVersionPayload OnGetServiceVersionInstallation(
				const sdl::V1_0::agentino::CGetServiceVersionInstallationGqlRequest& getServiceVersionInstallationRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionInstallationList OnServiceVersionInstallationsList(
				const sdl::V1_0::agentino::CServiceVersionInstallationsListGqlRequest& serviceVersionInstallationsListRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CAgentServiceVersionList OnAgentServiceVersionsList(
				const sdl::V1_0::agentino::CAgentServiceVersionsListGqlRequest& agentServiceVersionsListRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionApproval OnSetServiceVersionApproved(
				const sdl::V1_0::agentino::CSetServiceVersionApprovedGqlRequest& setServiceVersionApprovedRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionManifest OnGetServiceVersionManifest(
				const sdl::V1_0::agentino::CGetServiceVersionManifestGqlRequest& getServiceVersionManifestRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionInstallationReportResponse OnReportServiceVersionInstallation(
				const sdl::V1_0::agentino::CReportServiceVersionInstallationGqlRequest& reportServiceVersionInstallationRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceVersionInstallationReportResponse OnReportServiceVersionInstallationStage(
				const sdl::V1_0::agentino::CReportServiceVersionInstallationStageGqlRequest& reportServiceVersionInstallationStageRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceAutoUpdate OnGetServiceAutoUpdate(
				const sdl::V1_0::agentino::CGetServiceAutoUpdateGqlRequest& getServiceAutoUpdateRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceAutoUpdate OnSetServiceAutoUpdate(
				const sdl::V1_0::agentino::CSetServiceAutoUpdateGqlRequest& setServiceAutoUpdateRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;

	// reimplemented (imtservergql::CPermissibleGqlRequestHandlerComp)
	virtual bool CheckPermissions(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const override;

private:
	/**
		A service of an agent: ID, name and the version it runs (reported by the agent; empty if not known).
	*/
	struct AgentService
	{
		QByteArray id;
		QString name;
		QString version;
	};

	/**
		The services to install a version on: by agent ID, the IDs of its services (StartInstallation).
	*/
	typedef QMap<QByteArray, QSet<QByteArray>> ServiceFilter;

	/**
		Start the installation of the version on the services of its type of the agents ("Install" of the versions page,
		an automatic update): the server sends UpdateServiceVersion to the agents, the installation tracker keeps the
		installation. The payload has the installation on every service of the agents, the reason for the services it was
		not started on.
		\param serviceFilterPtr	if set, only these services of the agents are updated; otherwise all their services of
								the type of the version.
		\param automatic		the installation is started by the automatic update of the service, not by "Install".
		\param userName			name of the user who started the installation with "Install"; empty if not known.
		\return	false if the installation could not be started at all (errorMessage); the services it was not started on
				do not count.
	*/
	bool StartInstallation(
				const QByteArray& versionId,
				const QByteArrayList& agentIds,
				const ServiceFilter* serviceFilterPtr,
				bool automatic,
				const QString& userName,
				sdl::V1_0::agentino::CInstallServiceVersionPayload& payload,
				QString& errorMessage) const;

	/**
		Get the name of the user who sent the request (its ID if it has no name); empty if not known.
	*/
	static QString GetRequestUserName(const ::imtgql::CGqlRequest& gqlRequest);

	/**
		Get the ID (login) of the user who sent the request; empty if not known.
	*/
	static QByteArray GetRequestUserId(const ::imtgql::CGqlRequest& gqlRequest);

	/**
		Write the approval or the rejection of a version to the security audit log (if it is set).
		\param isSaved	The new state of the version is saved: the outcome of the event.
	*/
	void ReportVersionApprovalAudit(
				const ::imtgql::CGqlRequest& gqlRequest,
				const QByteArray& versionId,
				const agentinodata::IServiceVersionInfo& versionInfo,
				bool approved,
				bool isSaved) const;

	/**
		Get the ID of the latest of the approved versions of the service type added for the operating system family
		(compared as GetLatestVersions does): the version the automatic update installs. Empty if no version is approved.
		\param version	the version of it.
	*/
	QByteArray GetLatestApprovedVersionId(const QByteArray& serviceTypeId, const QString& operatingSystem, QString& version) const;

	/**
		Get the automatic update of the service type for the operating system family as the schema has it, with the
		agents it can be set for (see ServiceAutoUpdate of Updates.sdl).
	*/
	sdl::V1_0::agentino::CServiceAutoUpdate GetServiceAutoUpdate(const QByteArray& serviceTypeId, const QString& operatingSystem) const;

	/**
		Whether the services of the type on some agents of the operating system family are updated automatically.
	*/
	bool IsAutoUpdateEnabled(const QString& serviceTypeId, const QString& operatingSystem) const;

	/**
		Get the time of day "HH:mm" / "H:mm" in minutes after midnight.
		\return	false if it is not a time of day.
	*/
	static bool ParseTimeOfDay(const QString& time, int& timeMinutes);

	/**
		Get the time of day in minutes after midnight as "HH:mm".
	*/
	static QString FormatTimeOfDay(int timeMinutes);

	/**
		Get the family of the operating system reported by the agent. Empty if the agent did not report it.
	*/
	QString GetAgentOperatingSystemFamily(const QByteArray& agentId) const;

	/**
		Get the operating system families the agents are installed on (Windows, Linux, macOS, Other - in this order).
		\param hasUnknown	set if some agents did not report their operating system.
	*/
	QStringList GetOperatingSystemFamilies(bool& hasUnknown) const;

	/**
		A service type on the agents: a row of the "Update" page.
	*/
	struct ServiceTypeSummary
	{
		// The agents having a service of the type (an agent with several of them is counted once)
		int agentCount = 0;
		// The services of the type on the agents
		int serviceCount = 0;
		// The services running the latest version added for the family of their agent
		int latestCount = 0;
		// The services running a version older than it
		int outdatedCount = 0;
	};

	/**
		Get the service types used on the agents, by service type ID (a service without a type is counted under its
		own name), with the number of the agents and how many of their services run the latest version.
		The version a service runs (reported by its agent) is compared with the latest version added for the
		operating system family of the agent; for an agent that did not report its operating system - with the
		latest version of all the families (GetLatestVersions). A service of unknown version, of a type without
		added versions or running a version later than the added ones counts neither as latest nor as outdated.
		\param operatingSystemFamilyPtr	if set, only the agents of this operating system family are counted
										(empty: the agents that did not report their operating system).
	*/
	QMap<QString, ServiceTypeSummary> GetServiceTypeSummaries(const QString* operatingSystemFamilyPtr = nullptr) const;

	/**
		Get the status of the versions of a service type for the "Update" page (ServiceUpdateItem.status):
		"Outdated" if some service runs a version older than the latest one, "Latest" if all the services run
		the latest version, otherwise empty (nothing to show).
	*/
	static QString GetServiceTypeStatus(const ServiceTypeSummary& summary);

	/**
		Get the latest of the versions added to the server (ServiceVersionCollection) for each service type, by
		service type ID; the versions are compared as in the table of the versions
		(CServiceVersionCollectionControllerComp::CompareVersions).
		\param operatingSystemFamilyPtr	if set and not empty, only the versions of this operating system family;
										otherwise the versions of all the families (as the versions page opened
										from "Unknown" lists them).
	*/
	QMap<QString, QString> GetLatestVersions(const QString* operatingSystemFamilyPtr = nullptr) const;

	/**
		Get the services of the agent having the service type (a service without a type is matched by its name,
		as on the "Update" page), as the server mirrors them.
	*/
	QList<AgentService> GetAgentServicesOfType(const QByteArray& agentId, const QString& serviceTypeId) const;

	/**
		Send UpdateServiceVersion (Services.sdl) for the service to the agent. The request is not waited for:
		the agent installs the version on its own; a refusal of the agent is reported to the log.
		A failure of the request is reported to the installation tracker.
		\param archiveUrls		URLs of the archives of the version the agent downloads.
		\param installationId	ID of the installation in the installation tracker (empty: not tracked).
	*/
	bool SendUpdateServiceVersionRequest(
				const QByteArray& agentId,
				const QByteArray& serviceId,
				const QString& version,
				const QStringList& archiveUrls,
				const QByteArray& installationId,
				QString& errorMessage) const;

	/**
		Send CancelServiceVersionUpdate (Services.sdl) for the service to the agent. The answer is not waited for: it
		ends the cancellation in the installation tracker (EndServiceInstallationCancel), as does a failure of the
		request (the cancellation is refused then: the installation goes on).
	*/
	void SendCancelServiceVersionUpdateRequest(
				const QByteArray& agentId,
				const QByteArray& serviceId,
				const QByteArray& installationId) const;

	/**
		Get the agent the request comes from (header 'clientid'). Empty for a request of the web client.
	*/
	static QByteArray GetRequestAgentId(const ::imtgql::CGqlRequest& gqlRequest);

	/**
		Get the name of the state of an installation as the schema has it ("Running", "Succeeded", "Failed").
	*/
	static QString GetInstallationStateName(IServiceVersionInstallationTracker::InstallationState state);

	/**
		Get the name of the event of the log of an installation as the schema has it ("Started", "Stage",
		"Succeeded", "Failed").
	*/
	static QString GetLogEventTypeName(IServiceVersionInstallationTracker::LogEventType type);

	/**
		Get the URLs the agents download the archives of the version by (see the class description).
		\param versionId	ID of the version in the version collection.
		\param fileNames	names of the archives (*.zip) of the folder of the version.
	*/
	QStringList GetArchiveUrls(const QByteArray& versionId, const QStringList& fileNames) const;

	/**
		Get the names of the archives (*.zip) of a folder of the version on the disk of this server, in the order of the names.
	*/
	static QStringList GetServerArchiveFileNames(const QString& folderPath);

	/**
		Get the names of the archives (*.zip) of a folder of the version in the version repository, in the order of the names.
		\param errorMessage	why the folder cannot be listed (the repository is not set, does not answer, has no such folder ...).
	*/
	bool GetRepositoryArchiveFileNames(const QString& folderPath, QStringList& fileNames, QString& errorMessage) const;

	/**
		Read the file version.info of a folder of the version on the disk of this server: the first archive (in the
		order of the names) having the file, the one nearest to the root of the archive (CVersionInfoFile::ReadFromArchive).
		\param data			content of the file.
		\param archiveName	name of the archive the file is read from; empty if no archive has it.
		\param fileName		path of the file in the archive.
		\param warnings		the archives that cannot be read.
	*/
	void ReadServerVersionInfo(
				const QString& folderPath,
				QByteArray& data,
				QString& archiveName,
				QString& fileName,
				QStringList& warnings) const;

	/**
		Read the file version.info of a folder of the version in the version repository without downloading the archives:
		for each archive (*.zip) of the folder, in the order of the names, the download link of the archive is asked for
		(ServiceVersionDownloadLinks) and its query is extended with archiveType=zip and archiveEntry=version.info, so the
		storage of the repository gives the file at the root of the archive, not the archive. The first archive having
		the file counts.
		\param data			content of the file.
		\param archiveName	name of the archive the file is read from; empty if no archive has it.
		\param fileName		path of the file in the archive.
		\param warnings		why the folder or an archive cannot be read.
	*/
	void ReadRepositoryVersionInfo(
				const QString& folderPath,
				QByteArray& data,
				QString& archiveName,
				QString& fileName,
				QStringList& warnings) const;

	enum ArchiveEntryResult
	{
		AER_FOUND,
		/// The archive has no such file
		AER_NOT_FOUND,
		AER_ERROR
	};

	/**
		Download a file of a ZIP archive of the version repository by the download link of the archive: archiveType=zip
		and archiveEntry=<entryPath> are added to the query of the link (its ticket is kept). The other URLs of the link
		are tried while the storage cannot be reached or fails (5xx).
		\param errorMessage	why the file cannot be downloaded; never the URL (it holds the ticket).
	*/
	static ArchiveEntryResult DownloadArchiveEntry(
				const imtfile::IFileDownloadLinkProvider::DownloadLink& link,
				const QString& entryPath,
				QByteArray& data,
				QString& errorMessage);

	/**
		The URL of a download link of an archive with the parameters giving a file of the archive (archiveType=zip,
		archiveEntry=<entryPath> percent-encoded); the query of the link is kept.
	*/
	static QUrl CreateArchiveEntryUrl(const QString& linkUrl, const QString& entryPath);

	/**
		Answer the download of an archive of a version of the version repository: a redirect (307) to the download link of
		the file in the repository, asked for now (its ticket is valid for a short time).
		\return the status of the answer: SC_TEMPORARY_REDIRECT with the header Location, or the status of the failure.
	*/
	imthttp::IProtocolEngine::StatusCode RedirectToRepositoryFile(
				const QString& folderPath,
				const QString& fileName,
				const QByteArray& versionId,
				const QByteArray& agentId,
				FileDescription& file) const;

	/**
		Get the HTTP path the archives of the versions are sent at, without the slashes at the ends.
	*/
	QString GetFileCommandId() const;

	/**
		Get the new versions of the services as the schema has them.
		\param serviceTypeId	only the new versions of this service type (empty: of all of them).
		\param operatingSystem	only the new versions for this family (empty: for all of them).
	*/
	sdl::V1_0::agentino::CServiceVersionUpdateList GetServiceVersionUpdateList(
				const QByteArray& serviceTypeId = QByteArray(),
				const QString& operatingSystem = QString()) const;

	/**
		Read the folder of the versions in the file system where the versions are chosen now (the version repository
		if it is set, otherwise the disk of this server) and get the names of the folders in it not added as versions
		of the service type for the family yet (the versions are compared by the name, the case ignored,
		as AddServiceVersion does).
		The folder chosen before the file system was changed (e.g. on the disk of the server before the version
		repository was set) cannot be read: the user has to choose it again.
		\param folderPath			the folder of the versions; empty - not set.
		\param notAddedVersions		the names; empty if the folder cannot be read.
		\param error				why the folder cannot be read; empty if it is not set.
		\return	whether the folder is set and read.
	*/
	bool ReadNotAddedVersions(
				const QByteArray& serviceTypeId,
				const QString& operatingSystem,
				const QString& folderPath,
				QStringList& notAddedVersions,
				QString& error) const;

	/**
		Set the folder of the versions and what is read from it to the payload.
	*/
	void FillServiceVersionFolder(
				sdl::V1_0::agentino::CServiceVersionFolder& payload,
				const QByteArray& serviceTypeId,
				const QString& operatingSystem,
				const QString& folderPath) const;

	/**
		Whether the name is the name of an archive (*.zip) without a path.
	*/
	static bool IsArchiveFileName(const QString& fileName);

	/**
		Path with forward slashes, without "." / ".." parts and a trailing slash.
	*/
	static QString GetCleanPath(const QString& path);

	/**
		Whether the folder of a version is a folder on the disk of this server; otherwise it is a folder of the version
		repository (the paths of the folders do not say where they were chosen).
	*/
	static bool IsServerFolder(const QString& folderPath);

	/**
		Whether the paths are the same: both are clean paths; on Windows the case is ignored.
	*/
	static bool IsSamePath(const QString& path1, const QString& path2);

protected:
	I_REF(imtbase::IObjectCollection, m_agentCollectionCompPtr);
	I_REF(agentinodata::IServiceManager, m_serviceManagerCompPtr);
	I_REF(IEnrollmentController, m_enrollmentControllerCompPtr);
	I_REF(agentinodata::IServiceVersionFolders, m_serviceVersionFoldersCompPtr);
	I_REF(agentinodata::IServiceVersionUpdates, m_serviceVersionUpdatesCompPtr);
	I_REF(imtfile::IFileSystemStructureProvider, m_serviceVersionFileSystemCompPtr);
	I_REF(imtfile::IFileDownloadLinkProvider, m_serviceVersionDownloadLinksCompPtr);
	I_REF(imtbase::IObjectCollection, m_serviceVersionCollectionCompPtr);
	I_REF(imtclientgql::IAsyncGqlClient, m_asyncApiClientCompPtr);
	I_REF(imtcom::IServerConnectionInterface, m_serverConnectionCompPtr);
	I_ATTR(QByteArray, m_fileCommandIdAttrPtr);
	I_REF(IServiceVersionInstallationTracker, m_installationTrackerCompPtr);
	I_REF(agentinodata::IServiceAutoUpdates, m_serviceAutoUpdatesCompPtr);
	I_REF(imtauth::ISecurityAuditLog, m_securityAuditLogCompPtr);
};


} // namespace agentinogql
