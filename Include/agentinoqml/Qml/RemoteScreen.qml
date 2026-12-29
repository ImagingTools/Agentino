import QtQuick 2.12

import "RemoteScreenSession.js" as Session

/**
	The screen of a remote computer over WebRTC: the viewer of the desktop helper of an agent (AgentinoDesktopHost).
	Browser only (JQML v5): RemoteDesktopView, the only user, is loaded on the web, the native client never compiles
	it. The connection, the video and the timings are RemoteScreenSession.js; this item keeps the properties and gives
	the session the input and its element.

	The item does not reach the helper itself: start() emits outgoingSignal with {"type":"hello"}, the page sends what
	the item emits to the helper (RemoteDesktopController: GraphQL) and hands what comes back to deliverSignal().
	While the item may control the remote computer (controlEnabled and not viewOnly, the helper's own word), presses,
	moves, the wheel and keys (by KeyboardEvent.code) go to it. A press gives the item the active focus, so the keys
	come with it; keys are released when it loses the focus or the page is hidden. The clipboard text goes both ways
	while the item may control, the monitors of the remote computer come with every format (selectMonitor).
*/
Item {
	id: root;

	// The item may control the remote computer (when the helper lets it: viewOnly).
	property bool controlEnabled: true;
	// A connection lost is made again (start).
	property bool autoReconnect: true;
	// The clipboard text goes both ways (while the item may control).
	property bool clipboardSync: true;

	// idle, signaling, connecting, connected, disconnected, failed, closed, refused, unsupported
	readonly property string connectionState: internal.connectionState;
	readonly property bool connected: internal.connectionState === "connected";
	readonly property bool viewOnly: internal.viewOnly;
	readonly property int remoteWidth: internal.remoteWidth;
	readonly property int remoteHeight: internal.remoteHeight;
	readonly property string route: internal.route;
	// The last text copied on the remote computer.
	readonly property string remoteClipboard: internal.remoteClipboard;
	// The monitors of the remote computer: [{ name, x, y, width, height, primary }], null until the helper says;
	// monitor is the index of the one shown.
	readonly property var monitors: internal.monitors;
	readonly property int monitor: internal.monitor;
	// latencyMs, latencyP95Ms, fps, kbps, targetKbps, width, height, lossRatio, rttMs, encoder, decoder, route, ...
	readonly property var statistics: internal.statistics;

	// A signaling message to the helper (JSON text).
	signal outgoingSignal(string data);

	// A new connection: the helper makes a new session for the hello and drops the one before.
	function start(){
		internal.session.start();
	}

	// The connection closed here; closing the session on the helper is the page's work.
	function stop(){
		internal.session.stop();
	}

	// A message of the helper: an object or its JSON.
	function deliverSignal(data){
		internal.session.deliverSignal(data);
	}

	// The keys and buttons held on the remote computer go up.
	function releaseKeys(){
		internal.session.releaseKeys();
	}

	// A key frame at once, for a picture broken by losses.
	function requestKeyFrame(){
		internal.session.requestKeyFrame();
	}

	// Another monitor of the remote computer (an index of monitors, -1: the primary one); false when not connected.
	function selectMonitor(index){
		return internal.session.selectMonitor(index);
	}

	// The text onto the clipboard of the remote computer; false when the item may not control or the text is too long.
	function sendClipboard(text){
		return internal.session.sendClipboard(text);
	}

	// The page in full screen; there Win, Alt+Tab and Esc go to the remote computer.
	function toggleFullScreen(){
		internal.session.toggleFullScreen();
	}

	// What the viewer measured over the last 10 s, for a problem report.
	function report(){
		return internal.session.report();
	}

	QtObject {
		id: internal;

		property var session: Session.create({
			// the element of the item in JQML v5: the video goes in it
			dom: root.$dom ? root.$dom : null,
			width: function(){ return root.width; },
			height: function(){ return root.height; },
			controlEnabled: function(){ return root.controlEnabled; },
			autoReconnect: function(){ return root.autoReconnect; },
			clipboardSync: function(){ return root.clipboardSync; },
			hasFocus: function(){ return root.activeFocus; },
			signal: function(data){ root.outgoingSignal(data); },
			setState: function(state){ internal.connectionState = state; },
			setViewOnly: function(viewOnly){ internal.viewOnly = viewOnly; },
			setFormat: function(width, height){
				internal.remoteWidth = width;
				internal.remoteHeight = height;
			},
			setMonitors: function(monitors, monitor){
				internal.monitors = monitors;
				internal.monitor = monitor;
			},
			setRemoteClipboard: function(text){ internal.remoteClipboard = text; },
			setStatistics: function(route, statistics){
				internal.route = route;
				internal.statistics = statistics;
			},
			setCursor: function(css){ internal.cursorCss = css; },
			focus: function(){ root.forceActiveFocus(); }
		});

		property string connectionState: "idle";
		property bool viewOnly: false;
		property int remoteWidth: 0;
		property int remoteHeight: 0;
		property string route: "";
		property string remoteClipboard: "";
		property var monitors: null;
		property int monitor: -1;
		property var statistics: null;
		// The remote shape of the cursor while the item controls (a CSS cursor: JQML v5 takes it as cursorShape).
		property string cursorCss: "";

		function scenePoint(x, y){
			return pointerArea.mapToItem(null, x, y);
		}
	}

	// The anchors of the parent may size the item before the session is made.
	onWidthChanged: {
		if (internal.session){
			internal.session.resized();
		}
	}

	onHeightChanged: {
		if (internal.session){
			internal.session.resized();
		}
	}

	onControlEnabledChanged: {
		if (internal.session){
			internal.session.controlChanged();
		}
	}

	onActiveFocusChanged: {
		if (internal.session){
			internal.session.focusChanged(root.activeFocus);
		}
	}

	Component.onDestruction: {
		internal.session.dispose();
	}

	// KeyEvent.$code of JQML v5 is KeyboardEvent.code: the key by its place, whatever the layout.
	Keys.onPressed: {
		event.accepted = internal.session.key(event.$code, true);
	}

	Keys.onReleased: {
		event.accepted = internal.session.key(event.$code, false);
	}

	MouseArea {
		id: pointerArea;

		anchors.fill: parent;

		hoverEnabled: true;
		acceptedButtons: Qt.AllButtons;
		cursorShape: internal.cursorCss !== "" ? internal.cursorCss : Qt.ArrowCursor;

		onPressed: {
			internal.session.press(internal.scenePoint(mouse.x, mouse.y), mouse.x, mouse.y, mouse.button);
		}

		onReleased: {
			internal.session.release(internal.scenePoint(mouse.x, mouse.y), mouse.x, mouse.y, mouse.button);
		}

		onPositionChanged: {
			internal.session.move(internal.scenePoint(mouse.x, mouse.y), mouse.x, mouse.y);
		}

		onEntered: {
			internal.session.enter(internal.scenePoint(pointerArea.mouseX, pointerArea.mouseY), pointerArea.mouseX, pointerArea.mouseY);
		}

		onExited: {
			internal.session.leave();
		}

		onWheel: {
			wheel.accepted = internal.session.wheel(wheel.angleDelta, wheel.pixelDelta);
		}
	}
}
