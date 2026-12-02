import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0

// Panel on the right of the versions page (ServiceVersionsView.qml) for the selected version: the agents the
// version is installed on (the meta info of the version, GetElementMetaInfo) and below them the information
// of the version from the file version.info of its archive (GetServiceVersionManifest, shown grouped by
// ServiceVersionManifestView). Many agents take half of the height of the panel at most, their list scrolls;
// the information of the version scrolls as well. The panel leaves out the dependencies ("Depends on", "Used
// by") and the changes: the window of a version (ServiceVersionInfoDialog, a double click on a row) shows the
// data of this panel with them.
Rectangle {
	id: infoPanel

	objectName: "ServiceVersionInfoPanel"

	color: Style.baseColor
	clip: true

	// One version is selected
	property bool contentVisible: false

	// ID of the version the data belong to
	property string versionId: ""

	// Names of the agents the version is installed on
	property var agentNames: []
	property bool agentsLoading: false

	// The information of the version (see ServiceVersionManifestView.manifest); null while it is loaded or
	// could not be loaded
	property var manifest: null
	property bool manifestLoading: false
	// Why the information could not be requested
	property string manifestError: ""

	readonly property int contentMargin: Style.marginM

	BaseText {
		anchors.fill: parent
		anchors.margins: infoPanel.contentMargin

		visible: !infoPanel.contentVisible

		text: qsTr("Select a version to see the agents it is installed on")
		color: Style.textColor
		font.pixelSize: Style.fontSizeM
		wrapMode: Text.WordWrap
	}

	Item {
		id: content

		anchors.fill: parent
		visible: infoPanel.contentVisible

		BaseText {
			id: agentsTitle

			anchors.top: parent.top
			anchors.topMargin: infoPanel.contentMargin
			anchors.left: parent.left
			anchors.leftMargin: infoPanel.contentMargin
			anchors.right: parent.right
			anchors.rightMargin: infoPanel.contentMargin

			text: qsTr("Agents")
			elide: Text.ElideRight
			color: Style.textColor
			font.family: Style.fontFamilyBold
			font.bold: true
			font.pixelSize: Style.fontSizeM
		}

		BaseText {
			id: agentsStateText

			anchors.top: agentsTitle.bottom
			anchors.topMargin: Style.spacingM
			anchors.left: agentsTitle.left
			anchors.right: agentsTitle.right

			visible: infoPanel.agentsLoading || infoPanel.agentNames.length === 0
			height: visible ? implicitHeight : 0

			text: infoPanel.agentsLoading ? qsTr("Loading...") : qsTr("The version is not installed on any agent")
			wrapMode: Text.WordWrap
			color: Style.subtitleColor
			font.pixelSize: Style.fontSizeS
		}

		// The agents: half of the panel at most, the list scrolls.
		Item {
			id: agentsArea

			anchors.top: agentsTitle.bottom
			anchors.topMargin: Style.spacingM
			anchors.left: agentsTitle.left
			anchors.right: parent.right
			anchors.rightMargin: Style.marginS

			visible: !agentsStateText.visible

			readonly property int maxHeight: Math.max(0, infoPanel.height / 2 - agentsArea.y)

			height: visible ? Math.min(agentsList.contentHeight, agentsArea.maxHeight) : 0

			ListView {
				id: agentsList

				objectName: "ServiceVersionAgentsList"

				anchors.fill: parent
				anchors.rightMargin: agentsScrollbar.visible ? agentsScrollbar.width + Style.marginXS : infoPanel.contentMargin - Style.marginS

				clip: true
				boundsBehavior: Flickable.StopAtBounds
				spacing: Style.spacingM
				model: infoPanel.agentNames

				delegate: BaseText {
					width: agentsList.width
					text: modelData
					elide: Text.ElideRight
					color: Style.textColor
					font.pixelSize: Style.fontSizeS
				}
			}

			CustomScrollbar {
				id: agentsScrollbar

				anchors.right: parent.right
				anchors.top: parent.top
				anchors.bottom: parent.bottom

				secondSize: Style.marginS
				targetItem: agentsList
				alwaysVisible: false
			}
		}

		Rectangle {
			id: sectionSeparator

			anchors.top: agentsStateText.visible ? agentsStateText.bottom : agentsArea.bottom
			anchors.topMargin: infoPanel.contentMargin
			anchors.left: parent.left
			anchors.leftMargin: infoPanel.contentMargin
			anchors.right: parent.right
			anchors.rightMargin: infoPanel.contentMargin

			height: 1
			color: Style.borderColor
		}

		// The information of the version (version.info of its archive).
		Flickable {
			id: manifestFlickable

			anchors.top: sectionSeparator.bottom
			anchors.topMargin: infoPanel.contentMargin
			anchors.left: parent.left
			anchors.leftMargin: infoPanel.contentMargin
			anchors.right: parent.right
			anchors.rightMargin: manifestScrollbar.visible ? manifestScrollbar.width + Style.marginXS : infoPanel.contentMargin
			anchors.bottom: parent.bottom

			clip: true
			contentWidth: width
			contentHeight: manifestColumn.height + infoPanel.contentMargin
			boundsBehavior: Flickable.StopAtBounds

			Column {
				id: manifestColumn

				width: manifestFlickable.width
				spacing: Style.spacingL

				BaseText {
					width: parent.width
					text: qsTr("Version information")
					elide: Text.ElideRight
					color: Style.textColor
					font.family: Style.fontFamilyBold
					font.bold: true
					font.pixelSize: Style.fontSizeM
				}

				ServiceVersionManifestView {
					width: parent.width

					manifest: infoPanel.manifest
					loading: infoPanel.manifestLoading
					errorText: infoPanel.manifestError

					// The window of the version (a double click on a row) shows them.
					showDependencies: false
					showChanges: false
				}
			}
		}

		CustomScrollbar {
			id: manifestScrollbar

			anchors.right: parent.right
			anchors.top: manifestFlickable.top
			anchors.bottom: manifestFlickable.bottom

			secondSize: Style.marginS
			targetItem: manifestFlickable
			alwaysVisible: false
		}
	}
}
