// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CMachineBinding.h>


// Qt includes
#include <QtCore/QCryptographicHash>
#include <QtCore/QMessageAuthenticationCode>
#include <QtCore/QStringList>


namespace agentgql
{


namespace
{


const QString s_protectedPrefix = QStringLiteral("protected:");
const QString s_machinePrefix = QStringLiteral("machine:");
const QChar s_separator = QLatin1Char('\n');


} // namespace


// public methods

CMachineBinding::CMachineBinding(const imtcrypt::ISecretProtector* protectorPtr, const QByteArray& machineId)
	:m_protectorPtr(protectorPtr),
	m_machineId(machineId)
{
}


QString CMachineBinding::Create(const Identity& identity) const
{
	const QByteArray data = (identity.installationId + s_separator + identity.agentId).toUtf8();

	if (m_protectorPtr != nullptr){
		QByteArray protectedData;
		if (!m_protectorPtr->Protect(data, protectedData) || protectedData.isEmpty()){
			return QString();
		}

		return s_protectedPrefix + QString::fromLatin1(protectedData.toBase64());
	}

	if (m_machineId.isEmpty()){
		return QString();
	}

	return s_machinePrefix + GetMachineHash() + QLatin1Char(':') + QString::fromLatin1(data.toBase64());
}


CMachineBinding::ReadResult CMachineBinding::Read(const QString& binding, Identity& identity) const
{
	if (m_protectorPtr != nullptr){
		if (!binding.startsWith(s_protectedPrefix)){
			return ReadResult::Foreign;
		}

		const QByteArray protectedData = QByteArray::fromBase64(binding.mid(s_protectedPrefix.size()).toLatin1());
		if (UnprotectIdentity(protectedData, identity)){
			return ReadResult::Own;
		}

		// The protector does not tell why it failed. The text is foreign only if the protection works for own data:
		// otherwise a temporary failure would cost the agent its approval on the server
		if (!IsProtectorWorking()){
			return ReadResult::Unavailable;
		}

		return UnprotectIdentity(protectedData, identity) ? ReadResult::Own : ReadResult::Foreign;
	}

	if (m_machineId.isEmpty()){
		return ReadResult::Unavailable;
	}

	const QStringList parts = binding.split(QLatin1Char(':'));
	if (parts.size() != 3 || !binding.startsWith(s_machinePrefix) || parts[1] != GetMachineHash()){
		return ReadResult::Foreign;
	}

	const QStringList ids = QString::fromUtf8(QByteArray::fromBase64(parts[2].toLatin1())).split(s_separator);
	if (ids.size() != 2 || ids[0].isEmpty()){
		return ReadResult::Foreign;
	}

	identity.installationId = ids[0];
	identity.agentId = ids[1];

	return ReadResult::Own;
}


// private methods

bool CMachineBinding::IsProtectorWorking() const
{
	const QByteArray sample = QByteArrayLiteral("Agentino agent identity");
	QByteArray protectedSample;
	QByteArray readSample;

	return m_protectorPtr->Protect(sample, protectedSample)
				&& m_protectorPtr->Unprotect(protectedSample, readSample)
				&& readSample == sample;
}


bool CMachineBinding::UnprotectIdentity(const QByteArray& protectedData, Identity& identity) const
{
	QByteArray data;
	if (protectedData.isEmpty() || !m_protectorPtr->Unprotect(protectedData, data)){
		return false;
	}

	const QStringList ids = QString::fromUtf8(data).split(s_separator);
	if (ids.size() != 2 || ids[0].isEmpty()){
		return false;
	}

	identity.installationId = ids[0];
	identity.agentId = ids[1];

	return true;
}


QString CMachineBinding::GetMachineHash() const
{
	// machine-id(5): the id is confidential, an application derives an own value from it with a keyed hash
	return QString::fromLatin1(QMessageAuthenticationCode::hash(
				QByteArrayLiteral("Agentino agent identity"),
				m_machineId,
				QCryptographicHash::Sha256).toHex());
}


} // namespace agentgql
