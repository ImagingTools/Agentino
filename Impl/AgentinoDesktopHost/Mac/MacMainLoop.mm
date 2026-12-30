#include "MacMainLoop.h"

#include "../Log.h"

#import <AppKit/AppKit.h>

#include <csignal>
#include <vector>

namespace desktophost
{

struct MacMainLoop::Sources
{
	dispatch_source_t timer = nullptr;
	std::vector<dispatch_source_t> signals;
};

namespace
{

/// Makes -[NSApplication run] return now, not with the next event.
void WakeApplication()
{
	NSEvent* event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
										location:NSZeroPoint
								   modifierFlags:0
									   timestamp:0
									windowNumber:0
										 context:nil
										 subtype:0
										   data1:0
										   data2:0];
	[NSApp postEvent:event atStart:YES];
}

} // namespace

MacMainLoop::MacMainLoop(std::function<void()> endSession)
	:m_endSession(std::move(endSession)),
	m_alive(std::make_shared<std::atomic<bool>>(true)),
	m_sources(std::make_unique<Sources>())
{
}

MacMainLoop::~MacMainLoop()
{
	m_alive->store(false);
	StopTimer();
	for (dispatch_source_t source : m_sources->signals){
		dispatch_source_cancel(source);
	}
	m_sources->signals.clear();
}

bool MacMainLoop::Create()
{
	[NSApplication sharedApplication];

	for (int signalNumber : {SIGTERM, SIGHUP, SIGINT}){
		// Delivered to the dispatch source instead of ending the process.
		std::signal(signalNumber, SIG_IGN);
		dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, uintptr_t(signalNumber), 0, dispatch_get_main_queue());
		if (source == nullptr){
			Log("Main loop: no dispatch source for the signal {}", signalNumber);
			return false;
		}
		std::shared_ptr<std::atomic<bool>> alive = m_alive;
		dispatch_source_set_event_handler(source, ^{
			if (alive->load()){
				Log("Termination signal: the session of the user ends");
				if (m_endSession){
					m_endSession();
				}
			}
		});
		dispatch_resume(source);
		m_sources->signals.push_back(source);
	}
	return true;
}

void MacMainLoop::Post(std::function<void()> task)
{
	std::shared_ptr<std::atomic<bool>> alive = m_alive;
	auto owned = std::make_shared<std::function<void()>>(std::move(task));
	dispatch_async(dispatch_get_main_queue(), ^{
		if (alive->load()){
			(*owned)();
		}
	});
}

void MacMainLoop::StartTimer(unsigned intervalMs, std::function<void()> tick)
{
	StopTimer();
	dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
	if (timer == nullptr){
		Log("Main loop: no timer");
		return;
	}
	const uint64_t interval = uint64_t(intervalMs) * NSEC_PER_MSEC;
	dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, int64_t(interval)), interval, interval / 10);
	std::shared_ptr<std::atomic<bool>> alive = m_alive;
	auto owned = std::make_shared<std::function<void()>>(std::move(tick));
	dispatch_source_set_event_handler(timer, ^{
		if (alive->load()){
			(*owned)();
		}
	});
	dispatch_resume(timer);
	m_sources->timer = timer;
}

void MacMainLoop::StopTimer()
{
	if (m_sources->timer != nullptr){
		dispatch_source_cancel(m_sources->timer);
		m_sources->timer = nullptr;
	}
}

void MacMainLoop::Run()
{
	// A Quit() before Run() (a refusal at the start) ends the loop at once.
	if (!m_quit){
		m_running = true;
		[NSApp run];
		m_running = false;
	}
	m_alive->store(false);
}

void MacMainLoop::Quit()
{
	m_quit = true;
	if (m_running){
		[NSApp stop:nil];
		WakeApplication();
	}
}

} // namespace desktophost
