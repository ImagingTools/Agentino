#pragma once

#include "../Platform.h"

#include <mutex>
#include <string>

typedef struct _XDisplay Display;

namespace desktophost
{

/**
	Input of the viewer on an X11 display with the XTEST extension. Keys go by keycode: evdev
	code + 8, which holds for the evdev and libinput drivers of Xorg and for Xwayland. Has its
	own connection to the X server.
*/
class X11InputBackend: public IInputBackend
{
public:
	X11InputBackend() = default;
	~X11InputBackend() override;

	/// Opens the display and checks XTEST; false with \p error if input cannot be injected.
	bool Connect(std::string& error);

	// reimplemented (IInputBackend)
	void MoveTo(double x, double y) override;
	void Button(int button, bool down) override;
	void Wheel(int deltaX, int deltaY) override;
	void Key(uint16_t usage, bool down) override;

private:
	void Click(unsigned button);

	std::mutex m_mutex;
	Display* m_display = nullptr;
	int m_wheelX = 0; ///< Remainder below one notch (120).
	int m_wheelY = 0;
};

} // namespace desktophost
