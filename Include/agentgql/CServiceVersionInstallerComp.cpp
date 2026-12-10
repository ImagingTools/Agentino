// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CServiceVersionInstallerComp.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Updates.h>


// Qt includes
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QMutexLocker>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#if QT_CONFIG(ssl)
#include <QtNetwork/QSslError>
#endif

// ImtCore includes
#include <imtclientgql/TClientRequestManagerCompWrap.h>
#include <imtgql/CGqlContext.h>
#include <imtgql/CGqlRequest.h>

// Agentino includes
#include <agentinodata/CServiceInfo.h>
#include <agentinodata/IServiceInfo.h>


#undef StartService


namespace agentgql
{


// Temporary folder of an update, in the temporary folder of the system (XXXXXX: a unique part).
static const QString s_workFolderTemplate = QStringLiteral("agentino-update-XXXXXX");

// Folder an archive is unpacked into, in the temporary folder of the update ("archive-1", "archive-2" ...).
static const QString s_unpackFolderPrefix = QStringLiteral("archive-");

// Suffix of a file being downloaded.
static const QString s_partialFileSuffix = QStringLiteral(".part");

// Suffix of the archives of a version.
static const QString s_archiveSuffix = QStringLiteral(".zip");

// Interval of the checks whether a stopped service has ended.
static const int s_stopCheckInterval = 500;

// Output of an install script kept for the log (the last bytes).
static const int s_maxScriptOutputSize = 256 * 1024;

// Lines of the output of an install script shown in the error of a failed update.
static const int s_scriptErrorLineCount = 20;

// Suffix the install scripts give a file of the service in use (Docs/ServiceUpdateScripts/Install.bat).
static const QString s_oldFileSuffix = QStringLiteral(".old");

// Redirects a download of an archive may follow (the server redirects the archives of the version repository).
static const int s_maxDownloadRedirects = 5;

// Stages of an update reported to the server (ServiceVersionInstallation.stage of Updates.sdl), in this order.
static const QString s_stageDownload = QStringLiteral("Download");
static const QString s_stageUnpack = QStringLiteral("Unpack");
static const QString s_stageStop = QStringLiteral("Stop");
static const QString s_stageCopy = QStringLiteral("Copy");
static const QString s_stageStart = QStringLiteral("Start");

// The shortest time in milliseconds between two reports of the progress of a stage: the server is not flooded by
// the progress of a fast download.
static const int s_progressReportInterval = 1000;

// The end of a cancelled update (CancelServiceVersionUpdate), reported to the server and to the log.
static const QString s_cancelledMessage = QStringLiteral("The update was cancelled");


// reimplemented (IServiceVersionInstaller)

bool CServiceVersionInstallerComp::StartServiceVersionUpdate(
			const QByteArray& serviceId,
			const QString& version,
			const QStringList& archiveUrls,
			const QByteArray& installationId,
			QString& errorMessage)
{
	if (!m_serviceCollectionCompPtr.IsValid() || !m_serviceControllerCompPtr.IsValid() || !m_fileCompressionCompPtr.IsValid()){
		errorMessage = QStringLiteral("Component references 'ServiceCollection', 'ServiceController' or 'FileCompression' were not set");

		return false;
	}

	if (serviceId.isEmpty() || version.trimmed().isEmpty()){
		errorMessage = QStringLiteral("The service or the version is not set");

		return false;
	}

	if (archiveUrls.isEmpty()){
		errorMessage = QStringLiteral("The URLs of the archives of the version are not set");

		return false;
	}

	imtbase::IObjectCollection::DataPtr serviceDataPtr;
	const agentinodata::IServiceInfo* serviceInfoPtr = nullptr;
	if (m_serviceCollectionCompPtr->GetObjectData(serviceId, serviceDataPtr)){
		serviceInfoPtr = dynamic_cast<const agentinodata::IServiceInfo*>(serviceDataPtr.GetPtr());
	}

	if (serviceInfoPtr == nullptr){
		errorMessage = QStringLiteral("The service '%1' does not exist").arg(QString::fromUtf8(serviceId));

		return false;
	}

	// The install scripts copy the archives into the folder of the executable of the service ("Path" of the service).
	const QString servicePath = QString::fromUtf8(serviceInfoPtr->GetServicePath());
	if (servicePath.isEmpty()){
		errorMessage = QStringLiteral("The service '%1' has no path").arg(serviceInfoPtr->GetServiceName());

		return false;
	}

	const QFileInfo serviceFileInfo(servicePath);
	if (!serviceFileInfo.absoluteDir().exists()){
		errorMessage = QStringLiteral("The folder '%1' of the service '%2' does not exist")
					.arg(QDir::toNativeSeparators(serviceFileInfo.absolutePath()), serviceInfoPtr->GetServiceName());

		return false;
	}

	Update update;
	update.serviceId = serviceId;
	update.serviceName = serviceInfoPtr->GetServiceName().isEmpty() ? QString::fromUtf8(serviceId) : serviceInfoPtr->GetServiceName();
	update.version = version.trimmed();
	update.installationId = installationId;
	update.serviceFolder = QDir::cleanPath(serviceFileInfo.absolutePath());

	QSet<QString> fileNames;
	QStringList urlTexts;
	for (const QString& urlText : archiveUrls){
		Archive archive;
		if (!ResolveArchiveUrl(urlText, archive.url, archive.fileName, errorMessage)){
			return false;
		}

		// Two archives of the same name would be downloaded into the same file.
		const QString fileNameKey = archive.fileName.toLower();
		if (fileNames.contains(fileNameKey)){
			errorMessage = QStringLiteral("The archive '%1' is given twice").arg(archive.fileName);

			return false;
		}

		fileNames.insert(fileNameKey);

		update.archives << archive;

		urlTexts << archive.url.toDisplayString();
	}

	{
		QMutexLocker locker(&m_servicesMutex);
		if (m_updatedServices.contains(serviceId)){
			errorMessage = QStringLiteral("The service '%1' is being updated already").arg(update.serviceName);

			return false;
		}

		m_updatedServices.insert(serviceId);
	}

	// The updates run on the thread of this component.
	const bool queued = QMetaObject::invokeMethod(
				this,
				[this, update](){
					m_pendingUpdates.append(update);

					StartNextUpdate();
				},
				Qt::QueuedConnection);
	if (!queued){
		QMutexLocker locker(&m_servicesMutex);
		m_updatedServices.remove(serviceId);

		errorMessage = QStringLiteral("Unable to queue the update of the service '%1'").arg(update.serviceName);

		return false;
	}

	SendInfoMessage(
				0,
				QStringLiteral("Update of the service '%1' to the version '%2' started, archives: %3")
							.arg(update.serviceName, update.version, urlTexts.join(QStringLiteral(", "))),
				"CServiceVersionInstallerComp");

	return true;
}


IServiceVersionInstaller::CancelResult CServiceVersionInstallerComp::CancelServiceVersionUpdate(
			const QByteArray& serviceId,
			const QByteArray& installationId,
			QString& message)
{
	message.clear();

	CancelResult result = CR_NOT_FOUND;
	QString cancelMessage;

	// The updates are touched on the thread of this component only; the request comes on a GQL worker thread and
	// waits for the answer. The thread of the component handles the call between the steps of the update, also
	// while it waits for the server to accept a report (in the local event loop of the GQL client).
	const auto cancel = [this, &serviceId, &installationId, &result, &cancelMessage](){
		result = CancelUpdate(serviceId, installationId, cancelMessage);
	};

	if (QThread::currentThread() == thread()){
		cancel();
	}
	else if (!QMetaObject::invokeMethod(this, cancel, Qt::BlockingQueuedConnection)){
		message = QStringLiteral("Unable to cancel the update of the service '%1'").arg(QString::fromUtf8(serviceId));

		return CR_REFUSED;
	}

	message = cancelMessage;

	return result;
}


// protected methods

// reimplemented (icomp::CComponentBase)

void CServiceVersionInstallerComp::OnComponentDestroyed()
{
	// An unfinished update leaves no file behind.
	AbortDownload();
	AbortInstallScript();

	if (m_isUpdateRunning){
		RemoveWorkFolder();
	}

	BaseClass::OnComponentDestroyed();
}


// private methods

IServiceVersionInstaller::CancelResult CServiceVersionInstallerComp::CancelUpdate(
			const QByteArray& serviceId,
			const QByteArray& installationId,
			QString& message)
{
	// An update waiting for its turn has done nothing yet: it is dropped (it has reported nothing to the server).
	for (int i = 0; i < m_pendingUpdates.count(); ++i){
		const Update& update = m_pendingUpdates[i];
		if (update.serviceId != serviceId || (!installationId.isEmpty() && update.installationId != installationId)){
			continue;
		}

		const QString serviceName = update.serviceName;
		const QString version = update.version;

		m_pendingUpdates.removeAt(i);

		{
			QMutexLocker locker(&m_servicesMutex);
			m_updatedServices.remove(serviceId);
		}

		SendInfoMessage(
					0,
					QStringLiteral("The update of the service '%1' to the version '%2' was cancelled before it began").arg(serviceName, version),
					"CServiceVersionInstallerComp");

		return CR_CANCELLED;
	}

	if (!m_isUpdateRunning
				|| m_currentUpdate.serviceId != serviceId
				|| (!installationId.isEmpty() && m_currentUpdate.installationId != installationId)){
		message = QStringLiteral("No update of the service '%1' is running").arg(QString::fromUtf8(serviceId));

		return CR_NOT_FOUND;
	}

	if (m_currentUpdate.isCancelRequested){
		return CR_CANCELLED;
	}

	// The service is stopped for the copying of the files from the stage "Stop" on: it would be left half replaced.
	const QString& stage = m_currentUpdate.stage;
	if (!stage.isEmpty() && stage != s_stageDownload && stage != s_stageUnpack){
		message = QStringLiteral("The files of the service '%1' are being replaced (the stage '%2'): the update cannot be cancelled any more")
					.arg(m_currentUpdate.serviceName, stage);

		SendWarningMessage(0, QStringLiteral("The cancellation of the update was refused: %1").arg(message), "CServiceVersionInstallerComp");

		return CR_REFUSED;
	}

	m_currentUpdate.isCancelRequested = true;

	SendInfoMessage(
				0,
				QStringLiteral("The update of the service '%1' to the version '%2' is cancelled").arg(m_currentUpdate.serviceName, m_currentUpdate.version),
				"CServiceVersionInstallerComp");

	// A running download is the only step of the update going on (no other one waits): it is aborted and the update
	// ends at once. Otherwise the next step of the update ends it (DownloadNextArchive, UnpackNextArchive).
	if (!m_downloadReplyPtr.isNull()){
		FailUpdate(s_cancelledMessage, false);
	}

	return CR_CANCELLED;
}


bool CServiceVersionInstallerComp::FailIfCancelled()
{
	if (!m_isUpdateRunning || !m_currentUpdate.isCancelRequested){
		return false;
	}

	FailUpdate(s_cancelledMessage, false);

	return true;
}


void CServiceVersionInstallerComp::StartNextUpdate()
{
	if (m_isUpdateRunning || m_pendingUpdates.isEmpty()){
		return;
	}

	m_isUpdateRunning = true;
	m_currentUpdate = m_pendingUpdates.takeFirst();
	m_currentUpdate.downloadIndex = 0;
	m_currentUpdate.installIndex = 0;

	// The temporary folder of the update: the archives are downloaded and unpacked in it.
	QTemporaryDir workDir(QDir(QDir::tempPath()).filePath(s_workFolderTemplate));
	if (!workDir.isValid()){
		FailUpdate(QStringLiteral("Unable to create a temporary folder in '%1': %2").arg(QDir::toNativeSeparators(QDir::tempPath()), workDir.errorString()), false);

		return;
	}

	workDir.setAutoRemove(false);
	m_currentUpdate.workFolder = QDir::cleanPath(workDir.path());

	ReportStage(s_stageDownload, 0);

	QTimer::singleShot(0, this, [this](){ DownloadNextArchive(); });
}


void CServiceVersionInstallerComp::DownloadNextArchive()
{
	if (!m_isUpdateRunning || FailIfCancelled()){
		return;
	}

	// 1. Download the archives into the temporary folder, one after another.
	if (m_currentUpdate.downloadIndex >= m_currentUpdate.archives.count()){
		UnpackArchives();

		return;
	}

	const Archive& archive = m_currentUpdate.archives[m_currentUpdate.downloadIndex];

	// The archive is written under another name until it is complete.
	const QString partialFilePath = QDir(m_currentUpdate.workFolder).filePath(archive.fileName) + s_partialFileSuffix;
	QFile::remove(partialFilePath);

	m_downloadError.clear();
	m_downloadFile.setFileName(partialFilePath);
	if (!m_downloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate)){
		FailUpdate(QStringLiteral("Unable to create the file '%1': %2").arg(QDir::toNativeSeparators(partialFilePath), m_downloadFile.errorString()), false);

		return;
	}

