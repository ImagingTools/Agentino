// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ImtCore includes
#include <imtgql/IGqlRequestHandler.h>
#include <imtclientgql/TClientRequestManagerCompWrap.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/FileSystem_fwd.h>


namespace agentinogql
{


/**
	Forwards GetFileSystemEntries to the agent identified by the request
	header \c clientid (same routing channel as CServiceControllerProxyComp).
	A request without the header browses the folders of the service versions
	(the "Update" page) when the 'ServiceVersionFileSystemController' reference
	is set: in the version repository when its server is set in the settings,
	otherwise on the disk of this server. Without the reference it is refused.
	GetDownloadLink takes the same route without the header; agents give out
	no download links, so with the header it is refused.
 */
class CFileSystemControllerProxyComp:
			public imtclientgql::TClientRequestManagerCompWrap<
						sdl::V1_0::imtbase::CFileSystemGqlHandlerCompBase>
{
public:
	typedef imtclientgql::TClientRequestManagerCompWrap<
				sdl::V1_0::imtbase::CFileSystemGqlHandlerCompBase> BaseClass;

	I_BEGIN_COMPONENT(CFileSystemControllerProxyComp);
		I_ASSIGN(m_serviceVersionFileSystemControllerCompPtr, "ServiceVersionFileSystemController", "Handler of the requests without the 'clientid' header: the file system of the folders of the service versions", false, "ServiceVersionFileSystemController");
	I_END_COMPONENT;

	// reimplemented (sdl::V1_0::imtbase::CFileSystemGqlHandlerCompBase)
	virtual QJsonObject CreateInternalResponse(const ::imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const override;

protected:
	// reimplemented (sdl::V1_0::imtbase::CFileSystemGqlHandlerCompBase)
	virtual sdl::V1_0::imtbase::CGetFileSystemEntriesPayload OnGetFileSystemEntries(
				const sdl::V1_0::imtbase::CGetFileSystemEntriesGqlRequest& getFileSystemEntriesRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::imtbase::CGetDownloadLinkPayload OnGetDownloadLink(
				const sdl::V1_0::imtbase::CGetDownloadLinkGqlRequest& getDownloadLinkRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;

private:
	/**
		Get the agent the request is routed to (request header \c clientid).
	*/
	static QByteArray GetClientId(const ::imtgql::CGqlRequest& gqlRequest);

private:
	I_REF(imtgql::IGqlRequestHandler, m_serviceVersionFileSystemControllerCompPtr);
};


} // namespace agentinogql
