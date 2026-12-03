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
}