	if (m_networkManagerPtr == nullptr){
		m_networkManagerPtr = new QNetworkAccessManager(this);
	}

	m_downloadRedirectCount = 0;

	RequestArchive(archive.url);
}


void CServiceVersionInstallerComp::RequestArchive(const QUrl& url)
{
	const Archive& archive = m_currentUpdate.archives[m_currentUpdate.downloadIndex];

	QNetworkRequest request(url);

	// The redirects are followed by OnDownloadFinished: the header of the agent must not go to another server.
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

	// The server gives the archives of the versions to the approved agents: the request names the agent.
	// A redirect to another server (the version repository) gets no ID of the agent.
	if (m_clientIdCompPtr.IsValid() && IsSameOrigin(url, archive.url)){
		const QByteArray clientId = m_clientIdCompPtr->GetText().toUtf8();
		if (!clientId.isEmpty()){
			request.setRawHeader(QByteArrayLiteral("clientid"), clientId);
		}
	}

	// The archive is compressed already: it is sent as it is, its length is checked.
	request.setRawHeader(QByteArrayLiteral("Accept-Encoding"), QByteArrayLiteral("identity"));

	const int downloadTimeout = (m_downloadTimeoutAttrPtr.IsValid() && *m_downloadTimeoutAttrPtr > 0) ? *m_downloadTimeoutAttrPtr : 60;
	request.setTransferTimeout(downloadTimeout * 1000);

	QNetworkReply* replyPtr = m_networkManagerPtr->get(request);
	m_downloadReplyPtr = replyPtr;

	connect(replyPtr, &QNetworkReply::readyRead, this, &CServiceVersionInstallerComp::OnDownloadDataReceived);
	connect(replyPtr, &QNetworkReply::downloadProgress, this, &CServiceVersionInstallerComp::OnDownloadProgress);
	connect(replyPtr, &QNetworkReply::finished, this, &CServiceVersionInstallerComp::OnDownloadFinished);

#if QT_CONFIG(ssl)
	// The certificate of the server is not checked, as for the WebSocket connection of the agent (CWebSocketClientComp).
	connect(replyPtr, &QNetworkReply::sslErrors, this, [this, replyPtr](const QList<QSslError>& sslErrors){
		for (const QSslError& sslError : sslErrors){
			// The query of a download link of the repository is its ticket: it is not logged.
			SendWarningMessage(0, QStringLiteral("SSL error of the download '%1': %2").arg(replyPtr->url().toDisplayString(QUrl::RemoveQuery), sslError.errorString()), "CServiceVersionInstallerComp");
		}

		replyPtr->ignoreSslErrors(sslErrors);
	});
#endif
}


void CServiceVersionInstallerComp::OnDownloadDataReceived()
{
	QNetworkReply* replyPtr = m_downloadReplyPtr.data();
	if (replyPtr == nullptr || !m_downloadError.isEmpty()){
		return;
	}

	// The body of an error response is not the archive.
	const QVariant statusCode = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute);
	if (statusCode.isValid() && statusCode.toInt() != 200){
		return;
	}

	const QByteArray data = replyPtr->readAll();
	if (!data.isEmpty() && m_downloadFile.write(data) != data.size()){
		m_downloadError = QStringLiteral("Unable to write the file '%1': %2")
					.arg(QDir::toNativeSeparators(m_downloadFile.fileName()), m_downloadFile.errorString());

		// OnDownloadFinished reports the error.
		replyPtr->abort();
	}
}


