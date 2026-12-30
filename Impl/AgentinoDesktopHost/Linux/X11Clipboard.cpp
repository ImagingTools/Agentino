#include "X11Clipboard.h"

#include "../Log.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xfixes.h>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>

namespace desktophost
{

namespace
{

bool IsAscii(const std::string& text)
{
	return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

std::string Latin1ToUtf8(const unsigned char* data, size_t size)
{
	std::string result;
	result.reserve(size);
	for (size_t i = 0; i < size; ++i){
		const unsigned char c = data[i];
		if (c < 0x80){
			result.push_back(static_cast<char>(c));
		}
		else{
			result.push_back(static_cast<char>(0xC0 | (c >> 6)));
			result.push_back(static_cast<char>(0x80 | (c & 0x3F)));
		}
	}
	return result;
}

} // namespace

X11Clipboard::X11Clipboard(TextHandler handler, bool dryRun)
	:m_handler(std::move(handler)),
	m_dryRun(dryRun)
{
}

X11Clipboard::~X11Clipboard()
{
	Stop();
}

void X11Clipboard::Start()
{
	if (m_running){
		return;
	}
	int fds[2];
	if (pipe(fds) != 0){
		Log("Clipboard: cannot create a pipe");
		return;
	}
	for (const int fd : fds){
		fcntl(fd, F_SETFD, FD_CLOEXEC);
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	}
	m_wakeRead = fds[0];
	m_wakeWrite = fds[1];
	m_running = true;
	m_thread = std::thread([this] { Run(); });
}

void X11Clipboard::Stop()
{
	if (!m_thread.joinable()){
		return;
	}
	m_running = false;
	Wake();
	m_thread.join();
	close(m_wakeRead);
	close(m_wakeWrite);
	m_wakeRead = -1;
	m_wakeWrite = -1;
}

void X11Clipboard::SetText(const std::string& text)
{
	{
		std::lock_guard lock(m_mutex);
		m_pendingText = text;
		m_hasPendingText = true;
	}
	Wake();
}

void X11Clipboard::Wake()
{
	if (m_wakeWrite >= 0){
		const char value = 1;
		[[maybe_unused]] const ssize_t written = write(m_wakeWrite, &value, 1);
	}
}

bool X11Clipboard::Open()
{
	m_display = XOpenDisplay(nullptr);
	if (m_display == nullptr){
		Log("Clipboard: cannot open the X display");
		return false;
	}
	const Window root = DefaultRootWindow(m_display);
	m_window = XCreateSimpleWindow(m_display, root, -10, -10, 1, 1, 0, 0, 0);
	XSelectInput(m_display, m_window, PropertyChangeMask);

	m_clipboardAtom = XInternAtom(m_display, "CLIPBOARD", False);
	m_utf8Atom = XInternAtom(m_display, "UTF8_STRING", False);
	m_targetsAtom = XInternAtom(m_display, "TARGETS", False);
	m_textAtom = XInternAtom(m_display, "TEXT", False);
	m_incrAtom = XInternAtom(m_display, "INCR", False);
	m_propertyAtom = XInternAtom(m_display, "AGENTINO_CLIPBOARD", False);

	int errorBase = 0;
	if (XFixesQueryExtension(m_display, &m_fixesEventBase, &errorBase)){
		XFixesSelectSelectionInput(m_display, m_window, m_clipboardAtom, XFixesSetSelectionOwnerNotifyMask);
	}
	else{
		m_fixesEventBase = -1;
		Log("Clipboard: no XFixes, copies made on this computer are not seen");
	}
	XFlush(m_display);
	return true;
}

void X11Clipboard::Close()
{
	if (m_display == nullptr){
		return;
	}
	if (m_window != 0){
		XDestroyWindow(m_display, m_window);
		m_window = 0;
	}
	XCloseDisplay(m_display);
	m_display = nullptr;
}

void X11Clipboard::Run()
{
	if (!Open()){
		return;
	}

	while (m_running){
		PutPendingText();
		while (m_running && XPending(m_display) > 0){
			XEvent event;
			XNextEvent(m_display, &event);
			HandleEvent(event);
		}

		pollfd fds[2] = {{ConnectionNumber(m_display), POLLIN, 0}, {m_wakeRead, POLLIN, 0}};
		poll(fds, 2, 1000);
		if ((fds[1].revents & POLLIN) != 0){
			char buffer[64];
			while (read(m_wakeRead, buffer, sizeof(buffer)) > 0){
			}
		}
	}

	Close();
}

void X11Clipboard::HandleEvent(XEvent& event)
{
	if (m_fixesEventBase >= 0 && event.type == m_fixesEventBase + XFixesSelectionNotify){
		const auto& notify = reinterpret_cast<const XFixesSelectionNotifyEvent&>(event);
		if (notify.selection == m_clipboardAtom && notify.owner != None && notify.owner != m_window){
			RequestText(m_utf8Atom, notify.selection_timestamp);
		}
		return;
	}

	switch (event.type){
	case SelectionNotify:
		if (event.xselection.selection != m_clipboardAtom){
			break;
		}
		if (event.xselection.property == None){
			// No UTF-8 from this owner: an older program may still have Latin-1.
			if (event.xselection.target == m_utf8Atom){
				RequestText(XA_STRING, event.xselection.time);
			}
			break;
		}
		ReadText(event.xselection.property, event.xselection.target);
		break;
	case SelectionRequest:
		AnswerRequest(event.xselectionrequest.requestor, event.xselectionrequest.selection, event.xselectionrequest.target,
					event.xselectionrequest.property, event.xselectionrequest.time);
		break;
	case SelectionClear:
		if (event.xselectionclear.selection == m_clipboardAtom){
			// Another program copied something: it is seen through XFixes.
			m_owner = false;
			m_ownText.clear();
		}
		break;
	default:
		break;
	}
}

void X11Clipboard::RequestText(unsigned long target, unsigned long time)
{
	XDeleteProperty(m_display, m_window, m_propertyAtom);
	XConvertSelection(m_display, m_clipboardAtom, target, m_propertyAtom, m_window, time);
	XFlush(m_display);
}

void X11Clipboard::ReadText(unsigned long property, unsigned long target)
{
	Atom type = None;
	int format = 0;
	unsigned long items = 0;
	unsigned long bytesAfter = 0;
	unsigned char* data = nullptr;
	// One more byte than allowed tells a text that is too large.
	const long maxLongs = static_cast<long>(MaxClipboardTextBytes / 4 + 1);
	const int result = XGetWindowProperty(m_display, m_window, property, 0, maxLongs, True, AnyPropertyType,
				&type, &format, &items, &bytesAfter, &data);
	if (result != Success){
		return;
	}

	std::string text;
	bool tooLarge = false;
	if (type == m_incrAtom){
		tooLarge = true; // the owner sends large texts in pieces
	}
	else if (format == 8 && data != nullptr){
		tooLarge = bytesAfter > 0 || items > MaxClipboardTextBytes;
		if (!tooLarge){
			text = target == XA_STRING ? Latin1ToUtf8(data, items) : std::string(reinterpret_cast<const char*>(data), items);
		}
	}
	if (data != nullptr){
		XFree(data);
	}

	if (tooLarge){
		if (!m_tooLargeLogged){
			Log("Clipboard: a text too large for the viewer (at most {} bytes)", MaxClipboardTextBytes);
			m_tooLargeLogged = true;
		}
		return;
	}
	OnLocalText(std::move(text));
}

void X11Clipboard::OnLocalText(std::string text)
{
	// Some programs end the text with a zero.
	while (!text.empty() && text.back() == '\0'){
		text.pop_back();
	}
	if (text.empty() || text == m_lastText){
		return;
	}
	m_lastText = text;
	m_handler(text);
}

void X11Clipboard::AnswerRequest(unsigned long requestor, unsigned long selection, unsigned long target, unsigned long property, unsigned long time)
{
	XSelectionEvent reply{};
	reply.type = SelectionNotify;
	reply.display = m_display;
	reply.requestor = requestor;
	reply.selection = selection;
	reply.target = target;
	reply.time = time;
	reply.property = None;

	// Obsolete clients name no property: the target is used then.
	const Atom answerProperty = property != None ? property : target;
	if (selection == m_clipboardAtom && m_owner){
		const bool ascii = IsAscii(m_ownText);
		if (target == m_targetsAtom){
			Atom targets[4] = {m_targetsAtom, m_utf8Atom, m_textAtom, XA_STRING};
			XChangeProperty(m_display, requestor, answerProperty, XA_ATOM, 32, PropModeReplace,
						reinterpret_cast<unsigned char*>(targets), ascii ? 4 : 3);
			reply.property = answerProperty;
		}
		else if (target == m_utf8Atom || target == m_textAtom || (target == XA_STRING && ascii)){
			const Atom type = target == XA_STRING ? XA_STRING : m_utf8Atom;
			XChangeProperty(m_display, requestor, answerProperty, type, 8, PropModeReplace,
						reinterpret_cast<const unsigned char*>(m_ownText.data()), static_cast<int>(m_ownText.size()));
			reply.property = answerProperty;
		}
	}

	XSendEvent(m_display, requestor, False, NoEventMask, reinterpret_cast<XEvent*>(&reply));
	XFlush(m_display);
}

void X11Clipboard::PutPendingText()
{
	std::string text;
	{
		std::lock_guard lock(m_mutex);
		if (!m_hasPendingText){
			return;
		}
		text = std::move(m_pendingText);
		m_pendingText.clear();
		m_hasPendingText = false;
	}

	if (m_dryRun){
		Log("Clipboard: dry run: {} bytes from the viewer not put on the clipboard", text.size());
		return;
	}

	m_ownText = text;
	m_lastText = std::move(text);
	XSetSelectionOwner(m_display, m_clipboardAtom, m_window, CurrentTime);
	m_owner = XGetSelectionOwner(m_display, m_clipboardAtom) == m_window;
	if (!m_owner){
		Log("Clipboard: cannot take the clipboard of the X display");
	}
	XFlush(m_display);
}

} // namespace desktophost
