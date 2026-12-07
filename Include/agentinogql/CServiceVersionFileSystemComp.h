// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <icomp/CComponentBase.h>

// ImtCore includes
#include <imtcom/IServerConnectionInterface.h>
#include <imtfile/IFileDownloadLinkProvider.h>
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
*/
class CServiceVersionFileSystemComp:
			public icomp::CComponentBase,
			virtual public imtfile::IFileSystemStructureProvider,
			virtual public imtfile::IFileDownloadLinkProvider
{
public:
	typedef icomp::CComponentBase BaseClass;

	I_BEGIN_COMPONENT(CServiceVersionFileSystemComp);
		I_REGISTER_INTERFACE(imtfile::IFileSystemStructureProvider);
		I_REGISTER_INTERFACE(imtfile::IFileDownloadLinkProvider);
		I_ASSIGN(m_repositoryServerCompPtr, "RepositoryServer", "Server of the version repository; no host - the repository is not used", true, "RepositoryServer");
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

private:
	/**
		\param error [OUTPUT] - why there is no file system
		\return the file system for the current settings; nullptr when it is not set
	*/
	const imtfile::IFileSystemStructureProvider* GetCurrentFileSystem(QString& error) const;

private:
	I_REF(imtcom::IServerConnectionInterface, m_repositoryServerCompPtr);
	I_REF(imtfile::IFileSystemStructureProvider, m_repositoryFileSystemCompPtr);
	I_REF(imtfile::IFileDownloadLinkProvider, m_repositoryDownloadLinksCompPtr);
	I_REF(imtfile::IFileSystemStructureProvider, m_serverFileSystemCompPtr);
};


} // namespace agentinogql
