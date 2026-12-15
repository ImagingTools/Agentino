import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtgui 1.0
import imtcolgui 1.0

// Commands of the versions page of a service (ServiceVersionsView.qml): Add, Remove, Install, Approve, Set service folder.
// Add opens the choice of the folder of a version inside the folder of the service versions (enabled
// when the page shows the versions of one operating system family and that folder is set - addEnabled);
// Remove is the standard collection command (enabled with a selection, removes the selected versions);
// Install is enabled with one selected version: it opens the choice of the agents to install it on
// (also in the context menu of a row, with Remove);
// Approve is shown with one selected version only (hidden in the panel otherwise): it approves the version after a
// confirmation, for an approved version it is named Reject and rejects it (also in the context menu of a row);
// Set service folder opens the choice of the folder of the service versions for the operating system
// family of the page (enabled when the page shows one family - setServiceFolderEnabled).
CollectionViewCommandsDelegateBase {
	id: container

	removeDialogTitle: qsTr("Deleting a service version")
	removeNameFieldId: "version"

	// A version can be added: one operating system family, the folder of its versions is set.
	property bool addEnabled: true
	// The folder of the versions can be set: the page shows the versions of one operating system family.
	property bool setServiceFolderEnabled: true

	signal addRequested()
	signal installRequested(var versionIds)
	signal approveRequested(var versionIds)
	signal setServiceFolderRequested()

	function updatePageCommands(){
		if (container.collectionView && container.collectionView.commandsController){
			container.collectionView.commandsController.setCommandIsEnabled("Add", container.addEnabled)
			container.collectionView.commandsController.setCommandIsEnabled("SetServiceFolder", container.setServiceFolderEnabled)
		}
	}

	function updateStateCustomCommands(selection, commandsController, elementsModel){
		commandsController.setCommandIsEnabled("Add", container.addEnabled)
		commandsController.setCommandIsEnabled("SetServiceFolder", container.setServiceFolderEnabled)
		// One version of a service is installed at once.
		container.setContextMenuCommandEnabled("Install", selection.length === 1)
		commandsController.setCommandIsEnabled("Install", selection.length === 1)
		container.updateApproveCommand(selection, elementsModel)
	}

	// The selected version is approved (the column "Approved").
	function isVersionApproved(elementsModel, index){
		if (!elementsModel || index < 0 || !elementsModel.containsKey("approved", index)){
			return false
		}

		let value = elementsModel.getData("approved", index)

		return value === true || value === "true"
	}

	// "Approve": one version is approved (or rejected) at once, so the command is shown with one selected version only;
	// for an approved version it is named "Reject".
	function updateApproveCommand(selection, elementsModel){
		let isSingle = selection.length === 1
		let approved = isSingle && container.isVersionApproved(elementsModel, selection[0])
		let name = approved ? qsTr("Reject") : qsTr("Approve")
		let icon = approved ? "Icons/Cancel" : "Icons/Ok"

		let commandsController = container.collectionView ? container.collectionView.commandsController : null
		if (commandsController){
			commandsController.setCommandVisible("Approve", isSingle)
			commandsController.setCommandIsEnabled("Approve", isSingle)
			commandsController.setCommandName("Approve", name)
			commandsController.setCommandIcon("Approve", icon)
		}

		for (let i = 0; i < container.contextMenuModel.getItemsCount(); i++){
			if (container.contextMenuModel.getData("id", i) === "Approve"){
				container.contextMenuModel.setData("isEnabled", isSingle, i)
				container.contextMenuModel.setData("name", name, i)
				container.contextMenuModel.setData("icon", icon, i)
			}
		}
	}

	// The selected rows of the table and its elements.
	function updateApproveCommandFromTable(){
		let table = container.collectionView ? container.collectionView.table : null
		if (table){
			container.updateApproveCommand(table.getSelectedIndexes(), table.elements)
		}
	}

	// The context menu keeps its own enabled state of a command.
	function setContextMenuCommandEnabled(commandId, isEnabled){
		for (let i = 0; i < container.contextMenuModel.getItemsCount(); i++){
			if (container.contextMenuModel.getData("id", i) === commandId){
				container.contextMenuModel.setData("isEnabled", isEnabled, i)
			}
		}
	}

	// Context menu of a row (right click): Install, Approve, then the standard Remove.
	function setupContextMenu(){
		let commandsController = container.collectionView ? container.collectionView.commandsController : null
		if (!commandsController){
			return
		}

		container.contextMenuModel.clear()

		if (commandsController.commandExists("Install")){
			let index = container.contextMenuModel.insertNewItem()

			container.contextMenuModel.setData("id", "Install", index)
			container.contextMenuModel.setData("name", qsTr("Install"), index)
			container.contextMenuModel.setData("icon", "Icons/AutoUpdate", index)
			container.contextMenuModel.setData("isEnabled", container.collectionView.getSelectedIds().length === 1, index)
		}

		// Its name, icon and state are set from the selected row by updateApproveCommandFromTable below.
		if (commandsController.commandExists("Approve")){
			let index = container.contextMenuModel.insertNewItem()

			container.contextMenuModel.setData("id", "Approve", index)
			container.contextMenuModel.setData("name", qsTr("Approve"), index)
			container.contextMenuModel.setData("icon", "Icons/Ok", index)
			container.contextMenuModel.setData("isEnabled", false, index)
		}

		if (commandsController.commandExists("Remove")){
			let index = container.contextMenuModel.insertNewItem()

			container.contextMenuModel.setData("id", "Remove", index)
			container.contextMenuModel.setData("name", qsTr("Remove"), index)
			container.contextMenuModel.setData("icon", "Icons/Delete", index)
		}

		// The commands are (re)received here as well: "Approve" comes from the server hidden and named "Approve".
		container.updateApproveCommandFromTable()

		container.contextMenuModel.refresh()
	}

	onAddEnabledChanged: {
		container.updatePageCommands()
	}

	onSetServiceFolderEnabledChanged: {
		container.updatePageCommands()
	}

	// Add and Set service folder come from the server disabled; a change made before the commands
	// arrive is applied on their arrival (CommandsController.pendingChanges).
	Component.onCompleted: {
		container.updatePageCommands()
		container.updateApproveCommandFromTable()
	}

	onCommandActivated: {
		if (!container.collectionView || !container.collectionView.commandsController){
			return
		}

		if (!container.collectionView.commandsController.commandIsEnabled(commandId)){
			return
		}

		if (commandId === "Add"){
			container.addRequested()
		}
		else if (commandId === "Install"){
			container.installRequested(container.collectionView.getSelectedIds())
		}
		else if (commandId === "Approve"){
			container.approveRequested(container.collectionView.getSelectedIds())
		}
		else if (commandId === "SetServiceFolder"){
			container.setServiceFolderRequested()
		}
	}
}
