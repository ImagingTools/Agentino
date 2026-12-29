// Tests of Include/agentinoqml/Qml/RemoteScreenSession.js, the connection of RemoteScreen.qml to the desktop helper: the
// module is a QML JavaScript library, so it is read as a text and run in a vm with a stand-in for RTCPeerConnection and
// a host in place of the item.
//   - signaling through QML: start() gives a hello, welcome makes the peer connection with the helper's ICE servers, the
//     offer is answered, candidates go both ways, an error refuses; stop() closes the connection;
//   - the connection state, viewOnly and the size of the desktop as the helper gives them;
//   - input over the data channels: presses (Qt buttons as DOM buttons), moves, the wheel in Windows units, keys by code,
//     points of the item as fractions of the video fitted in it; nothing while view-only or not controlling;
//   - TURN servers with their credentials, servers the browser does not take leave the local network;
//   - the monitors of the format, selectMonitor() asks the helper for another one;
//   - the clipboard text both ways while controlling, with a browser clipboard (navigator.clipboard) of the test;
//   - the feedback of the bitrate controller goes every 250 ms.
// node --test Tests/RemoteScreen/session.test.mjs

import assertModule from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

// the values of the module come from another realm of the vm: they are compared as plain data
const plain = (value) => JSON.parse(JSON.stringify(value));
const assert = {
	deepEqual: (actual, expected, message) => assertModule.deepEqual(plain(actual), plain(expected), message),
	equal: (actual, expected, message) => assertModule.equal(actual, expected, message),
	ok: (value, message) => assertModule.ok(value, message),
};

const here = path.dirname(fileURLToPath(import.meta.url));
const source = fs.readFileSync(path.join(here, '..', '..', 'Include', 'agentinoqml', 'Qml', 'RemoteScreenSession.js'), 'utf8').replace(/^\.pragma library/m, '');

const tick = () => new Promise((resolve) => setTimeout(resolve, 0));

class FakeChannel {
	constructor(label) {
		this.label = label;
		this.readyState = 'open';
		this.sent = [];
	}
	send(data) { this.sent.push(JSON.parse(data)); }
}

class FakePeerConnection {
	constructor(config) {
		this.config = config;
		this.connectionState = 'new';
		this.calls = [];
		this.closed = false;
		FakePeerConnection.made.push(this);
	}
	async setRemoteDescription(description) { this.calls.push(['remote', description]); }
	async createAnswer() { return { type: 'answer', sdp: 'answer-sdp' }; }
	async setLocalDescription(description) { this.localDescription = description; }
	async addIceCandidate(candidate) { this.calls.push(['candidate', candidate]); }
	async getStats() { return new Map(); }
	close() { this.closed = true; }
	// the helper opens its channels
	open() {
		const control = new FakeChannel('control');
		const fast = new FakeChannel('fast');
		this.ondatachannel({ channel: control });
		this.ondatachannel({ channel: fast });
		return { control, fast };
	}
	setState(state) {
		this.connectionState = state;
		this.onconnectionstatechange();
	}
}
FakePeerConnection.made = [];

// the browser clipboard of a test; reads and writes are counted
function fakeClipboard(text) {
	return {
		text, reads: 0, writes: [],
		readText() { this.reads++; return Promise.resolve(this.text); },
		writeText(value) { this.writes.push(value); return Promise.resolve(); },
	};
}

// The module in a context of its own: peerConnection null is a browser without WebRTC, clipboard a navigator.clipboard.
function loadModule(options = {}) {
	const context = { console, performance, setTimeout, clearTimeout, setInterval, clearInterval };
	if (options.peerConnection !== null) {
		context.RTCPeerConnection = options.peerConnection || FakePeerConnection;
	}
	if (options.clipboard) {
		context.navigator = { clipboard: options.clipboard };
	}
	return vm.runInNewContext(`${source}\n({ create })`, context);
}

// the sessions of a case are stopped after it, passed or not: their timers would keep the run going
const live = [];
test.afterEach(() => {
	for (const screen of live.splice(0)) {
		screen.session.dispose();
	}
});

