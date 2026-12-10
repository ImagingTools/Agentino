// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// STL includes
#include <functional>

// Qt includes
#include <QtCore/QDeadlineTimer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QList>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkReply>

// ACF includes
#include <ilog/TLoggerCompWrap.h>
#include <iprm/ITextParam.h>

// ImtCore includes
#include <imtbase/IObjectCollection.h>
#include <imtclientgql/IGqlClient.h>
#include <imtcom/IServerConnectionInterface.h>
#include <imtfile/IFileCompression.h>

// Agentino includes
#include <agentinodata/IServiceController.h>
#include <agentgql/IServiceVersionInstaller.h>


class QNetworkAccessManager;


namespace agentgql
{


/**
	Update of the services of the agent to the versions uploaded to the server ("Install" of the versions
	page of the server, UpdateServiceVersion of Services.sdl, see CServiceControllerComp).

	The server sends the URLs of the archives (*.zip) of the folder of the version. The installer then:
	1. creates a temporary folder of the update ("agentino-update-XXXXXX" in the temporary folder of the
	   system) and downloads the archives into it over HTTP (GET with the header "clientid" of the agent:
	   the server gives them to the approved agents only), one after another; an archive is written as
	   "<name>.part" until it is complete;
	2. unpacks every archive in the temporary folder ("archive-<n>") and finds the install script in it -
	   Install.bat on Windows, Install.sh on the other systems, the one nearest to the root of the archive.
	   The service still runs: a broken archive or one without an install script fails the update before the
	   service is stopped, and the service is stopped for the copying of the files only;
	3. stops the service and waits until its process has ended. A process of the executable of the service the
	   agent does not supervise (the service was started outside Agentino, or its start script left it) is taken
	   over and stopped as well (IServiceController::AdoptExternalProcess): the files of the service are replaced
	   when no process of them runs. Such a service counts as running: Agentino starts it after the update;
	4. for every archive: runs its install script with the folder of the executable of the service (the path of
	   the service, IServiceInfo::GetServicePath) as its argument:
	       cmd.exe /d /s /c ""<folder of the script>\Install.bat" "<folder of the service>""
	       /bin/sh "<folder of the script>/Install.sh" "<folder of the service>"
	   The working folder of the script is the folder of the service. The script copies the content of
	   the archive (the files next to it and below, except itself) into the folder of the service and
	   removes its own folder; the exit code 0 means success. The output of the script goes to the log.
	   Before the script runs, the processes using the files it replaces (the existing files of the folder of
	   the service the archive has, and their "<file>.old" left by an earlier update) are stopped
	   (IServiceController::StopFileUsers): a service of the agent is stopped as a service and started again
	   after the update, another process is ended; the update fails if they have not ended within StopTimeout.
	   A process ended because it runs one of the replaced executables (or its "<file>.old") is started again
	   after the update with the command it was started with (the new executable, the same arguments; see
	   IProcessHost::GetProcessCommand): only a process of the user the agent runs as - the program of another
	   user is not started under the account of the agent (a warning in the log).
	   The agent itself is not stopped: a file it uses (a plugin of the service it has loaded) is renamed to
	   "<file>.old" by the script and replaced, the agent uses the new one after its restart (a warning in the
	   log). After the script, a file renamed to "<file>.old" that another process still uses was not replaced:
	   the update fails with the list of such files;
	5. starts the service if it ran before the update (a service that did not run stays stopped, the stage "Start"
	   is not reported), the services stopped because they used the replaced files, and the processes of the
	   replaced executables ended for the update;
	6. removes the temporary folder (what the scripts have left of it) and sets the version of the service
	   (IServiceInfo::GetServiceVersion), so the server counts the installation of the version.
	Examples of the scripts: Docs/ServiceUpdateScripts.
	The stages of the update - "Download" (1), "Unpack" (2), "Stop" (3), "Copy" (4, the install scripts of the
	archives), "Start" (5) - are reported to the server when they begin, each one once
	(ReportServiceVersionInstallationStage of Updates.sdl); the stages from "Unpack" on begin when the server has
	accepted their report, so the page of the server shows a stage while it runs. "Download", "Unpack" and "Copy"
	have a progress in percent (the received part of the archives, the archives unpacked, the archives installed):
	it is reported with the stage (0) and then with the same stage again as it changes, at most once a second
	(SetStageProgress). The result is reported to the log of the agent and
	to the server (ReportServiceVersionInstallation); both are sent over the WebSocket client of the agent with
	the ID of the installation the server sent, one after another: the installation tab of the server shows the
	progress of the installation with them. A failed update (no script in
	an archive, the script failed or did not end within InstallScriptTimeout) removes the temporary folder
	and starts the service again if it was stopped by the update; the files the script has copied so far stay.

	A URL without a host (path only) is resolved against the HTTP address of the server the agent is
	connected to (ServerConnection); a URL whose host is a loopback or unspecified address (the server
	knows itself as "localhost", for example) gets the host of that address as well.

	The redirects of a download are followed by the installer itself (at most s_maxDownloadRedirects of
	them, never from HTTPS to HTTP): the server redirects the download of an archive of a version of the
	version repository to a download link of the repository, and the header "clientid" is sent only to the
	origin (scheme, host and port) of the URL the server sent, not to the repository.

	The updates run on the thread of this component (the main thread), one after another; the downloads
	and the install scripts are asynchronous.

	An update can be cancelled by the server (CancelServiceVersionUpdate) while the service still runs: an update
	waiting for its turn is dropped; the running one is cancelled in the stages "Download" and "Unpack" - the running
	download is aborted, the next step of the update fails it (FailUpdate: the temporary folder is removed, the end is
	reported to the server as failed). From the stage "Stop" on the update is not cancelled: the service would be
	left half replaced.
*/
class CServiceVersionInstallerComp:
			public QObject,
			public ilog::CLoggerComponentBase,
			virtual public IServiceVersionInstaller
{
	Q_OBJECT
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CServiceVersionInstallerComp);
		I_REGISTER_INTERFACE(IServiceVersionInstaller);
		I_ASSIGN(m_clientIdCompPtr, "ClientIdParam", "Agent client-ID (sent as header clientid of the downloads and of the reports)", true, "ClientIdParam");
		I_ASSIGN(m_gqlClientCompPtr, "GqlClient", "WebSocket client connected to the server: the results of the updates are reported with it", false, "GqlClient");
		I_ASSIGN(m_serverConnectionCompPtr, "ServerConnection", "Addresses of the server: a URL of an archive without a host is resolved against its HTTP address", false, "ServerConnection");
		I_ASSIGN(m_serviceCollectionCompPtr, "ServiceCollection", "Services of the agent", true, "ServiceCollection");
		I_ASSIGN(m_serviceControllerCompPtr, "ServiceController", "Stops and starts the services", true, "ServiceController");
		I_ASSIGN(m_fileCompressionCompPtr, "FileCompression", "Unpacks the archives of the versions (zip)", true, "FileCompression");
		I_ASSIGN(m_stopTimeoutAttrPtr, "StopTimeout", "Time in seconds to wait for a service to stop", false, 60);
		I_ASSIGN(m_downloadTimeoutAttrPtr, "DownloadTimeout", "Time in seconds a download may receive no data before it fails", false, 60);
		I_ASSIGN(m_installScriptTimeoutAttrPtr, "InstallScriptTimeout", "Time in seconds the install script of an archive (Install.bat / Install.sh) may run before it is stopped and the update fails", false, 600);
	I_END_COMPONENT;

