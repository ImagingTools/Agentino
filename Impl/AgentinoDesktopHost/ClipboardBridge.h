#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace desktophost
{

/**
	Text of the clipboard of the session, both ways.

	A thread of its own owns a message-only window that listens to the clipboard
	(AddClipboardFormatListener) and puts the text of the viewer on it. The clipboard belongs to
	the window station, not to a desktop, so the window stays on the desktop the helper started
	on and sees the copies made on the logon screen as well.

	Only Unicode text goes, at most \ref MaxTextBytes in UTF-8: a larger text would not fit into
	one message of the data channel. A text put on the clipboard for the viewer does not come
	back to it as a change.
*/
class ClipboardBridge
{
public:
	/// Text copied on the remote computer, UTF-8; called on the thread of the bridge.
	using TextHandler = std::function<void(const std::string& text)>;

	static constexpr size_t MaxTextBytes = 128 * 1024;

	/// \param dryRun Logs the text of the viewer instead of putting it on the clipboard.
	ClipboardBridge(TextHandler handler, bool dryRun);
	~ClipboardBridge();

	void Start();
	void Stop();

	/// Puts the text (UTF-8) on the clipboard; from any thread.
	void SetText(const std::string& text);

private:
	void Run();
	void OnClipboardUpdate();
	void PutPendingText();
	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

	TextHandler m_handler;
	const bool m_dryRun;
	std::thread m_thread;
	std::atomic<HWND> m_window{nullptr};

	std::mutex m_mutex;
	std::wstring m_pendingText; // guarded by m_mutex
	bool m_hasPendingText = false; // guarded by m_mutex

	std::wstring m_lastText; // the thread of the bridge only: the text both sides have now
	bool m_tooLargeLogged = false;
};

} // namespace desktophost