// A session with a host that keeps what the item would: the item is 960x600 at x in the scene
function screen(options = {}) {
	FakePeerConnection.made.length = 0;
	const module = loadModule(options);
	const item = {
		x: 0, width: 960, height: 600, controlEnabled: true, autoReconnect: true, clipboardSync: true, activeFocus: false, focused: 0,
		connectionState: 'idle', viewOnly: false, remoteWidth: 0, remoteHeight: 0, monitors: null, monitor: -1, remoteClipboard: '',
		route: '', statistics: null, cursor: '',
	};
	const signals = [];
	const session = module.create({
		dom: null,
		width: () => item.width,
		height: () => item.height,
		controlEnabled: () => item.controlEnabled,
		autoReconnect: () => item.autoReconnect,
		clipboardSync: () => item.clipboardSync,
		hasFocus: () => item.activeFocus,
		signal: (data) => signals.push(JSON.parse(data)),
		setState: (state) => { item.connectionState = state; },
		setViewOnly: (viewOnly) => { item.viewOnly = viewOnly; },
		setFormat: (width, height) => { item.remoteWidth = width; item.remoteHeight = height; },
		setMonitors: (monitors, monitor) => { item.monitors = monitors; item.monitor = monitor; },
		setRemoteClipboard: (text) => { item.remoteClipboard = text; },
		setStatistics: (route, statistics) => { item.route = route; item.statistics = statistics; },
		setCursor: (css) => { item.cursor = css; },
		focus: () => { item.focused++; },
	});
	// a point of the item in the scene, as MouseArea.mapToItem(null, x, y) gives it
	const scene = (x, y) => ({ x: x + item.x, y });
	const result = { item, signals, session, scene };
	live.push(result);
	return result;
}

// a connected viewer: welcome, offer, the channels, the desktop 1920x1080 shown in 960x540 at y 30
async function connected(viewOnly = false, options = {}) {
	const result = screen(options);
	result.session.start();
	result.session.deliverSignal(JSON.stringify({ type: 'welcome', session: 1, viewOnly, iceServers: ['stun:stun.example:3478'] }));
	result.session.deliverSignal({ type: 'offer', sdp: 'offer-sdp' });
	await tick();
	const pc = FakePeerConnection.made[0];
	const channels = pc.open();
	channels.control.onmessage({ data: JSON.stringify({ t: 'format', cw: 1920, ch: 1080, viewOnly }) });
	pc.setState('connected');
	return { ...result, pc, ...channels };
}

test('start gives a hello, welcome makes the connection, the offer is answered', async () => {
	const { item, signals, session } = screen();
	assert.equal(item.connectionState, 'idle');
	session.start();
	assert.deepEqual(signals, [{ type: 'hello' }]);
	assert.equal(item.connectionState, 'signaling');
	session.deliverSignal(JSON.stringify({ type: 'welcome', session: 1, viewOnly: true, iceServers: ['stun:a:1', 'turn:b:2'] }));
	session.deliverSignal(JSON.stringify({ type: 'offer', sdp: 'offer-sdp' }));
	session.deliverSignal(JSON.stringify({ type: 'candidate', candidate: 'candidate:1 1 udp 1 10.0.0.1 5000 typ host', mid: '0' }));
	await tick();
	await tick();
	const pc = FakePeerConnection.made[0];
	assert.deepEqual(pc.config, { iceServers: [{ urls: 'stun:a:1' }, { urls: 'turn:b:2' }] });
	assert.equal(item.viewOnly, true);
	assert.equal(item.connectionState, 'connecting');
	assert.deepEqual(pc.calls[0], ['remote', { type: 'offer', sdp: 'offer-sdp' }]);
	assert.deepEqual(pc.calls[1], ['candidate', { candidate: 'candidate:1 1 udp 1 10.0.0.1 5000 typ host', sdpMid: '0' }]);
	assert.deepEqual(signals[1], { type: 'answer', sdp: 'answer-sdp' });
	pc.onicecandidate({ candidate: { candidate: 'candidate:2', sdpMid: '0' } });
	pc.onicecandidate({ candidate: null });
	assert.deepEqual(signals.slice(2), [{ type: 'candidate', candidate: 'candidate:2', mid: '0' }]);
	pc.setState('connected');
	assert.equal(item.connectionState, 'connected');
	session.stop();
	assert.equal(pc.closed, true);
	assert.equal(item.connectionState, 'closed');
	assert.equal(session.isStopped(), true);
});

