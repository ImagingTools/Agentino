import QtQuick 2.12

/**
	Single owner of service status enum ↔ display mapping (QG0).
	Accepts both legacy SS_* / RUNNING strings and new FSM names.

	"undefined" is not "stopped": when the agent is disconnected the service
	status is unknown and Start/Stop must stay disabled.

	"Updating": a version is being installed on the service (the server reports UPDATING).
	The installer stops and starts the service itself, so Start, Stop, Rename and Delete
	stay disabled until the update is finished.
*/
QtObject {
	id: root

	readonly property string stopped: "Stopped"
	readonly property string starting: "Starting"
	readonly property string running: "Running"
	readonly property string stopping: "Stopping"
	readonly property string crashed: "Crashed"
	readonly property string failed: "Failed"
	readonly property string unknown: "Unknown"
	readonly property string updating: "Updating"

	function normalize(status) {
		// Missing status is not "Stopped" - it means we don't actually know (e.g. agent
		// disconnected, or the status hasn't loaded yet). Treating it as Stopped was why
		// Start stayed clickable for a service whose agent is offline.
		if (status === undefined || status === null || status === "")
			return root.unknown
		// Collapse camelCase / snake_case / enum forms: notRunning, NOT_RUNNING, SS_NOT_RUNNING
		var s = ("" + status).toUpperCase().replace(/_/g, "")
		if (s === "RUNNING" || s === "SSRUNNING" || s === "SRUNNING")
			return root.running
		if (s === "STARTING" || s === "SSSTARTING")
			return root.starting
		if (s === "STOPPING" || s === "SSSTOPPING")
			return root.stopping
		if (s === "CRASHED")
			return root.crashed
		if (s === "FAILED" || s === "RUNNINGIMPOSSIBLE" || s === "SSRUNNINGIMPOSSIBLE")
			return root.failed
		if (s === "UNDEFINED" || s === "SSUNDEFINED")
			return root.unknown
		if (s === "STOPPED" || s === "NOTRUNNING" || s === "SSNOTRUNNING")
			return root.stopped
		if (s === "UPDATING" || s === "SSUPDATING")
			return root.updating
		// Already canonical display labels
		if (status === root.running || status === root.starting || status === root.stopping
				|| status === root.crashed || status === root.failed || status === root.stopped
				|| status === root.unknown || status === root.updating)
			return status
		// Unrecognized wire value - same reasoning as the empty-status case above: an
		// unknown status must never be presented (or treated by isStartable/isStoppable)
		// as if the service were known to be Stopped.
		return root.unknown
	}

	function isRunning(status) {
		return normalize(status) === root.running
	}

	function isStopped(status) {
		return normalize(status) === root.stopped
	}

	// True when Start is meaningful: a known stopped process, or a failed/crashed one the
	// backend FSM already allows retrying (CServiceFsm::Apply accepts Event::Start from
	// both Failed and Crashed) - otherwise "Running impossible" disables Start forever,
	// even after the user fixes whatever made it fail (e.g. a bad executable path).
	function isStartable(status) {
		var n = normalize(status)
		return n === root.stopped || n === root.failed || n === root.crashed
	}

	// True only when Stop is meaningful (known running process).
	function isStoppable(status) {
		return normalize(status) === root.running
	}

	function isTransitional(status) {
		var n = normalize(status)
		return n === root.starting || n === root.stopping
	}

	// True while a version is installed on the service: it may not be started, stopped,
	// renamed or deleted.
	function isUpdating(status) {
		return normalize(status) === root.updating
	}

	function isFailed(status) {
		var n = normalize(status)
		return n === root.failed || n === root.crashed
	}

	function isUnknown(status) {
		return normalize(status) === root.unknown
	}

	function displayLabel(status) {
		return normalize(status)
	}

	function displayColor(status) {
		var n = normalize(status)
		if (n === root.running)
			return "#2e7d32"
		if (n === root.starting || n === root.stopping || n === root.updating)
			return "#f9a825"
		if (n === root.crashed || n === root.failed || n === root.unknown)
			return "#c62828"
		return "#757575"
	}
}
