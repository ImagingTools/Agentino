import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtgui 1.0
import imtguigql 1.0
import imtauthgui 1.0
import agentinoUpdatesSdl 1.0

// Tab of an installation of a service version started by "Install" of the versions page (ServiceVersionsView.qml;
// document type "ServiceVersionInstallation" of the "Update" document service, see UpdatePage.qml). The document
// ID is the ID of the installation (InstallServiceVersionPayload.installationId); the versions page opens the
// tab and switches to it as soon as the installation has started.
// The tab lists the services of the agents the version is installed on, one row each, with the stages of the
// installation on the agent in their order - download of the archives, unpacking of the archives, stop of the
// service, copying of the files (the install scripts of the archives), start of the service - as the agent
// reports them (ServiceVersionInstallation.stage of Updates.sdl): the done stages are marked by StateOk, the
// running one by a spinner, the stage an installation has failed at by Error with the reason below. The stages
// "Downloading", "Unpacking the archive" and "Copying the files" have their progress in percent in brackets after
// the name ("Downloading (42%)", ServiceVersionInstallation.progress), the running one and the one an installation
// has ended at. An agent
// that has installed the version gets StateOk on the right; when the installation has ended on every agent,
// the tab says so ("All agents have been updated ..."). The state is requested from the server every second
// (GetServiceVersionInstallation) until the installation has ended.
// The installation on an agent can be cancelled by "Cancel" of its row (CancelServiceVersionInstallation, after a
// confirmation) while the agent has not stopped the service yet - the stages "Downloading" and "Unpacking the
// archive" or before them: the row says "Cancelling..." until the agent has cancelled the update, then the stage
// it was cancelled at is marked by Warning, as the agent on the right. Later the service is being replaced and
// the button is not shown: a cancellation then would leave the service half-updated.
// The list takes the upper half of the tab and scrolls when it does not fit. The lower half has two views,
// switched by the tabs above them: "Log" (the default) - the log of the installation: its start, each stage
// begun and the result on every service, with the time and the reason of a failure (InstallServiceVersionPayload.
// logEntries) - and "Terminal" - the terminal (TerminalView, as "Terminal" of the agent editor; only with the right
// "RemoteTerminal") of the agent selected by a click on its row, the first agent at first.
ViewBase {
	id: installationView

	// The ID of the installation, set by DocumentService.setupDocumentView
	property string documentId: ""

	property string version: ""
	// Rows: {agentId, agentName, serviceName, showServiceName, installState ("Running", "Succeeded", "Failed",
	// "Cancelled"), stage (see stageIds; empty until the agent reports one), progress (of the stage in percent, -1 if
	// it has none: see getStageLabel), message, cancelling (the cancellation
	// was requested, the agent has not answered yet), firstOfAgent (the first row of its agent: it has the button
	// "Cancel" of the agent), agentCancellable (the installation on the agent can be cancelled now, see
	// isCancellableRow), agentCancelling (a service of the agent is being cancelled)}
	property ListModel installations: ListModel {}
	// The first answer has come
	property bool loaded: false
	property bool finished: false
	property string resultText: ""
	// The version is installed on every agent
	property bool resultSucceeded: false
	// The installation was cancelled on every agent
	property bool resultCancelled: false
	property bool requestPending: false
	// Failed requests in a row (the server is not reachable, the installation is unknown)
	property int failedRequestCount: 0

	readonly property int maxFailedRequestCount: 10

	// Rows of the log: {time (local, "HH:mm:ss"), source (the agent and the service), eventType ("Started", "Stage",
	// "Succeeded", "Failed", "CancelRequested", "Cancelled", "CancelRefused"), text}. The log of the server only grows: the new entries are appended.
	property ListModel logEntries: ListModel {}

	// The view of the lower half: "Log" or "Terminal"
	property string lowerViewId: "Log"
	// The tabs of the lower half: {id, name}
	property ListModel lowerViewsModel: ListModel {}

	// The terminal of the lower half needs the right of the remote terminal (as "Terminal" of the agent editor):
	// without it the lower half has the log only.
	readonly property bool terminalAvailable: PermissionsController.checkPermission("/AgentinoManagement/AgentManagement/RemoteTerminal")

	Component.onCompleted: {
		installationView.addLowerView("Log", qsTr("Log"), "Icons/EventLog")
		if (installationView.terminalAvailable){
			installationView.addLowerView("Terminal", qsTr("Terminal"), "Icons/Terminal")
		}
	}

	// A tab of the lower half, with the roles TabView.addTab gives the tabs of the documents (the same delegate).
	function addLowerView(viewId, name, icon){
		installationView.lowerViewsModel.append({
			"id": viewId,
			"name": name,
			"icon": icon,
			"description": "",
			"waitName": false,
			"pinned": false,
			"loading": false,
			"dirty": false
		})
	}

	function selectLowerView(index){
		if (index >= 0 && index < installationView.lowerViewsModel.count){
			lowerTabsBar.selectedIndex = index
			installationView.lowerViewId = installationView.lowerViewsModel.get(index).id
		}
	}

	// "HH:mm:ss" of the local time of an ISO 8601 time; the text itself if it is not one.
	function formatLogTime(timestamp){
		let date = new Date(timestamp)
		if (timestamp === "" || isNaN(date.getTime())){
			return timestamp
		}

		let pad = function(value){
			return value < 10 ? "0" + value : String(value)
		}

		return pad(date.getHours()) + ":" + pad(date.getMinutes()) + ":" + pad(date.getSeconds())
	}

	// The name of a stage as the list of the agents shows it; the ID itself for an unknown stage.
	function getStageName(stage){
		let index = installationView.stageIds.indexOf(stage)

		return index >= 0 ? installationView.stageNames[index] : stage
	}

	function getLogText(eventType, stage, message){
		if (eventType === "Started"){
			return qsTr("The installation was started")
		}

		if (eventType === "Stage"){
			return installationView.getStageName(stage)
		}

		if (eventType === "Succeeded"){
			return installationView.version !== ""
				   ? qsTr("The version %1 is installed").arg(installationView.version)
				   : qsTr("The version is installed")
		}

		if (eventType === "CancelRequested"){
			return qsTr("The cancellation was requested")
		}

		if (eventType === "Cancelled"){
			return message !== "" ? qsTr("Cancelled: %1").arg(message) : qsTr("Cancelled")
		}

		if (eventType === "CancelRefused"){
			return qsTr("Not cancelled: %1").arg(message !== "" ? message : qsTr("Unknown error"))
		}

		let reason = message !== "" ? message : qsTr("Unknown error")
		if (stage !== ""){
			return qsTr("Failed at the stage \"%1\": %2").arg(installationView.getStageName(stage)).arg(reason)
		}

		return qsTr("Failed: %1").arg(reason)
	}

	// entries: the BaseModel of InstallServiceVersionPayload (m_logEntries)
	function updateLog(entries){
		let count = entries && entries.count !== undefined ? entries.count : 0

		// The log of another installation, or the server has forgotten the installation: it is read again.
		if (count < installationView.logEntries.count){
			installationView.logEntries.clear()
		}

		for (let i = installationView.logEntries.count; i < count; ++i){
			let entry = entries.get(i).item

			let agentName = entry && entry.m_agentName ? String(entry.m_agentName) : (entry && entry.m_agentId ? String(entry.m_agentId) : "")
			let serviceName = entry && entry.m_serviceName ? String(entry.m_serviceName) : ""
			let eventType = entry && entry.m_eventType ? String(entry.m_eventType) : ""
			let stage = entry && entry.m_stage ? String(entry.m_stage) : ""
			let message = entry && entry.m_message ? String(entry.m_message) : ""

			installationView.logEntries.append({
				"time": installationView.formatLogTime(entry && entry.m_timestamp ? String(entry.m_timestamp) : ""),
				"source": serviceName !== "" ? agentName + " / " + serviceName : agentName,
				"eventType": eventType,
				"text": installationView.getLogText(eventType, stage, message)
			})
		}
	}
	// The agent whose terminal is shown: selected by a click on its row, the first agent of the list at first
	property string selectedAgentId: ""
	property string selectedAgentName: ""
	// The agents selected so far: {agentId} - each has its own terminal (TerminalView)
	property ListModel terminalAgents: ListModel {}

	function selectAgent(agentId, agentName){
		if (agentId === ""){
			return
		}

		installationView.selectedAgentName = agentName !== "" ? agentName : agentId

		let found = false
		for (let i = 0; i < installationView.terminalAgents.count; ++i){
			if (installationView.terminalAgents.get(i).agentId === agentId){
				found = true
				break
			}
		}

		if (!found){
			installationView.terminalAgents.append({"agentId": agentId})
		}

		installationView.selectedAgentId = agentId
	}

	// The stages of an installation on an agent, in their order (ServiceVersionInstallation.stage of Updates.sdl)
	readonly property var stageIds: ["Download", "Unpack", "Stop", "Copy", "Start"]
	readonly property var stageNames: [
		qsTr("Downloading"),
		qsTr("Unpacking the archive"),
		qsTr("Stopping the service"),
		qsTr("Copying the files"),
		qsTr("Starting the service")
	]

	// An agent has installed the version since the last answer: the installations of the versions changed.
	signal versionInstalled()

	commandsPanelVisible: false

	function updateGui(){
		installationView.requestState()
	}

	onDocumentIdChanged: {
		installationView.installations.clear()
		installationView.version = ""
		installationView.loaded = false
		installationView.finished = false
		installationView.resultText = ""
		installationView.resultSucceeded = false
		installationView.resultCancelled = false
		installationView.failedRequestCount = 0
		installationView.cancelRequestedAgents = {}
		installationView.selectedAgentId = ""
		installationView.selectedAgentName = ""
		installationView.terminalAgents.clear()
		installationView.logEntries.clear()

		installationView.requestState()
	}

	function requestState(){
		if (installationView.documentId === "" || installationView.requestPending || installationView.finished){
			return
		}

		installationView.requestPending = true
		installationView.stateRequestSerial++
		stateRequestSender.requestedSerial = installationView.stateRequestSerial
		stateRequestSender.requestedInstallationId = installationView.documentId
		installationView.installationInput.m_installationId = installationView.documentId
		stateRequestSender.send(installationView.installationInput)
	}

	// State of a stage of a row: "done", "current", "failed", "cancelled" (the installation was cancelled at it) or
	// "pending".
	function getStageState(installState, stage, stageIndex){
		if (installState === "Succeeded"){
			return "done"
		}

		let currentIndex = installationView.stageIds.indexOf(stage)
		if (stageIndex < currentIndex){
			return "done"
		}

		if (stageIndex === currentIndex){
			if (installState === "Failed"){
				return "failed"
			}

			return installState === "Cancelled" ? "cancelled" : "current"
		}

		return "pending"
	}

	// The stages with a progress (the archives downloaded, unpacked, installed by their install scripts)
	readonly property var progressStageIds: ["Download", "Unpack", "Copy"]

	// The name of a stage in a row: the stage the installation is at (or ended at) has its progress in percent after
	// the name, "Downloading (42%)", when the agent reports it.
	function getStageLabel(stageIndex, stageState, progress){
		let name = installationView.stageNames[stageIndex]

		let isReached = stageState === "current" || stageState === "failed" || stageState === "cancelled"
		if (isReached && progress >= 0 && installationView.progressStageIds.indexOf(installationView.stageIds[stageIndex]) >= 0){
			return qsTr("%1 (%2%)").arg(name).arg(Math.round(progress))
		}

		return name
	}

	// The stages the installation on a service can be cancelled at: the agent has not stopped the service yet
	// (IServiceVersionInstallationTracker::IsCancellableStage). An empty stage: the agent has not begun the update.
	readonly property var cancellableStageIds: ["", "Download", "Unpack"]

	// The installation of a row can be cancelled now.
	function isCancellableRow(row){
		return row.installState === "Running" && !row.cancelling && installationView.cancellableStageIds.indexOf(row.stage) >= 0
	}

	// The agents whose cancellation was requested, until the state of the installation shows it: {agentId: serial},
	// the serial is -1 while the server has not answered the cancellation, then the serial of the first request of
	// the state sent after the answer (see stateRequestSerial). The row hides "Cancel" meanwhile.
	property var cancelRequestedAgents: ({})
	// The serial of the last request of the state
	property int stateRequestSerial: 0

	// Asks the user and cancels the installation on the services of the agent.
	function cancelAgentInstallation(agentId, agentName){
		if (agentId === "" || installationView.documentId === ""){
			return
		}

		ModalDialogManager.showConfirmationDialog(
					qsTr("Cancel the update"),
					qsTr("Cancel the update of the services of the agent %1? The services keep their current version.").arg(agentName !== "" ? agentName : agentId),
					function(result){
						if (result === Enums.yes){
							installationView.sendCancelRequest(agentId)
						}
					})
	}

	function sendCancelRequest(agentId){
		if (cancelRequestSender.requestPending){
			return
		}

		installationView.setCancelRequested(agentId, -1)

		cancelRequestSender.requestPending = true
		cancelRequestSender.requestedInstallationId = installationView.documentId
		cancelRequestSender.requestedAgentId = agentId
		installationView.cancelInput.m_installationId = installationView.documentId
		installationView.cancelInput.m_agentId = agentId
		cancelRequestSender.send(installationView.cancelInput)
	}

	// Sets the serial of the mark of the agent; null removes the mark. A new object: the bindings of the rows are
	// evaluated again.
	function setCancelRequested(agentId, serial){
		let agents = {}
		for (let id in installationView.cancelRequestedAgents){
			if (id !== agentId){
				agents[id] = installationView.cancelRequestedAgents[id]
			}
		}

		if (serial !== null){
			agents[agentId] = serial
		}

		installationView.cancelRequestedAgents = agents
	}

	// The answer of the state request with the serial has come: the marks it shows are removed.
	function removeShownCancelMarks(answeredSerial){
		let agents = {}
		let changed = false
		for (let id in installationView.cancelRequestedAgents){
			let serial = installationView.cancelRequestedAgents[id]
			if (serial >= 0 && serial <= answeredSerial){
				changed = true
			}
			else{
				agents[id] = serial
			}
		}

		if (changed){
			installationView.cancelRequestedAgents = agents
		}
	}

	// requested: the server has accepted the cancellation - the mark stays until the state shows it.
	function endCancelRequest(requested){
		installationView.setCancelRequested(cancelRequestSender.requestedAgentId,
											requested ? installationView.stateRequestSerial + 1 : null)

		cancelRequestSender.requestPending = false
		cancelRequestSender.requestedAgentId = ""
	}

	// installations: the BaseModel of InstallServiceVersionPayload (m_installations)
	function update(version, installations){
		if (version !== ""){
			installationView.version = version
		}

		let rows = []
		let serviceCounts = {}
		let count = installations && installations.count !== undefined ? installations.count : 0
		for (let i = 0; i < count; ++i){
			let installation = installations.get(i).item
			if (!installation || installation.m_started !== true){
				continue
			}

			let agentId = String(installation.m_agentId)
			serviceCounts[agentId] = serviceCounts.hasOwnProperty(agentId) ? serviceCounts[agentId] + 1 : 1

			rows.push({
				"agentId": agentId,
				"agentName": installation.m_agentName ? String(installation.m_agentName) : agentId,
				"serviceName": installation.m_serviceName ? String(installation.m_serviceName) : "",
				"showServiceName": false,
				"installState": installation.m_state ? String(installation.m_state) : "Running",
				"stage": installation.m_stage ? String(installation.m_stage) : "",
				// -1: the stage has no progress (a server not sending it gives 0, shown for the stages with progress only)
				"progress": installation.m_progress !== undefined && installation.m_progress !== null
							? Number(installation.m_progress) : -1,
				"message": installation.m_message ? String(installation.m_message) : "",
				"cancelling": installation.m_cancelling === true,
				"firstOfAgent": false,
				"agentCancellable": false,
				"agentCancelling": false
			})
		}

		// The cancellation is done for all the services of an agent: the agent can be cancelled when one of its
		// services can, it is being cancelled when one of its running services is.
		let cancellableAgents = {}
		let cancellingAgents = {}
		for (let c = 0; c < rows.length; ++c){
			if (installationView.isCancellableRow(rows[c])){
				cancellableAgents[rows[c].agentId] = true
			}

			if (rows[c].installState === "Running" && rows[c].cancelling){
				cancellingAgents[rows[c].agentId] = true
			}
		}

		let agentsWithRow = {}
		for (let j = 0; j < rows.length; ++j){
			let rowAgentId = rows[j].agentId

			// An agent having several services of the type: the rows name the services.
			rows[j].showServiceName = serviceCounts[rowAgentId] > 1 && rows[j].serviceName !== ""
			rows[j].firstOfAgent = !agentsWithRow.hasOwnProperty(rowAgentId)
			rows[j].agentCancellable = cancellableAgents.hasOwnProperty(rowAgentId)
			rows[j].agentCancelling = cancellingAgents.hasOwnProperty(rowAgentId)

			agentsWithRow[rowAgentId] = true
		}

		let hasNewInstallations = false
		for (let k = 0; k < rows.length; ++k){
			let row = rows[k]
			if (k < installationView.installations.count){
				if (row.installState === "Succeeded" && installationView.installations.get(k).installState !== "Succeeded"){
					hasNewInstallations = true
				}

				installationView.installations.setProperty(k, "agentId", row.agentId)
				installationView.installations.setProperty(k, "agentName", row.agentName)
				installationView.installations.setProperty(k, "serviceName", row.serviceName)
				installationView.installations.setProperty(k, "showServiceName", row.showServiceName)
				installationView.installations.setProperty(k, "installState", row.installState)
				installationView.installations.setProperty(k, "stage", row.stage)
				installationView.installations.setProperty(k, "progress", row.progress)
				installationView.installations.setProperty(k, "message", row.message)
				installationView.installations.setProperty(k, "cancelling", row.cancelling)
				installationView.installations.setProperty(k, "firstOfAgent", row.firstOfAgent)
				installationView.installations.setProperty(k, "agentCancellable", row.agentCancellable)
				installationView.installations.setProperty(k, "agentCancelling", row.agentCancelling)
			}
			else{
				if (row.installState === "Succeeded"){
					hasNewInstallations = true
				}

				installationView.installations.append(row)
			}
		}

		while (installationView.installations.count > rows.length){
			installationView.installations.remove(installationView.installations.count - 1)
		}

		installationView.loaded = true

		// The terminal shows the first agent until another one is selected.
		if (installationView.selectedAgentId === "" && rows.length > 0 && installationView.terminalAvailable){
			installationView.selectAgent(rows[0].agentId, rows[0].agentName)
		}

		if (hasNewInstallations){
			installationView.versionInstalled()
		}

		// The result counts the agents: an agent is updated when all its services are; an agent is cancelled when
		// a service of it was cancelled and none has failed.
		let agentStates = {}
		let agentCount = 0
		let hasRunning = false
		for (let m = 0; m < rows.length; ++m){
			let agentId = rows[m].agentId
			if (!agentStates.hasOwnProperty(agentId)){
				agentStates[agentId] = "Succeeded"
				agentCount++
			}

			if (rows[m].installState === "Running"){
				hasRunning = true
			}
			else if (rows[m].installState === "Failed"){
				agentStates[agentId] = "Failed"
			}
			else if (rows[m].installState === "Cancelled" && agentStates[agentId] !== "Failed"){
				agentStates[agentId] = "Cancelled"
			}
		}

		if (hasRunning){
			return
		}

		let failedCount = 0
		let cancelledCount = 0
		for (let agentId in agentStates){
			if (agentStates[agentId] === "Failed"){
				failedCount++
			}
			else if (agentStates[agentId] === "Cancelled"){
				cancelledCount++
			}
		}

		installationView.finish(agentCount, failedCount, cancelledCount)
	}

	function finish(agentCount, failedCount, cancelledCount){
		installationView.resultCancelled = false

		if (agentCount > 0 && failedCount === 0 && cancelledCount === 0){
			installationView.resultText = qsTr("All agents have been updated to the version %1").arg(installationView.version)
			installationView.resultSucceeded = true
		}
		else if (agentCount > 0 && cancelledCount === agentCount){
			installationView.resultText = qsTr("The installation of the version %1 was cancelled").arg(installationView.version)
			installationView.resultSucceeded = false
			installationView.resultCancelled = true
		}
		else{
			installationView.resultText = qsTr("The version %1 is installed on %2 of %3 agents")
					.arg(installationView.version).arg(agentCount - failedCount - cancelledCount).arg(agentCount)
			installationView.resultSucceeded = false
		}

		installationView.finished = true
	}

	// The state is not known any more: the installation is not followed.
	function stopFollowing(message){
		installationView.resultText = message
		installationView.resultSucceeded = false
		installationView.resultCancelled = false
		installationView.finished = true
	}

	property ServiceVersionInstallationInput installationInput: ServiceVersionInstallationInput {}

	Timer {
		id: pollTimer

		// Short enough for the stages of an update: the stop and the start of a service take a few seconds.
		interval: 1000
		repeat: true
		running: installationView.documentId !== "" && !installationView.finished

		onTriggered: {
			installationView.requestState()
		}
	}

	GqlSdlRequestSender {
		id: stateRequestSender

		// The installation the request is sent for: an answer for another one is dropped.
		property string requestedInstallationId: ""
		// The serial of the request (stateRequestSerial)
		property int requestedSerial: 0

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "GetServiceVersionInstallation"

		sdlObjectComp: Component {
			InstallServiceVersionPayload {
				onFinished: {
					if (stateRequestSender.requestedInstallationId !== installationView.documentId){
						return
					}

					installationView.failedRequestCount = 0
					installationView.removeShownCancelMarks(stateRequestSender.requestedSerial)
					// The log first: the texts of its new entries name the version the answer has.
					if (m_version){
						installationView.version = String(m_version)
					}

					installationView.updateLog(hasLogEntries() ? m_logEntries : null)
					installationView.update(m_version ? String(m_version) : "", hasInstallations() ? m_installations : null)
				}
			}
		}

		// A failed request is repeated by the next poll, without a popup of its own.
		function onError(message, type){
			if (stateRequestSender.requestedInstallationId === installationView.documentId){
				installationView.failedRequestCount++
				if (installationView.failedRequestCount >= installationView.maxFailedRequestCount){
					installationView.stopFollowing(qsTr("The state of the installation is not known: %1").arg(message))
				}
			}

			stateRequestSender.finished(-1)
		}

		onFinished: {
			installationView.requestPending = false
		}
	}

	property CancelServiceVersionInstallationInput cancelInput: CancelServiceVersionInstallationInput {}

	// The cancellation of the installation on an agent. The server asks the agent and answers at once: the result
	// of the cancellation comes with the state of the installation (the row says "Cancelling..." until then).
	GqlSdlRequestSender {
		id: cancelRequestSender

		property bool requestPending: false
		// The installation and the agent the request is sent for
		property string requestedInstallationId: ""
		property string requestedAgentId: ""

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "CancelServiceVersionInstallation"

		sdlObjectComp: Component {
			CancelServiceVersionInstallationPayload {
				onFinished: {
					let sameInstallation = cancelRequestSender.requestedInstallationId === installationView.documentId
					installationView.endCancelRequest(sameInstallation && m_requested === true)

					if (!sameInstallation){
						return
					}

					if (m_requested !== true){
						PopupManager.addWarningMessage(qsTr("The update is not cancelled: %1")
													   .arg(m_message ? String(m_message) : qsTr("Unknown error")), true)
					}

					// The services being cancelled are shown at once.
					installationView.requestState()
				}
			}
		}

		function onError(message, type){
			let sameInstallation = cancelRequestSender.requestedInstallationId === installationView.documentId
			installationView.endCancelRequest(false)

			if (sameInstallation){
				PopupManager.addWarningMessage(qsTr("The update is not cancelled: %1").arg(message), true)
			}

			cancelRequestSender.finished(-1)
		}
	}

	Rectangle {
		anchors.fill: parent

		color: Style.baseColor

		// The upper half of the tab: the title, the result and the list of the agents, which scrolls when it
		// does not fit.
		Item {
			id: agentsPane

			objectName: "InstallationAgentsPane"

			anchors.left: parent.left
			anchors.right: parent.right
			anchors.top: parent.top

			height: Math.round(parent.height / 2)

			Column {
				id: headerColumn

				anchors.left: parent.left
				anchors.leftMargin: Style.marginXL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginXL
				anchors.top: parent.top
				anchors.topMargin: Style.marginL

				spacing: Style.spacingL

				BaseText {
					width: parent.width
					text: installationView.version !== "" ? qsTr("Installation of the version %1").arg(installationView.version) : qsTr("Installation")
					elide: Text.ElideRight
					color: Style.textColor
					font.family: Style.fontFamilyBold
					font.bold: true
					font.pixelSize: Style.fontSizeL
				}

				// The result of the ended installation.
				Rectangle {
					id: resultPanel

					objectName: "InstallationResultPanel"

					width: parent.width
					height: resultRow.height + 2 * Style.marginM
					visible: installationView.finished && installationView.resultText !== ""
					radius: Style.radiusM
					color: installationView.resultSucceeded ? Style.popupSuccessBackgroundColor : Style.popupErrorBackgroundColor

					Item {
						id: resultRow

						anchors.left: parent.left
						anchors.leftMargin: Style.marginM
						anchors.right: parent.right
						anchors.rightMargin: Style.marginM
						anchors.verticalCenter: parent.verticalCenter

						height: Math.max(Style.iconSizeS, resultLabel.height)

						Image {
							id: resultIcon

							anchors.left: parent.left
							anchors.verticalCenter: parent.verticalCenter

							width: Style.iconSizeS
							height: width
							sourceSize.width: width
							sourceSize.height: height
							fillMode: Image.PreserveAspectFit
							source: "qrc:/" + Style.getIconPath(installationView.resultSucceeded
																? "Icons/StateOk"
																: installationView.resultCancelled ? "Icons/Warning" : "Icons/Error",
																Icon.State.On, Icon.Mode.Normal)
						}

						BaseText {
							id: resultLabel

							anchors.left: resultIcon.right
							anchors.leftMargin: Style.marginS
							anchors.right: parent.right
							anchors.verticalCenter: parent.verticalCenter

							text: installationView.resultText
							wrapMode: Text.WordWrap
							color: Style.textColor
							font.family: Style.fontFamilyBold
							font.pixelSize: Style.fontSizeM
						}
					}
				}

				BaseText {
					width: parent.width
					visible: !installationView.loaded || installationView.installations.count === 0
					text: !installationView.loaded
						  ? (installationView.finished ? "" : qsTr("Loading..."))
						  : qsTr("The installation was started on no agent")
					wrapMode: Text.WordWrap
					color: Style.subtitleColor
					font.pixelSize: Style.fontSizeM
				}
			}

			Flickable {
				id: bodyFlickable

				anchors.left: parent.left
				anchors.leftMargin: Style.marginXL
				anchors.right: parent.right
				anchors.rightMargin: bodyScrollbar.visible ? bodyScrollbar.width + Style.marginS : Style.marginXL
				anchors.top: headerColumn.bottom
				anchors.topMargin: Style.spacingS
				anchors.bottom: parent.bottom

				clip: true
				contentWidth: width
				contentHeight: agentsColumn.height + Style.marginS
				boundsBehavior: Flickable.StopAtBounds

				Column {
					id: agentsColumn

					width: bodyFlickable.width

					Repeater {
						model: installationView.installations

						delegate: Item {
							id: agentRow

							objectName: "InstallationAgentRow"

							readonly property string installState: model.installState
							readonly property string stage: model.stage
							readonly property int progress: model.progress
							// The cancellation of the installation on the agent was sent, the server has not answered yet
							readonly property bool cancelRequested: installationView.cancelRequestedAgents.hasOwnProperty(model.agentId)
							// The first row of the agent has the button "Cancel" of the agent
							readonly property bool showCancelButton: model.firstOfAgent && model.agentCancellable
																	 && !model.agentCancelling && !agentRow.cancelRequested
							// The terminal of the lower half shows this agent
							readonly property bool isSelected: installationView.terminalAvailable
															   && model.agentId === installationView.selectedAgentId

							width: agentsColumn.width
							height: agentRowContent.height + 2 * Style.marginM

							Rectangle {
								anchors.fill: parent

								color: agentRow.isSelected
									   ? Style.selectedColor
									   : agentRowMouseArea.containsMouse ? Style.alternateBaseColor : "transparent"
							}

							// A click selects the agent: its terminal is shown in the lower half.
							MouseArea {
								id: agentRowMouseArea

								anchors.fill: parent

								enabled: installationView.terminalAvailable
								hoverEnabled: true
								cursorShape: Qt.PointingHandCursor

								onClicked: {
									installationView.selectAgent(model.agentId, model.agentName)
								}
							}

							Item {
								id: agentRowContent

								anchors.left: parent.left
								anchors.leftMargin: Style.marginS
								anchors.right: parent.right
								anchors.rightMargin: Style.marginS
								anchors.verticalCenter: parent.verticalCenter

								height: Math.max(agentNameColumn.height, stagesColumn.height, Style.iconSizeS,
												 cancelButton.visible ? cancelButton.height : 0)

								Column {
									id: agentNameColumn

									anchors.left: parent.left
									anchors.top: parent.top

									width: Math.min(Style.sizeHintXXS, agentRowContent.width / 3)
									spacing: Style.marginXS

									BaseText {
										width: parent.width
										text: model.agentName
										elide: Text.ElideRight
										color: Style.textColor
										font.family: Style.fontFamilyBold
										font.pixelSize: Style.fontSizeM
									}

									BaseText {
										width: parent.width
										visible: model.showServiceName
										text: model.serviceName
										elide: Text.ElideRight
										color: Style.subtitleColor
										font.pixelSize: Style.fontSizeS
									}
								}

								Column {
									id: stagesColumn

									anchors.left: agentNameColumn.right
									anchors.leftMargin: Style.marginL
									anchors.right: cancelButton.visible ? cancelButton.left : finalStateArea.left
									anchors.rightMargin: Style.marginL
									anchors.top: parent.top

									spacing: Style.marginXS

									// The stages in their order, wrapped in a narrow tab.
									Flow {
										width: parent.width
										spacing: Style.marginS

										Repeater {
											model: installationView.stageIds.length

											delegate: Item {
												id: stageItem

												objectName: "InstallationStage"

												readonly property string stageState: installationView.getStageState(agentRow.installState, agentRow.stage, index)

												width: stageConnector.width + stageIndicator.width + Style.marginXS + stageLabel.width
												height: Math.max(Style.iconSizeS, stageLabel.height)

												// A line from the previous stage
												Rectangle {
													id: stageConnector

													anchors.left: parent.left
													anchors.verticalCenter: parent.verticalCenter

													width: index > 0 ? Style.marginL : 0
													height: 1
													visible: index > 0
													color: stageItem.stageState === "pending" ? Style.borderColor : Style.subtitleColor
												}

												Item {
													id: stageIndicator

													anchors.left: stageConnector.right
													anchors.leftMargin: index > 0 ? Style.marginS : 0
													anchors.verticalCenter: parent.verticalCenter

													width: Style.iconSizeS
													height: Style.iconSizeS

													Image {
														anchors.fill: parent
														sourceSize.width: width
														sourceSize.height: height
														fillMode: Image.PreserveAspectFit
														visible: stageItem.stageState === "done" || stageItem.stageState === "failed"
																 || stageItem.stageState === "cancelled"
														source: stageItem.stageState === "done"
																? "qrc:/" + Style.getIconPath("Icons/StateOk", Icon.State.On, Icon.Mode.Normal)
																: stageItem.stageState === "failed"
																? "qrc:/" + Style.getIconPath("Icons/Error", Icon.State.On, Icon.Mode.Normal)
																: stageItem.stageState === "cancelled"
																? "qrc:/" + Style.getIconPath("Icons/Warning", Icon.State.On, Icon.Mode.Normal)
																: ""
													}

													Loading {
														anchors.fill: parent
														indicatorSize: Style.iconSizeS
														background.color: "transparent"
														visible: stageItem.stageState === "current"
													}

													Rectangle {
														anchors.centerIn: parent

														width: Style.iconSizeS - 4
														height: width
														radius: width / 2
														visible: stageItem.stageState === "pending"
														color: "transparent"
														border.width: 1
														border.color: Style.inactiveTextColor
													}
												}

												BaseText {
													id: stageLabel

													anchors.left: stageIndicator.right
													anchors.leftMargin: Style.marginXS
													anchors.verticalCenter: parent.verticalCenter

													text: installationView.getStageLabel(index, stageItem.stageState, agentRow.progress)
													color: stageItem.stageState === "pending"
														   ? Style.inactiveTextColor
														   : stageItem.stageState === "failed" ? Style.errorTextColor : Style.textColor
													font.family: stageItem.stageState === "current" ? Style.fontFamilyBold : Style.fontFamily
													font.pixelSize: Style.fontSizeM
												}
											}
										}
									}

									// The agent has not reported a stage yet (it updates another service first).
									BaseText {
										width: parent.width
										visible: agentRow.installState === "Running" && agentRow.stage === "" && !model.cancelling
										text: qsTr("Waiting for the agent")
										wrapMode: Text.WordWrap
										color: Style.subtitleColor
										font.pixelSize: Style.fontSizeS
									}

									// The cancellation was requested: the agent has not cancelled the update yet.
									BaseText {
										width: parent.width
										visible: agentRow.installState === "Running"
												 && (model.cancelling
													 || (agentRow.cancelRequested && installationView.cancellableStageIds.indexOf(agentRow.stage) >= 0))
										text: qsTr("Cancelling...")
										wrapMode: Text.WordWrap
										color: Style.subtitleColor
										font.family: Style.fontFamilyBold
										font.pixelSize: Style.fontSizeS
									}

									// The reason of a failure, or of the end of a cancelled installation.
									BaseText {
										width: parent.width
										visible: (agentRow.installState === "Failed" || agentRow.installState === "Cancelled") && model.message !== ""
										text: model.message
										wrapMode: Text.WordWrap
										maximumLineCount: 5
										elide: Text.ElideRight
										color: agentRow.installState === "Failed" ? Style.errorTextColor : Style.subtitleColor
										font.pixelSize: Style.fontSizeS
									}
								}

								// Cancels the installation on all the services of the agent (the first row of the
								// agent only), while it can be cancelled.
								Button {
									id: cancelButton

									objectName: "InstallationCancelButton"

									anchors.right: finalStateArea.left
									anchors.rightMargin: Style.marginM
									anchors.top: parent.top

									visible: agentRow.showCancelButton
									enabled: !cancelRequestSender.requestPending
									text: qsTr("Cancel")
									tooltipText: qsTr("Cancel the update of the services of the agent")

									onClicked: {
										installationView.cancelAgentInstallation(model.agentId, model.agentName)
									}
								}

								// The result of the installation on the agent.
								Image {
									id: finalStateArea

									anchors.right: parent.right
									anchors.top: parent.top

									width: Style.iconSizeS
									height: Style.iconSizeS
									sourceSize.width: width
									sourceSize.height: height
									fillMode: Image.PreserveAspectFit
									visible: agentRow.installState !== "Running"
									source: agentRow.installState === "Succeeded"
											? "qrc:/" + Style.getIconPath("Icons/StateOk", Icon.State.On, Icon.Mode.Normal)
											: agentRow.installState === "Failed"
											? "qrc:/" + Style.getIconPath("Icons/Error", Icon.State.On, Icon.Mode.Normal)
											: agentRow.installState === "Cancelled"
											? "qrc:/" + Style.getIconPath("Icons/Warning", Icon.State.On, Icon.Mode.Normal)
											: ""
								}
							}

							Rectangle {
								anchors.left: parent.left
								anchors.right: parent.right
								anchors.bottom: parent.bottom

								height: 1
								color: Style.borderColor
							}
						}
					}
				}
			}

			CustomScrollbar {
				id: bodyScrollbar

				anchors.right: parent.right
				anchors.rightMargin: Style.marginS
				anchors.top: bodyFlickable.top
				anchors.bottom: bodyFlickable.bottom

				secondSize: Style.marginS
				targetItem: bodyFlickable
				alwaysVisible: false
			}
		}

		// The tabs of the lower half: "Log" and "Terminal" (with the right of the remote terminal only). They look as
		// the tabs of the documents at the top of the page (TabView of MultiDocWorkspaceView): the strip of the whole
		// width with the background, the height, the spacing and the decorator of the style.
		TabPanel {
			id: lowerTabsBar

			objectName: "InstallationLowerTabs"

			anchors.left: parent.left
			anchors.right: parent.right
			anchors.top: agentsPane.bottom

			// Not the panel's own width, which follows its implicit width (as TabView sets it).
			maxWidth: parent.width
			clip: true
			isCloseEnable: false
			model: installationView.lowerViewsModel

			onTabClicked: {
				installationView.selectLowerView(index)
			}

			onLeftClicked: {
				if (lowerTabsBar.selectedIndex > 0){
					installationView.selectLowerView(lowerTabsBar.selectedIndex - 1)
				}
			}

			onRightClicked: {
				if (lowerTabsBar.selectedIndex < installationView.lowerViewsModel.count - 1){
					installationView.selectLowerView(lowerTabsBar.selectedIndex + 1)
				}
			}
		}

		// The log of the installation on all its services, the newest entry at the bottom. It follows the new
		// entries while it is scrolled to the end.
		Item {
			id: logPane

			objectName: "InstallationLogPane"

			anchors.left: parent.left
			anchors.right: parent.right
			anchors.top: lowerTabsBar.bottom
			anchors.bottom: parent.bottom

			visible: installationView.lowerViewId === "Log"

			// The width of the column of the time
			BaseText {
				id: logTimeSample

				visible: false
				text: "00:00:00"
				font.family: Style.fontFamily
				font.pixelSize: Style.fontSizeM
			}

			ListView {
				id: logList

				// The view is at the end: the new entries are scrolled into view
				property bool followsEnd: true

				anchors.left: parent.left
				anchors.leftMargin: Style.marginXL
				anchors.right: parent.right
				anchors.rightMargin: logScrollbar.visible ? logScrollbar.width + Style.marginS : Style.marginXL
				anchors.top: parent.top
				anchors.topMargin: Style.marginS
				anchors.bottom: parent.bottom
				anchors.bottomMargin: Style.marginS

				clip: true
				boundsBehavior: Flickable.StopAtBounds
				model: installationView.logEntries

				// Scrolled by the user: the view follows the new entries again once it is back at the end.
				onContentYChanged: {
					if (logList.moving){
						logList.followsEnd = logList.atYEnd
					}
				}

				onMovementEnded: {
					logList.followsEnd = logList.atYEnd
				}

				onCountChanged: {
					if (logList.count === 0){
						logList.followsEnd = true
					}
					else if (logList.followsEnd){
						logList.positionViewAtEnd()
					}
				}

				delegate: Item {
					id: logRow

					objectName: "InstallationLogEntry"

					readonly property bool isError: model.eventType === "Failed" || model.eventType === "CancelRefused"

					width: logList.width
					height: Math.max(logRowText.height, Style.iconSizeS) + Style.marginXS * 2

					BaseText {
						id: logRowTime

						anchors.left: parent.left
						anchors.top: parent.top
						anchors.topMargin: Style.marginXS

						width: logTimeSample.width
						text: model.time
						color: Style.subtitleColor
						font.family: Style.fontFamily
						font.pixelSize: Style.fontSizeM
					}

					Image {
						id: logRowIcon

						anchors.left: logRowTime.right
						anchors.leftMargin: Style.marginS
						anchors.top: parent.top
						anchors.topMargin: Style.marginXS

						width: Style.iconSizeS
						height: Style.iconSizeS
						sourceSize.width: width
						sourceSize.height: height
						fillMode: Image.PreserveAspectFit
						source: logRow.isError
								? "qrc:/" + Style.getIconPath("Icons/Error", Icon.State.On, Icon.Mode.Normal)
								: model.eventType === "Succeeded"
								? "qrc:/" + Style.getIconPath("Icons/StateOk", Icon.State.On, Icon.Mode.Normal)
								: model.eventType === "Cancelled"
								? "qrc:/" + Style.getIconPath("Icons/Warning", Icon.State.On, Icon.Mode.Normal)
								: ""
					}

					BaseText {
						id: logRowSource

						anchors.left: logRowIcon.right
						anchors.leftMargin: Style.marginS
						anchors.top: parent.top
						anchors.topMargin: Style.marginXS

						width: Math.min(Style.sizeHintXXS, logRow.width / 4)
						text: model.source
						elide: Text.ElideRight
						color: Style.subtitleColor
						font.family: Style.fontFamily
						font.pixelSize: Style.fontSizeM
					}

					BaseText {
						id: logRowText

						anchors.left: logRowSource.right
						anchors.leftMargin: Style.marginM
						anchors.right: parent.right
						anchors.top: parent.top
						anchors.topMargin: Style.marginXS

						text: model.text
						wrapMode: Text.WordWrap
						color: logRow.isError ? Style.errorTextColor : Style.textColor
						font.family: model.eventType === "Started" || model.eventType === "Stage" || model.eventType === "CancelRequested"
									 ? Style.fontFamily : Style.fontFamilyBold
						font.pixelSize: Style.fontSizeM
					}
				}
			}

			CustomScrollbar {
				id: logScrollbar

				anchors.right: parent.right
				anchors.rightMargin: Style.marginS
				anchors.top: logList.top
				anchors.bottom: logList.bottom

				secondSize: Style.marginS
				targetItem: logList
				alwaysVisible: false
			}

			BaseText {
				anchors.centerIn: parent

				visible: installationView.logEntries.count === 0
				text: installationView.loaded || installationView.finished ? qsTr("No events yet") : qsTr("Loading...")
				color: Style.inactiveTextColor
				font.pixelSize: Style.fontSizeM
			}
		}

		// The terminal of the agent selected in the list (as "Terminal" of the agent editor, TerminalView).
		// Every agent selected so far keeps its own terminal, so its sessions stay open while another agent is
		// selected or the log is shown.
		Item {
			id: terminalPane

			objectName: "InstallationTerminalPane"

			anchors.left: parent.left
			anchors.right: parent.right
			anchors.top: lowerTabsBar.bottom
			anchors.bottom: parent.bottom

			visible: installationView.terminalAvailable && installationView.lowerViewId === "Terminal"

			BaseText {
				id: terminalTitle

				anchors.left: parent.left
				anchors.leftMargin: Style.marginXL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginXL
				anchors.top: parent.top

				height: Style.controlHeightM

				text: installationView.selectedAgentId !== ""
					  ? qsTr("Terminal: %1").arg(installationView.selectedAgentName)
					  : qsTr("Terminal")
				verticalAlignment: Text.AlignVCenter
				elide: Text.ElideRight
				color: Style.textColor
				font.family: Style.fontFamilyBold
				font.pixelSize: Style.fontSizeM
			}

			Item {
				id: terminalsContainer

				anchors.left: parent.left
				anchors.right: parent.right
				anchors.top: terminalTitle.bottom
				anchors.bottom: parent.bottom

				Repeater {
					model: installationView.terminalAgents

					delegate: TerminalView {
						anchors.fill: parent

						agentId: model.agentId
						visible: model.agentId === installationView.selectedAgentId
					}
				}

				BaseText {
					anchors.centerIn: parent

					visible: installationView.selectedAgentId === ""
					text: qsTr("Select an agent to open its terminal")
					color: Style.inactiveTextColor
					font.pixelSize: Style.fontSizeM
				}
			}
		}
	}
}