	// reimplemented (IServiceVersionInstaller)
	virtual bool StartServiceVersionUpdate(
				const QByteArray& serviceId,
				const QString& version,
				const QStringList& archiveUrls,
				const QByteArray& installationId,
				QString& errorMessage) override;
	virtual CancelResult CancelServiceVersionUpdate(
				const QByteArray& serviceId,
				const QByteArray& installationId,
				QString& message) override;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentDestroyed() override;

private:
	/**
		An archive of a version: where it is downloaded from and to.
	*/
	struct Archive
	{
		QUrl url;
		QString fileName;
	};

	/**
		An update of a service.
	*/
	struct Update
	{
		QByteArray serviceId;
		QString serviceName;
		QString version;
		// ID of the installation on the server (the result is reported with it)
		QByteArray installationId;
		QList<Archive> archives;
		// Folder of the executable of the service: the argument of the install scripts
		QString serviceFolder;
		// Temporary folder of the update: the archives are downloaded and unpacked in it
		QString workFolder;
		// The archives downloaded so far (in the temporary folder)
		QStringList archivePaths;
		// The install scripts of the archives unpacked so far (in the order of archivePaths)
		QStringList scriptPaths;
		// The archive being downloaded (index in archives)
		int downloadIndex = 0;
		// The archive being installed (index in scriptPaths)
		int installIndex = 0;
		// The service was running before the update
		bool wasRunning = false;
		// Time in seconds to wait for the service to stop (and for the processes using its files to end)
		int stopTimeout = 60;
		QDeadlineTimer stopDeadline;
		// The install script of the archive being installed
		QString scriptPath;
		// The files of the service the install script replaces (they exist) and their "<file>.old" left by an
		// earlier update: the processes using them are stopped before the script runs
		QStringList replacedFiles;
		QStringList releasedFiles;
		QDeadlineTimer releaseDeadline;
		bool isReleaseReported = false;
		// The "<file>.old" of the replaced files that could not be removed before the script
		QSet<QString> oldFilesBefore;
		// The files of the service the agent itself uses (the plugins of the service it has loaded): it cannot
		// be stopped, the scripts rename such a file to "<file>.old"
		QStringList agentFilePaths;
		// The other services of the agent stopped because they use the replaced files: they run again after the update
		QList<QByteArray> stoppedServiceIds;
		// The processes (not services of the agent) ended because they run a replaced executable: they are started
		// again with their commands after the update (StartEndedProcesses)
		QList<agentinodata::IProcessHost::ProcessCommand> endedProcesses;
		// The stage begun last ("Download", "Unpack", "Stop", "Copy", "Start"): the update can be cancelled before "Stop"
		QString stage;
		// Progress of the stage in percent (0-100), -1 if the stage has no progress ("Stop", "Start"): the archives
		// downloaded ("Download"), unpacked ("Unpack"), installed by their install scripts ("Copy")
		int progress = -1;
		// The progress reported to the server last, and since when (see SetStageProgress)
		int reportedProgress = -1;
		QElapsedTimer progressReportTimer;
		// The update was cancelled (CancelServiceVersionUpdate): it fails at its next step
		bool isCancelRequested = false;
	};

