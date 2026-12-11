// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CServiceAutoUpdates.h>


// Qt includes
#include <QtCore/QMutexLocker>
#include <QtCore/QSet>

// ACF includes
#include <istd/CChangeNotifier.h>
#include <iser/IArchive.h>
#include <iser/CArchiveTag.h>
#include <iser/CPrimitiveTypesSerializer.h>


namespace agentinodata
{


// The minutes of a day
static const int s_dayMinutes = 24 * 60;

// The longest period of the automatic update in days
static const int s_maxPeriodDays = 365;


// public static methods

QDateTime CServiceAutoUpdates::GetNextTimeOfDay(int timeMinutes, const QDateTime& afterTime)
{
	const int validTimeMinutes = GetValidTimeMinutes(timeMinutes);
	const QTime timeOfDay(validTimeMinutes / 60, validTimeMinutes % 60);
	const QDateTime localAfterTime = afterTime.toLocalTime();

	QDateTime retVal = GetLocalTime(localAfterTime.date(), timeOfDay);
	if (retVal <= localAfterTime){
		retVal = GetLocalTime(localAfterTime.date().addDays(1), timeOfDay);
	}

	return retVal;
}


QDateTime CServiceAutoUpdates::GetNextPeriodTime(int timeMinutes, int periodDays, const QDateTime& runTime)
{
	const int validTimeMinutes = GetValidTimeMinutes(timeMinutes);
	const QTime timeOfDay(validTimeMinutes / 60, validTimeMinutes % 60);

	return GetLocalTime(runTime.toLocalTime().date().addDays(GetValidPeriodDays(periodDays)), timeOfDay);
}


int CServiceAutoUpdates::GetValidTimeMinutes(int timeMinutes)
{
	return qBound(0, timeMinutes, s_dayMinutes - 1);
}


int CServiceAutoUpdates::GetValidPeriodDays(int periodDays)
{
	return qBound(1, periodDays, s_maxPeriodDays);
}


// reimplemented (agentinodata::IServiceAutoUpdates)

QList<IServiceAutoUpdates::AutoUpdate> CServiceAutoUpdates::GetAutoUpdates() const
{
	QMutexLocker locker(&m_mutex);

	return m_autoUpdates.values();
}


bool CServiceAutoUpdates::GetAutoUpdate(const QByteArray& serviceTypeId, const QString& operatingSystem, AutoUpdate& autoUpdate) const
{
	QMutexLocker locker(&m_mutex);

	AutoUpdates::ConstIterator iter = m_autoUpdates.constFind(AutoUpdateKey(serviceTypeId, operatingSystem));
	if (iter == m_autoUpdates.constEnd()){
		return false;
	}

	autoUpdate = iter.value();

	return true;
}


void CServiceAutoUpdates::SetAutoUpdate(const AutoUpdate& autoUpdate)
{
	const AutoUpdateKey key(autoUpdate.serviceTypeId, autoUpdate.operatingSystem);

	AutoUpdate newAutoUpdate;
	newAutoUpdate.serviceTypeId = autoUpdate.serviceTypeId;
	newAutoUpdate.operatingSystem = autoUpdate.operatingSystem;
	newAutoUpdate.timeMinutes = GetValidTimeMinutes(autoUpdate.timeMinutes);
	newAutoUpdate.periodDays = GetValidPeriodDays(autoUpdate.periodDays);

	// An agent given twice is updated once
	QSet<QByteArray> agentIds;
	for (const AgentAutoUpdate& agent : autoUpdate.agents){
		if (agent.agentId.isEmpty() || agentIds.contains(agent.agentId)){
			continue;
		}

		agentIds.insert(agent.agentId);

		AgentAutoUpdate newAgent;
		newAgent.agentId = agent.agentId;
		newAgent.timeMinutes = GetValidTimeMinutes(agent.timeMinutes);
		newAgent.periodDays = GetValidPeriodDays(agent.periodDays);

		newAutoUpdate.agents << newAgent;
	}

	const bool isRemoved = newAutoUpdate.agents.isEmpty();

	{
		QMutexLocker locker(&m_mutex);

		AutoUpdates::ConstIterator iter = m_autoUpdates.constFind(key);
		const bool exists = iter != m_autoUpdates.constEnd();
		if (isRemoved && !exists){
			return;
		}

		if (!isRemoved){
			const QDateTime now = QDateTime::currentDateTime();

			// The next update of an agent is kept while its time of day and period are not changed.
			for (AgentAutoUpdate& newAgent : newAutoUpdate.agents){
				if (exists){
					for (const AgentAutoUpdate& agent : iter->agents){
						if (agent.agentId == newAgent.agentId){
							if (agent.timeMinutes == newAgent.timeMinutes && agent.periodDays == newAgent.periodDays && agent.nextRunTime.isValid()){
								newAgent.nextRunTime = agent.nextRunTime;
							}

							break;
						}
					}
				}

				if (!newAgent.nextRunTime.isValid()){
					newAgent.nextRunTime = GetNextTimeOfDay(newAgent.timeMinutes, now);
				}
			}

			if (exists && IsSameAutoUpdate(*iter, newAutoUpdate)){
				return;
			}
		}
	}

	// The notifier is declared before the locker: the mutex is released before the observers are notified.
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	if (isRemoved){
		m_autoUpdates.remove(key);
	}
	else{
		m_autoUpdates[key] = newAutoUpdate;
	}
}


void CServiceAutoUpdates::SetNextRunTimes(
			const QByteArray& serviceTypeId,
			const QString& operatingSystem,
			const QMap<QByteArray, QDateTime>& nextRunTimes)
{
	const AutoUpdateKey key(serviceTypeId, operatingSystem);

	{
		QMutexLocker locker(&m_mutex);

		AutoUpdates::ConstIterator iter = m_autoUpdates.constFind(key);
		if (iter == m_autoUpdates.constEnd()){
			return;
		}

		bool isChanged = false;
		for (const AgentAutoUpdate& agent : iter->agents){
			QMap<QByteArray, QDateTime>::ConstIterator timeIter = nextRunTimes.constFind(agent.agentId);
			if (timeIter != nextRunTimes.constEnd() && timeIter.value() != agent.nextRunTime){
				isChanged = true;

				break;
			}
		}

		if (!isChanged){
			return;
		}
	}

	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	AutoUpdates::Iterator iter = m_autoUpdates.find(key);
	if (iter == m_autoUpdates.end()){
		return;
	}

	for (AgentAutoUpdate& agent : iter->agents){
		QMap<QByteArray, QDateTime>::ConstIterator timeIter = nextRunTimes.constFind(agent.agentId);
		if (timeIter != nextRunTimes.constEnd()){
			agent.nextRunTime = timeIter.value();
		}
	}
}


// reimplemented (iser::ISerializable)

bool CServiceAutoUpdates::Serialize(iser::IArchive& archive)
{
	istd::CChangeNotifier changeNotifier(archive.IsStoring() ? nullptr : this, &GetAllChanges());
	Q_UNUSED(changeNotifier);

	iser::CArchiveTag autoUpdatesTag("AutoUpdates", "Automatic updates of the services", iser::CArchiveTag::TT_MULTIPLE);
	iser::CArchiveTag autoUpdateTag("AutoUpdate", "Automatic update of a service type for an operating system", iser::CArchiveTag::TT_GROUP, &autoUpdatesTag);
	iser::CArchiveTag serviceTypeIdTag("ServiceTypeId", "Service type ID", iser::CArchiveTag::TT_LEAF, &autoUpdateTag);
	iser::CArchiveTag operatingSystemTag("OperatingSystem", "Operating system family", iser::CArchiveTag::TT_LEAF, &autoUpdateTag);
	iser::CArchiveTag timeMinutesTag("TimeMinutes", "Common time of day of the update: minutes after midnight", iser::CArchiveTag::TT_LEAF, &autoUpdateTag);
	iser::CArchiveTag periodDaysTag("PeriodDays", "Common period of the update in days", iser::CArchiveTag::TT_LEAF, &autoUpdateTag);
	iser::CArchiveTag agentsTag("Agents", "Agents whose services are updated", iser::CArchiveTag::TT_MULTIPLE, &autoUpdateTag);
	iser::CArchiveTag agentTag("Agent", "Automatic update of the services on an agent", iser::CArchiveTag::TT_GROUP, &agentsTag);

	// The archive works on a copy: the mutex is not held while the archive is written or read.
	QList<AutoUpdate> autoUpdateList;
	if (archive.IsStoring()){
		QMutexLocker locker(&m_mutex);

		autoUpdateList = m_autoUpdates.values();
	}

	int autoUpdatesCount = autoUpdateList.count();

	bool retVal = archive.BeginMultiTag(autoUpdatesTag, autoUpdateTag, autoUpdatesCount);
	if (!retVal){
		return false;
	}

	if (!archive.IsStoring()){
		for (int i = 0; i < autoUpdatesCount; ++i){
			autoUpdateList << AutoUpdate();
		}
	}

	for (AutoUpdate& autoUpdate : autoUpdateList){
		retVal = retVal && archive.BeginTag(autoUpdateTag);

		retVal = retVal && archive.BeginTag(serviceTypeIdTag);
		retVal = retVal && archive.Process(autoUpdate.serviceTypeId);
		retVal = retVal && archive.EndTag(serviceTypeIdTag);

		retVal = retVal && archive.BeginTag(operatingSystemTag);
		retVal = retVal && archive.Process(autoUpdate.operatingSystem);
		retVal = retVal && archive.EndTag(operatingSystemTag);

		retVal = retVal && archive.BeginTag(timeMinutesTag);
		retVal = retVal && archive.Process(autoUpdate.timeMinutes);
		retVal = retVal && archive.EndTag(timeMinutesTag);

		retVal = retVal && archive.BeginTag(periodDaysTag);
		retVal = retVal && archive.Process(autoUpdate.periodDays);
		retVal = retVal && archive.EndTag(periodDaysTag);

		int agentsCount = autoUpdate.agents.count();
		retVal = retVal && archive.BeginMultiTag(agentsTag, agentTag, agentsCount);

		if (retVal && !archive.IsStoring()){
			for (int i = 0; i < agentsCount; ++i){
				autoUpdate.agents << AgentAutoUpdate();
			}
		}

		if (retVal){
			for (AgentAutoUpdate& agent : autoUpdate.agents){
				retVal = retVal && archive.BeginTag(agentTag);
				retVal = retVal && SerializeAgent(archive, agent);
				retVal = retVal && archive.EndTag(agentTag);
			}
		}

		retVal = retVal && archive.EndTag(agentsTag);

		retVal = retVal && archive.EndTag(autoUpdateTag);
	}

	if (!archive.IsStoring()){
		AutoUpdates autoUpdates;

		const QDateTime now = QDateTime::currentDateTime();

		for (AutoUpdate& autoUpdate : autoUpdateList){
			if (!retVal || autoUpdate.serviceTypeId.isEmpty()){
				continue;
			}

			autoUpdate.timeMinutes = GetValidTimeMinutes(autoUpdate.timeMinutes);
			autoUpdate.periodDays = GetValidPeriodDays(autoUpdate.periodDays);

			QList<AgentAutoUpdate> agents;
			for (AgentAutoUpdate& agent : autoUpdate.agents){
				if (agent.agentId.isEmpty()){
					continue;
				}

				agent.timeMinutes = GetValidTimeMinutes(agent.timeMinutes);
				agent.periodDays = GetValidPeriodDays(agent.periodDays);
				if (!agent.nextRunTime.isValid()){
					agent.nextRunTime = GetNextTimeOfDay(agent.timeMinutes, now);
				}

				agents << agent;
			}

			if (agents.isEmpty()){
				continue;
			}

			autoUpdate.agents = agents;

			autoUpdates[AutoUpdateKey(autoUpdate.serviceTypeId, autoUpdate.operatingSystem)] = autoUpdate;
		}

		QMutexLocker locker(&m_mutex);

		m_autoUpdates = autoUpdates;
	}

	retVal = retVal && archive.EndTag(autoUpdatesTag);

	return retVal;
}


// reimplemented (istd::IChangeable)

int CServiceAutoUpdates::GetSupportedOperations() const
{
	return SO_COPY | SO_CLONE | SO_COMPARE | SO_RESET;
}


bool CServiceAutoUpdates::CopyFrom(const IChangeable& object, CompatibilityMode /*mode*/)
{
	const CServiceAutoUpdates* sourcePtr = dynamic_cast<const CServiceAutoUpdates*>(&object);
	if (sourcePtr != nullptr){
		const AutoUpdates autoUpdates = sourcePtr->GetAutoUpdateMap();

		istd::CChangeNotifier changeNotifier(this);
		QMutexLocker locker(&m_mutex);

		m_autoUpdates = autoUpdates;

		return true;
	}

	return false;
}


bool CServiceAutoUpdates::IsEqual(const istd::IChangeable& object) const
{
	const CServiceAutoUpdates* sourcePtr = dynamic_cast<const CServiceAutoUpdates*>(&object);
	if (sourcePtr == nullptr){
		return false;
	}

	// The automatic updates of each object are taken under its own mutex: no two mutexes are held at once.
	const AutoUpdates autoUpdates = GetAutoUpdateMap();
	const AutoUpdates sourceAutoUpdates = sourcePtr->GetAutoUpdateMap();
	if (autoUpdates.count() != sourceAutoUpdates.count()){
		return false;
	}

	for (AutoUpdates::ConstIterator iter = autoUpdates.constBegin(); iter != autoUpdates.constEnd(); ++iter){
		AutoUpdates::ConstIterator sourceIter = sourceAutoUpdates.constFind(iter.key());
		if (sourceIter == sourceAutoUpdates.constEnd() || !IsSameAutoUpdate(iter.value(), sourceIter.value())){
			return false;
		}
	}

	return true;
}


istd::IChangeableUniquePtr CServiceAutoUpdates::CloneMe(CompatibilityMode mode) const
{
	istd::IChangeableUniquePtr clonePtr(new CServiceAutoUpdates);
	if (clonePtr->CopyFrom(*this, mode)){
		return clonePtr;
	}

	return nullptr;
}


bool CServiceAutoUpdates::ResetData(CompatibilityMode /*mode*/)
{
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	m_autoUpdates.clear();

	return true;
}


// protected methods

CServiceAutoUpdates::AutoUpdates CServiceAutoUpdates::GetAutoUpdateMap() const
{
	QMutexLocker locker(&m_mutex);

	return m_autoUpdates;
}


bool CServiceAutoUpdates::IsSameAutoUpdate(const AutoUpdate& autoUpdate1, const AutoUpdate& autoUpdate2)
{
	if (		autoUpdate1.serviceTypeId != autoUpdate2.serviceTypeId
			||	autoUpdate1.operatingSystem != autoUpdate2.operatingSystem
			||	autoUpdate1.timeMinutes != autoUpdate2.timeMinutes
			||	autoUpdate1.periodDays != autoUpdate2.periodDays
			||	autoUpdate1.agents.count() != autoUpdate2.agents.count()){
		return false;
	}

	for (int i = 0; i < autoUpdate1.agents.count(); ++i){
		const AgentAutoUpdate& agent1 = autoUpdate1.agents[i];
		const AgentAutoUpdate& agent2 = autoUpdate2.agents[i];
		if (		agent1.agentId != agent2.agentId
				||	agent1.timeMinutes != agent2.timeMinutes
				||	agent1.periodDays != agent2.periodDays
				||	agent1.nextRunTime != agent2.nextRunTime){
			return false;
		}
	}

	return true;
}


QDateTime CServiceAutoUpdates::GetLocalTime(const QDate& date, const QTime& time)
{
	QDateTime retVal(date, time);

	// The time skipped by the change to the daylight saving time (e.g. 2:00 - 3:00): an hour later.
	if (!retVal.isValid()){
		retVal = QDateTime(date, time.addSecs(3600));
	}

	return retVal;
}


bool CServiceAutoUpdates::SerializeAgent(iser::IArchive& archive, AgentAutoUpdate& agent)
{
	iser::CArchiveTag agentIdTag("AgentId", "Agent ID", iser::CArchiveTag::TT_LEAF);
	iser::CArchiveTag timeMinutesTag("TimeMinutes", "Time of day of the update: minutes after midnight", iser::CArchiveTag::TT_LEAF);
	iser::CArchiveTag periodDaysTag("PeriodDays", "Period of the update in days", iser::CArchiveTag::TT_LEAF);
	iser::CArchiveTag nextRunTimeTag("NextRunTime", "Time of the next update", iser::CArchiveTag::TT_LEAF);

	bool retVal = archive.BeginTag(agentIdTag);
	retVal = retVal && archive.Process(agent.agentId);
	retVal = retVal && archive.EndTag(agentIdTag);

	retVal = retVal && archive.BeginTag(timeMinutesTag);
	retVal = retVal && archive.Process(agent.timeMinutes);
	retVal = retVal && archive.EndTag(timeMinutesTag);

	retVal = retVal && archive.BeginTag(periodDaysTag);
	retVal = retVal && archive.Process(agent.periodDays);
	retVal = retVal && archive.EndTag(periodDaysTag);

	retVal = retVal && archive.BeginTag(nextRunTimeTag);
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeDateTime(archive, agent.nextRunTime);
	retVal = retVal && archive.EndTag(nextRunTimeTag);

	return retVal;
}


} // namespace agentinodata


