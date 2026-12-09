// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceVersionInstallationTrackerComp.h>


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

QByteArray CServiceVersionInstallationTrackerComp::CreateInstallation(const QString& version, const QList<ServiceInstallation>& services)
{
	InstallationRecord record;
	record.installation.installationId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
	record.installation.version = version;
	record.installation.services = services;
	record.startTime = QDateTime::currentDateTimeUtc();

	for (ServiceInstallation& service : record.installation.services){
		service.state = IS_RUNNING;
		service.stage.clear();
		service.message.clear();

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
				service.state = succeeded ? IS_SUCCEEDED : IS_FAILED;
				service.message = message;

				AddLogEntry(iter->installation, service, succeeded ? LET_SUCCEEDED : LET_FAILED, message);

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
			const QString& stage)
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

		// A late report does not change an ended installation: it keeps the stage it ended at. A repeated
		// report of the current stage is not logged again.
		if (service.state == IS_RUNNING && service.stage != stage){
			service.stage = stage;

			AddLogEntry(iter->installation, service, LET_STAGE);
		}

		return true;
	}

	return false;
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


