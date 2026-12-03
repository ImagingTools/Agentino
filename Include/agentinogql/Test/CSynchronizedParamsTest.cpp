// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CSynchronizedParamsTest.h"


// STL includes
#include <memory>

// Qt includes
#include <QtCore/QAtomicInt>
#include <QtCore/QThread>
#include <QtCore/QUrl>

// ACF includes
#include <icomp/TModelCompWrap.h>
#include <icomp/TSimComponentWrap.h>
#include <iprm/CTextParamComp.h>

// ImtCore includes
#include <imtcom/CServerConnectionInterfaceParamComp.h>

// Agentino includes
#include <agentinogql/CSynchronizedServerConnectionComp.h>
#include <agentinogql/CSynchronizedTextParamComp.h>


namespace
{


typedef icomp::TSimSharedComponentPtr<icomp::TModelCompWrap<iprm::CTextParamComp>> TextParam;
typedef icomp::TSimComponentWrap<agentinogql::CSynchronizedTextParamComp> TextParamCopy;
typedef icomp::TSimSharedComponentPtr<icomp::TModelCompWrap<imtcom::CServerConnectionInterfaceParamComp>> ServerConnection;
typedef icomp::TSimComponentWrap<agentinogql::CSynchronizedServerConnectionComp> ServerConnectionCopy;


/**
	A text parameter of the settings and its copy.
*/
struct STextParam
{
	explicit STextParam(const QString& text)
	{
		source->InitComponent();
		source->SetText(text);

		copy.SetRef("Source", source);
		copy.InitComponent();
	}

	TextParam source;
	TextParamCopy copy;
};


/**
	A server connection of the settings (HTTP and WebSocket ports) and its copy.
*/
struct SServerConnection
{
	SServerConnection()
	{
		source->InitComponent();
		source->RegisterProtocol(imtcom::IServerConnectionInterface::PT_HTTP);
		source->SetPort(imtcom::IServerConnectionInterface::PT_HTTP, 7380);
		source->RegisterProtocol(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
		source->SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, 7381);
		source->SetHost(QStringLiteral("repository.local"));

		copy.SetRef("Source", source);
		copy.InitComponent();
	}

	ServerConnection source;
	ServerConnectionCopy copy;
};


} // namespace


// private slots

void CSynchronizedParamsTest::TextCopyFollowsSourceTest()
{
	STextParam param(QStringLiteral("first"));
	QCOMPARE(param.copy.GetText(), QStringLiteral("first"));

	param.source->SetText(QStringLiteral("second"));
	QCOMPARE(param.copy.GetText(), QStringLiteral("second"));

	param.source->SetText(QString());
	QVERIFY(param.copy.GetText().isEmpty());
}


void CSynchronizedParamsTest::TextCopyIsReadOnlyTest()
{
	STextParam param(QStringLiteral("first"));
	QVERIFY(param.copy.IsReadOnly());

	param.copy.SetText(QStringLiteral("changed"));
	QCOMPARE(param.copy.GetText(), QStringLiteral("first"));
	QCOMPARE(param.source->GetText(), QStringLiteral("first"));
}


void CSynchronizedParamsTest::TextCopyReadInOtherThreadsTest()
{
	// The settings change in this thread while two other threads read the copy, as the requests of the server do
	const QStringList texts{QStringLiteral("initial"), QStringLiteral("first login"), QStringLiteral("second login")};
	STextParam param(texts[0]);

	QAtomicInt isReading(1);
	QAtomicInt readerCount(0);
	QAtomicInt unknownTextCount(0);
	const auto read = [&param, &texts, &isReading, &readerCount, &unknownTextCount](){
		readerCount.fetchAndAddRelease(1);

		while (isReading.loadAcquire() != 0){
			if (!texts.contains(param.copy.GetText())){
				unknownTextCount.fetchAndAddRelaxed(1);
			}
		}
	};

	std::unique_ptr<QThread> firstReaderPtr(QThread::create(read));
	std::unique_ptr<QThread> secondReaderPtr(QThread::create(read));
	firstReaderPtr->start();
	secondReaderPtr->start();

	// The changes begin when both threads read
	while (readerCount.loadAcquire() < 2){
		QThread::yieldCurrentThread();
	}

	for (int changeIndex = 0; changeIndex < 20000; ++changeIndex){
		param.source->SetText(texts[1 + (changeIndex % 2)]);
	}

	isReading.storeRelease(0);
	QVERIFY(firstReaderPtr->wait(10000));
	QVERIFY(secondReaderPtr->wait(10000));

	QCOMPARE(unknownTextCount.loadRelaxed(), 0);
	QCOMPARE(param.copy.GetText(), texts[2]);
}


void CSynchronizedParamsTest::ServerConnectionCopyFollowsSourceTest()
{
	SServerConnection connection;
	QCOMPARE(connection.copy.GetHost(), QStringLiteral("repository.local"));
	QCOMPARE(connection.copy.GetPort(imtcom::IServerConnectionInterface::PT_HTTP), 7380);
	QCOMPARE(connection.copy.GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET), 7381);
	QCOMPARE(connection.copy.GetSupportedProtocols().size(), 2);

	connection.source->SetConnectionFlags(imtcom::IServerConnectionInterface::CF_SECURE);
	connection.source->SetPort(imtcom::IServerConnectionInterface::PT_HTTP, 7390);

	QUrl url;
	QVERIFY(connection.copy.GetUrl(imtcom::IServerConnectionInterface::PT_HTTP, url));
	QCOMPARE(url, QUrl(QStringLiteral("https://repository.local:7390")));

	// No host: the repository is not used
	connection.source->SetHost(QString());
	QVERIFY(connection.copy.GetHost().isEmpty());
}


void CSynchronizedParamsTest::ServerConnectionCopyIsReadOnlyTest()
{
	SServerConnection connection;
	const imtcom::IServerConnectionInterface& source = *connection.source;
	const int sourceFlags = source.GetConnectionFlags();
	const bool isSecure = (sourceFlags & imtcom::IServerConnectionInterface::CF_SECURE) != 0;

	connection.copy.SetHost(QStringLiteral("other.local"));
	connection.copy.SetPort(imtcom::IServerConnectionInterface::PT_HTTP, 1);
	connection.copy.SetConnectionFlags(imtcom::IServerConnectionInterface::WithSecureMode(sourceFlags, !isSecure));

	QCOMPARE(connection.copy.GetHost(), QStringLiteral("repository.local"));
	QCOMPARE(connection.copy.GetPort(imtcom::IServerConnectionInterface::PT_HTTP), 7380);
	QCOMPARE(connection.copy.GetConnectionFlags(), sourceFlags);
	QCOMPARE(source.GetHost(), QStringLiteral("repository.local"));
}


I_ADD_TEST(CSynchronizedParamsTest);


