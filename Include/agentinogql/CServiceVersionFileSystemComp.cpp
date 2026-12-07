// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceVersionFileSystemComp.h>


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


// private methods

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


