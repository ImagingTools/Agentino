// Tests of the portable parts of AgentinoDesktopHost that need no screen: the key table, the
// conversion of screen images for the software encoders, the H.264 bitstream of VideoToolbox, the
// protocol of the launch agent, the input state of macOS and the steps of the bitrate control.
// Exit code 0 when all checks pass.

#include "../BitrateControl.h"
#include "../H264Bitstream.h"
#include "../H264SliceQp.h"
#include "../ImageConvert.h"
#include "../KeyCodes.h"
#include "../Mac/InputState.h"
#include "../Posix/LaunchAgentProtocol.h"
#include "../StaticRefinement.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <utility>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

#define CHECK(condition) \
	do { \
		if (!(condition)){ \
			std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition); \
			++g_failures; \
		} \
	} while (false)

using namespace desktophost;

struct ExpectedKey
{
	const char* code;
	uint16_t usage;
	uint16_t windowsScanCode;
	bool windowsExtended;
	uint16_t evdevCode;
	int macKeyCode;
};

void TestKnownKeys()
{
	// Values from the USB HID usage tables, the Windows scan code set 1,
	// linux/input-event-codes.h and Carbon's Events.h.
	const ExpectedKey expected[] = {
		{"KeyA", 0x04, 0x1E, false, 30, 0x00},
		{"KeyZ", 0x1D, 0x2C, false, 44, 0x06},
		{"Digit1", 0x1E, 0x02, false, 2, 0x12},
		{"Enter", 0x28, 0x1C, false, 28, 0x24},
		{"Escape", 0x29, 0x01, false, 1, 0x35},
		{"Space", 0x2C, 0x39, false, 57, 0x31},
		{"Backquote", 0x35, 0x29, false, 41, 0x32},
		{"F1", 0x3A, 0x3B, false, 59, 0x7A},
		{"F12", 0x45, 0x58, false, 88, 0x6F},
		{"Home", 0x4A, 0x47, true, 102, 0x73},
		{"Delete", 0x4C, 0x53, true, 111, 0x75},
		{"ArrowUp", 0x52, 0x48, true, 103, 0x7E},
		{"NumpadEnter", 0x58, 0x1C, true, 96, 0x4C},
		{"IntlBackslash", 0x64, 0x56, false, 86, 0x0A},
		{"ControlLeft", 0xE0, 0x1D, false, 29, 0x3B},
		{"ControlRight", 0xE4, 0x1D, true, 97, 0x3E},
		{"MetaLeft", 0xE3, 0x5B, true, 125, 0x37},
	};
	for (const ExpectedKey& key : expected){
		const KeyInfo* found = FindKeyByCode(key.code);
		CHECK(found != nullptr);
		if (found == nullptr){
			std::printf("  missing key %s\n", key.code);
			continue;
		}
		const bool same = found->usage == key.usage && found->windowsScanCode == key.windowsScanCode
					&& found->windowsExtended == key.windowsExtended && found->evdevCode == key.evdevCode
					&& found->macKeyCode == key.macKeyCode;
		CHECK(same);
		if (!same){
			std::printf("  key %s differs\n", key.code);
		}
		CHECK(FindKeyByUsage(key.usage) == found);
	}
	CHECK(FindKeyByCode("NoSuchKey") == nullptr);
	CHECK(FindKeyByUsage(0) == nullptr);
}

void TestKeyTableConsistency()
{
	std::set<std::string> codes;
	std::set<uint16_t> usages;
	std::set<uint32_t> windowsKeys;
	std::set<uint16_t> evdevCodes;
	std::set<int> macKeyCodes;
	for (const KeyInfo& key : AllKeys()){
		CHECK(codes.insert(key.code).second);
		CHECK(usages.insert(key.usage).second);
		if (key.windowsScanCode != 0){
			CHECK(windowsKeys.insert(key.windowsScanCode | (key.windowsExtended ? 0x10000u : 0u)).second);
		}
		if (key.evdevCode != 0){
			CHECK(evdevCodes.insert(key.evdevCode).second);
		}
		if (key.macKeyCode >= 0){
			CHECK(macKeyCodes.insert(key.macKeyCode).second);
		}
		// Outside the extended keys, evdev codes of the main block are the set 1 scan codes.
		if (!key.windowsExtended && key.windowsScanCode > 0 && key.windowsScanCode < 0x54){
			CHECK(key.evdevCode == key.windowsScanCode);
		}
		CHECK(FindKeyByCode(key.code) == &key);
		CHECK(FindKeyByUsage(key.usage) == &key);
	}
	CHECK(AllKeys().size() >= 100);
}