void CServiceVersionInstallerComp::OnDownloadProgress(qint64 bytesReceived, qint64 bytesTotal)
{
	QNetworkReply* replyPtr = m_downloadReplyPtr.data();
	if (replyPtr == nullptr || sender() != replyPtr || !m_downloadError.isEmpty()){
		return;
	}

	// The body of a redirect or of an error response is not the archive.
	const QVariant statusCode = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute);
	if (statusCode.isValid() && statusCode.toInt() != 200){
		return;
	}

	// The archives downloaded so far and the received part of the current one.
	double doneCount = m_currentUpdate.downloadIndex;
	if (bytesTotal > 0){
		doneCount += double(qBound<qint64>(0, bytesReceived, bytesTotal)) / double(bytesTotal);
	}

	SetStageProgress(doneCount, int(m_currentUpdate.archives.count()));
}


void CServiceVersionInstallerComp::OnDownloadFinished()
{
	QNetworkReply* replyPtr = m_downloadReplyPtr.data();
	if (replyPtr == nullptr){
		return;
	}

	m_downloadReplyPtr.clear();
	replyPtr->deleteLater();

	const int statusCode = replyPtr->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

	// The download goes on with the target of a redirect: the file is still empty, the body of the redirect is not written.
	QString redirectError;
	if (m_downloadError.isEmpty() && FollowDownloadRedirect(replyPtr, statusCode, redirectError)){
		if (redirectError.isEmpty()){
			return;
		}

		m_downloadError = redirectError;
	}

	// The rest of the data not read by OnDownloadDataReceived.
	if (m_downloadError.isEmpty() && replyPtr->error() == QNetworkReply::NoError && statusCode == 200 && replyPtr->bytesAvailable() > 0){
		const QByteArray data = replyPtr->readAll();
		if (m_downloadFile.write(data) != data.size()){
			m_downloadError = QStringLiteral("Unable to write the file '%1': %2")
						.arg(QDir::toNativeSeparators(m_downloadFile.fileName()), m_downloadFile.errorString());
		}
	}

	const QString partialFilePath = m_downloadFile.fileName();
	m_downloadFile.close();

	const qint64 receivedSize = QFileInfo(partialFilePath).size();

	const Archive archive = m_currentUpdate.archives.value(m_currentUpdate.downloadIndex);
	const QString archivePath = QDir(m_currentUpdate.workFolder).filePath(archive.fileName);

	QString errorMessage = m_downloadError;
	if (errorMessage.isEmpty() && replyPtr->error() != QNetworkReply::NoError){
		errorMessage = (replyPtr->error() == QNetworkReply::OperationCanceledError)
					? QStringLiteral("no data was received within %1 seconds").arg((m_downloadTimeoutAttrPtr.IsValid() && *m_downloadTimeoutAttrPtr > 0) ? *m_downloadTimeoutAttrPtr : 60)
					: replyPtr->errorString();
	}

	if (errorMessage.isEmpty() && statusCode != 200){
		errorMessage = QStringLiteral("the server answered %1 %2")
					.arg(statusCode)
					.arg(replyPtr->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString());
	}

	if (errorMessage.isEmpty()){
		const QVariant contentLength = replyPtr->header(QNetworkRequest::ContentLengthHeader);
		if (contentLength.isValid() && contentLength.toLongLong() != receivedSize){
			errorMessage = QStringLiteral("%1 of %2 bytes received").arg(receivedSize).arg(contentLength.toLongLong());
		}
	}

	if (!errorMessage.isEmpty()){
		QFile::remove(partialFilePath);

		FailUpdate(QStringLiteral("Unable to download the archive '%1': %2").arg(archive.url.toDisplayString(), errorMessage), false);

		return;
	}

	if (!QFile::rename(partialFilePath, archivePath)){
		QFile::remove(partialFilePath);

		FailUpdate(QStringLiteral("Unable to rename the file '%1' to '%2'")
					.arg(QDir::toNativeSeparators(partialFilePath), QDir::toNativeSeparators(archivePath)), false);

		return;
	}

	m_currentUpdate.archivePaths << archivePath;

	SendInfoMessage(
				0,
				QStringLiteral("The archive '%1' of the version '%2' was downloaded into '%3' (%4 bytes)")
							.arg(archive.url.toDisplayString(), m_currentUpdate.version, QDir::toNativeSeparators(archivePath))
							.arg(receivedSize),
				"CServiceVersionInstallerComp");

	m_currentUpdate.downloadIndex++;

	SetStageProgress(m_currentUpdate.downloadIndex, int(m_currentUpdate.archives.count()));

	QTimer::singleShot(0, this, [this](){ DownloadNextArchive(); });
}


bool CServiceVersionInstallerComp::FollowDownloadRedirect(QNetworkReply* replyPtr, int statusCode, QString& errorMessage)
{
	if (statusCode != 301 && statusCode != 302 && statusCode != 303 && statusCode != 307 && statusCode != 308){
		return false;
	}

	const QUrl target = replyPtr->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
	if (!target.isValid() || target.isEmpty()){
		errorMessage = QStringLiteral("the server answered %1 without the target of the redirect").arg(statusCode);

		return true;
	}

	// A relative target is resolved against the URL of the response.
	const QUrl url = replyPtr->url().resolved(target);

	const QString scheme = url.scheme().toLower();
	if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")){
		errorMessage = QStringLiteral("the download is redirected to the unsupported scheme '%1'").arg(url.scheme());

		return true;
	}

	if (replyPtr->url().scheme().toLower() == QStringLiteral("https") && scheme != QStringLiteral("https")){
		errorMessage = QStringLiteral("the download is redirected from HTTPS to HTTP");

		return true;
	}

	if (m_downloadRedirectCount >= s_maxDownloadRedirects){
		errorMessage = QStringLiteral("more than %1 redirects").arg(s_maxDownloadRedirects);

		return true;
	}

	m_downloadRedirectCount++;

	// The query of a download link of the repository is its ticket: it is not logged.
	SendInfoMessage(
				0,
				QStringLiteral("The download of the archive '%1' is redirected to '%2'")
							.arg(m_currentUpdate.archives[m_currentUpdate.downloadIndex].url.toDisplayString(), url.toDisplayString(QUrl::RemoveQuery)),
				"CServiceVersionInstallerComp");

	RequestArchive(url);

	return true;
}


bool CServiceVersionInstallerComp::IsSameOrigin(const QUrl& url1, const QUrl& url2)
{
	const QString scheme1 = url1.scheme().toLower();
	const QString scheme2 = url2.scheme().toLower();
	if (scheme1 != scheme2){
		return false;
	}

	if (url1.host().compare(url2.host(), Qt::CaseInsensitive) != 0){
		return false;
	}

	const int defaultPort = (scheme1 == QStringLiteral("https")) ? 443 : 80;

	return url1.port(defaultPort) == url2.port(defaultPort);
}


void CServiceVersionInstallerComp::StopService()
{
	// 3. Stop the service: the archives are ready to be installed, the service is stopped for the copying only.
	// The service is stopped when the server knows the stage, so its page shows the stage while the service stops.
	ReportStage(s_stageStop);

	RunAfterReports([this](){ StopServiceProcess(); });
}


void CServiceVersionInstallerComp::StopServiceProcess()
{
	// A cancellation is refused from the stage "Stop" on; one accepted before it ends the update here at the latest.
	if (!m_isUpdateRunning || FailIfCancelled()){
		return;
	}

	const QByteArray& serviceId = m_currentUpdate.serviceId;

	// A service started outside the agent is not known to its supervisor: it is taken over to be stopped, otherwise
	// the install scripts would replace the files of the running process (and rename the files in use to *.old).
	m_currentUpdate.wasRunning = false;
	if (IsServiceStopped(serviceId)){
		bool isAdopted = false;
		if (!TakeOverExternalProcess(isAdopted)){
			return;
		}
	}

	m_currentUpdate.wasRunning = !IsServiceStopped(serviceId);
	if (m_currentUpdate.wasRunning){
		if (!m_serviceControllerCompPtr->StopService(serviceId) && !IsServiceStopped(serviceId)){
			FailUpdate(QStringLiteral("Unable to stop the service"), false);

			return;
		}
	}

	m_currentUpdate.stopTimeout = (m_stopTimeoutAttrPtr.IsValid() && *m_stopTimeoutAttrPtr > 0) ? *m_stopTimeoutAttrPtr : 60;
	m_currentUpdate.stopDeadline = QDeadlineTimer(qint64(m_currentUpdate.stopTimeout) * 1000);

	CheckServiceStopped();
}


