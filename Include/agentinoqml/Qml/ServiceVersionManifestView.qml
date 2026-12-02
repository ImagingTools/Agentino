import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0

// The information of a version from the file version.info of its archive (GetServiceVersionManifest), shown
// by the panel of the versions page (ServiceVersionInfoPanel.qml) and by the window of a version
// (ServiceVersionInfoDialog.qml). The items are grouped, the groups are separated by lines:
//   the version, the release date, the compatibility with the data of the previous versions, the last
//   compatible version | "Depends on" and "Used by" | "Changes" | the problems of the file.
// The titles of the items are bold; the problems of the file are less prominent. The panel leaves out the
// dependencies and the changes (showDependencies, showChanges): the window of the version shows them.
Column {
	id: manifestView

	objectName: "ServiceVersionManifestView"

	// {archiveName, fileName, version, releaseDate, dataCompatible ("yes", "no" or ""), lastCompatibleVersion,
	// dependencies: [{service, version}], dependents: [{service, version}], changes: [text], warnings: [text]};
	// null while it is loaded or could not be loaded
	property var manifest: null
	property bool loading: false
	// Why the information could not be requested
	property string errorText: ""

	// Sizes of the texts: the panel is narrow, the window is large
	property int titleFontSize: Style.fontSizeS
	property int valueFontSize: Style.fontSizeS

	// "Depends on" and "Used by"
	property bool showDependencies: true
	// "Changes"
	property bool showChanges: true

	// Groups of items: [[{title, lines, secondary}]]
	readonly property var groups: manifestView.createGroups(manifestView.manifest, manifestView.showDependencies, manifestView.showChanges)

	spacing: Style.spacingL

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

	function createGroups(manifest, showDependencies, showChanges){
		let groups = []
		if (!manifest || manifest.archiveName === ""){
			return groups
		}

		let generalItems = []
		if (manifest.version !== ""){
			generalItems.push({"title": qsTr("Version"), "lines": [manifest.version], "secondary": false})
		}

		if (manifest.releaseDate !== ""){
			generalItems.push({"title": qsTr("Release date"), "lines": [manifest.releaseDate], "secondary": false})
		}

		if (manifest.dataCompatible !== ""){
			generalItems.push({
				"title": qsTr("Data of the previous versions"),
				"lines": [manifest.dataCompatible === "yes" ? qsTr("Compatible") : qsTr("Not compatible")],
				"secondary": false
			})
		}

		if (manifest.lastCompatibleVersion !== ""){
			generalItems.push({"title": qsTr("Last compatible version"), "lines": [manifest.lastCompatibleVersion], "secondary": false})
		}

		let dependencyItems = []
		if (showDependencies && manifest.dependencies.length > 0){
			dependencyItems.push({"title": qsTr("Depends on"), "lines": manifestView.createReferenceLines(manifest.dependencies), "secondary": false})
		}

		if (showDependencies && manifest.dependents.length > 0){
			dependencyItems.push({"title": qsTr("Used by"), "lines": manifestView.createReferenceLines(manifest.dependents), "secondary": false})
		}

		let changeItems = []
		if (showChanges && manifest.changes.length > 0){
			let changeLines = []
			for (let i = 0; i < manifest.changes.length; ++i){
				changeLines.push("• " + manifest.changes[i])
			}

			changeItems.push({"title": qsTr("Changes"), "lines": changeLines, "secondary": false})
		}

		let problemItems = []
		if (manifest.warnings.length > 0){
			problemItems.push({"title": qsTr("Problems of the file"), "lines": manifest.warnings, "secondary": true})
		}

		let allGroups = [generalItems, dependencyItems, changeItems, problemItems]
		for (let j = 0; j < allGroups.length; ++j){
			if (allGroups[j].length > 0){
				groups.push(allGroups[j])
			}
		}

		return groups
	}

	// The text shown instead of the groups: loading, an error, no file.
	function getStateText(){
		if (manifestView.loading){
			return qsTr("Loading...")
		}

		if (manifestView.errorText !== ""){
			return manifestView.errorText
		}

		if (!manifestView.manifest){
			return ""
		}

		if (manifestView.manifest.archiveName === ""){
			let text = qsTr("The archive of the version has no file version.info")
			if (manifestView.manifest.warnings.length > 0){
				text += "\n" + manifestView.manifest.warnings.join("\n")
			}

			return text
		}

		return ""
	}

	BaseText {
		width: manifestView.width
		visible: text !== ""
		text: manifestView.getStateText()
		wrapMode: Text.WordWrap
		color: Style.subtitleColor
		font.pixelSize: manifestView.valueFontSize
	}

	Repeater {
		model: manifestView.loading ? [] : manifestView.groups

		delegate: Column {
			id: manifestGroup

			property var groupItems: modelData
			property int groupIndex: index

			width: manifestView.width
			spacing: Style.spacingL

			// The groups are separated by lines.
			Rectangle {
				width: manifestGroup.width
				height: 1
				visible: manifestGroup.groupIndex > 0
				color: Style.borderColor
			}

			Repeater {
				model: manifestGroup.groupItems

				delegate: Column {
					id: manifestItem

					// The problems of the file and its name are shown less prominently.
					property bool secondary: modelData.secondary

					width: manifestGroup.width
					spacing: Style.spacingM

					BaseText {
						width: parent.width
						text: modelData.title
						wrapMode: Text.WordWrap
						color: manifestItem.secondary ? Style.subtitleColor : Style.textColor
						font.family: Style.fontFamilyBold
						font.bold: true
						font.pixelSize: manifestView.titleFontSize
					}

					Repeater {
						model: modelData.lines

						delegate: BaseText {
							width: manifestItem.width
							text: modelData
							textFormat: Text.PlainText
							wrapMode: Text.WordWrap
							color: manifestItem.secondary ? Style.subtitleColor : Style.textColor
							font.pixelSize: manifestView.valueFontSize
						}
					}
				}
			}
		}
	}
}