	/**
		Cancel the update of the service on the thread of the component (see CancelServiceVersionUpdate).
	*/
	CancelResult CancelUpdate(const QByteArray& serviceId, const QByteArray& installationId, QString& message);

	/**
		End the current update if it was cancelled: it fails with the message of the cancellation.
		\return \c true if it was cancelled: the step calling it does nothing more.
	*/
	bool FailIfCancelled();

	/**
		Start the next update of the queue unless one is running.
	*/
	void StartNextUpdate();

	/**
		Download the next archive of the current update; when all of them are downloaded, unpack them.
	*/
	void DownloadNextArchive();

	/**
		Send the GET of the archive being downloaded to \c url: the URL of the archive or the target of a redirect.
	*/
	void RequestArchive(const QUrl& url);

	/**
		Follow the redirect of the finished download \c replyPtr if it is one.
		\return	\c true if the download goes on with the target of the redirect or failed with \c errorMessage set,
				\c false if the response is no redirect.
	*/
	bool FollowDownloadRedirect(QNetworkReply* replyPtr, int statusCode, QString& errorMessage);

	/**
		Check whether the URLs have the same scheme, host and port.
	*/
	static bool IsSameOrigin(const QUrl& url1, const QUrl& url2);

	/**
		Write the received data of the download into the file.
	*/
	void OnDownloadDataReceived();

	/**
		Set the progress of the stage "Download" from the received part of the archive being downloaded.
		\param bytesTotal	Size of the archive, -1 if it is not known: the archives downloaded so far count only.
	*/
	void OnDownloadProgress(qint64 bytesReceived, qint64 bytesTotal);

	/**
		End the download of the archive: check it, rename the file and download the next archive.
	*/
	void OnDownloadFinished();

	/**
		Unpack the downloaded archives (UnpackNextArchive) when the server knows the stage "Unpack".
	*/
	void UnpackArchives();

	/**
		Unpack the next downloaded archive in the temporary folder and find its install script; when all archives
		are unpacked, stop the service. The service still runs: a failure does not restart it.
	*/
	void UnpackNextArchive();