void CServiceVersionInstallerComp::CheckServiceStopped()
{
	const QByteArray& serviceId = m_currentUpdate.serviceId;

	if (IsServiceStopped(serviceId)){
		// One more process of the executable of the service (started outside the agent, or left by its start script)
		// is stopped as well: the files are replaced when no process of them runs.
		bool isAdopted = false;
		if (!TakeOverExternalProcess(isAdopted)){
			return;
		}

		if (!isAdopted){
			// 4. The install scripts copy the content of the archives into the folder of the service. They run when
			// the server knows the stage.
			ReportStage(s_stageCopy, 0);

			m_currentUpdate.installIndex = 0;

			RunAfterReports([this](){ InstallNextArchive(); });

			return;
		}

		m_currentUpdate.wasRunning = true;

		if (!m_serviceControllerCompPtr->StopService(serviceId) && !IsServiceStopped(serviceId)){
			FailUpdate(QStringLiteral("Unable to stop the service"), true);

			return;
		}
	}

	if (m_currentUpdate.stopDeadline.hasExpired()){
		FailUpdate(QStringLiteral("The service did not stop within %1 seconds").arg(m_currentUpdate.stopTimeout), true);

		return;
	}

	QTimer::singleShot(s_stopCheckInterval, this, [this](){ CheckServiceStopped(); });
}


bool CServiceVersionInstallerComp::TakeOverExternalProcess(bool& isAdopted)
{
	isAdopted = false;

	QString errorMessage;
	if (!m_serviceControllerCompPtr->AdoptExternalProcess(m_currentUpdate.serviceId, isAdopted, errorMessage)){
		FailUpdate(QStringLiteral("The service runs outside Agentino and cannot be stopped: %1").arg(errorMessage), m_currentUpdate.wasRunning);

		return false;
	}

	if (isAdopted){
		SendWarningMessage(
					0,
					QStringLiteral("The service '%1' runs outside Agentino: it is stopped for the update and started by Agentino after it")
								.arg(m_currentUpdate.serviceName),
					"CServiceVersionInstallerComp");
	}

	return true;
}


void CServiceVersionInstallerComp::UnpackArchives()
{
	// 2. Unpack the archives in the temporary folder while the service still runs: a broken archive or one without
	// an install script fails the update before the service is stopped. The unpacking blocks the thread: it begins
	// when the server knows the stage, so the page of the server shows it while the archives are unpacked.
	ReportStage(s_stageUnpack, 0);

	m_currentUpdate.scriptPaths.clear();

	RunAfterReports([this](){ UnpackNextArchive(); });
}


void CServiceVersionInstallerComp::UnpackNextArchive()
{
	if (!m_isUpdateRunning || FailIfCancelled()){
		return;
	}

	// The archive being unpacked: the one after those unpacked so far.
	const int archiveIndex = int(m_currentUpdate.scriptPaths.count());
	if (archiveIndex >= m_currentUpdate.archivePaths.count()){
		StopService();

		return;
	}

	const QString archivePath = m_currentUpdate.archivePaths[archiveIndex];
	const QString unpackFolder = QDir(m_currentUpdate.workFolder).filePath(s_unpackFolderPrefix + QString::number(archiveIndex + 1));

	QDir(unpackFolder).removeRecursively();
	if (!QDir().mkpath(unpackFolder)){
		FailUpdate(QStringLiteral("Unable to create the folder '%1'").arg(QDir::toNativeSeparators(unpackFolder)), false);

		return;
	}

	if (!m_fileCompressionCompPtr->DecompressFolder(archivePath, unpackFolder)){
		FailUpdate(QStringLiteral("Unable to unpack the archive '%1'").arg(QDir::toNativeSeparators(archivePath)), false);

		return;
	}

	// The install script of the archive copies its content into the folder of the service.
	const QString scriptPath = FindInstallScript(unpackFolder);
	if (scriptPath.isEmpty()){
		FailUpdate(QStringLiteral("The archive '%1' has no install script '%2'")
					.arg(QFileInfo(archivePath).fileName(), GetInstallScriptName()), false);

		return;
	}

	m_currentUpdate.scriptPaths << scriptPath;

	SetStageProgress(double(m_currentUpdate.scriptPaths.count()), int(m_currentUpdate.archivePaths.count()));

	SendInfoMessage(
				0,
				QStringLiteral("The archive '%1' was unpacked into '%2'")
							.arg(QFileInfo(archivePath).fileName(), QDir::toNativeSeparators(unpackFolder)),
				"CServiceVersionInstallerComp");

	// The next archive is unpacked in the next turn of the event loop: the thread is not blocked by all of them at once.
	QTimer::singleShot(0, this, [this](){ UnpackNextArchive(); });
}


void CServiceVersionInstallerComp::InstallNextArchive()
{
	if (!m_isUpdateRunning){
		return;
	}

	if (m_currentUpdate.installIndex >= m_currentUpdate.scriptPaths.count()){
		CompleteInstallation();

		return;
	}

	const QString scriptPath = m_currentUpdate.scriptPaths[m_currentUpdate.installIndex];

	SendInfoMessage(
				0,
				QStringLiteral("The install script '%1' of the archive '%2' installs the version '%3' into '%4'")
							.arg(QDir::toNativeSeparators(scriptPath), QFileInfo(m_currentUpdate.archivePaths[m_currentUpdate.installIndex]).fileName(),
								 m_currentUpdate.version, QDir::toNativeSeparators(m_currentUpdate.serviceFolder)),
				"CServiceVersionInstallerComp");

	// The install script copies the content of the archive into the folder of the service. The processes using
	// the files it replaces are stopped first: a file in use is not replaced.
	m_currentUpdate.scriptPath = scriptPath;
	m_currentUpdate.replacedFiles = GetReplacedFiles(QFileInfo(scriptPath).absolutePath());

	// The "<file>.old" of an earlier update: a process using one of them runs the old file.
	m_currentUpdate.releasedFiles = m_currentUpdate.replacedFiles;
	for (const QString& filePath : m_currentUpdate.replacedFiles){
		const QString oldFilePath = filePath + s_oldFileSuffix;
		if (QFileInfo(oldFilePath).isFile()){
			m_currentUpdate.releasedFiles << oldFilePath;
		}
	}

	m_currentUpdate.releaseDeadline = QDeadlineTimer(qint64(m_currentUpdate.stopTimeout) * 1000);
	m_currentUpdate.isReleaseReported = false;

	ReleaseReplacedFiles();
}