std::vector<uint8_t> SolidImage(int width, int height, uint8_t b, uint8_t g, uint8_t r)
{
	std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
	for (size_t i = 0; i < pixels.size(); i += 4){
		pixels[i] = b;
		pixels[i + 1] = g;
		pixels[i + 2] = r;
		pixels[i + 3] = 0xFF;
	}
	return pixels;
}

void CheckSolidColor(uint8_t b, uint8_t g, uint8_t r, int y, int u, int v)
{
	std::vector<uint8_t> pixels = SolidImage(4, 2, b, g, r);
	const CpuFrame frame{pixels.data(), 4, 2, 16};
	I420Image image;
	image.Resize(4, 2);
	std::vector<uint8_t> scratch;
	ConvertToI420(frame, image, scratch);
	const bool same = image.Y()[0] == y && image.Y()[7] == y && image.U()[0] == u && image.U()[1] == u
				&& image.V()[0] == v && image.V()[1] == v;
	CHECK(same);
	if (!same){
		std::printf("  BGR %d,%d,%d -> YUV %d,%d,%d, expected %d,%d,%d\n", b, g, r, image.Y()[0], image.U()[0], image.V()[0], y, u, v);
	}
}

void TestColorConversion()
{
	// BT.601, limited range.
	CheckSolidColor(0, 0, 0, 16, 128, 128);
	CheckSolidColor(255, 255, 255, 235, 128, 128);
	CheckSolidColor(0, 0, 255, 82, 90, 240);   // red
	CheckSolidColor(0, 255, 0, 144, 54, 34);   // green
	CheckSolidColor(255, 0, 0, 41, 240, 110);  // blue
}

void TestScaling()
{
	// 4x4 of four 2x2 quadrants -> 2x2: every pixel is the color of its quadrant.
	std::vector<uint8_t> pixels(4 * 4 * 4);
	const uint8_t values[4] = {10, 60, 120, 250};
	for (int y = 0; y < 4; ++y){
		for (int x = 0; x < 4; ++x){
			const uint8_t value = values[(y / 2) * 2 + x / 2];
			uint8_t* pixel = &pixels[static_cast<size_t>((y * 4 + x) * 4)];
			pixel[0] = pixel[1] = pixel[2] = value;
		}
	}
	std::vector<uint8_t> scaled;
	ScaleBgra({pixels.data(), 4, 4, 16}, 2, 2, scaled);
	CHECK(scaled.size() == 2 * 2 * 4);
	for (int i = 0; i < 4; ++i){
		CHECK(scaled[static_cast<size_t>(i * 4)] == values[i]);
	}

	// 4x2 -> 2x1: the average of each 2x2 block.
	const uint8_t row[2][4] = {{0, 100, 200, 40}, {50, 150, 0, 80}};
	std::vector<uint8_t> block(4 * 2 * 4);
	for (int y = 0; y < 2; ++y){
		for (int x = 0; x < 4; ++x){
			block[static_cast<size_t>((y * 4 + x) * 4)] = row[y][x];
		}
	}
	ScaleBgra({block.data(), 4, 2, 16}, 2, 1, scaled);
	CHECK(scaled[0] == 75);  // (0 + 100 + 50 + 150) / 4
	CHECK(scaled[4] == 80);  // (200 + 40 + 0 + 80) / 4

	// An odd source one pixel larger is cut, not scaled: the top-left 2x2 stays as it is.
	std::vector<uint8_t> odd = SolidImage(3, 3, 0, 0, 0);
	for (int x = 0; x < 3; ++x){
		uint8_t* pixel = &odd[static_cast<size_t>((2 * 3 + x) * 4)];
		pixel[0] = pixel[1] = pixel[2] = 255; // last row white
	}
	for (int y = 0; y < 3; ++y){
		uint8_t* pixel = &odd[static_cast<size_t>((y * 3 + 2) * 4)];
		pixel[0] = pixel[1] = pixel[2] = 255; // last column white
	}
	I420Image image;
	image.Resize(2, 2);
	std::vector<uint8_t> scratch;
	ConvertToI420({odd.data(), 3, 3, 12}, image, scratch);
	CHECK(image.Y()[0] == 16 && image.Y()[1] == 16 && image.Y()[2] == 16 && image.Y()[3] == 16);
}