test('TURN servers come with their credentials, what is not a server is left out', async () => {
	const { session } = screen();
	session.start();
	session.deliverSignal({ type: 'welcome', session: 1, iceServers: [
		'stun:a:1',
		{ urls: 'turn:b:3478?transport=udp', username: '1767225600:operator', credential: 'c2VjcmV0', extra: 'x' },
		{ urls: 'stun:c:2' },
		{ username: 'no-url' },
		42,
		'',
	] });
	await tick();
	assert.deepEqual(FakePeerConnection.made[0].config, { iceServers: [
		{ urls: 'stun:a:1' },
		{ urls: 'turn:b:3478?transport=udp', username: '1767225600:operator', credential: 'c2VjcmV0' },
		{ urls: 'stun:c:2' },
	] });
});

test('servers the browser does not take leave the local network', async () => {
	class PickyPeerConnection extends FakePeerConnection {
		constructor(config) {
			if (config && config.iceServers && config.iceServers.length) throw new Error('bad server');
			super(config);
		}
	}
	const { item, session } = screen({ peerConnection: PickyPeerConnection });
	session.start();
	session.deliverSignal({ type: 'welcome', session: 1, iceServers: ['turn:b:2'] });
	await tick();
	assert.equal(FakePeerConnection.made.length, 1);
	assert.equal(FakePeerConnection.made[0].config, undefined);
	assert.equal(item.connectionState, 'connecting');
});

test('the monitors come with the format, another one is asked for', async () => {
	const { item, session, control } = await connected(true);
	// a helper of stage 1 gives no monitors
	assert.deepEqual(item.monitors, []);
	assert.equal(item.monitor, -1);
	control.onmessage({ data: JSON.stringify({ t: 'format', cw: 1280, ch: 1024, monitor: 1, monitors: [
		{ name: '\\\\.\\DISPLAY1', x: 0, y: 0, w: 1920, h: 1080, primary: true },
		{ name: '\\\\.\\DISPLAY2', x: 1920, y: 0, w: 1280, h: 1024 },
		{ name: 'broken', w: 0, h: 600 },
		'not a monitor',
	] }) });
	assert.deepEqual(item.monitors, [
		{ name: '\\\\.\\DISPLAY1', x: 0, y: 0, width: 1920, height: 1080, primary: true },
		{ name: '\\\\.\\DISPLAY2', x: 1920, y: 0, width: 1280, height: 1024, primary: false },
	]);
	assert.equal(item.monitor, 1);
	assert.equal(item.remoteWidth, 1280);
	// the same monitors again are no change
	const monitors = item.monitors;
	control.onmessage({ data: JSON.stringify({ t: 'format', cw: 1280, ch: 1024, monitor: 1, monitors: [
		{ name: '\\\\.\\DISPLAY1', x: 0, y: 0, w: 1920, h: 1080, primary: true },
		{ name: '\\\\.\\DISPLAY2', x: 1920, y: 0, w: 1280, h: 1024 },
	] }) });
	assertModule.equal(item.monitors, monitors);
	// asking is no input: a view-only viewer may change what it sees
	control.sent.length = 0;
	assert.equal(session.selectMonitor(0), true);
	assert.equal(session.selectMonitor(-1), true);
	assert.equal(session.selectMonitor(1.5), false);
	assert.equal(session.selectMonitor(-2), false);
	assert.deepEqual(control.sent, [{ t: 'monitor', index: 0 }, { t: 'monitor', index: -1 }]);
	// an index the list does not have is no monitor
	control.onmessage({ data: JSON.stringify({ t: 'format', cw: 1920, ch: 1080, monitor: 5, monitors: [{ w: 1920, h: 1080 }] }) });
	assert.equal(item.monitor, -1);
	assert.equal(item.monitors.length, 1);
	session.stop();
	assert.equal(session.selectMonitor(0), false);
});