void CServiceVersionInstallerComp::ReleaseReplacedFiles()
{
	if (!m_isUpdateRunning){
		return;
	}

	// The processes that have not ended within the first half of the time are killed.
	const bool force = m_currentUpdate.releaseDeadline.remainingTime() < qint64(m_currentUpdate.stopTimeout) * 500;

	QList<QByteArray> stoppedServiceIds;
	QStringList agentFilePaths;
	QStringList remainingProcesses;
	QList<agentinodata::IProcessHost::ProcessCommand> endedExecutables;
	QString errorMessage;
	if (!m_serviceControllerCompPtr->StopFileUsers(m_currentUpdate.releasedFiles, force, stoppedServiceIds, agentFilePaths, remainingProcesses, endedExecutables, errorMessage)){
		FailUpdate(QStringLiteral("Unable to stop the processes using the files of the service: %1").arg(errorMessage), m_currentUpdate.wasRunning);

		return;
	}

	for (const QByteArray& serviceId : stoppedServiceIds){
		if (serviceId != m_currentUpdate.serviceId && !m_currentUpdate.stoppedServiceIds.contains(serviceId)){
			m_currentUpdate.stoppedServiceIds << serviceId;
		}
	}

	// A process being ended is given by every call until it has ended: its command read first is kept.
	for (const agentinodata::IProcessHost::ProcessCommand& command : std::as_const(endedExecutables)){
		bool isKnown = false;
		for (const agentinodata::IProcessHost::ProcessCommand& endedProcess : std::as_const(m_currentUpdate.endedProcesses)){
			if (endedProcess.pid == command.pid){
				isKnown = true;
				break;
			}
		}

		if (!isKnown){
			m_currentUpdate.endedProcesses << command;
		}
	}

	for (const QString& filePath : agentFilePaths){
		if (!m_currentUpdate.agentFilePaths.contains(filePath)){
			m_currentUpdate.agentFilePaths << filePath;
		}
	}

	if (remainingProcesses.isEmpty()){
		// The "<file>.old" of an earlier update are not used any more (except by the agent): they are removed. The
		// ones left are not counted as renamed by the script.
		m_currentUpdate.oldFilesBefore.clear();
		for (const QString& filePath : m_currentUpdate.replacedFiles){
			const QString oldFilePath = filePath + s_oldFileSuffix;
			if (QFileInfo::exists(oldFilePath) && !QFile::remove(oldFilePath)){
				m_currentUpdate.oldFilesBefore.insert(oldFilePath);
			}
		}

		RunInstallScript();

		return;
	}

	if (!m_currentUpdate.isReleaseReported){
		m_currentUpdate.isReleaseReported = true;

		SendWarningMessage(
					0,
					QStringLiteral("The files of the service '%1' are used by the processes %2: they are stopped")
								.arg(m_currentUpdate.serviceName, remainingProcesses.join(QStringLiteral(", "))),
					"CServiceVersionInstallerComp");
	}

	if (m_currentUpdate.releaseDeadline.hasExpired()){
		FailUpdate(
					QStringLiteral("The files of the service are used by the processes that have not ended within %1 seconds: %2")
								.arg(m_currentUpdate.stopTimeout)
								.arg(remainingProcesses.join(QStringLiteral("; "))),
					m_currentUpdate.wasRunning);

		return;
	}

	QTimer::singleShot(s_stopCheckInterval, this, [this](){ ReleaseReplacedFiles(); });
}


void CServiceVersionInstallerComp::RunInstallScript()
{
	QString errorMessage;
	if (!StartInstallScript(m_currentUpdate.scriptPath, errorMessage)){
		FailUpdate(errorMessage, m_currentUpdate.wasRunning);
	}
}


void CServiceVersionInstallerComp::OnInstallScriptOutput()
{
	QProcess* processPtr = m_scriptProcessPtr.data();
	if (processPtr == nullptr){
		return;
	}

	m_scriptOutput += processPtr->readAll();

	// The last part of a long output is kept.
	if (m_scriptOutput.size() > s_maxScriptOutputSize){
		m_scriptOutput = m_scriptOutput.right(s_maxScriptOutputSize);
	}
}


void CServiceVersionInstallerComp::OnInstallScriptFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	QProcess* processPtr = m_scriptProcessPtr.data();
	if (processPtr == nullptr){
		return;
	}

	OnInstallScriptOutput();

	m_scriptProcessPtr.clear();
	processPtr->deleteLater();

	if (m_scriptTimerPtr != nullptr){
		m_scriptTimerPtr->stop();
	}

	const QString output = GetOutputTail(m_scriptOutput, s_scriptErrorLineCount);
	m_scriptOutput.clear();

	if (exitStatus != QProcess::NormalExit || exitCode != 0){
		const QString reason = (exitStatus != QProcess::NormalExit)
					? QStringLiteral("the script has crashed")
					: QStringLiteral("the script has ended with the exit code %1").arg(exitCode);

		FailUpdate(
					QStringLiteral("The install script '%1' failed: %2%3")
								.arg(QDir::toNativeSeparators(m_scriptPath), reason, output.isEmpty() ? QString() : QStringLiteral(". Output:\n") + output),
					m_currentUpdate.wasRunning);

		return;
	}

	SendInfoMessage(
				0,
				QStringLiteral("The install script '%1' has ended%2")
							.arg(QDir::toNativeSeparators(m_scriptPath), output.isEmpty() ? QString() : QStringLiteral(". Output:\n") + output),
				"CServiceVersionInstallerComp");

	// A file in use is renamed to "<file>.old" by the script: the process using it runs the old file.
	QStringList notReplacedFiles;
	QStringList agentFiles;
	CheckReplacedFiles(notReplacedFiles, agentFiles);

	if (!agentFiles.isEmpty()){
		SendWarningMessage(
					0,
					QStringLiteral("The files of the service '%1' loaded by the agent were renamed to *%2 and replaced: the agent uses the new ones after its restart: %3")
								.arg(m_currentUpdate.serviceName, s_oldFileSuffix, agentFiles.join(QStringLiteral(", "))),
					"CServiceVersionInstallerComp");
	}

	if (!notReplacedFiles.isEmpty()){
		FailUpdate(
					QStringLiteral("Not all files were replaced: these files are in use by other processes (renamed to *%1): %2")
								.arg(s_oldFileSuffix, notReplacedFiles.join(QStringLiteral(", "))),
					m_currentUpdate.wasRunning);

		return;
	}

	m_currentUpdate.installIndex++;

	SetStageProgress(m_currentUpdate.installIndex, int(m_currentUpdate.scriptPaths.count()));

	QTimer::singleShot(0, this, [this](){ InstallNextArchive(); });
}


void CServiceVersionInstallerComp::CompleteInstallation()
{
	// A service that did not run before the update is not started: the update is complete without the stage "Start".
	if (!m_currentUpdate.wasRunning){
		StartUpdatedService();

		return;
	}

	// 5. Start the service when the server knows the stage, so its page shows the stage while the service starts.
	ReportStage(s_stageStart);

	RunAfterReports([this](){ StartUpdatedService(); });
}


void CServiceVersionInstallerComp::StartUpdatedService()
{
	if (!m_isUpdateRunning){
		return;
	}

	// The service runs after the update only if it ran before it.
	const bool isStarted = !m_currentUpdate.wasRunning || m_serviceControllerCompPtr->StartService(m_currentUpdate.serviceId);
	if (!isStarted){
		SendErrorMessage(
					0,
					QStringLiteral("The service '%1' was updated to the version '%2', but it cannot be started")
								.arg(m_currentUpdate.serviceName, m_currentUpdate.version),
					"CServiceVersionInstallerComp");
	}

	StartStoppedServices();
	StartEndedProcesses();

	// 6. Remove the temporary folder (what the install scripts have left of it).
	RemoveWorkFolder();

	// The version is installed: the server counts the installation by the version of the service.
	if (!SetServiceVersion(m_currentUpdate.serviceId, m_currentUpdate.version)){
		SendWarningMessage(
					0,
					QStringLiteral("Unable to set the version '%1' of the service '%2'").arg(m_currentUpdate.version, m_currentUpdate.serviceName),
					"CServiceVersionInstallerComp");
	}

	if (isStarted){
		SendInfoMessage(
					0,
					m_currentUpdate.wasRunning
								? QStringLiteral("The service '%1' was updated to the version '%2'").arg(m_currentUpdate.serviceName, m_currentUpdate.version)
								: QStringLiteral("The service '%1' was updated to the version '%2'; it did not run before the update and is not started")
											.arg(m_currentUpdate.serviceName, m_currentUpdate.version),
					"CServiceVersionInstallerComp");
	}

	ReportResult(isStarted, isStarted ? QString() : QStringLiteral("The service was updated, but it cannot be started"));

	FinishUpdate();
}


