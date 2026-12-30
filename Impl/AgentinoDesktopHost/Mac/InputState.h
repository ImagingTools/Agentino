#pragma once

#include <cstdint>
#include <set>
#include <utility>

namespace desktophost
{

/**
	What macOS does not derive from the injected events and CgInputBackend keeps itself. Plain
	C++ without the types of Apple, so that it is tested on every platform.
*/

/// The click count of a press: 2 for a double click, 3 for a triple one.
class ClickCounter
{
public:
	/// \param intervalSeconds The double click time of the user; \param slop The distance (points) of one place.
	explicit ClickCounter(double intervalSeconds, double slop = 4.0);

	/// A press of \p button at \p x, \p y at \p timeSeconds (any monotonic clock).
	int64_t Press(int button, double x, double y, double timeSeconds);

private:
	double m_intervalSeconds;
	double m_slop;
	int m_lastButton = -1;
	double m_lastX = 0;
	double m_lastY = 0;
	double m_lastTime = 0;
	int64_t m_count = 0;
};

/// Steps of the wheel (120 per notch) as whole lines; what is left waits for the next steps.
class WheelAccumulator
{
public:
	static constexpr int Notch = 120;

	/// Lines to scroll: horizontal (positive to the right), vertical (positive away from the user).
	std::pair<int, int> Add(int deltaX, int deltaY);

private:
	int m_remainderX = 0;
	int m_remainderY = 0;
};

/**
	Modifier keys held by the viewer, by the virtual key codes of macOS (kVK_*). Left and right
	keys count apart: releasing one of two held Shift keys keeps Shift. Caps Lock toggles on its
	press.
*/
class ModifierState
{
public:
	enum Mask: uint32_t
	{
		Shift = 1,
		Control = 2,
		Option = 4,
		Command = 8,
		Function = 16,
		CapsLock = 32
	};

	/// The mask of a modifier key, 0 for another key (Caps Lock included).
	static uint32_t KeyMask(int macKeyCode);
	static bool IsCapsLock(int macKeyCode);

	/// \return False when \p macKeyCode is not a modifier key (nothing changes then).
	bool Key(int macKeyCode, bool down);
	/// The modifiers in effect.
	uint32_t Mask() const;

private:
	std::set<int> m_held;
	bool m_capsLock = false;
};

} // namespace desktophost
