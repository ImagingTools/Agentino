// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CAgentIdentityTest.h"


// Qt includes
#include <QtCore/QSysInfo>

// ACF includes
#include <icomp/CComponentBase.h>
#include <icomp/TMakeComponentWrap.h>
#include <icomp/TSimComponentWrap.h>
#include <iprm/CTextParam.h>

// ImtCore includes
#include <imtcrypt/CSystemSecretProtectorComp.h>

// Agentino includes
#include <agentgql/CAgentIdentityComp.h>
#include <agentgql/CMachineBinding.h>


namespace
{


/**
	Protector of a simulated computer: text of another computer cannot be read, as with DPAPI.
*/
class CTestProtectorComp: public icomp::CComponentBase, virtual public imtcrypt::ISecretProtector
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CTestProtectorComp);
		I_REGISTER_INTERFACE(imtcrypt::ISecretProtector);
	I_END_COMPONENT;

	virtual bool Protect(const QByteArray& secret, QByteArray& protectedSecret) const override
	{
		protectedSecret = machineKey + '|' + secret;

		return isWorking;
	}

	virtual bool Unprotect(const QByteArray& protectedSecret, QByteArray& secret) const override
	{
		if (!isWorking || !protectedSecret.startsWith(machineKey + '|')){
			return false;
		}
		secret = protectedSecret.mid(machineKey.size() + 1);

		return true;
	}

	QByteArray machineKey = "A";
	bool isWorking = true;
};


/**
	Text of the settings. A component without attributes: the simulated iprm::CTextParamComp crashes with MSVC on its
	destruction (initialization of its attributes without context).
*/
typedef icomp::TSimSharedComponentPtr<icomp::TMakeComponentWrap<iprm::CTextParam, iprm::ITextParam>> TextParam;


/**
	One start of the agent with the given settings on the given computer.
*/
struct SAgent
{
	SAgent(const QString& id, const QString& binding, const QByteArray& machineKey = "A", bool isProtectorWorking = true)
	{
		storedId->InitComponent();
		storedId->SetText(id);
		storedBinding->InitComponent();
		storedBinding->SetText(binding);
		protector->machineKey = machineKey;
		protector->isWorking = isProtectorWorking;
		protector->InitComponent();

		identity.SetRef("StoredIdParam", storedId);
		identity.SetRef("MachineBindingParam", storedBinding);
		identity.SetRef("SecretProtector", protector);
		identity.InitComponent();
	}

	TextParam storedId;
	TextParam storedBinding;
	icomp::TSimSharedComponentPtr<CTestProtectorComp> protector;
	icomp::TSimComponentWrap<agentgql::CAgentIdentityComp> identity;
};


} // namespace


// private slots

void CAgentIdentityTest::init()
{
#ifndef Q_OS_WIN
	if (QSysInfo::machineUniqueId().isEmpty()){
		QSKIP("This computer has no machine id");
	}
#endif
}


void CAgentIdentityTest::ProtectedBindingTest()
{
	CTestProtectorComp protector;
	const agentgql::CMachineBinding binding(&protector, QByteArray());
	const QString text = binding.Create({"agent", "installation"});
	QVERIFY(!text.isEmpty());

	agentgql::CMachineBinding::Identity identity;
	QVERIFY(binding.Read(text, identity) == agentgql::CMachineBinding::ReadResult::Own);
	QCOMPARE(identity.agentId, QString("agent"));
	QCOMPARE(identity.installationId, QString("installation"));

	protector.machineKey = "B";
	QVERIFY(binding.Read(text, identity) == agentgql::CMachineBinding::ReadResult::Foreign);

	protector.isWorking = false;
	QVERIFY(binding.Read(text, identity) == agentgql::CMachineBinding::ReadResult::Unavailable);
	QVERIFY(binding.Create({"agent", "installation"}).isEmpty());
}


void CAgentIdentityTest::MachineIdBindingTest()
{
	const QByteArray machineId = "0123456789abcdef0123456789abcdef";
	const agentgql::CMachineBinding binding(nullptr, machineId);
	const QString text = binding.Create({"agent", "installation"});
	QVERIFY(!text.isEmpty());
	QVERIFY(!text.contains(QString::fromLatin1(machineId)));

	agentgql::CMachineBinding::Identity identity;
	QVERIFY(binding.Read(text, identity) == agentgql::CMachineBinding::ReadResult::Own);
	QCOMPARE(identity.agentId, QString("agent"));
	QCOMPARE(identity.installationId, QString("installation"));

	QVERIFY(agentgql::CMachineBinding(nullptr, "other").Read(text, identity) == agentgql::CMachineBinding::ReadResult::Foreign);
	QVERIFY(agentgql::CMachineBinding(nullptr, QByteArray()).Read(text, identity) == agentgql::CMachineBinding::ReadResult::Unavailable);
}


