#pragma once

#include "../Platform.h"
#include "InputState.h"

#include <CoreGraphics/CoreGraphics.h>

#include <array>

namespace desktophost
{

/**
	Input of the viewer as events of Quartz (CGEventPost to the HID event tap). Needs the
	Accessibility permission of the process (AXIsProcessTrusted), otherwise macOS drops the events.

	Unlike the other systems macOS does not derive these from the state of the devices, so they
	are made here (InputState.h):
	- a move with a pressed button is a drag (left, right or other);
	- the click count of quick clicks at one place (double and triple clicks);
	- the modifier flags of every event, from the modifier keys held.
	Coordinates are points of the global display space (DesktopRect of ScreenCaptureKitCapture).
*/
class CgInputBackend: public IInputBackend
{
public:
	CgInputBackend();
	~CgInputBackend() override;

	// reimplemented (IInputBackend)
	void MoveTo(double x, double y) override;
	void Button(int button, bool down) override;
	void Wheel(int deltaX, int deltaY) override;
	void Key(uint16_t usage, bool down) override;

private:
	void Post(CGEventRef event);
	CGEventFlags Flags() const;

	CGEventSourceRef m_source = nullptr;
	CGPoint m_position = CGPointZero;
	std::array<bool, 5> m_pressed{};
	ClickCounter m_clicks;
	int64_t m_clickCount = 1;
	WheelAccumulator m_wheel;
	ModifierState m_modifiers;
};

} // namespace desktophost