	/**
		Report the stage "Stop", then stop the service (StopServiceProcess) when the server knows it.
	*/
	void StopService();

	/**
		Stop the service, then wait for it to stop.
	*/
	void StopServiceProcess();

	/**
		Take over a process of the service started outside the agent (IServiceController::AdoptExternalProcess), so
		it is stopped for the update; the update fails if the process cannot be taken over.
		\param isAdopted	Set to \c true if a process was taken over: the service runs then.
		\return	\c false if the update has failed.
	*/
	bool TakeOverExternalProcess(bool& isAdopted);

	/**
		Wait for the service to stop, then install the archives.
	*/
	void CheckServiceStopped();

	/**
		Install the next unpacked archive: stop the processes using the files it replaces and run its install
		script; when all archives are installed, start the service (CompleteInstallation).
	*/
	void InstallNextArchive();

	/**
		Collect the output of the running install script.
	*/
	void OnInstallScriptOutput();

	/**
		End the install script of the archive: check its exit code and install the next archive.
	*/
	void OnInstallScriptFinished(int exitCode, QProcess::ExitStatus exitStatus);

	/**
		Report the stage "Start", then start the service (StartUpdatedService) when the server knows it; a service that
		did not run before the update is not started (StartUpdatedService at once, without the stage).
	*/
	void CompleteInstallation();

	/**
		Start the service if it ran before the update, remove the temporary folder and set the version of the service.
	*/
	void StartUpdatedService();

	/**
		End the current update with an error: the downloaded files are removed, the service is started
		again if it had been stopped by the update.
	*/
	void FailUpdate(const QString& errorMessage, bool restartService);

	/**
		End the current update and start the next one.
	*/
	void FinishUpdate();

	/**
		A report of an update to the server.
	*/
	struct Report
	{
		QByteArray installationId;
		QByteArray serviceId;
		QString serviceName;
		// The result (ReportServiceVersionInstallation), otherwise a stage (ReportServiceVersionInstallationStage)
		bool isResult = false;
		QString stage;
		// Progress of the stage in percent, -1 if it has none
		int progress = -1;
		bool succeeded = false;
		QString message;
	};

	/**
		Report the stage the current update begins to the server (ReportServiceVersionInstallationStage):
		"Download", "Unpack", "Stop", "Copy" or "Start".
		\param progress	Progress of the stage in percent at its beginning (0), -1 for a stage without progress.
	*/
	void ReportStage(const QString& stage, int progress = -1);

	/**
		Set the progress of the current stage in percent (0-100) of the \c doneCount of \c totalCount parts (the
		archives) and report it to the server (the stage again with the new progress) at most once per
		s_progressReportInterval: a change within the interval is reported with the next one, or not at all when
		the next stage begins first.
	*/
	void SetStageProgress(double doneCount, int totalCount);

	/**
		Report the result of the current update to the server (ReportServiceVersionInstallation).
	*/
	void ReportResult(bool succeeded, const QString& message);

	/**
		Whether the current update is reported to the server: the server has sent the ID of its installation.
	*/
	bool IsReported();

	/**
		Queue the report: the reports are sent one after another, in their order. The progress of a stage replaces
		that of the same stage queued last and not sent yet: the server gets the last progress only.
	*/
	void EnqueueReport(const Report& report);

	/**
		Call the function when the reports queued so far have been sent (at once if there are none).
	*/
	void RunAfterReports(const std::function<void()>& function);

	/**
		Send the next queued report; when there are none, call the functions waiting for them.
	*/
	void SendNextReport();

	/**
		Send the report and wait for the answer of the server (in a local event loop of the GQL client).
	*/
	void SendReport(const Report& report);

	/**
		Get the URL of an archive sent by the server (see the class description) and the name of its file.
	*/
	bool ResolveArchiveUrl(const QString& urlText, QUrl& url, QString& fileName, QString& errorMessage) const;

	/**
		Stop the running download and remove its unfinished file.
	*/
	void AbortDownload();

	/**
		Start the install script with the folder of the service as its argument (see the class description).
	*/
	bool StartInstallScript(const QString& scriptPath, QString& errorMessage);

	/**
		The files of the folder of the service the content of \c sourceFolder (the unpacked archive, without the
		install scripts) replaces: the existing ones.
	*/
	QStringList GetReplacedFiles(const QString& sourceFolder) const;

