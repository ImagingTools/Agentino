import QtQuick 2.0
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtgui 1.0
import imtcontrols 1.0
import imtauthgui 1.0

ApplicationMain{
	id: window;
	useWebSocketSubscription: true
	canRecoveryPassword: false;
	authorizationServerConnected: true;

	property var agentinoBackend: AgentinoBackend {}

	// New versions of the services on the entry of the "Update" page in the menu
	ServiceVersionUpdatesBadge {}

	// The page of the settings of the version repository is for the users who may change them: it shows the password
	property string versionRepositoryPermission: "/AgentinoManagement/ServiceManagement/ManageVersionRepository"

	VersionRepositorySettingsController {
		id: versionRepositorySettingsController
	}

	Connections {
		target: AuthorizationController

		function onLoggedIn(){
			window.updateVersionRepositorySettingsPage()
		}

		function onLoggedOut(){
			window.removeVersionRepositorySettingsPage()
		}
	}

	function updateVersionRepositorySettingsPage(){
		if (!PermissionsController.checkPermission(window.versionRepositoryPermission)){
			window.removeVersionRepositorySettingsPage()

			return
		}

		// The pages of the application are registered first, so the page stays after them at every login
		window.thumbnailDecoratorGui.fillPreferenceParamsSet()
		window.thumbnailDecoratorGui.settingsController.registerParamsSetController("VersionRepository", qsTr("Version repository"), versionRepositorySettingsController)
		versionRepositorySettingsController.active = true
		versionRepositorySettingsController.getSettings()
	}

	// The settings of the previous user, the password among them, do not stay in the client
	function removeVersionRepositorySettingsPage(){
		versionRepositorySettingsController.active = false
		delete window.thumbnailDecoratorGui.settingsController.registeredControllers["VersionRepository"]
		versionRepositorySettingsController.clearParamsSet()
	}

	// A session restored before this window was created has already been signed in
	Component.onCompleted: {
		if (AuthorizationController.isLoggedIn()){
			window.updateVersionRepositorySettingsPage()
		}
	}
}

