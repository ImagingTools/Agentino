import QtQuick 2.0
import Acf 1.0
import imtguigql 1.0
import agentinoServicesSdl 1.0

/**
	L3 transport for ServiceEditorWrap (QG2).
	Holds GQL senders / subscription; editor view binds via signals only.
*/
QtObject {
	id: root

	property var headersProvider: null

	signal settingsLoaded(string content, bool exists, string path)
	signal settingsSaved(string content, bool exists, string path)
	signal pluginLoaded(var pluginInfo)
	signal pluginLoadFailed()
	signal collectionChangedForService(string serviceId)
	signal availableConnectionsLoaded(var payload)
	signal outputConnectionSet(string connectionId, bool successful, var connectionParam)
	// "Service Settings" page: GUI (QML) and settings (JSON) of the server configurator of the service
	signal configuratorLoaded(bool successful, string qml, string settings, string message)
	// restartRequired: saved with whileRunning, nothing was saved: the service takes some of the settings only when it
	// is started again
	signal configuratorSettingsSaved(bool successful, string settings, string message, bool restartRequired)
	// "Secret Store" page: the secret store of the service as its agent sees it (store: see secretStoreObject()), and the
	// end of the import of a recovery file of its master key
	signal secretStoreLoaded(bool successful, var store, string message)
	signal masterKeyImported(bool successful, var store, string message)
	// recoveryDocument: the content of the exported recovery file, empty if the export failed
	signal masterKeyExported(bool successful, var store, string recoveryDocument, string message)
	signal masterKeyRotated(bool successful, var store, string message)

	function getHeaders() {
		if (headersProvider && headersProvider.getHeaders)
			return headersProvider.getHeaders()
		return {}
	}

	function loadSettings(serviceId) {
		getServiceSettingsInput.m_serviceId = serviceId
		getServiceSettingsRequestSender.send(getServiceSettingsInput)
	}

	function saveSettings(serviceId, content) {
		updateServiceSettingsInput.m_serviceId = "" + serviceId
		updateServiceSettingsInput.m_content = "" + content
		updateServiceSettingsRequestSender.send(updateServiceSettingsInput)
	}

	/**
		The agent runs the server configurator of the service without its GUI: it reads the settings file of the
		service and gives the QML of its GUI.
	*/
	function loadConfigurator(serviceId) {
		getServiceConfiguratorInput.m_serviceId = "" + serviceId
		getServiceConfiguratorRequestSender.send(getServiceConfiguratorInput)
	}

	// Apply of the configurator: the agent lets the configurator write the settings to the settings file.
	// whileRunning: the service runs, the settings are saved only if it takes them without a restart
	function saveConfiguratorSettings(serviceId, settings, whileRunning) {
		updateServiceConfiguratorSettingsInput.m_serviceId = "" + serviceId
		updateServiceConfiguratorSettingsInput.m_settings = "" + settings
		updateServiceConfiguratorSettingsInput.m_whileRunning = whileRunning === true
		updateServiceConfiguratorSettingsRequestSender.send(updateServiceConfiguratorSettingsInput)
	}

	function loadSecretStore(serviceId) {
		getServiceSecretStoreInput.m_serviceId = "" + serviceId
		getServiceSecretStoreRequestSender.send(getServiceSecretStoreInput)
	}

	/**
		The content of the recovery file goes to the agent with its passphrase: the agent restores the master key for its
		own account. The input is serialized by send(), it is cleared right after.
		replaceUnusableKey: a key file the agent cannot use is replaced (the agent keeps it under another name).
	*/
	function importMasterKeyRecovery(serviceId, recoveryDocument, passphrase, replaceUnusableKey) {
		importServiceMasterKeyInput.m_serviceId = "" + serviceId
		importServiceMasterKeyInput.m_recoveryDocument = "" + recoveryDocument
		importServiceMasterKeyInput.m_passphrase = "" + passphrase
		importServiceMasterKeyInput.m_replaceUnusableKey = replaceUnusableKey === true
		importServiceMasterKeyRequestSender.send(importServiceMasterKeyInput)
		importServiceMasterKeyInput.m_passphrase = ""
		importServiceMasterKeyInput.m_recoveryDocument = ""
	}

	/**
		A recovery file of the master key the agent uses, encrypted under the passphrase. The input is serialized by
		send(), it is cleared right after.
	*/
	function exportMasterKeyRecovery(serviceId, passphrase) {
		exportServiceMasterKeyInput.m_serviceId = "" + serviceId
		exportServiceMasterKeyInput.m_passphrase = "" + passphrase
		exportServiceMasterKeyRequestSender.send(exportServiceMasterKeyInput)
		exportServiceMasterKeyInput.m_passphrase = ""
	}

	// A new master key of the secret store; the agent refuses it while a service that uses the store runs
	function rotateMasterKey(serviceId) {
		rotateServiceMasterKeyInput.m_serviceId = "" + serviceId
		rotateServiceMasterKeyRequestSender.send(rotateServiceMasterKeyInput)
	}

	// A plain object of a ServiceSecretStorePayload: the view keeps no SDL object released with the next response
	function secretStoreObject(payload) {
		return {
			exists: payload.m_exists === true,
			storeFile: payload.m_storeFile ? payload.m_storeFile : "",
			masterKeyFile: payload.m_masterKeyFile ? payload.m_masterKeyFile : "",
			account: payload.m_account ? payload.m_account : "",
			readable: payload.m_readable === true,
			secretCount: payload.m_secretCount ? payload.m_secretCount : 0,
			keyAvailable: payload.m_keyAvailable === true,
			keyMissing: payload.m_keyMissing === true,
			keyUnusable: payload.m_keyUnusable === true,
			keyId: payload.m_keyId ? payload.m_keyId : "",
			foreignKeyIds: payload.m_foreignKeyIds ? payload.m_foreignKeyIds : "",
			keyProtection: payload.m_keyProtection ? payload.m_keyProtection : "",
			problem: payload.m_problem ? payload.m_problem : ""
		}
	}

	function loadPlugin(servicePath) {
		loadPluginInput.m_servicePath = servicePath
		loadPluginRequestSender.send(loadPluginInput)
	}

	/**
		Candidate producers for the given output slots. Asked for only when the editor
		actually needs the pick-list, so ordinary reads of a service stay cheap.
	*/
	function loadAvailableConnections(connectionUsageIds) {
		availableConnectionsInput.m_connectionUsageIds = connectionUsageIds
		availableConnectionsRequestSender.send(availableConnectionsInput)
	}

	/**
		Apply immediately - independent of the rest of ServiceData, so picking a producer
		for one Output Connection does not require saving the whole service record.
		dependantConnectionId === "" clears the selection.
	*/
	function setOutputConnection(serviceId, connectionId, dependantConnectionId) {
		setOutputConnectionInput.m_serviceId = "" + serviceId
		setOutputConnectionInput.m_connectionId = "" + connectionId
		setOutputConnectionInput.m_dependantConnectionId = "" + dependantConnectionId
		setOutputConnectionRequestSender.connectionId = "" + connectionId
		setOutputConnectionRequestSender.send(setOutputConnectionInput)
	}

	property ServiceInput getServiceSettingsInput: ServiceInput {}
	property ServiceSettingsInput updateServiceSettingsInput: ServiceSettingsInput {}
	property ServiceInput getServiceConfiguratorInput: ServiceInput {}
	property ServiceConfiguratorSettingsInput updateServiceConfiguratorSettingsInput: ServiceConfiguratorSettingsInput {}
	property ServiceInput getServiceSecretStoreInput: ServiceInput {}
	property ImportServiceMasterKeyInput importServiceMasterKeyInput: ImportServiceMasterKeyInput {}
	property ExportServiceMasterKeyInput exportServiceMasterKeyInput: ExportServiceMasterKeyInput {}
	property ServiceInput rotateServiceMasterKeyInput: ServiceInput {}
	property LoadPluginInput loadPluginInput: LoadPluginInput {}
	property AvailableConnectionsInput availableConnectionsInput: AvailableConnectionsInput {}
	property SetOutputConnectionInput setOutputConnectionInput: SetOutputConnectionInput {}

	// Wire command names (match AgentinoServicesSdlCommandIds) as string literals so
	// JQML never sends with an unresolved singleton binding.
	property GqlSdlRequestSender availableConnectionsRequestSender: GqlSdlRequestSender {
		gqlCommandId: "AvailableConnections"
		sdlObjectComp: Component {
			AvailableConnectionsPayload {
				onFinished: root.availableConnectionsLoaded(this)
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender setOutputConnectionRequestSender: GqlSdlRequestSender {
		property string connectionId: ""
		requestType: 1
		gqlCommandId: "SetOutputConnection"
		sdlObjectComp: Component {
			SetOutputConnectionResponse {
				onFinished: {
					let ok = m_succesful === true
					root.outputConnectionSet(root.setOutputConnectionRequestSender.connectionId, ok, ok ? m_connectionParam : null)
				}
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender getServiceSettingsRequestSender: GqlSdlRequestSender {
		gqlCommandId: "GetServiceSettings"
		sdlObjectComp: Component {
			ServiceSettingsPayload {
				onFinished: root.settingsLoaded(m_content, m_exists, m_path)
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender updateServiceSettingsRequestSender: GqlSdlRequestSender {
		requestType: 1
		gqlCommandId: "UpdateServiceSettings"
		sdlObjectComp: Component {
			ServiceSettingsPayload {
				onFinished: root.settingsSaved(m_content, m_exists, m_path)
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	// The settings can be large and hold passwords: a response is released with the next one
	property GqlSdlRequestSender getServiceConfiguratorRequestSender: GqlSdlRequestSender {
		gqlCommandId: "GetServiceConfigurator"
		releasePreviousResponse: true
		onFinished: {
			if (status === -1)
				root.configuratorLoaded(false, "", "", qsTr("The request to the agent failed"))
		}
		sdlObjectComp: Component {
			ServiceConfiguratorPayload {
				onFinished: root.configuratorLoaded(m_successful === true, m_qml ? m_qml : "", m_settings ? m_settings : "", m_message ? m_message : "")
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender updateServiceConfiguratorSettingsRequestSender: GqlSdlRequestSender {
		requestType: 1
		gqlCommandId: "UpdateServiceConfiguratorSettings"
		releasePreviousResponse: true
		onFinished: {
			if (status === -1)
				root.configuratorSettingsSaved(false, "", qsTr("The request to the agent failed"), false)
		}
		sdlObjectComp: Component {
			ServiceConfiguratorPayload {
				onFinished: root.configuratorSettingsSaved(m_successful === true, m_settings ? m_settings : "", m_message ? m_message : "", m_restartRequired === true)
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender getServiceSecretStoreRequestSender: GqlSdlRequestSender {
		gqlCommandId: "GetServiceSecretStore"
		releasePreviousResponse: true
		onFinished: {
			if (status === -1)
				root.secretStoreLoaded(false, null, qsTr("The request to the agent failed"))
		}
		sdlObjectComp: Component {
			ServiceSecretStorePayload {
				onFinished: root.secretStoreLoaded(m_successful === true, root.secretStoreObject(this), m_message ? m_message : "")
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender importServiceMasterKeyRequestSender: GqlSdlRequestSender {
		requestType: 1
		gqlCommandId: "ImportServiceMasterKeyRecovery"
		releasePreviousResponse: true
		onFinished: {
			if (status === -1)
				root.masterKeyImported(false, null, qsTr("The request to the agent failed"))
		}
		sdlObjectComp: Component {
			ServiceSecretStorePayload {
				onFinished: root.masterKeyImported(m_successful === true, root.secretStoreObject(this), m_message ? m_message : "")
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender exportServiceMasterKeyRequestSender: GqlSdlRequestSender {
		requestType: 1
		gqlCommandId: "ExportServiceMasterKeyRecovery"
		releasePreviousResponse: true
		onFinished: {
			if (status === -1)
				root.masterKeyExported(false, null, "", qsTr("The request to the agent failed"))
		}
		sdlObjectComp: Component {
			ServiceSecretStorePayload {
				onFinished: root.masterKeyExported(m_successful === true, root.secretStoreObject(this),
												   m_recoveryDocument ? m_recoveryDocument : "", m_message ? m_message : "")
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender rotateServiceMasterKeyRequestSender: GqlSdlRequestSender {
		requestType: 1
		gqlCommandId: "RotateServiceMasterKey"
		releasePreviousResponse: true
		onFinished: {
			if (status === -1)
				root.masterKeyRotated(false, null, qsTr("The request to the agent failed"))
		}
		sdlObjectComp: Component {
			ServiceSecretStorePayload {
				onFinished: root.masterKeyRotated(m_successful === true, root.secretStoreObject(this), m_message ? m_message : "")
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property GqlSdlRequestSender loadPluginRequestSender: GqlSdlRequestSender {
		gqlCommandId: "LoadPlugin"
		requestType: 1
		onFinished: {
			if (status === -1)
				root.pluginLoadFailed()
		}
		sdlObjectComp: Component {
			PluginInfo {
				onFinished: root.pluginLoaded(this)
			}
		}
		function getHeaders() { return root.getHeaders() }
	}

	property SubscriptionClient subscriptionClient: SubscriptionClient {
		gqlCommandId: "OnServicesCollectionChanged"
		function getHeaders() { return root.getHeaders() }
		onMessageReceived: {
			if (data.containsKey("serviceid"))
				root.collectionChangedForService(data.getData("serviceid"))
		}
	}
}
