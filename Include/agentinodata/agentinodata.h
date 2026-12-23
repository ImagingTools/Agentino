// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QProcess>

// ImtCore includes
#include <imtservice/CUrlConnectionParam.h>
#include <imtcom/CServerConnectionInterfaceParam.h>
#include <imtservice/CUrlConnectionLinkParam.h>
#include <imtservice/IConnectionCollection.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/ImtBaseTypes_fwd.h>

// Agentino includes
#include <agentinodata/CServiceInfo.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Services_fwd.h>


namespace agentinodata
{


struct ProcessStateEnum
{
	QByteArray id;
	QString name;
};

ProcessStateEnum GetProcceStateRepresentation(QProcess::ProcessState processState);


bool GetServiceFromRepresentation(agentinodata::CServiceInfo& serviceInfo, const sdl::V1_0::agentino::CServiceData& serviceDataRepresentation, QString& errorMessage);
bool GetRepresentationFromService(sdl::V1_0::agentino::CServiceData& serviceDataRepresentation, const agentinodata::CServiceInfo& serviceInfo, const iprm::IParamsSet* paramsPtr = nullptr);

bool GetUrlConnectionFromRepresentation(imtservice::CUrlConnectionParam& connectionInfo, const sdl::V1_0::agentino::CInputConnection& connectionRepresentation);
bool GetRepresentationFromUrlConnection(sdl::V1_0::agentino::CInputConnection& connectionRepresentation, imtservice::CUrlConnectionParam& connectionInfo, const iprm::IParamsSet* paramsPtr = nullptr);

bool GetUrlConnectionLinkFromRepresentation(imtservice::CUrlConnectionLinkParam& connectionInfo, const sdl::V1_0::agentino::COutputConnection& connectionRepresentation);
bool GetRepresentationFromUrlConnectionLink(
	sdl::V1_0::agentino::COutputConnection& connectionRepresentation,
	imtservice::CUrlConnectionLinkParam& connectionInfo,
	const iprm::IParamsSet* paramsPtr = nullptr);

bool GetServerConnectionParamFromRepresentation(
			imtcom::CServerConnectionInterfaceParam& serverConnectionParam,
			const sdl::V1_0::imtbase::CServerConnectionParam& serverConnectionRepresentation);
bool GetRepresentationFromServerConnectionParam(
			const imtcom::CServerConnectionInterfaceParam& serverConnectionParam,
			sdl::V1_0::imtbase::CServerConnectionParam& serverConnectionRepresentation);

bool GetRepresentationFromConnectionCollection(
			imtservice::IConnectionCollection& connectionCollection,
			sdl::V1_0::agentino::CPluginInfo& connectionCollectionRepresentation);

/**
	Takes the host and the ports of the input connections and the tracing level of the service from its connection
	collection into \a serviceInfo, the copy of the agent. The default interface of a changed connection is that of
	the collection: the interface the service listens on. The settings of the service may have been changed besides
	the editor of the service (Service Settings, the settings of the schema), and an old copy given to the editor
	would be written back at its next save.
	\return	true if \a serviceInfo was changed.
*/
bool UpdateServiceFromConnectionCollection(
			agentinodata::IServiceInfo& serviceInfo,
			const imtservice::IConnectionCollection& connectionCollection);

/**
	Append the candidate producers for one output slot (\a connectionUsageId) from the
	services in \a serviceCollection: every service whose input connection id matches,
	as one stable endpoint each (see agentinodata::ServiceEndpointId). Used by the
	AvailableConnections query — on the agent over its local services, on the server
	over each agent's mirror.
*/
void AppendAvailableConnectionsFromServiceCollection(
			imtbase::IObjectCollection& serviceCollection,
			const QByteArray& connectionUsageId,
			QList<sdl::V1_0::agentino::CDependantConnectionInfo>& outList);


} // namespace agentinodata


