// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ImtCore includes
#include <imtbase/IObjectCollection.h>
#include <imtcrypt/ISecretStore.h>
#include <imtcrypt/ISecretStoreMaintenance.h>
#include <imtservice/IConnectionCollectionProvider.h>
#include <imtservergql/CGqlRequestHandlerCompBase.h>

// Agentino includes
#include <agentinodata/IServiceController.h>
#include <agentgql/CServiceLog.h>
#include <agentgql/CServiceSchemaSettings.h>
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
		I_ASSIGN(m_serviceSecretStoreFactPtr, "ServiceSecretStoreFactory", "Secret store of a service, with the exported components StoreFile and MasterKeyFile set to the files of the service; for the secrets of settings described by a schema", false, "ServiceSecretStoreFactory");
		I_ASSIGN(m_serviceLogRepositoryFactPtr, "ServiceLogRepositoryFactory", "Repository of the SQLite log of a service its settings resources give (no plugin is loaded for it)", false, "ServiceLogRepository");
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
	// "Secret Store" page: the secret store of the service given by the schema of its settings, as the account of the
	// agent sees it. A service without one is not an error of the request: the payload tells it (exists == false).
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnGetServiceSecretStore(
				const sdl::V1_0::agentino::CGetServiceSecretStoreGqlRequest& getServiceSecretStoreRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// The master key of the secret store of the service restored from a recovery file: protected for the account of the
	// agent, that the services started by the agent run under.
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnImportServiceMasterKeyRecovery(
				const sdl::V1_0::agentino::CImportServiceMasterKeyRecoveryGqlRequest& importServiceMasterKeyRecoveryRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// A recovery file of the master key the account of the agent uses: the configurator of the service run by another
	// account, or the agent of another machine, imports it.
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnExportServiceMasterKeyRecovery(
				const sdl::V1_0::agentino::CExportServiceMasterKeyRecoveryGqlRequest& exportServiceMasterKeyRecoveryRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	// A new master key of the secret store of the service; refused while a service of the agent that uses the store runs.
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnRotateServiceMasterKey(
				const sdl::V1_0::agentino::CRotateServiceMasterKeyGqlRequest& rotateServiceMasterKeyRequest,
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
		The settings file of the service given to its configurator (see CServiceConfiguratorRunner), empty if the
		service has none.
	*/
	QString GetConfiguratorSettingsFilePath(const QByteArray& serviceId) const;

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

	/**
		Settings of the service described by a schema in its settings resources (see CServiceSchemaSettings).
		\param hasSchema	False if the service has no schema (then true is returned).
	*/
	bool ReadSchemaSettings(
				const QByteArray& serviceId,
				const QString& servicePath,
				CServiceSchemaSettings& settings,
				bool& hasSchema,
				QString& errorMessage) const;

	/**
		Values of the settings file of the schema (see CServiceSchemaSettings::LoadValues); the refused values are
		reported as warnings.
	*/
	bool LoadSchemaValues(const CServiceSchemaSettings& settings, QJsonObject& values, QString& errorMessage) const;

	/**
		Writes the secrets into the secret store of the service, then the values into the settings file of the schema.
	*/
	bool SaveSchemaValues(
				const CServiceSchemaSettings& settings,
				const QJsonObject& values,
				const QMap<QByteArray, QByteArray>& secrets,
				QString& errorMessage) const;

	bool WriteServiceSecrets(const CServiceSchemaSettings& settings, const QMap<QByteArray, QByteArray>& secrets, QString& errorMessage) const;

	/**
		Secret store of a service made by ServiceSecretStoreFactory, with its files set to the given ones.
	*/
	struct ServiceSecretStore
	{
		icomp::IComponentUniquePtr componentPtr;
		imtcrypt::ISecretStore* storePtr = nullptr;
		imtcrypt::ISecretStoreMaintenance* maintenancePtr = nullptr;
	};

	/**
		A new secret store of the service for each use: a store keeps the master key once read, it must never meet the
		key of another service.
	*/
	bool CreateServiceSecretStore(
				const QString& storeFilePath,
				const QString& masterKeyFilePath,
				ServiceSecretStore& store,
				QString& errorMessage) const;

	/**
		Absolute paths of the files of the secret store given by the schema of the settings of the service.
		param hasSecretStore	False if the service has no schema or its schema gives no secret store (then true is returned).
	*/
	bool GetServiceSecretStoreFiles(
				const QByteArray& serviceId,
				QString& storeFilePath,
				QString& masterKeyFilePath,
				bool& hasSecretStore,
				QString& errorMessage) const;

	/**
		Names of the running services of the agent whose secret store is the file \a storeFilePath: they keep the master key
		they read until they are started again.
	*/
	QStringList GetRunningServicesOfSecretStore(const QString& storeFilePath) const;

	/**
		The state of the secret store with the given files into \a payload.
	*/
	bool ReadServiceSecretStoreStatus(
				const QString& storeFilePath,
				const QString& masterKeyFilePath,
				sdl::V1_0::agentino::CServiceSecretStorePayload& payload,
				QString& errorMessage) const;

	/**
		Restores the master key from the recovery file. A key file the account of the agent cannot use is replaced if
		\a replaceUnusableKey: the key is written to a new file next to it first, then the files are renamed, so the store
		is never without a key file for long. The replaced file is kept (\a keptKeyFilePath).
	*/
	bool ImportServiceMasterKey(
				const QString& storeFilePath,
				const QString& masterKeyFilePath,
				const QByteArray& recoveryDocument,
				const QByteArray& passphrase,
				bool replaceUnusableKey,
				QString& keptKeyFilePath,
				QString& errorMessage) const;

	/**
		Takes the host and the ports of the input connections and the tracing level from the settings of the service
		into its copy in the service collection (ServicesSettings.xml): the editor of the service shows the copy, and a
		change of the service with the old values in it would write them back to the settings.
	*/
	void UpdateServiceCopy(const QByteArray& serviceId) const;

protected:
	I_REF(agentinodata::IServiceController, m_serviceControllerCompPtr);
	I_REF(imtservice::IConnectionCollectionProvider, m_connectionCollectionProviderCompPtr);
	I_REF(imtbase::IObjectCollection, m_serviceCollectionCompPtr);
	I_REF(IServiceVersionInstaller, m_serviceVersionInstallerCompPtr);
	I_FACT(imtcrypt::ISecretStore, m_serviceSecretStoreFactPtr);
	I_FACT(imtbase::IObjectCollection, m_serviceLogRepositoryFactPtr);
};


} // namespace agentgql


