// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CVersionRepositoryFileSystemComp.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/FileSystem.h>


// STL includes
#include <algorithm>
#include <utility>

// ImtCore includes
#include <imtgql/CGqlContext.h>
#include <imtgql/CGqlRequest.h>

// Agentino includes
#include <agentinogql/CServiceVersionPaths.h>


namespace agentinogql
{


namespace
{


/**
	Whether the listing has the entry of the path. The path is compared as the remote file system compares it in Stat:
	whole and with the letter case, a trailing '/' ignored.
*/
bool HasEntry(const imtfile::IFileSystemStructureProvider::FileSystemListing& listing, const QString& path)
{
	QString entryPath = path;
	while (entryPath.size() > 1 && entryPath.endsWith(QLatin1Char('/'))){
		entryPath.chop(1);
	}

	return std::any_of(listing.entries.cbegin(), listing.entries.cend(),
				[&entryPath](const imtfile::IFileSystemStructureProvider::FileSystemEntry& entry){
					return entry.path == entryPath;
				});
}


} // namespace


// public methods

// reimplemented (imtfile::IFileSystemStructureProvider)

bool CVersionRepositoryFileSystemComp::GetEntries(
			const FileSystemQuery& query,
			FileSystemListing& result,
			QString& error) const
{
	if (!m_fileSystemCompPtr.IsValid()){
		error = QStringLiteral("The file system of the version repository is not configured");

		return false;
	}

	QString failure;
	if (m_fileSystemCompPtr->GetEntries(query, result, failure)){
		return true;
	}

	error = DescribeFailure(query.path, failure, false);

	return false;
}


bool CVersionRepositoryFileSystemComp::Stat(
			const QString& path,
			FileSystemEntry& entry,
			QString& error) const
{
	if (!m_fileSystemCompPtr.IsValid()){
		error = QStringLiteral("The file system of the version repository is not configured");

		return false;
	}

	QString failure;
	if (m_fileSystemCompPtr->Stat(path, entry, failure)){
		return true;
	}

	error = DescribeFailure(path, failure, true);

	return false;
}


// reimplemented (imtfile::IFileDownloadLinkProvider)

bool CVersionRepositoryFileSystemComp::GetDownloadLink(
			const QString& path,
			DownloadLink& link,
			QString& error) const
{
	if (!m_downloadLinkProviderCompPtr.IsValid()){
		error = QStringLiteral("The version repository gives no download links: they are not configured");

		return false;
	}

	QString failure;
	if (m_downloadLinkProviderCompPtr->GetDownloadLink(path, link, failure)){
		if (!link.url.isEmpty()){
			return true;
		}

		failure = QStringLiteral("The link has no URL");
	}

	error = DescribeFailure(path, failure, true);

	return false;
}


// private methods

QString CVersionRepositoryFileSystemComp::DescribeFailure(const QString& path, const QString& failure, bool isEntryAsked) const
{
	SendWarningMessage(0, QStringLiteral("The version repository failed for '%1': %2").arg(path, failure), "CVersionRepositoryFileSystemComp");

	if (!IsServerAnswering()){
		return QStringLiteral("Unable to connect to the version repository: check the address and the ports of its server in the settings, and the network");
	}

	// After a refusal the session gives it again at once, it does not sign in with the same login and password
	QString sessionError;
	if (!m_sessionCompPtr.IsValid() || !m_sessionCompPtr->CreateRequestContext(sessionError).IsValid()){
		return QStringLiteral("The version repository did not accept the sign-in of this server: check the login and the password in the settings");
	}

	// The repository answers this server: an entry missing from the listing of its folder is not found.
	// An entry the listing has is there: the request failed for another reason (e.g. a passing failure).
	if (isEntryAsked){
		FileSystemQuery folderQuery;
		folderQuery.path = CServiceVersionPaths::GetParentPath(path);

		FileSystemListing folderListing;
		QString folderError;
		if (!folderQuery.path.isEmpty()
					&& m_fileSystemCompPtr->GetEntries(folderQuery, folderListing, folderError)
					&& !HasEntry(folderListing, path)){
			return QStringLiteral("'%1' was not found in the version repository").arg(path);
		}
	}

	return QStringLiteral("The version repository returned an error: %1").arg(failure);
}


bool CVersionRepositoryFileSystemComp::IsServerAnswering() const
{
	if (!m_clientCompPtr.IsValid()){
		return false;
	}

	// Any request does: without a token the server answers it with a refusal
	sdl::V1_0::imtbase::GetFileSystemEntriesRequestArguments arguments;
	arguments.input.emplace();
	arguments.input->path = QStringLiteral("/");

	imtgql::CGqlRequest gqlRequest;
	if (!sdl::V1_0::imtbase::CGetFileSystemEntriesGqlRequest::SetupGqlRequest(gqlRequest, arguments)){
		return false;
	}

	gqlRequest.AddSimpleField(sdl::V1_0::imtbase::CGetFileSystemEntriesPayload::GetFileSystemEntriesPayloadFields::Path.toUtf8());

	// On behalf of no one: a refusal of the token of the request being handled would reach its client
	imtgql::IGqlContextUniquePtr contextPtr(new imtgql::CGqlContext);
	gqlRequest.SetGqlContext(imtgql::IGqlContextSharedPtr::CreateFromUnique(std::move(contextPtr)));

	imtclientgql::IGqlClient::GqlRequestPtr requestPtr;
	requestPtr.MoveCastedPtr(gqlRequest.CloneMe());
	if (!requestPtr.IsValid()){
		return false;
	}

	const imtclientgql::IGqlClient::GqlResult result = m_clientCompPtr->SendRequest(requestPtr);
	switch (result.errorCategory){
	case imtclientgql::IGqlClient::EC_NONE:
	case imtclientgql::IGqlClient::EC_SERVER_ERROR:
	case imtclientgql::IGqlClient::EC_INVALID_RESPONSE:
	case imtclientgql::IGqlClient::EC_ACCESS_DENIED:
		return true;
	default:
		// No connection, no answer in time, or a request that could not be sent (no valid address)
		return false;
	}
}


} // namespace agentinogql


