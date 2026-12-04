// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CVersionRepositoryFileSystemTest.h"


// STL includes
#include <utility>

// Qt includes
#include <QtCore/QSet>

// ACF includes
#include <icomp/CComponentBase.h>
#include <icomp/TSimComponentWrap.h>

// ImtCore includes
#include <imtclientgql/IGqlClient.h>
#include <imtclientgql/IRemoteSession.h>
#include <imtgql/CGqlContext.h>

// Agentino includes
#include <agentinogql/CVersionRepositoryFileSystemComp.h>


namespace
{


/**
	Remote file system of the tests: it lists the given folders and finds an entry or fails with the given errors.
*/
class CRemoteFileSystemComp:
			public icomp::CComponentBase,
			virtual public imtfile::IFileSystemStructureProvider
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CRemoteFileSystemComp);
		I_REGISTER_INTERFACE(imtfile::IFileSystemStructureProvider);
	I_END_COMPONENT;

	bool isEntryFound = false;
	QString entryError = QStringLiteral("Unable to get the entry");
	QSet<QString> listedFolders;
	// Paths of the entries (folders) every listed folder has
	QStringList listedEntries;
	QString listingError = QStringLiteral("Unable to get the entries");
	mutable int listingCount = 0;

	// reimplemented (imtfile::IFileSystemStructureProvider)
	virtual bool GetEntries(const FileSystemQuery& query, FileSystemListing& result, QString& error) const override
	{
		++listingCount;

		if (!listedFolders.contains(query.path)){
			error = listingError;

			return false;
		}

		result.resolvedPath = query.path;

		for (const QString& entryPath : listedEntries){
			FileSystemEntry entry;
			entry.name = entryPath.section(QLatin1Char('/'), -1);
			entry.path = entryPath;
			entry.type = FileSystemEntry::Type::Dir;

			result.entries << entry;
		}

		return true;
	}

	virtual bool Stat(const QString& path, FileSystemEntry& entry, QString& error) const override
	{
		if (!isEntryFound){
			error = entryError;

			return false;
		}

		entry.path = path;
		entry.type = FileSystemEntry::Type::Dir;

		return true;
	}
};


/**
	Session of the tests: signed in or refused.
*/
class CSessionComp:
			public icomp::CComponentBase,
			virtual public imtclientgql::IRemoteSession
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CSessionComp);
		I_REGISTER_INTERFACE(imtclientgql::IRemoteSession);
	I_END_COMPONENT;

	bool isSignedIn = true;
	int contextCount = 0;

	// reimplemented (imtclientgql::IRemoteSession)
	virtual imtgql::IGqlContextSharedPtr CreateRequestContext(QString& error) override
	{
		++contextCount;

		if (!isSignedIn){
			error = QStringLiteral("The remote server refused the sign-in");

			return imtgql::IGqlContextSharedPtr();
		}

		imtgql::IGqlContextUniquePtr contextPtr(new imtgql::CGqlContext);
		contextPtr->SetToken(QByteArrayLiteral("session-token"));

		return imtgql::IGqlContextSharedPtr::CreateFromUnique(std::move(contextPtr));
	}

	virtual void OnTokenRejected(const QByteArray& /*token*/) override
	{
	}
};


/**
	API client of the tests: every request ends with the given category; it keeps the token of the last request.
*/
class CClientComp:
			public icomp::CComponentBase,
			virtual public imtclientgql::IGqlClient
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CClientComp);
		I_REGISTER_INTERFACE(imtclientgql::IGqlClient);
	I_END_COMPONENT;

	ErrorCategory category = EC_ACCESS_DENIED;
	mutable int requestCount = 0;
	mutable QByteArray lastToken;

	// reimplemented (imtclientgql::IGqlClient)
	virtual GqlResult SendRequest(GqlRequestPtr requestPtr, imtbase::IUrlParam* /*urlParamPtr*/) const override
	{
		++requestCount;

		const imtgql::IGqlContext* contextPtr = requestPtr.IsValid() ? requestPtr->GetRequestContext() : nullptr;
		lastToken = (contextPtr != nullptr) ? contextPtr->GetToken() : QByteArrayLiteral("<no context>");

		GqlResult result;
		result.errorCategory = category;
		result.errorMessage = QStringLiteral("The request failed");

		return result;
	}

	virtual bool SendRequestNoWait(GqlRequestPtr /*requestPtr*/, imtbase::IUrlParam* /*urlParamPtr*/) const override
	{
		return false;
	}
};


typedef icomp::TSimSharedComponentPtr<CRemoteFileSystemComp> RemoteFileSystem;
typedef icomp::TSimSharedComponentPtr<CSessionComp> Session;
typedef icomp::TSimSharedComponentPtr<CClientComp> Client;
typedef icomp::TSimComponentWrap<agentinogql::CVersionRepositoryFileSystemComp> RepositoryFileSystem;


/**
	The file system of the repository over the remote file system, the session and the client of the tests.
*/
struct SRepository
{
	SRepository()
	{
		remoteFileSystem->InitComponent();
		session->InitComponent();
		client->InitComponent();

		fileSystem.SetRef("FileSystem", remoteFileSystem);
		fileSystem.SetRef("Session", session);
		fileSystem.SetRef("Client", client);
		fileSystem.InitComponent();
	}

