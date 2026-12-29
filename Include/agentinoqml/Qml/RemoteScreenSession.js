.pragma library

// The connection of RemoteScreen.qml to the desktop helper of an agent (AgentinoDesktopHost) over WebRTC: signaling,
// the video, input, latency and the feedback of the helper's bitrate controller. Browser only (JQML v5): the item is
// loaded on the web only, the native client never compiles it. The module has no QML types: the item gives it a host
// and keeps the properties; node runs it with a stand-in for RTCPeerConnection (Tests/RemoteScreen).
//
//   var session = create(host)       the session of one item
//   session.start()                  a new connection: outgoingSignal({"type":"hello"}), the helper makes a new session
//   session.stop()                   the connection closed here; closing the session on the helper is the page's work
//   session.deliverSignal(data)      a message of the helper (an object or its JSON): welcome, offer, candidate, error
//   session.press/move/release/enter/leave/wheel/key    the input of the item (see below)
//   session.focusChanged(active), session.controlChanged(), session.resized()
//   session.releaseKeys(), session.requestKeyFrame(), session.toggleFullScreen(), session.report(), session.dispose()
//   session.selectMonitor(index), session.sendClipboard(text)
//
// The host is what the item gives:
//   dom                              the element of the item (Item.$dom of JQML v5), null in node: the video goes in it
//   width(), height()                the size of the item
//   controlEnabled(), autoReconnect(), clipboardSync(), hasFocus()
//   signal(data)                     emits outgoingSignal with the JSON text of a message to the helper
//   setState(state)                  idle, signaling, connecting, connected, disconnected, failed, closed, refused, unsupported
//   setViewOnly(viewOnly)            the helper's own word in welcome and format
//   setFormat(width, height)         the size of the remote desktop
//   setMonitors(monitors, monitor)   the monitors of the remote computer and the index of the one shown, when they change
//   setRemoteClipboard(text)         the last text copied on the remote computer
//   setStatistics(route, statistics) every second while connected
//   setCursor(css)                   the CSS cursor of the pointer over the item, "" for the arrow
//   focus()                          the item takes the active focus
//
// Signaling goes through QML: the page sends what the item emits to the helper (Agentino: GraphQL) and hands what comes
// back to deliverSignal(); the helper answers the hello with welcome and an offer, candidates go both ways. Video,
// input and timing then go over the peer connection:
// - the video is shown fitted into the item; the remote cursor is drawn over it, or is the local cursor while controlling;
// - presses, moves, the wheel and keys (by KeyboardEvent.code) go to the remote computer while the item may control it:
//   controlEnabled and not viewOnly. The item takes the press, so it gets the keys with the active focus; keys are
//   released when it loses the focus or the page is hidden;
// - the monitors of the remote computer come with every format; selectMonitor() shows another one (to every viewer
//   of the session: they share one capture);
// - the clipboard text goes both ways while the item may control: a copy on the remote computer is put on the local
//   clipboard (setRemoteClipboard too), the local text goes when the item gets the focus, the pointer or the page comes
//   back (the browser asks the user once whether the page may read the clipboard); sendClipboard() sends any text;
// - frame timings ("f", "fp") and clock pings give the latency; every 250 ms the queueing delay goes back ("fb") for
//   the helper's bitrate controller.

// Qt::MouseButton -> MouseEvent.button, what the helper takes
const DOM_BUTTONS = { 1: 0, 4: 1, 2: 2, 8: 3, 16: 4 };

const MAX_TIMINGS = 600;

// a larger text would not fit into one message of the data channel (the helper takes as much)
const MAX_CLIPBOARD_BYTES = 128 * 1024;

function nowMs(){
	return performance.timeOrigin + performance.now();
}

function percentile(values, p){
	if (!values.length){
		return null;
	}
	let sorted = values.slice().sort((a, b) => a - b);
	return sorted[Math.min(sorted.length - 1, Math.floor(p * sorted.length))];
}

// texts that differ only in their line ends are the same text (Windows ends lines with CR LF)
function sameText(a, b){
	return typeof a === "string" && typeof b === "string" && a.replace(/\r\n/g, "\n") === b.replace(/\r\n/g, "\n");
}

