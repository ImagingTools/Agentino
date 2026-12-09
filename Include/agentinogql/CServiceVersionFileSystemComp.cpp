// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceVersionFileSystemComp.h>


// Qt includes
#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QThread>


namespace agentinogql
{


// public methods

// reimplemented (imtfile::IFileSystemStructureProvider)

bool CServiceVersionFileSystemComp::GetEntries(
			const FileSystemQuery& query,
			FileSystemListing& result,
			QString& error) const
{
	const imtfile::IFileSystemStructureProvider* fileSystemPtr = GetCurrentFileSystem(error);

	return (fileSystemPtr != nullptr) && fileSystemPtr->GetEntries(query, result, error);
}


bool CServiceVersionFileSystemComp::Stat(
			const QString& path,
			FileSystemEntry& entry,
			QString& error) const
{
	const imtfile::IFileSystemStructureProvider* fileSystemPtr = GetCurrentFileSystem(error);

	return (fileSystemPtr != nullptr) && fileSystemPtr->Stat(path, entry, error);
}


// reimplemented (imtfile::IFileDownloadLinkProvider)

bool CServiceVersionFileSystemComp::GetDownloadLink(
			const QString& path,
			DownloadLink& link,
			QString& error) const
{
	if (!m_repositoryServerCompPtr.IsValid() || m_repositoryServerCompPtr->GetHost().isEmpty()){
		error = QStringLiteral("The server of the version repository is not set in the settings");

		return false;
	}

	if (!m_repositoryDownloadLinksCompPtr.IsValid()){
		error = QStringLiteral("The download links of the version repository are not configured");

		return false;
	}

	return m_repositoryDownloadLinksCompPtr->GetDownloadLink(path, link, error);
}


// reimplemented (imtfile::IFileSystemChangeNotifier)

bool CServiceVersionFileSystemComp::AddWatch(
			const QString& path,
			imtfile::IFileSystemChangeListener& listener,
			QByteArray& watchId,
			QString& error)
{
	if (!IsRepositoryUsed()){
		error = QStringLiteral("The version repository is not used: its folders are not watched");

		return false;
	}

	if (!m_repositoryChangeNotifierCompPtr.IsValid()){
		error = QStringLiteral("The changes of the folders of the version repository are not configured");

		return false;
	}

	return m_repositoryChangeNotifierCompPtr->AddWatch(path, listener, watchId, error);
}


void CServiceVersionFileSystemComp::RemoveWatch(const QByteArray& watchId)
{
	// The watches are those of the repository only (a watch stays one when the repository is no longer used)
	if (m_repositoryChangeNotifierCompPtr.IsValid()){
		m_repositoryChangeNotifierCompPtr->RemoveWatch(watchId);
	}
}


// protected methods

// reimplemented (icomp::CComponentBase)

void CServiceVersionFileSystemComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	// The connection (its WebSocket client) cannot be created before the application, and this component is created
	// before it with the components created at the start: the connection is updated first once the event loop runs,
	// on the main thread, whatever thread the component is created on.
	QCoreApplication* applicationPtr = QCoreApplication::instance();
	if (applicationPtr != nullptr && m_mainThreadContext.thread() != applicationPtr->thread()){
		m_mainThreadContext.moveToThread(applicationPtr->thread());
	}

	QMetaObject::invokeMethod(&m_mainThreadContext, [this](){
		// The settings are read now: a change made before is not missed
		m_isConnectionStarted.storeRelease(1);

		UpdateRepositoryConnection();
	}, Qt::QueuedConnection);

	// The observer is updated at once when it is attached: the connection is not touched until the first update above
	if (m_repositoryServerModelCompPtr.IsValid()){
		m_repositoryServerModelCompPtr->AttachObserver(this);
	}
}


void CServiceVersionFileSystemComp::OnComponentDestroyed()
{
	EnsureModelDetached();

	BaseClass::OnComponentDestroyed();
}


// reimplemented (imod::CSingleModelObserverBase)

void CServiceVersionFileSystemComp::OnUpdate(const istd::IChangeable::ChangeSet& /*changeSet*/)
{
	// The host of the repository is set or cleared in the settings (in the thread of the change: the connection
	// is opened and closed in its own thread). Before the first update of the connection (the event loop does not run
	// yet) it is not touched: the first update reads the settings itself.
	if (m_isConnectionStarted.loadAcquire()){
		UpdateRepositoryConnection();
	}
}


// private methods

bool CServiceVersionFileSystemComp::IsRepositoryUsed() const
{
	return m_repositoryServerCompPtr.IsValid() && !m_repositoryServerCompPtr->GetHost().isEmpty();
}


void CServiceVersionFileSystemComp::UpdateRepositoryConnection()
{
	if (!m_repositoryConnectionCompPtr.IsValid()){
		return;
	}

	if (IsRepositoryUsed()){
		m_repositoryConnectionCompPtr->Connect();
	}
	else{
		m_repositoryConnectionCompPtr->Disconnect();
	}
}

const imtfile::IFileSystemStructureProvider* CServiceVersionFileSystemComp::GetCurrentFileSystem(QString& error) const
{
	const imtfile::IFileSystemStructureProvider* fileSystemPtr = nullptr;
	if (m_repositoryServerCompPtr.IsValid()){
		if (m_repositoryServerCompPtr->GetHost().isEmpty()){
			fileSystemPtr = m_serverFileSystemCompPtr.IsValid() ? m_serverFileSystemCompPtr.GetPtr() : nullptr;
		}
		else{
			fileSystemPtr = m_repositoryFileSystemCompPtr.IsValid() ? m_repositoryFileSystemCompPtr.GetPtr() : nullptr;
		}
	}

	if (fileSystemPtr == nullptr){
		error = QStringLiteral("The file system of the service versions is not configured");
	}

	return fileSystemPtr;
}


} // namespace agentinogql


