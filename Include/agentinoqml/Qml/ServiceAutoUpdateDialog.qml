import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtguigql 1.0
import agentinoUpdatesSdl 1.0

// "Auto-update" of the "Update" page (a click on the check box of a service): the agents of the selected operating
// system family whose services of the type the server updates on its own, each with its own time of day of the update
// (the local time of the server) and its period in days. The time and the period of the service (02:00 and every day by
// default) are the defaults of its agents; "Apply to all" gives them to all the agents. The agents are the approved
// agents of the family having a service of the type (GetServiceAutoUpdate), chosen with check boxes as in the dialog of
// "Install". "Apply" closes the dialog and reports the choice through autoUpdateApplied(); the page sends it to the
// server (SetServiceAutoUpdate). Without agents the automatic update is turned off.
Dialog {
	id: autoUpdateDialog

	width: Style.sizeHintXXL + Style.sizeHintBXS
	backgroundColor: Style.baseColor

	title: qsTr("Auto-update")

	// The service type and the operating system family the automatic update is set for
	property string serviceTypeId: ""
	property string serviceName: ""
	property string operatingSystem: ""

	// Time of day of the update and its period of the service, as chosen in the dialog: the defaults of the agents
	property int timeHours: 2
	property int timeMinutes: 0
	property int periodDays: 1
	// Time of the next update of the service, the earliest of its agents ("yyyy-MM-dd HH:mm", the local time of the
	// server); empty if the automatic update is off
	property string nextRunTime: ""

	// Items: {id, name, checked, hours, minutes, periodDays, nextRunTime}; nextRunTime is the next update of the agent
	// as the server has it, cleared once its time or period is changed in the dialog
	property ListModel agentsModel: ListModel {}
	property int checkedCount: 0
	property bool loading: false
	// The automatic update was read from the server: "Apply" sends it
	property bool loaded: false

	// Set while the "Select all" check box is updated from the list, so the update is not applied back.
	property bool updatingSelectAll: false

	// The minutes offered by the dialog: every 5 minutes
	readonly property int minuteStep: 5
	// The longest period offered by the dialog
	readonly property int maxPeriodDays: 30

	// Height of the row of an agent: its name with the next update under it
	readonly property int agentRowHeight: Style.controlHeightM + Style.fontSizeS + 2 * Style.marginS
	// The number of the agents shown without scrolling
	readonly property int visibleAgentRows: 5

	// time, periodDays: of the service ("HH:mm"); agents: [{id, time, periodDays}] of the checked agents
	signal autoUpdateApplied(string serviceTypeId, string serviceName, string operatingSystem, string time, int periodDays, var agents)

	Component.onCompleted: {
		addButton(Enums.ok, qsTr("Apply"), false)
		addButton(Enums.cancel, qsTr("Cancel"), true)

		// ModalDialogManager assigns the parameters of the dialog (the service and the family) once it is created:
		// they are not set yet here.
		Qt.callLater(autoUpdateDialog.loadAutoUpdate)
	}

	onLocalizationChanged: {
		setButtonName(Enums.ok, qsTr("Apply"))
		setButtonName(Enums.cancel, qsTr("Cancel"))
	}

	onFinished: {
		if (buttonId === Enums.ok){
			autoUpdateDialog.autoUpdateApplied(autoUpdateDialog.serviceTypeId,
											   autoUpdateDialog.serviceName !== "" ? autoUpdateDialog.serviceName : autoUpdateDialog.serviceTypeId,
											   autoUpdateDialog.operatingSystem,
											   autoUpdateDialog.formatTime(autoUpdateDialog.timeHours, autoUpdateDialog.timeMinutes),
											   autoUpdateDialog.periodDays,
											   autoUpdateDialog.getCheckedAgents())
		}
	}

	function formatTwoDigits(value){
		return value < 10 ? "0" + value : "" + value
	}

	function formatTime(hours, minutes){
		return autoUpdateDialog.formatTwoDigits(hours) + ":" + autoUpdateDialog.formatTwoDigits(minutes)
	}

	// "HH:mm" as {hours, minutes}, the minutes rounded down to the step of the dialog; defaultTime if it is not a valid
	// time of day.
	function parseTime(time, defaultTime){
		let parts = time ? String(time).split(":") : []
		let hours = parts.length === 2 ? parseInt(parts[0], 10) : NaN
		let minutes = parts.length === 2 ? parseInt(parts[1], 10) : NaN
		if (isNaN(hours) || hours < 0 || hours > 23 || isNaN(minutes) || minutes < 0 || minutes > 59){
			return defaultTime
		}

		return {"hours": hours, "minutes": minutes - minutes % autoUpdateDialog.minuteStep}
	}

	// The hours of a day as the items of a combo box.
	function fillHoursModel(model){
		for (let hours = 0; hours < 24; ++hours){
			let index = model.insertNewItem()
			model.setData("id", "" + hours, index)
			model.setData("name", autoUpdateDialog.formatTwoDigits(hours), index)
		}
	}

	// The minutes offered by the dialog (every minuteStep minutes) as the items of a combo box.
	function fillMinutesModel(model){
		for (let minutes = 0; minutes < 60; minutes += autoUpdateDialog.minuteStep){
			let index = model.insertNewItem()
			model.setData("id", "" + minutes, index)
			model.setData("name", autoUpdateDialog.formatTwoDigits(minutes), index)
		}
	}

	// The period in days within the range of the dialog; defaultPeriod if it is not set.
	function parsePeriod(periodDays, defaultPeriod){
		let period = periodDays !== undefined && periodDays !== null ? Number(periodDays) : NaN
		if (isNaN(period) || period < 1){
			return defaultPeriod
		}

		return Math.min(Math.floor(period), autoUpdateDialog.maxPeriodDays)
	}

	// The periods offered by the dialog (1 .. maxPeriodDays days) as the items of a combo box.
	function fillPeriodModel(model){
		for (let days = 1; days <= autoUpdateDialog.maxPeriodDays; ++days){
			let index = model.insertNewItem()
			model.setData("id", "" + days, index)
			model.setData("name", "" + days, index)
		}
	}

	function loadAutoUpdate(){
		autoUpdateDialog.loaded = false
		autoUpdateDialog.setButtonEnabled(Enums.ok, false)

		// The parameters of the dialog are not assigned: nothing to request.
		if (autoUpdateDialog.serviceTypeId === "" || autoUpdateDialog.operatingSystem === ""){
			autoUpdateDialog.loading = false
			return
		}

		autoUpdateDialog.loading = true

		autoUpdateRequestSender.inputParams = Gql.GqlObject("input")
		autoUpdateRequestSender.addInputParam("serviceTypeId", autoUpdateDialog.serviceTypeId)
		autoUpdateRequestSender.addInputParam("operatingSystem", autoUpdateDialog.operatingSystem)
		autoUpdateRequestSender.send()
	}

	// The automatic update as the server has it (ServiceAutoUpdate of Updates.sdl).
	function setAutoUpdate(time, periodDays, nextRunTime, enabled, agents){
		let serviceTime = autoUpdateDialog.parseTime(time, {"hours": 2, "minutes": 0})
		autoUpdateDialog.timeHours = serviceTime.hours
		autoUpdateDialog.timeMinutes = serviceTime.minutes
		autoUpdateDialog.periodDays = autoUpdateDialog.parsePeriod(periodDays, 1)

		autoUpdateDialog.nextRunTime = enabled && nextRunTime ? String(nextRunTime) : ""

		autoUpdateDialog.agentsModel.clear()

		let count = agents && agents.count !== undefined ? agents.count : 0
		for (let i = 0; i < count; ++i){
			let agent = agents.get(i).item
			if (agent && agent.m_id){
				// An agent without the automatic update has the time and the period of the service.
				let agentTime = autoUpdateDialog.parseTime(agent.m_time, serviceTime)
				let checked = agent.m_selected === true

				autoUpdateDialog.agentsModel.append({
					"id": String(agent.m_id),
					"name": agent.m_name ? String(agent.m_name) : String(agent.m_id),
					"checked": checked,
					"hours": agentTime.hours,
					"minutes": agentTime.minutes,
					"periodDays": autoUpdateDialog.parsePeriod(agent.m_periodDays, autoUpdateDialog.periodDays),
					"nextRunTime": checked && agent.m_nextRunTime ? String(agent.m_nextRunTime) : ""
				})
			}
		}

		autoUpdateDialog.loading = false
		autoUpdateDialog.loaded = true
		autoUpdateDialog.setButtonEnabled(Enums.ok, true)

		if (autoUpdateDialog.bodyItem){
			autoUpdateDialog.bodyItem.applySettings()
		}

		autoUpdateDialog.updateCheckedState()
	}

	// The checked agents with their time ("HH:mm") and period.
	function getCheckedAgents(){
		let result = []
		for (let i = 0; i < autoUpdateDialog.agentsModel.count; ++i){
			let agent = autoUpdateDialog.agentsModel.get(i)
			if (agent.checked){
				result.push({
					"id": agent.id,
					"time": autoUpdateDialog.formatTime(agent.hours, agent.minutes),
					"periodDays": agent.periodDays
				})
			}
		}

		return result
	}

	// Sets a value of the schedule of an agent (hours, minutes, periodDays); the next update shown for the agent is
	// cleared once its schedule is changed: the server sets it anew.
	function setAgentValue(index, role, value){
		if (index < 0 || index >= autoUpdateDialog.agentsModel.count || autoUpdateDialog.agentsModel.get(index)[role] === value){
			return
		}

		autoUpdateDialog.agentsModel.setProperty(index, role, value)
		autoUpdateDialog.agentsModel.setProperty(index, "nextRunTime", "")
	}

	// "Apply to all": the time and the period of the service for all the agents.
	function applyToAll(){
		for (let i = 0; i < autoUpdateDialog.agentsModel.count; ++i){
			autoUpdateDialog.setAgentValue(i, "hours", autoUpdateDialog.timeHours)
			autoUpdateDialog.setAgentValue(i, "minutes", autoUpdateDialog.timeMinutes)
			autoUpdateDialog.setAgentValue(i, "periodDays", autoUpdateDialog.periodDays)
		}
	}

	function setAgentChecked(index, checked){
		autoUpdateDialog.agentsModel.setProperty(index, "checked", checked)
		autoUpdateDialog.updateCheckedState()
	}

	function setAllChecked(checked){
		for (let i = 0; i < autoUpdateDialog.agentsModel.count; ++i){
			autoUpdateDialog.agentsModel.setProperty(i, "checked", checked)
		}

		autoUpdateDialog.updateCheckedState()
	}

	function updateCheckedState(){
		let count = 0
		for (let i = 0; i < autoUpdateDialog.agentsModel.count; ++i){
			if (autoUpdateDialog.agentsModel.get(i).checked){
				count++
			}
		}

		autoUpdateDialog.checkedCount = count

		if (autoUpdateDialog.bodyItem){
			autoUpdateDialog.bodyItem.updateSelectAll()
		}
	}

	GqlSdlRequestSender {
		id: autoUpdateRequestSender

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "GetServiceAutoUpdate"

		function getRequestedFields(){
			let payloadFields = Gql.GqlObject("payload")
			payloadFields.InsertField("enabled")
			payloadFields.InsertField("time")
			payloadFields.InsertField("periodDays")
			payloadFields.InsertField("nextRunTime")

			let agentsFields = Gql.GqlObject("agents")
			agentsFields.InsertField("id")
			agentsFields.InsertField("name")
			agentsFields.InsertField("selected")
			agentsFields.InsertField("time")
			agentsFields.InsertField("periodDays")
			agentsFields.InsertField("nextRunTime")
			payloadFields.InsertFieldObject(agentsFields)

			return payloadFields
		}

		sdlObjectComp: Component {
			ServiceAutoUpdate {
				onFinished: {
					autoUpdateDialog.setAutoUpdate(m_time, m_periodDays, m_nextRunTime, m_enabled === true, hasAgents() ? m_agents : null)
				}
			}
		}

		// status -1 = error: nothing can be applied.
		onFinished: {
			if (status < 0){
				autoUpdateDialog.loading = false
			}
		}
	}

	contentComp: Component {
		Item {
			id: dialogBody

			width: autoUpdateDialog.width
			height: settingsRow.height + nextRunText.height + selectAllRow.height + listFrame.height + 3 * Style.marginM + Style.marginS + Style.marginL

			// The time and the period of the service from the dialog: the combo boxes assign their currentIndex on a choice,
			// which would break a binding, so they are set here.
			function applySettings(){
				hoursComboBox.currentIndex = autoUpdateDialog.timeHours
				minutesComboBox.currentIndex = Math.floor(autoUpdateDialog.timeMinutes / autoUpdateDialog.minuteStep)
				servicePeriodComboBox.currentIndex = autoUpdateDialog.periodDays - 1
			}

			function updateSelectAll(){
				let total = autoUpdateDialog.agentsModel.count
				let state = autoUpdateDialog.checkedCount === 0 ? Qt.Unchecked
						  : autoUpdateDialog.checkedCount === total ? Qt.Checked : Qt.PartiallyChecked

				autoUpdateDialog.updatingSelectAll = true
				selectAllCheckBox.checkState = state
				autoUpdateDialog.updatingSelectAll = false
			}

			Component.onCompleted: {
				dialogBody.updateSelectAll()
			}

			// The service, then the time of day of the update and the period of the service, the defaults of its agents.
			Item {
				id: settingsRow

				anchors.top: parent.top
				anchors.topMargin: Style.marginM
				anchors.left: parent.left
				anchors.leftMargin: Style.marginL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginL

				height: Style.controlHeightM

				BaseText {
					id: serviceNameText

					anchors.left: parent.left
					anchors.right: settingsControls.left
					anchors.rightMargin: Style.marginM
					anchors.verticalCenter: parent.verticalCenter

					text: autoUpdateDialog.serviceName !== "" ? autoUpdateDialog.serviceName : autoUpdateDialog.serviceTypeId
					font.family: Style.fontFamilyBold
					font.pixelSize: Style.fontSizeM
					elide: Text.ElideRight
				}

				Row {
					id: settingsControls

					anchors.right: parent.right
					anchors.verticalCenter: parent.verticalCenter

					spacing: Style.marginS

					BaseText {
						anchors.verticalCenter: parent.verticalCenter

						text: qsTr("Time")
						color: Style.subtitleColor
						font.pixelSize: Style.fontSizeM
					}

					ComboBox {
						id: hoursComboBox

						objectName: "AutoUpdateHoursCombo"

						anchors.verticalCenter: parent.verticalCenter

						width: Style.sizeHintBXS * 0.65
						height: Style.controlHeightM

						changeable: autoUpdateDialog.loaded
						model: TreeItemModel {}

						Component.onCompleted: {
							autoUpdateDialog.fillHoursModel(hoursComboBox.model)
							hoursComboBox.currentIndex = autoUpdateDialog.timeHours
						}

						onCurrentIndexChanged: {
							if (hoursComboBox.currentIndex >= 0){
								autoUpdateDialog.timeHours = hoursComboBox.currentIndex
							}
						}
					}

					BaseText {
						anchors.verticalCenter: parent.verticalCenter

						text: ":"
						font.pixelSize: Style.fontSizeM
					}

					ComboBox {
						id: minutesComboBox

						objectName: "AutoUpdateMinutesCombo"

						anchors.verticalCenter: parent.verticalCenter

						width: Style.sizeHintBXS * 0.65
						height: Style.controlHeightM

						changeable: autoUpdateDialog.loaded
						model: TreeItemModel {}

						Component.onCompleted: {
							autoUpdateDialog.fillMinutesModel(minutesComboBox.model)
							minutesComboBox.currentIndex = Math.floor(autoUpdateDialog.timeMinutes / autoUpdateDialog.minuteStep)
						}

						onCurrentIndexChanged: {
							if (minutesComboBox.currentIndex >= 0){
								autoUpdateDialog.timeMinutes = minutesComboBox.currentIndex * autoUpdateDialog.minuteStep
							}
						}
					}

					Item {
						width: Style.marginM
						height: 1
					}

					BaseText {
						anchors.verticalCenter: parent.verticalCenter

						text: qsTr("Period, days")
						color: Style.subtitleColor
						font.pixelSize: Style.fontSizeM
					}

					ComboBox {
						id: servicePeriodComboBox

						objectName: "AutoUpdatePeriodCombo"

						anchors.verticalCenter: parent.verticalCenter

						width: Style.sizeHintBXS * 0.65
						height: Style.controlHeightM

						changeable: autoUpdateDialog.loaded
						model: TreeItemModel {}

						Component.onCompleted: {
							autoUpdateDialog.fillPeriodModel(servicePeriodComboBox.model)
							servicePeriodComboBox.currentIndex = autoUpdateDialog.periodDays - 1
						}

						onCurrentIndexChanged: {
							if (servicePeriodComboBox.currentIndex >= 0){
								autoUpdateDialog.periodDays = servicePeriodComboBox.currentIndex + 1
							}
						}
					}

					Item {
						width: Style.marginM
						height: 1
					}

					Button {
						id: applyToAllButton

						objectName: "AutoUpdateApplyToAllButton"

						anchors.verticalCenter: parent.verticalCenter

						height: Style.controlHeightM

						text: qsTr("Apply to all")
						enabled: autoUpdateDialog.loaded && autoUpdateDialog.agentsModel.count > 0

						onClicked: {
							autoUpdateDialog.applyToAll()
						}
					}
				}
			}

			// When the next update is made, or what the server does at the time.
			BaseText {
				id: nextRunText

				anchors.top: settingsRow.bottom
				anchors.topMargin: Style.marginM
				anchors.left: parent.left
				anchors.leftMargin: Style.marginL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginL

				text: autoUpdateDialog.nextRunTime !== ""
					  ? qsTr("Next update: %1 (server time)").arg(autoUpdateDialog.nextRunTime)
					  : qsTr("At this time (server time) the server installs the latest approved version of the service added for %1 on the selected agents running an older version.").arg(autoUpdateDialog.operatingSystem === "Other" ? qsTr("Other") : autoUpdateDialog.operatingSystem)
				color: Style.subtitleColor
				font.pixelSize: Style.fontSizeS
				wrapMode: Text.WordWrap
			}

			// "Select all" with the number of the checked agents on the right.
			Item {
				id: selectAllRow

				anchors.top: nextRunText.bottom
				anchors.topMargin: Style.marginM
				anchors.left: parent.left
				anchors.leftMargin: Style.marginL
				anchors.right: parent.right
				anchors.rightMargin: Style.marginL

				height: Style.controlHeightM

				CheckBox {
					id: selectAllCheckBox

					objectName: "AutoUpdateSelectAllCheckBox"

					anchors.left: parent.left
					anchors.verticalCenter: parent.verticalCenter

					text: qsTr("Select all")
					isActive: autoUpdateDialog.agentsModel.count > 0

					onCheckStateChanged: {
						if (autoUpdateDialog.updatingSelectAll){
							return
						}

						// A click on the partially checked box checks it (CheckBox.nextCheckState).
						autoUpdateDialog.setAllChecked(selectAllCheckBox.checkState === Qt.Checked)
					}
				}

				BaseText {
					anchors.right: parent.right
					anchors.verticalCenter: parent.verticalCenter

					visible: autoUpdateDialog.agentsModel.count > 0
					text: qsTr("%1 of %2 selected").arg(autoUpdateDialog.checkedCount).arg(autoUpdateDialog.agentsModel.count)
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

				// Up to visibleAgentRows agents without scrolling
				height: Math.max(1, Math.min(autoUpdateDialog.agentsModel.count, autoUpdateDialog.visibleAgentRows)) * autoUpdateDialog.agentRowHeight + 2 * Style.marginXS

				// The margin of the list on the right: the frame and the scroll bar when it is shown
				readonly property int listRightMargin: agentsScrollbar.visible ? agentsScrollbar.width + Style.marginS : Style.marginXS

				color: "transparent"
				radius: Style.radiusM
				border.width: 1
				border.color: Style.borderColor

				ListView {
					id: agentsList

					objectName: "AutoUpdateAgentsList"

					anchors.fill: parent
					anchors.margins: Style.marginXS
					anchors.rightMargin: listFrame.listRightMargin

					clip: true
					boundsBehavior: Flickable.StopAtBounds
					model: autoUpdateDialog.agentsModel

					// An agent: its check box with the name and the next update, its time of day and its period.
					delegate: Item {
						id: agentRow

						width: agentsList.width
						height: autoUpdateDialog.agentRowHeight

						// A click on the check box assigns its checkState, and the combo boxes assign their currentIndex on a
						// choice, which would break a binding to the model; they are set from the model here instead, so
						// "Select all" and "Apply to all" keep updating the row.
						property bool rowChecked: model.checked
						property int rowHours: model.hours
						property int rowMinutes: model.minutes
						property int rowPeriodDays: model.periodDays

						onRowCheckedChanged: {
							agentCheckBox.checkState = agentRow.rowChecked ? Qt.Checked : Qt.Unchecked
						}

						onRowHoursChanged: {
							agentHoursComboBox.currentIndex = agentRow.rowHours
						}

						onRowMinutesChanged: {
							agentMinutesComboBox.currentIndex = Math.floor(agentRow.rowMinutes / autoUpdateDialog.minuteStep)
						}

						onRowPeriodDaysChanged: {
							agentPeriodComboBox.currentIndex = agentRow.rowPeriodDays - 1
						}

						Component.onCompleted: {
							agentCheckBox.checkState = agentRow.rowChecked ? Qt.Checked : Qt.Unchecked
						}

						Rectangle {
							anchors.fill: parent

							radius: Style.radiusS
							color: agentMouseArea.containsMouse ? Style.hover : "transparent"
						}

						// The whole row on the left of the schedule toggles the agent, not only the check box with its text.
						MouseArea {
							id: agentMouseArea

							anchors.left: parent.left
							anchors.top: parent.top
							anchors.bottom: parent.bottom
							anchors.right: agentSchedule.left

							hoverEnabled: true
							cursorShape: Qt.PointingHandCursor

							onClicked: {
								autoUpdateDialog.setAgentChecked(model.index, !model.checked)
							}
						}

						Column {
							anchors.left: parent.left
							anchors.leftMargin: Style.marginS
							anchors.right: agentSchedule.left
							anchors.rightMargin: Style.marginM
							anchors.verticalCenter: parent.verticalCenter

							spacing: Style.marginXS

							CheckBox {
								id: agentCheckBox

								objectName: "AutoUpdateAgentCheckBox"

								text: model.name

								onCheckStateChanged: {
									let checked = agentCheckBox.checkState === Qt.Checked
									if (checked !== agentRow.rowChecked){
										autoUpdateDialog.setAgentChecked(model.index, checked)
									}
								}
							}

							BaseText {
								width: parent.width

								visible: model.checked && model.nextRunTime !== ""
								text: qsTr("Next update: %1 (server time)").arg(model.nextRunTime)
								color: Style.subtitleColor
								font.pixelSize: Style.fontSizeS
								elide: Text.ElideRight
							}
						}

						Row {
							id: agentSchedule

							// Exactly under the time and the period of the service: the frame and the list have the right edge of
							// the row of the service, the schedule of the service is followed by a spacing, a gap (marginM),
							// a spacing and "Apply to all".
							anchors.right: parent.right
							anchors.rightMargin: 2 * Style.marginS + Style.marginM + applyToAllButton.width - listFrame.listRightMargin
							anchors.verticalCenter: parent.verticalCenter

							spacing: Style.marginS

							BaseText {
								anchors.verticalCenter: parent.verticalCenter

								text: qsTr("Time")
								color: Style.subtitleColor
								font.pixelSize: Style.fontSizeM
							}

							ComboBox {
								id: agentHoursComboBox

								objectName: "AutoUpdateAgentHoursCombo"

								anchors.verticalCenter: parent.verticalCenter

								width: Style.sizeHintBXS * 0.65
								height: Style.controlHeightM

								model: TreeItemModel {}

								Component.onCompleted: {
									autoUpdateDialog.fillHoursModel(agentHoursComboBox.model)
									agentHoursComboBox.currentIndex = agentRow.rowHours
								}

								onCurrentIndexChanged: {
									if (agentHoursComboBox.currentIndex >= 0){
										autoUpdateDialog.setAgentValue(model.index, "hours", agentHoursComboBox.currentIndex)
									}
								}
							}

							BaseText {
								anchors.verticalCenter: parent.verticalCenter

								text: ":"
								font.pixelSize: Style.fontSizeM
							}

							ComboBox {
								id: agentMinutesComboBox

								objectName: "AutoUpdateAgentMinutesCombo"

								anchors.verticalCenter: parent.verticalCenter

								width: Style.sizeHintBXS * 0.65
								height: Style.controlHeightM

								model: TreeItemModel {}

								Component.onCompleted: {
									autoUpdateDialog.fillMinutesModel(agentMinutesComboBox.model)
									agentMinutesComboBox.currentIndex = Math.floor(agentRow.rowMinutes / autoUpdateDialog.minuteStep)
								}

								onCurrentIndexChanged: {
									if (agentMinutesComboBox.currentIndex >= 0){
										autoUpdateDialog.setAgentValue(model.index, "minutes", agentMinutesComboBox.currentIndex * autoUpdateDialog.minuteStep)
									}
								}
							}

							Item {
								width: Style.marginM
								height: 1
							}

							BaseText {
								anchors.verticalCenter: parent.verticalCenter

								text: qsTr("Period, days")
								color: Style.subtitleColor
								font.pixelSize: Style.fontSizeM
							}

							ComboBox {
								id: agentPeriodComboBox

								objectName: "AutoUpdateAgentPeriodCombo"

								anchors.verticalCenter: parent.verticalCenter

								width: Style.sizeHintBXS * 0.65
								height: Style.controlHeightM

								model: TreeItemModel {}

								Component.onCompleted: {
									autoUpdateDialog.fillPeriodModel(agentPeriodComboBox.model)
									agentPeriodComboBox.currentIndex = agentRow.rowPeriodDays - 1
								}

								onCurrentIndexChanged: {
									if (agentPeriodComboBox.currentIndex >= 0){
										autoUpdateDialog.setAgentValue(model.index, "periodDays", agentPeriodComboBox.currentIndex + 1)
									}
								}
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

					visible: !autoUpdateDialog.loading && autoUpdateDialog.agentsModel.count === 0
					text: qsTr("No approved agents with this service")
					color: Style.inactiveTextColor
					font.pixelSize: Style.fontSizeM
				}

				BaseText {
					anchors.centerIn: parent

					visible: autoUpdateDialog.loading
					text: qsTr("Loading...")
					color: Style.inactiveTextColor
					font.pixelSize: Style.fontSizeM
				}
			}
		}
	}
}
