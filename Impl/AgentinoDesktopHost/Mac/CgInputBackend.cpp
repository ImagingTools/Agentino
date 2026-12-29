#include "CgInputBackend.h"

#include "../KeyCodes.h"

#include <CoreFoundation/CoreFoundation.h>

#include <cmath>

namespace desktophost
{

namespace
{

// Virtual key codes of the modifiers (kVK_* of Carbon's Events.h)
constexpr int KeyCommand = 0x37;
constexpr int KeyShift = 0x38;
constexpr int KeyCapsLock = 0x39;
constexpr int KeyOption = 0x3A;
constexpr int KeyControl = 0x3B;
constexpr int KeyRightCommand = 0x36;
constexpr int KeyRightShift = 0x3C;
constexpr int KeyRightOption = 0x3D;
constexpr int KeyRightControl = 0x3E;
constexpr int KeyFunction = 0x3F;

/// Clicks further apart than this (points) are not one double click.
constexpr double ClickSlop = 4.0;
constexpr int WheelNotch = 120;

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
	m_doubleClickSeconds(DoubleClickSeconds())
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
		CGEventSetFlags(event, m_flags);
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
		const auto now = std::chrono::steady_clock::now();
		const double sinceLast = std::chrono::duration<double>(now - m_lastClickTime).count();
		const bool samePlace = std::hypot(m_position.x - m_lastClickPosition.x, m_position.y - m_lastClickPosition.y) <= ClickSlop;
		m_clickCount = button == m_lastButton && samePlace && sinceLast <= m_doubleClickSeconds ? m_clickCount + 1 : 1;
		m_lastButton = button;
		m_lastClickPosition = m_position;
		m_lastClickTime = now;
	}

	const ButtonEvents events = EventsOfButton(button);
	CGEventRef event = CGEventCreateMouseEvent(m_source, down ? events.down : events.up, m_position, events.button);
	if (event != nullptr){
		if (events.down == kCGEventOtherMouseDown){
			CGEventSetIntegerValueField(event, kCGMouseEventButtonNumber, int64_t(events.button));
		}
		CGEventSetIntegerValueField(event, kCGMouseEventClickState, m_clickCount);
		CGEventSetFlags(event, m_flags);
	}
	Post(event);
}

void CgInputBackend::Wheel(int deltaX, int deltaY)
{
	// Whole lines; what is left of a notch waits for the next steps (touchpads of the viewer).
	m_wheelRemainderX += deltaX;
	m_wheelRemainderY += deltaY;
	const int linesX = m_wheelRemainderX / WheelNotch;
	const int linesY = m_wheelRemainderY / WheelNotch;
	m_wheelRemainderX -= linesX * WheelNotch;
	m_wheelRemainderY -= linesY * WheelNotch;
	if (linesX == 0 && linesY == 0){
		return;
	}

	// Positive: up for the first wheel, left for the second one.
	CGEventRef event = CGEventCreateScrollWheelEvent2(m_source, kCGScrollEventUnitLine, 2, linesY, -linesX, 0);
	if (event != nullptr){
		CGEventSetFlags(event, m_flags);
	}
	Post(event);
}

CGEventFlags CgInputBackend::ModifierFlag(int macKeyCode) const
{
	switch (macKeyCode){
	case KeyShift:
	case KeyRightShift:
		return kCGEventFlagMaskShift;
	case KeyControl:
	case KeyRightControl:
		return kCGEventFlagMaskControl;
	case KeyOption:
	case KeyRightOption:
		return kCGEventFlagMaskAlternate;
	case KeyCommand:
	case KeyRightCommand:
		return kCGEventFlagMaskCommand;
	case KeyFunction:
		return kCGEventFlagMaskSecondaryFn;
	default:
		return 0;
	}
}

void CgInputBackend::Key(uint16_t usage, bool down)
{
	const KeyInfo* key = FindKeyByUsage(usage);
	if (key == nullptr || key->macKeyCode < 0){
		return;
	}
	const int code = key->macKeyCode;
	const auto virtualKey = static_cast<CGKeyCode>(code);

	const CGEventFlags modifier = ModifierFlag(code);
	if (modifier != 0 || code == KeyCapsLock){
		if (code == KeyCapsLock){
			if (!down){
				return;
			}
			m_capsLock = !m_capsLock;
		}
		else if (down){
			m_heldModifiers.insert(code);
		}
		else{
			m_heldModifiers.erase(code);
		}

		m_flags = m_capsLock ? kCGEventFlagMaskAlphaShift : 0;
		for (int held : m_heldModifiers){
			m_flags |= ModifierFlag(held);
		}

		// A modifier key is a change of the flags, as from a keyboard.
		CGEventRef event = CGEventCreateKeyboardEvent(m_source, virtualKey, down);
		if (event != nullptr){
			CGEventSetType(event, kCGEventFlagsChanged);
			CGEventSetFlags(event, m_flags);
		}
		Post(event);
		return;
	}

	CGEventRef event = CGEventCreateKeyboardEvent(m_source, virtualKey, down);
	if (event != nullptr){
		CGEventSetFlags(event, m_flags);
	}
	Post(event);
}

} // namespace desktophost
