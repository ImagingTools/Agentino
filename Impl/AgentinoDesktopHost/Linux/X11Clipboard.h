#pragma once

#include "../Platform.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

typedef struct _XDisplay Display;
union _XEvent;

namespace desktophost
{

/**
	Text of the X11 clipboard (the selection CLIPBOARD), both ways.

	A thread of its own with its own connection and an invisible window:
	- XFixes reports a new owner of CLIPBOARD; the text is then asked for as UTF8_STRING
	  (STRING, Latin-1, where the owner has no UTF-8) and goes to the viewer;
	- the text of the viewer is offered by taking CLIPBOARD: the window answers the requests of
	  the programs (TARGETS, UTF8_STRING, TEXT, and STRING for ASCII text) until another
	  program takes it.

	Only text up to \ref MaxClipboardTextBytes; the incremental transfer (INCR) of larger texts
	is not supported. A text put on the clipboard for the viewer does not come back to it.
*/
class X11Clipboard: public IClipboard
{
public:
	X11Clipboard(TextHandler handler, bool dryRun);
	~X11Clipboard() override;

	// reimplemented (IClipboard)
	void Start() override;
	void Stop() override;
	void SetText(const std::string& text) override;

private:
	void Run();
	bool Open();
	void Close();
	void Wake();
	void HandleEvent(_XEvent& event);
	void RequestText(unsigned long target, unsigned long time);
	void ReadText(unsigned long property, unsigned long target);
	void AnswerRequest(unsigned long requestor, unsigned long selection, unsigned long target, unsigned long property, unsigned long time);
	void PutPendingText();
	void OnLocalText(std::string text);

	TextHandler m_handler;
	const bool m_dryRun;

	std::thread m_thread;
	std::atomic<bool> m_running{false};
	int m_wakeRead = -1;
	int m_wakeWrite = -1;

	std::mutex m_mutex;
	std::string m_pendingText;
	bool m_hasPendingText = false;

	// Thread of the clipboard only:
	Display* m_display = nullptr;
	unsigned long m_window = 0;
	int m_fixesEventBase = -1;
	unsigned long m_clipboardAtom = 0;
	unsigned long m_utf8Atom = 0;
	unsigned long m_targetsAtom = 0;
	unsigned long m_textAtom = 0;
	unsigned long m_incrAtom = 0;
	unsigned long m_propertyAtom = 0;
	std::string m_ownText;  ///< Offered while this window owns CLIPBOARD.
	bool m_owner = false;
	std::string m_lastText; ///< Last text that went either way.
	bool m_tooLargeLogged = false;
};

} // namespace desktophost
