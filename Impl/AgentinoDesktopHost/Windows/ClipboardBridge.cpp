#include "ClipboardBridge.h"

#include "WinText.h"
#include "../Log.h"

#include <chrono>

namespace desktophost
{

namespace
{

constexpr UINT WM_APP_PUT_TEXT = WM_APP + 1;
constexpr wchar_t WindowClassName[] = L"AgentinoDesktopHostClipboard";

// Another program may hold the clipboard for a moment.
bool OpenClipboardPatiently(HWND window)
{
	for (int attempt = 0; attempt < 20; ++attempt){
		if (OpenClipboard(window)){
			return true;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return false;
}

} // namespace

ClipboardBridge::ClipboardBridge(TextHandler handler, bool dryRun)
	:m_handler(std::move(handler)),
	m_dryRun(dryRun)
{
}

ClipboardBridge::~ClipboardBridge()
{
	Stop();
}

void ClipboardBridge::Start()
{
	if (m_thread.joinable()){
		return;
	}
	m_thread = std::thread([this]() { Run(); });
}

void ClipboardBridge::Stop()
{
	if (!m_thread.joinable()){
		return;
	}
	// The window may not exist yet: wait for it, or for the thread to give up.
	for (int attempt = 0; attempt < 200 && m_window == nullptr; ++attempt){
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	if (const HWND window = m_window){
		PostMessageW(window, WM_CLOSE, 0, 0);
	}
	m_thread.join();
}

void ClipboardBridge::SetText(const std::string& text)
{
	std::wstring wide = Widen(text);
	{
		std::lock_guard lock(m_mutex);
		m_pendingText = std::move(wide);
		m_hasPendingText = true;
	}
	if (const HWND window = m_window){
		PostMessageW(window, WM_APP_PUT_TEXT, 0, 0);
	}
}

void ClipboardBridge::Run()
{
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW windowClass{};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = &ClipboardBridge::WindowProc;
	windowClass.hInstance = instance;
	windowClass.lpszClassName = WindowClassName;
	RegisterClassExW(&windowClass); // fails harmlessly when a bridge before registered it

	const HWND window = CreateWindowExW(0, WindowClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
	if (window == nullptr){
		Log("Clipboard: cannot create the window: error {}", GetLastError());
		return;
	}
	if (!AddClipboardFormatListener(window)){
		Log("Clipboard: cannot listen to the clipboard: error {}", GetLastError());
		DestroyWindow(window);
		return;
	}
	m_window = window;
	// A text the viewer sent before the window existed.
	PostMessageW(window, WM_APP_PUT_TEXT, 0, 0);

	MSG message;
	while (GetMessageW(&message, nullptr, 0, 0) > 0){
		DispatchMessageW(&message);
	}
	m_window = nullptr;
}

LRESULT CALLBACK ClipboardBridge::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE){
		const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
	}
	auto* self = reinterpret_cast<ClipboardBridge*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	switch (message){
	case WM_CLIPBOARDUPDATE:
		if (self != nullptr){
			self->OnClipboardUpdate();
		}
		return 0;
	case WM_APP_PUT_TEXT:
		if (self != nullptr){
			self->PutPendingText();
		}
		return 0;
	case WM_CLOSE:
		RemoveClipboardFormatListener(window);
		DestroyWindow(window);
		return 0;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	default:
		return DefWindowProcW(window, message, wParam, lParam);
	}
}

void ClipboardBridge::OnClipboardUpdate()
{
	const HWND window = m_window;
	if (GetClipboardOwner() == window || !IsClipboardFormatAvailable(CF_UNICODETEXT)){
		return;
	}
	if (!OpenClipboardPatiently(window)){
		Log("Clipboard: cannot open the clipboard to read it: error {}", GetLastError());
		return;
	}
	std::wstring text;
	if (const HANDLE data = GetClipboardData(CF_UNICODETEXT)){
		if (const auto* chars = static_cast<const wchar_t*>(GlobalLock(data))){
			// The text ends at its terminating zero, or with the memory block.
			const size_t maxChars = GlobalSize(data) / sizeof(wchar_t);
			size_t length = 0;
			while (length < maxChars && chars[length] != L'\0'){
				++length;
			}
			text.assign(chars, length);
			GlobalUnlock(data);
		}
	}
	CloseClipboard();

	if (text.empty() || text == m_lastText){
		return;
	}
	std::string utf8 = Narrow(text);
	if (utf8.size() > MaxClipboardTextBytes){
		if (!m_tooLargeLogged){
			Log("Clipboard: a text of {} bytes is too large for the viewer (at most {})", utf8.size(), MaxClipboardTextBytes);
			m_tooLargeLogged = true;
		}
		return;
	}
	m_lastText = std::move(text);
	m_handler(utf8);
}

void ClipboardBridge::PutPendingText()
{
	std::wstring text;
	{
		std::lock_guard lock(m_mutex);
		if (!m_hasPendingText){
			return;
		}
		text = std::move(m_pendingText);
		m_pendingText.clear();
		m_hasPendingText = false;
	}
	// Browsers end lines with LF; Windows programs expect CR LF.
	std::wstring windowsText;
	windowsText.reserve(text.size());
	for (size_t index = 0; index < text.size(); ++index){
		if (text[index] == L'\n' && (index == 0 || text[index - 1] != L'\r')){
			windowsText.push_back(L'\r');
		}
		windowsText.push_back(text[index]);
	}
	text = std::move(windowsText);
	// The viewer sends back what it got from here, too: no news, nothing to write.
	if (text == m_lastText){
		return;
	}
	m_lastText = text;
	if (m_dryRun){
		Log("Clipboard: dry run: {} characters from the viewer not put on the clipboard", text.size());
		return;
	}

	const HWND window = m_window;
	if (!OpenClipboardPatiently(window)){
		Log("Clipboard: cannot open the clipboard to write it: error {}", GetLastError());
		return;
	}
	bool done = false;
	if (EmptyClipboard()){
		const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
		if (const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)){
			if (void* target = GlobalLock(memory)){
				memcpy(target, text.c_str(), bytes);
				GlobalUnlock(memory);
				done = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
			}
			if (!done){
				GlobalFree(memory);
			}
		}
	}
	const DWORD error = done ? 0 : GetLastError();
	CloseClipboard();
	if (!done){
		Log("Clipboard: cannot put the text of the viewer on the clipboard: error {}", error);
	}
}

} // namespace desktophost