std::vector<std::byte> Bytes(std::initializer_list<int> values)
{
	std::vector<std::byte> result;
	for (int value : values){
		result.push_back(static_cast<std::byte>(value));
	}
	return result;
}

bool ToAnnexB(std::initializer_list<int> avcc, int lengthSize, std::vector<std::byte>& out)
{
	std::vector<uint8_t> data;
	for (int value : avcc){
		data.push_back(static_cast<uint8_t>(value));
	}
	out.clear();
	return AppendAvccAsAnnexB(out, data.data(), data.size(), lengthSize);
}

void TestAnnexB()
{
	std::vector<std::byte> out;

	// Two units with lengths of 4 bytes (as VideoToolbox gives them)
	CHECK(ToAnnexB({0, 0, 0, 2, 0x67, 0x42, 0, 0, 0, 3, 0x65, 1, 2}, 4, out));
	CHECK(out == Bytes({0, 0, 0, 1, 0x67, 0x42, 0, 0, 0, 1, 0x65, 1, 2}));

	// Lengths of 2 and 1 bytes
	CHECK(ToAnnexB({0, 1, 0x09, 0, 2, 0x41, 0x9a}, 2, out));
	CHECK(out == Bytes({0, 0, 0, 1, 0x09, 0, 0, 0, 1, 0x41, 0x9a}));
	CHECK(ToAnnexB({1, 0x09}, 1, out));
	CHECK(out == Bytes({0, 0, 0, 1, 0x09}));

	// Nothing, and an empty unit left out
	CHECK(ToAnnexB({}, 4, out) && out.empty());
	CHECK(ToAnnexB({0, 0, 0, 0, 0, 0, 0, 1, 0x09}, 4, out));
	CHECK(out == Bytes({0, 0, 0, 1, 0x09}));

	// Broken samples: the complete units before the break stay
	CHECK(!ToAnnexB({0, 0, 0, 2, 0x67, 0x42, 0, 0}, 4, out));
	CHECK(out == Bytes({0, 0, 0, 1, 0x67, 0x42}));
	CHECK(!ToAnnexB({0, 0, 0, 5, 1, 2}, 4, out) && out.empty());
	CHECK(!ToAnnexB({1, 0x09}, 0, out) && !ToAnnexB({1, 0x09}, 5, out));

	// A large unit (length 65536 in 3 bytes)
	std::vector<uint8_t> large = {1, 0, 0};
	large.resize(3 + 65536, 0xAB);
	out.clear();
	CHECK(AppendAvccAsAnnexB(out, large.data(), large.size(), 3));
	CHECK(out.size() == 4 + 65536 && out[3] == std::byte{1} && out.back() == std::byte{0xAB});

	// Parameter sets go before the frame
	out = Bytes({0, 0, 0, 1, 0x67});
	const uint8_t pps[] = {0x68, 0xCE};
	AppendAnnexBNal(out, pps, sizeof(pps));
	CHECK(out == Bytes({0, 0, 0, 1, 0x67, 0, 0, 0, 1, 0x68, 0xCE}));
}

void TestLaunchAgentArguments()
{
	using namespace launchagent;
	Arguments arguments;
	std::string error;

	// Not a launch agent: the helper of the agent on the other platforms
	CHECK(!ParseArguments({}, arguments, error));
	CHECK(!ParseArguments({"--operator", "Operator", "--view-only"}, arguments, error));

	CHECK(ParseArguments({"--agent-socket", "/var/run/de.imagingtools.agentino/desktophost.sock"}, arguments, error) && error.empty());
	CHECK(arguments.socketPath == "/var/run/de.imagingtools.agentino/desktophost.sock" && arguments.sessionType == "aqua");

	CHECK(ParseArguments({"--agent-socket", "/tmp/a.sock", "--session-type", "loginwindow"}, arguments, error) && error.empty());
	CHECK(arguments.socketPath == "/tmp/a.sock" && arguments.sessionType == "loginwindow");

	// Wrong arguments: an error, the arguments as they were
	const auto wrong = [&](std::vector<std::string> commandLine) {
		Arguments kept = arguments;
		std::string message;
		const bool isLaunchAgent = ParseArguments(commandLine, kept, message);
		return isLaunchAgent && !message.empty() && kept.socketPath == arguments.socketPath && kept.sessionType == arguments.sessionType;
	};
	CHECK(wrong({"--agent-socket"}));
	CHECK(wrong({"--agent-socket", "relative.sock"}));
	CHECK(wrong({"--agent-socket", ""}));
	CHECK(wrong({"--agent-socket", "/tmp/a.sock", "--session-type", "gui"}));
	CHECK(wrong({"--agent-socket", "/tmp/a.sock", "--session-type"}));
	CHECK(wrong({"--agent-socket", "/tmp/a.sock", "--operator", "x"}));
}

