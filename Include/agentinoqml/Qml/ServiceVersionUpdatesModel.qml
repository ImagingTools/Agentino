import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtguigql 1.0
import agentinoUpdatesSdl 1.0

// New versions of the services (ServiceVersionUpdatesList of CServiceUpdateControllerComp): the folders that
// have appeared in the folders of the versions of the services ("Set service folder"). The server looks into
// the folders itself (when their contents change: the version repository tells it by its subscription
// OnFileSystemChanged, a folder on the disk of the server is watched; and when a folder of the versions is set) and tells the subscribers when
// the new versions have changed (subscription "OnServiceVersionUpdatesChanged": a new version is found or the
// new versions of a service are seen, by any user). The model asks for the new versions when it becomes
// active, at such a message and after the connection was lost (messages may have been missed); it does not
// ask periodically.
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
	// The changes of the new versions are followed (subscription) while the model is active
	property bool trackingEnabled: true

	// The service types and families having new versions:
	// [{serviceTypeId, operatingSystem, newVersions: []}]
	property var updates: []
	// Changed with the new versions: bindings of the counts depend on it
	property int revision: 0

	property bool loading: false
	property bool reloadPending: false

	// The subscription to the changes is registered
	property bool subscribed: false

	signal updated()

	onActiveChanged: {
		root.updateSubscription()

		if (root.active){
			root.reload()
		}
		else{
			root.setUpdates([])
		}
	}

	onTrackingEnabledChanged: {
		root.updateSubscription()
	}

	Component.onCompleted: {
		root.updateSubscription()

		if (root.active){
			root.reload()
		}
	}

	// The subscription is registered while the model is active (the user is logged in) and follows the changes.
	function updateSubscription(){
		let isNeeded = root.active && root.trackingEnabled
		if (isNeeded === root.subscribed){
			return
		}

		root.subscribed = isNeeded
		if (isNeeded){
			updatesSubscription.registerSubscription()
		}
		else{
			updatesSubscription.unRegisterSubscription()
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

	// The server tells that the new versions have changed; the message carries no data.
	SubscriptionClient {
		id: updatesSubscription

		gqlCommandId: "OnServiceVersionUpdatesChanged"
		// Registered by updateSubscription(): only while the user is logged in.
		autoSubscribe: false

		onMessageReceived: {
			root.reload()
		}

		// Messages may have been missed (the connection was lost): the new versions are asked for again.
		onRefreshRequired: {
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
					// The other instances (the menu entry, the "Update" page, other users) are told by the
					// server (OnServiceVersionUpdatesChanged).
					if (root.active && !root.loading){
						root.setUpdates(root.getUpdatesFromList(viewedPayload))
					}
				}
			}
		}
	}
}
