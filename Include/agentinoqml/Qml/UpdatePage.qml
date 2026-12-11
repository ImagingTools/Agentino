import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtgui 1.0
import imtguigql 1.0
import imtdocgui 1.0
import agentinoUpdatesSdl 1.0

// "Update" page (FixedItemQmlPath of UpdatePage, see Pages.acc): the service types installed on
// the agents with the number of agents using each of them (CServiceUpdateControllerComp).
// The panel on the left filters the table by the operating system family of the agents
// (Windows / Linux / macOS / Other, Unknown for the agents that did not report one); there is no item
// for all of them: the first item is selected once the families are known.
// "Latest version" is the latest of the versions of the service added on its versions page (for the selected family,
// for all of them under "Unknown").
// "Auto-update": a check box, checked if the server updates the services of the type on some agents of the selected
// family on its own. A click opens ServiceAutoUpdateDialog: the agents, each with its own time of day and period in days,
// and the time and the period of the service, the defaults of its agents (02:00 and every day by default); "Apply" sends
// them to the server (SetServiceAutoUpdate). The automatic updates are set
// for an operating system family: the check box is inactive under "Unknown".
// "Status" (the last column): "Latest" if all the services of the type run the latest version of the family of their
// agent, "Outdated" if some of them runs an older one, nothing otherwise.
// A double click on a service opens the versions page of the service (ServiceVersionsView.qml) in a new tab;
// a double click on a version there opens the tab of the version (ServiceVersionInfoView.qml).
// New versions found by the server in the folders of the versions (ServiceVersionUpdatesModel) are counted on
// the name of the service and on its operating system family until the versions page of the service is opened.
ViewBase {
	id: updatePage

	anchors.fill: parent
	clip: true

	// Document service of the page (MultiDocPage "Update"): the versions pages are its documents.
	property var documentManager: MainDocumentService.getDocumentService("Update")
	// Selected item of the operating system panel: "os:" + the operating system family or "unknown" (agents
	// that did not report their operating system). Empty until the families are known: no services are
	// requested. "all" (the services of all the agents, no item in the panel) when there is no item at all.
	property string selectedOsKey: ""
	// Operating system family of the selected item; empty for "Unknown" (the services of all families)
	readonly property string selectedOperatingSystem: selectedOsKey.indexOf("os:") === 0 ? selectedOsKey.substring(3) : ""
	// Items: {key, name, icon}
	property ListModel operatingSystemsModel: ListModel {}

	property bool loading: false
	// A change arrived while a request was in flight: reload once it is finished.
	property bool reloadPending: false

	function selectOperatingSystem(key){
		if (updatePage.selectedOsKey === key){
			return
		}

		updatePage.selectedOsKey = key
		updatePage.loadServices()
	}

	function loadOperatingSystems(){
		operatingSystemsRequestSender.send()
	}

	// Icon of an operating system family: the logo of the system; "Other" and "Unknown" have the general one.
	function getOperatingSystemIcon(family){
		switch (family){
		case "Windows":
			return "Icons/Windows"
		case "Linux":
			return "Icons/Linux"
		case "macOS":
			return "Icons/Apple"
		}

		return "Icons/System"
	}

	function setOperatingSystems(names, hasUnknown){
		updatePage.operatingSystemsModel.clear()

		let selectionFound = false
		for (let i = 0; i < names.length; ++i){
			let key = "os:" + names[i]
			// Families come from the server: "Windows", "Linux", "macOS" are names, "Other" is translated.
			let name = names[i] === "Other" ? qsTr("Other") : names[i]
			updatePage.operatingSystemsModel.append({"key": key, "name": name, "icon": updatePage.getOperatingSystemIcon(names[i])})
			if (key === updatePage.selectedOsKey){
				selectionFound = true
			}
		}

		if (hasUnknown){
			updatePage.operatingSystemsModel.append({"key": "unknown", "name": qsTr("Unknown"), "icon": updatePage.getOperatingSystemIcon("")})
			if (updatePage.selectedOsKey === "unknown"){
				selectionFound = true
			}
		}

		// Nothing selected yet, or no agent of the selected operating system is left: the first item
		// (no agent at all: the services of all the agents - there are none).
		if (!selectionFound){
			updatePage.selectOperatingSystem(updatePage.operatingSystemsModel.count > 0
											 ? updatePage.operatingSystemsModel.get(0).key : "all")
		}
	}

	function loadServices(){
		// The operating systems are not known yet: the services are requested once the first one is selected.
		if (updatePage.selectedOsKey === ""){
			return
		}

		if (updatePage.loading){
			updatePage.reloadPending = true
			return
		}

		updatePage.loading = true
		updatePage.reloadPending = false

		// No "operatingSystem" for all agents; an empty one for the agents of unknown operating system.
		serviceUpdatesRequestSender.inputParams = Gql.GqlObject("input")
		if (updatePage.selectedOsKey === "unknown"){
			serviceUpdatesRequestSender.addInputParam("operatingSystem", "")
		}
		else if (updatePage.selectedOsKey.indexOf("os:") === 0){
			serviceUpdatesRequestSender.addInputParam("operatingSystem", updatePage.selectedOsKey.substring(3))
		}

		serviceUpdatesRequestSender.requestedOsKey = updatePage.selectedOsKey
		serviceUpdatesRequestSender.send()
	}

	function finishLoading(){
		updatePage.loading = false
		if (updatePage.reloadPending){
			updatePage.loadServices()
		}
	}

	// Opens the versions page of the service of the table row for the selected operating system family:
	// versions differ by it. The document ID is "<family>/<service type ID>" (ServiceVersionsView parses it),
	// so every family of a service has its own tab; the family is empty for "Unknown" - the page then
	// lists the versions of every family.
	function openServiceVersions(index){
		if (!updatePage.documentManager || !servicesTable.elements || index < 0){
			return
		}

		let row = servicesTable.elements.get(index)
		let item = row ? row.item : null
		if (!item || !item.m_id){
			return
		}

		let operatingSystem = updatePage.selectedOsKey.indexOf("os:") === 0 ? updatePage.selectedOsKey.substring(3) : ""
		let name = item.m_name
		if (operatingSystem !== ""){
			name += " (" + (operatingSystem === "Other" ? qsTr("Other") : operatingSystem) + ")"
		}

		updatePage.documentManager.openDocument(operatingSystem + "/" + item.m_id, "ServiceVersions", name)

		// The new versions of the service are seen: for its family, or for all of them from "Unknown"
		// (the page then lists the versions of every family).
		versionUpdates.setViewed(String(item.m_id), operatingSystem)
	}

	Component.onCompleted: {
		if (updatePage.documentManager){
			updatePage.documentManager.registerDocumentView("ServiceVersions", serviceVersionsViewComp)
			updatePage.documentManager.registerDocumentDataController("ServiceVersions", serviceVersionsDataControllerComp)

			// The tab of a version, opened by a double click on a row of a versions page (the document ID is
			// the ID of the version).
			updatePage.documentManager.registerDocumentView("ServiceVersionInfo", serviceVersionInfoViewComp)
			updatePage.documentManager.registerDocumentDataController("ServiceVersionInfo", serviceVersionsDataControllerComp)

			// The tab of an installation, opened by "Install" of a versions page (the document ID is the ID of
			// the installation).
			updatePage.documentManager.registerDocumentView("ServiceVersionInstallation", serviceVersionInstallationViewComp)
			updatePage.documentManager.registerDocumentDataController("ServiceVersionInstallation", serviceVersionsDataControllerComp)
		}

		collectionTableStyle.apply(servicesTable)
		// The services are requested once the first operating system is selected (setOperatingSystems).
		updatePage.loadOperatingSystems()
	}

	// An installation tab has seen an agent install a version: the versions pages request the installations again.
	signal serviceVersionInstalled()

	// A versions page has added or removed versions: the column "Latest version" is requested again (the collection
	// of the versions sends no change notifications).
	function serviceVersionsChanged(){
		updatePage.loadServices()
	}

	// An agent has installed a version: the column "Status" changes. The server takes the new version of the
	// service from the agent a moment after the agent has reported it (as on the versions page), so the services
	// are requested once more a little later.
	function reloadServicesAfterInstallation(){
		updatePage.loadServices()
		servicesRefreshTimer.restart()
	}

	Timer {
		id: servicesRefreshTimer

		interval: 3000

		onTriggered: {
			updatePage.loadServices()
		}
	}

	Component {
		id: serviceVersionsViewComp

		ServiceVersionsView {
			installationNotifier: updatePage
		}
	}

	Component {
		id: serviceVersionInfoViewComp

		ServiceVersionInfoView {}
	}

	Component {
		id: serviceVersionInstallationViewComp

		ServiceVersionInstallationView {
			onVersionInstalled: {
				updatePage.serviceVersionInstalled()
				updatePage.reloadServicesAfterInstallation()
			}
		}
	}

	// The versions page, the tab of a version and the tab of an installation edit nothing: an empty model is enough for the document service.
	Component {
		id: serviceVersionsDataControllerComp

		DocumentDataController {
			documentModelComp: Component {
				TreeItemModel {}
			}

			function updateDocumentModel(){
				createDocumentModel()
			}
		}
	}

	AgentinoCollectionTableStyle {
		id: collectionTableStyle
	}

	// New versions of the services found in the folders of their versions
	ServiceVersionUpdatesModel {
		id: versionUpdates
	}

	// Operating systems of the agents: styled as the page list of MultiPageView (General / Services /
	// Agent Log / Terminal of AgentEditor) - no background of its own, a thin separator on the right.
	Item {
		id: operatingSystemsPanel

		objectName: "UpdateOperatingSystemsPanel"

		anchors.left: parent.left
		anchors.top: parent.top
		anchors.bottom: parent.bottom

		width: Style.sizeHintXXS + 2 * Style.marginM + operatingSystemsSeparator.width

		Item {
			id: operatingSystemsContent

			anchors.top: parent.top
			anchors.topMargin: Style.marginM
			anchors.left: parent.left
			anchors.leftMargin: Style.marginM
			anchors.bottom: parent.bottom

			width: Style.sizeHintXXS

			BaseText {
				id: operatingSystemsTitle

				anchors.top: parent.top
				anchors.left: parent.left
				anchors.leftMargin: Style.marginM
				anchors.right: parent.right
				anchors.rightMargin: Style.marginM

				height: Style.controlHeightM

				text: qsTr("Operating System")
				color: Style.subtitleColor
				font.family: Style.fontFamilyBold
				font.pixelSize: Style.fontSizeM
				verticalAlignment: Text.AlignVCenter
				elide: Text.ElideRight
			}

			// Items that do not fit the height scroll instead of being cut off.
			Flickable {
				id: operatingSystemsFlickable

				anchors.top: operatingSystemsTitle.bottom
				anchors.left: parent.left
				anchors.right: parent.right
				anchors.bottom: parent.bottom

				contentWidth: width
				contentHeight: operatingSystemsColumn.height + 2 * Style.marginS
				boundsBehavior: Flickable.StopAtBounds
				interactive: contentHeight > height
				clip: true

				Column {
					id: operatingSystemsColumn

					y: Style.marginS
					width: operatingSystemsFlickable.width
						   - (operatingSystemsScrollbar.visible ? operatingSystemsScrollbar.width + Style.marginXS : 0)

					spacing: Style.spacingXS

					Repeater {
						model: updatePage.operatingSystemsModel

						delegate: SidePanelItem {
							objectName: model.key === "unknown" ? "UpdateOperatingSystemUnknownButton" : "UpdateOperatingSystemButton"

							width: operatingSystemsColumn.width

							text: model.name
							icon: model.icon
							selected: model.key === updatePage.selectedOsKey
							// The new versions of the services of the family not seen yet
							badge: versionUpdates.revision >= 0 && model.key.indexOf("os:") === 0
								   ? versionUpdates.formatCount(versionUpdates.getNewVersionCount("", model.key.substring(3))) : ""
							badgeAccent: true

							onClicked: {
								updatePage.selectOperatingSystem(model.key)
							}
						}
					}
				}
			}

			CustomScrollbar {
				id: operatingSystemsScrollbar

				anchors.right: parent.right
				anchors.top: operatingSystemsFlickable.top
				anchors.bottom: operatingSystemsFlickable.bottom

				secondSize: Style.marginS
				targetItem: operatingSystemsFlickable
			}
		}

		Rectangle {
			id: operatingSystemsSeparator

			anchors.top: parent.top
			anchors.bottom: parent.bottom
			anchors.right: parent.right

			width: 1
			color: Style.borderColor
			opacity: 0.5
		}
	}

	TreeItemModel {
		id: headersModel

		Component.onCompleted: {
			let index = headersModel.insertNewItem()
			headersModel.setData("id", "name", index)
			headersModel.setData("name", qsTr("Name"), index)

			index = headersModel.insertNewItem()
			headersModel.setData("id", "agentCount", index)
			headersModel.setData("name", qsTr("Number of agents"), index)

			index = headersModel.insertNewItem()
			headersModel.setData("id", "latestVersion", index)
			headersModel.setData("name", qsTr("Latest version"), index)

			index = headersModel.insertNewItem()
			headersModel.setData("id", "autoUpdate", index)
			headersModel.setData("name", qsTr("Auto-update"), index)

			index = headersModel.insertNewItem()
			headersModel.setData("id", "status", index)
			headersModel.setData("name", qsTr("Status"), index)

			servicesTable.headers = headersModel
		}
	}


	// Opens the automatic update of the service type for the selected operating system family (the check box of the
	// column "Auto-update"); not for "Unknown": the versions are built for a family.
	function openAutoUpdateDialog(serviceTypeId, serviceName){
		if (updatePage.selectedOperatingSystem === "" || serviceTypeId === ""){
			return
		}

		ModalDialogManager.openDialog(autoUpdateDialogComp, {
			"serviceTypeId": serviceTypeId,
			"serviceName": serviceName,
			"operatingSystem": updatePage.selectedOperatingSystem
		})
	}

	// time, periodDays: the time of day ("HH:mm") and the period of the service, the defaults of its agents;
	// agents: [{id, time, periodDays}], the agents updated on their own time and period (none: the automatic update is off).
	function setAutoUpdate(serviceTypeId, serviceName, operatingSystem, time, periodDays, agents){
		// SDL-generated lists only accept the generated list objects (emplace...()/create...ArrayElement()/addElement()),
		// so the input is made anew for each request.
		if (updatePage.setAutoUpdateInput){
			updatePage.setAutoUpdateInput.destroy()
		}

		let input = setAutoUpdateInputComp.createObject(updatePage)
		input.m_serviceTypeId = serviceTypeId
		input.m_operatingSystem = operatingSystem
		input.m_time = time
		input.m_periodDays = periodDays

		input.emplaceAgents()
		for (let i = 0; i < agents.length; ++i){
			let agent = input.createAgentsArrayElement()
			agent.m_id = agents[i].id
			agent.m_time = agents[i].time
			agent.m_periodDays = agents[i].periodDays
			input.m_agents.addElement(agent)
		}

		updatePage.setAutoUpdateInput = input

		setAutoUpdateRequestSender.requestedServiceName = serviceName
		setAutoUpdateRequestSender.send(input)
	}

	// The input of the last request (SetServiceAutoUpdate)
	property var setAutoUpdateInput: null

	property Component setAutoUpdateInputComp: Component { SetServiceAutoUpdateInput {} }

	Component {
		id: autoUpdateDialogComp

		ServiceAutoUpdateDialog {
			onAutoUpdateApplied: {
				updatePage.setAutoUpdate(serviceTypeId, serviceName, operatingSystem, time, periodDays, agents)
			}
		}
	}

	GqlSdlRequestSender {
		id: setAutoUpdateRequestSender

		// Name of the service the request is sent for: shown in the message about the result
		property string requestedServiceName: ""

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "SetServiceAutoUpdate"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("enabled")
			payloadFields.InsertField("time")
			payloadFields.InsertField("periodDays")
			payloadFields.InsertField("nextRunTime")

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceAutoUpdate {
				onFinished: {
					let name = setAutoUpdateRequestSender.requestedServiceName
					if (m_enabled === true){
						PopupManager.addSuccessMessage(qsTr("Auto-update of %1 is on, next update: %2 (server time)")
													   .arg(name).arg(m_nextRunTime ? String(m_nextRunTime) : ""), true)
					}
					else{
						PopupManager.addSuccessMessage(qsTr("Auto-update of %1 is off").arg(name), true)
					}

					updatePage.loadServices()
				}
			}
		}

		// status -1 = error: the check box shows the state of the server.
		onFinished: {
			if (status < 0){
				updatePage.loadServices()
			}
		}
	}

	// "Auto-update" cell: a check box, checked if the services of the type are updated automatically. A click opens
	// the dialog of the automatic update (the check box is changed by the answer of the server, not by the click);
	// inactive under "Unknown".
	Component {
		id: autoUpdateCellComp

		TableCellDelegateBase {
			id: autoUpdateCell

			property bool autoUpdate: false
			// ID and name of the service type of the row
			property string serviceTypeId: ""
			property string serviceName: ""
			readonly property bool editable: updatePage.selectedOperatingSystem !== "" && autoUpdateCell.serviceTypeId !== ""

			CheckBox {
				id: autoUpdateCheckBox

				objectName: "UpdateAutoUpdateCheckBox"

				anchors.left: parent.left
				anchors.leftMargin: Style.marginL
				anchors.verticalCenter: parent.verticalCenter

				activeFocusOnTab: false
				isActive: autoUpdateCell.editable
				checkState: autoUpdateCell.autoUpdate ? Qt.Checked : Qt.Unchecked
			}

			// Above the check box: the click opens the dialog instead of toggling it.
			MouseArea {
				anchors.fill: parent
				z: 1

				enabled: autoUpdateCell.editable
				cursorShape: Qt.PointingHandCursor

				onClicked: {
					updatePage.openAutoUpdateDialog(autoUpdateCell.serviceTypeId, autoUpdateCell.serviceName)
				}

				// The double click opens the versions page elsewhere in the row, not here.
				onDoubleClicked: {}
			}

			onReused: {
				autoUpdateCell.autoUpdate = autoUpdateCell.getValue() === true

				let dataModel = autoUpdateCell.rowDelegate ? autoUpdateCell.rowDelegate.dataModel : null
				let item = dataModel && dataModel.item ? dataModel.item : null
				autoUpdateCell.serviceTypeId = item && item.m_id ? String(item.m_id) : ""
				autoUpdateCell.serviceName = item && item.m_name ? String(item.m_name) : autoUpdateCell.serviceTypeId
			}
		}
	}

	// "Status" cell: whether the services of the type run the latest version - "Latest" with the StateOk icon,
	// "Outdated" (some service runs an older version) with the Warning icon, nothing for any other value.
	Component {
		id: statusCellComp

		TableCellDelegateBase {
			id: statusCell

			property string status: ""
			readonly property bool isLatest: statusCell.status === "Latest"
			readonly property bool isOutdated: statusCell.status === "Outdated"
			readonly property real textLeftMargin: statusCell.rowDelegate ? statusCell.rowDelegate.textLeftMargin : Style.marginL
			readonly property real textRightMargin: statusCell.rowDelegate ? statusCell.rowDelegate.textRightMargin : Style.marginL

			Image {
				id: statusIcon

				anchors.left: parent.left
				anchors.leftMargin: statusCell.textLeftMargin
				anchors.verticalCenter: parent.verticalCenter

				width: Style.iconSizeS
				height: width
				fillMode: Image.PreserveAspectFit
				sourceSize.width: width
				sourceSize.height: height

				visible: statusCell.isLatest || statusCell.isOutdated
				source: statusCell.isLatest ? "qrc:/" + Style.getIconPath("Icons/StateOk", Icon.State.On, Icon.Mode.Normal)
											: statusCell.isOutdated ? "qrc:/" + Style.getIconPath("Icons/Warning", Icon.State.On, Icon.Mode.Normal) : ""
			}

			BaseText {
				anchors.left: statusIcon.right
				anchors.leftMargin: Style.marginS
				anchors.right: parent.right
				anchors.rightMargin: statusCell.textRightMargin
				anchors.verticalCenter: parent.verticalCenter

				visible: statusIcon.visible
				text: statusCell.isLatest ? qsTr("Latest") : statusCell.isOutdated ? qsTr("Outdated") : ""
				color: statusCell.isOutdated ? Style.errorTextColor : Style.textColor
				font.pixelSize: Style.fontSizeM
				elide: Text.ElideRight
			}

			onReused: {
				let value = statusCell.getValue()
				statusCell.status = value ? String(value) : ""
			}
		}
	}

	// "Name" cell: the name, then the number of the new versions of the service not seen yet in an accent pill
	// (for the selected family; for all of them under "Unknown").
	Component {
		id: nameCellComp

		TableCellDelegateBase {
			id: nameCell

			// ID of the service type of the row
			property string serviceTypeId: ""
			readonly property int newVersionCount: versionUpdates.revision >= 0 && nameCell.serviceTypeId !== ""
												   ? versionUpdates.getNewVersionCount(nameCell.serviceTypeId, updatePage.selectedOperatingSystem) : 0
			readonly property real textLeftMargin: nameCell.rowDelegate ? nameCell.rowDelegate.textLeftMargin : 0
			readonly property real textRightMargin: nameCell.rowDelegate ? nameCell.rowDelegate.textRightMargin : 0

			onReused: {
				nameText.text = nameCell.getValue()

				let dataModel = nameCell.rowDelegate ? nameCell.rowDelegate.dataModel : null
				let item = dataModel && dataModel.item ? dataModel.item : null
				nameCell.serviceTypeId = item && item.m_id ? String(item.m_id) : ""
			}

			TableCellText {
				id: nameText

				anchors.left: parent.left
				anchors.leftMargin: nameCell.textLeftMargin
				anchors.verticalCenter: parent.verticalCenter

				width: Math.max(0, Math.min(implicitWidth, nameCell.width - nameCell.textLeftMargin - nameCell.textRightMargin
											- (newVersionsMark.visible ? newVersionsMark.width + Style.marginS : 0)))

				rowDelegate: nameCell.rowDelegate
				columnIndex: nameCell.columnIndex
			}

			Rectangle {
				id: newVersionsMark

				objectName: "UpdateServiceNewVersionsMark"

				anchors.left: nameText.right
				anchors.leftMargin: Style.marginS
				anchors.verticalCenter: parent.verticalCenter

				visible: nameCell.newVersionCount > 0
				height: Style.fontSizeXS + Style.marginXS
				width: Math.max(height, newVersionsText.width + Style.marginS)
				radius: height / 2
				color: Style.imagingToolsAccentColor

				Text {
					id: newVersionsText

					anchors.centerIn: parent

					text: versionUpdates.formatCount(nameCell.newVersionCount)
					color: Style.highlightedTextColor
					font.family: Style.fontFamilyBold
					font.pixelSize: Style.fontSizeXS
				}
			}
		}
	}

	Table {
		id: servicesTable

		objectName: "UpdateServicesTable"

		anchors.left: operatingSystemsPanel.right
		anchors.right: parent.right
		anchors.top: parent.top
		anchors.bottom: parent.bottom

		readOnly: true
		hasSort: false

		onHeadersChanged: {
			servicesTable.setColumnContentById("name", nameCellComp)
			servicesTable.setColumnContentById("autoUpdate", autoUpdateCellComp)
			servicesTable.setColumnContentById("status", statusCellComp)
		}

		onDoubleClicked: {
			updatePage.openServiceVersions(index)
		}
	}

	Text {
		anchors.centerIn: servicesTable

		visible: updatePage.selectedOsKey !== "" && !updatePage.loading && servicesTable.elementsCount === 0

		font.pixelSize: Style.fontSizeM
		font.family: Style.fontFamily
		color: Style.inactiveTextColor

		text: qsTr("No services")
	}

	GqlSdlRequestSender {
		id: operatingSystemsRequestSender

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "AgentOperatingSystemsList"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("names")
			payloadFields.InsertField("hasUnknown")

			return payloadFields
		}

		sdlObjectComp: Component {
			AgentOperatingSystemList {
				onFinished: {
					let names = []
					if (m_names){
						let count = m_names.length !== undefined ? m_names.length : 0
						for (let i = 0; i < count; ++i){
							if (m_names[i] !== undefined && m_names[i] !== null){
								names.push("" + m_names[i])
							}
						}
					}

					updatePage.setOperatingSystems(names, m_hasUnknown === true)
				}
			}
		}

		// status -1 = error: the services of all the agents are shown until the families are known.
		onFinished: {
			if (status < 0 && updatePage.selectedOsKey === ""){
				updatePage.selectOperatingSystem("all")
			}
		}
	}

	GqlSdlRequestSender {
		id: serviceUpdatesRequestSender

		// Operating system filter of the request in flight; the response is dropped if another one was chosen meanwhile.
		property string requestedOsKey: ""

		gqlCommandId: "ServiceUpdatesList"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")

			let itemsFields = Gql.GqlObject("items")
			itemsFields.InsertField("id")
			itemsFields.InsertField("name")
			itemsFields.InsertField("agentCount")
			itemsFields.InsertField("latestVersion")
			itemsFields.InsertField("autoUpdate")
			itemsFields.InsertField("status")
			payloadFields.InsertFieldObject(itemsFields)

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceUpdateListPayload {
				onFinished: {
					if (serviceUpdatesRequestSender.requestedOsKey === updatePage.selectedOsKey){
						servicesTable.elements = hasItems() ? m_items : null
					}
					else{
						updatePage.reloadPending = true
					}

					updatePage.finishLoading()
				}
			}
		}

		// status -1 = error: release the single-request gate so later loads are sent.
		onFinished: {
			if (status < 0){
				updatePage.finishLoading()
			}
		}
	}

	// Services are added/removed on the agents: the counts change.
	SubscriptionClient {
		gqlCommandId: "OnServicesCollectionChanged"

		onMessageReceived: {
			updatePage.loadServices()
		}
	}

	// Agents come and go (and report their operating system): both the panel and the counts change.
	SubscriptionClient {
		gqlCommandId: "OnAgentsCollectionChanged"

		onMessageReceived: {
			updatePage.loadOperatingSystems()
			updatePage.loadServices()
		}
	}
}