void TestLaunchAgentMessages()
{
	using namespace launchagent;
	Arguments arguments;
	arguments.socketPath = "/tmp/a.sock";
	arguments.sessionType = "loginwindow";

	// The hello has what the agent checks (CLaunchAgentHub of agentinodata), on one line
	const std::string hello = HelloLine(arguments, 4242, 0);
	CHECK(hello.find('\n') == std::string::npos);
	const nlohmann::json helloJson = nlohmann::json::parse(hello, nullptr, false);
	CHECK(helloJson.is_object());
	if (helloJson.is_object()){
		CHECK(helloJson.value("t", "") == "hello");
		CHECK(helloJson.value("version", 0) == 1);
		CHECK(helloJson.value("pid", 0LL) == 4242);
		CHECK(helloJson.value("uid", -1LL) == 0);
		CHECK(helloJson.value("session", "") == "loginwindow");
	}

	std::vector<std::string> sessionArguments = {"before"};
	std::string error;
	CHECK(ParseAgentLine("", sessionArguments, error) == AgentLine::Other);
	CHECK(ParseAgentLine(R"({"t":"ping"})", sessionArguments, error) == AgentLine::Other);
	// A field of another type is no reason to fail
	CHECK(ParseAgentLine(R"({"t":5})", sessionArguments, error) == AgentLine::Other);
	CHECK(ParseAgentLine(R"({"args":[]})", sessionArguments, error) == AgentLine::Other);
	CHECK(sessionArguments == std::vector<std::string>{"before"});

	CHECK(ParseAgentLine("not json", sessionArguments, error) == AgentLine::Malformed && !error.empty());
	CHECK(ParseAgentLine("[1,2]", sessionArguments, error) == AgentLine::Malformed);
	CHECK(ParseAgentLine(R"({"t":"start"})", sessionArguments, error) == AgentLine::Malformed);
	CHECK(ParseAgentLine(R"({"t":"start","args":"--view-only"})", sessionArguments, error) == AgentLine::Malformed);
	CHECK(ParseAgentLine(R"({"t":"start","args":["--fps",30]})", sessionArguments, error) == AgentLine::Malformed);
	CHECK(sessionArguments == std::vector<std::string>{"before"});

	// The start as the agent writes it (QJsonDocument, compact), with UTF-8
	const nlohmann::json start = {{"t", "start"}, {"args", {"--operator", "Иван Петров", "--view-only", "--confirm-timeout", "30"}}};
	CHECK(ParseAgentLine(start.dump(), sessionArguments, error) == AgentLine::Start);
	CHECK(sessionArguments == (std::vector<std::string>{"--operator", "Иван Петров", "--view-only", "--confirm-timeout", "30"}));
	CHECK(ParseAgentLine(R"({"t":"start","args":[]})", sessionArguments, error) == AgentLine::Start && sessionArguments.empty());
}

void TestClickCounter()
{
	ClickCounter clicks(0.5);
	CHECK(clicks.Press(0, 10, 10, 1.0) == 1);
	CHECK(clicks.Press(0, 10, 10, 1.3) == 2);
	CHECK(clicks.Press(0, 11, 12, 1.6) == 3);   // 2.2 points away: the same place
	CHECK(clicks.Press(0, 11, 12, 2.5) == 1);   // too late
	CHECK(clicks.Press(2, 11, 12, 2.6) == 1);   // another button
	CHECK(clicks.Press(2, 30, 30, 2.7) == 1);   // another place
	CHECK(clicks.Press(2, 30, 30, 2.8) == 2);
	CHECK(clicks.Press(2, 30, 30, 2.7) == 1);   // the clock went back

	ClickCounter first(0.5);
	CHECK(first.Press(0, 0, 0, 0.0) == 1);       // the first press at the origin at time 0
}

