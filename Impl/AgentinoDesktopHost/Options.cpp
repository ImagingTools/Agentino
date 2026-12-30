#include "Options.h"

#include <charconv>
#include <format>
#include <string_view>

namespace desktophost
{

namespace
{

template <class T>
bool ParseNumber(std::string_view text, T& value)
{
	const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
	return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

} // namespace

bool Options::Parse(const std::vector<std::string>& arguments, std::string& error)
{
	const size_t count = arguments.size();
	for (size_t i = 0; i < count; ++i){
		const std::string_view arg = arguments[i];

		auto nextValue = [&](std::string_view& value) -> bool {
			if (i + 1 >= count){
				error = std::format("Missing value for {}", arg);
				return false;
			}
			value = arguments[++i];
			return true;
		};

		auto number = [&](auto& target) -> bool {
			std::string_view value;
			if (!nextValue(value)){
				return false;
			}
			if (!ParseNumber(value, target)){
				error = std::format("Invalid value for {}: {}", arg, value);
				return false;
			}
			return true;
		};

		auto kbps = [&](uint32_t& target) -> bool {
			uint32_t value = 0;
			if (!number(value)){
				return false;
			}
			target = value * 1000;
			return true;
		};

		std::string_view value;
		if (arg == "--operator"){
			if (!nextValue(value)) return false;
			operatorName = value;
		}
		else if (arg == "--no-confirmation"){
			requireConfirmation = false;
		}
		else if (arg == "--confirm-timeout"){
			if (!number(confirmTimeoutSec)) return false;
		}
		else if (arg == "--idle-timeout"){
			if (!number(idleTimeoutSec)) return false;
		}
		else if (arg == "--monitor"){
			if (!number(monitor)) return false;
		}
		else if (arg == "--fps"){
			if (!number(fps)) return false;
		}
		else if (arg == "--max-width"){
			if (!number(maxWidth)) return false;
		}
		else if (arg == "--refine-frames"){
			if (!number(refineFrames)) return false;
		}
		else if (arg == "--refine-delay"){
			if (!number(refineDelayMs)) return false;
		}
		else if (arg == "--keep-alive"){
			if (!number(keepAliveMs)) return false;
		}
		else if (arg == "--bitrate"){
			if (!kbps(startBitrate)) return false;
		}
		else if (arg == "--min-bitrate"){
			if (!kbps(minBitrate)) return false;
		}
		else if (arg == "--max-bitrate"){
			if (!kbps(maxBitrate)) return false;
		}
		else if (arg == "--fixed-bitrate"){
			adaptiveBitrate = false;
		}
		else if (arg == "--remb-factor"){
			if (!number(rembFactor)) return false;
		}
		else if (arg == "--no-abs-send-time"){
			absSendTime = false;
		}
		else if (arg == "--no-pacing"){
			pacing = false;
		}
		else if (arg == "--pacing-factor"){
			if (!number(pacingFactor)) return false;
		}
		else if (arg == "--playout-delay-max"){
			if (!number(playoutDelayMaxMs)) return false;
		}
		else if (arg == "--emulate-link"){
			if (!number(emulateLinkKbps)) return false;
		}
		else if (arg == "--emulate-loss"){
			if (!number(emulateLossPercent)) return false;
		}
		else if (arg == "--slices"){
			if (!number(slices)) return false;
		}
		else if (arg == "--software"){
			forceSoftwareEncoder = true;
		}
		else if (arg == "--capture"){
			if (!nextValue(value)) return false;
			capture = std::string(value);
		}
		else if (arg == "--encoder"){
			if (!nextValue(value)) return false;
			encoder = std::string(value);
		}
		else if (arg == "--openh264"){
			if (!nextValue(value)) return false;
			openH264Library = std::string(value);
		}
		else if (arg == "--view-only"){
			viewOnly = true;
		}
		else if (arg == "--dry-input"){
			dryInput = true;
		}
		else if (arg == "--no-clipboard"){
			clipboard = false;
		}
		else if (arg == "--ice"){
			if (!nextValue(value)) return false;
			iceServers.push_back(IceServer{std::string(value), {}, {}});
		}
		else{
			error = std::format("Unknown argument: {}", arg);
			return false;
		}
	}

	if (fps < 1 || fps > 240){
		error = "--fps must be 1..240";
		return false;
	}
	if (refineFrames < 0 || refineFrames > 600){
		error = "--refine-frames must be 0..600";
		return false;
	}
	if (refineDelayMs < 0 || refineDelayMs > 10000){
		error = "--refine-delay must be 0..10000 ms";
		return false;
	}
	if (keepAliveMs < 0 || keepAliveMs > 2500){
		error = "--keep-alive must be 0..2500 ms (the browser asks for a key frame after 3 s without a frame)";
		return false;
	}
	if (minBitrate > maxBitrate){
		error = "--min-bitrate must not exceed --max-bitrate";
		return false;
	}
#if defined(_WIN32)
	const bool knownCapture = capture == "auto" || capture == "dxgi" || capture == "gdi";
	const bool knownEncoder = encoder == "auto" || encoder == "mf" || encoder == "openh264";
	const char* captures = "auto, dxgi or gdi";
	const char* encoders = "auto, mf or openh264";
#elif defined(__APPLE__)
	const bool knownCapture = capture == "auto" || capture == "sck";
	const bool knownEncoder = encoder == "auto" || encoder == "videotoolbox" || encoder == "openh264";
	const char* captures = "auto or sck";
	const char* encoders = "auto, videotoolbox or openh264";
#else
	const bool knownCapture = capture == "auto" || capture == "x11";
	const bool knownEncoder = encoder == "auto" || encoder == "openh264";
	const char* captures = "auto or x11";
	const char* encoders = "auto or openh264";
#endif
	if (!knownCapture){
		error = std::string("--capture must be ") + captures;
		return false;
	}
	if (!knownEncoder){
		error = std::string("--encoder must be ") + encoders;
		return false;
	}
	if (confirmTimeoutSec < 5){
		error = "--confirm-timeout must be at least 5 s";
		return false;
	}
	if (startBitrate < minBitrate) startBitrate = minBitrate;
	if (startBitrate > maxBitrate) startBitrate = maxBitrate;

	return true;
}

std::string Options::Usage()
{
	return
		"AgentinoDesktopHost [options]\n"
		"Started by the Agentino agent; signaling goes as JSON lines over stdin/stdout.\n"
		"  --operator NAME        operator shown to the user\n"
		"  --no-confirmation      start without asking the user\n"
		"  --confirm-timeout S    refuse when the user doesn't answer (30)\n"
		"  --idle-timeout S       exit without a connected viewer for this long (120)\n"
		"  --monitor N            output index over all adapters (primary)\n"
		"  --fps N                encode frame rate cap (60)\n"
		"  --max-width N          downscale wider screens, 0 = native (1920)\n"
		"  --refine-frames N      encode a still screen again up to N times to sharpen it, 0 = off (30)\n"
		"  --refine-delay MS      still screen for this long before refining (100)\n"
		"  --keep-alive MS        still screen: the last image again after MS without a frame, 0 = off (1000)\n"
		"  --bitrate KBPS         start bitrate (6000)\n"
		"  --min-bitrate KBPS     lower bound of the adaptive bitrate (500)\n"
		"  --max-bitrate KBPS     upper bound of the adaptive bitrate (20000)\n"
		"  --fixed-bitrate        keep the start bitrate\n"
		"  --remb-factor X        target on congestion = REMB * X (0.85)\n"
		"  --emulate-link KBPS    test: bottleneck with a 150 ms queue\n"
		"  --emulate-loss PCT     test: random loss of outgoing RTP packets\n"
		"  --no-abs-send-time     don't send the abs-send-time RTP extension\n"
		"  --no-pacing            send packets of a frame at once\n"
		"  --pacing-factor X      pacing budget = target * X (3)\n"
		"  --playout-delay-max MS playout-delay extension for the browser (0)\n"
		"  --slices N             H.264 slices per frame, 0 = encoder default (auto: software 4)\n"
		"  --software             use the Microsoft software H.264 encoder\n"
#if defined(_WIN32)
		"  --capture KIND         auto, dxgi or gdi (auto: DXGI, GDI where it does not work)\n"
		"  --encoder KIND         auto, mf (Media Foundation) or openh264 (auto: mf, then openh264)\n"
#elif defined(__APPLE__)
		"  --capture KIND         auto or sck (ScreenCaptureKit)\n"
		"  --encoder KIND         auto, videotoolbox or openh264 (auto: videotoolbox, then openh264)\n"
#else
		"  --capture KIND         auto or x11\n"
		"  --encoder KIND         auto or openh264\n"
#endif
		"  --openh264 PATH        OpenH264 library (next to the program)\n"
		"  --view-only            ignore input from the viewer\n"
		"  --dry-input            log input and the viewer's clipboard instead of applying them\n"
		"  --no-clipboard         no clipboard text between the computers\n"
		"  --ice URL              STUN/TURN server, may repeat (none: LAN only)\n";
}

} // namespace desktophost
