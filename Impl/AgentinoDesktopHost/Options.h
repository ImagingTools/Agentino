#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace desktophost
{

/// A STUN or TURN server of the peer connections.
struct IceServer
{
	std::string url;        ///< stun:host[:port], turn:host[:port][?transport=udp|tcp] or turns:host[:port]
	std::string username;   ///< TURN only
	std::string credential; ///< TURN only
};

/**
	Command line of AgentinoDesktopHost. The agent service starts it in the user's session; the
	options for tests (emulators, encoder) are the same as in the stage 0 spike.
*/
struct Options
{
	std::string operatorName;     ///< Shown in the confirmation dialog and the session banner (UTF-8).
	bool requireConfirmation = true; ///< Ask the user before the session starts.
	int confirmTimeoutSec = 30;   ///< No answer in time = refused.
	int idleTimeoutSec = 120;     ///< Exit after this long without a connected viewer.

	int monitor = -1;         ///< Index over all outputs of all adapters; negative: the primary one.
	int fps = 60;             ///< Encode frame rate cap.
	int maxWidth = 1920;      ///< Downscale wider screens; 0 = native size.
	int refineFrames = 30;    ///< Encode a screen that stopped changing again up to this many times (see StaticRefinement); 0 = off.
	int refineDelayMs = 100;  ///< Still screen for this long before the refinement.
	/// Still screen: the last image again after this long without a frame; 0 = off. The browser asks
	/// for a key frame after 3 s without one, and a key frame within the budget comes out blurred.
	int keepAliveMs = 1000;

	uint32_t startBitrate = 6'000'000;
	uint32_t minBitrate = 500'000;
	uint32_t maxBitrate = 20'000'000;
	bool adaptiveBitrate = true; ///< Lower the bitrate on congestion signaled by the viewer, raise it slowly otherwise.
	double rembFactor = 0.85;    ///< Target on congestion = REMB * factor.

	bool absSendTime = true;     ///< abs-send-time RTP extension for Chrome's REMB estimator.
	bool pacing = true;
	double pacingFactor = 3.0;   ///< Pacing budget = target bitrate * factor (smooths key frames).

	int playoutDelayMaxMs = 0;   ///< playout-delay RTP extension sent to the browser (0 = render at once).

	uint32_t emulateLinkKbps = 0;   ///< Test only: bottleneck of this rate with a 150 ms queue (tail drop).
	double emulateLossPercent = 0;  ///< Test only: random loss of outgoing RTP packets.

	int slices = -1;          ///< H.264 slices per frame; -1 = auto (software: 4), 0 = encoder default.
	bool forceSoftwareEncoder = false; ///< Media Foundation: the Microsoft software encoder.
	std::string capture = "auto";     ///< auto; dxgi or gdi (Windows), x11 (Linux), sck (macOS).
	std::string encoder = "auto";     ///< auto, openh264; mf (Windows), videotoolbox (macOS).
	std::string openH264Library;      ///< Path of the OpenH264 library; empty: next to the program.
	bool viewOnly = false;
	bool dryInput = false;    ///< Log input events instead of injecting them, and the clipboard text of the viewer.
	bool clipboard = true;    ///< Text of the clipboard both ways (never while view-only).

	/// --ice URL, e.g. stun:stun.l.google.com:19302. The agent sends its servers, TURN ones with
	/// credentials, in the "config" message on stdin instead.
	std::vector<IceServer> iceServers;

	bool Parse(const std::vector<std::string>& arguments, std::string& error);
	static std::string Usage();
};

} // namespace desktophost