test('the clipboard text goes both ways while controlling', async () => {
	const clipboard = fakeClipboard('local text');
	const { item, session, control } = await connected(false, { clipboard });
	const clips = () => control.sent.filter((m) => m.t === 'clip');
	// a copy on the remote computer is put on the local clipboard
	control.onmessage({ data: JSON.stringify({ t: 'clip', text: 'remote\r\ntext' }) });
	assert.equal(item.remoteClipboard, 'remote\r\ntext');
	assert.deepEqual(clipboard.writes, ['remote\r\ntext']);
	// with the focus the local text goes
	session.focusChanged(true);
	await tick();
	assert.deepEqual(clips(), [{ t: 'clip', text: 'local text' }]);
	// the same text again does not, nor the remote one with the line ends of the browser
	session.focusChanged(true);
	await tick();
	clipboard.text = 'remote\ntext';
	control.onmessage({ data: JSON.stringify({ t: 'clip', text: 'remote\r\ntext' }) });
	session.focusChanged(true);
	await tick();
	assert.equal(clips().length, 1);
	// the pointer coming in with the focus reads it too
	clipboard.text = 'pointer text';
	item.activeFocus = true;
	session.enter({ x: 10, y: 10 }, 10, 10);
	await tick();
	assert.deepEqual(clips().at(-1), { t: 'clip', text: 'pointer text' });
	// at most 128 KiB in UTF-8
	assert.equal(session.sendClipboard('é'.repeat(64 * 1024 + 1)), false);
	assert.equal(session.sendClipboard('é'.repeat(64 * 1024)), true);
	assert.equal(session.sendClipboard(''), false);
	assert.equal(session.sendClipboard(42), false);
	// not controlling: nothing goes
	item.controlEnabled = false;
	assert.equal(session.sendClipboard('x'), false);
	const reads = clipboard.reads;
	session.focusChanged(true);
	await tick();
	assert.equal(clipboard.reads, reads);
	// without the sync the item does not touch the local clipboard
	item.controlEnabled = true;
	item.clipboardSync = false;
	session.focusChanged(true);
	control.onmessage({ data: JSON.stringify({ t: 'clip', text: 'third' }) });
	await tick();
	assert.equal(clipboard.reads, reads);
	assert.equal(clipboard.writes.length, 2);
	assert.equal(item.remoteClipboard, 'third');
});

test('view-only reads no clipboard', async () => {
	const clipboard = fakeClipboard('secret');
	const { session, control } = await connected(true, { clipboard });
	session.focusChanged(true);
	await tick();
	assert.equal(clipboard.reads, 0);
	assert.equal(session.sendClipboard('x'), false);
	assert.equal(control.sent.filter((m) => m.t === 'clip').length, 0);
});

test('the size of the desktop, presses, moves, the wheel and keys go to the helper', async () => {
	const { item, session, scene, control, fast, pc } = await connected();
	assert.equal(item.remoteWidth, 1920);
	assert.equal(item.remoteHeight, 1080);
	session.press(scene(480, 300), 480, 300, 1);
	assert.equal(item.focused, 1);
	assert.deepEqual(control.sent.at(-1), { t: 'md', b: 0, x: 0.5, y: 0.5 });
	session.move(scene(960, 570), 960, 570);
	assert.deepEqual(fast.sent.at(-1), { t: 'mm', x: 1, y: 1 });
	session.release(scene(0, 0), 0, 0, 2);
	assert.deepEqual(control.sent.at(-1), { t: 'mu', b: 2, x: 0, y: 0 });
	session.press(scene(480, 300), 480, 300, 4);
	assert.deepEqual(control.sent.at(-1), { t: 'md', b: 1, x: 0.5, y: 0.5 });
	// a notch down, then a touchpad's fractions
	assert.equal(session.wheel({ x: 0, y: -120 }, { x: 0, y: 0 }), true);
	assert.deepEqual(control.sent.at(-1), { t: 'wh', dx: 0, dy: -120 });
	let count = control.sent.length;
	session.wheel({ x: 0, y: 0 }, { x: 0, y: 0.5 });
	assert.equal(control.sent.length, count);
	session.wheel({ x: 0, y: 1 }, { x: 0, y: 0.5 });
	assert.deepEqual(control.sent.at(-1), { t: 'wh', dx: 0, dy: 1 });
	assert.equal(session.key('KeyA', true), true);
	session.key('KeyA', false);
	assert.deepEqual(control.sent.slice(-2), [{ t: 'kd', code: 'KeyA' }, { t: 'ku', code: 'KeyA' }]);
	// a key the browser gives no code for does not go
	assert.equal(session.key('', true), false);
	session.focusChanged(false);
	assert.deepEqual(control.sent.at(-1), { t: 'release' });
	// not controlling: the keys are released, nothing goes
	item.controlEnabled = false;
	session.controlChanged();
	assert.deepEqual(control.sent.at(-1), { t: 'release' });
	count = control.sent.length;
	session.press(scene(480, 300), 480, 300, 1);
	assert.equal(session.key('KeyA', true), false);
	assert.equal(session.wheel({ x: 0, y: 120 }, { x: 0, y: 0 }), false);
	assert.equal(control.sent.length, count);
	session.stop();
	assert.equal(pc.closed, true);
});

