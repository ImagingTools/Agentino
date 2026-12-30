#include "CgInputBackend.h"

#include "../KeyCodes.h"

#include <CoreFoundation/CoreFoundation.h>

#include <chrono>

namespace desktophost
{

namespace
{

/// The double click time of the user (System Settings), 0.5 s if not set.
double DoubleClickSeconds()
{
	double seconds = 0.5;
	CFPropertyListRef value = CFPreferencesCopyAppValue(CFSTR("com.apple.mouse.doubleClickThreshold"), kCFPreferencesAnyApplication);
	if (value != nullptr){
		if (CFGetTypeID(value) == CFNumberGetTypeID()){
			CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberDoubleType, &seconds);
		}
		CFRelease(value);
	}
	return seconds > 0.05 && seconds < 5.0 ? seconds : 0.5;
}

double NowSeconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct ButtonEvents
{
	CGEventType down;
	CGEventType up;
	CGEventType drag;
	CGMouseButton button;
};

/// 0 left, 1 middle, 2 right, 3 back, 4 forward.
ButtonEvents EventsOfButton(int button)
{
	switch (button){
	case 0:
		return {kCGEventLeftMouseDown, kCGEventLeftMouseUp, kCGEventLeftMouseDragged, kCGMouseButtonLeft};
	case 2:
		return {kCGEventRightMouseDown, kCGEventRightMouseUp, kCGEventRightMouseDragged, kCGMouseButtonRight};
	case 1:
		return {kCGEventOtherMouseDown, kCGEventOtherMouseUp, kCGEventOtherMouseDragged, kCGMouseButtonCenter};
	default:
		return {kCGEventOtherMouseDown, kCGEventOtherMouseUp, kCGEventOtherMouseDragged, static_cast<CGMouseButton>(button)};
	}
}

} // namespace

CgInputBackend::CgInputBackend()
	:m_source(CGEventSourceCreate(kCGEventSourceStateHIDSystemState)),
	m_clicks(DoubleClickSeconds())
{
	if (CGEventRef current = CGEventCreate(nullptr)){
		m_position = CGEventGetLocation(current);
		CFRelease(current);
	}
}

CgInputBackend::~CgInputBackend()
{
	if (m_source != nullptr){
		CFRelease(m_source);
	}
}

CGEventFlags CgInputBackend::Flags() const
{
	const uint32_t mask = m_modifiers.Mask();
	CGEventFlags flags = 0;
	if ((mask & ModifierState::Shift) != 0){
		flags |= kCGEventFlagMaskShift;
	}
	if ((mask & ModifierState::Control) != 0){
		flags |= kCGEventFlagMaskControl;
	}
	if ((mask & ModifierState::Option) != 0){
		flags |= kCGEventFlagMaskAlternate;
	}
	if ((mask & ModifierState::Command) != 0){
		flags |= kCGEventFlagMaskCommand;
	}
	if ((mask & ModifierState::Function) != 0){
		flags |= kCGEventFlagMaskSecondaryFn;
	}
	if ((mask & ModifierState::CapsLock) != 0){
		flags |= kCGEventFlagMaskAlphaShift;
	}
	return flags;
}

void CgInputBackend::Post(CGEventRef event)
{
	if (event == nullptr){
		return;
	}
	CGEventPost(kCGHIDEventTap, event);
	CFRelease(event);
}

void CgInputBackend::MoveTo(double x, double y)
{
	m_position = CGPointMake(x, y);

	// With a pressed button the move is a drag of that button.
	CGEventType type = kCGEventMouseMoved;
	CGMouseButton button = kCGMouseButtonLeft;
	for (int index : {0, 2, 1, 3, 4}){
		if (m_pressed[size_t(index)]){
			const ButtonEvents events = EventsOfButton(index);
			type = events.drag;
			button = events.button;
			break;
		}
	}
	CGEventRef event = CGEventCreateMouseEvent(m_source, type, m_position, button);
	if (event != nullptr){
		if (type == kCGEventOtherMouseDragged){
			CGEventSetIntegerValueField(event, kCGMouseEventButtonNumber, int64_t(button));
		}
		CGEventSetFlags(event, Flags());
	}
	Post(event);
}

void CgInputBackend::Button(int button, bool down)
{
	if (button < 0 || button > 4){
		return;
	}
	m_pressed[size_t(button)] = down;
	if (down){
		m_clickCount = m_clicks.Press(button, m_position.x, m_position.y, NowSeconds());
	}

	const ButtonEvents events = EventsOfButton(button);
	CGEventRef event = CGEventCreateMouseEvent(m_source, down ? events.down : events.up, m_position, events.button);
	if (event != nullptr){
		if (events.down == kCGEventOtherMouseDown){
			CGEventSetIntegerValueField(event, kCGMouseEventButtonNumber, int64_t(events.button));
		}
		// The release has the count of its press.
		CGEventSetIntegerValueField(event, kCGMouseEventClickState, m_clickCount);
		CGEventSetFlags(event, Flags());
	}
	Post(event);
}

void CgInputBackend::Wheel(int deltaX, int deltaY)
{
	const auto [linesX, linesY] = m_wheel.Add(deltaX, deltaY);
	if (linesX == 0 && linesY == 0){
		return;
	}

	// Positive: up for the first wheel, left for the second one.
	CGEventRef event = CGEventCreateScrollWheelEvent2(m_source, kCGScrollEventUnitLine, 2, linesY, -linesX, 0);
	if (event != nullptr){
		CGEventSetFlags(event, Flags());
	}
	Post(event);
}

void CgInputBackend::Key(uint16_t usage, bool down)
{
	const KeyInfo* key = FindKeyByUsage(usage);
	if (key == nullptr || key->macKeyCode < 0){
		return;
	}
	const auto virtualKey = static_cast<CGKeyCode>(key->macKeyCode);

	if (m_modifiers.Key(key->macKeyCode, down)){
		// Caps Lock changes the flags on its press only.
		if (ModifierState::IsCapsLock(key->macKeyCode) && !down){
			return;
		}
		// A modifier key is a change of the flags, as from a keyboard.
		CGEventRef event = CGEventCreateKeyboardEvent(m_source, virtualKey, down);
		if (event != nullptr){
			CGEventSetType(event, kCGEventFlagsChanged);
			CGEventSetFlags(event, Flags());
		}
		Post(event);
		return;
	}

	CGEventRef event = CGEventCreateKeyboardEvent(m_source, virtualKey, down);
	if (event != nullptr){
		CGEventSetFlags(event, Flags());
	}
	Post(event);
}

} // namespace desktophost