	/**
		Stop the processes using the replaced files (IServiceController::StopFileUsers), again and again until no
		one is left, then run the install script; the update fails if they do not end within the stop timeout.
	*/
	void ReleaseReplacedFiles();

	/**
		Run the install script of the archive being installed.
	*/
	void RunInstallScript();

	/**
		Check that the install script has replaced the files: a file in use is renamed to "<file>.old" by it, the
		process using it runs the old one.
		\param notReplacedFiles	Set to the files still in use by another process than the agent (relative paths).
		\param agentFiles		Set to the files the agent itself uses: it uses the new ones after its restart.
	*/
	void CheckReplacedFiles(QStringList& notReplacedFiles, QStringList& agentFiles);

	/**
		Start the other services of the agent stopped because they used the replaced files.
	*/
	void StartStoppedServices();

	/**
		Start the processes ended because they ran a replaced executable again, with their commands (a process
		run from "<file>.old" of an earlier update runs the new file). Also after a failed update: they were
		ended by it. A process whose command is not known, or of another user, is not started (a warning).
	*/
	void StartEndedProcesses();

	/**
		Stop the running install script.
	*/
	void AbortInstallScript();

	/**
		Set the version of the service in the service collection.
	*/
	bool SetServiceVersion(const QByteArray& serviceId, const QString& version) const;

	/**
		Remove the temporary folder of the current update.
	*/
	void RemoveWorkFolder();

	bool IsServiceStopped(const QByteArray& serviceId) const;

	/**
		Whether the name is the name of an archive (*.zip) without a path.
	*/
	static bool IsArchiveFileName(const QString& fileName);

	/**
		Whether the host is a loopback or unspecified address ("localhost", "127.0.0.1", "0.0.0.0", "::" ...).
	*/
	static bool IsLocalHost(const QString& host);

	/**
		Get the name of the install script of the system: "Install.bat" on Windows, "Install.sh" otherwise.
	*/
	static QString GetInstallScriptName();

	/**
		Find the install script in the unpacked archive: the one nearest to the root of the folder (the case
		of the name is ignored). Empty if there is none.
	*/
	static QString FindInstallScript(const QString& folder);

	/**
		Get the last lines of the output of a script, for the log.
	*/
	static QString GetOutputTail(const QByteArray& output, int maxLineCount);

private:
	I_REF(iprm::ITextParam, m_clientIdCompPtr);
	I_REF(imtclientgql::IGqlClient, m_gqlClientCompPtr);
	I_REF(imtcom::IServerConnectionInterface, m_serverConnectionCompPtr);
	I_REF(imtbase::IObjectCollection, m_serviceCollectionCompPtr);
	I_REF(agentinodata::IServiceController, m_serviceControllerCompPtr);
	I_REF(imtfile::IFileCompression, m_fileCompressionCompPtr);
	I_ATTR(int, m_stopTimeoutAttrPtr);
	I_ATTR(int, m_downloadTimeoutAttrPtr);
	I_ATTR(int, m_installScriptTimeoutAttrPtr);

	// The updates waiting for their turn and the running one (touched on the thread of the component only)
	QList<Update> m_pendingUpdates;
	Update m_currentUpdate;
	bool m_isUpdateRunning = false;

	// The running download (on the thread of the component)
	QNetworkAccessManager* m_networkManagerPtr = nullptr;
	QPointer<QNetworkReply> m_downloadReplyPtr;
	QFile m_downloadFile;
	QString m_downloadError;
	// The redirects followed by the download of the current archive
	int m_downloadRedirectCount = 0;

	// The running install script (on the thread of the component)
	QPointer<QProcess> m_scriptProcessPtr;
	QString m_scriptPath;
	QByteArray m_scriptOutput;
	QTimer* m_scriptTimerPtr = nullptr;

	// The reports waiting to be sent to the server, the one being sent, and the steps of the update waiting
	// for them (on the thread of the component)
	QList<Report> m_reports;
	bool m_isReporting = false;
	QList<std::function<void()>> m_afterReportsFunctions;

	// The services being updated or waiting for it (StartServiceVersionUpdate is called on the GQL worker threads)
	mutable QMutex m_servicesMutex;
	QSet<QByteArray> m_updatedServices;
};


} // namespace agentgql


