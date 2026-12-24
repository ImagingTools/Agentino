// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMutex>

// ACF includes
#include <ilog/TLoggerCompWrap.h>
#include <iprm/ITextParam.h>

// ImtCore includes
#include <imtcrypt/ISecretProtector.h>

// Agentino includes
#include <agentgql/CMachineBinding.h>
#include <agentgql/IAgentIdentity.h>


namespace agentgql
{


/**
	Agent id of this installation, bound to the computer.

	The id is kept in the settings of the agent. Settings copied to another computer (a prepared configuration, a copied
	folder) would bring the id along, and the server would take both computers for one agent. A machine binding stored
	next to the id (see CMachineBinding) reveals the copy:

	- no id: a new id and a binding are created
	- id without binding (settings of an older version): the id is kept, a binding is created
	- binding of this computer for the same id: nothing to do
	- binding of this computer for another id: the id was changed by hand, it is kept and bound again
	- binding of another computer: a new id is created
	- binding cannot be checked: the id is kept, the installation id is unknown

	The id is resolved on creation, after 'SettingsPersistence' has loaded the settings, and is read-only for the users of
	this component. A change of the settings file takes effect with the next start.
*/
class CAgentIdentityComp:
			public ilog::CLoggerComponentBase,
			virtual public IAgentIdentity,
			virtual public iprm::ITextParam
{
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CAgentIdentityComp);
		I_REGISTER_INTERFACE(IAgentIdentity);
		I_REGISTER_INTERFACE(iprm::ITextParam);
		I_ASSIGN(m_storedIdCompPtr, "StoredIdParam", "Agent id in the settings", true, "StoredIdParam");
		I_ASSIGN(m_bindingCompPtr, "MachineBindingParam", "Machine binding of the agent id in the settings", true, "MachineBindingParam");
		I_ASSIGN(m_settingsPersistenceCompPtr, "SettingsPersistence", "Loads the settings on its creation, it is created before the id is read", false, "SettingsPersistence");
		I_ASSIGN(m_secretProtectorCompPtr, "SecretProtector", "Protection with the scope of the machine, used on Windows", false, "SecretProtector");
	I_END_COMPONENT;

	CAgentIdentityComp();

	// reimplemented (IAgentIdentity)
	virtual QString GetInstallationId() const override;
	virtual bool RenewIdentity(const QString& reason) override;

	// reimplemented (iprm::ITextParam)
	virtual QString GetText() const override;
	/**
		Does nothing: the id is changed in the settings.
	*/
	virtual void SetText(const QString& text) override;
	virtual bool IsReadOnly() const override;

	// reimplemented (iser::ISerializable)
	/**
		Stores the id; it is not loaded.
	*/
	virtual bool Serialize(iser::IArchive& archive) override;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;

private:
	CMachineBinding GetMachineBinding() const;
	/** Binds \a agentId to this computer and stores both. */
	void SetIdentity(const QString& agentId);
	static QString CreateId();

private:
	I_REF(iprm::ITextParam, m_storedIdCompPtr);
	I_REF(iprm::ITextParam, m_bindingCompPtr);
	I_REF(istd::IPolymorphic, m_settingsPersistenceCompPtr);
	I_REF(imtcrypt::ISecretProtector, m_secretProtectorCompPtr);

	mutable QMutex m_mutex;
	CMachineBinding::Identity m_identity;
	bool m_isRenewed;
};


} // namespace agentgql