void TestWheel()
{
	WheelAccumulator wheel;
	CHECK(wheel.Add(0, 120) == std::make_pair(0, 1));
	CHECK(wheel.Add(0, 60) == std::make_pair(0, 0));
	CHECK(wheel.Add(0, 60) == std::make_pair(0, 1));
	CHECK(wheel.Add(0, -360) == std::make_pair(0, -3));
	// Part of a notch and back: nothing
	CHECK(wheel.Add(0, 50) == std::make_pair(0, 0));
	CHECK(wheel.Add(0, -50) == std::make_pair(0, 0));
	CHECK(wheel.Add(240, -240) == std::make_pair(2, -2));
	// Small steps of a touchpad add up
	std::pair<int, int> total{0, 0};
	for (int i = 0; i < 12; ++i){
		const auto lines = wheel.Add(-10, 30);
		total.first += lines.first;
		total.second += lines.second;
	}
	CHECK(total == std::make_pair(-1, 3));
}

void TestModifiers()
{
	// The key codes of the modifiers agree with the key table
	const auto mac = [](const char* code) {
		const KeyInfo* key = FindKeyByCode(code);
		return key != nullptr ? key->macKeyCode : -1;
	};
	CHECK(ModifierState::KeyMask(mac("ShiftLeft")) == ModifierState::Shift);
	CHECK(ModifierState::KeyMask(mac("ShiftRight")) == ModifierState::Shift);
	CHECK(ModifierState::KeyMask(mac("ControlLeft")) == ModifierState::Control);
	CHECK(ModifierState::KeyMask(mac("ControlRight")) == ModifierState::Control);
	CHECK(ModifierState::KeyMask(mac("AltLeft")) == ModifierState::Option);
	CHECK(ModifierState::KeyMask(mac("AltRight")) == ModifierState::Option);
	CHECK(ModifierState::KeyMask(mac("MetaLeft")) == ModifierState::Command);
	CHECK(ModifierState::KeyMask(mac("MetaRight")) == ModifierState::Command);
	CHECK(ModifierState::IsCapsLock(mac("CapsLock")));
	CHECK(ModifierState::KeyMask(mac("KeyA")) == 0 && !ModifierState::IsCapsLock(mac("KeyA")));
	CHECK(ModifierState::KeyMask(mac("CapsLock")) == 0);

	ModifierState state;
	CHECK(!state.Key(mac("KeyA"), true) && state.Mask() == 0);

	// Both Shift keys: releasing one keeps Shift
	CHECK(state.Key(mac("ShiftLeft"), true) && state.Mask() == ModifierState::Shift);
	CHECK(state.Key(mac("ShiftRight"), true) && state.Mask() == ModifierState::Shift);
	CHECK(state.Key(mac("ShiftLeft"), false) && state.Mask() == ModifierState::Shift);
	CHECK(state.Key(mac("ShiftRight"), false) && state.Mask() == 0);

	CHECK(state.Key(mac("MetaLeft"), true) && state.Key(mac("AltRight"), true));
	CHECK(state.Mask() == (ModifierState::Command | ModifierState::Option));
	state.Key(mac("MetaLeft"), false);
	state.Key(mac("AltRight"), false);
	CHECK(state.Mask() == 0);

	// A release without a press changes nothing
	CHECK(state.Key(mac("ControlLeft"), false) && state.Mask() == 0);

	// Caps Lock toggles on its press only, the other modifiers stay apart
	CHECK(state.Key(mac("CapsLock"), true) && state.Mask() == ModifierState::CapsLock);
	CHECK(state.Key(mac("CapsLock"), false) && state.Mask() == ModifierState::CapsLock);
	state.Key(mac("ShiftLeft"), true);
	CHECK(state.Mask() == (ModifierState::CapsLock | ModifierState::Shift));
	state.Key(mac("ShiftLeft"), false);
	CHECK(state.Key(mac("CapsLock"), true) && state.Mask() == 0);
}

