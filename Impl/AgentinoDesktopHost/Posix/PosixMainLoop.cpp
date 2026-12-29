#include "PosixMainLoop.h"

#include "../Clock.h"
#include "../Log.h"

#include <cerrno>
#include <csignal>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace desktophost
{

namespace
{

// Write end of the signal pipe of the loop that runs; the handler may only write to it.
std::atomic<int> s_signalWrite{-1};

void OnSignal(int signal)
{
	const int savedErrno = errno;
	const int fd = s_signalWrite.load();
	if (fd >= 0){
		const char value = static_cast<char>(signal);
		[[maybe_unused]] const ssize_t written = write(fd, &value, 1);
	}
	errno = savedErrno;
}

bool MakePipe(int& readEnd, int& writeEnd)
{
	int fds[2];
	if (pipe(fds) != 0){
		return false;
	}
	for (const int fd : fds){
		fcntl(fd, F_SETFD, FD_CLOEXEC);
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	}
	readEnd = fds[0];
	writeEnd = fds[1];
	return true;
}

void Drain(int fd)
{
	char buffer[64];
	while (read(fd, buffer, sizeof(buffer)) > 0){
	}
}

void CloseDescriptor(int& fd)
{
	if (fd >= 0){
		close(fd);
		fd = -1;
	}
}

} // namespace

PosixMainLoop::PosixMainLoop(std::function<void()> endSession)
	:m_endSession(std::move(endSession))
{
}

PosixMainLoop::~PosixMainLoop()
{
	if (s_signalWrite.load() == m_signalWrite){
		s_signalWrite = -1;
	}
	for (const int signal : {SIGTERM, SIGHUP, SIGINT}){
		std::signal(signal, SIG_DFL);
	}
	CloseDescriptor(m_wakeRead);
	CloseDescriptor(m_wakeWrite);
	CloseDescriptor(m_signalRead);
	CloseDescriptor(m_signalWrite);
}

bool PosixMainLoop::Create()
{
	if (!MakePipe(m_wakeRead, m_wakeWrite) || !MakePipe(m_signalRead, m_signalWrite)){
		Log("Main loop: cannot create a pipe: {}", std::strerror(errno));
		return false;
	}

	s_signalWrite = m_signalWrite;
	struct sigaction action{};
	action.sa_handler = OnSignal;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_RESTART;
	for (const int signal : {SIGTERM, SIGHUP, SIGINT}){
		sigaction(signal, &action, nullptr);
	}
	return true;
}

void PosixMainLoop::WatchDescriptor(int fd, std::function<void()> ready)
{
	m_watches.emplace_back(fd, std::move(ready));
}

void PosixMainLoop::Post(std::function<void()> task)
{
	{
		std::lock_guard lock(m_mutex);
		if (m_ended){
			return;
		}
		m_tasks.push_back(std::move(task));
	}
	Wake();
}

void PosixMainLoop::StartTimer(unsigned intervalMs, std::function<void()> tick)
{
	m_tick = std::move(tick);
	m_intervalTicks = std::max<int64_t>(1, std::llround(intervalMs / clock::TicksToMs(1)));
	m_nextTickTicks = clock::TicksNow() + m_intervalTicks;
}

void PosixMainLoop::StopTimer()
{
	m_tick = nullptr;
}

void PosixMainLoop::Run()
{
	// A Quit() before Run() (a refusal at the start) ends the loop at once, as on Windows.
	while (!m_quit){
		int timeoutMs = -1;
		if (m_tick){
			const double untilTickMs = clock::TicksToMs(m_nextTickTicks - clock::TicksNow());
			timeoutMs = static_cast<int>(std::clamp(std::ceil(untilTickMs), 0.0, 60'000.0));
		}

		std::vector<pollfd> fds;
		fds.push_back({m_wakeRead, POLLIN, 0});
		fds.push_back({m_signalRead, POLLIN, 0});
		for (const auto& watch : m_watches){
			fds.push_back({watch.first, POLLIN, 0});
		}
		const int ready = poll(fds.data(), fds.size(), timeoutMs);
		if (ready < 0 && errno != EINTR){
			Log("Main loop: poll failed: {}", std::strerror(errno));
			break;
		}

		if (ready > 0 && (fds[1].revents & POLLIN) != 0){
			Drain(m_signalRead);
			Log("Termination signal: ending the session");
			if (m_endSession){
				m_endSession();
			}
			Quit();
		}
		if (ready > 0 && (fds[0].revents & POLLIN) != 0){
			Drain(m_wakeRead);
		}
		RunTasks();
		for (size_t i = 0; ready > 0 && i < m_watches.size() && !m_quit; ++i){
			if ((fds[i + 2].revents & (POLLIN | POLLHUP | POLLERR)) != 0){
				m_watches[i].second();
			}
		}

		if (m_tick && !m_quit){
			const int64_t now = clock::TicksNow();
			if (now >= m_nextTickTicks){
				// Keep the cadence, but don't catch up after a stall.
				m_nextTickTicks = std::max(m_nextTickTicks + m_intervalTicks, now);
				std::function<void()> tick = m_tick;
				tick();
			}
		}
	}

	std::lock_guard lock(m_mutex);
	m_ended = true;
	m_tasks.clear();
}

void PosixMainLoop::Quit()
{
	m_quit = true;
	Wake();
}

void PosixMainLoop::Wake()
{
	const char value = 1;
	// A full pipe already wakes the loop.
	[[maybe_unused]] const ssize_t written = write(m_wakeWrite, &value, 1);
}

void PosixMainLoop::RunTasks()
{
	std::deque<std::function<void()>> tasks;
	{
		std::lock_guard lock(m_mutex);
		tasks.swap(m_tasks);
	}
	for (std::function<void()>& task : tasks){
		task();
	}
}

} // namespace desktophost
