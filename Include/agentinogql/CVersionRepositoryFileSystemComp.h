// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <ilog/TLoggerCompWrap.h>

// ImtCore includes
#include <imtclientgql/IGqlClient.h>
#include <imtclientgql/IRemoteSession.h>
#include <imtfile/IFileDownloadLinkProvider.h>
#include <imtfile/IFileSystemStructureProvider.h>


namespace agentinogql
{


/**
	File system of the version repository with errors an administrator can act on.

	The remote file system ('FileSystem') gives its caller one general message when it could not ask the repository at all
	(no connection, a refused sign-in, an answer that cannot be read) and logs the reason. After such a failure this
	component finds out the reason itself and gives one of:
	- the repository does not answer: the address and the ports of its server in the settings, or the network;
	- the repository did not accept the sign-in of this server: the login and the password in the settings;
	- the path was not found: only when the folder of the path could be listed and has no such entry;
	- the repository returned an error: with its message.
	The error of the remote file system goes to the log. To tell the reasons apart the component asks the server of the
	repository without signing in ('Client': any answer, a refusal too, means the server answers), then the session
	('Session'), then lists the folder of the path. It does so only after a failure; when the server does not answer,
	the caller waits for the timeout of the client twice.

	The download links of the files (imtfile::IFileDownloadLinkProvider, 'DownloadLinkProvider': the remote file system
	too) are the downloads of the repository: a URL of its storage agent with a ticket of the download in the query, valid
	for a short time. A failure is described as above.
*/
class CVersionRepositoryFileSystemComp:
			public ilog::CLoggerComponentBase,
			virtual public imtfile::IFileSystemStructureProvider,
			virtual public imtfile::IFileDownloadLinkProvider
{
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CVersionRepositoryFileSystemComp);
		I_REGISTER_INTERFACE(imtfile::IFileSystemStructureProvider);
		I_REGISTER_INTERFACE(imtfile::IFileDownloadLinkProvider);
		I_ASSIGN(m_fileSystemCompPtr, "FileSystem", "Remote file system of the version repository", true, "FileSystem");
		I_ASSIGN(m_downloadLinkProviderCompPtr, "DownloadLinkProvider", "Download links of the files of the version repository (the remote file system); without it no links are given", false, "DownloadLinkProvider");
		I_ASSIGN(m_sessionCompPtr, "Session", "Session of this server with the version repository", true, "Session");
		I_ASSIGN(m_clientCompPtr, "Client", "API client connected to the server of the version repository", true, "Client");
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
	virtual bool GetDownloadLink(
				const QString& path,
				DownloadLink& link,
				QString& error) const override;

private:
	/**
		Finds out why the repository failed and gives the error for the administrator.
		\param path [INPUT] - the path asked for
		\param failure [INPUT] - the error of the remote file system; it goes to the log
		\param isEntryAsked [INPUT] - the entry of the path was asked for: it may be missing from its folder
	*/
	QString DescribeFailure(const QString& path, const QString& failure, bool isEntryAsked) const;
	/**
		\return the server of the repository answers a request, also with a refusal
	*/
	bool IsServerAnswering() const;

private:
	I_REF(imtfile::IFileSystemStructureProvider, m_fileSystemCompPtr);
	I_REF(imtfile::IFileDownloadLinkProvider, m_downloadLinkProviderCompPtr);
	I_REF(imtclientgql::IRemoteSession, m_sessionCompPtr);
	I_REF(imtclientgql::IGqlClient, m_clientCompPtr);
};


} // namespace agentinogql
