// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CRemoteDesktopIceServersTest.h"


// Agentino includes
#include <agentinogql/CRemoteDesktopIceServersComp.h>


typedef agentinogql::CRemoteDesktopIceServersComp Servers;


void CRemoteDesktopIceServersTest::TurnCredentialsTest_data()
{
	QTest::addColumn<QByteArray>("secret");
	QTest::addColumn<QByteArray>("userId");
	QTest::addColumn<QString>("username");
	QTest::addColumn<QString>("credential");

	// Expected values made with another implementation of HMAC-SHA1 (Node.js crypto)
	QTest::newRow("user") << QByteArray("north") << QByteArray("alice")
				<< QStringLiteral("1767225600:alice") << QStringLiteral("qnVCfmDqv+5N7tpxKH0liO/huIU=");
	QTest::newRow("no user, UTF-8 secret") << QStringLiteral("s3cr\u00e9t").toUtf8() << QByteArray()
				<< QStringLiteral("1767225600:agentino") << QStringLiteral("kiQfyHfwSDtc8uiksrG8oJpJv+c=");
}


void CRemoteDesktopIceServersTest::TurnCredentialsTest()
{
	QFETCH(QByteArray, secret);
	QFETCH(QByteArray, userId);
	QFETCH(QString, username);
	QFETCH(QString, credential);

	QString madeUsername;
	QString madeCredential;
	Servers::MakeTurnCredentials(secret, userId, 1767225600, madeUsername, madeCredential);
	QCOMPARE(madeUsername, username);
	QCOMPARE(madeCredential, credential);
}


void CRemoteDesktopIceServersTest::ParseServersTest()
{
	QStringList problems;
	const QList<Servers::IceServer> servers = Servers::ParseServers(
				QStringLiteral(" stun:stun.example.com:3478,\n  TURN:turn.example.com:3478?transport=udp ;\tturns:relay.example.com:443?transport=tcp\r\n"
							"turn:fixed%40user:p%3Ass@static.example.com\nstun:user:ignored@stun2.example.com\n"),
				QByteArray("north"),
				QByteArray("alice"),
				1767225600,
				problems);

	QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
	QCOMPARE(servers.size(), 5);

	QCOMPARE(servers[0].url, QStringLiteral("stun:stun.example.com:3478"));
	QVERIFY(servers[0].username.isEmpty());
	QVERIFY(servers[0].credential.isEmpty());

	// The scheme in lower case, the query kept, the credentials of the session
	QCOMPARE(servers[1].url, QStringLiteral("turn:turn.example.com:3478?transport=udp"));
	QCOMPARE(servers[1].username, QStringLiteral("1767225600:alice"));
	QCOMPARE(servers[1].credential, QStringLiteral("qnVCfmDqv+5N7tpxKH0liO/huIU="));

	QCOMPARE(servers[2].url, QStringLiteral("turns:relay.example.com:443?transport=tcp"));
	QCOMPARE(servers[2].username, QStringLiteral("1767225600:alice"));

	// Fixed credentials out of the URL, percent-decoded, and before the secret
	QCOMPARE(servers[3].url, QStringLiteral("turn:static.example.com"));
	QCOMPARE(servers[3].username, QStringLiteral("fixed@user"));
	QCOMPARE(servers[3].credential, QStringLiteral("p:ss"));

	// STUN takes no credentials
	QCOMPARE(servers[4].url, QStringLiteral("stun:stun2.example.com"));
	QVERIFY(servers[4].username.isEmpty());

	QVERIFY(Servers::ParseServers(QStringLiteral(" \n\t"), QByteArray("north"), QByteArray(), 1, problems).isEmpty());
	QVERIFY(problems.isEmpty());
}


void CRemoteDesktopIceServersTest::LeftOutServersTest_data()
{
	QTest::addColumn<QString>("text");
	QTest::addColumn<QByteArray>("secret");
	QTest::addColumn<QString>("problem");

	QTest::newRow("TURN without the secret") << QStringLiteral("turn:turn.example.com") << QByteArray()
				<< QStringLiteral("'turn:turn.example.com': a TURN server needs the shared secret or credentials in its URL");
	QTest::newRow("no password") << QStringLiteral("turn:user@turn.example.com") << QByteArray("north")
				<< QStringLiteral("'turn:turn.example.com': the credentials in the URL have no password");
	QTest::newRow("other scheme, password not shown") << QStringLiteral("http://user:secret@example.com") << QByteArray("north")
				<< QStringLiteral("'http:***@example.com': not a STUN or TURN server (stun:, turn:, turns:)");
	QTest::newRow("no scheme") << QStringLiteral("stun.example.com:3478") << QByteArray("north")
				<< QStringLiteral("'stun.example.com:3478': not a STUN or TURN server (stun:, turn:, turns:)");
	QTest::newRow("no host") << QStringLiteral("turn:user:secret@") << QByteArray("north")
				<< QStringLiteral("'turn:***@': no host");
	QTest::newRow("port only") << QStringLiteral("stun::3478") << QByteArray("north")
				<< QStringLiteral("'stun::3478': no host");
}


void CRemoteDesktopIceServersTest::LeftOutServersTest()
{
	QFETCH(QString, text);
	QFETCH(QByteArray, secret);
	QFETCH(QString, problem);

	QStringList problems;
	const QList<Servers::IceServer> servers = Servers::ParseServers(text + QStringLiteral(" stun:kept.example.com"), secret, QByteArray("alice"), 1767225600, problems);

	QCOMPARE(problems, QStringList() << problem);
	QCOMPARE(servers.size(), 1);
	QCOMPARE(servers[0].url, QStringLiteral("stun:kept.example.com"));
}


I_ADD_TEST(CRemoteDesktopIceServersTest);