	/**
		\return the error of the entry of the path, empty when it is found
	*/
	QString StatError(const QString& path)
	{
		imtfile::IFileSystemStructureProvider::FileSystemEntry entry;
		QString error;

		return fileSystem.Stat(path, entry, error) ? QString() : error;
	}

	RemoteFileSystem remoteFileSystem;
	Session session;
	Client client;
	RepositoryFileSystem fileSystem;
};


} // namespace


// private slots

void CVersionRepositoryFileSystemTest::SuccessTest()
{
	SRepository repository;
	repository.remoteFileSystem->isEntryFound = true;

	QVERIFY(repository.StatError(QStringLiteral("/Releases/Windows/Puma")).isEmpty());
	QCOMPARE(repository.client->requestCount, 0);
	QCOMPARE(repository.session->contextCount, 0);
}


void CVersionRepositoryFileSystemTest::NoConnectionTest_data()
{
	QTest::addColumn<int>("category");

	QTest::newRow("no connection") << static_cast<int>(imtclientgql::IGqlClient::EC_NETWORK);
	QTest::newRow("no answer in time") << static_cast<int>(imtclientgql::IGqlClient::EC_TIMEOUT);
	QTest::newRow("no valid address") << static_cast<int>(imtclientgql::IGqlClient::EC_INTERNAL);
}


void CVersionRepositoryFileSystemTest::NoConnectionTest()
{
	QFETCH(int, category);

	SRepository repository;
	repository.client->category = static_cast<imtclientgql::IGqlClient::ErrorCategory>(category);

	QVERIFY(repository.StatError(QStringLiteral("/Releases/Windows/Puma")).startsWith(QStringLiteral("Unable to connect to the version repository")));
	QCOMPARE(repository.session->contextCount, 0);
}


void CVersionRepositoryFileSystemTest::RefusedSignInTest()
{
	SRepository repository;
	repository.session->isSignedIn = false;

	QVERIFY(repository.StatError(QStringLiteral("/Releases/Windows/Puma")).startsWith(QStringLiteral("The version repository did not accept the sign-in")));
	QCOMPARE(repository.remoteFileSystem->listingCount, 0);
}


void CVersionRepositoryFileSystemTest::NotFoundTest()
{
	SRepository repository;
	repository.remoteFileSystem->listedFolders = {QStringLiteral("/Releases/Windows")};

	QCOMPARE(repository.StatError(QStringLiteral("/Releases/Windows/Puma")), QStringLiteral("'/Releases/Windows/Puma' was not found in the version repository"));

	// Another entry of the folder, and the same name in another letter case, are not the entry
	repository.remoteFileSystem->listedEntries = {QStringLiteral("/Releases/Windows/Lisa"), QStringLiteral("/Releases/Windows/puma")};
	QCOMPARE(repository.StatError(QStringLiteral("/Releases/Windows/Puma")), QStringLiteral("'/Releases/Windows/Puma' was not found in the version repository"));
}


void CVersionRepositoryFileSystemTest::EntryInListingTest()
{
	// The entry failed, but the listing of its folder has it (e.g. a passing failure): not "not found"
	SRepository repository;
	repository.remoteFileSystem->entryError = QStringLiteral("The request timed out");
	repository.remoteFileSystem->listedFolders = {QStringLiteral("/Releases/Windows")};
	repository.remoteFileSystem->listedEntries = {QStringLiteral("/Releases/Windows/Puma")};

	QCOMPARE(repository.StatError(QStringLiteral("/Releases/Windows/Puma")),
				QStringLiteral("The version repository returned an error: The request timed out"));

	// A trailing '/' of the path is ignored, as the remote file system ignores it
	QCOMPARE(repository.StatError(QStringLiteral("/Releases/Windows/Puma/")),
				QStringLiteral("The version repository returned an error: The request timed out"));
}


void CVersionRepositoryFileSystemTest::RepositoryErrorTest()
{
	SRepository repository;
	repository.remoteFileSystem->entryError = QStringLiteral("The folder '/Releases/Windows' does not exist");

	QCOMPARE(repository.StatError(QStringLiteral("/Releases/Windows/Puma")),
				QStringLiteral("The version repository returned an error: The folder '/Releases/Windows' does not exist"));

	// The root has no folder to look in
	QVERIFY(repository.StatError(QStringLiteral("/")).startsWith(QStringLiteral("The version repository returned an error")));
}


void CVersionRepositoryFileSystemTest::ListingErrorTest()
{
	SRepository repository;
	repository.remoteFileSystem->listingError = QStringLiteral("Access to the folder is denied");

	imtfile::IFileSystemStructureProvider::FileSystemQuery query;
	query.path = QStringLiteral("/Releases");
	imtfile::IFileSystemStructureProvider::FileSystemListing listing;
	QString error;
	QVERIFY(!repository.fileSystem.GetEntries(query, listing, error));
	QCOMPARE(error, QStringLiteral("The version repository returned an error: Access to the folder is denied"));
	QCOMPARE(repository.remoteFileSystem->listingCount, 1);
}


void CVersionRepositoryFileSystemTest::ProbeWithoutTokenTest()
{
	SRepository repository;
	repository.session->isSignedIn = false;

	repository.StatError(QStringLiteral("/Releases/Windows/Puma"));
	QCOMPARE(repository.client->requestCount, 1);
	QVERIFY(repository.client->lastToken.isEmpty());
}


I_ADD_TEST(CVersionRepositoryFileSystemTest);


