import QtQuick 2.15
import Qt.labs.platform 1.1
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtgui 1.0
import imtcontrols 1.0

/**
	"Secret Store" page of the service editor: the secret store of the service given by the schema of its settings, as
	the agent of the service sees it, the import and the export of a recovery file of its master key and the
	replacement of the key.

	The agent opens the store with the account it runs under, and the master key is protected for that account (e.g.
	Windows DPAPI of the user). A key made by another account, e.g. by the configurator of the service run by a user,
	cannot be used by the agent and the services it starts: it is restored from a recovery file exported by the
	configurator. The file is read in the browser and sent to the agent with its passphrase.

	The agent exports a recovery file of the key it uses: e.g. for the configurator run by a user, which cannot use the
	key of the account of the agent, or as a backup. The file is saved by the browser. A new master key is made only while
	the services that use the store are stopped: a running service keeps the old key; the recovery files of the old key
	cannot restore the new one.
*/
Flickable {
	id: secretStorePage

	// The service editor (ServiceEditor): secretStore, secretStoreState, secretStoreImporting, readOnly,
	// requestSecretStore(), startMasterKeyImport(), startMasterKeyExport(), startMasterKeyRotation()
	property var editor: null

	readonly property int minPassphraseLength: 12
	// A recovery file is a small JSON document
	readonly property int maxRecoveryFileSize: 64 * 1024
	readonly property var store: secretStorePage.editor ? secretStorePage.editor.secretStore : null
	readonly property bool isBusy: secretStorePage.editor !== null
								   && (secretStorePage.editor.secretStoreState === "loading" || secretStorePage.editor.secretStoreImporting)
	// The master key can be restored: there is none, or the agent cannot use the one there
	readonly property bool canImport: secretStorePage.store !== null && secretStorePage.store.exists && secretStorePage.store.readable
									  && !secretStorePage.store.keyAvailable && !secretStorePage.editor.readOnly
	// The master key the agent uses can be exported or replaced
	readonly property bool canUseKey: secretStorePage.store !== null && secretStorePage.store.exists && secretStorePage.store.keyAvailable
									  && !secretStorePage.editor.readOnly
	// The chosen recovery file: a File of the browser, the URL of a file elsewhere
	property var recoveryFile: null
	property string recoveryFileName: ""
	// The exported recovery file until it is saved
	property string exportedDocument: ""

	anchors.fill: parent
	anchors.margins: Style.marginXL

	contentWidth: content.width
	contentHeight: content.height + Style.marginXL

	boundsBehavior: Flickable.StopAtBounds
	clip: true

	// The state is read each time the page is shown: e.g. the configurator may have made a key meanwhile
	Component.onCompleted: {
		if (secretStorePage.editor){
			secretStorePage.editor.requestSecretStore()
		}
	}

	function stateText(store){
		if (!store.readable){
			return qsTr("Not readable")
		}

		if (store.keyAvailable){
			return store.problem === "" ? qsTr("Usable") : qsTr("Usable with problems")
		}

		if (store.keyMissing){
			return store.secretCount > 0 ? qsTr("Master key missing") : qsTr("Usable, no master key yet")
		}

		if (store.keyUnusable){
			return qsTr("Master key not usable by the agent")
		}

		return qsTr("Not usable")
	}

	function masterKeyText(store){
		if (store.keyAvailable){
			return store.keyId
		}

		if (store.keyMissing){
			return qsTr("None yet")
		}

		return qsTr("Not available")
	}

	function clearInput(){
		passphraseInput.text = ""
		secretStorePage.recoveryFile = null
		secretStorePage.recoveryFileName = ""
	}

	// The content of the recovery file to callback(text), or the reason to errorCallback(message)
	function readRecoveryFile(file, callback, errorCallback){
		// In the browser the chosen file is a File
		if (file && typeof file.text === "function"){
			if (file.size > secretStorePage.maxRecoveryFileSize){
				errorCallback(qsTr("The file is no recovery file of a master key"))

				return
			}

			file.text().then(function(text){
				callback(text)
			}, function(error){
				errorCallback(qsTr("Unable to read the file: %1").arg(error && error.message ? error.message : error))
			})

			return
		}

		recoveryFileIO.source = file.toString()
		let text = recoveryFileIO.read()
		if (text === undefined || text === null || text === ""){
			errorCallback(qsTr("Unable to read the file"))

			return
		}

		callback(text)
	}

	function clearExportInput(){
		exportPassphraseInput.text = ""
		exportRepeatInput.text = ""
	}

	function startExport(){
		let passphrase = exportPassphraseInput.text
		secretStorePage.clearExportInput()
		secretStorePage.editor.startMasterKeyExport(passphrase)
	}

	// The recovery file is saved where the user chooses; in the browser it is downloaded
	function saveExportedDocument(fileUrl){
		let filePath = String(fileUrl)
		if (Qt.platform.os === "web"){
			exportFileIO.source = exportFileDialog.currentFile
		}
		else{
			filePath = filePath.replace("file:///", "")
			if ((Qt.platform.os === "linux" || Qt.platform.os === "osx" || Qt.platform.os === "unix") && !filePath.startsWith("/")){
				filePath = "/" + filePath
			}
			exportFileIO.source = filePath
		}

		let isWritten = exportFileIO.write(secretStorePage.exportedDocument)
		secretStorePage.exportedDocument = ""
		if (isWritten === false){
			PopupManager.addErrorMessage(qsTr("Unable to save the recovery file"), true)

			return
		}

		PopupManager.addSuccessMessage(qsTr("Recovery file saved. Keep it offline and the passphrase apart from it"), true)
	}

	function rotateKey(){
		ModalDialogManager.showConfirmationDialog(
					qsTr("Replace the master key"),
					qsTr("A new master key replaces the current one, the stored secrets stay. The recovery files of the current key cannot restore the new one: export a new recovery file afterwards. The services that use the secret store must be stopped. Replace the master key?"),
					function(result){
						if (result === Enums.yes){
							secretStorePage.editor.startMasterKeyRotation()
						}
					})
	}

	function startImport(){
		let replaceUnusableKey = secretStorePage.store.keyUnusable
		secretStorePage.readRecoveryFile(secretStorePage.recoveryFile, function(text){
			let passphrase = passphraseInput.text
			passphraseInput.text = ""
			secretStorePage.editor.startMasterKeyImport(text, passphrase, replaceUnusableKey)
		}, function(message){
			PopupManager.addErrorMessage(message, true)
		})
	}

	function importRecoveryFile(){
		if (!secretStorePage.store.keyUnusable){
			secretStorePage.startImport()

			return
		}

		ModalDialogManager.showConfirmationDialog(
					qsTr("Replace the master key file"),
					qsTr("The agent cannot use the master key file of the service: it was made by another account or is damaged. The key of the recovery file replaces it, the old file is kept next to it under another name. Import the recovery file?"),
					function(result){
						if (result === Enums.yes){
							secretStorePage.startImport()
						}
					})
	}

	Connections {
		target: secretStorePage.editor

		function onMasterKeyImportFinished(successful, message){
			if (!successful){
				PopupManager.addErrorMessage(message !== ""
											 ? qsTr("Unable to restore the master key: %1").arg(message)
											 : qsTr("Unable to restore the master key"), true)

				return
			}

			secretStorePage.clearInput()

			let account = secretStorePage.store ? secretStorePage.store.account : ""
			let text = account !== ""
					? qsTr("Master key restored for the account %1 of the agent").arg(account)
					: qsTr("Master key restored")
			if (message !== ""){
				text += ". " + message
			}
			PopupManager.addSuccessMessage(text, true)
		}

		function onMasterKeyExportFinished(successful, recoveryDocument, message){
			if (!successful || recoveryDocument === ""){
				PopupManager.addErrorMessage(message !== ""
											 ? qsTr("Unable to export the recovery file: %1").arg(message)
											 : qsTr("Unable to export the recovery file"), true)

				return
			}

			secretStorePage.exportedDocument = recoveryDocument
			let keyId = secretStorePage.store ? secretStorePage.store.keyId : ""
			exportFileDialog.currentFile = keyId !== "" ? "master-key-" + keyId + ".recovery.json" : "master-key.recovery.json"
			exportFileDialog.open()
		}

		function onMasterKeyRotationFinished(successful, message){
			if (!successful){
				PopupManager.addErrorMessage(message !== ""
											 ? qsTr("Unable to replace the master key: %1").arg(message)
											 : qsTr("Unable to replace the master key"), true)

				return
			}

			let keyId = secretStorePage.store ? secretStorePage.store.keyId : ""
			PopupManager.addSuccessMessage(qsTr("Master key replaced by %1. Export a new recovery file").arg(keyId), true)
		}
	}

	FileDialog {
		id: exportFileDialog
		title: qsTr("Save recovery file")
		fileMode: FileDialog.SaveFile
		nameFilters: [qsTr("Recovery files (*.json)"), qsTr("All files (*)")]

		onAccepted: {
			secretStorePage.saveExportedDocument(exportFileDialog.file)
		}

		onRejected: {
			secretStorePage.exportedDocument = ""
		}
	}

	FileIO {
		id: exportFileIO
	}

	FileDialog {
		id: recoveryFileDialog
		title: qsTr("Select recovery file")
		fileMode: FileDialog.OpenFile
		nameFilters: [qsTr("Recovery files (*.json)"), qsTr("All files (*)")]

		onAccepted: {
			let file = recoveryFileDialog.file
			secretStorePage.recoveryFile = file
			if (file && file.name !== undefined){
				secretStorePage.recoveryFileName = file.name
			}
			else{
				let path = file ? file.toString() : ""
				secretStorePage.recoveryFileName = path.substring(path.lastIndexOf("/") + 1)
			}
		}
	}

	FileIO {
		id: recoveryFileIO
	}

	Column {
		id: content
		x: Math.max(0, (secretStorePage.width - width) / 2)
		width: Math.max(0, Math.min(900, secretStorePage.width - 2 * Style.marginXL))
		spacing: Style.marginXL

		BaseText {
			width: content.width
			visible: secretStorePage.store === null
			text: secretStorePage.isBusy
				  ? qsTr("Reading the secret store of the service...")
				  : (secretStorePage.editor && secretStorePage.editor.secretStoreMessage !== ""
					 ? secretStorePage.editor.secretStoreMessage
					 : qsTr("Unable to read the secret store of the service"))
			wrapMode: Text.WordWrap
		}

		Column {
			width: content.width
			spacing: Style.marginL
			visible: secretStorePage.store !== null

			GroupHeaderView {
				width: parent.width
				title: qsTr("Secret store")
				groupView: statusGroup
			}

			GroupElementView {
				id: statusGroup
				width: parent.width

				TextElementView {
					width: statusGroup.width
					name: qsTr("State")
					text: secretStorePage.store ? secretStorePage.stateText(secretStorePage.store) : ""
					description: secretStorePage.store ? secretStorePage.store.problem : ""
					descriptionColor: Style.errorTextColor
				}

				TextElementView {
					width: statusGroup.width
					name: qsTr("Master key")
					text: secretStorePage.store ? secretStorePage.masterKeyText(secretStorePage.store) : ""
					description: secretStorePage.store && secretStorePage.store.keyMissing ? qsTr("Created with the first secret") : ""
				}

				TextElementView {
					width: statusGroup.width
					name: qsTr("Account of the agent")
					text: secretStorePage.store ? secretStorePage.store.account : ""
					description: qsTr("The agent and the services it starts use the master key of this account only")
				}

				TextElementView {
					width: statusGroup.width
					name: qsTr("Key protection")
					text: secretStorePage.store ? secretStorePage.store.keyProtection : ""
				}

				TextElementView {
					width: statusGroup.width
					name: qsTr("Stored secrets")
					text: secretStorePage.store ? secretStorePage.store.secretCount : ""
				}

				TextElementView {
					width: statusGroup.width
					visible: secretStorePage.store !== null && secretStorePage.store.foreignKeyIds !== ""
					// Without a usable key these are the keys to restore
					name: secretStorePage.store && !secretStorePage.store.keyAvailable ? qsTr("Keys of the stored secrets") : qsTr("Other master keys")
					text: secretStorePage.store ? secretStorePage.store.foreignKeyIds : ""
					description: secretStorePage.store && !secretStorePage.store.keyAvailable
								 ? qsTr("The secrets were encrypted with these master keys: import a recovery file of one of them")
								 : qsTr("Some secrets were encrypted with these keys and cannot be read with the current one")
				}

				TextElementView {
					width: statusGroup.width
					name: qsTr("Store file")
					description: secretStorePage.store ? secretStorePage.store.storeFile : ""
				}

				TextElementView {
					width: statusGroup.width
					name: qsTr("Master key file")
					description: secretStorePage.store ? secretStorePage.store.masterKeyFile : ""
				}

				ButtonElementView {
					width: statusGroup.width
					name: qsTr("Refresh")
					description: qsTr("Read the state of the secret store again")
					text: qsTr("Refresh")
					buttonEnabled: !secretStorePage.isBusy
					onClicked: {
						secretStorePage.editor.requestSecretStore()
					}
				}
			}

			GroupHeaderView {
				width: parent.width
				title: qsTr("Recovery of the master key")
				groupView: recoveryGroup
			}

			GroupElementView {
				id: recoveryGroup
				width: parent.width

				ButtonElementView {
					width: recoveryGroup.width
					name: qsTr("Recovery file")
					description: secretStorePage.recoveryFileName !== ""
								 ? secretStorePage.recoveryFileName
								 : qsTr("Exported by the configurator of the service (Secret store, Export recovery file) or by an agent (Export recovery file below)")
					text: qsTr("Choose...")
					buttonEnabled: secretStorePage.canImport && !secretStorePage.isBusy
					onClicked: {
						recoveryFileDialog.open()
					}
				}

				TextInputElementView {
					id: passphraseInput
					width: recoveryGroup.width
					name: qsTr("Passphrase")
					description: qsTr("Passphrase of the recovery file, at least %1 characters").arg(secretStorePage.minPassphraseLength)
					echoMode: TextInput.Password
					readOnly: !secretStorePage.canImport || secretStorePage.isBusy
				}

				ButtonElementView {
					width: recoveryGroup.width
					name: qsTr("Import recovery file")
					description: secretStorePage.store && secretStorePage.store.keyAvailable
								 ? qsTr("The agent can use the master key: nothing to restore")
								 : qsTr("Restores the master key for the account of the agent; only the key the stored secrets were encrypted with is taken")
					text: qsTr("Import")
					buttonEnabled: secretStorePage.canImport && !secretStorePage.isBusy && secretStorePage.recoveryFile !== null
								   && passphraseInput.text.length >= secretStorePage.minPassphraseLength
					onClicked: {
						secretStorePage.importRecoveryFile()
					}
				}
			}

			GroupHeaderView {
				width: parent.width
				title: qsTr("Backup and replacement of the master key")
				groupView: exportGroup
			}

			GroupElementView {
				id: exportGroup
				width: parent.width

				TextInputElementView {
					id: exportPassphraseInput
					width: exportGroup.width
					name: qsTr("Passphrase")
					description: qsTr("Passphrase of the new recovery file, at least %1 characters").arg(secretStorePage.minPassphraseLength)
					echoMode: TextInput.Password
					readOnly: !secretStorePage.canUseKey || secretStorePage.isBusy
				}

				TextInputElementView {
					id: exportRepeatInput
					width: exportGroup.width
					name: qsTr("Repeat the passphrase")
					description: exportRepeatInput.text !== "" && exportRepeatInput.text !== exportPassphraseInput.text
								 ? qsTr("The passphrases differ")
								 : ""
					echoMode: TextInput.Password
					readOnly: !secretStorePage.canUseKey || secretStorePage.isBusy
				}

				ButtonElementView {
					width: exportGroup.width
					name: qsTr("Export recovery file")
					description: secretStorePage.canUseKey
								 ? qsTr("The master key the agent uses, encrypted under the passphrase: the configurator of the service run by another account, or an agent on another machine, imports it")
								 : qsTr("The agent cannot use a master key: there is nothing to export")
					text: qsTr("Export...")
					buttonEnabled: secretStorePage.canUseKey && !secretStorePage.isBusy
								   && exportPassphraseInput.text.length >= secretStorePage.minPassphraseLength
								   && exportRepeatInput.text === exportPassphraseInput.text
					onClicked: {
						secretStorePage.startExport()
					}
				}

				ButtonElementView {
					width: exportGroup.width
					name: qsTr("Replace master key")
					description: qsTr("A new master key for the account of the agent; the stored secrets stay. Stop the services that use the secret store first, export a new recovery file afterwards")
					text: qsTr("Replace...")
					buttonEnabled: secretStorePage.canUseKey && !secretStorePage.isBusy
					onClicked: {
						secretStorePage.rotateKey()
					}
				}
			}
		}
	}
}