// the bytes of the text in UTF-8, as the helper counts them
function utf8Length(text){
	let length = 0;
	for (let char of text){
		let code = char.codePointAt(0);
		length += code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
	}
	return length;
}

function browserClipboard(){
	return typeof navigator !== "undefined" && navigator.clipboard ? navigator.clipboard : null;
}

// the ICE servers of the helper's welcome as RTCPeerConnection takes them: a URL, or an RTCIceServer (TURN with its
// credentials); anything else is left out
function iceServerList(servers){
	let list = [];
	for (let server of servers){
		if (typeof server === "string" && server){
			list.push({ urls: server });
		}
		else if (server && typeof server === "object" && typeof server.urls === "string" && server.urls){
			let item = { urls: server.urls };
			if (typeof server.username === "string" && server.username){
				item.username = server.username;
				item.credential = typeof server.credential === "string" ? server.credential : "";
			}
			list.push(item);
		}
	}
	return list;
}

// the monitors of the helper's format as the item gives them: [{ name, x, y, width, height, primary }]; what is not a
// monitor is left out
function monitorList(monitors){
	let list = [];
	if (!Array.isArray(monitors)){
		return list;
	}
	for (let monitor of monitors){
		if (!monitor || typeof monitor !== "object"){
			continue;
		}
		let width = monitor.w | 0;
		let height = monitor.h | 0;
		if (width <= 0 || height <= 0){
			continue;
		}
		list.push({
			name: typeof monitor.name === "string" ? monitor.name : "",
			x: monitor.x | 0,
			y: monitor.y | 0,
			width: width,
			height: height,
			primary: !!monitor.primary,
		});
	}
	return list;
}

