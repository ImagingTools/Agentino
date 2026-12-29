#include "InputState.h"

#include <cmath>

namespace desktophost
{

namespace
{

// Virtual key codes of the modifiers (kVK_* of Carbon's Events.h)
constexpr int KeyRightCommand = 0x36;
constexpr int KeyCommand = 0x37;
constexpr int KeyShift = 0x38;
constexpr int KeyCapsLock = 0x39;
constexpr int KeyOption = 0x3A;
constexpr int KeyControl = 0x3B;
constexpr int KeyRightShift = 0x3C;
constexpr int KeyRightOption = 0x3D;
constexpr int KeyRightControl = 0x3E;
constexpr int KeyFunction = 0x3F;

} // namespace

ClickCounter::ClickCounter(double intervalSeconds, double slop)
	:m_intervalSeconds(intervalSeconds),
	m_slop(slop)
{
}

int64_t ClickCounter::Press(int button, double x, double y, double timeSeconds)
{
	const bool sameButton = button == m_lastButton && m_count > 0;
	const bool samePlace = std::hypot(x - m_lastX, y - m_lastY) <= m_slop;
	const double sinceLast = timeSeconds - m_lastTime;
	m_count = sameButton && samePlace && sinceLast >= 0 && sinceLast <= m_intervalSeconds ? m_count + 1 : 1;
	m_lastButton = button;
	m_lastX = x;
	m_lastY = y;
	m_lastTime = timeSeconds;
	return m_count;
}

std::pair<int, int> WheelAccumulator::Add(int deltaX, int deltaY)
{
	m_remainderX += deltaX;
	m_remainderY += deltaY;
	// Toward zero: a step back after part of a notch cancels it instead of scrolling back.
	const int linesX = m_remainderX / Notch;
	const int linesY = m_remainderY / Notch;
	m_remainderX -= linesX * Notch;
	m_remainderY -= linesY * Notch;
	return {linesX, linesY};
}

uint32_t ModifierState::KeyMask(int macKeyCode)
{
	switch (macKeyCode){
	case KeyShift:
	case KeyRightShift:
		return Shift;
	case KeyControl:
	case KeyRightControl:
		return Control;
	case KeyOption:
	case KeyRightOption:
		return Option;
	case KeyCommand:
	case KeyRightCommand:
		return Command;
	case KeyFunction:
		return Function;
	default:
		return 0;
	}
}

bool ModifierState::IsCapsLock(int macKeyCode)
{
	return macKeyCode == KeyCapsLock;
}

bool ModifierState::Key(int macKeyCode, bool down)
{
	if (IsCapsLock(macKeyCode)){
		if (down){
			m_capsLock = !m_capsLock;
		}
		return true;
	}
	if (KeyMask(macKeyCode) == 0){
		return false;
	}
	if (down){
		m_held.insert(macKeyCode);
	}
	else{
		m_held.erase(macKeyCode);
	}
	return true;
}

uint32_t ModifierState::Mask() const
{
	uint32_t mask = m_capsLock ? uint32_t(CapsLock) : 0u;
	for (int key : m_held){
		mask |= KeyMask(key);
	}
	return mask;
}

} // namespace desktophost
