import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtgui 1.0
import imtguigql 1.0
import imtbaseImtCollectionSdl 1.0
import agentinoUpdatesSdl 1.0
import "ServiceVersionInfo.js" as VersionInfo

// Tab of a version of a service, opened by a double click on a row of the versions page (ServiceVersionsView.qml;
// document type "ServiceVersionInfo" of the "Update" document service, see UpdatePage.qml). The document ID is
// the ID of the version. The tab shows the agents the version is installed on (the meta info of the version,
// GetElementMetaInfo of the collection "ServiceVersions") and all the information of the version from the file
// version.info of its archive (GetServiceVersionManifest) - also the dependencies ("Depends on", "Used by") and
// the changes, which the panel of the versions page leaves out - with the titles emphasized and the items
// grouped (ServiceVersionManifestView). The content scrolls. The data are requested again when the tab is shown
// again (e.g. after an installation of the version).
ViewBase {
	id: versionInfoView

	// The ID of the version, set by DocumentService.setupDocumentView
	property string documentId: ""

	// Names of the agents the version is installed on
	property var agentNames: []
	property bool agentsLoading: false

	// The information of the version (see ServiceVersionManifestView.manifest); null while it is loaded or
	// could not be loaded
	property var manifest: null
	property bool manifestLoading: false
	// Why the information could not be requested
	property string manifestError: ""

	commandsPanelVisible: false

	function updateGui(){
		versionInfoView.loadData(true)
	}

	onDocumentIdChanged: {
		versionInfoView.loadData(false)
	}

	onVisibleChanged: {
		if (versionInfoView.visible){
			versionInfoView.loadData(true)
		}
	}

	// quiet: the shown data stay while they are requested again
	function loadData(quiet){
		if (versionInfoView.documentId === ""){
			return
		}

		if (!quiet || versionInfoView.agentNames.length === 0){
			versionInfoView.agentsLoading = true
		}

		agentsRequestSender.requestedVersionId = versionInfoView.documentId
		versionInfoView.metaInfoInput.m_elementId = versionInfoView.documentId
		agentsRequestSender.send(versionInfoView.metaInfoInput)

		if (!quiet || !versionInfoView.manifest){
			versionInfoView.manifest = null
			versionInfoView.manifestLoading = true
		}

		versionInfoView.manifestError = ""
		manifestRequestSender.requestedVersionId = versionInfoView.documentId
		versionInfoView.manifestInput.m_versionId = versionInfoView.documentId
		manifestRequestSender.send(versionInfoView.manifestInput)
	}

	property GetElementMetaInfoInput metaInfoInput: GetElementMetaInfoInput {
		m_collectionId: "ServiceVersions"
	}

	property ServiceVersionManifestInput manifestInput: ServiceVersionManifestInput {}

	// The agents the version is installed on.
	GqlSdlRequestSender {
		id: agentsRequestSender

		// The version the request is sent for: an answer for another one is dropped.
		property string requestedVersionId: ""

		// Wire name (same as ImtbaseImtCollectionSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "GetElementMetaInfo"

		sdlObjectComp: Component {
			GetElementMetaInfoPayload {
				id: metaInfoPayload

				onFinished: {
					if (agentsRequestSender.requestedVersionId !== versionInfoView.documentId){
						return
					}

					versionInfoView.agentNames = VersionInfo.getAgentNames(metaInfoPayload.m_elementMetaInfo)
					versionInfoView.agentsLoading = false
				}
			}
		}

		// The error is shown in the tab, not in a popup.
		function onError(message, type){
			versionInfoView.agentsLoading = false

			agentsRequestSender.finished(-1)
		}
	}

	// The information of the version from the file version.info of its archive.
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

					versionInfoView.manifest = VersionInfo.createManifest(manifestPayload)
					versionInfoView.manifestLoading = false
				}
			}
		}

		// The error is shown in the tab, not in a popup.
		function onError(message, type){
			versionInfoView.manifestError = message !== "" ? message : qsTr("Unable to read the information of the version")
			versionInfoView.manifestLoading = false

			manifestRequestSender.finished(-1)
		}
	}

	Rectangle {
		anchors.fill: parent

		color: Style.baseColor

		Flickable {
			id: bodyFlickable

			anchors.fill: parent
			anchors.leftMargin: Style.marginXL
			anchors.rightMargin: bodyScrollbar.visible ? bodyScrollbar.width + Style.marginS : Style.marginXL
			anchors.topMargin: Style.marginL

			clip: true
			contentWidth: width
			contentHeight: bodyColumn.height + Style.marginL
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
					visible: versionInfoView.agentsLoading || versionInfoView.agentNames.length === 0
					text: versionInfoView.agentsLoading ? qsTr("Loading...") : qsTr("The version is not installed on any agent")
					wrapMode: Text.WordWrap
					color: Style.subtitleColor
					font.pixelSize: Style.fontSizeM
				}

				// The agents in columns: the tab is wide.
				Flow {
					width: parent.width
					visible: !versionInfoView.agentsLoading && versionInfoView.agentNames.length > 0
					spacing: Style.spacingM

					Repeater {
						model: versionInfoView.agentsLoading ? [] : versionInfoView.agentNames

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

					manifest: versionInfoView.manifest
					loading: versionInfoView.manifestLoading
					errorText: versionInfoView.manifestError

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
