import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtguigql 1.0
import agentinoUpdatesSdl 1.0

// New versions of the services (ServiceVersionUpdatesList of CServiceUpdateControllerComp): the folders that
// have appeared in the folders of the versions of the services ("Set service folder"). The server looks into
// the folders every 5 minutes; the model asks the server for the new versions every pollInterval while it is
// active, and at once when another instance of the model has changed them (event "ServiceVersionUpdatesChanged").
//
// A new version is shown on the "Installations" page (the service in the table, its operating system family,
// the page in the menu) until the versions page of the service is opened: setViewed(serviceTypeId, family).
// The dialog of "Add" of the versions page does not use them: it highlights every folder not added as a
// version yet (ServiceVersionsView.qml, GetServiceVersionFolder).
//
// Instances: the menu entry of the "Installations" page (ServiceVersionUpdatesBadge) and the page itself.
Item {
	id: root

	visible: false

	// The new versions are asked for (e.g. the user is logged in)
	property bool active: true
	// Ask for the new versions periodically and when another instance has changed them
	property bool pollingEnabled: true
	// Time in milliseconds between two requests while polling
	property int pollInterval: 60000

	// The service types and families having new versions:
	// [{serviceTypeId, operatingSystem, newVersions: []}]
	property var updates: []
	// Changed with the new versions: bindings of the counts depend on it
	property int revision: 0

	property bool loading: false
	property bool reloadPending: false

	// Instance ID: the event of its own change is not answered with a request
	readonly property string instanceId: "ServiceVersionUpdatesModel_" + Math.random().toString(36).substring(2)

	signal updated()

	onActiveChanged: {
		if (root.active){
			if (root.pollingEnabled){
				root.reload()
			}
		}
		else{
			root.setUpdates([])
		}
	}

	Component.onCompleted: {
		Events.subscribeEvent("ServiceVersionUpdatesChanged", root.handleUpdatesChangedEvent)

		if (root.active && root.pollingEnabled){
			root.reload()
		}
	}

	Component.onDestruction: {
		Events.unSubscribeEvent("ServiceVersionUpdatesChanged", root.handleUpdatesChangedEvent)
	}

	function handleUpdatesChangedEvent(senderId){
		if (senderId !== root.instanceId && root.active && root.pollingEnabled){
			root.reload()
		}
	}

	function reload(){
		if (!root.active){
			return
		}

		if (root.loading){
			root.reloadPending = true

			return
		}

		root.loading = true
		root.reloadPending = false

		listRequestSender.inputParams = Gql.GqlObject("input")
		listRequestSender.send()
	}

	function finishLoading(){
		root.loading = false
		if (root.reloadPending){
			root.reload()
		}
	}

	function setUpdates(updates){
		root.updates = updates
		root.revision++
		root.updated()
	}

	// Number of the new versions not seen on the versions page yet.
	// An empty service type / family: of all the service types / families.
	function getNewVersionCount(serviceTypeId, operatingSystem){
		let count = 0
		for (let i = 0; i < root.updates.length; ++i){
			let update = root.updates[i]
			if (serviceTypeId !== "" && update.serviceTypeId !== serviceTypeId){
				continue
			}

			if (operatingSystem !== "" && update.operatingSystem !== operatingSystem){
				continue
			}

			count += update.newVersions.length
		}

		return count
	}

	// "99+" for more than 99, empty for none.
	function formatCount(count){
		return count > 99 ? "99+" : count > 0 ? String(count) : ""
	}

	// The new versions of the service type are seen (its versions page is opened). An empty family: all the
	// families of the service type. They are forgotten here at once; the server answers with the new versions left.
	function setViewed(serviceTypeId, operatingSystem){
		if (!root.active || serviceTypeId === ""){
			return
		}

		let updates = []
		let isChanged = false
		for (let i = 0; i < root.updates.length; ++i){
			let update = root.updates[i]
			if (update.serviceTypeId === serviceTypeId && (operatingSystem === "" || update.operatingSystem === operatingSystem)){
				isChanged = true

				continue
			}

			updates.push(update)
		}

		if (isChanged){
			root.setUpdates(updates)
		}

		viewedRequestSender.inputParams = Gql.GqlObject("input")
		viewedRequestSender.addInputParam("serviceTypeId", serviceTypeId)
		viewedRequestSender.addInputParam("operatingSystem", operatingSystem)
		viewedRequestSender.send()
	}

	// The names of the strings of an SDL list (an array or an array-like object).
	function toStringList(values){
		let retVal = []
		if (values){
			let count = values.length !== undefined ? values.length : 0
			for (let i = 0; i < count; ++i){
				if (values[i] !== undefined && values[i] !== null){
					retVal.push("" + values[i])
				}
			}
		}

		return retVal
	}

	// The items of a ServiceVersionUpdateList answer as plain objects.
	function getUpdatesFromList(payload){
		let updates = []
		if (!payload || !payload.hasItems()){
			return updates
		}

		let items = payload.m_items
		for (let i = 0; i < items.count; ++i){
			let item = items.get(i).item
			if (!item){
				continue
			}

			let update = {
				"serviceTypeId": item.m_serviceTypeId ? String(item.m_serviceTypeId) : "",
				"operatingSystem": item.m_operatingSystem ? String(item.m_operatingSystem) : "",
				"newVersions": root.toStringList(item.m_newVersions)
			}

			if (update.serviceTypeId !== "" && update.newVersions.length > 0){
				updates.push(update)
			}
		}

		return updates
	}

	function getRequestedListFields(){
		let payloadFields = Gql.GqlObject("payload")

		let itemsFields = Gql.GqlObject("items")
		itemsFields.InsertField("serviceTypeId")
		itemsFields.InsertField("operatingSystem")
		itemsFields.InsertField("newVersions")
		payloadFields.InsertFieldObject(itemsFields)

		return payloadFields
	}

	Timer {
		interval: root.pollInterval
		repeat: true
		running: root.active && root.pollingEnabled && root.pollInterval > 0

		onTriggered: {
			root.reload()
		}
	}

	GqlSdlRequestSender {
		id: listRequestSender

		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "ServiceVersionUpdatesList"

		function getRequestedFields(){
			return root.getRequestedListFields()
		}

		sdlObjectComp: Component {
			ServiceVersionUpdateList {
				id: listPayload

				onFinished: {
					if (root.active){
						root.setUpdates(root.getUpdatesFromList(listPayload))
					}

					root.finishLoading()
				}
			}
		}

		// status -1 = error: release the single-request gate so later loads are sent.
		onFinished: {
			if (status < 0){
				root.finishLoading()
			}
		}
	}

	GqlSdlRequestSender {
		id: viewedRequestSender

		requestType: 1
		// Wire name (same as AgentinoUpdatesSdlCommandIds) - a string literal so JQML
		// never starts a send with an unresolved singleton property.
		gqlCommandId: "SetServiceVersionUpdatesViewed"

		function getRequestedFields(){
			return root.getRequestedListFields()
		}

		sdlObjectComp: Component {
			ServiceVersionUpdateList {
				id: viewedPayload

				onFinished: {
					// A list asked for meanwhile may be older than this answer: it is the latest one.
					if (root.active && !root.loading){
						root.setUpdates(root.getUpdatesFromList(viewedPayload))
					}

					// The other instances (the menu entry, the "Update" page) ask for the new versions again.
					Events.sendEvent("ServiceVersionUpdatesChanged", root.instanceId)
				}
			}
		}
	}
}