void CServiceVersionInstallerComp::FailUpdate(const QString& errorMessage, bool restartService)
{
	SendErrorMessage(
				0,
				QStringLiteral("Unable to update the service '%1' to the version '%2'. Error: %3")
							.arg(m_currentUpdate.serviceName, m_currentUpdate.version, errorMessage),
				"CServiceVersionInstallerComp");

	AbortDownload();
	AbortInstallScript();
	RemoveWorkFolder();

	// The service stopped for the update runs again.
	if (restartService && IsServiceStopped(m_currentUpdate.serviceId)){
		if (!m_serviceControllerCompPtr->StartService(m_currentUpdate.serviceId)){
			SendErrorMessage(
						0,
						QStringLiteral("Unable to start the service '%1' again").arg(m_currentUpdate.serviceName),
						"CServiceVersionInstallerComp");
		}
	}

	StartStoppedServices();
	StartEndedProcesses();

	ReportResult(false, errorMessage);

	FinishUpdate();
}


void CServiceVersionInstallerComp::ReportStage(const QString& stage, int progress)
{
	// The stage decides whether the update can be cancelled (CancelUpdate), reported or not.
	m_currentUpdate.stage = stage;
	m_currentUpdate.progress = progress;
	m_currentUpdate.reportedProgress = progress;
	m_currentUpdate.progressReportTimer.start();

	if (!IsReported()){
		return;
	}

	Report report;
	report.installationId = m_currentUpdate.installationId;
	report.serviceId = m_currentUpdate.serviceId;
	report.serviceName = m_currentUpdate.serviceName;
	report.stage = stage;
	report.progress = progress;

	EnqueueReport(report);
}


void CServiceVersionInstallerComp::SetStageProgress(double doneCount, int totalCount)
{
	// A stage without progress, or nothing to count.
	if (m_currentUpdate.progress < 0 || totalCount <= 0){
		return;
	}

	const int progress = qBound(0, int(doneCount * 100.0 / totalCount), 100);
	m_currentUpdate.progress = progress;

	if (progress == m_currentUpdate.reportedProgress || m_currentUpdate.progressReportTimer.elapsed() < s_progressReportInterval){
		return;
	}

	// The progress is not reported, as the stages (IsReported warns once per stage, not on every change).
	if (m_currentUpdate.installationId.isEmpty() || !m_gqlClientCompPtr.IsValid()){
		return;
	}

	m_currentUpdate.reportedProgress = progress;
	m_currentUpdate.progressReportTimer.start();

	Report report;
	report.installationId = m_currentUpdate.installationId;
	report.serviceId = m_currentUpdate.serviceId;
	report.serviceName = m_currentUpdate.serviceName;
	report.stage = m_currentUpdate.stage;
	report.progress = progress;

	EnqueueReport(report);
}


void CServiceVersionInstallerComp::ReportResult(bool succeeded, const QString& message)
{
	if (!IsReported()){
		return;
	}

	Report report;
	report.installationId = m_currentUpdate.installationId;
	report.serviceId = m_currentUpdate.serviceId;
	report.serviceName = m_currentUpdate.serviceName;
	report.isResult = true;
	report.succeeded = succeeded;
	report.message = message;

	EnqueueReport(report);
}


bool CServiceVersionInstallerComp::IsReported()
{
	if (m_currentUpdate.installationId.isEmpty()){
		return false;
	}

	if (!m_gqlClientCompPtr.IsValid()){
		SendWarningMessage(0, QStringLiteral("The update is not reported to the server: component reference 'GqlClient' was not set"), "CServiceVersionInstallerComp");

		return false;
	}

	return true;
}


void CServiceVersionInstallerComp::EnqueueReport(const Report& report)
{
	// The progress of the stage queued last and not sent yet: the server gets the last progress only.
	if (!report.isResult && !m_reports.isEmpty()){
		Report& lastReport = m_reports.last();
		if (!lastReport.isResult
					&& lastReport.installationId == report.installationId
					&& lastReport.serviceId == report.serviceId
					&& lastReport.stage == report.stage){
			lastReport.progress = report.progress;

			return;
		}
	}

	m_reports.append(report);

	// Sent after the current signal handler: SendRequest waits for the answer in a local event loop.
	if (!m_isReporting){
		QTimer::singleShot(0, this, [this](){ SendNextReport(); });
	}
}


void CServiceVersionInstallerComp::RunAfterReports(const std::function<void()>& function)
{
	if (!m_isReporting && m_reports.isEmpty()){
		QTimer::singleShot(0, this, function);

		return;
	}

	m_afterReportsFunctions.append(function);
}


void CServiceVersionInstallerComp::SendNextReport()
{
	// A report is being sent (this is called from the local event loop of its request): the next one
	// is sent when it has been answered.
	if (m_isReporting){
		return;
	}

	if (m_reports.isEmpty()){
		// Everything reported so far is known to the server: the steps waiting for it go on.
		const QList<std::function<void()>> functions = m_afterReportsFunctions;
		m_afterReportsFunctions.clear();

		for (const std::function<void()>& function : functions){
			function();
		}

		return;
	}

	m_isReporting = true;

	const Report report = m_reports.takeFirst();
	SendReport(report);

	m_isReporting = false;

	QTimer::singleShot(0, this, [this](){ SendNextReport(); });
}


void CServiceVersionInstallerComp::SendReport(const Report& report)
{
	const QByteArray clientId = m_clientIdCompPtr.IsValid() ? m_clientIdCompPtr->GetText().toUtf8() : QByteArray();

	imtgql::CGqlRequest* gqlRequestPtr = new imtgql::CGqlRequest(imtgql::IGqlRequest::RT_MUTATION);
	imtclientgql::IGqlClient::GqlRequestPtr requestPtr(gqlRequestPtr);

	// The server accepts the reports on the installations on the services of the agent that sends them.
	if (!clientId.isEmpty()){
		imtgql::CGqlContext* gqlContextPtr = new imtgql::CGqlContext();
		imtgql::IGqlContext::Headers headers;
		headers.insert(QByteArrayLiteral("clientid"), clientId);
		gqlContextPtr->SetHeaders(headers);
		gqlRequestPtr->SetGqlContext(gqlContextPtr);
	}

	QByteArray commandId;
	bool isRequestCreated = false;
	if (report.isResult){
		commandId = sdl::V1_0::agentino::CReportServiceVersionInstallationGqlRequest::GetCommandId();

		sdl::V1_0::agentino::ReportServiceVersionInstallationRequestArguments arguments;
		arguments.input.emplace();
		arguments.input->installationId = report.installationId;
		arguments.input->serviceId = report.serviceId;
		arguments.input->succeeded = report.succeeded;
		if (!report.message.isEmpty()){
			arguments.input->message = report.message;
		}

		isRequestCreated = sdl::V1_0::agentino::CReportServiceVersionInstallationGqlRequest::SetupGqlRequest(*gqlRequestPtr, arguments);
	}
	else{
		commandId = sdl::V1_0::agentino::CReportServiceVersionInstallationStageGqlRequest::GetCommandId();

		sdl::V1_0::agentino::ReportServiceVersionInstallationStageRequestArguments arguments;
		arguments.input.emplace();
		arguments.input->installationId = report.installationId;
		arguments.input->serviceId = report.serviceId;
		arguments.input->stage = report.stage;
		if (report.progress >= 0){
			arguments.input->progress = report.progress;
		}

		isRequestCreated = sdl::V1_0::agentino::CReportServiceVersionInstallationStageGqlRequest::SetupGqlRequest(*gqlRequestPtr, arguments);
	}

	if (!isRequestCreated){
		SendErrorMessage(0, QStringLiteral("Unable to create the request '%1'").arg(QString::fromUtf8(commandId)), "CServiceVersionInstallerComp");

		return;
	}

	gqlRequestPtr->AddSimpleField(QByteArrayLiteral("accepted"));

	const imtclientgql::IGqlClient::GqlModelResult<sdl::V1_0::agentino::CServiceVersionInstallationReportResponse> result =
				imtclientgql::CClientRequestModelHelpers::ParseModelResult<sdl::V1_0::agentino::CServiceVersionInstallationReportResponse>(
							m_gqlClientCompPtr->SendRequest(requestPtr),
							commandId);
	if (!result || !result.model.accepted.has_value() || !*result.model.accepted){
		const QString reason = result.errorMessage.isEmpty() ? QStringLiteral("unknown installation") : result.errorMessage;

		SendWarningMessage(
					0,
					report.isResult
								? QStringLiteral("The result of the update of the service '%1' was not accepted by the server: %2").arg(report.serviceName, reason)
								: QStringLiteral("The stage '%1' of the update of the service '%2' was not accepted by the server: %3").arg(report.stage, report.serviceName, reason),
					"CServiceVersionInstallerComp");
	}
}


