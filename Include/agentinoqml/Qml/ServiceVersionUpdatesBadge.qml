import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtauthgui 1.0

// The number of the new versions of the services not seen yet (ServiceVersionUpdatesModel) on the entry of the
// "Update" page in the menu (MenuPanel, event "UpdatePageVisualStatus"). It is gone once the versions pages of
// all the services having new versions have been opened. The new versions are asked for while the user is
// logged in and may open the "Update" page.
Item {
	id: root

	visible: false

	// ID of the "Update" page (PageId of UpdatePage in Pages.acc)
	property string pageId: "Update"

	// The permission of the "Update" page (PagePermissions of UpdatePage in Pages.acc); the server answers the
	// new versions only to the users holding it
	property string pagePermission: "/AgentinoManagement/ServiceManagement/ViewServices"

	function canSeeUpdates(){
		return AuthorizationController.isLoggedIn() && PermissionsController.checkPermission(root.pagePermission)
	}

	function publishBadge(){
		let badge = updatesModel.active ? updatesModel.formatCount(updatesModel.getNewVersionCount("", "")) : ""
		Events.sendEvent("UpdatePageVisualStatus", {"id": root.pageId, "badge": badge})
	}

	ServiceVersionUpdatesModel {
		id: updatesModel

		active: false

		onUpdated: {
			root.publishBadge()
		}

		onActiveChanged: {
			root.publishBadge()
		}
	}

	Connections {
		target: AuthorizationController

		function onLoggedIn(){
			updatesModel.active = root.canSeeUpdates()
		}

		function onLoggedOut(){
			updatesModel.active = false
		}
	}

	Component.onCompleted: {
		updatesModel.active = root.canSeeUpdates()
	}
}
