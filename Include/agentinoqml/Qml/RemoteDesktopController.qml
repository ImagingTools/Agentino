import QtQuick 2.12
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtcontrols 1.0
import imtguigql 1.0

/**
	View model of the remote desktop: one session of the desktop helper (AgentinoDesktopHost) on a
	single agent. Only signaling and the session state pass through here; video and input go
	peer-to-peer between RemoteScreen and the helper.

	Every request carries the "clientid" header: the server proxy
	(agentinogql::CRemoteDesktopControllerProxyComp) routes by it to the agent, checks TLS and the
	permissions, and puts the operator's name into the session itself.

	The events of the session (state changes, signaling messages of the helper) carry a sequence
	number. They come over OnRemoteDesktopEventsChanged and over GetRemoteDesktopEvents; each event
	is applied once, in order. The agent pushes over the subscription only when an event comes, from
	the sequence the subscription was registered with: events that came while it was not registered
	yet arrive with the next event. That is too late when the helper waits for the viewer's answer
	to its offer (the subscription registers late when the viewer's computer has just got its network
	back). So the events are also read: after open, when the subscription becomes healthy, after a
	re-subscribe, and every 2 s while RemoteScreen has no connection.

	The signaling messages of the viewer go one request at a time, in order: an ICE candidate must
	not overtake the answer. A failed request is sent again (the network of the viewer's computer
	dropped out); otherwise a hello lost in the outage leaves RemoteScreen waiting for an offer that
	never comes.
*/
QtObject {
	id: root;

	property string agentId: "";
	property string sessionId: "";
	// STARTING, WAITING_CONFIRMATION, ACCEPTED, CONNECTED, DISCONNECTED, REJECTED, CLOSED; empty without a session.
	property string sessionState: "";
	property string reason: "";
	// The agent opened the session without asking its user (unattended access, see RemoteDesktopUnattended).
	property bool unattended: false;
	readonly property bool active: root.sessionId.length > 0;
	property bool busy: false;
	property bool connectionLost: false;
	property int nextSequence: 0;
	property var pendingEvents: ({});
	property var pendingSignals: [];
	property bool signalInFlight: false;
	// The message of signalRequest, sent again when the request fails.
	property string inFlightSignal: "";
	property int signalFailures: 0;
	// Up to 5 s apart: about as long as the helper waits for a viewer (2 min).
	readonly property int maxSignalRetries: 30;
	// Set by RemoteDesktopView: RemoteScreen has a working connection to the helper.
	property bool peerConnected: false;
	// The catch-up of pollTimer: its errors are not shown, the next tick tries again.
	property bool catchUpSilent: false;
	property bool closeInFlight: false;
	property bool resubscribeAttempted: false;
	property bool subscriptionEverHealthy: false;

	// Set by RemoteDesktopView.
	property var eventsSubscription: null;

	// A signaling message of the helper (JSON text) for RemoteScreen.deliverSignal.
	signal signalReceived(string data);
	signal sessionOpened(string sessionId);
	// The session ended: REJECTED or CLOSED with the reason of the helper (user, timeout, idle, ...).
	signal sessionEnded(string state, string reason);
	signal errorOccurred(string message);

	// Ctrl+Alt+Del on the remote computer: the helper passes it to the agent service (SendSAS).
	function sendSecureAttentionSequence(){
		root.sendSignal(JSON.stringify({"type": "sas"}));
	}

	function getHeaders(){
		let headers = {};
		if (root.agentId.length > 0){
			headers["clientid"] = root.agentId;
		}
		return headers;
	}

	function openSession(viewOnly){
		if (root.agentId.length === 0 || root.active || root.busy){
			return;
		}
		root.busy = true;
		root.reason = "";
		root.sessionState = "";
		root.unattended = false;
		openRequest.send({"viewOnly": viewOnly === true});
	}

	function sendSignal(data){
		if (!root.active || root.closeInFlight){
			return;
		}
		if (root.isHello(data)){
			// A new connection of RemoteScreen: what is still queued belongs to the one before.
			root.pendingSignals = [];
		}
		root.pendingSignals.push(data);
		root.flushSignals();
	}

	function isHello(data){
		try {
			let message = JSON.parse(data);
			return message !== null && message.type === "hello";
		}
		catch (error){
			return false;
		}
	}

	function flushSignals(){
		if (root.signalInFlight || root.pendingSignals.length === 0 || !root.active){
			return;
		}
		root.signalInFlight = true;
		root.inFlightSignal = root.pendingSignals.shift();
		signalRequest.send({"sessionId": root.sessionId, "data": root.inFlightSignal});
	}

	function finishSignal(){
		root.signalInFlight = false;
		root.inFlightSignal = "";
		root.flushSignals();
	}

	// The request of inFlightSignal failed: again after a pause, unless a newer hello replaced it.
	function retrySignal(message){
		if (!root.active || root.closeInFlight){
			root.signalFailures = 0;
			root.finishSignal();
			return;
		}
		if (root.signalFailures >= root.maxSignalRetries){
			root.signalFailures = 0;
			root.errorOccurred(message);
			root.finishSignal();
			return;
		}
		root.signalFailures++;
		let newerHello = false;
		for (let i = 0; i < root.pendingSignals.length; ++i){
			if (root.isHello(root.pendingSignals[i])){
				newerHello = true;
				break;
			}
		}
		if (!newerHello){
			root.pendingSignals.unshift(root.inFlightSignal);
		}
		root.inFlightSignal = "";
		signalRetryTimer.interval = Math.min(1000 * root.signalFailures, 5000);
		signalRetryTimer.restart();
	}

	// Request the close on the agent; local teardown goes through forgetSession only.
	function closeSession(){
		if (!root.active || root.closeInFlight){
			return;
		}
		root.closeInFlight = true;
		closeRequest.send({"sessionId": root.sessionId});
	}

	function catchUpEvents(silent){
		if (!root.active || eventsRequest.state === "Loading"){
			return;
		}
		root.catchUpSilent = silent === true;
		eventsRequest.send({"sessionId": root.sessionId, "fromSequence": root.nextSequence});
	}

	function startSubscription(){
		if (root.eventsSubscription && root.active){
			root.eventsSubscription.registerSubscription();
		}
	}

	function stopSubscription(){
		if (root.eventsSubscription){
			root.eventsSubscription.unRegisterSubscription();
		}
	}

	// One automatic re-subscribe with catch-up; a second loss marks connectionLost.
	function handleSubscriptionHealth(state){
		if (!root.active || root.closeInFlight){
			return;
		}
		if (state === "Ready" || state === "Registered" || state === "Processing"){
			if (!root.subscriptionEverHealthy){
				// Registered after events came: the agent would send them only with the next one.
				root.catchUpEvents();
			}
			root.subscriptionEverHealthy = true;
			if (root.connectionLost){
				root.connectionLost = false;
				root.resubscribeAttempted = false;
				root.catchUpEvents();
			}
			return;
		}
		if (state === "waiting" || !root.subscriptionEverHealthy){
			return;
		}
		if (state === "Error" || state === "unregistered" || state === ""){
			if (!root.resubscribeAttempted){
				root.resubscribeAttempted = true;
				root.stopSubscription();
				root.startSubscription();
				resubscribeCatchUpTimer.restart();
			}
			else{
				root.connectionLost = true;
			}
		}
	}

	function fieldValue(model, key, index){
		if (!model){
			return undefined;
		}
		if (typeof model.containsKey === "function"){
			if (index === undefined){
				return model.containsKey(key) ? model.getData(key) : undefined;
			}
			return model.containsKey(key, index) ? model.getData(key, index) : undefined;
		}
		if (index === undefined){
			return model[key];
		}
		let row = Array.isArray(model) ? model[index] : null;
		return row ? row[key] : undefined;
	}

	function itemsCount(model){
		if (!model){
			return 0;
		}
		if (typeof model.getItemsCount === "function"){
			return model.getItemsCount();
		}
		if (Array.isArray(model)){
			return model.length;
		}
		return 0;
	}

	// The subscription payload may come wrapped in its command id, or in data.
	function unwrapPayload(data){
		let commandId = "OnRemoteDesktopEventsChanged";
		if (!data || fieldValue(data, "events") !== undefined || fieldValue(data, "sessionId") !== undefined){
			return data;
		}
		let nested = fieldValue(data, commandId);
		if (nested){
			return nested;
		}
		let dataWrap = fieldValue(data, "data");
		if (dataWrap){
			nested = fieldValue(dataWrap, commandId);
			return nested ? nested : dataWrap;
		}
		return data;
	}

	function applyEvent(event){
		root.nextSequence = event.sequence + 1;
		if (event.kind === "SIGNAL"){
			if (event.data.length > 0){
				root.signalReceived(event.data);
			}
			return;
		}
		root.sessionState = event.state;
		root.reason = event.reason;
		if (event.state === "REJECTED" || event.state === "CLOSED"){
			root.forgetSession(event.state, event.reason);
		}
	}

	function applyEventsPayload(data){
		let payload = unwrapPayload(data);
		if (!payload){
			return;
		}
		let payloadSession = fieldValue(payload, "sessionId");
		if (payloadSession !== undefined && payloadSession !== null && payloadSession !== "" && String(payloadSession) !== root.sessionId){
			return;
		}

		// A chunk-less payload the server proxy makes when its own subscription to the agent is lost.
		let upstreamHealthy = fieldValue(payload, "upstreamHealthy");
		if (upstreamHealthy === false || upstreamHealthy === "false"){
			root.connectionLost = true;
			return;
		}
		root.connectionLost = false;

		let events = fieldValue(payload, "events");
		let count = itemsCount(events);
		for (let i = 0; i < count && root.active; ++i){
			let sequenceRaw = fieldValue(events, "sequence", i);
			let sequence = sequenceRaw !== undefined && sequenceRaw !== null && sequenceRaw !== "" ? parseInt(sequenceRaw) : -1;
			if (sequence < root.nextSequence){
				// Delivered already (a push and a catch-up overlap) or without a sequence.
				continue;
			}
			let event = {
				"sequence": sequence,
				"kind": String(fieldValue(events, "kind", i) || "STATE"),
				"state": String(fieldValue(events, "state", i) || ""),
				"reason": String(fieldValue(events, "reason", i) || ""),
				"data": String(fieldValue(events, "data", i) || "")
			};
			if (sequence > root.nextSequence){
				// Ahead of a gap: held until the events before it are there.
				root.pendingEvents[String(sequence)] = event;
				continue;
			}
			root.applyEvent(event);
			root.drainPendingEvents();
		}
		if (!root.active){
			return;
		}

		// The agent's cursor: events below it are gone from its buffer, not merely late.
		let reportedRaw = fieldValue(payload, "nextSequence");
		let reported = reportedRaw !== undefined && reportedRaw !== null && reportedRaw !== "" ? parseInt(reportedRaw) : -1;
		if (reported > root.nextSequence){
			root.nextSequence = reported;
			for (let key in root.pendingEvents){
				if (parseInt(key) < root.nextSequence){
					delete root.pendingEvents[key];
				}
			}
			root.drainPendingEvents();
		}

		let activeValue = fieldValue(payload, "active");
		if (root.active && (activeValue === false || activeValue === "false")){
			let stateValue = fieldValue(payload, "state");
			root.forgetSession(stateValue ? String(stateValue) : "CLOSED", root.reason);
		}
	}

	function drainPendingEvents(){
		let key = String(root.nextSequence);
		while (root.active && (key in root.pendingEvents)){
			let event = root.pendingEvents[key];
			delete root.pendingEvents[key];
			root.applyEvent(event);
			key = String(root.nextSequence);
		}
	}

	// The single local teardown: the helper ended the session, the close was answered, or it failed.
	function forgetSession(state, reason){
		if (!root.active){
			return;
		}
		root.stopSubscription();
		root.sessionId = "";
		root.sessionState = state;
		root.reason = reason;
		root.busy = false;
		root.closeInFlight = false;
		root.connectionLost = false;
		root.resubscribeAttempted = false;
		root.subscriptionEverHealthy = false;
		root.nextSequence = 0;
		root.pendingEvents = ({});
		root.pendingSignals = [];
		root.signalInFlight = false;
		root.inFlightSignal = "";
		root.signalFailures = 0;
		signalRetryTimer.stop();
		root.sessionEnded(state, reason);
	}

	property Timer resubscribeCatchUpTimer: Timer {
		interval: 400;
		repeat: false;

		onTriggered: {
			root.catchUpEvents();
		}
	}

	property Timer signalRetryTimer: Timer {
		repeat: false;

		onTriggered: {
			root.signalInFlight = false;
			root.flushSignals();
		}
	}

	// Until RemoteScreen is connected the signaling of the helper must not wait for a push.
	property Timer pollTimer: Timer {
		interval: 2000;
		repeat: true;
		running: root.active && !root.peerConnected && !root.closeInFlight;

		onTriggered: {
			root.catchUpEvents(true);
		}
	}

	property GqlRequestSender openRequest: GqlRequestSender {
		gqlCommandId: "OpenRemoteDesktopSession";
		requestType: 1;

		function getHeaders(){
			return root.getHeaders();
		}

		function createQueryParams(query, params){
			let inputParams = Gql.GqlObject("input");
			inputParams.InsertField("viewOnly", params["viewOnly"]);
			query.AddParam(inputParams);

			query.AddField(Gql.GqlObject("sessionId"));
			query.AddField(Gql.GqlObject("started"));
			query.AddField(Gql.GqlObject("unattended"));
		}

		function onResult(data){
			root.busy = false;
			let newSessionId = data.containsKey("sessionId") ? String(data.getData("sessionId")) : "";
			if (newSessionId.length === 0){
				root.errorOccurred(qsTr("The agent could not start the remote desktop."));
				return;
			}
			root.sessionId = newSessionId;
			root.sessionState = "STARTING";
			let unattendedValue = data.containsKey("unattended") ? data.getData("unattended") : false;
			root.unattended = unattendedValue === true || unattendedValue === "true";
			root.nextSequence = 0;
			root.pendingEvents = ({});
			root.pendingSignals = [];
			root.signalInFlight = false;
			root.closeInFlight = false;
			root.connectionLost = false;
			root.resubscribeAttempted = false;
			root.subscriptionEverHealthy = false;
			// The subscription sends from nextSequence on as it registers; the catch-up closes
			// the gap should it register late.
			root.startSubscription();
			root.catchUpEvents();
			root.sessionOpened(newSessionId);
		}

		function onError(message, type){
			root.busy = false;
			root.errorOccurred(message);
		}
	}

	property GqlRequestSender signalRequest: GqlRequestSender {
		gqlCommandId: "SendRemoteDesktopSignal";
		requestType: 1;

		function getHeaders(){
			return root.getHeaders();
		}

		function createQueryParams(query, params){
			let inputParams = Gql.GqlObject("input");
			inputParams.InsertField("sessionId", params["sessionId"]);
			inputParams.InsertField("data", params["data"]);
			query.AddParam(inputParams);

			query.AddField(Gql.GqlObject("accepted"));
		}

		function onResult(data){
			root.signalFailures = 0;
			root.finishSignal();
		}

		function onError(message, type){
			root.retrySignal(message);
		}
	}

	property GqlRequestSender closeRequest: GqlRequestSender {
		gqlCommandId: "CloseRemoteDesktopSession";
		requestType: 1;

		function getHeaders(){
			return root.getHeaders();
		}

		function createQueryParams(query, params){
			let inputParams = Gql.GqlObject("input");
			inputParams.InsertField("sessionId", params["sessionId"]);
			query.AddParam(inputParams);

			query.AddField(Gql.GqlObject("closed"));
		}

		function onResult(data){
			root.forgetSession("CLOSED", "operator");
		}

		function onError(message, type){
			// Local teardown even when the agent dropped the session already.
			root.forgetSession("CLOSED", "operator");
			root.errorOccurred(message);
		}
	}

	property GqlRequestSender eventsRequest: GqlRequestSender {
		gqlCommandId: "GetRemoteDesktopEvents";
		requestType: 0;

		function getHeaders(){
			return root.getHeaders();
		}

		function createQueryParams(query, params){
			let inputParams = Gql.GqlObject("input");
			inputParams.InsertField("sessionId", params["sessionId"]);
			inputParams.InsertField("fromSequence", params["fromSequence"]);
			query.AddParam(inputParams);

			let events = Gql.GqlObject("events");
			events.InsertField("sequence");
			events.InsertField("kind");
			events.InsertField("state");
			events.InsertField("reason");
			events.InsertField("data");
			query.AddField(events);

			query.AddField(Gql.GqlObject("sessionId"));
			query.AddField(Gql.GqlObject("nextSequence"));
			query.AddField(Gql.GqlObject("state"));
			query.AddField(Gql.GqlObject("active"));
		}

		function onResult(data){
			root.applyEventsPayload(data);
		}

		function onError(message, type){
			if (!root.catchUpSilent){
				root.errorOccurred(message);
			}
		}
	}
}
