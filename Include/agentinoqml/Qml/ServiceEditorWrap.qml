import QtQuick 2.0
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtgui 1.0
import imtguigql 1.0
import imtdocgui 1.0
import imtauthgui 1.0
import imtcontrols 1.0
import agentino 1.0
import agentinoServicesSdl 1.0

ServiceEditor {
	id: serviceEditor

	// clientId is declared on ServiceEditor; set by collection/topology views.
	property string serviceId: serviceEditor.serviceData ? serviceEditor.serviceData.m_id : ""

	// L3 transport isolated from presentation (QG2).
	property var transport: ServiceEditorTransport {
		headersProvider: serviceEditor
	}

	onLoadPlugin: {
		serviceEditor.pluginLoaded = false
		serviceEditor.pluginLoading = true
		serviceEditor.pluginLoadFailed = false
		if (!serviceEditor.serviceData){
			return
		}
		transport.loadPlugin(serviceEditor.serviceData.m_path)
	}

	onServiceDataChanged: {
		if (serviceData){
			if (serviceData.hasInputConnections() && serviceData.m_inputConnections.count > 0){
				serviceEditor.pluginLoading = false
				serviceEditor.pluginLoadFailed = false
				serviceEditor.setPluginLoaded(serviceEditor.serviceData.m_path)
			}
		}
		else{
			serviceEditor.pluginLoaded = false
			serviceEditor.pluginLoading = false
			serviceEditor.pluginLoadFailed = false
		}
	}

	property string loadedSettingsServiceId: ""
	property bool settingsRequested: false
	onServiceIdChanged: {
		if (serviceId !== "" && serviceId !== loadedSettingsServiceId){
			loadedSettingsServiceId = serviceId
			settingsRequested = false
		}
		if (serviceId !== "" && serviceEditor.secretStoreRequestPending){
			serviceEditor.secretStoreRequestPending = false
			transport.loadSecretStore(serviceId)
		}
	}

	onSaveSettings: {
		if (serviceEditor.serviceId === "" || serviceEditor.settingsPath === ""){
			return
		}
		transport.saveSettings(serviceEditor.serviceId, content)
	}

	onLoadConfigurator: {
		if (serviceEditor.serviceId === ""){
			serviceEditor.setConfigurator(false, "", "", qsTr("The service is not saved yet"))
			return
		}
		transport.loadConfigurator(serviceEditor.serviceId)
	}

	// The pages of a service are added before its record is read: the state of the secret store is asked for once the
	// ID of the service is known
	property bool secretStoreRequestPending: false

	onLoadSecretStore: {
		if (serviceEditor.serviceId === ""){
			serviceEditor.secretStoreRequestPending = true
			return
		}
		serviceEditor.secretStoreRequestPending = false
		transport.loadSecretStore(serviceEditor.serviceId)
	}

	onImportMasterKeyRecovery: {
		if (serviceEditor.serviceId === "" || serviceEditor.readOnly){
			serviceEditor.setMasterKeyImported(false, null, qsTr("The service cannot be changed"))
			return
		}
		transport.importMasterKeyRecovery(serviceEditor.serviceId, recoveryDocument, passphrase, replaceUnusableKey)
	}

	onExportMasterKeyRecovery: {
		if (serviceEditor.serviceId === "" || serviceEditor.readOnly){
			serviceEditor.setMasterKeyExported(false, null, "", qsTr("The service cannot be changed"))
			return
		}
		transport.exportMasterKeyRecovery(serviceEditor.serviceId, passphrase)
	}

	onRotateMasterKey: {
		if (serviceEditor.serviceId === "" || serviceEditor.readOnly){
			serviceEditor.setMasterKeyRotated(false, null, qsTr("The service cannot be changed"))
			return
		}
		transport.rotateMasterKey(serviceEditor.serviceId)
	}

	onSaveConfiguratorSettings: {
		if (serviceEditor.serviceId === ""){
			serviceEditor.setConfiguratorSettingsSaved(false, "", qsTr("The service is not saved yet"))
			return
		}

		if (serviceEditor.settingsRestartPhase !== "" || !serviceEditor.canSaveSettingsNow()){
			serviceEditor.cancelConfiguratorSettingsSave()
			return
		}

		// A running service takes the parameters of its schema itself: the agent saves them under it. Other ones are
		// not saved under it (restartRequired): it is stopped and started again if the user agrees
		if (serviceEditor.serviceStatusModel.isRunning(serviceEditor.serviceState)){
			serviceEditor.pendingConfiguratorSettings = settings
			serviceEditor.setSettingsRestartPhase("trying")
			transport.saveConfiguratorSettings(serviceEditor.serviceId, settings, true)
			return
		}

		transport.saveConfiguratorSettings(serviceEditor.serviceId, settings, false)
	}

	function askSettingsRestart(settings){
		ModalDialogManager.showConfirmationDialog(
					qsTr("Restart the service"),
					qsTr("The service is running and takes some of the changed settings only when it is started again. To save the settings it will be stopped and then started again. Restart the service?"),
					function(result){
						if (result === Enums.yes){
							serviceEditor.saveSettingsWithRestart(settings)
						}
						else{
							serviceEditor.cancelConfiguratorSettingsSave()
						}
					})
	}

	// Saving the settings of a running service: "trying" - they are saved under it if it takes them without a restart,
	// "stopping" - it is stopped, "saving" - the settings are saved, "starting" - it is started again; "" - no such
	// saving
	property string settingsRestartPhase: ""
	property string pendingConfiguratorSettings: ""

	// False (and the user is told why) while the service is being started, stopped or updated
	function canSaveSettingsNow(){
		let state = serviceEditor.serviceState
		if (serviceEditor.serviceStatusModel.isTransitional(state) || serviceEditor.serviceStatusModel.isUpdating(state)){
			ModalDialogManager.showWarningDialog(qsTr("The service is being started, stopped or updated. Save the settings when it is finished."))

			return false
		}

		return true
	}

	// The user agreed to restart the service; its status may have changed while the dialog was open
	function saveSettingsWithRestart(settings){
		if (serviceEditor.settingsRestartPhase !== "" || !serviceEditor.canSaveSettingsNow()){
			serviceEditor.cancelConfiguratorSettingsSave()
			return
		}

		if (!serviceEditor.serviceStatusModel.isRunning(serviceEditor.serviceState)){
			transport.saveConfiguratorSettings(serviceEditor.serviceId, settings, false)
			return
		}

		serviceEditor.pendingConfiguratorSettings = settings
		serviceEditor.setSettingsRestartPhase("stopping")
		serviceController.stopService(serviceEditor.serviceId)
	}

	function setSettingsRestartPhase(phase){
		serviceEditor.settingsRestartPhase = phase

		if (phase === "stopping" || phase === "starting"){
			settingsRestartTimer.restart()
		}
		else{
			settingsRestartTimer.stop()
		}

		if (phase === "saving"){
			serviceEditor.setOperationInProgress(true, qsTr("Saving the settings..."))
		}

		if (phase === ""){
			serviceEditor.pendingConfiguratorSettings = ""
		}

		serviceEditor.updateStartStopCommands()
	}

	// The service was not stopped: the settings are not saved, the changes stay
	function abortSettingsRestart(){
		serviceEditor.setSettingsRestartPhase("")
		serviceEditor.setOperationInProgress(false, "")
		serviceEditor.cancelConfiguratorSettingsSave()
		PopupManager.addErrorMessage(qsTr("Unable to stop the service. The settings are not saved."), true)
	}

	// Called on every status of the service while the settings are saved with its restart
	function continueSettingsRestart(){
		let phase = serviceEditor.settingsRestartPhase
		let state = serviceEditor.serviceState
		let statusModel = serviceEditor.serviceStatusModel

		if (phase === "stopping"){
			// RUNNING right after the stop is judged in onServiceStopped
			if (statusModel.isTransitional(state) || statusModel.isRunning(state)){
				return
			}

			if (statusModel.isUnknown(state) || statusModel.isUpdating(state)){
				serviceEditor.abortSettingsRestart()
				return
			}

			// Stopped (or failed, crashed): the process does not run, the settings can be written
			serviceEditor.setSettingsRestartPhase("saving")
			transport.saveConfiguratorSettings(serviceEditor.serviceId, serviceEditor.pendingConfiguratorSettings, false)
		}
		else if (phase === "starting"){
			if (statusModel.isTransitional(state)){
				return
			}

			serviceEditor.setSettingsRestartPhase("")
			if (!statusModel.isRunning(state)){
				PopupManager.addErrorMessage(qsTr("Unable to start the service again"), true)
			}
		}
	}

	// The service was running before the settings were saved: it is started again also if the saving failed
	function finishSettingsSaving(){
		if (serviceEditor.settingsRestartPhase !== "saving"){
			return
		}

		serviceEditor.setOperationInProgress(false, "")
		serviceEditor.setSettingsRestartPhase("starting")
		serviceController.startService(serviceEditor.serviceId)
	}

	// Start and Stop are off while the settings are saved with the restart of the service
	function updateStartStopCommands(){
		if (!serviceEditor.commandsController){
			return
		}

		let busy = serviceEditor.settingsRestartPhase !== ""
		serviceEditor.commandsController.setCommandIsEnabled("Start", !busy && serviceEditor.serviceStatusModel.isStartable(serviceEditor.serviceState) && serviceEditor.isConfigured)
		serviceEditor.commandsController.setCommandIsEnabled("Stop", !busy && serviceEditor.serviceStatusModel.isStoppable(serviceEditor.serviceState))
	}

	// No status came in time (e.g. the agent went away)
	Timer {
		id: settingsRestartTimer
		interval: 60000
		repeat: false

		onTriggered: {
			if (serviceEditor.settingsRestartPhase === "stopping"){
				serviceEditor.abortSettingsRestart()
			}
			else if (serviceEditor.settingsRestartPhase === "starting"){
				serviceEditor.setSettingsRestartPhase("")
			}
		}
	}

	onRequestAvailableConnections: transport.loadAvailableConnections(connectionUsageIds)

	onSetOutputConnection: {
		transport.setOutputConnection(serviceEditor.serviceId, connectionId, dependantConnectionId)
	}

	Connections {
		target: serviceEditor.transport

		function onPluginLoadFailed(){
			serviceEditor.pluginLoadingFailed()
		}

		function onAvailableConnectionsLoaded(payload){
			serviceEditor.setAvailableConnections(payload)
		}

		function onOutputConnectionSet(connectionId, successful, connectionParam){
			serviceEditor.outputConnectionApplied(connectionId, successful, connectionParam)
		}

		function onSecretStoreLoaded(successful, store, message){
			serviceEditor.setSecretStore(successful, store, message)
		}

		function onMasterKeyImported(successful, store, message){
			serviceEditor.setMasterKeyImported(successful, store, message)
		}

		function onMasterKeyExported(successful, store, recoveryDocument, message){
			serviceEditor.setMasterKeyExported(successful, store, recoveryDocument, message)
		}

		function onMasterKeyRotated(successful, store, message){
			serviceEditor.setMasterKeyRotated(successful, store, message)
		}

		function onConfiguratorLoaded(successful, qml, settings, message){
			serviceEditor.setConfigurator(successful, qml, settings, message)
		}

		function onConfiguratorSettingsSaved(successful, settings, message, restartRequired){
			if (serviceEditor.settingsRestartPhase === "trying"){
				let pendingSettings = serviceEditor.pendingConfiguratorSettings
				serviceEditor.setSettingsRestartPhase("")
				if (restartRequired){
					serviceEditor.askSettingsRestart(pendingSettings)
					return
				}
			}

			serviceEditor.setConfiguratorSettingsSaved(successful, settings, message)
			serviceEditor.finishSettingsSaving()
		}

		function onPluginLoaded(pluginInfo) {
			if (!serviceEditor.serviceData){
				return
			}
			let documentManager = serviceEditor.documentManager
			if (!documentManager){
				return
			}
			documentManager.setBlockUndoManager(serviceEditor.serviceId, true)
			let info = pluginInfo
			if (info && info.hasInputConnections && info.hasInputConnections()){
				serviceEditor.serviceData.m_inputConnections = info.m_inputConnections.copyMe()
				serviceEditor.serviceData.m_inputConnections.owner = serviceEditor.serviceData
			}
			if (info && info.hasOutputConnections && info.hasOutputConnections()){
				serviceEditor.serviceData.m_outputConnections = info.m_outputConnections.copyMe()
				serviceEditor.serviceData.m_outputConnections.owner = serviceEditor.serviceData
			}
			documentManager.setBlockUndoManager(serviceEditor.serviceId, false)
			serviceEditor.setPluginLoaded(serviceEditor.serviceData.m_path)
			serviceEditor.pluginLoading = false
			serviceEditor.updateGui()
		}
		function onCollectionChangedForService(serviceId) {
			if (!serviceEditor.serviceData){
				return
			}
			if (serviceId === serviceEditor.serviceData.m_id){
				let ok = true
				if (serviceEditor.serviceData.hasInputConnections()){
					ok = serviceEditor.serviceData.m_inputConnections.count === 0
				}
				if (ok){
					serviceEditor.pluginLoaded = false
					serviceEditor.pluginLoading = false
					serviceEditor.pluginLoadFailed = false
					serviceDocumentDataController.documentId = serviceId
					serviceDocumentDataController.updateDocumentModel()
				}
			}
		}
	}

	// Set when the user chose "save and start" while the editor was dirty; consumed by
	// the onDocumentSaved handler below once the save round-trip actually completes.
	property bool startAfterSave: false

	commandsDelegateComp: Component {ViewCommandsDelegateBase {
			view: serviceEditor;

			function commandHandle(commandId, params){
				// On the page "Service Settings" Undo, Redo and Save are the ones of the settings, not of the service record
				if (serviceEditor.handleSettingsCommand(commandId)){
					return
				}

				commandActivated(commandId)
			}

			onCommandActivated: {
				let serviceId = serviceEditor.serviceId

				if (commandId == "Start"){
					if (serviceEditor.serviceIsDirty){
						ModalDialogManager.showConfirmationDialog(
									qsTr("Unsaved changes"),
									qsTr("This service has unsaved changes. Save and start it?"),
									function(result){
										if (result === Enums.yes){
											serviceEditor.startAfterSave = true
											serviceEditor.documentManager.saveDocument(serviceEditor.documentId)
										}
										// No / Cancel: leave the service as-is, do not start.
									})
					}
					else{
						if (serviceEditor.commandsController){
							serviceEditor.commandsController.setCommandIsEnabled("Start", false)
						}
						serviceController.startService(serviceId)
					}
				}
				else if (commandId == "Stop"){
					if (serviceEditor.commandsController){
						serviceEditor.commandsController.setCommandIsEnabled("Stop", false)
					}
					serviceController.stopService(serviceId)
				}
			}
		}
	}

	commandsControllerComp: Component {GqlBasedCommandsController {
			typeId: "Service";
			function getHeaders(){
				return serviceEditor.getHeaders();
			}

			onCommandsReceived: {
				serviceEditor.commandsReceived = true
			}
		}
	}

	property bool commandsReceived: false

	property var serviceStatusModel: ServiceStatusModel {}

	// Start is meaningless (and currently just round-trips into "Running impossible") until
	// something is actually configured to run - gate the button on it in addition to status.
	property bool isConfigured: serviceData
				&& ((serviceData.m_path !== undefined && serviceData.m_path !== "")
					|| (serviceData.m_startScript !== undefined && serviceData.m_startScript !== ""))

	property bool updateCommands: commandsReceived && serviceData !== null
	onUpdateCommandsChanged: {
		if (updateCommands && commandsController){
			let status = serviceEditor.serviceStatus !== ""
				? serviceEditor.serviceState
				: serviceEditor.serviceStatusModel.normalize(serviceData.m_status)
			// undefined (agent offline) is not startable/stoppable.
			commandsController.setCommandIsEnabled("Start", serviceEditor.serviceStatusModel.isStartable(status) && serviceEditor.isConfigured)
			commandsController.setCommandIsEnabled("Stop", serviceEditor.serviceStatusModel.isStoppable(status))
		}
	}

	ServiceDocumentDataController {
		id: serviceDocumentDataController
		function getHeaders(){
			return serviceEditor.getHeaders();
		}

		onModelChanged: {
			let documentManager = serviceEditor.documentManager
			if (documentManager){
				documentManager.setBlockUndoManager(documentId, true)
				serviceEditor.serviceData.copyFrom(documentModel)
				documentManager.setBlockUndoManager(documentId, false)
				documentManager.clearUndoManager(documentId)
				serviceEditor.setServiceStatus(documentModel.m_status)
				serviceEditor.refreshIsNewService()
				serviceEditor.updateStartStopCommands()
				serviceEditor.serviceIsDirty = false
				serviceEditor.doUpdateGui()
				serviceEditor.pluginLoading = false
				serviceEditor.pluginLoadFailed = false
				serviceEditor.setPluginLoaded(serviceEditor.serviceData.m_path)
			}
		}
	}

	Connections {
		target: serviceEditor.documentManager
		function onDocumentIsDirtyChanged(documentId, isDirty) {
			if (documentId === serviceEditor.documentId){
				serviceEditor.serviceIsDirty = isDirty
			}
		}

		function onDocumentSaved(savedDocumentId) {
			if (savedDocumentId !== serviceEditor.documentId){
				return
			}

			serviceEditor.serviceIsDirty = false
			serviceDocumentDataController.documentId = savedDocumentId
			serviceDocumentDataController.updateDocumentModel()

			if (serviceEditor.startAfterSave){
				serviceEditor.startAfterSave = false
				serviceController.startService(serviceEditor.serviceId)
			}
		}
	}

	GqlBasedServiceController {
		id: serviceController
		onBeginStartService: {
			serviceEditor.setOperationInProgress(true, qsTr("Starting service..."))
			if (serviceEditor.commandsController){
				serviceEditor.commandsController.setCommandIsEnabled("Start", false)
				serviceEditor.commandsController.setCommandIsEnabled("Stop", false)
			}
		}

		onBeginStopService: {
			serviceEditor.setOperationInProgress(true, qsTr("Stopping service..."))
			if (serviceEditor.commandsController){
				serviceEditor.commandsController.setCommandIsEnabled("Start", false)
				serviceEditor.commandsController.setCommandIsEnabled("Stop", false)
			}
		}

		onServiceStatusChanged: {
			if (serviceId === serviceEditor.serviceId){
				serviceEditor.setServiceStatus(status)
				let normalized = serviceEditor.serviceStatus
				if (normalized === ServiceStatus.s_Starting){
					serviceEditor.setOperationInProgress(true, qsTr("Starting service..."))
				}
				else if (normalized === ServiceStatus.s_Stopping){
					serviceEditor.setOperationInProgress(true, qsTr("Stopping service..."))
				}
				else {
					serviceEditor.setOperationInProgress(false, "")
				}

				// isStartable/isStoppable treat undefined as neither (agent offline).
				serviceEditor.updateStartStopCommands()
				serviceEditor.continueSettingsRestart()
			}
		}

		// The answer to the stop: RUNNING in it means the service was not stopped
		onServiceStopped: {
			if (serviceId === serviceEditor.serviceId && serviceEditor.settingsRestartPhase === "stopping"
					&& serviceEditor.serviceStatusModel.isRunning(serviceEditor.serviceState)){
				serviceEditor.abortSettingsRestart()
			}
		}

		onStartServiceFailed: {
			if (serviceId === serviceEditor.serviceId){
				serviceEditor.setOperationInProgress(false, "")
				if (serviceEditor.settingsRestartPhase === "starting"){
					serviceEditor.setSettingsRestartPhase("")
					PopupManager.addErrorMessage(qsTr("Unable to start the service again"), true)
				}
			}
		}

		onStopServiceFailed: {
			if (serviceId === serviceEditor.serviceId){
				serviceEditor.setOperationInProgress(false, "")
				if (serviceEditor.settingsRestartPhase === "stopping"){
					serviceEditor.abortSettingsRestart()
				}
			}
		}

		function getHeaders(){
			return serviceEditor.getHeaders()
		}
	}
}
