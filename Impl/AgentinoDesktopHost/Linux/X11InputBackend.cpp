#include "X11InputBackend.h"

#include "../KeyCodes.h"
#include "../Log.h"

#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>

#include <cmath>
#include <iterator>
#include <string>
#include <format>

namespace desktophost
{

namespace
{

constexpr int WheelNotch = 120;

} // namespace

X11InputBackend::~X11InputBackend()
{
	if (m_display != nullptr){
		XCloseDisplay(m_display);
	}
}

bool X11InputBackend::Connect(std::string& error)
{
	m_display = XOpenDisplay(nullptr);
	if (m_display == nullptr){
		error = "cannot open the X display";
		return false;
	}
	int eventBase = 0;
	int errorBase = 0;
	int major = 0;
	int minor = 0;
	if (!XTestQueryExtension(m_display, &eventBase, &errorBase, &major, &minor)){
		error = "the X server has no XTEST extension";
		XCloseDisplay(m_display);
		m_display = nullptr;
		return false;
	}
	return true;
}

void X11InputBackend::MoveTo(double x, double y)
{
	std::lock_guard lock(m_mutex);
	// Screen -1: the screen the pointer is on; coordinates of the root window (all monitors).
	XTestFakeMotionEvent(m_display, -1, static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)), CurrentTime);
	XFlush(m_display);
}

void X11InputBackend::Button(int button, bool down)
{
	// Left, middle, right, back, forward.
	static constexpr unsigned Buttons[] = {1, 2, 3, 8, 9};
	if (button < 0 || button >= static_cast<int>(std::size(Buttons))){
		return;
	}
	std::lock_guard lock(m_mutex);
	XTestFakeButtonEvent(m_display, Buttons[button], down ? True : False, CurrentTime);
	XFlush(m_display);
}

void X11InputBackend::Wheel(int deltaX, int deltaY)
{
	std::lock_guard lock(m_mutex);
	// Buttons 4/5: up/down, 6/7: left/right; one click per notch, the rest is kept.
	m_wheelY += deltaY;
	m_wheelX += deltaX;
	for (; m_wheelY >= WheelNotch; m_wheelY -= WheelNotch){
		Click(4);
	}
	for (; m_wheelY <= -WheelNotch; m_wheelY += WheelNotch){
		Click(5);
	}
	for (; m_wheelX >= WheelNotch; m_wheelX -= WheelNotch){
		Click(7);
	}
	for (; m_wheelX <= -WheelNotch; m_wheelX += WheelNotch){
		Click(6);
	}
	XFlush(m_display);
}

void X11InputBackend::Click(unsigned button)
{
	XTestFakeButtonEvent(m_display, button, True, CurrentTime);
	XTestFakeButtonEvent(m_display, button, False, CurrentTime);
}

void X11InputBackend::Key(uint16_t usage, bool down)
{
	const KeyInfo* key = FindKeyByUsage(usage);
	if (key == nullptr || key->evdevCode == 0){
		Log("input: key {} is not injected on X11", key != nullptr ? std::string(key->code) : std::to_string(usage));
		return;
	}
	std::lock_guard lock(m_mutex);
	XTestFakeKeyEvent(m_display, static_cast<unsigned>(key->evdevCode) + 8, down ? True : False, CurrentTime);
	XFlush(m_display);
}

} // namespace desktophost
