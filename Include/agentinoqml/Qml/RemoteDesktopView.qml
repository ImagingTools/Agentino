import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtgui 1.0
import imtguigql 1.0

/**
	The screen of an agent's computer in the browser (web build only: RemoteScreen.qml works with the
	elements of the browser). AgentEditor loads this file through a Loader on the web, so the native
	client never compiles it.

	Connect opens a session of the desktop helper on the agent; the user of the computer allows or
	denies it in a window of the helper, which also shows a banner while the session lasts. Without
	the RemoteDesktopControl permission the server opens view-only sessions whatever is asked here.
	With RemoteDesktopUnattended, on a computer whose agent allows it locally, the session opens
	without asking, also on the logon and the lock screen; Ctrl+Alt+Del then unlocks the computer.
*/
Item {
	id: root;

	property string agentId: "";

	readonly property bool controlAllowed: PermissionsController.checkPermission("/AgentinoManagement/AgentManagement/RemoteDesktopControl");
	property bool viewOnlyRequested: !root.controlAllowed;
	property string errorText: "";

	function connect(){
		root.errorText = "";
		controller.openSession(root.viewOnlyRequested || !root.controlAllowed);
	}

	function disconnect(){
		screen.stop();
		controller.closeSession();
	}

	function closedText(reason){
		if (reason === "user"){
			return qsTr("The user of the computer ended the session.");
		}
		if (reason === "operator"){
			return qsTr("The session is closed.");
		}
		if (reason === "replaced"){
			return qsTr("The session was opened again in another window.");
		}
		if (reason === "idle"){
			return qsTr("The session closed: no connection for a long time.");
		}
		if (reason === "logoff"){
			return qsTr("The user of the computer logged off.");
		}
		return qsTr("The session ended unexpectedly.") + (reason.length > 0 ? " (" + reason + ")" : "");
	}

	function statusText(){
		if (root.errorText.length > 0){
			return root.errorText;
		}
		if (!controller.active){
			if (controller.busy){
				return qsTr("Starting the session...");
			}
			if (controller.sessionState === "REJECTED"){
				if (controller.reason === "timeout"){
					return qsTr("The user of the computer did not answer the request.");
				}
				if (controller.reason === "no-desktop"){
					return qsTr("The screen of the computer cannot be captured.");
				}
				if (controller.reason === "macos-permission"){
					return qsTr("macOS does not allow Agentino to capture the screen or to control the computer: the user at the computer must allow Screen Recording and Accessibility for AgentinoDesktopHost in System Settings > Privacy & Security.");
				}
				if (controller.reason === "no-user"){
					return qsTr("Nobody is logged on to the computer to allow the connection.");
				}
				if (controller.reason === "locked"){
					return qsTr("The computer is locked: nobody can allow the connection.");
				}
				return qsTr("The user of the computer denied the connection.");
			}
			if (controller.sessionState === "CLOSED"){
				return root.closedText(controller.reason);
			}
			return qsTr("Not connected");
		}
		if (controller.connectionLost){
			return qsTr("The connection to the agent is lost.");
		}
		if (controller.sessionState === "STARTING"){
			return qsTr("Starting the session...");
		}
		if (controller.sessionState === "WAITING_CONFIRMATION"){
			return qsTr("Waiting for the user of the computer to allow the connection...");
		}
		switch (screen.connectionState){
		case "connected":
			if (controller.unattended){
				return screen.viewOnly ? qsTr("Connected without confirmation, view only") : qsTr("Connected without confirmation");
			}
			return screen.viewOnly ? qsTr("Connected, view only") : qsTr("Connected");
		case "disconnected":
		case "failed":
			return qsTr("The connection is interrupted, connecting again...");
		case "unsupported":
			return qsTr("The browser does not support WebRTC.");
		default:
			return qsTr("Connecting...");
		}
	}

	// Null until the helper tells; a helper of stage 1 gives none.
	function monitorCount(){
		return screen.monitors ? screen.monitors.length : 0;
	}

	function statisticsText(){
		let s = screen.statistics;
		if (!screen.connected || !s){
			return "";
		}
		let parts = [];
		if (s.latencyMs !== null && s.latencyMs !== undefined){
			parts.push(Math.round(s.latencyMs) + " " + qsTr("ms"));
		}
		if (s.fps){
			parts.push(Math.round(s.fps) + " " + qsTr("fps"));
		}
		if (s.kbps){
			parts.push(Math.round(s.kbps) + " " + qsTr("kbit/s"));
		}
		if (s.route){
			parts.push(s.route);
		}
		return parts.join(" · ");
	}

	Component.onDestruction: {
		screen.stop();
		controller.closeSession();
	}

	SubscriptionClient {
		id: eventsSubscription;

		gqlCommandId: "OnRemoteDesktopEventsChanged";
		autoSubscribe: false;

		function getHeaders(){
			return controller.getHeaders();
		}

		function getGqlQuery(){
			var query = Gql.GqlRequest("subscription", gqlCommandId);
			var inputParams = Gql.GqlObject("input");
			inputParams.InsertField("sessionId", controller.sessionId);
			// Read at each registration: the agent pushes from here on, with its next event.
			inputParams.InsertField("fromSequence", controller.nextSequence);
			query.AddParam(inputParams);

			query.AddField(Gql.GqlObject("sessionId"));

			var events = Gql.GqlObject("events");
			events.InsertField("sequence");
			events.InsertField("kind");
			events.InsertField("state");
			events.InsertField("reason");
			events.InsertField("data");
			query.AddField(events);

			query.AddField(Gql.GqlObject("nextSequence"));
			query.AddField(Gql.GqlObject("state"));
			query.AddField(Gql.GqlObject("active"));
			query.AddField(Gql.GqlObject("upstreamHealthy"));

			return query;
		}

		onMessageReceived: {
			controller.applyEventsPayload(data);
		}

		onStateChanged: {
			controller.handleSubscriptionHealth(state);
		}
	}

	RemoteDesktopController {
		id: controller;

		agentId: root.agentId;
		eventsSubscription: eventsSubscription;
		peerConnected: screen.connected;

		// The helper keeps a hello that comes before the user allowed the connection.
		onSessionOpened: {
			screen.start();
		}

		onSignalReceived: {
			screen.deliverSignal(data);
		}

		onSessionEnded: {
			screen.stop();
		}

		onErrorOccurred: {
			root.errorText = message;
		}
	}

	Item {
		id: toolbar;

		anchors.top: parent.top;
		anchors.left: parent.left;
		anchors.right: parent.right;
		anchors.leftMargin: Style.marginL;
		anchors.rightMargin: Style.marginL;
		anchors.topMargin: Style.marginM;

		height: Style.controlHeightM;

		Row {
			id: buttons;

			anchors.left: parent.left;
			anchors.verticalCenter: parent.verticalCenter;

			spacing: Style.marginM;

			Button {
				id: connectButton;
				objectName: "RemoteDesktopConnectButton";
				visible: !controller.active;
				enabled: !controller.busy && root.agentId.length > 0;
				text: qsTr("Connect");
				onClicked: root.connect();
			}

			Button {
				id: disconnectButton;
				objectName: "RemoteDesktopDisconnectButton";
				visible: controller.active;
				enabled: !controller.closeInFlight;
				text: qsTr("Disconnect");
				onClicked: root.disconnect();
			}

			CheckBox {
				id: viewOnlyCheckBox;
				objectName: "RemoteDesktopViewOnlyCheckBox";
				anchors.verticalCenter: parent.verticalCenter;
				visible: !controller.active && root.controlAllowed;
				text: qsTr("View only");
				checkState: root.viewOnlyRequested ? Qt.Checked : Qt.Unchecked;
				onCheckStateChanged: {
					root.viewOnlyRequested = viewOnlyCheckBox.checkState === Qt.Checked;
				}
			}

			CheckBox {
				id: controlCheckBox;
				objectName: "RemoteDesktopControlCheckBox";
				anchors.verticalCenter: parent.verticalCenter;
				visible: screen.connected && !screen.viewOnly;
				text: qsTr("Control");
				tooltipText: qsTr("Send the mouse and the keyboard to the remote computer");
				checkState: screen.controlEnabled ? Qt.Checked : Qt.Unchecked;
				onCheckStateChanged: {
					screen.controlEnabled = controlCheckBox.checkState === Qt.Checked;
				}
			}

			Button {
				id: sasButton;
				objectName: "RemoteDesktopCtrlAltDelButton";
				visible: screen.connected && !screen.viewOnly;
				text: qsTr("Ctrl+Alt+Del");
				tooltipText: qsTr("Send Ctrl+Alt+Del to the remote computer, for example to unlock it");
				onClicked: controller.sendSecureAttentionSequence();
			}

			// One button for any number of monitors: each press shows the next one.
			Button {
				id: monitorButton;
				objectName: "RemoteDesktopMonitorButton";
				visible: screen.connected && root.monitorCount() > 1;
				text: qsTr("Monitor %1 of %2").arg(Math.max(screen.monitor, 0) + 1).arg(root.monitorCount());
				tooltipText: qsTr("Show the next monitor of the remote computer");
				onClicked: screen.selectMonitor((screen.monitor + 1) % root.monitorCount());
			}

			Button {
				id: fullScreenButton;
				objectName: "RemoteDesktopFullScreenButton";
				widthFromDecorator: true;
				visible: screen.connected;
				tooltipText: qsTr("Full screen: there Win, Alt+Tab and Esc go to the remote computer");
				iconSource: "qrc:/" + Style.getIconPath("Icons/FullScreen", Icon.State.On, Icon.Mode.Normal);
				decorator: Component {
					ButtonDecorator {
						color: parent.hovered ? Style.buttonHoverColor : "transparent";
						radius: Style.radiusS;
						border.width: 0;
					}
				}
				onClicked: screen.toggleFullScreen();
			}
		}

		BaseText {
			id: statusLabel;
			objectName: "RemoteDesktopStatusText";

			anchors.left: buttons.right;
			anchors.leftMargin: Style.marginL;
			anchors.right: statisticsLabel.left;
			anchors.rightMargin: Style.marginL;
			anchors.verticalCenter: parent.verticalCenter;

			elide: Text.ElideRight;
			color: root.errorText.length > 0 ? Style.errorTextColor : Style.textColor;
			text: root.statusText();
		}

		BaseText {
			id: statisticsLabel;
			objectName: "RemoteDesktopStatisticsText";

			anchors.right: parent.right;
			anchors.verticalCenter: parent.verticalCenter;

			color: Style.inactiveTextColor;
			text: root.statisticsText();
		}
	}

	Rectangle {
		id: screenFrame;

		anchors.top: toolbar.bottom;
		anchors.topMargin: Style.marginM;
		anchors.left: parent.left;
		anchors.right: parent.right;
		anchors.bottom: parent.bottom;

		color: "#000000";

		RemoteScreen {
			id: screen;
			objectName: "RemoteDesktopScreen";

			anchors.fill: parent;

			onOutgoingSignal: {
				controller.sendSignal(data);
			}
		}
	}
}
