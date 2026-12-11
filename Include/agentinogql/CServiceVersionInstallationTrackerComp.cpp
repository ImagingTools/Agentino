// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceVersionInstallationTrackerComp.h>


// STL includes
#include <algorithm>

// Qt includes
#include <QtCore/QMutexLocker>
#include <QtCore/QUuid>

// ACF includes
#include <istd/CChangeNotifier.h>


namespace agentinogql
{


// Time in seconds an installation is kept after it was started.
static const qint64 s_keepTime = 24 * 60 * 60;


// reimplemented (IServiceVersionInstallationTracker)

QByteArray CServiceVersionInstallationTrackerComp::CreateInstallation(const Installation& installation)
{
	InstallationRecord record;
	record.installation = installation;
	record.installation.installationId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
	record.installation.log.clear();
	record.startTime = QDateTime::currentDateTimeUtc();
	record.installation.startTime = record.startTime;
	if (record.installation.automatic){
		record.installation.userName.clear();
	}

	for (ServiceInstallation& service : record.installation.services){
		service.state = IS_RUNNING;
		service.stage.clear();
		service.progress = -1;
		service.message.clear();
		service.cancelling = false;

		AddLogEntry(record.installation, service, LET_STARTED);
	}

	{
		QMutexLocker locker(&m_mutex);

		// The old installations are forgotten.
		for (auto iter = m_installations.begin(); iter != m_installations.end();){
			if (iter->startTime.secsTo(record.startTime) > s_keepTime){
				iter = m_installations.erase(iter);
			}
			else{
				++iter;
			}
		}

		m_installations.insert(record.installation.installationId, record);
	}

	if (!record.installation.services.isEmpty()){
		NotifyUpdatingServicesChanged();
	}

	return record.installation.installationId;
}


bool CServiceVersionInstallationTrackerComp::GetInstallation(const QByteArray& installationId, Installation& installation) const
{
	QMutexLocker locker(&m_mutex);

	auto iter = m_installations.find(installationId);
	if (iter == m_installations.end()){
		return false;
	}

	CheckTimeout(*iter);

	installation = iter->installation;

	return true;
}


QList<IServiceVersionInstallationTracker::Installation> CServiceVersionInstallationTrackerComp::GetInstallations(
			const QByteArray& serviceTypeId,
			const QString& operatingSystem) const
{
	QList<Installation> retVal;

	{
		QMutexLocker locker(&m_mutex);

		const QDateTime now = QDateTime::currentDateTimeUtc();

		for (auto iter = m_installations.begin(); iter != m_installations.end(); ++iter){
			// The installations older than the time they are kept are not listed (they are forgotten at the next one).
			if (iter->startTime.secsTo(now) > s_keepTime){
				continue;
			}

			const Installation& installation = iter->installation;
			if (installation.serviceTypeId != serviceTypeId){
				continue;
			}

			if (!operatingSystem.isEmpty() && installation.operatingSystem.compare(operatingSystem, Qt::CaseInsensitive) != 0){
				continue;
			}

			CheckTimeout(*iter);

			retVal << iter->installation;
		}
	}

	// The latest first
	std::stable_sort(retVal.begin(), retVal.end(), [](const Installation& installation1, const Installation& installation2){
		return installation2.startTime < installation1.startTime;
	});

	return retVal;
}


bool CServiceVersionInstallationTrackerComp::FinishServiceInstallation(
			const QByteArray& installationId,
			const QByteArray& agentId,
			const QByteArray& serviceId,
			bool succeeded,
			const QString& message)
{
	bool isFound = false;
	bool isEnded = false;

	{
		QMutexLocker locker(&m_mutex);

		auto iter = m_installations.find(installationId);
		if (iter == m_installations.end()){
			return false;
		}

		for (ServiceInstallation& service : iter->installation.services){
			if (service.agentId != agentId || service.serviceId != serviceId){
				continue;
			}

			// The first result counts (e.g. a timeout is not overwritten by a late report).
			if (service.state == IS_RUNNING){
				// The agent reports the update it has dropped on the cancellation, maybe before its answer to it.
				const bool isCancelled = !succeeded && service.cancelling;

				service.state = succeeded ? IS_SUCCEEDED : (isCancelled ? IS_CANCELLED : IS_FAILED);
				service.message = message;
				service.cancelling = false;

				AddLogEntry(iter->installation, service, succeeded ? LET_SUCCEEDED : (isCancelled ? LET_CANCELLED : LET_FAILED), message);

				isEnded = true;
			}

			isFound = true;

			break;
		}
	}

	// The service is not updated any more: its real status is shown again and its commands are allowed.
	if (isEnded){
		NotifyUpdatingServicesChanged();
	}

	return isFound;
}


bool CServiceVersionInstallationTrackerComp::SetServiceInstallationStage(
			const QByteArray& installationId,
			const QByteArray& agentId,
			const QByteArray& serviceId,
			const QString& stage,
			int progress)
{
	QMutexLocker locker(&m_mutex);

	auto iter = m_installations.find(installationId);
	if (iter == m_installations.end()){
		return false;
	}

	for (ServiceInstallation& service : iter->installation.services){
		if (service.agentId != agentId || service.serviceId != serviceId){
			continue;
		}

		// A late report does not change an ended installation: it keeps the stage and the progress it ended at.
		// A repeated report of the current stage changes its progress only: it is not logged again.
		if (service.state == IS_RUNNING){
			if (service.stage != stage){
				service.stage = stage;

				AddLogEntry(iter->installation, service, LET_STAGE);
			}

			service.progress = progress;
		}

		return true;
	}

	return false;
}


bool CServiceVersionInstallationTrackerComp::RequestServiceInstallationCancel(
			const QByteArray& installationId,
			const QByteArray& agentId,
			QList<QByteArray>& serviceIds,
			QString& errorMessage)
{
	serviceIds.clear();
	errorMessage.clear();

	QMutexLocker locker(&m_mutex);

	auto iter = m_installations.find(installationId);
	if (iter == m_installations.end()){
		errorMessage = QStringLiteral("The installation does not exist");

		return false;
	}

	CheckTimeout(*iter);

	bool hasAgent = false;
	bool hasRunning = false;
	bool hasCancelling = false;
	for (ServiceInstallation& service : iter->installation.services){
		if (service.agentId != agentId){
			continue;
		}

		hasAgent = true;

		if (service.state != IS_RUNNING){
			continue;
		}

		hasRunning = true;

		if (service.cancelling){
			hasCancelling = true;

			continue;
		}

		// The service is stopped for the copying of the files from the stage "Stop" on: it would be left half replaced.
		if (!IsCancellableStage(service.stage)){
			continue;
		}

		service.cancelling = true;

		AddLogEntry(iter->installation, service, LET_CANCEL_REQUESTED);

		serviceIds << service.serviceId;
	}

	if (!serviceIds.isEmpty()){
		return true;
	}

	if (!hasAgent){
		errorMessage = QStringLiteral("The installation has no service of the agent");
	}
	else if (!hasRunning){
		errorMessage = QStringLiteral("The installation on the agent has ended");
	}
	else if (hasCancelling){
		errorMessage = QStringLiteral("The installation on the agent is being cancelled already");
	}
	else{
		errorMessage = QStringLiteral("The service is being replaced: the installation cannot be cancelled any more");
	}

	return false;
}


bool CServiceVersionInstallationTrackerComp::EndServiceInstallationCancel(
			const QByteArray& installationId,
			const QByteArray& agentId,
			const QByteArray& serviceId,
			bool cancelled,
			const QString& message)
{
	bool isFound = false;
	bool isEnded = false;

	{
		QMutexLocker locker(&m_mutex);

		auto iter = m_installations.find(installationId);
		if (iter == m_installations.end()){
			return false;
		}

		for (ServiceInstallation& service : iter->installation.services){
			if (service.agentId != agentId || service.serviceId != serviceId){
				continue;
			}

			isFound = true;

			// The installation may have ended meanwhile: by the report of the agent (a cancelled update is reported
			// as failed, see FinishServiceInstallation) or by the timeout.
			if (service.state != IS_RUNNING || !service.cancelling){
				break;
			}

			service.cancelling = false;

			if (cancelled){
				service.state = IS_CANCELLED;
				service.message = message;

				AddLogEntry(iter->installation, service, LET_CANCELLED, message);

				isEnded = true;
			}
			else{
				AddLogEntry(iter->installation, service, LET_CANCEL_REFUSED, message);
			}

			break;
		}
	}

	// The service is not updated any more: its real status is shown again and its commands are allowed.
	if (isEnded){
		NotifyUpdatingServicesChanged();
	}

	return isFound;
}


bool CServiceVersionInstallationTrackerComp::IsServiceUpdating(const QByteArray& agentId, const QByteArray& serviceId) const
{
	if (serviceId.isEmpty()){
		return false;
	}

	QMutexLocker locker(&m_mutex);

	for (InstallationRecord& record : m_installations){
		CheckTimeout(record);

		for (const ServiceInstallation& service : std::as_const(record.installation.services)){
			if (service.state == IS_RUNNING
						&& service.serviceId == serviceId
						&& (agentId.isEmpty() || service.agentId == agentId)){
				return true;
			}
		}
	}

	return false;
}


// private methods

void CServiceVersionInstallationTrackerComp::CheckTimeout(InstallationRecord& record) const
{
	const int timeout = GetTimeout();
	if (record.startTime.secsTo(QDateTime::currentDateTimeUtc()) <= timeout){
		return;
	}

	for (ServiceInstallation& service : record.installation.services){
		if (service.state == IS_RUNNING){
			service.state = IS_FAILED;
			service.cancelling = false;
			service.message = QStringLiteral("The agent did not report the result within %1 minutes").arg(timeout / 60);

			AddLogEntry(record.installation, service, LET_FAILED, service.message);
		}
	}
}


void CServiceVersionInstallationTrackerComp::AddLogEntry(
			Installation& installation,
			const ServiceInstallation& service,
			LogEventType type,
			const QString& message)
{
	LogEntry entry;
	entry.time = QDateTime::currentDateTimeUtc();
	entry.agentId = service.agentId;
	entry.agentName = service.agentName;
	entry.serviceId = service.serviceId;
	entry.serviceName = service.serviceName;
	entry.type = type;
	entry.stage = service.stage;
	entry.message = message;

	installation.log << entry;
}


int CServiceVersionInstallationTrackerComp::GetTimeout() const
{
	return (m_timeoutAttrPtr.IsValid() && *m_timeoutAttrPtr > 0) ? *m_timeoutAttrPtr : 3600;
}


void CServiceVersionInstallationTrackerComp::NotifyUpdatingServicesChanged()
{
	istd::IChangeable::ChangeSet changeSet(CF_UPDATING_SERVICES_CHANGED);
	istd::CChangeNotifier notifier(this, &changeSet);
}


} // namespace agentinogql


