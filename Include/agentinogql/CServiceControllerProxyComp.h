// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// stdlib
#include <functional>

// Qt includes
#include <QtCore/QFuture>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QTimer>

// ImtCore includes
#include <imtclientgql/IAsyncGqlClient.h>
#include <imtclientgql/TClientRequestManagerCompWrap.h>
#include <imtauth/ISecurityAuditLog.h>

// Agentino includes
#include <agentinodata/IServiceManager.h>
#include <agentinodata/CServiceStatusInfo.h>
#include <agentinogql/IEnrollmentController.h>
#include <agentinogql/IServiceCollectionSynchronizer.h>
#include <agentinogql/IServiceVersionInstallationTracker.h>
#include <imtclientgql/CGqlRemoteRepresentationControllerCompBase.h>

#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/ImtBaseTypes_fwd.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Services_fwd.h>


namespace imtgql
{
class CGqlRequest;
}


namespace agentinogql
{


/**
	Server proxy for agent services.

	Combines sync and async request paths:
	- \c TClientRequestManagerCompWrap — sync \c ApiClient (\c IGqlClient)
	- local \c SendModelRequestAsync — async \c AsyncApiClient
	  (\c QFuture-based \c IAsyncGqlClient::SendRequest)

	Mirror reconcile / Start / Stop use async only (no Wait on the WS path).
	Other agent mutations still use sync \c SendModelRequest via \c ApiClient.

	While a version is installed on a service (InstallationTracker) the installer stops and starts it
	itself: the proxy refuses to start, stop, change (rename) or delete it and reports its status as
	UPDATING.
*/
class CServiceControllerProxyComp:
			public QObject,
			public imtclientgql::TClientRequestManagerCompWrap<
						sdl::V1_0::agentino::CServicesGqlHandlerCompBase>,
			virtual public IServiceCollectionSynchronizer
{
	Q_OBJECT
public:
	typedef imtclientgql::TClientRequestManagerCompWrap<
				sdl::V1_0::agentino::CServicesGqlHandlerCompBase> BaseClass;

	CServiceControllerProxyComp();

	I_BEGIN_COMPONENT(CServiceControllerProxyComp);
		I_REGISTER_INTERFACE(IServiceCollectionSynchronizer);
		I_ASSIGN(m_serviceManagerCompPtr, "ServiceManager", "ServceManager", true, "ServiceManager");
		I_ASSIGN(m_serviceStatusCollectionCompPtr, "ServiceStatusCollection", "Service status collection", false, "ServiceStatusCollection");
		I_ASSIGN(m_agentCollectionCompPtr, "AgentCollection", "Agent collection", false, "AgentCollection");
		I_ASSIGN(m_enrollmentControllerCompPtr, "EnrollmentController", "Gate reconcile/mirror for non-Approved agents", false, "EnrollmentStore");
		I_ASSIGN(m_asyncApiClientCompPtr, "AsyncApiClient", "Asynchronous API Client (IAsyncGqlClient)", true, "AsyncApiClient");
		I_ASSIGN(m_installationTrackerCompPtr, "InstallationTracker", "Installations of the versions of the services: a service being updated may not be started, stopped, changed or deleted", false, "InstallationTracker");
		I_ASSIGN(m_securityAuditLogCompPtr, "SecurityAuditLog", "Audit log the changes of the settings (UpdateServiceConfiguratorSettings) and the changes of the master keys (ImportServiceMasterKeyRecovery, ExportServiceMasterKeyRecovery, RotateServiceMasterKey) of the services are written to: who, which service, which parameters", false, "SecurityAuditLog");
		// ApiClient comes from the base wrap.
		// Wire both to WebSocketServerFramework (IGqlClient via SyncAdapter, IAsyncGqlClient via SubscriptionManager).
	I_END_COMPONENT;

	// reimplemented (IServiceCollectionSynchronizer)
	virtual bool SyncServiceInMirror(
				const QByteArray& agentId,
				const QByteArray& serviceId,
				QString& errorMessage) override;
	virtual bool RemoveServicesInMirror(
				const QByteArray& agentId,
				const QByteArrayList& serviceIds,
				QString& errorMessage) override;
	virtual bool SyncAgentServicesInMirror(
				const QByteArray& agentId,
				QString& errorMessage) override;

protected:
	virtual sdl::V1_0::agentino::CServiceData OnGetService(
		const sdl::V1_0::agentino::CGetServiceGqlRequest& getServiceRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const;
	virtual sdl::V1_0::imtbase::CUpdatedNotificationPayload OnUpdateService(
		const sdl::V1_0::agentino::CUpdateServiceGqlRequest& updateServiceRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const;
	virtual sdl::V1_0::imtbase::CAddedNotificationPayload OnAddService(
		const sdl::V1_0::agentino::CAddServiceGqlRequest& addServiceRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const;
	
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
	// Resolves dependantConnectionId across the whole fleet (an agent cannot see its
	// peers), then forwards to the owning agent with the resolved param attached.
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
	// "Service Settings" page: forwarded to the agent of the service, which runs the server configurator of the service
	virtual sdl::V1_0::agentino::CServiceConfiguratorPayload OnGetServiceConfigurator(
		const sdl::V1_0::agentino::CGetServiceConfiguratorGqlRequest& getServiceConfiguratorRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceConfiguratorPayload OnUpdateServiceConfiguratorSettings(
		const sdl::V1_0::agentino::CUpdateServiceConfiguratorSettingsGqlRequest& updateServiceConfiguratorSettingsRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	// "Secret Store" page: forwarded to the agent of the service, which opens the secret store of the service with its
	// own account
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnGetServiceSecretStore(
		const sdl::V1_0::agentino::CGetServiceSecretStoreGqlRequest& getServiceSecretStoreRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnImportServiceMasterKeyRecovery(
		const sdl::V1_0::agentino::CImportServiceMasterKeyRecoveryGqlRequest& importServiceMasterKeyRecoveryRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnExportServiceMasterKeyRecovery(
		const sdl::V1_0::agentino::CExportServiceMasterKeyRecoveryGqlRequest& exportServiceMasterKeyRecoveryRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CServiceSecretStorePayload OnRotateServiceMasterKey(
		const sdl::V1_0::agentino::CRotateServiceMasterKeyGqlRequest& rotateServiceMasterKeyRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	// Candidate producers across the whole fleet, answered from the mirror without
	// forwarding to any agent (the pick-list is inherently cross-agent).
	virtual sdl::V1_0::agentino::CAvailableConnectionsPayload OnAvailableConnections(
		const sdl::V1_0::agentino::CAvailableConnectionsGqlRequest& availableConnectionsRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	// Forwarded to the agent of the request header 'clientid' without waiting, as Start / Stop.
	// "Install" of the versions page sends it to the agents itself (CServiceUpdateControllerComp).
	virtual sdl::V1_0::agentino::CUpdateServiceVersionResponse OnUpdateServiceVersion(
		const sdl::V1_0::agentino::CUpdateServiceVersionGqlRequest& updateServiceVersionRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	// Not proxied (not in CommandIds): the tab of an installation cancels it with CancelServiceVersionInstallation of
	// Updates.sdl, the server sends the request to the agent itself (CServiceUpdateControllerComp).
	virtual sdl::V1_0::agentino::CCancelServiceVersionUpdateResponse OnCancelServiceVersionUpdate(
		const sdl::V1_0::agentino::CCancelServiceVersionUpdateGqlRequest& cancelServiceVersionUpdateRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const override;
	// Handles the generic 'RemoveElements' command (imtbase collection schema) for the
	// 'Services' collection - forwards it to the owning Agent, mirroring OnServicesRemove.
	virtual sdl::V1_0::imtbase::CRemoveElementsPayload OnRemoveElements(
		const sdl::V1_0::imtbase::CRemoveElementsGqlRequest& removeElementsRequest,
		const ::imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage) const;

	// reimplemented (imtgql::CGqlRequestHandlerCompBase)
	virtual QJsonObject CreateInternalResponse(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const override;
	virtual bool IsRequestSupported(const imtgql::CGqlRequest& gqlRequest) const override;

	// Live agent → server collection notify (does not use reverse subscription path).
	QJsonObject HandleAgentServiceCollectionNotify(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const;

	/** Parsed SDL payload plus error message of one completed async model request. */
	template<class SdlClass>
	struct AsyncModelResult
	{
		SdlClass payload;
		QString errorMessage;
	};

	/**
		Non-blocking model request via the async client
		(\c QFuture-based \c IAsyncGqlClient::SendRequest — replaces the removed
		ImtCore \c TAsyncClientRequestManagerCompWrap::SendModelRequestAsync).
		Returns a future with the parsed SDL payload and the error message;
		dispatch failures (missing async client, invalid request) are reported
		through an already-finished future. Consume it with
		\c QFuture::then(context,...) to receive the result on \a context's thread.
	*/
	template<class SdlClass>
	QFuture<AsyncModelResult<SdlClass>> SendModelRequestAsync(
				const imtgql::IGqlRequest& request) const
	{
		using Result = AsyncModelResult<SdlClass>;

		if (!m_asyncApiClientCompPtr.IsValid()){
			return QtFuture::makeReadyValueFuture(
						Result{SdlClass(), QStringLiteral("Attribute 'AsyncApiClient' was not set")});
		}

		imtclientgql::IGqlClient::GqlRequestPtr requestPtr;
		requestPtr.MoveCastedPtr(request.CloneMe());
		if (!requestPtr.IsValid()){
			return QtFuture::makeReadyValueFuture(
						Result{SdlClass(), QStringLiteral("Request is invalid")});
		}

		imtclientgql::CClientRequestModelHelpers::AttachMissingContext(requestPtr);

		const QByteArray commandId = request.GetCommandId();

		return m_asyncApiClientCompPtr->SendRequest(requestPtr)
					.then([commandId](const imtclientgql::IAsyncGqlClient::GqlResult& result) -> Result {
						Result modelResult;
						if (result.responsePtr.IsValid()){
							modelResult.payload =
										imtclientgql::CClientRequestModelHelpers::ParseModelResponse<SdlClass>(
													result.responsePtr->GetResponseData(),
													commandId,
													modelResult.errorMessage);
						}
						else{
							modelResult.errorMessage = result.errorMessage.isEmpty()
										? QStringLiteral("Request failed")
										: result.errorMessage;
						}
						return modelResult;
					})
					.onCanceled([]() -> Result {
						return Result{SdlClass(), QStringLiteral("Request was cancelled")};
					});
	}

	bool HasAsyncApiClient() const
	{
		return m_asyncApiClientCompPtr.IsValid();
	}
	
private:
	template<class SdlGqlRequest, class SdlResponse>
	QJsonObject CreateResponse(
		const imtgql::CGqlRequest& gqlRequest,
		QString& errorMessage,
		std::function<SdlResponse(const SdlGqlRequest&, const imtgql::CGqlRequest&, QString&)> func) const;
	bool SetServiceStatus(const QByteArray& serviceId, agentinodata::IServiceStatusInfo::ServiceStatus status) const;
	bool SetServiceStatus(const QByteArray& serviceId, sdl::V1_0::agentino::ServiceStatus status) const;

	/**
		When a proxied request to the agent fails (SendModelRequest/SendModelRequestAsync
		returns a non-empty errorMessage), this turns the generic transport error ("Response
		is invalid") into an actionable one if the reason is simply that the agent is offline
		(ServiceStatusCollection already carries SS_UNDEFINED for this service - see
		CAgentChangeObserverComp::ResetAgentServiceStatuses). Returns the original
		errorMessage unchanged for every other failure (real GQL error, malformed response, ...).
	*/
	QString DescribeProxyError(const QByteArray& serviceId, const QString& errorMessage) const;

	/**
		Write a change of the settings of a service (Service Settings) to the security audit log (if it is set), with the
		user of the request: the agent and the service do not know the user. The event names the changed parameters (the
		page sends only these), never their values.
	*/
	void ReportServiceSettingsAudit(
				const ::imtgql::CGqlRequest& gqlRequest,
				const QByteArray& serviceId,
				const QString& settings,
				bool isSaved,
				const QString& reason) const;

	/**
		Write a change of the master key of the secret store of a service to the security audit log (if it is set), with
		the user of the request; never the passphrase or the recovery file. \a eventId: ServiceMasterKeyImported (restored
		from a recovery file), ServiceMasterKeyExported (a recovery file was exported) or ServiceMasterKeyRotated
		(replaced by a new key, \a keyId).
	*/
	void ReportMasterKeyAudit(
				const ::imtgql::CGqlRequest& gqlRequest,
				const QByteArray& eventId,
				const QByteArray& serviceId,
				bool isSucceeded,
				const QString& keyId,
				const QString& reason) const;

	/**
		Forwards a request of the master key (export, rotation) to the agent of the service and writes it to the audit log.
	*/
	sdl::V1_0::agentino::CServiceSecretStorePayload SendMasterKeyRequest(
				const ::imtgql::CGqlRequest& gqlRequest,
				const QByteArray& eventId,
				const QByteArray& serviceId,
				QString& errorMessage) const;

	/**
		Name and ID of an agent for the audit log, e.g. "'PC-1' (32e1...)".
	*/
	QString DescribeAgentForAudit(const QByteArray& agentId) const;

	/**
		Paths of the parameters of the JSON of a ParamsSet (settings of Service Settings), e.g. "Sessions/SessionLifetime".
	*/
	static QByteArrayList GetParameterPaths(const QString& settings);

	/**
		Check whether a version is being installed on the service (InstallationTracker).
	*/
	bool IsServiceUpdating(const QByteArray& serviceId) const;

	/**
		Refuse a command on the services a version is being installed on.
		Returns false (with the error message) if one of the services is being updated.
	*/
	bool CheckServicesNotUpdating(const QByteArray& agentId, const QByteArrayList& serviceIds, QString& errorMessage) const;

	/** Candidate producers across the fleet for one output slot (used by OnAvailableConnections). */
	QList<sdl::V1_0::agentino::CDependantConnectionInfo> BuildAvailableConnections(const QByteArray& connectionUsageId) const;
	istd::TSharedInterfacePtr<imtcom::CServerConnectionInterfaceParam> GetDependantServerConnectionParam(const QByteArray& dependantId) const;

	/**
		One producer address (main or extern) whose URL changed, with its new value.
		Plain fields, not the SDL CServerConnectionParam type - this header only has the
		SDL types forward-declared, and this struct (unlike the rest of the class) needs
		to hold one by value.
	*/
	struct ChangedConnectionUrl
	{
		// The producer-local id this address is reached by: an input connection's own id
		// for the main address, or one of its extern entries' uuid for an extern address -
		// either way, the second half of the ServiceEndpointId consumers link against.
		QByteArray addressableId;
		QString host;
		bool isSecure = false;
		int httpPort = -1;
		QString httpPath;
		int wsPort = -1;
	};

	/**
		Every main or extern producer address in \a serviceData2 whose host/port differs
		from \a serviceData1 - covers extern connections too, since a consumer can be
		linked to one specific extern address independently of the main one (see
		AppendAvailableConnectionsFromServiceCollection).
	*/
	QList<ChangedConnectionUrl> GetChangedConnectionUrl(
		const sdl::V1_0::agentino::CServiceData& serviceData1,
		const sdl::V1_0::agentino::CServiceData& serviceData2) const;

	/** One service that consumes an endpoint, together with the agent hosting it. */
	struct ConsumerRef
	{
		QByteArray agentId;
		QByteArray serviceId;
		// The consumer's own dependant-link element id. The agent-side
		// UpdateConnectionUrl handler writes the new URL into the consumer plugin's
		// connection collection under THIS id — never under the producer's endpoint id.
		QByteArray slot;
	};

	/**
		Every mirrored service whose dependant connection points at \a endpointId
		(a ServiceEndpointId). Used to push a changed producer URL to its consumers,
		each on its own agent.
	*/
	QVector<ConsumerRef> FindConsumersOfEndpoint(const QByteArray& endpointId) const;

	/**
		The mirrored service with \a serviceId, wherever in the fleet it lives, or
		nullptr when no agent mirrors it.
	*/
	agentinodata::IServiceInfo* FindMirroredService(const QByteArray& serviceId) const;

	bool UpdateConnectionForService(
		const QByteArray& serviceId,
		const QByteArray& agentId,
		const QByteArray& connectionId,
		const sdl::V1_0::imtbase::CServerConnectionParam& connectionParam) const;

	QByteArrayList GetMirrorServiceIds(const QByteArray& agentId) const;
	/** Service ids have to be unique among all agents (statuses and topology use them alone); copied settings break this. */
	void ReportDuplicateServices(const QByteArray& agentId, const QByteArrayList& serviceIds);
	void RemoveServiceStatuses(const QByteArrayList& serviceIds) const;
	static void AppendServicesListFields(imtgql::CGqlRequest& gqlRequest);
	static void AppendServiceDataFields(imtgql::CGqlRequest& gqlRequest);
	
protected:
	I_REF(agentinodata::IServiceManager, m_serviceManagerCompPtr);
	I_REF(imtbase::IObjectCollection, m_serviceStatusCollectionCompPtr);
	I_REF(imtbase::IObjectCollection, m_agentCollectionCompPtr);
	I_REF(IEnrollmentController, m_enrollmentControllerCompPtr);
	I_REF(imtclientgql::IAsyncGqlClient, m_asyncApiClientCompPtr);
	I_REF(IServiceVersionInstallationTracker, m_installationTrackerCompPtr);
	I_REF(imtauth::ISecurityAuditLog, m_securityAuditLogCompPtr);

	// Agents with an async ServicesList reconcile in flight. Coalesces overlapping
	// reconciles: a request that arrives while one is running is deferred, not dropped.
	// (Per-service GetService inside ApplyServicesListReconcile is async + list-seeded, so a
	// notify can re-enter during that pass — this guard keeps the passes serialized.)
	QSet<QByteArray> m_agentsBeingReconciled;
	QSet<QByteArray> m_reportedDuplicateServices;
	// Agents that need another reconcile after the in-flight one completes (queued).
	// Touched only on this component's thread (via QueuedConnection).
	mutable QSet<QByteArray> m_pendingReconcile;

	void QueueReconcile(const QByteArray& agentId) const;
	/**
		Queue a non-blocking GetService+mirror after the notify response is sent.
		Must not run inside the notify handler (agent blocked in Wait on notify).
		Must not block the server thread with sync Wait — that freezes the UI and
		floods the agent with concurrent /Agent/graphql work.
	*/
	void QueueServiceSync(const QByteArray& agentId, const QByteArray& serviceId) const;
	/** Apply an already-fetched ServiceData into the server mirror (insert or update). */
	bool ApplyServiceDataToMirror(
				const QByteArray& agentId,
				const QByteArray& serviceId,
				const sdl::V1_0::agentino::CServiceData& serviceData,
				QString& errorMessage);
	/**
		Non-blocking GetService to the agent, then ApplyServiceDataToMirror.
		Preferred for live notify path. Returns false only if dispatch failed.
	*/
	bool StartAsyncServiceSync(
				const QByteArray& agentId,
				const QByteArray& serviceId,
				QString& errorMessage);
	/**
		Apply a completed ServicesList payload: diff against the mirror, drop stale
		services, and (re)sync the current ones.
	*/
	bool ApplyServicesListReconcile(
				const QByteArray& agentId,
				const sdl::V1_0::agentino::CServiceListPayload& listPayload,
				QString& errorMessage);
	/** Non-blocking ServicesList, then ApplyServicesListReconcile on completion. */
	bool StartAsyncAgentReconcile(const QByteArray& agentId, QString& errorMessage);

private Q_SLOTS:
	void OnDeferredReconcile();
};


} // namespace agentinogql


