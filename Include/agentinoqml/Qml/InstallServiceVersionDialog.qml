import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtguigql 1.0
import agentinoAgentsSdl 1.0
import agentinoUpdatesSdl 1.0

// "Install" command of the versions page of a service (ServiceVersionsView.qml): the approved agents
// to install the selected version on, chosen with check boxes. "Select all" checks or unchecks every
// agent and is partially checked while only some are. The "Install" button closes the dialog and
// reports the choice through installConfirmed(); the page sends it to the server (InstallServiceVersion).
// The current version of the service of the type on each agent is shown opposite its name
// (AgentServiceVersionsList): "No service" if the agent has no service of the type.
Dialog {
	id: installDialog

	width: Style.sizeHintL
	backgroundColor: Style.baseColor

	title: installDialog.versionName !== ""
		   ? qsTr("Install version %1").arg(installDialog.versionName)
		   : qsTr("Install version")

	// IDs of the service versions to install
	property var versionIds: []
	// Shown in the title, e.g. "1.0.0.513"
	property string versionName: ""
	// The service type of the version: the current versions of its services on the agents are shown.
	property string serviceTypeId: ""

	// The current versions of the services of the type on the agents: agent ID -> versions, e.g.
	// {"agent1": ["1.0.0.512"]}; null until they are received.
	property var agentVersions: null

	// Items: {id, name, checked, version} (version: the text of the current version of the service, see getVersionText)
	property ListModel agentsModel: ListModel {}
	property int checkedCount: 0
	property bool loading: false

	// Set while the "Select all" check box is updated from the list, so the update is not applied back.
	property bool updatingSelectAll: false

	signal installConfirmed(var versionIds, var agentIds)

	Component.onCompleted: {
		addButton(Enums.ok, qsTr("Install"), false)
		addButton(Enums.cancel, qsTr("Cancel"), true)

		installDialog.loadAgents()
	}

	// The parameters of the dialog are set after its creation (ModalDialogManager.openDialog).
	onServiceTypeIdChanged: {
		installDialog.loadAgentVersions(installDialog.serviceTypeId)
	}

	onLocalizationChanged: {
		setButtonName(Enums.ok, qsTr("Install"))
		setButtonName(Enums.cancel, qsTr("Cancel"))
	}

	onFinished: {
		if (buttonId === Enums.ok){
			installDialog.installConfirmed(installDialog.versionIds, installDialog.getCheckedAgentIds())
		}
	}

	function loadAgents(){
		installDialog.loading = true
		agentsRequestSender.inputParams = Gql.GqlObject("input")
		agentsRequestSender.addInputParam("status", "Approved")
		agentsRequestSender.send()
	}

	function loadAgentVersions(serviceTypeId){
		installDialog.agentVersions = null
		if (serviceTypeId === ""){
			return
		}

		agentVersionsInput.m_serviceTypeId = serviceTypeId
		agentVersionsRequestSender.send(agentVersionsInput)
	}

	function setAgentVersions(items){
		let versions = {}
		let count = items && items.count !== undefined ? items.count : 0
		for (let i = 0; i < count; ++i){
			let item = items.get(i).item
			if (!item || !item.m_agentId){
				continue
			}

			let agentId = String(item.m_agentId)
			if (!versions[agentId]){
				versions[agentId] = []
			}

			versions[agentId].push(item.m_version ? String(item.m_version) : "")
		}

		installDialog.agentVersions = versions

		for (let j = 0; j < installDialog.agentsModel.count; ++j){
			installDialog.agentsModel.setProperty(j, "version", installDialog.getVersionText(installDialog.agentsModel.get(j).id))
		}
	}

	// The current version of the service of the type on the agent: several different ones (several services of
	// the type on the agent) are listed; empty while the versions are not received.
	function getVersionText(agentId){
		if (!installDialog.agentVersions){
			return ""
		}

		let versions = installDialog.agentVersions[agentId]
		if (!versions || versions.length === 0){
			return qsTr("No service")
		}

		let result = []
		for (let i = 0; i < versions.length; ++i){
			let version = versions[i] !== "" ? versions[i] : qsTr("Unknown version")
			if (result.indexOf(version) < 0){
				result.push(version)
			}
		}

		return result.join(", ")
	}

	function setAgents(items){
		installDialog.agentsModel.clear()

		let agents = []
		let count = items && items.count !== undefined ? items.count : 0
		for (let i = 0; i < count; ++i){
			let item = items.get(i).item
			if (item && item.m_id){
				agents.push({"id": String(item.m_id), "name": item.m_name ? String(item.m_name) : String(item.m_id), "checked": false, "version": ""})
			}
		}

		agents.sort(function(a, b){ return a.name.localeCompare(b.name) })
		for (let j = 0; j < agents.length; ++j){
			agents[j].version = installDialog.getVersionText(agents[j].id)
			installDialog.agentsModel.append(agents[j])
		}

		installDialog.updateCheckedState()
	}

	function getCheckedAgentIds(){
		let result = []
		for (let i = 0; i < installDialog.agentsModel.count; ++i){
			if (installDialog.agentsModel.get(i).checked){
				result.push(installDialog.agentsModel.get(i).id)
			}
		}

		return result
	}

	function setAgentChecked(index, checked){
		installDialog.agentsModel.setProperty(index, "checked", checked)
		installDialog.updateCheckedState()
	}

	function setAllChecked(checked){
		for (let i = 0; i < installDialog.agentsModel.count; ++i){
			installDialog.agentsModel.setProperty(i, "checked", checked)
		}

		installDialog.updateCheckedState()
	}

	function updateCheckedState(){
		let count = 0
		for (let i = 0; i < installDialog.agentsModel.count; ++i){
			if (installDialog.agentsModel.get(i).checked){
				count++
			}
		}

		installDialog.checkedCount = count
		installDialog.setButtonEnabled(Enums.ok, count > 0)

		if (installDialog.bodyItem){
			installDialog.bodyItem.updateSelectAll()
		}
	}

	GqlSdlRequestSender {
		id: agentsRequestSender

		// Wire name (same as AgentinoAgentsSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "AgentsList"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")

			let itemsFields = Gql.GqlObject("items")
			itemsFields.InsertField("id")
			itemsFields.InsertField("name")
			payloadFields.InsertFieldObject(itemsFields)

			return payloadFields
		}

		sdlObjectComp: Component {
			AgentListPayload {
				onFinished: {
					installDialog.loading = false
					installDialog.setAgents(hasItems() ? m_items : null)
				}
			}
		}

		onFinished: {
			if (status < 0){
				installDialog.loading = false
			}
		}
	}

	property AgentServiceVersionListInput agentVersionsInput: AgentServiceVersionListInput {}

	GqlSdlRequestSender {
		id: agentVersionsRequestSender

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "AgentServiceVersionsList"

		sdlObjectComp: Component {
			AgentServiceVersionList {
				onFinished: {
					installDialog.setAgentVersions(hasItems() ? m_items : null)
				}
			}
		}
	}

	contentComp: Component {
		Item {
			id: dialogBody

			width: installDialog.width
			height: Style.sizeHintXS + selectAllRow.height + Style.marginL

			function updateSelectAll(){
				let total = installDialog.agentsModel.count
				let state = installDialog.checkedCount === 0 ? Qt.Unchecked
						  : installDialog.checkedCount === total ? Qt.Checked : Qt.PartiallyChecked

				installDialog.updatingSelectAll = true
				selectAllCheckBox.checkState = state
				installDialog.updatingSelectAll = false
			}

			Component.onCompleted: {
				dialogBody.updateSelectAll()
			}

			// "Select all" with the number of the checked agents on the right.
			Item {
				id: selectAllRow

				anchors.top: parent.top
				anchors.topMargin: Style.marginM
				anchors.left: parent.left
				anchors.leftMargin: Style.marginL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginL

				height: Style.controlHeightM

				CheckBox {
					id: selectAllCheckBox

					objectName: "InstallSelectAllCheckBox"

					anchors.left: parent.left
					anchors.verticalCenter: parent.verticalCenter

					text: qsTr("Select all")
					isActive: installDialog.agentsModel.count > 0

					onCheckStateChanged: {
						if (installDialog.updatingSelectAll){
							return
						}

						// A click on the partially checked box checks it (CheckBox.nextCheckState).
						installDialog.setAllChecked(selectAllCheckBox.checkState === Qt.Checked)
					}
				}

				BaseText {
					anchors.right: parent.right
					anchors.verticalCenter: parent.verticalCenter

					visible: installDialog.agentsModel.count > 0
					text: qsTr("%1 of %2 selected").arg(installDialog.checkedCount).arg(installDialog.agentsModel.count)
					color: Style.subtitleColor
					font.pixelSize: Style.fontSizeS
				}
			}

			Rectangle {
				id: listFrame

				anchors.top: selectAllRow.bottom
				anchors.topMargin: Style.marginS
				anchors.left: parent.left
				anchors.leftMargin: Style.marginL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginL
				anchors.bottom: parent.bottom

				color: "transparent"
				radius: Style.radiusM
				border.width: 1
				border.color: Style.borderColor

				ListView {
					id: agentsList

					objectName: "InstallAgentsList"

					anchors.fill: parent
					anchors.margins: Style.marginXS
					anchors.rightMargin: agentsScrollbar.visible ? agentsScrollbar.width + Style.marginS : Style.marginXS

					clip: true
					boundsBehavior: Flickable.StopAtBounds
					model: installDialog.agentsModel

					delegate: Item {
						id: agentRow

						width: agentsList.width
						height: Style.controlHeightM

						// A click on the check box assigns its checkState, which would break a binding to the model;
						// the state is set from the model here instead, so "Select all" keeps updating the row.
						property bool rowChecked: model.checked

						onRowCheckedChanged: {
							agentCheckBox.checkState = agentRow.rowChecked ? Qt.Checked : Qt.Unchecked
						}

						Component.onCompleted: {
							agentCheckBox.checkState = agentRow.rowChecked ? Qt.Checked : Qt.Unchecked
						}

						Rectangle {
							anchors.fill: parent

							radius: Style.radiusS
							color: agentMouseArea.containsMouse ? Style.hover : "transparent"
						}

						CheckBox {
							id: agentCheckBox

							objectName: "InstallAgentCheckBox"

							anchors.left: parent.left
							anchors.leftMargin: Style.marginS
							anchors.verticalCenter: parent.verticalCenter

							text: model.name

							onCheckStateChanged: {
								let checked = agentCheckBox.checkState === Qt.Checked
								if (checked !== agentRow.rowChecked){
									installDialog.setAgentChecked(model.index, checked)
								}
							}
						}

						// The current version of the service on the agent.
						BaseText {
							id: agentVersionText

							objectName: "InstallAgentVersionText"

							anchors.right: parent.right
							anchors.rightMargin: Style.marginS
							anchors.verticalCenter: parent.verticalCenter

							text: model.version
							color: Style.subtitleColor
							font.pixelSize: Style.fontSizeS
						}

						// The whole row toggles the agent, not only the check box with its text.
						MouseArea {
							id: agentMouseArea

							anchors.fill: parent
							z: -1

							hoverEnabled: true
							cursorShape: Qt.PointingHandCursor

							onClicked: {
								installDialog.setAgentChecked(model.index, !model.checked)
							}
						}
					}
				}

				// Shown and draggable whenever the list does not fit.
				CustomScrollbar {
					id: agentsScrollbar

					anchors.right: parent.right
					anchors.rightMargin: Style.marginXS
					anchors.top: parent.top
					anchors.topMargin: Style.marginXS
					anchors.bottom: parent.bottom
					anchors.bottomMargin: Style.marginXS

					secondSize: Style.marginS
					radius: Style.radiusS
					targetItem: agentsList
				}

				BaseText {
					anchors.centerIn: parent

					visible: !installDialog.loading && installDialog.agentsModel.count === 0
					text: qsTr("No approved agents")
					color: Style.inactiveTextColor
					font.pixelSize: Style.fontSizeM
				}

				BaseText {
					anchors.centerIn: parent

					visible: installDialog.loading
					text: qsTr("Loading...")
					color: Style.inactiveTextColor
					font.pixelSize: Style.fontSizeM
				}
			}
		}
	}
}
