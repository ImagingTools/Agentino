#include "FramePacer.h"

#include "Clock.h"
#include "Log.h"

#include <algorithm>
#include <chrono>

namespace desktophost
{

namespace
{

bool IsRtpPacket(const rtc::Message& message)
{
	if (message.type != rtc::Message::Binary || message.size() < 12){
		return false;
	}
	const auto first = std::to_integer<uint8_t>(message[0]);
	const auto second = std::to_integer<uint8_t>(message[1]);
	return (first >> 6) == 2 && !(second >= 200 && second <= 206); // not RTCP
}

} // namespace

FramePacer::FramePacer(double bitsPerSecond, FrameSentCallback onFrameSent)
	:m_bytesPerSecond(bitsPerSecond / 8),
	m_onFrameSent(std::move(onFrameSent))
{
	m_thread = std::thread([this]() { Run(); });
}

FramePacer::~FramePacer()
{
	{
		std::lock_guard lock(m_mutex);
		m_stop = true;
	}
	m_wake.notify_all();
	if (m_thread.joinable()){
		m_thread.join();
	}
}

void FramePacer::SetBitrate(double bitsPerSecond)
{
	m_bytesPerSecond = bitsPerSecond / 8;
}

void FramePacer::outgoing(rtc::message_vector& messages, const rtc::message_callback& send)
{
	const int64_t now = clock::TicksNow();
	{
		std::lock_guard lock(m_mutex);
		m_send = send;
		for (rtc::message_ptr& message : messages){
			if (!message){
				continue;
			}
			Item item;
			item.enqueueTicks = now;
			if (IsRtpPacket(*message)){
				const auto byteAt = [&message](size_t i) { return std::to_integer<uint8_t>((*message)[i]); };
				item.frameEnd = (byteAt(1) & 0x80) != 0; // marker bit: last packet of a frame
				item.rtpTimestamp = (static_cast<uint32_t>(byteAt(4)) << 24) | (byteAt(5) << 16) | (byteAt(6) << 8) | byteAt(7);
			}
			item.message = std::move(message);
			m_queue.push_back(std::move(item));
		}
	}
	messages.clear();
	m_wake.notify_one();
}

void FramePacer::Run()
{
	double budget = 0;
	int64_t lastTicks = clock::TicksNow();

	std::unique_lock lock(m_mutex);
	while (!m_stop){
		if (m_queue.empty()){
			m_wake.wait(lock, [this]() { return m_stop || !m_queue.empty(); });
			if (m_stop){
				break;
			}
			// After idle: start with one step of budget, as a fresh frame should.
			lastTicks = clock::TicksNow();
			budget = m_bytesPerSecond.load() / 1000.0;
		}

		const double bytesPerSecond = m_bytesPerSecond.load();
		const int64_t now = clock::TicksNow();
		budget = std::min(budget + bytesPerSecond * clock::TicksToMs(now - lastTicks) / 1000.0, bytesPerSecond * MaxBurstMs / 1000.0);
		lastTicks = now;

		while (!m_queue.empty() && budget > 0){
			Item item = std::move(m_queue.front());
			m_queue.pop_front();
			const rtc::message_callback send = m_send;
			budget -= static_cast<double>(item.message->size());

			lock.unlock();
			bool sent = true;
			try{
				send(item.message);
			}
			catch (const std::exception& exception){
				sent = false;
				// The track is closed for good: one line, not one per queued packet.
				if (!m_sendFailed.exchange(true)){
					Log("pacer: send failed, dropping the queue: {}", exception.what());
				}
			}
			if (sent && item.frameEnd && m_onFrameSent){
				m_onFrameSent(item.rtpTimestamp, clock::TicksToMs(clock::TicksNow() - item.enqueueTicks));
			}
			lock.lock();
			if (!sent){
				m_queue.clear();
			}
		}

		if (!m_queue.empty()){
			m_wake.wait_for(lock, std::chrono::milliseconds(1), [this]() { return m_stop; });
		}
	}
}

} // namespace desktophost
