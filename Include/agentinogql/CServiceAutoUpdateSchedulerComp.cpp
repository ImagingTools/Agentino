// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceAutoUpdateSchedulerComp.h>


// Qt includes
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QMetaObject>
#include <QtCore/QThread>
#include <QtCore/QTimer>

// Agentino includes
#include <agentinodata/CServiceAutoUpdates.h>


namespace agentinogql
{


static const int s_defaultCheckInterval = 30;
static const int s_defaultMissedUpdateTolerance = 60;


// public methods

CServiceAutoUpdateSchedulerComp::CServiceAutoUpdateSchedulerComp()
	:m_checkTimerPtr(nullptr)
{
}


// protected methods

void CServiceAutoUpdateSchedulerComp::CheckAutoUpdates()
{
	if (!m_serviceAutoUpdatesCompPtr.IsValid() || !m_autoUpdateRunnerCompPtr.IsValid()){
		return;
	}

	const int tolerance = m_missedUpdateToleranceAttrPtr.IsValid() ? qMax(0, *m_missedUpdateToleranceAttrPtr) : s_defaultMissedUpdateTolerance;

	const QDateTime now = QDateTime::currentDateTime();

	const QList<agentinodata::IServiceAutoUpdates::AutoUpdate> autoUpdates = m_serviceAutoUpdatesCompPtr->GetAutoUpdates();
	for (const agentinodata::IServiceAutoUpdates::AutoUpdate& autoUpdate : autoUpdates){
		const QString serviceType = QString::fromUtf8(autoUpdate.serviceTypeId);

		// The next times of the agents whose time has come (or is not set), and the agents to update now
		QMap<QByteArray, QDateTime> nextRunTimes;
		QByteArrayList agentIds;

		for (const agentinodata::IServiceAutoUpdates::AgentAutoUpdate& agent : autoUpdate.agents){
			if (!agent.nextRunTime.isValid()){
				nextRunTimes.insert(agent.agentId, agentinodata::CServiceAutoUpdates::GetNextTimeOfDay(agent.timeMinutes, now));

				continue;
			}

			if (now < agent.nextRunTime){
				continue;
			}

			// The next time is set first: an update that fails is not repeated at every check. The times missed while
			// the server was not running are skipped.
			QDateTime nextRunTime = agentinodata::CServiceAutoUpdates::GetNextPeriodTime(agent.timeMinutes, agent.periodDays, agent.nextRunTime);
			while (nextRunTime <= now){
				nextRunTime = agentinodata::CServiceAutoUpdates::GetNextPeriodTime(agent.timeMinutes, agent.periodDays, nextRunTime);
			}

			nextRunTimes.insert(agent.agentId, nextRunTime);

			if (agent.nextRunTime.secsTo(now) > qint64(tolerance) * 60){
				SendWarningMessage(
							0,
							QStringLiteral("The automatic update of the service '%1' (%2) on the agent '%3' at %4 was missed (the server was not running): the next one is at %5")
										.arg(serviceType,
											 autoUpdate.operatingSystem,
											 QString::fromUtf8(agent.agentId),
											 agent.nextRunTime.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
											 nextRunTime.toString(QStringLiteral("yyyy-MM-dd HH:mm"))),
							"CServiceAutoUpdateSchedulerComp");

				continue;
			}

			agentIds << agent.agentId;
		}

		if (nextRunTimes.isEmpty()){
			continue;
		}

		m_serviceAutoUpdatesCompPtr->SetNextRunTimes(autoUpdate.serviceTypeId, autoUpdate.operatingSystem, nextRunTimes);

		if (agentIds.isEmpty()){
			continue;
		}

		const QString agentsText = QString::fromUtf8(agentIds.join(", "));

		// The agents whose time has come together are updated by one installation.
		QString errorMessage;
		if (m_autoUpdateRunnerCompPtr->RunServiceAutoUpdate(autoUpdate.serviceTypeId, autoUpdate.operatingSystem, agentIds, errorMessage)){
			SendInfoMessage(
						0,
						QStringLiteral("The automatic update of the service '%1' (%2) is made on the agents %3").arg(serviceType, autoUpdate.operatingSystem, agentsText),
						"CServiceAutoUpdateSchedulerComp");
		}
		else{
			SendErrorMessage(
						0,
						QStringLiteral("Unable to make the automatic update of the service '%1' (%2) on the agents %3. Error: %4")
									.arg(serviceType, autoUpdate.operatingSystem, agentsText, errorMessage),
						"CServiceAutoUpdateSchedulerComp");
		}
	}
}


// reimplemented (icomp::CComponentBase)

void CServiceAutoUpdateSchedulerComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	// The timer and the runner work on the main thread (its event loop runs the timer and the answers of the agents),
	// whatever thread the component is created on.
	QCoreApplication* applicationPtr = QCoreApplication::instance();
	if (applicationPtr != nullptr && thread() != applicationPtr->thread()){
		moveToThread(applicationPtr->thread());
	}

	// The runner is created now: before this component, so it is destroyed after it.
	m_autoUpdateRunnerCompPtr.IsValid();

	// The timer is created on the main thread. The first check is made once the event loop runs: after the persistence
	// of the automatic updates has restored them.
	QMetaObject::invokeMethod(this, [this](){
		if (m_checkTimerPtr == nullptr){
			m_checkTimerPtr = new QTimer(this);

			connect(m_checkTimerPtr, &QTimer::timeout, this, [this](){
				CheckAutoUpdates();
			});
		}

		const int checkInterval = m_checkIntervalAttrPtr.IsValid() ? qMax(1, *m_checkIntervalAttrPtr) : s_defaultCheckInterval;
		m_checkTimerPtr->start(checkInterval * 1000);

		CheckAutoUpdates();
	}, Qt::QueuedConnection);
}


void CServiceAutoUpdateSchedulerComp::OnComponentDestroyed()
{
	if (m_checkTimerPtr != nullptr && m_checkTimerPtr->thread() == QThread::currentThread()){
		m_checkTimerPtr->stop();
	}

	BaseClass::OnComponentDestroyed();
}


} // namespace agentinogql


