// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CEnrollmentStoreComp.h>


// Qt includes
#include <QtCore/QMutexLocker>

// ACF includes
#include <istd/CChangeNotifier.h>

// Agentino includes
#include <agentinogql/CAgentEnrollmentRecord.h>
#include <agentinogql/IAgentEnrollmentRecord.h>


namespace agentinogql
{


// public methods

bool CEnrollmentStoreComp::Approve(
			const QByteArray& agentId,
			const QString& name,
			const QString& note,
			QString& errorMessage)
{
	return SetStatus(agentId, EnrollmentStatus::Approved, note, name, errorMessage);
}


bool CEnrollmentStoreComp::Reject(
			const QByteArray& agentId,
			const QString& note,
			QString& errorMessage)
{
	return SetStatus(agentId, EnrollmentStatus::Rejected, note, QString(), errorMessage);
}


bool CEnrollmentStoreComp::Revoke(
			const QByteArray& agentId,
			const QString& note,
			QString& errorMessage)
{
	return SetStatus(agentId, EnrollmentStatus::Revoked, note, QString(), errorMessage);
}


bool CEnrollmentStoreComp::Suspend(
			const QByteArray& agentId,
			bool suspend,
			QString& errorMessage)
{
	return SetStatus(
				agentId,
				suspend ? EnrollmentStatus::Suspended : EnrollmentStatus::Approved,
				suspend ? QStringLiteral("suspended") : QStringLiteral("resumed"),
				QString(),
				errorMessage);
}


bool CEnrollmentStoreComp::ResetRejected(const QByteArray& agentId, QString& errorMessage)
{
	return SetStatus(agentId, EnrollmentStatus::Pending, QStringLiteral("reset"), QString(), errorMessage);
}


EnrollmentRecord CEnrollmentStoreComp::Get(const QByteArray& agentId) const
{
	QMutexLocker lock(&m_mutex);

	EnrollmentRecord record;
	FindRecord(agentId, record);

	return record;
}


QVector<EnrollmentRecord> CEnrollmentStoreComp::ListByStatus(EnrollmentStatus status) const
{
	QMutexLocker lock(&m_mutex);

	QVector<EnrollmentRecord> result;
	if (!m_recordCollectionCompPtr.IsValid()){
		return result;
	}

	const imtbase::ICollectionInfo::Ids agentIds = m_recordCollectionCompPtr->GetElementIds();
	for (const imtbase::ICollectionInfo::Id& agentId : agentIds){
		EnrollmentRecord record;
		if (FindRecord(agentId, record) && record.status == status){
			result.append(record);
		}
	}

	return result;
}


QVector<EnrollmentRecord> CEnrollmentStoreComp::ListAll() const
{
	QMutexLocker lock(&m_mutex);

	QVector<EnrollmentRecord> result;
	if (!m_recordCollectionCompPtr.IsValid()){
		return result;
	}

	const imtbase::ICollectionInfo::Ids agentIds = m_recordCollectionCompPtr->GetElementIds();
	result.reserve(agentIds.count());
	for (const imtbase::ICollectionInfo::Id& agentId : agentIds){
		EnrollmentRecord record;
		if (FindRecord(agentId, record)){
			result.append(record);
		}
	}

	return result;
}


QString CEnrollmentStoreComp::GetIdentityWarning(const QByteArray& agentId) const
{
	QMutexLocker lock(&m_mutex);

	const IdentityWarning warning = m_identityWarnings.value(agentId);
	if (!warning.at.isValid() || warning.at.secsTo(QDateTime::currentDateTimeUtc()) > *m_warningIntervalSecAttrPtr){
		return QString();
	}

	return warning.text;
}


GateDecision CEnrollmentStoreComp::Admit(
			const AgentIdentity& identity,
			const AgentAttributes& attributes,
			EnrollmentRecord& recordOut)
{
	QMutexLocker lock(&m_mutex);

	const QByteArray agentId = identity.agentId;
	if (agentId.isEmpty()){
		return GateDecision::Deny;
	}

	const QDateTime now = QDateTime::currentDateTimeUtc();

	EnrollmentRecord record;
	if (!FindRecord(agentId, record)){
		record.agentId = agentId;
		record.installationId = identity.installationId;
		// A first-seen agent is ALWAYS Pending — never auto-approved. It is approved
		// explicitly from the Agents list, so there is no bootstrap hole.
		record.status = EnrollmentStatus::Pending;
		record.claimedName = attributes.claimedName;
		record.computerName = attributes.computerName;
		record.advertisedEndpoint = attributes.advertisedEndpoint;
		record.agentVersion = attributes.agentVersion;
		record.os = attributes.os;
		record.firstSeenAt = now;
		record.lastSeenAt = now;
		AppendHistory(record, EnrollmentStatus::Pending, QStringLiteral("first connect"));

		if (!StoreRecord(record)){
			return GateDecision::Deny;
		}

		m_seenComputers[agentId][attributes.computerName.toLower()] = now;
		recordOut = record;
		lock.unlock();
		istd::CChangeNotifier notifier(this);
		Q_UNUSED(notifier);

		return GateDecision::Quarantine;
	}

	const QString computerName = attributes.computerName;
	const IdentityCheck identityCheck = CheckIdentity(record, identity, computerName, now);
	if (!computerName.isEmpty()){
		m_seenComputers[agentId][computerName.toLower()] = now;
	}

	bool isNewWarning = false;
	if (identityCheck == IdentityCheck::Conflict){
		m_doubtfulNames.remove(agentId);
		m_conflictingComputers[agentId].insert(computerName.toLower());
		isNewWarning = AddIdentityWarning(
					record,
					computerName,
					QStringLiteral("Computer '%1' reports the id of this agent").arg(computerName),
					now);
		m_reconnectRequests.insert(agentId);
		recordOut = record;

		if (isNewWarning){
			lock.unlock();
			istd::CChangeNotifier notifier(this);
			Q_UNUSED(notifier);
		}

		return GateDecision::Conflict;
	}

	if (identityCheck == IdentityCheck::Doubtful){
		m_doubtfulNames[agentId] = computerName;
		isNewWarning = AddIdentityWarning(
					record,
					computerName,
					QStringLiteral("The agent was registered as '%1' and now reports the computer name '%2'").arg(record.claimedName, computerName),
					now);
	}
	else{
		if (!computerName.isEmpty()){
			record.computerName = computerName;
		}
		if (!identity.installationId.isEmpty()){
			record.installationId = identity.installationId;
		}
		record.advertisedEndpoint = attributes.advertisedEndpoint.isEmpty() ? record.advertisedEndpoint : attributes.advertisedEndpoint;
		record.agentVersion = attributes.agentVersion.isEmpty() ? record.agentVersion : attributes.agentVersion;
		record.os = attributes.os.isEmpty() ? record.os : attributes.os;
	}

	record.lastSeenAt = now;
	StoreRecord(record);
	recordOut = record;

	if (isNewWarning){
		lock.unlock();
		istd::CChangeNotifier notifier(this);
		Q_UNUSED(notifier);
	}

	switch (record.status) {
	case EnrollmentStatus::Approved:
		return GateDecision::Active;
	case EnrollmentStatus::Pending:
	case EnrollmentStatus::Unknown:
		return GateDecision::Quarantine;
	case EnrollmentStatus::Suspended:
		return GateDecision::Quarantine;
	case EnrollmentStatus::Rejected:
	case EnrollmentStatus::Revoked:
	default:
		return GateDecision::Deny;
	}
}


bool CEnrollmentStoreComp::TakeReconnectRequest(const QByteArray& agentId)
{
	QMutexLocker lock(&m_mutex);

	return m_reconnectRequests.remove(agentId);
}


// private methods

CEnrollmentStoreComp::IdentityCheck CEnrollmentStoreComp::CheckIdentity(
			const EnrollmentRecord& record,
			const AgentIdentity& identity,
			const QString& computerName,
			const QDateTime& now) const
{
	const bool isRecordBound = !record.installationId.isEmpty();
	if (isRecordBound && !identity.installationId.isEmpty()){
		// The name does not matter here: a renamed computer keeps its installation id
		return record.installationId == identity.installationId ? IdentityCheck::Match : IdentityCheck::Conflict;
	}

	// One side has no installation id, only the computer names are left. The name of the first registration counts:
	// the current one may already have been overwritten by another computer (servers without this check did that)
	const QString registeredName = isRecordBound || record.claimedName.isEmpty() ? record.computerName : record.claimedName;
	if (computerName.isEmpty() || registeredName.isEmpty() || computerName.compare(registeredName, Qt::CaseInsensitive) == 0){
		return IdentityCheck::Match;
	}

	if (isRecordBound){
		return IdentityCheck::Conflict;
	}

	if (m_conflictingComputers.value(record.agentId).contains(computerName.toLower())){
		return IdentityCheck::Conflict;
	}

	// Renamed, or a second computer: it is certainly a second one if the registered one is connected as well
	const QDateTime registeredSeenAt = m_seenComputers.value(record.agentId).value(registeredName.toLower());
	if (registeredSeenAt.isValid() && registeredSeenAt.secsTo(now) <= *m_liveIntervalSecAttrPtr){
		return IdentityCheck::Conflict;
	}

	return IdentityCheck::Doubtful;
}


bool CEnrollmentStoreComp::AddIdentityWarning(
			EnrollmentRecord& record,
			const QString& computerName,
			const QString& text,
			const QDateTime& now)
{
	m_identityWarnings[record.agentId] = IdentityWarning{text, now};

	const QString warningKey = QString::fromUtf8(record.agentId) + QLatin1Char('\n') + text;
	if (m_reportedWarnings.contains(warningKey)){
		return false;
	}
	m_reportedWarnings.insert(warningKey);

	SendWarningMessage(
				0,
				QStringLiteral("Agent '%1' (%2): %3").arg(QString::fromUtf8(record.agentId), record.claimedName, text),
				"CEnrollmentStoreComp");

	AppendHistory(record, record.status, QStringLiteral("identity warning: %1").arg(computerName));
	StoreRecord(record);

	return true;
}


bool CEnrollmentStoreComp::SetStatus(
			const QByteArray& agentId,
			EnrollmentStatus status,
			const QString& note,
			const QString& name,
			QString& errorMessage)
{
	QMutexLocker lock(&m_mutex);

	EnrollmentRecord record;
	if (!FindRecord(agentId, record)){
		errorMessage = QStringLiteral("Agent enrollment record not found");

		return false;
	}

	record.status = status;
	if (!name.isEmpty()){
		record.claimedName = name;
	}
	record.decisionNote = note;
	if (status == EnrollmentStatus::Approved){
		record.approvedAt = QDateTime::currentDateTimeUtc();

		// The operator accepts the agent as it reports now, e.g. after its computer was renamed
		m_conflictingComputers.remove(agentId);
		const QString acceptedName = m_doubtfulNames.take(agentId);
		if (!acceptedName.isEmpty()){
			record.claimedName = acceptedName;
			record.computerName = acceptedName;
			m_identityWarnings.remove(agentId);
		}
	}
	AppendHistory(record, status, note);

	if (!StoreRecord(record)){
		errorMessage = QStringLiteral("Failed to persist enrollment store");

		return false;
	}

	// Observers read the store back, and m_mutex is not recursive.
	lock.unlock();
	istd::CChangeNotifier notifier(this);
	Q_UNUSED(notifier);

	return true;
}


void CEnrollmentStoreComp::AppendHistory(
			EnrollmentRecord& record,
			EnrollmentStatus status,
			const QString& note)
{
	EnrollmentStatusChange change;
	change.status = status;
	change.at = QDateTime::currentDateTimeUtc();
	change.note = note;
	record.history.append(change);
}


bool CEnrollmentStoreComp::FindRecord(const QByteArray& agentId, EnrollmentRecord& record) const
{
	if (!m_recordCollectionCompPtr.IsValid()){
		return false;
	}

	imtbase::IObjectCollection::DataPtr dataPtr;
	if (!m_recordCollectionCompPtr->GetObjectData(agentId, dataPtr)){
		return false;
	}

	const IAgentEnrollmentRecord* recordPtr = dynamic_cast<const IAgentEnrollmentRecord*>(dataPtr.GetPtr());
	if (recordPtr == nullptr){
		return false;
	}

	record = recordPtr->GetRecord(agentId);

	return true;
}


bool CEnrollmentStoreComp::StoreRecord(const EnrollmentRecord& record)
{
	if (!m_recordCollectionCompPtr.IsValid() || record.agentId.isEmpty()){
		return false;
	}

	imtbase::IObjectCollection::DataPtr dataPtr;
	if (m_recordCollectionCompPtr->GetObjectData(record.agentId, dataPtr)){
		IAgentEnrollmentRecord* recordPtr = dynamic_cast<IAgentEnrollmentRecord*>(dataPtr.GetPtr());
		if (recordPtr == nullptr){
			return false;
		}

		recordPtr->SetRecord(record);

		return m_recordCollectionCompPtr->SetObjectData(record.agentId, *dataPtr.GetPtr());
	}

	CAgentEnrollmentRecord newRecord;
	newRecord.SetRecord(record);

	const QByteArray insertedId = m_recordCollectionCompPtr->InsertNewObject(
				"AgentEnrollmentRecord",
				QString::fromUtf8(record.agentId),
				QString(),
				&newRecord,
				record.agentId);

	return !insertedId.isEmpty();
}


} // namespace agentinogql
