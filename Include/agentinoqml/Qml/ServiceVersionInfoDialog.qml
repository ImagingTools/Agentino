import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0

// Window of a version of a service, opened by a double click on a row of the versions page
// (ServiceVersionsView.qml). It is a little smaller than the window of the application and shows the data the
// panel of the page holds for the version (ServiceVersionInfoPanel, the source of the data): the agents the
// version is installed on and the information of the version from the file version.info of its archive -
// with the dependencies ("Depends on", "Used by") and the changes, which the panel leaves out - with the
// titles emphasized and the items grouped (ServiceVersionManifestView). The content scrolls.
Dialog {
	id: infoDialog

	objectName: "ServiceVersionInfoDialog"

	// A little smaller than the window of the application
	width: Math.max(Style.sizeHintM, Math.round(ModalDialogManager.activeView.width * 0.9))
	height: Math.max(Style.sizeHintS, Math.round(ModalDialogManager.activeView.height * 0.9))

	backgroundColor: Style.baseColor

	title: infoDialog.versionName !== "" ? qsTr("Version %1").arg(infoDialog.versionName) : qsTr("Version")

	// Shown in the title, e.g. "1.0.0.513"
	property string versionName: ""

	// The panel of the versions page holding the data of the version (agents, information of the version);
	// the window follows it while the data are loaded
	property var infoPanel: null

	readonly property var agentNames: infoDialog.infoPanel ? infoDialog.infoPanel.agentNames : []
	readonly property bool agentsLoading: infoDialog.infoPanel ? infoDialog.infoPanel.agentsLoading : false

	Component.onCompleted: {
		addButton(Enums.close, qsTr("Close"), true)
	}

	onLocalizationChanged: {
		setButtonName(Enums.close, qsTr("Close"))
	}

	contentComp: Component {
		Item {
			id: dialogBody

			width: infoDialog.width
			// The title bar and the buttons take the rest of the window.
			height: Math.max(Style.sizeHintBXS, infoDialog.height - 3 * Style.controlHeightM - 2 * Style.marginXL)

			Flickable {
				id: bodyFlickable

				anchors.fill: parent
				anchors.leftMargin: Style.marginXL
				anchors.rightMargin: bodyScrollbar.visible ? bodyScrollbar.width + Style.marginS : Style.marginXL
				anchors.topMargin: Style.marginM

				clip: true
				contentWidth: width
				contentHeight: bodyColumn.height + Style.marginM
				boundsBehavior: Flickable.StopAtBounds

				Column {
					id: bodyColumn

					width: bodyFlickable.width
					spacing: Style.spacingL

					BaseText {
						width: parent.width
						text: qsTr("Agents")
						elide: Text.ElideRight
						color: Style.textColor
						font.family: Style.fontFamilyBold
						font.bold: true
						font.pixelSize: Style.fontSizeL
					}

					BaseText {
						width: parent.width
						visible: infoDialog.agentsLoading || infoDialog.agentNames.length === 0
						text: infoDialog.agentsLoading ? qsTr("Loading...") : qsTr("The version is not installed on any agent")
						wrapMode: Text.WordWrap
						color: Style.subtitleColor
						font.pixelSize: Style.fontSizeM
					}

					// The agents in columns: the window is wide.
					Flow {
						width: parent.width
						visible: !infoDialog.agentsLoading && infoDialog.agentNames.length > 0
						spacing: Style.spacingM

						Repeater {
							model: infoDialog.agentsLoading ? [] : infoDialog.agentNames

							delegate: BaseText {
								width: Math.min(bodyColumn.width, Style.sizeHintXS)
								text: modelData
								elide: Text.ElideRight
								color: Style.textColor
								font.pixelSize: Style.fontSizeM
							}
						}
					}

					Rectangle {
						width: parent.width
						height: 1
						color: Style.borderColor
					}

					BaseText {
						width: parent.width
						text: qsTr("Version information")
						elide: Text.ElideRight
						color: Style.textColor
						font.family: Style.fontFamilyBold
						font.bold: true
						font.pixelSize: Style.fontSizeL
					}

					ServiceVersionManifestView {
						width: parent.width

						manifest: infoDialog.infoPanel ? infoDialog.infoPanel.manifest : null
						loading: infoDialog.infoPanel ? infoDialog.infoPanel.manifestLoading : false
						errorText: infoDialog.infoPanel ? infoDialog.infoPanel.manifestError : ""

						titleFontSize: Style.fontSizeM
						valueFontSize: Style.fontSizeM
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
	}
}