// The case seen on a laptop with a hardware encoder: a still screen, then a pipeline restart with
// two large key frames gave one queue spike of 97 ms while the viewer received 76 kbps. The target
// fell from 16.7 Mbit/s to the minimum and took 80 s to come back.
void TestBitrateControl()
{
	constexpr uint32_t minBitrate = 500'000;
	constexpr uint32_t maxBitrate = 20'000'000;

	// Application limited (sending 69 kbps of 16.7 Mbit/s): at most -30% per step.
	CHECK(DecreasedBitrate(16'751'000, 76, 69, 0.0, minBitrate, maxBitrate) == 11'725'700);
	// Filling the target: 0.85 x what arrived, as in GCC.
	CHECK(DecreasedBitrate(10'000'000, 4'000, 9'500, 0.0, minBitrate, maxBitrate) == 3'400'000);
	// Loss counts against what arrived.
	CHECK(DecreasedBitrate(10'000'000, 4'000, 9'500, 0.2, minBitrate, maxBitrate) == 2'720'000);
	// No report of the received rate: -30%.
	CHECK(DecreasedBitrate(10'000'000, 0, 9'500, 0.0, minBitrate, maxBitrate) == 7'000'000);
	// Never below the minimum, never up.
	CHECK(DecreasedBitrate(600'000, 10, 10, 0.0, minBitrate, maxBitrate) == minBitrate);
	CHECK(DecreasedBitrate(500'000, 2'000, 500, 0.0, minBitrate, maxBitrate) == 500'000);

	// Back from the minimum to half of the rate before the decrease within 15 steps (seconds).
	uint32_t bitrate = minBitrate;
	int steps = 0;
	while (bitrate < 16'751'000 / 2 && steps < 100){
		bitrate = IncreasedBitrate(bitrate, 16'751'000, maxBitrate);
		++steps;
	}
	CHECK(steps <= 15);
	// Above that, and without a decrease before: +5% per step.
	CHECK(IncreasedBitrate(9'000'000, 16'751'000, maxBitrate) == 9'451'000);
	CHECK(IncreasedBitrate(1'000'000, 0, maxBitrate) == 1'051'000);
	CHECK(IncreasedBitrate(19'900'000, 0, maxBitrate) == maxBitrate);
}

} // namespace

void TestStaticRefinement()
{
	const double budget = 40'000; // 20 Mbit/s at 60 fps
	StaticRefinement::Summary summary;

	StaticRefinement refinement(5, 100);
	CHECK(!refinement.IsActive());
	CHECK(!refinement.IsDue(0, 0, -1, budget));

	// Due after the delay only.
	refinement.Start(1000);
	CHECK(refinement.IsActive());
	CHECK(!refinement.IsDue(1050, 40'000, 38, budget));
	CHECK(refinement.IsDue(1100, 40'000, 38, budget));

	// Frames at the budget (blurred picture): up to the limit.
	for (int i = 0; i < 5; ++i){
		CHECK(refinement.IsDue(1100 + i * 17, 40'000, 38 - i, budget));
		refinement.OnRefined();
	}
	CHECK(!refinement.IsActive());
	CHECK(!refinement.IsDue(2000, 40'000, 30, budget));
	CHECK(refinement.TakeSummary(summary));
	CHECK(summary.frames == 5);
	CHECK(std::string(summary.reason) == "limit");
	CHECK(summary.startQp == 38);
	CHECK(summary.endQp == 34);
	CHECK(!refinement.TakeSummary(summary));

	// A small output at a low QP ends it, but not before MinFrames (the output of an asynchronous encoder lags).
	refinement.Start(3000);
	CHECK(refinement.IsDue(3100, 500, 28, budget));
	refinement.OnRefined();
	CHECK(refinement.IsDue(3117, 500, 28, budget));
	refinement.OnRefined();
	CHECK(!refinement.IsDue(3134, 500, 28, budget));
	CHECK(!refinement.IsActive());
	CHECK(refinement.TakeSummary(summary));
	CHECK(summary.frames == 2);
	CHECK(std::string(summary.reason) == "converged");

	// Unknown QP: the size alone ends it. Small: under 1/16 of the budget (2.5 KB here).
	refinement.Start(3500);
	refinement.OnRefined();
	refinement.OnRefined();
	CHECK(refinement.IsDue(3700, 10'000, -1, budget)); // a quarter of the budget: Quick Sync still adds detail
	CHECK(refinement.IsDue(3717, 3'000, -1, budget));
	CHECK(!refinement.IsDue(3734, 2'400, -1, budget));
	CHECK(refinement.TakeSummary(summary));
	CHECK(std::string(summary.reason) == "converged");

	// At a low bitrate MinSmallBytes is the limit: 1/16 of 12.5 KB would be under 800 bytes.
	refinement.Start(3800);
	refinement.OnRefined();
	refinement.OnRefined();
	CHECK(refinement.IsDue(3900, 1'600, -1, 12'500));
	CHECK(!refinement.IsDue(3917, 1'400, -1, 12'500));
	CHECK(refinement.TakeSummary(summary));

	// A small output at a high QP goes on: the hardware encoder lowers the QP step by step.
	refinement.Start(4000);
	refinement.OnRefined();
	refinement.OnRefined();
	CHECK(refinement.IsDue(4200, 500, 36, budget));
	// Output over the small limit goes on at any QP.
	CHECK(refinement.IsDue(4217, 5'000, 25, budget));

	// A new image cancels it; the refinement that began is summarized.
	refinement.Cancel();
	CHECK(!refinement.IsActive());
	CHECK(!refinement.IsDue(5000, 40'000, 30, budget));
	CHECK(refinement.TakeSummary(summary));
	CHECK(std::string(summary.reason) == "interrupted");
	// Cancelled before its delay passed: nothing to summarize.
	refinement.Start(5100);
	refinement.Cancel();
	CHECK(!refinement.TakeSummary(summary));

	// A changed frame over twice the budget: refined by default (hardware: Quick Sync blurs it anyway).
	refinement.Start(6000);
	CHECK(refinement.IsDue(6100, 100'000, 40, budget));
	refinement.Cancel();
	refinement.TakeSummary(summary);

	// Software encoder: sharp already, no refinement.
	refinement.SetSkipAfterOvershoot(true);
	refinement.Start(6500);
	CHECK(!refinement.IsDue(6550, 100'000, 30, budget));
	CHECK(refinement.IsActive()); // not decided before the delay
	CHECK(!refinement.IsDue(6600, 100'000, 30, budget));
	CHECK(!refinement.IsActive());
	CHECK(refinement.TakeSummary(summary));
	CHECK(std::string(summary.reason) == "overshoot");
	CHECK(summary.frames == 0);
	refinement.Start(6700);
	CHECK(refinement.IsDue(6800, 80'000, 30, budget));

	// Off.
	StaticRefinement off(0, 100);
	off.Start(0);
	CHECK(!off.IsActive());
	CHECK(!off.IsDue(1000, 40'000, 40, budget));
}

/// Writes the bits of an RBSP and makes a NAL unit of it, for the tests of H264SliceQp.
class NalWriter
{
public:
	NalWriter& Bits(uint32_t value, int count)
	{
		for (int i = count - 1; i >= 0; --i){
			m_bits.push_back(((value >> i) & 1u) != 0);
		}
		return *this;
	}
	NalWriter& Ue(uint32_t value)
	{
		const uint32_t code = value + 1;
		int length = 0;
		while ((code >> length) > 1){
			++length;
		}
		Bits(0, length);
		return Bits(code, length + 1);
	}
	NalWriter& Se(int32_t value)
	{
		return Ue(value > 0 ? static_cast<uint32_t>(value) * 2 - 1 : static_cast<uint32_t>(-value) * 2);
	}
	NalWriter& ZeroBytes(int count)
	{
		Align();
		return Bits(0, count * 8);
	}

	/// Start code, header, RBSP with the trailing bits and emulation prevention.
	void AppendTo(std::vector<std::byte>& stream, int nalRefIdc, int nalType)
	{
		Bits(1, 1);
		Align();
		std::vector<uint8_t> rbsp;
		for (size_t i = 0; i < m_bits.size(); i += 8){
			uint8_t byte = 0;
			for (size_t bit = 0; bit < 8; ++bit){
				byte = static_cast<uint8_t>((byte << 1) | (m_bits[i + bit] ? 1 : 0));
			}
			rbsp.push_back(byte);
		}
		for (const uint8_t byte : {uint8_t{0}, uint8_t{0}, uint8_t{0}, uint8_t{1}, static_cast<uint8_t>((nalRefIdc << 5) | nalType)}){
			stream.push_back(std::byte{byte});
		}
		int zeros = 0;
		for (const uint8_t byte : rbsp){
			if (zeros >= 2 && byte <= 3){
				stream.push_back(std::byte{3});
				zeros = 0;
			}
			stream.push_back(std::byte{byte});
			zeros = byte == 0 ? zeros + 1 : 0;
		}
	}

private:
	void Align()
	{
		while (m_bits.size() % 8 != 0){
			m_bits.push_back(false);
		}
	}

	std::vector<bool> m_bits;
};

void TestH264SliceQp()
{
	// Constrained Baseline as Quick Sync and the Microsoft encoder write it: POC type 2, CAVLC.
	std::vector<std::byte> idr;
	NalWriter().Bits(66, 8).Bits(0xc0, 8).Bits(40, 8).Ue(0).Ue(0).Ue(2).Ue(1).Bits(0, 1).Ue(119).Ue(67).Bits(1, 1).Bits(1, 1)
				.Bits(1, 1).Ue(0).Ue(0).Ue(0).Ue(4).Bits(0, 1).AppendTo(idr, 3, 7); // SPS
	NalWriter().Ue(0).Ue(0).Bits(0, 1).Bits(0, 1).Ue(0).Ue(0).Ue(0).Bits(0, 1).Bits(0, 2).Se(-4).Se(0).Se(0)
				.Bits(1, 1).Bits(0, 1).Bits(0, 1).AppendTo(idr, 3, 8); // PPS, pic_init_qp 22
	NalWriter().Ue(0).Ue(7).Ue(0).Bits(0, 4).Ue(0).Bits(0, 1).Bits(0, 1).Se(6).ZeroBytes(8).AppendTo(idr, 3, 5); // I slice, QP 28

	H264SliceQp reader;
	CHECK(reader.FrameQp(idr) == 28);

	// P frame of two slices (QP 37 and 35), later in the stream: the parameter sets are known.
	std::vector<std::byte> p;
	NalWriter().Ue(0).Ue(5).Ue(0).Bits(1, 4).Bits(0, 1).Bits(0, 1).Bits(0, 1).Se(15).ZeroBytes(4).AppendTo(p, 2, 1);
	NalWriter().Ue(4080).Ue(5).Ue(0).Bits(1, 4).Bits(0, 1).Bits(0, 1).Bits(0, 1).Se(13).ZeroBytes(4).AppendTo(p, 2, 1);
	CHECK(reader.FrameQp(p) == 36);

	// Without the parameter sets the QP is unknown.
	H264SliceQp fresh;
	CHECK(fresh.FrameQp(p) == -1);
	CHECK(fresh.FrameQp({}) == -1);

	// High profile, POC type 0, CABAC, a non-reference P slice with an override of the references.
	std::vector<std::byte> high;
	NalWriter().Bits(100, 8).Bits(0, 8).Bits(40, 8).Ue(0).Ue(1).Ue(0).Ue(0).Bits(0, 1).Bits(0, 1).Ue(2).Ue(0).Ue(2)
				.Ue(1).Bits(0, 1).Ue(119).Ue(67).Bits(1, 1).Bits(1, 1).Bits(0, 1).Bits(0, 1).AppendTo(high, 3, 7);
	NalWriter().Ue(0).Ue(0).Bits(1, 1).Bits(0, 1).Ue(0).Ue(0).Ue(0).Bits(0, 1).Bits(0, 2).Se(0).Se(0).Se(0)
				.Bits(1, 1).Bits(0, 1).Bits(0, 1).AppendTo(high, 3, 8);
	NalWriter().Ue(0).Ue(0).Ue(0).Bits(5, 6).Bits(10, 6).Bits(1, 1).Ue(0).Bits(0, 1).Ue(1).Se(-3).ZeroBytes(4).AppendTo(high, 0, 1);
	H264SliceQp highReader;
	CHECK(highReader.FrameQp(high) == 23);
}

int main()
{
	TestKnownKeys();
	TestKeyTableConsistency();
	TestColorConversion();
	TestScaling();
	TestAnnexB();
	TestLaunchAgentArguments();
	TestLaunchAgentMessages();
	TestClickCounter();
	TestWheel();
	TestModifiers();
	TestBitrateControl();
	TestStaticRefinement();
	TestH264SliceQp();

	if (g_failures != 0){
		std::printf("%d check(s) failed\n", g_failures);
		return EXIT_FAILURE;
	}
	std::printf("All checks passed\n");
	return EXIT_SUCCESS;
}