void CServiceVersionInstallerComp::FinishUpdate()
{
	{
		QMutexLocker locker(&m_servicesMutex);
		m_updatedServices.remove(m_currentUpdate.serviceId);
	}

	m_currentUpdate = Update();
	m_isUpdateRunning = false;

	StartNextUpdate();
}


bool CServiceVersionInstallerComp::ResolveArchiveUrl(const QString& urlText, QUrl& url, QString& fileName, QString& errorMessage) const
{
	url = QUrl(urlText.trimmed());
	if (urlText.trimmed().isEmpty() || !url.isValid()){
		errorMessage = QStringLiteral("The URL '%1' of an archive is invalid").arg(urlText);

		return false;
	}

	// The HTTP address of the server the agent is connected to.
	QUrl serverUrl;
	if (m_serverConnectionCompPtr.IsValid()){
		if (!m_serverConnectionCompPtr->GetUrl(imtcom::IServerConnectionInterface::PT_HTTP, serverUrl) || serverUrl.host().isEmpty()){
			serverUrl = QUrl();
		}
	}

	if (url.host().isEmpty()){
		// The path of a URL only: the archive is on the server the agent is connected to.
		if (serverUrl.isEmpty()){
			errorMessage = QStringLiteral("The URL '%1' of an archive has no host, and the address of the server is not known").arg(urlText);

			return false;
		}

		QUrl resolvedUrl = serverUrl;
		resolvedUrl.setPath(url.path());
		resolvedUrl.setQuery(url.query());
		url = resolvedUrl;
	}
	else if (IsLocalHost(url.host()) && !serverUrl.isEmpty() && !IsLocalHost(serverUrl.host())){
		// The server knows itself by a local address: it is reached at the address the agent is connected to.
		url.setHost(serverUrl.host());
	}

	const QString scheme = url.scheme().toLower();
	if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")){
		errorMessage = QStringLiteral("The URL '%1' of an archive is not an HTTP URL").arg(urlText);

		return false;
	}

	fileName = url.fileName();
	if (!IsArchiveFileName(fileName)){
		errorMessage = QStringLiteral("The URL '%1' is not the URL of an archive (*.zip)").arg(urlText);

		return false;
	}

	return true;
}


void CServiceVersionInstallerComp::AbortDownload()
{
	QNetworkReply* replyPtr = m_downloadReplyPtr.data();
	m_downloadReplyPtr.clear();

	if (replyPtr != nullptr){
		// No more signals of the download: it is ended here.
		replyPtr->disconnect(this);
		replyPtr->abort();
		replyPtr->deleteLater();
	}

	if (m_downloadFile.isOpen()){
		const QString partialFilePath = m_downloadFile.fileName();
		m_downloadFile.close();

		QFile::remove(partialFilePath);
	}
}


bool CServiceVersionInstallerComp::StartInstallScript(const QString& scriptPath, QString& errorMessage)
{
	const QString nativeScriptPath = QDir::toNativeSeparators(scriptPath);
	const QString nativeServiceFolder = QDir::toNativeSeparators(m_currentUpdate.serviceFolder);

	QProcess* processPtr = new QProcess(this);
	processPtr->setProcessChannelMode(QProcess::MergedChannels);

	// Not the folder of the script: the script removes its folder at the end.
	processPtr->setWorkingDirectory(m_currentUpdate.serviceFolder);

#ifdef Q_OS_WIN
	QString commandProcessor = QProcessEnvironment::systemEnvironment().value(QStringLiteral("ComSpec"));
	if (commandProcessor.isEmpty()){
		commandProcessor = QStringLiteral("cmd.exe");
	}

	// /s: cmd.exe removes the outer quotes only, the quoted paths (with spaces) stay as they are.
	processPtr->setProgram(commandProcessor);
	processPtr->setNativeArguments(QStringLiteral("/d /s /c \"\"%1\" \"%2\"\"").arg(nativeScriptPath, nativeServiceFolder));
#else
	// Run by the shell: the archive may not keep the permission to execute the script.
	processPtr->setProgram(QStringLiteral("/bin/sh"));
	processPtr->setArguments(QStringList() << nativeScriptPath << nativeServiceFolder);
#endif

	connect(processPtr, &QProcess::readyRead, this, &CServiceVersionInstallerComp::OnInstallScriptOutput);
	connect(processPtr, &QProcess::finished, this, &CServiceVersionInstallerComp::OnInstallScriptFinished);

	m_scriptProcessPtr = processPtr;
	m_scriptPath = scriptPath;
	m_scriptOutput.clear();

	processPtr->start();
	if (!processPtr->waitForStarted(30000)){
		errorMessage = QStringLiteral("Unable to start the install script '%1': %2").arg(nativeScriptPath, processPtr->errorString());

		m_scriptProcessPtr.clear();
		processPtr->disconnect(this);
		processPtr->deleteLater();

		return false;
	}

	// The script that does not end in time is stopped: the update fails.
	if (m_scriptTimerPtr == nullptr){
		m_scriptTimerPtr = new QTimer(this);
		m_scriptTimerPtr->setSingleShot(true);

		connect(m_scriptTimerPtr, &QTimer::timeout, this, [this](){
			if (m_scriptProcessPtr.isNull()){
				return;
			}

			const QString output = GetOutputTail(m_scriptOutput, s_scriptErrorLineCount);

			AbortInstallScript();

			FailUpdate(
						QStringLiteral("The install script '%1' did not end within %2 seconds%3")
									.arg(QDir::toNativeSeparators(m_scriptPath))
									.arg(m_scriptTimerPtr->interval() / 1000)
									.arg(output.isEmpty() ? QString() : QStringLiteral(". Output:\n") + output),
						m_currentUpdate.wasRunning);
		});
	}

	const int scriptTimeout = (m_installScriptTimeoutAttrPtr.IsValid() && *m_installScriptTimeoutAttrPtr > 0) ? *m_installScriptTimeoutAttrPtr : 600;
	m_scriptTimerPtr->start(scriptTimeout * 1000);

	return true;
}


void CServiceVersionInstallerComp::AbortInstallScript()
{
	if (m_scriptTimerPtr != nullptr){
		m_scriptTimerPtr->stop();
	}

	QProcess* processPtr = m_scriptProcessPtr.data();
	m_scriptProcessPtr.clear();
	m_scriptOutput.clear();

	if (processPtr != nullptr){
		// No more signals of the script: it is ended here.
		processPtr->disconnect(this);

		if (processPtr->state() != QProcess::NotRunning){
			processPtr->kill();
			processPtr->waitForFinished(5000);
		}

		processPtr->deleteLater();
	}
}


bool CServiceVersionInstallerComp::SetServiceVersion(const QByteArray& serviceId, const QString& version) const
{
	imtbase::IObjectCollection::DataPtr serviceDataPtr;
	if (!m_serviceCollectionCompPtr->GetObjectData(serviceId, serviceDataPtr)){
		return false;
	}

	agentinodata::CServiceInfo* serviceInfoPtr = dynamic_cast<agentinodata::CServiceInfo*>(serviceDataPtr.GetPtr());
	if (serviceInfoPtr == nullptr){
		return false;
	}

	if (serviceInfoPtr->GetServiceVersion() == version){
		return true;
	}

	serviceInfoPtr->SetServiceVersion(version);

	// The change is stored and reported to the server (CAgentServiceCollectionSyncClientComp).
	return m_serviceCollectionCompPtr->SetObjectData(serviceId, *serviceInfoPtr);
}


void CServiceVersionInstallerComp::RemoveWorkFolder()
{
	const QString workFolder = m_currentUpdate.workFolder;
	m_currentUpdate.workFolder.clear();
	m_currentUpdate.archivePaths.clear();
	m_currentUpdate.scriptPaths.clear();

	if (workFolder.isEmpty() || !QFileInfo(workFolder).isDir()){
		return;
	}

	if (!QDir(workFolder).removeRecursively()){
		SendWarningMessage(
					0,
					QStringLiteral("Unable to remove the temporary folder '%1'").arg(QDir::toNativeSeparators(workFolder)),
					"CServiceVersionInstallerComp");
	}
}


