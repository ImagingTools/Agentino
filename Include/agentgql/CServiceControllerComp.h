// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ImtCore includes
#include <imtbase/IObjectCollection.h>
#include <imtservice/IConnectionCollectionProvider.h>
#include <imtservergql/CGqlRequestHandlerCompBase.h>

// Agentino includes
#include <agentinodata/IServiceController.h>
#include <agentgql/CServiceLog.h>
#include <agentgql/IServiceVersionInstaller.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Services_fwd.h>


namespace agentgql
{


class CServiceControllerComp:
			public sdl::V1_0::agentino::CServicesGqlHandlerCompBase,
			public CServiceLog
{
public:
	typedef sdl::V1_0::agentino::CServicesGqlHandlerCompBase BaseClass;

	I_BEGIN_COMPONENT(CServiceControllerComp);
		I_ASSIGN(m_serviceControllerCompPtr, "ServiceController", "Service controller used to manage services", true, "ServiceController");
		I_ASSIGN(m_connectionCollectionProviderCompPtr, "ConnectionCollectionProvider", "Connection collection provider", true, "ConnectionCollectionProvider");
		I_ASSIGN(m_serviceCollectionCompPtr, "ServiceCollection", "Service collection used to resolve service settings", false, "ServiceCollection");
		I_ASSIGN(m_serviceVersionInstallerCompPtr, "ServiceVersionInstaller", "Updates the services to the versions uploaded to the server (UpdateServiceVersion)", false, "ServiceVersionInstaller");
	I_END_COMPONENT;

protected:
	// reimplemented (sdl::V1_0::agentino::CServicesGqlHandlerCompBase)
	virtual sdl::V1_0::agentino::CServiceStatusResponse OnStartService(
				const sdl::V1_0::agentino::CStartServiceGqlRequest& startServiceRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceStatusResponse OnStopService(
				const sdl::V1_0::agentino::CStopServiceGqlRequest& stopServiceRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CClearServiceLogPayload OnClearServiceLog(
				const sdl::V1_0::agentino::CClearServiceLogGqlRequest& clearServiceLogRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::imtbase::CRemovedNotificationPayload OnServicesRemove(
				const sdl::V1_0::agentino::CServicesRemoveGqlRequest& removeServiceRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceStatusResponse OnGetServiceStatus(
				const sdl::V1_0::agentino::CGetServiceStatusGqlRequest& getServiceStatusRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CUpdateConnectionUrlResponse OnUpdateConnectionUrl(
				const sdl::V1_0::agentino::CUpdateConnectionUrlGqlRequest& updateConnectionUrlRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// Standalone pick of a producer for one Output Connection slot - applies immediately,
	// independent of the rest of ServiceData (see SetOutputConnectionInput in Services.sdl).
	virtual sdl::V1_0::agentino::CSetOutputConnectionResponse OnSetOutputConnection(
				const sdl::V1_0::agentino::CSetOutputConnectionGqlRequest& setOutputConnectionRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CPluginInfo OnLoadPlugin(
				const sdl::V1_0::agentino::CLoadPluginGqlRequest& loadPluginRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceSettingsPayload OnGetServiceSettings(
				const sdl::V1_0::agentino::CGetServiceSettingsGqlRequest& getServiceSettingsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceSettingsPayload OnUpdateServiceSettings(
				const sdl::V1_0::agentino::CUpdateServiceSettingsGqlRequest& updateServiceSettingsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// "Service Settings" page: the GUI of the server configurator of the service and its settings, read from the
	// settings file by the configurator run without its GUI (CServiceConfiguratorRunner). A missing configurator
	// is not an error of the request: the payload tells it (successful == false, message).
	virtual sdl::V1_0::agentino::CServiceConfiguratorPayload OnGetServiceConfigurator(
				const sdl::V1_0::agentino::CGetServiceConfiguratorGqlRequest& getServiceConfiguratorRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// Apply of the "Service Settings" page: the configurator writes the settings to the settings file.
	virtual sdl::V1_0::agentino::CServiceConfiguratorPayload OnUpdateServiceConfiguratorSettings(
				const sdl::V1_0::agentino::CUpdateServiceConfiguratorSettingsGqlRequest& updateServiceConfiguratorSettingsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// Candidate producers, resolved over this agent's own services only. An agent cannot
	// see its peers, so cross-agent picks are answered by the server proxy instead.
	virtual sdl::V1_0::agentino::CAvailableConnectionsPayload OnAvailableConnections(
				const sdl::V1_0::agentino::CAvailableConnectionsGqlRequest& availableConnectionsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// Sent by the server for "Install" of the versions page: the update is started and goes on in the
	// installer (ServiceVersionInstaller), the response does not wait for it.
	virtual sdl::V1_0::agentino::CUpdateServiceVersionResponse OnUpdateServiceVersion(
				const sdl::V1_0::agentino::CUpdateServiceVersionGqlRequest& updateServiceVersionRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// Sent by the server when the user cancels an installation on the agent: the installer drops the update if the
	// service still runs (IServiceVersionInstaller::CancelServiceVersionUpdate).
	virtual sdl::V1_0::agentino::CCancelServiceVersionUpdateResponse OnCancelServiceVersionUpdate(
				const sdl::V1_0::agentino::CCancelServiceVersionUpdateGqlRequest& cancelServiceVersionUpdateRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;

private:
	/**
		Resolve the settings file path for a service and ensure it is located
		inside the service directory. Returns an empty path on failure.
	*/
	QString GetServiceSettingsFilePath(const QByteArray& serviceId, QString& errorMessage) const;

	/**
		Path of the server configurator of the service: <service type>ServerConfigurator, else
		<service name>ServerConfigurator, next to the service binary. Empty on failure.
		\param servicePath	path of the service binary.
	*/
	QString GetServiceConfiguratorPath(const QByteArray& serviceId, QString& servicePath, QString& errorMessage) const;

	/**
		Main QML of the GUI of the settings from the settings resources of the service (settingsViewMain.qml).
		\a qml is empty if the service has none; false if the archive cannot be read.
	*/
	bool ReadSettingsView(const QString& servicePath, QString& qml, QString& errorMessage) const;

protected:
	I_REF(agentinodata::IServiceController, m_serviceControllerCompPtr);
	I_REF(imtservice::IConnectionCollectionProvider, m_connectionCollectionProviderCompPtr);
	I_REF(imtbase::IObjectCollection, m_serviceCollectionCompPtr);
	I_REF(IServiceVersionInstaller, m_serviceVersionInstallerCompPtr);
};


} // namespace agentgql


