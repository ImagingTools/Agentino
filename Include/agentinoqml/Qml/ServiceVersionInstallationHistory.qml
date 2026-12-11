import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtguigql 1.0
import agentinoUpdatesSdl 1.0

// "Installation history" under the table of the versions page (ServiceVersionsView): the installations of the versions
// of the service type the server keeps (ServiceVersionInstallationsList, a day after they were started, until the
// server is restarted), the latest first - those started by "Install" and those started by the automatic update of
// the service ("Auto-update" of the "Update" page). A row shows when the installation was started, the version, who
// started it, the number of the services it was started on and its result; a double click opens the tab of the
// installation (installationOpened, ServiceVersionInstallationView) that follows it stage by stage.
// The list is requested again at once when an installation starts or ends on a service (subscription
// "OnServiceStatusChanged": the automatic updates are started by the server on its own), and periodically (more often
// while an installation is running).
Item {
	id: installationHistory

	// The service type and the operating system family of the versions page; an empty family: all of them
	property string serviceTypeId: ""
	property string operatingSystem: ""

	// The family of each installation is shown on the page of all the families only.
	readonly property bool showOperatingSystem: installationHistory.operatingSystem === ""

	// Items: {installationId, version, operatingSystem, automatic, userName, startTime, serviceCount, runningCount,
	// succeededCount, failedCount, cancelledCount}; startTime is ISO 8601 (UTC)
	property ListModel installationsModel: ListModel {}
	// The number of the installations still running
	property int runningCount: 0
	// The list was received for the current service type and family
	property bool loaded: false

	// The intervals the list is requested again at, in milliseconds
	readonly property int runningRefreshInterval: 5000
	readonly property int idleRefreshInterval: 30000

	// The widths of the columns; the last one ("Result") takes the rest
	readonly property int startTimeColumnWidth: Style.sizeHintXXXS
	readonly property int versionColumnWidth: Style.sizeHintXXXS
	readonly property int operatingSystemColumnWidth: installationHistory.showOperatingSystem ? Style.sizeHintBXS : 0
	readonly property int startedByColumnWidth: Style.sizeHintXXXS
	readonly property int servicesColumnWidth: Style.sizeHintBXS
	readonly property int rowHeight: Style.controlHeightM

	// A double click on an installation
	signal installationOpened(string installationId, string version)

	// Request the list for the service type and the family (given explicitly: in a handler of a change of the
	// document ID of the page the properties of this item may hold the previous values yet).
	function load(serviceTypeId, operatingSystem){
		if (installationHistoryRequestSender.requestedKey !== serviceTypeId + "/" + operatingSystem){
			installationHistory.installationsModel.clear()
			installationHistory.runningCount = 0
			installationHistory.loaded = false
		}

		installationHistoryRequestSender.requestedKey = serviceTypeId + "/" + operatingSystem
		if (serviceTypeId === ""){
			return
		}

		installationHistoryRequestSender.inputParams = Gql.GqlObject("input")
		installationHistoryRequestSender.addInputParam("serviceTypeId", serviceTypeId)
		if (operatingSystem !== ""){
			installationHistoryRequestSender.addInputParam("operatingSystem", operatingSystem)
		}
		installationHistoryRequestSender.send()
	}

	function reload(){
		installationHistory.load(installationHistory.serviceTypeId, installationHistory.operatingSystem)
	}

	function setInstallations(items){
		installationHistory.installationsModel.clear()

		let runningCount = 0
		let count = items && items.count !== undefined ? items.count : 0
		for (let i = 0; i < count; ++i){
			let item = items.get(i).item
			if (!item || !item.m_installationId){
				continue
			}

			let installation = {
				"installationId": String(item.m_installationId),
				"version": item.m_version ? String(item.m_version) : "",
				"operatingSystem": item.m_operatingSystem ? String(item.m_operatingSystem) : "",
				"automatic": item.m_automatic === true,
				"userName": item.m_userName ? String(item.m_userName) : "",
				"startTime": item.m_startTime ? String(item.m_startTime) : "",
				"serviceCount": installationHistory.toCount(item.m_serviceCount),
				"runningCount": installationHistory.toCount(item.m_runningCount),
				"succeededCount": installationHistory.toCount(item.m_succeededCount),
				"failedCount": installationHistory.toCount(item.m_failedCount),
				"cancelledCount": installationHistory.toCount(item.m_cancelledCount)
			}

			if (installation.runningCount > 0){
				runningCount++
			}

			installationHistory.installationsModel.append(installation)
		}

		installationHistory.runningCount = runningCount
		installationHistory.loaded = true
	}

	function toCount(value){
		let number = value !== undefined && value !== null ? Number(value) : 0

		return isNaN(number) || number < 0 ? 0 : number
	}

	// "yyyy-MM-dd HH:mm" of the local time of an ISO 8601 time; the text itself if it is not one.
	function formatStartTime(timestamp){
		let date = new Date(timestamp)
		if (timestamp === "" || isNaN(date.getTime())){
			return timestamp
		}

		let pad = function(value){
			return value < 10 ? "0" + value : String(value)
		}

		return date.getFullYear() + "-" + pad(date.getMonth() + 1) + "-" + pad(date.getDate())
				+ " " + pad(date.getHours()) + ":" + pad(date.getMinutes())
	}

	function getStartedByText(automatic, userName){
		if (automatic){
			return qsTr("Auto-update")
		}

		return userName !== "" ? userName : qsTr("Install")
	}

	function getResultText(serviceCount, runningCount, succeededCount, failedCount, cancelledCount){
		if (runningCount > 0){
			return qsTr("Running: %1 of %2 finished").arg(serviceCount - runningCount).arg(serviceCount)
		}

		if (failedCount > 0){
			return qsTr("Failed on %1 of %2").arg(failedCount).arg(serviceCount)
		}

		if (cancelledCount > 0 && cancelledCount === serviceCount){
			return qsTr("Cancelled")
		}

		if (cancelledCount > 0){
			return qsTr("Succeeded on %1 of %2, cancelled on %3").arg(succeededCount).arg(serviceCount).arg(cancelledCount)
		}

		return qsTr("Succeeded")
	}

	function getResultColor(runningCount, failedCount, cancelledCount){
		if (runningCount > 0){
			return Style.textSelectedColor
		}

		if (failedCount > 0){
			return Style.errorTextColor
		}

		if (cancelledCount > 0){
			return Style.subtitleColor
		}

		return Style.successColor
	}

	GqlSdlRequestSender {
		id: installationHistoryRequestSender

		// "<service type ID>/<family>" the list is requested for: an answer for another one is dropped.
		property string requestedKey: ""

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "ServiceVersionInstallationsList"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")

			let itemsFields = Gql.GqlObject("items")
			itemsFields.InsertField("installationId")
			itemsFields.InsertField("version")
			itemsFields.InsertField("operatingSystem")
			itemsFields.InsertField("automatic")
			itemsFields.InsertField("userName")
			itemsFields.InsertField("startTime")
			itemsFields.InsertField("serviceCount")
			itemsFields.InsertField("runningCount")
			itemsFields.InsertField("succeededCount")
			itemsFields.InsertField("failedCount")
			itemsFields.InsertField("cancelledCount")
			payloadFields.InsertFieldObject(itemsFields)

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceVersionInstallationList {
				onFinished: {
					if (installationHistoryRequestSender.requestedKey !== installationHistory.serviceTypeId + "/" + installationHistory.operatingSystem){
						return
					}

					installationHistory.setInstallations(hasItems() ? m_items : null)
				}
			}
		}

		// The error is not shown in a popup: the list is requested again by the timer.
		function onError(message, type){
			installationHistoryRequestSender.finished(-1)
		}
	}

	// The server publishes the statuses of all the services when an installation starts or ends on a service (the
	// installation tracker tells it: the services being updated are shown as UPDATING): the list is requested again at
	// once. A change publishes a message per service and the statuses change for other reasons too, so the messages
	// close to each other are answered by one request (installationHistoryReloadTimer).
	SubscriptionClient {
		id: serviceStatusSubscription

		gqlCommandId: "OnServiceStatusChanged"

		onMessageReceived: {
			installationHistory.scheduleReload()
		}

		// Messages may have been missed (the connection was lost): the list is requested again.
		onRefreshRequired: {
			installationHistory.scheduleReload()
		}
	}

	function scheduleReload(){
		if (installationHistory.visible && installationHistory.serviceTypeId !== ""){
			installationHistoryReloadTimer.restart()
		}
	}

	// The page is shown again: the list may have changed while it was hidden.
	onVisibleChanged: {
		if (installationHistory.visible){
			installationHistory.scheduleReload()
		}
	}

	Timer {
		id: installationHistoryReloadTimer

		interval: 500
		repeat: false

		onTriggered: {
			installationHistory.reload()
		}
	}

	// The list is also requested periodically: the end of an installation on a service whose agent has not reported
	// the result in time is not published.
	Timer {
		id: installationHistoryRefreshTimer

		interval: installationHistory.runningCount > 0 ? installationHistory.runningRefreshInterval : installationHistory.idleRefreshInterval
		repeat: true
		running: installationHistory.visible && installationHistory.serviceTypeId !== ""

		onTriggered: {
			installationHistory.reload()
		}
	}

	// The title, with the hint on the right.
	Item {
		id: titleRow

		anchors.top: parent.top
		anchors.left: parent.left
		anchors.leftMargin: Style.marginL
		anchors.right: parent.right
		anchors.rightMargin: Style.marginL

		height: Style.controlHeightM

		BaseText {
			id: titleText

			anchors.left: parent.left
			anchors.verticalCenter: parent.verticalCenter

			text: qsTr("Installation history")
			font.family: Style.fontFamilyBold
			font.pixelSize: Style.fontSizeM
		}

		BaseText {
			anchors.left: titleText.right
			anchors.leftMargin: Style.marginL
			anchors.right: parent.right
			anchors.verticalCenter: parent.verticalCenter

			horizontalAlignment: Text.AlignRight
			text: qsTr("Double-click an installation to follow it. The installations of the last 24 hours are kept until the server is restarted.")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
			elide: Text.ElideRight
		}
	}

	// The headers of the columns
	Row {
		id: headerRow

		anchors.top: titleRow.bottom
		anchors.left: parent.left
		anchors.leftMargin: Style.marginL + Style.marginS
		anchors.right: parent.right
		anchors.rightMargin: Style.marginL

		height: Style.controlHeightS

		BaseText {
			width: installationHistory.startTimeColumnWidth
			anchors.verticalCenter: parent.verticalCenter

			text: qsTr("Started")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
			elide: Text.ElideRight
		}

		BaseText {
			width: installationHistory.versionColumnWidth
			anchors.verticalCenter: parent.verticalCenter

			text: qsTr("Version")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
			elide: Text.ElideRight
		}

		BaseText {
			width: installationHistory.operatingSystemColumnWidth
			anchors.verticalCenter: parent.verticalCenter

			visible: installationHistory.showOperatingSystem
			text: qsTr("Operating system")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
			elide: Text.ElideRight
		}

		BaseText {
			width: installationHistory.startedByColumnWidth
			anchors.verticalCenter: parent.verticalCenter

			text: qsTr("Started by")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
			elide: Text.ElideRight
		}

		BaseText {
			width: installationHistory.servicesColumnWidth
			anchors.verticalCenter: parent.verticalCenter

			text: qsTr("Services")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
			elide: Text.ElideRight
		}

		BaseText {
			anchors.verticalCenter: parent.verticalCenter

			text: qsTr("Result")
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
		}
	}

	Rectangle {
		id: listFrame

		anchors.top: headerRow.bottom
		anchors.left: parent.left
		anchors.leftMargin: Style.marginL
		anchors.right: parent.right
		anchors.rightMargin: Style.marginL
		anchors.bottom: parent.bottom
		anchors.bottomMargin: Style.marginM

		color: "transparent"
		radius: Style.radiusM
		border.width: 1
		border.color: Style.borderColor

		ListView {
			id: installationsList

			objectName: "ServiceVersionInstallationHistoryList"

			anchors.fill: parent
			anchors.margins: Style.marginXXS
			anchors.rightMargin: installationsScrollbar.visible ? installationsScrollbar.width + Style.marginS : Style.marginXXS

			clip: true
			boundsBehavior: Flickable.StopAtBounds
			model: installationHistory.installationsModel

			delegate: Item {
				id: installationRow

				width: installationsList.width
				height: installationHistory.rowHeight

				Rectangle {
					anchors.fill: parent

					radius: Style.radiusS
					color: installationMouseArea.containsMouse ? Style.hover : "transparent"
				}

				Row {
					anchors.left: parent.left
					anchors.leftMargin: Style.marginS - Style.marginXXS
					anchors.right: parent.right
					anchors.verticalCenter: parent.verticalCenter

					BaseText {
						width: installationHistory.startTimeColumnWidth
						anchors.verticalCenter: parent.verticalCenter

						text: installationHistory.formatStartTime(model.startTime)
						font.pixelSize: Style.fontSizeM
						elide: Text.ElideRight
					}

					BaseText {
						width: installationHistory.versionColumnWidth
						anchors.verticalCenter: parent.verticalCenter

						text: model.version
						font.pixelSize: Style.fontSizeM
						elide: Text.ElideRight
					}

					BaseText {
						width: installationHistory.operatingSystemColumnWidth
						anchors.verticalCenter: parent.verticalCenter

						visible: installationHistory.showOperatingSystem
						text: model.operatingSystem
						font.pixelSize: Style.fontSizeM
						elide: Text.ElideRight
					}

					BaseText {
						width: installationHistory.startedByColumnWidth
						anchors.verticalCenter: parent.verticalCenter

						text: installationHistory.getStartedByText(model.automatic, model.userName)
						font.pixelSize: Style.fontSizeM
						elide: Text.ElideRight
					}

					BaseText {
						width: installationHistory.servicesColumnWidth
						anchors.verticalCenter: parent.verticalCenter

						text: "" + model.serviceCount
						font.pixelSize: Style.fontSizeM
						elide: Text.ElideRight
					}

					BaseText {
						anchors.verticalCenter: parent.verticalCenter

						text: installationHistory.getResultText(model.serviceCount, model.runningCount, model.succeededCount, model.failedCount, model.cancelledCount)
						color: installationHistory.getResultColor(model.runningCount, model.failedCount, model.cancelledCount)
						font.pixelSize: Style.fontSizeM
					}
				}

				MouseArea {
					id: installationMouseArea

					anchors.fill: parent

					hoverEnabled: true
					cursorShape: Qt.PointingHandCursor

					onDoubleClicked: {
						installationHistory.installationOpened(model.installationId, model.version)
					}
				}
			}
		}

		// Shown and draggable whenever the list does not fit.
		CustomScrollbar {
			id: installationsScrollbar

			anchors.right: parent.right
			anchors.rightMargin: Style.marginXS
			anchors.top: parent.top
			anchors.topMargin: Style.marginXS
			anchors.bottom: parent.bottom
			anchors.bottomMargin: Style.marginXS

			secondSize: Style.marginS
			radius: Style.radiusS
			targetItem: installationsList
		}

		BaseText {
			anchors.centerIn: parent

			visible: installationHistory.loaded && installationHistory.installationsModel.count === 0
			text: qsTr("No installations in the last 24 hours")
			color: Style.inactiveTextColor
			font.pixelSize: Style.fontSizeM
		}
	}
}
