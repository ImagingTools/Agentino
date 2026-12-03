// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CServiceVersionFileSystemTest.h"


// ACF includes
#include <icomp/CComponentBase.h>
#include <icomp/TModelCompWrap.h>
#include <icomp/TSimComponentWrap.h>

// ImtCore includes
#include <imtcom/CServerConnectionInterfaceParamComp.h>

// Agentino includes
#include <agentinogql/CServiceVersionFileSystemComp.h>


namespace
{


/**
	File system of the tests: it answers with its name, as the resolved path of a listing and as the name of an entry,
	or with an error when one is given.
*/
class CNamedFileSystemComp:
			public icomp::CComponentBase,
			virtual public imtfile::IFileSystemStructureProvider
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CNamedFileSystemComp);
		I_REGISTER_INTERFACE(imtfile::IFileSystemStructureProvider);
	I_END_COMPONENT;

	QString name;
	QString errorMessage;

	// reimplemented (imtfile::IFileSystemStructureProvider)
	virtual bool GetEntries(const FileSystemQuery& /*query*/, FileSystemListing& result, QString& error) const override
	{
		if (!errorMessage.isEmpty()){
			error = errorMessage;

			return false;
		}

		result.resolvedPath = name;

		return true;
	}

	virtual bool Stat(const QString& /*path*/, FileSystemEntry& entry, QString& error) const override
	{
		if (!errorMessage.isEmpty()){
			error = errorMessage;

			return false;
		}

		entry.name = name;

		return true;
	}
};


typedef icomp::TSimSharedComponentPtr<CNamedFileSystemComp> NamedFileSystem;
typedef icomp::TSimSharedComponentPtr<icomp::TModelCompWrap<imtcom::CServerConnectionInterfaceParamComp>> ServerConnection;
typedef icomp::TSimComponentWrap<agentinogql::CServiceVersionFileSystemComp> ServiceVersionFileSystem;


/**
	The file system of the versions with the file systems of the repository and of the server, and the server of the
	repository with the given host.
*/
struct SFileSystems
{
	explicit SFileSystems(const QString& repositoryHost)
	{
		repositoryServer->InitComponent();
		repositoryServer->SetHost(repositoryHost);

		repository->InitComponent();
		repository->name = QStringLiteral("repository");

		server->InitComponent();
		server->name = QStringLiteral("server");

		fileSystem.SetRef("RepositoryServer", repositoryServer);
		fileSystem.SetRef("RepositoryFileSystem", repository);
		fileSystem.SetRef("ServerFileSystem", server);
		fileSystem.InitComponent();
	}

	/**
		\return the name of the file system that lists a folder, empty on failure
	*/
	QString ListingFileSystem()
	{
		imtfile::IFileSystemStructureProvider::FileSystemQuery query;
		query.path = QStringLiteral("/Releases");

		imtfile::IFileSystemStructureProvider::FileSystemListing listing;
		QString error;

		return fileSystem.GetEntries(query, listing, error) ? listing.resolvedPath : QString();
	}

	/**
		\return the name of the file system that gives the entry of a path, empty on failure
	*/
	QString StatFileSystem()
	{
		imtfile::IFileSystemStructureProvider::FileSystemEntry entry;
		QString error;

		return fileSystem.Stat(QStringLiteral("/Releases/1.0"), entry, error) ? entry.name : QString();
	}

	ServerConnection repositoryServer;
	NamedFileSystem repository;
	NamedFileSystem server;
	ServiceVersionFileSystem fileSystem;
};


} // namespace


// private slots

void CServiceVersionFileSystemTest::ServerFileSystemWithoutRepositoryTest()
{
	SFileSystems fileSystems{QString()};

	QCOMPARE(fileSystems.ListingFileSystem(), QStringLiteral("server"));
	QCOMPARE(fileSystems.StatFileSystem(), QStringLiteral("server"));
}


void CServiceVersionFileSystemTest::RepositoryWithItsHostTest()
{
	SFileSystems fileSystems{QStringLiteral("repository.local")};

	QCOMPARE(fileSystems.ListingFileSystem(), QStringLiteral("repository"));
	QCOMPARE(fileSystems.StatFileSystem(), QStringLiteral("repository"));
}


void CServiceVersionFileSystemTest::ChoiceFollowsSettingsTest()
{
	SFileSystems fileSystems{QString()};
	QCOMPARE(fileSystems.ListingFileSystem(), QStringLiteral("server"));

	fileSystems.repositoryServer->SetHost(QStringLiteral("repository.local"));
	QCOMPARE(fileSystems.ListingFileSystem(), QStringLiteral("repository"));

	fileSystems.repositoryServer->SetHost(QString());
	QCOMPARE(fileSystems.StatFileSystem(), QStringLiteral("server"));
}


void CServiceVersionFileSystemTest::ErrorOfChosenFileSystemTest()
{
	SFileSystems fileSystems{QStringLiteral("repository.local")};
	fileSystems.repository->errorMessage = QStringLiteral("The folder does not exist");

	imtfile::IFileSystemStructureProvider::FileSystemQuery query;
	imtfile::IFileSystemStructureProvider::FileSystemListing listing;
	QString error;
	QVERIFY(!fileSystems.fileSystem.GetEntries(query, listing, error));
	QCOMPARE(error, QStringLiteral("The folder does not exist"));
}


I_ADD_TEST(CServiceVersionFileSystemTest);


