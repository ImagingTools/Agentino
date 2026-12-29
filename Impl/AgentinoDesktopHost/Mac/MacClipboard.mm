#include "MacClipboard.h"

#include "../Log.h"

#import <AppKit/AppKit.h>

#include <atomic>

namespace desktophost
{

struct MacClipboard::State
{
	TextHandler handler;
	bool dryRun = false;
	std::atomic<bool> running{false};
	dispatch_source_t timer = nil;
	NSInteger changeCount = -1;   ///< The last change seen (or made here).
	std::string lastText;
	bool tooLargeLogged = false;
};

namespace
{

constexpr uint64_t PollIntervalNs = 300 * NSEC_PER_MSEC;

/// On the main queue.
void Poll(MacClipboard::State& state)
{
	NSPasteboard* pasteboard = [NSPasteboard generalPasteboard];
	const NSInteger changeCount = pasteboard.changeCount;
	if (changeCount == state.changeCount){
		return;
	}
	state.changeCount = changeCount;

	NSString* string = [pasteboard stringForType:NSPasteboardTypeString];
	if (string == nil){
		return;
	}
	const NSUInteger size = [string lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
	if (size > MaxClipboardTextBytes){
		if (!state.tooLargeLogged){
			Log("Clipboard: a text too large for the viewer (at most {} bytes)", MaxClipboardTextBytes);
			state.tooLargeLogged = true;
		}
		return;
	}
	const char* bytes = string.UTF8String;
	if (bytes == nullptr){
		return;
	}
	std::string text(bytes);
	if (text.empty() || text == state.lastText){
		return;
	}
	state.lastText = text;
	if (state.handler){
		state.handler(text);
	}
}

} // namespace

MacClipboard::MacClipboard(TextHandler handler, bool dryRun)
	:m_state(std::make_shared<State>())
{
	m_state->handler = std::move(handler);
	m_state->dryRun = dryRun;
}

MacClipboard::~MacClipboard()
{
	Stop();
}

void MacClipboard::Start()
{
	if (m_state->running.exchange(true)){
		return;
	}
	std::shared_ptr<State> state = m_state;
	dispatch_async(dispatch_get_main_queue(), ^{
		if (!state->running){
			return;
		}
		// What is on the pasteboard already is not sent: only what is copied from now on.
		state->changeCount = [NSPasteboard generalPasteboard].changeCount;
		dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
		if (timer == nil){
			Log("Clipboard: no timer");
			return;
		}
		dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, int64_t(PollIntervalNs)), PollIntervalNs, PollIntervalNs / 4);
		dispatch_source_set_event_handler(timer, ^{
			if (state->running){
				@autoreleasepool {
					Poll(*state);
				}
			}
		});
		dispatch_resume(timer);
		state->timer = timer;
	});
}

void MacClipboard::Stop()
{
	if (!m_state->running.exchange(false)){
		return;
	}
	std::shared_ptr<State> state = m_state;
	dispatch_async(dispatch_get_main_queue(), ^{
		if (state->timer != nil){
			dispatch_source_cancel(state->timer);
			state->timer = nil;
		}
	});
}

void MacClipboard::SetText(const std::string& text)
{
	std::shared_ptr<State> state = m_state;
	const std::string copy = text;
	dispatch_async(dispatch_get_main_queue(), ^{
		if (state->dryRun){
			Log("Clipboard: dry run: {} bytes from the viewer not put on the clipboard", copy.size());
			return;
		}
		@autoreleasepool {
			NSString* string = [[NSString alloc] initWithBytes:copy.data() length:copy.size() encoding:NSUTF8StringEncoding];
			if (string == nil){
				Log("Clipboard: the text of the viewer is no UTF-8");
				return;
			}
			NSPasteboard* pasteboard = [NSPasteboard generalPasteboard];
			[pasteboard clearContents];
			if (![pasteboard setString:string forType:NSPasteboardTypeString]){
				Log("Clipboard: cannot put the text on the pasteboard");
				return;
			}
			// Not sent back to the viewer as a change.
			state->changeCount = pasteboard.changeCount;
			state->lastText = copy;
		}
	});
}

} // namespace desktophost
