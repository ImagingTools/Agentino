import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0

// Panel on the right of the versions page (ServiceVersionsView.qml) for the selected version: the agents the
// version is installed on (the meta info of the version, GetElementMetaInfo) and below them the information
// of the version from the file version.info of its archive (GetServiceVersionManifest). Many agents take half
// of the height of the panel at most, their list scrolls; the information of the version scrolls as well.
Rectangle {
	id: infoPanel

	objectName: "ServiceVersionInfoPanel"

	color: Style.baseColor
	clip: true

	// One version is selected
	property bool contentVisible: false

	// Names of the agents the version is installed on
	property var agentNames: []
	property bool agentsLoading: false

	// The information of the version: {archiveName, fileName, version, releaseDate, dataCompatible ("yes", "no"
	// or ""), lastCompatibleVersion, dependencies: [{service, version}], dependents: [{service, version}],
	// changes: [text], warnings: [text]}; null while it is loaded or could not be loaded
	property var manifest: null
	property bool manifestLoading: false
	// Why the information could not be requested
	property string manifestError: ""

	// Blocks of the information of the version: {title, lines, secondary}
	readonly property var manifestBlocks: infoPanel.createManifestBlocks(infoPanel.manifest)

	readonly property int contentMargin: Style.marginM

	function createReferenceLines(references){
		let lines = []
		if (!references){
			return lines
		}

		for (let i = 0; i < references.length; ++i){
			let reference = references[i]
			lines.push(reference.version !== "" ? reference.service + " ≥ " + reference.version : reference.service)
		}

		return lines
	}

	function createManifestBlocks(manifest){
		let blocks = []
		if (!manifest || manifest.archiveName === ""){
			return blocks
		}

		if (manifest.version !== ""){
			blocks.push({"title": qsTr("Version"), "lines": [manifest.version], "secondary": false})
		}

		if (manifest.releaseDate !== ""){
			blocks.push({"title": qsTr("Release date"), "lines": [manifest.releaseDate], "secondary": false})
		}

		if (manifest.dataCompatible !== ""){
			blocks.push({
				"title": qsTr("Data of the previous versions"),
				"lines": [manifest.dataCompatible === "yes" ? qsTr("Compatible") : qsTr("Not compatible")],
				"secondary": false
			})
		}

		if (manifest.lastCompatibleVersion !== ""){
			blocks.push({"title": qsTr("Last compatible version"), "lines": [manifest.lastCompatibleVersion], "secondary": false})
		}

		if (manifest.dependencies.length > 0){
			blocks.push({"title": qsTr("Depends on"), "lines": infoPanel.createReferenceLines(manifest.dependencies), "secondary": false})
		}

		if (manifest.dependents.length > 0){
			blocks.push({"title": qsTr("Used by"), "lines": infoPanel.createReferenceLines(manifest.dependents), "secondary": false})
		}

		if (manifest.changes.length > 0){
			let changeLines = []
			for (let i = 0; i < manifest.changes.length; ++i){
				changeLines.push("• " + manifest.changes[i])
			}

			blocks.push({"title": qsTr("Changes"), "lines": changeLines, "secondary": false})
		}

		if (manifest.warnings.length > 0){
			blocks.push({"title": qsTr("Problems of the file"), "lines": manifest.warnings, "secondary": true})
		}

		blocks.push({
			"title": qsTr("File"),
			"lines": [manifest.fileName !== "" ? manifest.archiveName + ": " + manifest.fileName : manifest.archiveName],
			"secondary": true
		})

		return blocks
	}

	// The text under the title of the information of the version when there are no blocks.
	function getManifestStateText(){
		if (infoPanel.manifestLoading){
			return qsTr("Loading...")
		}

		if (infoPanel.manifestError !== ""){
			return infoPanel.manifestError
		}

		if (!infoPanel.manifest){
			return ""
		}

		if (infoPanel.manifest.archiveName === ""){
			let text = qsTr("The archive of the version has no file version.info")
			if (infoPanel.manifest.warnings.length > 0){
				text += "\n" + infoPanel.manifest.warnings.join("\n")
			}

			return text
		}

		return ""
	}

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
			opacity: 0.5
		}

		// The information of the version (version.info of its archive).
		Flickable {
			id: manifestFlickable

			objectName: "ServiceVersionManifestView"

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

				BaseText {
					width: parent.width
					visible: text !== ""
					text: infoPanel.getManifestStateText()
					wrapMode: Text.WordWrap
					color: Style.subtitleColor
					font.pixelSize: Style.fontSizeS
				}

				Repeater {
					model: infoPanel.manifestLoading ? [] : infoPanel.manifestBlocks

					delegate: Column {
						id: manifestBlock

						// Problems of the file and its name are shown less prominently.
						property bool secondary: modelData.secondary

						width: manifestColumn.width
						spacing: Style.spacingM

						BaseText {
							width: parent.width
							text: modelData.title
							wrapMode: Text.WordWrap
							color: manifestBlock.secondary ? Style.subtitleColor : Style.textColor
							font.family: Style.fontFamilyBold
							font.pixelSize: Style.fontSizeS
						}

						Repeater {
							model: modelData.lines

							delegate: BaseText {
								width: manifestColumn.width
								text: modelData
								textFormat: Text.PlainText
								wrapMode: Text.WordWrap
								color: manifestBlock.secondary ? Style.subtitleColor : Style.textColor
								font.pixelSize: Style.fontSizeS
							}
						}
					}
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
