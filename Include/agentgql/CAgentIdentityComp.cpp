// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CAgentIdentityComp.h>


// Qt includes
#include <QtCore/QSysInfo>
#include <QtCore/QUuid>

// ACF includes
#include <iser/CArchiveTag.h>
#include <iser/IArchive.h>


namespace agentgql
{


// public methods

CAgentIdentityComp::CAgentIdentityComp()
	:m_isRenewed(false)
{
}


// reimplemented (IAgentIdentity)

QString CAgentIdentityComp::GetInstallationId() const
{
	QMutexLocker locker(&m_mutex);

	return m_identity.installationId;
}


bool CAgentIdentityComp::RenewIdentity(const QString& reason)
{
	const QString previousId = GetText();

	if (m_isRenewed){
		SendErrorMessage(
					0,
					QStringLiteral("The agent id '%1' was already replaced since the start and is not replaced again. Reason: %2").arg(previousId, reason),
					"CAgentIdentityComp");

		return false;
	}

	m_isRenewed = true;
	SetIdentity(CreateId());

	SendWarningMessage(
				0,
				QStringLiteral("The agent id '%1' was replaced by '%2': %3. The agent has to be approved on the server.").arg(previousId, GetText(), reason),
				"CAgentIdentityComp");

	return true;
}


// reimplemented (iprm::ITextParam)

QString CAgentIdentityComp::GetText() const
{
	QMutexLocker locker(&m_mutex);

	return m_identity.agentId;
}


void CAgentIdentityComp::SetText(const QString& /*text*/)
{
}


bool CAgentIdentityComp::IsReadOnly() const
{
	return true;
}


// reimplemented (iser::ISerializable)

bool CAgentIdentityComp::Serialize(iser::IArchive& archive)
{
	if (!archive.IsStoring()){
		return false;
	}

	static iser::CArchiveTag textTag("Text", "Text", iser::CArchiveTag::TT_LEAF);

	QString text = GetText();
	bool retVal = archive.BeginTag(textTag);
	retVal = retVal && archive.Process(text);
	retVal = retVal && archive.EndTag(textTag);

	return retVal;
}


// protected methods

// reimplemented (icomp::CComponentBase)

void CAgentIdentityComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	// The access creates the persistence, which loads the settings before the id is read below
	if (!m_settingsPersistenceCompPtr.IsValid()){
		SendVerboseMessage("No settings persistence, the agent id is not kept", "CAgentIdentityComp");
	}

	if (!m_storedIdCompPtr.IsValid() || !m_bindingCompPtr.IsValid()){
		SendErrorMessage(0, "The settings of the agent id are not set", "CAgentIdentityComp");

		return;
	}

	const QString storedId = m_storedIdCompPtr->GetText().trimmed();
	const QString binding = m_bindingCompPtr->GetText().trimmed();

	if (storedId.isEmpty()){
		SetIdentity(CreateId());

		return;
	}

	if (binding.isEmpty()){
		SetIdentity(storedId);

		return;
	}

	CMachineBinding::Identity identity;
	switch (GetMachineBinding().Read(binding, identity)){
	case CMachineBinding::ReadResult::Own:
		if (identity.agentId == storedId){
			QMutexLocker locker(&m_mutex);
			m_identity = identity;
		}
		else{
			SendInfoMessage(0, QStringLiteral("The agent id was changed in the settings from '%1' to '%2'").arg(identity.agentId, storedId), "CAgentIdentityComp");
			SetIdentity(storedId);
		}
		break;

	case CMachineBinding::ReadResult::Foreign:
		SetIdentity(CreateId());
		SendWarningMessage(
					0,
					QStringLiteral("The settings of this agent come from another computer: the agent id '%1' was replaced by '%2'. The agent has to be approved on the server.").arg(storedId, GetText()),
					"CAgentIdentityComp");
		break;

	case CMachineBinding::ReadResult::Unavailable:
		{
			QMutexLocker locker(&m_mutex);
			m_identity.agentId = storedId;
		}
		SendErrorMessage(
					0,
					QStringLiteral("It cannot be checked whether the agent id '%1' belongs to this computer, it is used unchanged").arg(storedId),
					"CAgentIdentityComp");
		break;
	}
}


// private methods

CMachineBinding CAgentIdentityComp::GetMachineBinding() const
{
#ifdef Q_OS_WIN
	if (m_secretProtectorCompPtr.IsValid()){
		return CMachineBinding(m_secretProtectorCompPtr.GetPtr(), QByteArray());
	}

	return CMachineBinding(nullptr, QByteArray());
#else
	return CMachineBinding(nullptr, QSysInfo::machineUniqueId());
#endif
}


void CAgentIdentityComp::SetIdentity(const QString& agentId)
{
	CMachineBinding::Identity identity;
	identity.agentId = agentId;
	identity.installationId = CreateId();

	const QString binding = GetMachineBinding().Create(identity);
	if (binding.isEmpty()){
		// An installation id that cannot be stored would look like another computer after the next start
		identity.installationId.clear();

		SendErrorMessage(0, QStringLiteral("The agent id '%1' could not be bound to this computer").arg(agentId), "CAgentIdentityComp");
	}

	{
		QMutexLocker locker(&m_mutex);
		m_identity = identity;
	}

	m_storedIdCompPtr->SetText(agentId);
	m_bindingCompPtr->SetText(binding);
}


QString CAgentIdentityComp::CreateId()
{
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}


} // namespace agentgql
