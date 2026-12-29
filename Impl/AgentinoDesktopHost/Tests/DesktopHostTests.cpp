// Tests of the portable parts of AgentinoDesktopHost that need no screen: the key table and the
// conversion of screen images for the software encoders. Exit code 0 when all checks pass.

#include "../ImageConvert.h"
#include "../KeyCodes.h"

#include <cstdio>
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
	std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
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

} // namespace

int main()
{
	TestKnownKeys();
	TestKeyTableConsistency();
	TestColorConversion();
	TestScaling();

	if (g_failures != 0){
		std::printf("%d check(s) failed\n", g_failures);
		return EXIT_FAILURE;
	}
	std::printf("All checks passed\n");
	return EXIT_SUCCESS;
}