void CAgentIdentityTest::BindingOfOtherPlatformTest()
{
	CTestProtectorComp protector;
	const agentgql::CMachineBinding windows(&protector, QByteArray());
	const agentgql::CMachineBinding linux_(nullptr, "machine");

	agentgql::CMachineBinding::Identity identity;
	QVERIFY(linux_.Read(windows.Create({"agent", "installation"}), identity) == agentgql::CMachineBinding::ReadResult::Foreign);
	QVERIFY(windows.Read(linux_.Create({"agent", "installation"}), identity) == agentgql::CMachineBinding::ReadResult::Foreign);
}


void CAgentIdentityTest::EmptyIdTest()
{
	SAgent agent("", "");
	QVERIFY(!agent.identity.GetText().isEmpty());
	QVERIFY(!agent.identity.GetInstallationId().isEmpty());
	QCOMPARE(agent.storedId->GetText(), agent.identity.GetText());
	QVERIFY(!agent.storedBinding->GetText().isEmpty());
}


void CAgentIdentityTest::SettingsOfOlderVersionTest()
{
	SAgent agent("agent", "");
	QCOMPARE(agent.identity.GetText(), QString("agent"));
	QVERIFY(!agent.identity.GetInstallationId().isEmpty());
	QVERIFY(!agent.storedBinding->GetText().isEmpty());
}


void CAgentIdentityTest::RestartTest()
{
	SAgent first("agent", "");
	SAgent second(first.storedId->GetText(), first.storedBinding->GetText());
	QCOMPARE(second.identity.GetText(), QString("agent"));
	QCOMPARE(second.identity.GetInstallationId(), first.identity.GetInstallationId());
	QCOMPARE(second.storedBinding->GetText(), first.storedBinding->GetText());
}


void CAgentIdentityTest::CopiedSettingsTest()
{
#ifndef Q_OS_WIN
	QSKIP("The component uses the protector on Windows only");
#endif
	SAgent source("agent", "", "A");
	SAgent copy(source.storedId->GetText(), source.storedBinding->GetText(), "B");
	QVERIFY(copy.identity.GetText() != QString("agent"));
	QVERIFY(!copy.identity.GetText().isEmpty());
	QCOMPARE(copy.storedId->GetText(), copy.identity.GetText());
	QVERIFY(copy.identity.GetInstallationId() != source.identity.GetInstallationId());

	SAgent restarted(copy.storedId->GetText(), copy.storedBinding->GetText(), "B");
	QCOMPARE(restarted.identity.GetText(), copy.identity.GetText());
}


void CAgentIdentityTest::IdChangedByHandTest()
{
	SAgent first("agent", "");
	SAgent second("changed", first.storedBinding->GetText());
	QCOMPARE(second.identity.GetText(), QString("changed"));
	QVERIFY(second.identity.GetInstallationId() != first.identity.GetInstallationId());

	SAgent third("changed", second.storedBinding->GetText());
	QCOMPARE(third.identity.GetInstallationId(), second.identity.GetInstallationId());
}


void CAgentIdentityTest::ProtectionFailureTest()
{
#ifndef Q_OS_WIN
	QSKIP("The component uses the protector on Windows only");
#endif
	SAgent first("agent", "");
	SAgent second("agent", first.storedBinding->GetText(), "A", false);
	QCOMPARE(second.identity.GetText(), QString("agent"));
	QVERIFY(second.identity.GetInstallationId().isEmpty());

	// Nothing is lost: the next start with a working protection knows the installation again
	QCOMPARE(second.storedBinding->GetText(), first.storedBinding->GetText());
}


void CAgentIdentityTest::RenewIdentityTest()
{
	SAgent agent("agent", "");
	const QString installationId = agent.identity.GetInstallationId();
	QVERIFY(agent.identity.RenewIdentity("test"));

	const QString renewedId = agent.identity.GetText();
	QVERIFY(renewedId != QString("agent"));
	QCOMPARE(agent.storedId->GetText(), renewedId);
	QVERIFY(agent.identity.GetInstallationId() != installationId);

	QVERIFY(!agent.identity.RenewIdentity("test"));
	QCOMPARE(agent.identity.GetText(), renewedId);
}


void CAgentIdentityTest::SystemProtectorTest()
{
#ifndef Q_OS_WIN
	QSKIP("DPAPI is available on Windows only");
#endif
	icomp::TSimSharedComponentPtr<imtcrypt::CSystemSecretProtectorComp> protector;
	protector->SetBoolAttr("MachineScope", true);
	protector->InitComponent();

	const agentgql::CMachineBinding binding(protector.operator->(), QByteArray());
	const QString text = binding.Create({"agent", "installation"});
	agentgql::CMachineBinding::Identity identity;
	QVERIFY(binding.Read(text, identity) == agentgql::CMachineBinding::ReadResult::Own);
	QCOMPARE(identity.agentId, QString("agent"));

	// A damaged text is no text of this computer
	QString damaged = text;
	damaged[damaged.size() / 2] = damaged[damaged.size() / 2] == QLatin1Char('A') ? QLatin1Char('B') : QLatin1Char('A');
	QVERIFY(binding.Read(damaged, identity) == agentgql::CMachineBinding::ReadResult::Foreign);
}


I_ADD_TEST(CAgentIdentityTest);
