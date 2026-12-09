// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QAtomicInt>
#include <QtCore/QObject>

// ACF includes
#include <icomp/CComponentBase.h>
#include <imod/IModel.h>
#include <imod/CSingleModelObserverBase.h>

// ImtCore includes
#include <imtcom/IConnectionController.h>
#include <imtcom/IServerConnectionInterface.h>
#include <imtfile/IFileDownloadLinkProvider.h>
#include <imtfile/IFileSystemChangeNotifier.h>
#include <imtfile/IFileSystemStructureProvider.h>


namespace agentinogql
{


/**
	File system the folders of the versions of the services are chosen in: the version repository when the host of its
	server is set, otherwise the file system of this server. The second is a temporary mode: the versions on the disk of
	this server are sent to the agents by this server, the versions in the repository the agents download from the
	repository by its download links (imtfile::IFileDownloadLinkProvider, given while the repository is used).

	The file system is chosen for every call, so a change of the settings takes effect with the next request.
	'RepositoryServer' is read in the worker threads of the requests: give it a copy that is safe there
	(CSynchronizedServerConnectionComp), not the parameter of the settings.

	The changes of the folders (imtfile::IFileSystemChangeNotifier) are those of the version repository: its subscription
	OnFileSystemChanged ('RepositoryChangeNotifier'). While the repository is not used no folder is watched here (AddWatch
	fails): the folders on the disk of this server are watched by the caller. The connection of the subscriptions
	('RepositoryConnection') is opened while the host of the repository is set and closed when it is cleared, so a server
	without a repository does not try to connect to it. The connection is touched first once the event loop runs, on the
	main thread: the component may be created before the application (with the components created at the start), and
	the WebSocket client of the connection cannot be created without it.
*/
class CServiceVersionFileSystemComp:
			public icomp::CComponentBase,
			protected imod::CSingleModelObserverBase,
			virtual public imtfile::IFileSystemStructureProvider,
			virtual public imtfile::IFileDownloadLinkProvider,
			virtual public imtfile::IFileSystemChangeNotifier
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CServiceVersionFileSystemComp);
		I_REGISTER_INTERFACE(imtfile::IFileSystemStructureProvider);
		I_REGISTER_INTERFACE(imtfile::IFileDownloadLinkProvider);
		I_REGISTER_INTERFACE(imtfile::IFileSystemChangeNotifier);
		I_ASSIGN(m_repositoryServerCompPtr, "RepositoryServer", "Server of the version repository; no host - the repository is not used", true, "RepositoryServer");
		I_ASSIGN_TO(m_repositoryServerModelCompPtr, m_repositoryServerCompPtr, false);
		I_ASSIGN(m_repositoryChangeNotifierCompPtr, "RepositoryChangeNotifier", "Changes of the folders of the version repository (its subscription OnFileSystemChanged); without it the folders of the repository are not watched", false, "RepositoryChangeNotifier");
		I_ASSIGN(m_repositoryConnectionCompPtr, "RepositoryConnection", "Connection of the subscriptions to the version repository: opened while the host of the repository is set, closed otherwise", false, "RepositoryConnection");
		I_ASSIGN(m_repositoryFileSystemCompPtr, "RepositoryFileSystem", "File system of the version repository", true, "RepositoryFileSystem");
		I_ASSIGN(m_repositoryDownloadLinksCompPtr, "RepositoryDownloadLinks", "Download links of the files of the version repository; without it no links are given", false, "RepositoryDownloadLinks");
		I_ASSIGN(m_serverFileSystemCompPtr, "ServerFileSystem", "File system of this server, used while the repository is not", true, "ServerFileSystem");
	I_END_COMPONENT;

	// reimplemented (imtfile::IFileSystemStructureProvider)
	virtual bool GetEntries(
				const FileSystemQuery& query,
				FileSystemListing& result,
				QString& error) const override;
	virtual bool Stat(
				const QString& path,
				FileSystemEntry& entry,
				QString& error) const override;

	// reimplemented (imtfile::IFileDownloadLinkProvider)
	/**
		A link of a file of the version repository (an archive of a version the agents download from it); the files on
		the disk of this server have no links: this server sends them itself.
	*/
	virtual bool GetDownloadLink(
				const QString& path,
				DownloadLink& link,
				QString& error) const override;

	// reimplemented (imtfile::IFileSystemChangeNotifier)
	/**
		A watch of a folder of the version repository; it fails while the repository is not used.
	*/
	virtual bool AddWatch(
				const QString& path,
				imtfile::IFileSystemChangeListener& listener,
				QByteArray& watchId,
				QString& error) override;
	virtual void RemoveWatch(const QByteArray& watchId) override;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

	// reimplemented (imod::CSingleModelObserverBase)
	virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override;

private:
	/**
		Whether the version repository is used: the host of its server is set.
	*/
	bool IsRepositoryUsed() const;

	/**
		Open the connection of the subscriptions to the repository while it is used, close it otherwise.
	*/
	void UpdateRepositoryConnection();

	/**
		\param error [OUTPUT] - why there is no file system
		\return the file system for the current settings; nullptr when it is not set
	*/
	const imtfile::IFileSystemStructureProvider* GetCurrentFileSystem(QString& error) const;

private:
	I_REF(imtcom::IServerConnectionInterface, m_repositoryServerCompPtr);
	I_REF(imod::IModel, m_repositoryServerModelCompPtr);
	I_REF(imtfile::IFileSystemChangeNotifier, m_repositoryChangeNotifierCompPtr);
	I_REF(imtcom::IConnectionController, m_repositoryConnectionCompPtr);
	I_REF(imtfile::IFileSystemStructureProvider, m_repositoryFileSystemCompPtr);
	I_REF(imtfile::IFileDownloadLinkProvider, m_repositoryDownloadLinksCompPtr);
	I_REF(imtfile::IFileSystemStructureProvider, m_serverFileSystemCompPtr);

	/**
		Receiver of the first update of the connection: it runs on the main thread once the event loop does.
	*/
	QObject m_mainThreadContext;

	/**
		Set once the first update of the connection runs: the changes of the settings update it from then on.
	*/
	QAtomicInt m_isConnectionStarted;
};


} // namespace agentinogql