QStringList CServiceVersionInstallerComp::GetReplacedFiles(const QString& sourceFolder) const
{
	QStringList filePaths;

	const QDir sourceDir(sourceFolder);
	const QDir serviceDir(m_currentUpdate.serviceFolder);

	QDirIterator iterator(sourceFolder, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (iterator.hasNext()){
		const QString sourcePath = iterator.next();
		const QString relativePath = sourceDir.relativeFilePath(sourcePath);

		// The install scripts next to the content of the archive are not copied.
		if (relativePath.compare(QStringLiteral("Install.bat"), Qt::CaseInsensitive) == 0 ||
					relativePath.compare(QStringLiteral("Install.sh"), Qt::CaseInsensitive) == 0){
			continue;
		}

		const QString targetPath = QDir::cleanPath(serviceDir.filePath(relativePath));
		if (QFileInfo(targetPath).isFile()){
			filePaths << targetPath;
		}
	}

	return filePaths;
}


void CServiceVersionInstallerComp::CheckReplacedFiles(QStringList& notReplacedFiles, QStringList& agentFiles)
{
	notReplacedFiles.clear();
	agentFiles.clear();

	const QDir serviceDir(m_currentUpdate.serviceFolder);

	for (const QString& filePath : m_currentUpdate.replacedFiles){
		const QString oldFilePath = filePath + s_oldFileSuffix;
		if (!QFileInfo::exists(oldFilePath) || m_currentUpdate.oldFilesBefore.contains(oldFilePath)){
			continue;
		}

		// The process using the file has ended meanwhile: the file is replaced.
		if (QFile::remove(oldFilePath)){
			continue;
		}

		const QString relativePath = QDir::toNativeSeparators(serviceDir.relativeFilePath(filePath));
		if (m_currentUpdate.agentFilePaths.contains(filePath)){
			agentFiles << relativePath;
		}
		else{
			notReplacedFiles << relativePath;
		}
	}
}


void CServiceVersionInstallerComp::StartStoppedServices()
{
	const QList<QByteArray> serviceIds = m_currentUpdate.stoppedServiceIds;
	m_currentUpdate.stoppedServiceIds.clear();

	for (const QByteArray& serviceId : serviceIds){
		if (!IsServiceStopped(serviceId)){
			continue;
		}

		if (!m_serviceControllerCompPtr->StartService(serviceId)){
			QString serviceName = m_serviceCollectionCompPtr->GetElementInfo(serviceId, imtbase::ICollectionInfo::EIT_NAME).toString();
			if (serviceName.isEmpty()){
				serviceName = QString::fromUtf8(serviceId);
			}

			SendErrorMessage(
						0,
						QStringLiteral("Unable to start the service '%1' again: it was stopped for the update of the service '%2'")
									.arg(serviceName, m_currentUpdate.serviceName),
						"CServiceVersionInstallerComp");
		}
	}
}


void CServiceVersionInstallerComp::StartEndedProcesses()
{
	const QList<agentinodata::IProcessHost::ProcessCommand> commands = m_currentUpdate.endedProcesses;
	m_currentUpdate.endedProcesses.clear();

#ifdef Q_OS_WIN
	const Qt::CaseSensitivity caseSensitivity = Qt::CaseInsensitive;
#else
	const Qt::CaseSensitivity caseSensitivity = Qt::CaseSensitive;
#endif

	for (agentinodata::IProcessHost::ProcessCommand command : commands){
		const QString processName = QStringLiteral("%1 (PID %2)")
					.arg(QDir::toNativeSeparators(command.program))
					.arg(command.pid);

		if (!command.errorMessage.isEmpty()){
			SendWarningMessage(
						0,
						QStringLiteral("The process %1 ended for the update of the service '%2' is not started again: %3")
									.arg(processName, m_currentUpdate.serviceName, command.errorMessage),
						"CServiceVersionInstallerComp");

			continue;
		}

		// A process of "<file>.old" of an earlier update runs the new file (the old one is removed by the update).
		if (command.program.endsWith(s_oldFileSuffix, caseSensitivity)){
			const QString newProgram = command.program.left(command.program.size() - s_oldFileSuffix.size());
			if (QFileInfo(newProgram).isFile()){
				command.program = newProgram;
			}
		}

		if (!QFileInfo(command.program).isFile()){
			SendWarningMessage(
						0,
						QStringLiteral("The process %1 ended for the update of the service '%2' is not started again: its executable does not exist any more")
									.arg(processName, m_currentUpdate.serviceName),
						"CServiceVersionInstallerComp");

			continue;
		}

		qint64 pid = 0;
		QString errorMessage;
		if (m_serviceControllerCompPtr->StartProcess(command, pid, errorMessage)){
			SendInfoMessage(
						0,
						QStringLiteral("The process %1 ended for the update of the service '%2' was started again (PID %3)")
									.arg(processName, m_currentUpdate.serviceName)
									.arg(pid),
						"CServiceVersionInstallerComp");
		}
		else{
			SendErrorMessage(
						0,
						QStringLiteral("Unable to start the process %1 again: it was ended for the update of the service '%2': %3")
									.arg(processName, m_currentUpdate.serviceName, errorMessage),
						"CServiceVersionInstallerComp");
		}
	}
}


bool CServiceVersionInstallerComp::IsServiceStopped(const QByteArray& serviceId) const
{
	const agentinodata::IServiceStatusInfo::ServiceStatus status = m_serviceControllerCompPtr->GetServiceStatus(serviceId);

	return status != agentinodata::IServiceStatusInfo::SS_RUNNING &&
				status != agentinodata::IServiceStatusInfo::SS_STARTING &&
				status != agentinodata::IServiceStatusInfo::SS_STOPPING;
}


// private static methods

bool CServiceVersionInstallerComp::IsArchiveFileName(const QString& fileName)
{
	if (fileName.length() <= s_archiveSuffix.length() || !fileName.endsWith(s_archiveSuffix, Qt::CaseInsensitive)){
		return false;
	}

	// A name of a file of the folder of the service: no path, no drive.
	return !fileName.contains(QLatin1Char('/')) && !fileName.contains(QLatin1Char('\\')) && !fileName.contains(QLatin1Char(':'));
}


bool CServiceVersionInstallerComp::IsLocalHost(const QString& host)
{
	if (host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0){
		return true;
	}

	const QHostAddress address(host);
	if (address.isNull()){
		return false;
	}

	return address.isLoopback() ||
				address == QHostAddress(QHostAddress::AnyIPv4) ||
				address == QHostAddress(QHostAddress::AnyIPv6);
}


QString CServiceVersionInstallerComp::GetInstallScriptName()
{
#ifdef Q_OS_WIN
	return QStringLiteral("Install.bat");
#else
	return QStringLiteral("Install.sh");
#endif
}


QString CServiceVersionInstallerComp::FindInstallScript(const QString& folder)
{
	const QDir rootDir(folder);

	QString retVal;
	int retValDepth = -1;

	// The name filter ignores the case: "install.sh" is found as well.
	QDirIterator iterator(folder, QStringList() << GetInstallScriptName(), QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (iterator.hasNext()){
		const QString scriptPath = iterator.next();
		const int depth = int(rootDir.relativeFilePath(scriptPath).count(QLatin1Char('/')));

		// The script nearest to the root of the archive (e.g. an archive holding a single folder).
		if (retValDepth < 0 || depth < retValDepth){
			retVal = scriptPath;
			retValDepth = depth;
		}
	}

	return retVal;
}


QString CServiceVersionInstallerComp::GetOutputTail(const QByteArray& output, int maxLineCount)
{
	QStringList lines = QString::fromLocal8Bit(output).split(QRegularExpression(QStringLiteral("\r\n|\r|\n")), Qt::SkipEmptyParts);
	if (lines.count() > maxLineCount){
		lines = lines.mid(lines.count() - maxLineCount);
	}

	return lines.join(QLatin1Char('\n')).trimmed();
}


} // namespace agentgql


