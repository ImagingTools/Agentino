import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtgui 1.0
import imtguigql 1.0
import imtcolgui 1.0
import imtbaseImtCollectionSdl 1.0
import agentinoUpdatesSdl 1.0
import imtdocgui 1.0
import "ServiceVersionInfo.js" as VersionInfo

// Versions page of a service type, opened in its own tab by a double click on the "Update" page
// (document type "ServiceVersions" of the "Update" document service, see UpdatePage.qml).
// The table lists the versions uploaded to the server (collection "ServiceVersions",
// CServiceVersionCollectionControllerComp); the panel on the right (ServiceVersionInfoPanel) lists the
// agents the selected version is installed on and, below them, the information of the version read from
// the file version.info of its archive (GetServiceVersionManifest, the archive is not unpacked).
// Versions differ by the operating system family selected on the "Update" page: the page lists the
// versions of that family only (all of them for "Unknown", with "Add" unavailable).
// "Set service folder" chooses the folder on the server the versions of the service for the family are
// chosen in; the server keeps it (GetServiceVersionFolder / SetServiceVersionFolder).
// "Add" chooses the folder of a version inside it (FileSystemBrowserDialog, the file system of the
// server - no agent header), so it is unavailable until the folder is set: the name of the folder is
// the version; the operating system family, the path and the upload date are stored with it
// (AddServiceVersion).
// "Install" chooses the agents to install the selected version on (InstallServiceVersionDialog); the
// server sends the URLs of the archives (*.zip) of the folder of the version to them
// (InstallServiceVersion) and each agent updates its services of the type of the version: it downloads
// the archives over HTTP into the folder of the executable of the service, stops the service, unpacks
// the archives, starts the service, removes the archives and reports the stages and the result to the
// server. The tab of the installation (ServiceVersionInstallationView), opened and shown at once, follows
// it on the agents stage by stage until it has ended on all of them (GetServiceVersionInstallation).
// "Installation history" under the table (ServiceVersionInstallationHistory) lists the installations of the versions
// of the service type the server keeps, those started by "Install" and by the automatic update of the service; a double
// click opens the tab of an installation.
// "Approve" (also in the context menu of a row) approves the selected version (the column "Approved") after
// a confirmation, or rejects an approved one: the automatic update of the service installs approved versions
// only (SetServiceVersionApproved, kept in the data of the version).
ViewBase {
	id: serviceVersionsView

	// "<operating system family>/<service type ID>" - the ID of the document, set by
	// DocumentService.setupDocumentView (see UpdatePage.openServiceVersions). The family is empty for all of them.
	property string documentId: ""

	// Parts of the document ID; an ID without the separator is a service type ID alone.
	readonly property string operatingSystem: serviceVersionsView.getOperatingSystemOf(documentId)
	readonly property string serviceTypeId: serviceVersionsView.getServiceTypeIdOf(documentId)

	// Folder on the server the versions of the service for the operating system family are chosen in
	// ("Set service folder", kept by the server); forward slashes. Empty while it is not set.
	property string serviceFolder: ""

	// Whether the folder can be read where the versions are chosen now: in the version repository if it is set in
	// the settings, otherwise on the disk of the server. A folder chosen before the repository was set (or changed)
	// cannot be read: the dialogs do not start in it, it has to be set again.
	property bool serviceFolderAvailable: false
	// Why the folder cannot be read (from the server); empty if it is available or not set.
	property string serviceFolderError: ""

	function updateGui(){
		versionsCollectionView.doUpdateGui()
	}

	function getOperatingSystemOf(docId){
		let separatorIndex = docId.indexOf("/")

		return separatorIndex >= 0 ? docId.substring(0, separatorIndex) : ""
	}

	function getServiceTypeIdOf(docId){
		let separatorIndex = docId.indexOf("/")

		return separatorIndex >= 0 ? docId.substring(separatorIndex + 1) : docId
	}

	onDocumentIdChanged: {
		versionsCollectionView.doUpdateGui()
		serviceVersionsView.loadServiceFolder()

		// From the document ID itself: see loadServiceFolder.
		installationHistory.load(serviceVersionsView.getServiceTypeIdOf(serviceVersionsView.documentId),
								 serviceVersionsView.getOperatingSystemOf(serviceVersionsView.documentId))
	}

	// The folder belongs to one operating system family: none for "Unknown".
	// The family and the service type are taken from the document ID itself: in onDocumentIdChanged the
	// properties operatingSystem and serviceTypeId still hold the values of the previous ID (on the opening
	// of the tab - empty ones, so the folder was never requested and "Set service folder" seemed not kept).
	function loadServiceFolder(){
		serviceVersionsView.setServiceFolderState("", false, "")

		let docId = serviceVersionsView.documentId
		let operatingSystem = serviceVersionsView.getOperatingSystemOf(docId)
		let serviceTypeId = serviceVersionsView.getServiceTypeIdOf(docId)
		getServiceFolderRequestSender.requestedDocumentId = docId
		if (operatingSystem === "" || serviceTypeId === ""){
			return
		}

		getServiceFolderRequestSender.inputParams = Gql.GqlObject("input")
		getServiceFolderRequestSender.addInputParam("serviceTypeId", serviceTypeId)
		getServiceFolderRequestSender.addInputParam("operatingSystem", operatingSystem)
		getServiceFolderRequestSender.send()
	}

	// The state of the folder from a response of the server (GetServiceVersionFolder, SetServiceVersionFolder).
	function setServiceFolderState(path, available, error){
		serviceVersionsView.serviceFolder = serviceVersionsView.normalizeFolderPath(path)
		serviceVersionsView.serviceFolderAvailable = serviceVersionsView.serviceFolder !== "" && available === true
		serviceVersionsView.serviceFolderError = serviceVersionsView.serviceFolderAvailable ? "" : (error ? String(error) : "")
	}

	function openSetServiceFolderDialog(){
		// The current folder (if any) is shown selected inside its parent; otherwise the dialog starts
		// at the root of the file system the versions are chosen in. A folder that cannot be read there (e.g. one
		// on the disk of the server after the version repository was set) is not started in: the dialog would
		// only show the error of the path, and the root could not be reached from it.
		let startPath = serviceVersionsView.serviceFolderAvailable ? serviceVersionsView.serviceFolder : ""

		ModalDialogManager.openDialog(serviceFolderDialogComp, {
			"startPath": startPath,
			"pathKind": Enums.pathKindDir,
			"showOnlyFolders": true,
			"titleText": qsTr("Select the folder of the service versions")
		})
	}

	function setServiceFolder(path){
		let folderPath = serviceVersionsView.normalizeFolderPath(path)
		if (folderPath === "" || serviceVersionsView.operatingSystem === ""){
			return
		}

		setServiceFolderRequestSender.inputParams = Gql.GqlObject("input")
		setServiceFolderRequestSender.addInputParam("serviceTypeId", serviceVersionsView.serviceTypeId)
		setServiceFolderRequestSender.addInputParam("operatingSystem", serviceVersionsView.operatingSystem)
		setServiceFolderRequestSender.addInputParam("path", folderPath)
		setServiceFolderRequestSender.send()
	}

	// A row selected by a click: the panel on the right shows the agents the version is installed on (the meta
	// info of the version) and the information of the version from the file version.info of its archive.
	function updateMetaInfo(){
		let ids = versionsCollectionView.getSelectedIds()

		if (ids.length !== 1){
			versionInfoPanel.contentVisible = false
			versionInfoPanel.versionId = ""
			manifestRequestSender.requestedVersionId = ""
			versionInfoPanel.manifest = null
			versionInfoPanel.manifestLoading = false

			return
		}

		serviceVersionsView.loadVersionInfo(String(ids[0]))
	}

	// Request the data of the version for the panel: the agents and the information of the version.
	function loadVersionInfo(versionId){
		versionInfoPanel.contentVisible = true
		versionInfoPanel.versionId = versionId

		if (versionsCollectionView.dataController){
			versionInfoPanel.agentsLoading = true
			versionsCollectionView.dataController.getObjectMetaInfo(versionId)
		}

		serviceVersionsView.loadVersionManifest(versionId)
	}

	// A double click on a row opens the tab of the version (ServiceVersionInfoView, document type
	// "ServiceVersionInfo" of the "Update" document service registered by UpdatePage; the document ID is the ID
	// of the version), named "<service type> <version>". The tab of a version already open is shown again.
	function openVersionInfoTab(versionId, index){
		let documentManager = MainDocumentService.getDocumentService("Update")
		if (versionId === "" || !documentManager){
			return
		}

		let versionName = ""
		let elements = versionsCollectionView.table.elements
		if (elements && index >= 0 && elements.containsKey("version", index)){
			versionName = String(elements.getData("version", index))
		}

		let name = versionName !== "" ? versionName : versionId
		if (serviceVersionsView.serviceTypeId !== ""){
			name = serviceVersionsView.serviceTypeId + " " + name
		}

		documentManager.openDocument(versionId, "ServiceVersionInfo", name)
	}

	// The names of the agents from the meta info of the version.
	function setAgentsFromMetaInfo(metaInfoData){
		versionInfoPanel.agentNames = VersionInfo.getAgentNames(metaInfoData)
		versionInfoPanel.agentsLoading = false
	}

	property ServiceVersionManifestInput manifestInput: ServiceVersionManifestInput {}

	function loadVersionManifest(versionId){
		versionInfoPanel.manifest = null
		versionInfoPanel.manifestError = ""
		versionInfoPanel.manifestLoading = true

		manifestRequestSender.requestedVersionId = versionId
		serviceVersionsView.manifestInput.m_versionId = versionId
		manifestRequestSender.send(serviceVersionsView.manifestInput)
	}

	// Versions of the selected rows, e.g. ["1.0.0.513"]
	function getSelectedVersionNames(){
		let result = []
		let elements = versionsCollectionView.table.elements
		let indexes = versionsCollectionView.table.getSelectedIndexes()
		for (let i = 0; i < indexes.length; ++i){
			if (elements && elements.containsKey("version", indexes[i])){
				result.push(String(elements.getData("version", indexes[i])))
			}
		}

		return result
	}

	// "Approve": the selected version is approved or, if it is approved already, rejected after a confirmation.
	function openApproveDialog(versionIds){
		if (!versionIds || versionIds.length !== 1){
			return
		}

		let elements = versionsCollectionView.table.elements
		let indexes = versionsCollectionView.table.getSelectedIndexes()
		let approved = false
		let versionName = ""
		if (elements && indexes.length === 1){
			if (elements.containsKey("approved", indexes[0])){
				let value = elements.getData("approved", indexes[0])
				approved = value === true || value === "true"
			}

			if (elements.containsKey("version", indexes[0])){
				versionName = String(elements.getData("version", indexes[0]))
			}
		}

		ModalDialogManager.openDialog(approveDialogComp, {
			"versionId": String(versionIds[0]),
			"versionName": versionName,
			"approved": approved
		})
	}

	function setVersionApproved(versionId, approved){
		if (versionId === ""){
			return
		}

		approveVersionInput.m_versionId = versionId
		approveVersionInput.m_approved = approved
		approveVersionRequestSender.send(approveVersionInput)
	}

	property ServiceVersionApprovalInput approveVersionInput: ServiceVersionApprovalInput {}

	Component {
		id: approveDialogComp

		MessageDialog {
			property string versionId: ""
			property string versionName: ""
			// The current state of the version: an approved one is rejected.
			property bool approved: false

			width: Style.sizeHintM
			title: approved ? qsTr("Rejecting the version %1").arg(versionName) : qsTr("Approving the version %1").arg(versionName)
			message: approved ? qsTr("Do you want to reject this version?") : qsTr("Do you want to approve this version?")

			onFinished: {
				if (buttonId == Enums.yes && versionId !== ""){
					serviceVersionsView.setVersionApproved(versionId, !approved)
				}
			}
		}
	}

	GqlSdlRequestSender {
		id: approveVersionRequestSender

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "SetServiceVersionApproved"

		sdlObjectComp: Component {
			ServiceVersionApproval {
				onFinished: {
					let version = m_version ? String(m_version) : String(m_versionId)
					PopupManager.addSuccessMessage(m_approved === true ? qsTr("The version %1 is approved").arg(version)
																	   : qsTr("The version %1 is rejected").arg(version), true)

					// The collection of the versions sends no change notifications.
					versionsCollectionView.doUpdateGui()
				}
			}
		}
	}

	// Path with forward slashes and without a trailing one, e.g. "/Releases/Windows/Puma/1.0.0.513" in the version
	// repository or "C:/Versions/Puma/1.0.0.513" on the disk of the server; a drive root keeps it ("C:/").
	function normalizeFolderPath(path){
		let result = path ? String(path).replace(/\\/g, "/") : ""
		while (result.length > 1 && result.charAt(result.length - 1) === "/" && !/^[A-Za-z]:\/$/.test(result)){
			result = result.substring(0, result.length - 1)
		}

		return result
	}

	// The name of the folder is the version: "/Releases/Windows/Puma/1.0.0.513" -> "1.0.0.513". Empty for a drive root.
	function getVersionFromPath(path){
		let folderPath = serviceVersionsView.normalizeFolderPath(path)
		let index = folderPath.lastIndexOf("/")
		let name = index >= 0 ? folderPath.substring(index + 1) : folderPath

		return /^[A-Za-z]:$/.test(name) ? "" : name
	}

	// "Add": the folders of the folder of the versions not added as versions of the service for the family yet
	// are asked for first (GetServiceVersionFolder, notAddedVersions), the dialog highlights them as new each
	// time it is opened; its check box lists only them.
	function openAddVersionDialog(){
		// "Add" is disabled until the folder of the service versions is set.
		if (serviceVersionsView.serviceFolder === "" || notAddedVersionsRequestSender.pending){
			return
		}

		notAddedVersionsRequestSender.pending = true
		notAddedVersionsRequestSender.requestedDocumentId = serviceVersionsView.documentId
		notAddedVersionsRequestSender.inputParams = Gql.GqlObject("input")
		notAddedVersionsRequestSender.addInputParam("serviceTypeId", serviceVersionsView.serviceTypeId)
		notAddedVersionsRequestSender.addInputParam("operatingSystem", serviceVersionsView.operatingSystem)
		notAddedVersionsRequestSender.send()
	}

	// \param newVersions	names of the folders not added as versions yet: highlighted as new.
	function showAddVersionDialog(newVersions){
		notAddedVersionsRequestSender.pending = false

		if (serviceVersionsView.serviceFolder === ""){
			return
		}

		// The dialog cannot be opened in a folder that cannot be read (e.g. one on the disk of the server after
		// the version repository was set): the versions in it could not be added either.
		if (!serviceVersionsView.serviceFolderAvailable){
			let message = qsTr("The folder of the service versions \"%1\" cannot be read. Set the folder of the service versions again.").arg(serviceVersionsView.serviceFolder)
			if (serviceVersionsView.serviceFolderError !== ""){
				message += "\n" + serviceVersionsView.serviceFolderError
			}

			PopupManager.addWarningMessage(message, true)

			return
		}

		let serviceFolder = serviceVersionsView.normalizeFolderPath(serviceVersionsView.serviceFolder)
		let highlightedPaths = []
		for (let i = 0; i < newVersions.length; ++i){
			highlightedPaths.push(serviceFolder + "/" + newVersions[i])
		}

		// The trailing slash opens the dialog inside the folder: it browses the parent of the start path
		// (the folder itself here) and pre-selects the start path (the folder, the selection of a plain
		// navigation in a folder choice anyway).
		ModalDialogManager.openDialog(versionFolderDialogComp, {
			"startPath": serviceFolder + "/",
			"pathKind": Enums.pathKindDir,
			// The versions are chosen inside the versions folder, among folders only.
			"restrictToStartFolder": true,
			"showOnlyFolders": true,
			"titleText": qsTr("Select the folder of a service version"),
			"highlightedPaths": highlightedPaths,
			"highlightText": qsTr("New"),
			"showOnlyHighlightedVisible": true,
			"showOnlyHighlightedText": qsTr("Show only new versions"),
			"showOnlyHighlightedEmptyText": qsTr("No new versions"),
			// The size of a version folder: the total of its files
			"showFolderSizes": true
		})
	}

	function addVersion(path){
		// A version belongs to one operating system family (the "Add" command is disabled without it).
		if (serviceVersionsView.operatingSystem === ""){
			return
		}

		let folderPath = serviceVersionsView.normalizeFolderPath(path)
		let version = serviceVersionsView.getVersionFromPath(folderPath)
		if (version === ""){
			PopupManager.addWarningMessage(qsTr("The folder of a service version must be selected"), true)
			return
		}

		let inputParams = Gql.GqlObject("input")
		inputParams.InsertField("name", version)

		let itemParams = Gql.GqlObject("item")
		itemParams.InsertField("serviceTypeId", serviceVersionsView.serviceTypeId)
		itemParams.InsertField("operatingSystem", serviceVersionsView.operatingSystem)
		itemParams.InsertField("version", version)
		itemParams.InsertField("path", folderPath)
		inputParams.InsertFieldObject(itemParams)

		addVersionRequestSender.inputParams = inputParams
		addVersionRequestSender.send()
	}

	// The folder of a version on the server.
	Component {
		id: versionFolderDialogComp

		FileSystemBrowserDialog {
			onPathSelected: {
				serviceVersionsView.addVersion(selectedPath)
			}
		}
	}

	// The folder of the service versions on the server.
	Component {
		id: serviceFolderDialogComp

		FileSystemBrowserDialog {
			onPathSelected: {
				serviceVersionsView.setServiceFolder(selectedPath)
			}
		}
	}

	GqlSdlRequestSender {
		id: getServiceFolderRequestSender

		// The document ID the request is sent for: a response for another one is dropped.
		property string requestedDocumentId: ""

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "GetServiceVersionFolder"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("path")
			payloadFields.InsertField("available")
			payloadFields.InsertField("error")

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceVersionFolder {
				onFinished: {
					if (getServiceFolderRequestSender.requestedDocumentId === serviceVersionsView.documentId){
						serviceVersionsView.setServiceFolderState(m_path ? String(m_path) : "", m_available === true, m_error)
					}
				}
			}
		}
	}

	GqlSdlRequestSender {
		id: setServiceFolderRequestSender

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "SetServiceVersionFolder"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("path")
			payloadFields.InsertField("available")
			payloadFields.InsertField("error")

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceVersionFolder {
				onFinished: {
					serviceVersionsView.setServiceFolderState(m_path ? String(m_path) : "", m_available === true, m_error)
				}
			}
		}
	}

	// The folders of the folder of the versions not added as versions of the service for the family yet.
	GqlSdlRequestSender {
		id: notAddedVersionsRequestSender

		// A request is in flight: "Add" does not send another one.
		property bool pending: false
		// The document ID the request is sent for: a response for another one opens no dialog.
		property string requestedDocumentId: ""

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "GetServiceVersionFolder"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("path")
			payloadFields.InsertField("notAddedVersions")
			payloadFields.InsertField("available")
			payloadFields.InsertField("error")

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceVersionFolder {
				onFinished: {
					// The folder could become unreadable (or readable) since it was loaded: e.g. the version
					// repository was set or changed in the settings meanwhile.
					if (notAddedVersionsRequestSender.requestedDocumentId !== serviceVersionsView.documentId){
						notAddedVersionsRequestSender.pending = false

						return
					}

					serviceVersionsView.setServiceFolderState(m_path ? String(m_path) : "", m_available === true, m_error)

					let newVersions = []
					if (m_notAddedVersions){
						let count = m_notAddedVersions.length !== undefined ? m_notAddedVersions.length : 0
						for (let i = 0; i < count; ++i){
							if (m_notAddedVersions[i] !== undefined && m_notAddedVersions[i] !== null){
								newVersions.push("" + m_notAddedVersions[i])
							}
						}
					}

					serviceVersionsView.showAddVersionDialog(newVersions)
				}
			}
		}

		// status -1 = error: the dialog is opened without the highlighting.
		onFinished: {
			if (status < 0){
				serviceVersionsView.showAddVersionDialog([])
			}
		}
	}

	GqlSdlRequestSender {
		id: addVersionRequestSender

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "AddServiceVersion"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("id")

			return payloadFields
		}

		sdlObjectComp: Component {
			AddedNotificationPayload {
				onFinished: {
					versionsCollectionView.doUpdateGui()
					serviceVersionsView.notifyVersionsChanged()
				}
			}
		}
	}

	// Install the version on the agents chosen in the dialog: the server asks every agent to update its
	// services of the type of the version. A single version is installed at once ("Install" needs one).
	function installVersion(versionIds, agentIds){
		if (!versionIds || versionIds.length !== 1 || !agentIds || agentIds.length === 0){
			return
		}

		installVersionInput.m_versionId = String(versionIds[0])
		installVersionInput.m_agentIds = agentIds
		installVersionRequestSender.send(installVersionInput)
	}

	// Why the installation was not started on some agents (popups); the agents it was started on are followed
	// in the tab of the installation until the installation has ended on all of them (openInstallationTab).
	// An agent has installed a version: the column "Number of installations" of the table and the agents of the
	// panel are requested again (the collection of the versions sends no change notifications). The server
	// takes the new version of the service from the agent a moment after the agent has reported it (a deferred
	// GetService of CServiceControllerProxyComp), so they are requested once more a little later.
	function refreshInstallations(){
		serviceVersionsView.reloadInstallations()
		installationsRefreshTimer.restart()
	}

	function reloadInstallations(){
		versionsCollectionView.doUpdateGui()

		// The agents of the shown version, without the loading state: the list stays while it is requested.
		if (versionInfoPanel.contentVisible && versionInfoPanel.versionId !== "" && versionsCollectionView.dataController){
			versionsCollectionView.dataController.getObjectMetaInfo(versionInfoPanel.versionId)
		}
	}

	Timer {
		id: installationsRefreshTimer

		interval: 3000

		onTriggered: {
			serviceVersionsView.reloadInstallations()
		}
	}

	function showInstallationResult(installationId, version, installations){
		// The new installation is listed in "Installation history".
		installationHistory.reload()

		let startedCount = 0
		let count = installations && installations.count !== undefined ? installations.count : 0
		for (let i = 0; i < count; ++i){
			let installation = installations.get(i).item
			if (!installation){
				continue
			}

			if (installation.m_started === true){
				startedCount++
			}
			else{
				let agentName = installation.m_agentName ? String(installation.m_agentName) : String(installation.m_agentId)
				PopupManager.addWarningMessage(qsTr("The version %1 is not installed on %2: %3")
											   .arg(version).arg(agentName).arg(installation.m_message ? String(installation.m_message) : ""), true)
			}
		}

		if (startedCount > 0 && installationId !== ""){
			serviceVersionsView.openInstallationTab(installationId, version)
		}
		else if (startedCount > 0){
			// A server without the installation tracker: the progress is not known.
			PopupManager.addSuccessMessage(qsTr("The installation of the version %1 has started").arg(version), true)
		}
		else if (count === 0){
			PopupManager.addWarningMessage(qsTr("The version %1 is not installed on any agent").arg(version), true)
		}
	}

	// The tab of the installation (ServiceVersionInstallationView, document type "ServiceVersionInstallation" of
	// the "Update" document service registered by UpdatePage; the document ID is the ID of the installation),
	// named "Installation: <service type> <version>". Opening a document switches to its tab.
	function openInstallationTab(installationId, version){
		let documentManager = MainDocumentService.getDocumentService("Update")
		if (!documentManager){
			PopupManager.addSuccessMessage(qsTr("The installation of the version %1 has started").arg(version), true)

			return
		}

		let name = version
		if (serviceVersionsView.serviceTypeId !== ""){
			name = serviceVersionsView.serviceTypeId + " " + name
		}

		documentManager.openDocument(installationId, "ServiceVersionInstallation", qsTr("Installation: %1").arg(name))
	}

	// The installation tab reports the agents that have installed a version (UpdatePage relays it):
	// the installations of the versions are requested again. The page is told in turn when versions are added or
	// removed here: its column "Latest version" changes.
	property var installationNotifier: null

	function notifyVersionsChanged(){
		if (serviceVersionsView.installationNotifier && serviceVersionsView.installationNotifier.serviceVersionsChanged){
			serviceVersionsView.installationNotifier.serviceVersionsChanged()
		}
	}

	Connections {
		target: serviceVersionsView.installationNotifier

		function onServiceVersionInstalled(){
			serviceVersionsView.refreshInstallations()
			installationHistory.reload()
		}
	}

	property InstallServiceVersionInput installVersionInput: InstallServiceVersionInput {}

	Component {
		id: installDialogComp

		InstallServiceVersionDialog {
			onInstallConfirmed: {
				serviceVersionsView.installVersion(versionIds, agentIds)
			}
		}
	}

	GqlSdlRequestSender {
		id: installVersionRequestSender

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "InstallServiceVersion"

		sdlObjectComp: Component {
			InstallServiceVersionPayload {
				onFinished: {
					serviceVersionsView.showInstallationResult(m_installationId ? String(m_installationId) : "",
															   m_version ? String(m_version) : "",
															   hasInstallations() ? m_installations : null)
				}
			}
		}
	}

	// "Version" cell: the mark of the latest version (the StateOk icon, as "Latest" in the column "Status" of the
	// "Update" page) before the number of the latest version of the service type for its operating system family.
	Component {
		id: versionCellComp

		TableCellIconTextDelegate {
			id: versionCell

			icon.width: icon.visible ? Style.iconSizeS : 0
			icon.height: icon.width
			icon.fillMode: Image.PreserveAspectFit
			icon.visible: false

			onReused: {
				let elements = versionCell.rowDelegate && versionCell.rowDelegate.tableItem ? versionCell.rowDelegate.tableItem.elements : null
				let latest = versionCell.rowIndex >= 0 && elements && elements.containsKey("latest", versionCell.rowIndex)
						? elements.getData("latest", versionCell.rowIndex) : false
				let isLatest = latest === true || latest === "true"

				versionCell.icon.visible = isLatest
				versionCell.icon.source = isLatest ? "qrc:/" + Style.getIconPath("Icons/StateOk", Icon.State.On, Icon.Mode.Normal) : ""
			}
		}
	}

	// "Approved" cell: the Ok icon for an approved version, nothing for another one ("Approve" changes it).
	Component {
		id: approvedCellComp

		TableCellDelegateBase {
			id: approvedCell

			property bool approved: false

			Image {
				anchors.left: parent.left
				anchors.leftMargin: approvedCell.rowDelegate ? approvedCell.rowDelegate.textLeftMargin : Style.marginL
				anchors.verticalCenter: parent.verticalCenter

				width: Style.iconSizeS
				height: width
				fillMode: Image.PreserveAspectFit
				sourceSize.width: width
				sourceSize.height: height

				visible: approvedCell.approved
				source: approvedCell.approved ? "qrc:/" + Style.getIconPath("Icons/Ok", Icon.State.On, Icon.Mode.Normal) : ""
			}

			onReused: {
				let value = approvedCell.getValue()
				approvedCell.approved = value === true || value === "true"
			}
		}
	}

	RemoteCollectionView {
		id: versionsCollectionView

		objectName: "ServiceVersionsCollectionView"

		anchors.left: parent.left
		anchors.top: parent.top
		anchors.bottom: installationHistorySeparator.top
		anchors.right: metaInfoSeparator.left

		collectionId: "ServiceVersions"

		// The path of the folder of a version is requested with the rows but has no column; "latest" marks the
		// latest version in the column "Version".
		additionalFieldIds: ["id", "name", "path", "latest"]

		// The panel of this view is used instead: the built-in one is hidden in a tab narrower than 5 panel widths.
		visibleMetaInfo: false
		// The server sends no change notifications for this collection.
		subscriptionCommandId: ""

		// The versions of this service type and operating system family only (an empty family: all of them).
		function getHeaders(){
			return {
				"servicetypeid": serviceVersionsView.serviceTypeId,
				"operatingsystem": serviceVersionsView.operatingSystem
			}
		}

		commandsDelegateComp: Component {
			ServiceVersionsCommandsDelegate {
				collectionView: versionsCollectionView
				addEnabled: serviceVersionsView.operatingSystem !== "" && serviceVersionsView.serviceFolder !== ""
				setServiceFolderEnabled: serviceVersionsView.operatingSystem !== ""

				onAddRequested: {
					serviceVersionsView.openAddVersionDialog()
				}

				onSetServiceFolderRequested: {
					serviceVersionsView.openSetServiceFolderDialog()
				}

				onInstallRequested: {
					ModalDialogManager.openDialog(installDialogComp, {
						"versionIds": versionIds,
						"versionName": serviceVersionsView.getSelectedVersionNames().join(", "),
						"serviceTypeId": serviceVersionsView.serviceTypeId
					})
				}

				onApproveRequested: {
					serviceVersionsView.openApproveDialog(versionIds)
				}
			}
		}

		onSelectionChanged: {
			serviceVersionsView.updateMetaInfo()
		}

		onHeadersChanged: {
			if (versionsCollectionView.table.headers && versionsCollectionView.table.headers.getItemsCount() > 0){
				versionsCollectionView.table.setColumnContentById("version", versionCellComp)
				versionsCollectionView.table.setColumnContentById("approved", approvedCellComp)
			}
		}

		// A double click on a row (CollectionView calls onEdit; the page has no "Edit" command): the tab of
		// the version.
		function onEdit(id, index){
			serviceVersionsView.openVersionInfoTab(id ? String(id) : "", index)
		}
	}

	Connections {
		target: versionsCollectionView.dataController

		function onObjectMetaInfoReceived(metaInfoData){
			serviceVersionsView.setAgentsFromMetaInfo(metaInfoData)
		}

		function onObjectMetaInfoReceiveFailed(message){
			versionInfoPanel.agentNames = []
			versionInfoPanel.agentsLoading = false
		}

		// "Remove" (the standard collection command: RemoveElements, removed by the server controller).
		// The server sends no change notifications for this collection, so the list is reloaded here.
		function onElementsRemoved(elementIds){
			versionsCollectionView.doUpdateGui()
			serviceVersionsView.updateMetaInfo()
			serviceVersionsView.notifyVersionsChanged()
		}
	}

	// The information of the selected version from the file version.info of its archive.
	GqlSdlRequestSender {
		id: manifestRequestSender

		// The version the request is sent for: an answer for another one is dropped.
		property string requestedVersionId: ""

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "GetServiceVersionManifest"

		sdlObjectComp: Component {
			ServiceVersionManifest {
				id: manifestPayload

				onFinished: {
					if (String(manifestPayload.m_versionId) !== manifestRequestSender.requestedVersionId){
						return
					}

					versionInfoPanel.manifest = VersionInfo.createManifest(manifestPayload)
					versionInfoPanel.manifestLoading = false
				}
			}
		}

		// The error is shown in the panel, not in a popup.
		function onError(message, type){
			if (manifestRequestSender.requestedVersionId !== ""){
				versionInfoPanel.manifestError = message !== "" ? message : qsTr("Unable to read the information of the version")
				versionInfoPanel.manifestLoading = false
			}

			manifestRequestSender.finished(-1)
		}
	}

	Rectangle {
		id: installationHistorySeparator

		anchors.left: parent.left
		anchors.right: metaInfoSeparator.left
		anchors.bottom: installationHistory.top

		height: 1
		color: Style.borderColor
		opacity: 0.5
	}

	// The installations of the versions of the service type, by "Install" and by the automatic update; a double click
	// opens the tab of an installation.
	ServiceVersionInstallationHistory {
		id: installationHistory

		objectName: "ServiceVersionInstallationHistory"

		anchors.left: parent.left
		anchors.right: metaInfoSeparator.left
		anchors.bottom: parent.bottom

		// The title, the headers and about five installations
		height: Style.sizeHintXXS + Style.marginXXL

		serviceTypeId: serviceVersionsView.serviceTypeId
		operatingSystem: serviceVersionsView.operatingSystem

		onInstallationOpened: {
			serviceVersionsView.openInstallationTab(installationId, version)
		}
	}

	Rectangle {
		id: metaInfoSeparator

		anchors.right: versionInfoPanel.left
		anchors.top: parent.top
		anchors.bottom: parent.bottom

		width: 1
		color: Style.borderColor
		opacity: 0.5
	}

	ServiceVersionInfoPanel {
		id: versionInfoPanel

		anchors.right: parent.right
		anchors.top: parent.top
		anchors.bottom: parent.bottom

		width: Style.sizeHintXS

		contentVisible: false
	}
}