function create(host){
	let pc = null;
	let control = null;
	let fast = null;
	let queue = Promise.resolve();
	let format = null;
	let hostStats = {};
	let cursorShape = null; // { canvas, w, h, hx, hy, hotX, hotY }
	let cursorCss = null;
	let cursorPos = { x: 0, y: 0, v: false };
	let pointerInside = false;
	let lastPointer = null; // the last point of the local pointer in the scene
	let wheelRemainder = { x: 0, y: 0 };
	let timers = [];
	let reconnectTimer = null;
	let stopped = true;
	let disposed = false;
	let state = "idle";
	let viewOnly = false;
	let video = null;
	let cursorImage = null;
	let onVisibility = null;
	let onWindowFocus = null;
	let clipboardText = null; // the text both computers have, as far as the item knows
	let monitorsJson = null; // the monitors last given to the host

	// the measurements of a connection: counters and clock of another one would give wrong rates and delays
	let frames, pacerDelays, havePacer, clockSamples, clock, latency, rtcStats, lastInbound, lastQueueMs, route;
	function resetMeasurements(){
		frames = new Map(); // rtp timestamp -> the helper's timing of the frame
		pacerDelays = new Map(); // rtp timestamp -> ms the frame waited in the helper's pacer
		havePacer = false;
		clockSamples = [];
		clock = { offset: null, rtt: null };
		latency = [];
		rtcStats = {};
		lastInbound = null;
		lastQueueMs = null;
		route = "";
	}
	resetMeasurements();

	if (host.dom && typeof document !== "undefined"){
		video = document.createElement("video");
		video.muted = true;
		video.autoplay = true;
		video.playsInline = true;
		video.style.cssText = "position:absolute;left:0;top:0;width:100%;height:100%;object-fit:contain;pointer-events:none;";
		video.addEventListener("resize", () => applyCursor());
		host.dom.appendChild(video);
		cursorImage = document.createElement("img");
		cursorImage.style.cssText = "position:absolute;left:0;top:0;pointer-events:none;display:none;";
		cursorImage.alt = "";
		host.dom.appendChild(cursorImage);
		onVisibility = () => {
			if (document.hidden){
				releaseKeys();
			}
		};
		document.addEventListener("visibilitychange", onVisibility);
		onWindowFocus = () => {
			if (host.hasFocus()){
				pullClipboard();
			}
		};
		window.addEventListener("focus", onWindowFocus);
	}

	// ---- signaling ------------------------------------------------------------------------------------------------

	function start(){
		closePeer();
		stopped = false;
		setState("signaling");
		emitSignal({ type: "hello" });
	}

	function stop(){
		stopped = true;
		closePeer();
		setState("closed");
	}

	// in order: a candidate must not overtake the offer
	function deliverSignal(data){
		let message = data;
		if (typeof data === "string"){
			try {
				message = JSON.parse(data);
			}
			catch (error){
				console.warn("RemoteScreen: a signal that is not JSON");
				return;
			}
		}
		if (!message || typeof message !== "object"){
			return;
		}
		queue = queue.then(() => onSignal(message)).catch((error) => console.warn("RemoteScreen:", error));
	}

	async function onSignal(message){
		if (disposed || stopped){
			return;
		}
		switch (message.type){
		case "welcome":
			setViewOnly(!!message.viewOnly);
			createPeer(Array.isArray(message.iceServers) ? message.iceServers : []);
			break;
		case "offer": {
			let connection = pc;
			if (!connection){
				return;
			}
			await connection.setRemoteDescription({ type: "offer", sdp: message.sdp });
			let answer = await connection.createAnswer();
			await connection.setLocalDescription(answer);
			if (connection === pc){
				emitSignal({ type: "answer", sdp: connection.localDescription.sdp });
			}
			break;
		}
		case "candidate":
			if (!pc){
				return;
			}
			try {
				await pc.addIceCandidate({ candidate: message.candidate, sdpMid: message.mid });
			}
			catch (error){
				console.warn("RemoteScreen: addIceCandidate", error);
			}
			break;
		case "error":
			closePeer();
			stopped = true;
			setState("refused");
			break;
		}
	}

	function emitSignal(message){
		host.signal(JSON.stringify(message));
	}

	function setState(value){
		state = value;
		host.setState(value);
	}

	function setViewOnly(value){
		if (viewOnly === value){
			return;
		}
		viewOnly = value;
		host.setViewOnly(value);
		applyCursor();
	}

	// ---- the peer connection --------------------------------------------------------------------------------------

	function createPeer(iceServers){
		closePeer();
		resetMeasurements();
		if (typeof RTCPeerConnection === "undefined"){
			setState("unsupported");
			return;
		}
		let connection;
		try {
			connection = new RTCPeerConnection({ iceServers: iceServerList(iceServers) });
		}
		catch (error){
			// a server the browser does not take: the local network still works without them
			console.warn("RemoteScreen: ICE servers not taken,", error);
			connection = new RTCPeerConnection();
		}
		pc = connection;
		setState("connecting");
		connection.onicecandidate = (event) => {
			if (connection === pc && event.candidate && event.candidate.candidate){
				emitSignal({ type: "candidate", candidate: event.candidate.candidate, mid: event.candidate.sdpMid });
			}
		};
		connection.ontrack = (event) => {
			if (connection !== pc){
				return;
			}
			// shown as soon as it comes: the helper also sends playout-delay 0
			if ("jitterBufferTarget" in event.receiver){
				event.receiver.jitterBufferTarget = 0;
			}
			else {
				event.receiver.playoutDelayHint = 0;
			}
			if (!video){
				return;
			}
			video.srcObject = event.streams[0] || new MediaStream([event.track]);
			let played = video.play();
			if (played && played.catch){
				played.catch(() => {});
			}
			if ("requestVideoFrameCallback" in video){
				video.requestVideoFrameCallback((now, metadata) => onVideoFrame(connection, metadata));
			}
		};
		connection.ondatachannel = (event) => {
			if (connection !== pc){
				return;
			}
			let channel = event.channel;
			if (channel.label === "control"){
				control = channel;
				channel.onopen = () => startPing();
				channel.onmessage = (e) => onChannelMessage(e.data);
			}
			else if (channel.label === "fast"){
				fast = channel;
				channel.onmessage = (e) => onChannelMessage(e.data);
			}
		};
		connection.onconnectionstatechange = () => {
			if (connection !== pc){
				return;
			}
			let connectionState = connection.connectionState;
			setState(connectionState);
			if (connectionState === "failed"){
				scheduleReconnect(connection, 2000, null);
			}
			// ICE takes ~30 s to call it failed (the helper went away): do not wait that long
			else if (connectionState === "disconnected"){
				scheduleReconnect(connection, 3000, "disconnected");
			}
		};
		timers.push(setInterval(() => sendFeedback(), 250));
		timers.push(setInterval(() => collectStats(), 1000));
		publishCursor();
	}

	function scheduleReconnect(connection, delay, stillIn){
		if (!host.autoReconnect()){
			return;
		}
		clearTimeout(reconnectTimer);
		reconnectTimer = setTimeout(() => {
			reconnectTimer = null;
			if (disposed || stopped || connection !== pc){
				return;
			}
			if (stillIn && connection.connectionState !== stillIn){
				return;
			}
			start();
		}, delay);
	}

	function closePeer(){
		clearTimeout(reconnectTimer);
		reconnectTimer = null;
		for (let timer of timers){
			clearInterval(timer);
		}
		timers = [];
		let connection = pc;
		pc = null;
		control = null;
		fast = null;
		if (connection){
			connection.onicecandidate = connection.ontrack = connection.ondatachannel = connection.onconnectionstatechange = null;
			connection.close();
		}
		if (video){
			video.srcObject = null;
		}
		cursorPos = { x: 0, y: 0, v: false };
		updateCursorImage();
		publishCursor();
	}

	// ---- messages of the helper -----------------------------------------------------------------------------------

	function onChannelMessage(data){
		let message;
		try {
			message = JSON.parse(data);
		}
		catch (error){
			return;
		}
		switch (message.t){
		case "f":
			frames.set(message.r, message);
			if (frames.size > MAX_TIMINGS){
				frames.delete(frames.keys().next().value);
			}
			break;
		case "fp":
			// may come before "f": both go when the frame is handed over, from different threads
			havePacer = true;
			pacerDelays.set(message.r, message.p);
			if (pacerDelays.size > MAX_TIMINGS){
				pacerDelays.delete(pacerDelays.keys().next().value);
			}
			break;
		case "pong": {
			let rtt = nowMs() - message.c;
			clockSamples.push({ rtt: rtt, offset: message.h - (message.c + rtt / 2) });
			if (clockSamples.length > 20){
				clockSamples.shift();
			}
			// the sample with the smallest round trip has the smallest error of the offset
			let best = clockSamples.reduce((a, b) => (b.rtt < a.rtt ? b : a));
			clock = { offset: best.offset, rtt: rtt };
			break;
		}
		case "format": {
			format = message;
			host.setFormat(message.cw | 0, message.ch | 0);
			let monitors = monitorList(message.monitors);
			let monitor = Number.isInteger(message.monitor) && message.monitor < monitors.length ? message.monitor : -1;
			let json = JSON.stringify([monitors, monitor]);
			if (json !== monitorsJson){
				monitorsJson = json;
				host.setMonitors(monitors, monitor);
			}
			setViewOnly(!!message.viewOnly);
			applyCursor();
			break;
		}
		case "stats":
			hostStats = message;
			break;
		case "cursor":
			buildCursor(message);
			break;
		case "cp":
			cursorPos = message;
			updateCursorImage();
			break;
		case "clip":
			if (typeof message.text !== "string"){
				break;
			}
			clipboardText = message.text;
			host.setRemoteClipboard(message.text);
			if (host.clipboardSync()){
				let clipboard = browserClipboard();
				// without the focus of the page the browser refuses: the text stays in remoteClipboard
				if (clipboard && clipboard.writeText){
					clipboard.writeText(message.text).catch(() => {});
				}
			}
			break;
		}
	}

	function startPing(){
		let channel = control;
		let ping = () => {
			if (channel === control){
				sendControl({ t: "ping", c: nowMs() });
			}
		};
		// a burst first for a quick estimate of the offset, then once a second
		for (let i = 0; i < 5; ++i){
			setTimeout(ping, i * 100);
		}
		timers.push(setInterval(ping, 1000));
	}

	function sendControl(message){
		if (!control || control.readyState !== "open"){
			return false;
		}
		control.send(JSON.stringify(message));
		return true;
	}

	function sendFast(message){
		if (fast && fast.readyState === "open"){
			fast.send(JSON.stringify(message));
		}
	}

	// ---- latency and the feedback of the bitrate controller -------------------------------------------------------

	function onVideoFrame(connection, metadata){
		if (connection !== pc || !video){
			return;
		}
		let frame = frames.get(metadata.rtpTimestamp);
		if (frame && clock.offset !== null){
			let captureLocal = frame.c - clock.offset;
			let display = performance.timeOrigin + metadata.expectedDisplayTime;
			let receive = metadata.receiveTime !== undefined ? performance.timeOrigin + metadata.receiveTime : null;
			latency.push({
				at: nowMs(),
				total: display - captureLocal,
				host: frame.h,
				network: receive !== null ? receive - (captureLocal + frame.h) : null,
				r: metadata.rtpTimestamp,
				render: receive !== null ? display - receive : null,
			});
			if (latency.length > MAX_TIMINGS){
				latency.shift();
			}
		}
		video.requestVideoFrameCallback((now, next) => onVideoFrame(connection, next));
	}

	// the wait of the frame in the helper's own pacer: 0 without pacing, undefined while its "fp" has not come
	function pacerOf(sample){
		return havePacer ? pacerDelays.get(sample.r) : 0;
	}

	// the network path without the pacer: what congestion shows in
	function pathOf(sample){
		let pacer = pacerOf(sample);
		return sample.network !== null && pacer !== undefined ? sample.network - pacer : null;
	}

	// the queueing delay: the path delay now over its least of the last 10 s (the clock offset cancels out). The
	// feedback goes without frames too: else the helper falls back to the browser's REMB, far too low on a still screen
	function sendFeedback(){
		let now = nowMs();
		let network = latency.filter((s) => s.at >= now - 10000 && pathOf(s) !== null);
		let recent = network.filter((s) => s.at >= now - 500).map((s) => pathOf(s));
		// a still screen sends a few frames a second: the last ones of 2 s
		if (recent.length < 3){
			recent = network.filter((s) => s.at >= now - 2000).slice(-3).map((s) => pathOf(s));
		}
		let queueMs = recent.length ? percentile(recent, 0.5) - Math.min.apply(null, network.map((s) => pathOf(s))) : 0;
		sendControl({ t: "fb", q: Math.round(queueMs * 10) / 10, kbps: rtcStats.kbps || 0, loss: rtcStats.lossRatio || 0 });
		lastQueueMs = queueMs;
	}

	function latencySummary(windowMs){
		let since = nowMs() - windowMs;
		let samples = latency.filter((s) => s.at >= since);
		let pick = (get) => samples.map(get).filter((v) => v !== null && v !== undefined && Number.isFinite(v));
		return {
			frames: samples.length,
			median: percentile(pick((s) => s.total), 0.5),
			p95: percentile(pick((s) => s.total), 0.95),
			host: percentile(pick((s) => s.host), 0.5),
			network: percentile(pick((s) => s.network), 0.5),
			pacer: percentile(pick((s) => pacerOf(s)), 0.5),
			path: percentile(pick((s) => pathOf(s)), 0.5),
			render: percentile(pick((s) => s.render), 0.5),
		};
	}

	async function collectStats(){
		let connection = pc;
		if (!connection){
			return;
		}
		let report = await connection.getStats();
		if (connection !== pc){
			return;
		}
		let inbound = null;
		let pairId = null;
		let byId = new Map();
		report.forEach((s) => {
			byId.set(s.id, s);
			if (s.type === "inbound-rtp" && s.kind === "video"){
				inbound = s;
			}
			if (s.type === "transport" && s.selectedCandidatePairId){
				pairId = s.selectedCandidatePairId;
			}
		});
		let stats = {};
		if (inbound){
			let previous = lastInbound;
			stats = {
				width: inbound.frameWidth, height: inbound.frameHeight, fps: inbound.framesPerSecond,
				decoder: inbound.decoderImplementation, hardwareDecoder: inbound.powerEfficientDecoder,
				packetsLost: inbound.packetsLost, framesDropped: inbound.framesDropped, kbps: null, lossRatio: 0,
			};
			if (previous){
				let seconds = (inbound.timestamp - previous.timestamp) / 1000;
				stats.kbps = seconds > 0 ? ((inbound.bytesReceived - previous.bytesReceived) * 8) / seconds / 1000 : null;
				// losses that NACK repaired are not in packetsLost: the NACKs count too
				let packets = inbound.packetsReceived - previous.packetsReceived;
				let lost = Math.max(0, inbound.packetsLost - previous.packetsLost);
				let nacks = (inbound.nackCount || 0) - (previous.nackCount || 0);
				stats.lossRatio = packets + lost > 0 ? Math.min(1, (lost + nacks) / (packets + lost)) : 0;
			}
			lastInbound = inbound;
		}
		let pair = pairId ? byId.get(pairId) : null;
		if (pair){
			let local = byId.get(pair.localCandidateId);
			let remote = byId.get(pair.remoteCandidateId);
			stats.rttMs = pair.currentRoundTripTime !== undefined ? pair.currentRoundTripTime * 1000 : null;
			route = local && remote ? local.candidateType + "/" + local.protocol + " - " + remote.candidateType : "";
		}
		rtcStats = stats;
		let summary = latencySummary(3000);
		let currentFormat = format || {};
		host.setStatistics(route, {
			latencyMs: summary.median, latencyP95Ms: summary.p95, hostMs: summary.host, networkMs: summary.network,
			renderMs: summary.render, queueMs: lastQueueMs, pingMs: clock.rtt,
			width: stats.width || 0, height: stats.height || 0, fps: stats.fps || 0, kbps: stats.kbps,
			targetKbps: hostStats.target ? hostStats.target / 1000 : null, lossRatio: stats.lossRatio || 0, rttMs: stats.rttMs,
			encoder: currentFormat.encoder || "", hardwareEncoder: !!currentFormat.hw, decoder: stats.decoder || "", route: route,
		});
	}

	// what the viewer measured over the last 10 s, for a problem report
	function report(){
		return {
			when: new Date().toISOString(),
			state: state,
			route: route,
			latencyMs: Object.assign({ queue: lastQueueMs }, latencySummary(10000)),
			pingRttMs: clock.rtt,
			video: rtcStats,
			host: hostStats,
			format: format,
			userAgent: typeof navigator !== "undefined" ? navigator.userAgent : "",
		};
	}

	// ---- the remote cursor ----------------------------------------------------------------------------------------

	function buildCursor(message){
		if (typeof document === "undefined"){
			return;
		}
		let bytes = Uint8ClampedArray.from(atob(message.d), (c) => c.charCodeAt(0));
		if (!message.w || !message.h || bytes.length !== message.w * message.h * 4){
			return;
		}
		let canvas = document.createElement("canvas");
		canvas.width = message.w;
		canvas.height = message.h;
		canvas.getContext("2d").putImageData(new ImageData(bytes, message.w, message.h), 0, 0);
		cursorShape = { canvas: canvas, w: message.w, h: message.h, hx: message.hx, hy: message.hy };
		applyCursor();
	}

	// the rectangle the video is shown in, in the coordinates of the item (object-fit: contain)
	function contentRect(){
		let width = video && video.videoWidth ? video.videoWidth : format ? format.cw : 0;
		let height = video && video.videoHeight ? video.videoHeight : format ? format.ch : 0;
		let w = host.width();
		let h = host.height();
		if (!width || !height || w <= 0 || h <= 0){
			return null;
		}
		let scale = Math.min(w / width, h / height);
		let cw = width * scale;
		let ch = height * scale;
		return { x: (w - cw) / 2, y: (h - ch) / 2, width: cw, height: ch };
	}

	// the shape scaled as the desktop is: a remote pixel to CSS pixels
	function applyCursor(){
		let shape = cursorShape;
		let css = null;
		if (shape && cursorImage){
			let rect = contentRect();
			let desktopWidth = format ? format.cw : 0;
			let scale = rect && desktopWidth ? rect.width / desktopWidth : 1;
			let w = Math.max(1, Math.round(shape.w * scale));
			let h = Math.max(1, Math.round(shape.h * scale));
			let scaled = document.createElement("canvas");
			scaled.width = w;
			scaled.height = h;
			let context = scaled.getContext("2d");
			context.imageSmoothingEnabled = scale < 1;
			context.drawImage(shape.canvas, 0, 0, w, h);
			let url = scaled.toDataURL("image/png");
			shape.hotX = Math.round(shape.hx * scale);
			shape.hotY = Math.round(shape.hy * scale);
			cursorImage.src = url;
			cursorImage.style.width = w + "px";
			cursorImage.style.height = h + "px";
			// Chrome takes no CSS cursor above 128 px
			if (w <= 128 && h <= 128){
				css = "url(" + url + ") " + shape.hotX + " " + shape.hotY + ", default";
			}
		}
		cursorCss = css;
		updateCursorImage();
		publishCursor();
	}

	// the remote position is drawn unless the local pointer, inside and controlling, has the remote shape
	function updateCursorImage(){
		if (!cursorImage){
			return;
		}
		let shape = cursorShape;
		let rect = contentRect();
		let show = !!shape && !!rect && cursorPos.v && !(canControl() && pointerInside && cursorCss);
		cursorImage.style.display = show ? "" : "none";
		if (!show){
			return;
		}
		cursorImage.style.left = (rect.x + cursorPos.x * rect.width - (shape.hotX || 0)) + "px";
		cursorImage.style.top = (rect.y + cursorPos.y * rect.height - (shape.hotY || 0)) + "px";
	}

	// the pointer over the item has the remote shape while the item controls
	function publishCursor(){
		host.setCursor(canControl() && cursorCss ? cursorCss : "");
	}

	// ---- input ----------------------------------------------------------------------------------------------------

	function canControl(){
		return host.controlEnabled() && !viewOnly && !!pc;
	}

	// a point of the item to the desktop (0..1 of its width and height), clamped to the video
	function remotePoint(x, y){
		let rect = contentRect();
		if (!rect){
			return null;
		}
		let clamp = (v) => Math.min(1, Math.max(0, v));
		return { x: clamp((x - rect.x) / rect.width), y: clamp((y - rect.y) / rect.height) };
	}

	// The hover comes again at a pointer that stands still (a scene change). Only a pointer that moved in the scene may
	// move the remote cursor: a repeated move would take the cursor from the user of the remote computer and put it
	// back where the operator's pointer rests.
	function pointerMoved(scene){
		let last = lastPointer;
		lastPointer = { x: scene.x, y: scene.y };
		return !!last && (last.x !== scene.x || last.y !== scene.y);
	}

	function sendMove(scene, x, y){
		if (!pointerMoved(scene) || !canControl()){
			return;
		}
		let p = remotePoint(x, y);
		if (p){
			sendFast({ t: "mm", x: p.x, y: p.y });
		}
	}

	// The input of the item: x, y are points of the item, scene the same point in the scene; buttons are Qt::MouseButton.
	// The press is taken whether or not the item controls: the keys come with the focus.
	function press(scene, x, y, button){
		pointerMoved(scene);
		host.focus();
		if (canControl()){
			let p = remotePoint(x, y);
			if (p){
				sendControl({ t: "md", b: DOM_BUTTONS[button] || 0, x: p.x, y: p.y });
			}
		}
	}

	function move(scene, x, y){
		sendMove(scene, x, y);
	}

	function release(scene, x, y, button){
		pointerMoved(scene);
		if (!canControl()){
			return;
		}
		let p = remotePoint(x, y);
		if (p){
			sendControl({ t: "mu", b: DOM_BUTTONS[button] || 0, x: p.x, y: p.y });
		}
	}

	function enter(scene, x, y){
		if (host.hasFocus()){
			pullClipboard();
		}
		pointerInside = true;
		updateCursorImage();
		sendMove(scene, x, y);
	}

	function leave(){
		pointerInside = false;
		updateCursorImage();
	}

	// Windows takes 120 a notch, as angleDelta; the pixels of a touchpad are kept to their fractions. False when the
	// item does not control: the wheel goes on to the items below.
	function wheel(angleDelta, pixelDelta){
		if (!canControl()){
			return false;
		}
		let fine = pixelDelta && (pixelDelta.x || pixelDelta.y);
		wheelRemainder.x += fine ? -pixelDelta.x * 1.2 : -angleDelta.x;
		wheelRemainder.y += fine ? pixelDelta.y * 1.2 : angleDelta.y;
		let dx = Math.trunc(wheelRemainder.x);
		let dy = Math.trunc(wheelRemainder.y);
		wheelRemainder.x -= dx;
		wheelRemainder.y -= dy;
		if (dx || dy){
			sendControl({ t: "wh", dx: dx, dy: dy });
		}
		return true;
	}

	// a key by its place (KeyboardEvent.code), the repeats too: Windows does not repeat keys put in. True when the key
	// went to the remote computer
	function key(code, pressed){
		if (!canControl() || !code){
			return false;
		}
		sendControl({ t: pressed ? "kd" : "ku", code: code });
		return true;
	}

	function focusChanged(active){
		if (!active){
			releaseKeys();
		}
		else {
			pullClipboard();
		}
	}

	// the local clipboard text, when it is new, goes to the remote computer
	function pullClipboard(){
		if (!host.clipboardSync() || !canControl()){
			return;
		}
		let clipboard = browserClipboard();
		if (!clipboard || !clipboard.readText){
			return;
		}
		clipboard.readText().then((text) => {
			if (text && !sameText(text, clipboardText)){
				sendClipboard(text);
			}
		}).catch(() => {});
	}

	// the text onto the clipboard of the remote computer; false when the item may not control or the text is too long
	function sendClipboard(text){
		if (typeof text !== "string" || !text || !canControl()){
			return false;
		}
		if (utf8Length(text) > MAX_CLIPBOARD_BYTES){
			return false;
		}
		if (!sendControl({ t: "clip", text: text })){
			return false;
		}
		clipboardText = text;
		return true;
	}

	// another monitor of the remote computer (an index of monitors, -1: the primary one); false when not connected
	function selectMonitor(index){
		if (!Number.isInteger(index) || index < -1){
			return false;
		}
		return sendControl({ t: "monitor", index: index });
	}

	function controlChanged(){
		if (!host.controlEnabled()){
			releaseKeys();
		}
		applyCursor();
	}

	function resized(){
		applyCursor();
	}

	// the keys and buttons held on the remote computer go up
	function releaseKeys(){
		sendControl({ t: "release" });
	}

	// a key frame at once, for a picture broken by losses
	function requestKeyFrame(){
		sendControl({ t: "key" });
	}

	// the page in full screen; there Win, Alt+Tab and Esc go to the remote computer (Keyboard Lock, secure pages)
	function toggleFullScreen(){
		if (typeof document === "undefined"){
			return;
		}
		if (document.fullscreenElement){
			document.exitFullscreen().catch(() => {});
			return;
		}
		document.documentElement.requestFullscreen().then(() => {
			if (navigator.keyboard && navigator.keyboard.lock){
				navigator.keyboard.lock().catch(() => {});
			}
			host.focus();
		}).catch(() => {});
	}

	function dispose(){
		if (disposed){
			return;
		}
		stopped = true;
		closePeer();
		disposed = true;
		if (onVisibility){
			document.removeEventListener("visibilitychange", onVisibility);
		}
		onVisibility = null;
		if (onWindowFocus){
			window.removeEventListener("focus", onWindowFocus);
		}
		onWindowFocus = null;
		video = null;
		cursorImage = null;
	}

	return {
		start: start,
		stop: stop,
		deliverSignal: deliverSignal,
		press: press,
		move: move,
		release: release,
		enter: enter,
		leave: leave,
		wheel: wheel,
		key: key,
		focusChanged: focusChanged,
		controlChanged: controlChanged,
		resized: resized,
		releaseKeys: releaseKeys,
		requestKeyFrame: requestKeyFrame,
		selectMonitor: selectMonitor,
		sendClipboard: sendClipboard,
		toggleFullScreen: toggleFullScreen,
		report: report,
		dispose: dispose,
		isStopped: () => stopped,
	};
}
