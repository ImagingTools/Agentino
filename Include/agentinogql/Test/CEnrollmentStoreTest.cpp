// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CEnrollmentStoreTest.h"


// ACF includes
#include <icomp/CComponentBase.h>
#include <icomp/TSimComponentWrap.h>
#include <iser/CCompactXmlMemReadArchive.h>
#include <iser/CCompactXmlMemWriteArchive.h>
#include <istd/TSingleFactory.h>

// ImtCore includes
#include <imtbase/CObjectCollection.h>

// Agentino includes
#include <agentinogql/CAgentEnrollmentRecord.h>
#include <agentinogql/CEnrollmentStoreComp.h>


using agentinogql::EnrollmentRecord;
using agentinogql::EnrollmentStatus;
using agentinogql::GateDecision;


namespace
{


const QByteArray s_agentId = "3b72525b-dd8e-4a4f-a4f3-667a25a88d37";
const QString s_first = "PC-A@example.org";
const QString s_second = "PC-B@example.org";


class CRecordCollectionComp: public icomp::CComponentBase, public imtbase::CObjectCollection
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CRecordCollectionComp);
		I_REGISTER_INTERFACE(imtbase::IObjectCollection);
	I_END_COMPONENT;

	CRecordCollectionComp()
	{
		typedef istd::TSingleFactory<istd::IChangeable, agentinogql::CAgentEnrollmentRecord> RecordFactory;
		RegisterFactory<RecordFactory>("AgentEnrollmentRecord");
	}
};


struct SServer
{
	SServer()
	{
		collection->InitComponent();
		store.SetRef("RecordCollection", collection);
		store.InitComponent();
	}

	GateDecision Announce(const QString& computerName, const QString& installationId = QString())
	{
		agentinogql::IEnrollmentGate::AgentIdentity identity;
		identity.agentId = s_agentId;
		identity.installationId = installationId;

		agentinogql::IEnrollmentGate::AgentAttributes attributes;
		attributes.computerName = computerName;
		attributes.claimedName = computerName;
		attributes.os = "OS of " + computerName;

		EnrollmentRecord record;

		return store.Admit(identity, attributes, record);
	}

	void Approve()
	{
		QString errorMessage;
		QVERIFY(store.Approve(s_agentId, QString(), QString(), errorMessage));
	}

	/** Approved record as a server without the identity check left it. */
	void InsertOlderRecord(const QString& claimedName, const QString& computerName)
	{
		EnrollmentRecord data;
		data.agentId = s_agentId;
		data.status = EnrollmentStatus::Approved;
		data.claimedName = claimedName;
		data.computerName = computerName;

		agentinogql::CAgentEnrollmentRecord record;
		record.SetRecord(data);
		QCOMPARE(collection->InsertNewObject("AgentEnrollmentRecord", "agent", QString(), &record, s_agentId), s_agentId);
	}

	EnrollmentRecord Get() const
	{
		return store.Get(s_agentId);
	}

	icomp::TSimSharedComponentPtr<CRecordCollectionComp> collection;
	icomp::TSimComponentWrap<agentinogql::CEnrollmentStoreComp> store;
};


} // namespace


// private slots

void CEnrollmentStoreTest::FirstContactTest()
{
	SServer server;
	QVERIFY(server.Announce(s_first, "A") == GateDecision::Quarantine);
	QCOMPARE(server.Get().installationId, QString("A"));

	server.Approve();
	QVERIFY(server.Announce(s_first, "A") == GateDecision::Active);
	QVERIFY(server.store.GetIdentityWarning(s_agentId).isEmpty());
}


void CEnrollmentStoreTest::OtherInstallationIsConflictTest()
{
	SServer server;
	server.Announce(s_first, "A");
	server.Approve();

	const EnrollmentRecord before = server.Get();
	QVERIFY(server.Announce(s_second, "B") == GateDecision::Conflict);
	QVERIFY(server.Announce(s_second, "B") == GateDecision::Conflict);

	const EnrollmentRecord after = server.Get();
	QCOMPARE(after.claimedName, s_first);
	QCOMPARE(after.computerName, s_first);
	QCOMPARE(after.installationId, QString("A"));
	QCOMPARE(after.os, before.os);
	QCOMPARE(after.lastSeenAt, before.lastSeenAt);
	QVERIFY(after.status == EnrollmentStatus::Approved);
	// Reported once, not on every announce
	QCOMPARE(after.history.size(), before.history.size() + 1);
	QVERIFY(server.store.GetIdentityWarning(s_agentId).contains(s_second));

	QVERIFY(server.Announce(s_first, "A") == GateDecision::Active);
}


void CEnrollmentStoreTest::RenamedComputerTest()
{
	SServer server;
	server.Announce(s_first, "A");
	server.Approve();
	QVERIFY(server.Announce(s_second, "A") == GateDecision::Active);
	QCOMPARE(server.Get().computerName, s_second);
	QVERIFY(server.store.GetIdentityWarning(s_agentId).isEmpty());
	QVERIFY(server.Announce(s_second, "A") == GateDecision::Active);
}


void CEnrollmentStoreTest::MixedRecordOfOlderServerTest()
{
	// The record of the reported error: name of the first computer, data of the second one
	SServer server;
	server.InsertOlderRecord(s_first, s_second);

	QVERIFY(server.Announce(s_first, "A") == GateDecision::Active);
	QCOMPARE(server.Get().computerName, s_first);
	QCOMPARE(server.Get().installationId, QString("A"));

	QVERIFY(server.Announce(s_second, "B") == GateDecision::Conflict);
	QCOMPARE(server.Get().computerName, s_first);
}