test('view-only takes no input', async () => {
	const { item, session, scene, control, fast } = await connected(true);
	assert.equal(item.viewOnly, true);
	session.press(scene(480, 300), 480, 300, 1);
	session.move(scene(100, 100), 100, 100);
	assert.equal(session.key('KeyA', true), false);
	assert.equal(control.sent.filter((m) => m.t !== 'ping').length, 0);
	assert.equal(fast.sent.length, 0);
});

// the hover comes again at a still pointer (a scene change): the remote cursor stays with the user of the remote computer
test('only a pointer that moved moves the remote cursor', async () => {
	const { item, session, scene, fast } = await connected();
	session.enter(scene(480, 300), 480, 300);
	assert.equal(fast.sent.length, 0);
	session.move(scene(480, 300), 480, 300);
	assert.equal(fast.sent.length, 0);
	session.move(scene(240, 165), 240, 165);
	assert.deepEqual(fast.sent.at(-1), { t: 'mm', x: 0.25, y: 0.25 });
	// the item moved under a still pointer: the same point of the scene is no move
	item.x = 40;
	session.move(scene(200, 165), 200, 165);
	assert.equal(fast.sent.length, 1);
	session.move(scene(201, 165), 201, 165);
	assert.equal(fast.sent.length, 2);
	// a press records the point: a move at it again is no move
	session.press(scene(300, 200), 300, 200, 1);
	session.move(scene(300, 200), 300, 200);
	assert.equal(fast.sent.length, 2);
});

test('the feedback of the bitrate controller goes every 250 ms', async () => {
	const { session, control } = await connected();
	await new Promise((resolve) => setTimeout(resolve, 300));
	const feedback = control.sent.filter((m) => m.t === 'fb');
	assert.ok(feedback.length >= 1);
	assert.deepEqual(feedback[0], { t: 'fb', q: 0, kbps: 0, loss: 0 });
	session.stop();
	const count = control.sent.length;
	await new Promise((resolve) => setTimeout(resolve, 300));
	assert.equal(control.sent.length, count);
});

test('an error of the helper refuses, without RTCPeerConnection the browser cannot', async () => {
	const refused = screen();
	refused.session.start();
	refused.session.deliverSignal({ type: 'error', message: 'refused' });
	await tick();
	assert.equal(refused.item.connectionState, 'refused');
	const unsupported = screen({ peerConnection: null });
	unsupported.session.start();
	unsupported.session.deliverSignal({ type: 'welcome', iceServers: [] });
	await tick();
	assert.equal(unsupported.item.connectionState, 'unsupported');
	unsupported.session.deliverSignal('not json');
});

test('a lost connection is made again, a stopped or disposed one is not', async () => {
	const { item, signals, session, pc } = await connected();
	pc.setState('failed');
	await new Promise((resolve) => setTimeout(resolve, 2100));
	assert.equal(pc.closed, true);
	assert.deepEqual(signals.at(-1), { type: 'hello' });
	assert.equal(item.connectionState, 'signaling');
	// the page stopped it: no new hello
	const stopped = await connected();
	stopped.pc.setState('failed');
	stopped.session.stop();
	const count = stopped.signals.length;
	await new Promise((resolve) => setTimeout(resolve, 2100));
	assert.equal(stopped.signals.length, count);
	session.dispose();
	assert.equal(session.isStopped(), true);
});
