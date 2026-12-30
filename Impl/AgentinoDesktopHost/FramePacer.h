#pragma once

#include <rtc/rtc.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace desktophost
{

/**
	Paces outgoing RTP packets at a given rate, like rtc::PacingHandler, and reports when the
	last packet of each frame (RTP marker bit) has actually been sent.

	Why not rtc::PacingHandler: the viewer must subtract the time a frame waits in our own
	queue from its congestion signal, otherwise large frames (scrolling, video) look like
	network congestion and the bitrate controller spirals down. PacingHandler doesn't tell
	when a packet left. It also caps its budget at one send interval, so every late wake-up
	of its thread pool lowers the real rate below the configured one.

	Own thread; 1 ms steps (needs timeBeginPeriod(1)); the budget carries over up to
	MaxBurstMs, so late wake-ups don't cost rate.
*/
class FramePacer final: public rtc::MediaHandler
{
public:
	/// Called on the pacer thread: RTP timestamp of the frame, ms from enqueue to the last packet sent.
	using FrameSentCallback = std::function<void(uint32_t rtpTimestamp, double delayMs)>;

	FramePacer(double bitsPerSecond, FrameSentCallback onFrameSent);
	~FramePacer() override;

	void SetBitrate(double bitsPerSecond);

	void outgoing(rtc::message_vector& messages, const rtc::message_callback& send) override;

private:
	struct Item
	{
		rtc::message_ptr message;
		int64_t enqueueTicks = 0;
		bool frameEnd = false;
		uint32_t rtpTimestamp = 0;
	};

	void Run();

	static constexpr double MaxBurstMs = 5.0;

	std::atomic<double> m_bytesPerSecond;
	const FrameSentCallback m_onFrameSent;

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::deque<Item> m_queue; // guarded by m_mutex
	rtc::message_callback m_send; // guarded by m_mutex
	bool m_stop = false; // guarded by m_mutex
	std::atomic<bool> m_sendFailed{false};
	std::thread m_thread;
};

} // namespace desktophost