void CEnrollmentStoreTest::CopyConnectsFirstTest()
{
	SServer server;
	server.InsertOlderRecord(s_first, s_first);

	// The copy must not take over the record, although nothing proves a second computer yet
	QVERIFY(server.Announce(s_second, "B") == GateDecision::Active);
	QVERIFY(server.Get().installationId.isEmpty());
	QCOMPARE(server.Get().computerName, s_first);
	QVERIFY(server.Get().os.isEmpty());
	QVERIFY(!server.store.GetIdentityWarning(s_agentId).isEmpty());

	QVERIFY(server.Announce(s_first, "A") == GateDecision::Active);
	QVERIFY(server.Announce(s_second, "B") == GateDecision::Conflict);
}


void CEnrollmentStoreTest::OlderAgentsTest()
{
	SServer server;
	server.store.SetIntAttr("LiveIntervalSec", 1);
	server.Announce(s_first);
	server.Approve();
	QVERIFY(server.Announce(s_second) == GateDecision::Conflict);
	QCOMPARE(server.Get().computerName, s_first);

	// Proven once: the copy is not admitted later either, when the registered computer is switched off
	QTest::qWait(2100);
	QVERIFY(server.Announce(s_second) == GateDecision::Conflict);
	QVERIFY(server.Announce(s_first) == GateDecision::Active);
}


void CEnrollmentStoreTest::OlderAgentAgainstBoundRecordTest()
{
	SServer server;
	server.Announce(s_first, "A");
	server.Approve();
	QVERIFY(server.Announce(s_second) == GateDecision::Conflict);
}


void CEnrollmentStoreTest::ProtectionFailureOfAgentTest()
{
	SServer server;
	server.Announce(s_first, "A");
	server.Approve();
	QVERIFY(server.Announce(s_first) == GateDecision::Active);
	QCOMPARE(server.Get().installationId, QString("A"));
}


void CEnrollmentStoreTest::RenamedOlderAgentIsAcceptedByOperatorTest()
{
	SServer server;
	server.InsertOlderRecord(s_first, s_first);
	QVERIFY(server.Announce(s_second) == GateDecision::Active);
	QCOMPARE(server.Get().computerName, s_first);

	QString errorMessage;
	QVERIFY(server.store.Suspend(s_agentId, true, errorMessage));
	QVERIFY(server.Announce(s_second) == GateDecision::Quarantine);
	QVERIFY(server.store.Suspend(s_agentId, false, errorMessage));
	QCOMPARE(server.Get().claimedName, s_second);
	QCOMPARE(server.Get().computerName, s_second);
	QVERIFY(server.store.GetIdentityWarning(s_agentId).isEmpty());

	QVERIFY(server.Announce(s_second) == GateDecision::Active);
	QVERIFY(server.store.GetIdentityWarning(s_agentId).isEmpty());
}


void CEnrollmentStoreTest::ReconnectRequestTest()
{
	SServer server;
	server.Announce(s_first, "A");
	QVERIFY(!server.store.TakeReconnectRequest(s_agentId));

	server.Announce(s_second, "B");
	QVERIFY(server.store.TakeReconnectRequest(s_agentId));
	QVERIFY(!server.store.TakeReconnectRequest(s_agentId));
}


void CEnrollmentStoreTest::RecordRoundTripTest()
{
	EnrollmentRecord data;
	data.agentId = s_agentId;
	data.installationId = "A";
	data.status = EnrollmentStatus::Approved;
	data.claimedName = s_first;
	data.history.append({EnrollmentStatus::Pending, QDateTime::currentDateTimeUtc(), "first connect"});

	agentinogql::CAgentEnrollmentRecord record;
	record.SetRecord(data);
	iser::CCompactXmlMemWriteArchive writeArchive(nullptr);
	QVERIFY(record.Serialize(writeArchive));

	agentinogql::CAgentEnrollmentRecord readRecord;
	iser::CCompactXmlMemReadArchive readArchive(writeArchive.GetString());
	QVERIFY(readRecord.Serialize(readArchive));
	QCOMPARE(readRecord.GetRecord(s_agentId).installationId, QString("A"));
	QCOMPARE(readRecord.GetRecord(s_agentId).history.size(), 1);
}


void CEnrollmentStoreTest::RecordOfOlderVersionTest()
{
	// The whole collection is stored, as in AgentEnrollment.xml: there the fields of a record are attributes
	SServer older;
	older.InsertOlderRecord(s_first, s_first);
	iser::CCompactXmlMemWriteArchive writeArchive(nullptr);
	QVERIFY(older.collection->Serialize(writeArchive));

	QByteArray xml = writeArchive.GetString();
	QVERIFY2(xml.contains(" InstallationId=\"\""), xml.constData());
	xml.replace(" InstallationId=\"\"", "");

	SServer server;
	iser::CCompactXmlMemReadArchive readArchive(xml);
	QVERIFY(server.collection->Serialize(readArchive));

	const EnrollmentRecord record = server.Get();
	QVERIFY(record.installationId.isEmpty());
	QVERIFY(record.status == EnrollmentStatus::Approved);
	QCOMPARE(record.claimedName, s_first);

	QVERIFY(server.Announce(s_first, "A") == GateDecision::Active);
	QCOMPARE(server.Get().installationId, QString("A"));
}


I_ADD_TEST(CEnrollmentStoreTest);
