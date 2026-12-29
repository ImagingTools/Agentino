#pragma once

#include "../Platform.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace desktophost
{

/**
	Event loop of the main thread on Linux and macOS: poll() on a wake pipe, the pipe of the
	termination signals and the descriptors of the user interface (e.g. the X connection).

	SIGTERM, SIGHUP and SIGINT end the session like a log off on Windows: systemd sends them to
	the processes of a session that ends.
*/
class PosixMainLoop: public IMainLoop
{
public:
	explicit PosixMainLoop(std::function<void()> endSession);
	~PosixMainLoop() override;

	/// Creates the pipes and installs the signal handlers; false on failure.
	bool Create();
	/// \p ready runs on the main thread whenever \p fd is readable. Before Run().
	void WatchDescriptor(int fd, std::function<void()> ready);

	// reimplemented (IMainLoop)
	void Post(std::function<void()> task) override;
	void StartTimer(unsigned intervalMs, std::function<void()> tick) override;
	void StopTimer() override;
	void Run() override;
	void Quit() override;

private:
	void Wake();
	void RunTasks();

	std::function<void()> m_endSession;

	std::mutex m_mutex;
	std::deque<std::function<void()>> m_tasks;
	bool m_ended = false;

	int m_wakeRead = -1;
	int m_wakeWrite = -1;
	int m_signalRead = -1;
	int m_signalWrite = -1;
	std::vector<std::pair<int, std::function<void()>>> m_watches;

	std::function<void()> m_tick;
	int64_t m_intervalTicks = 0;
	int64_t m_nextTickTicks = 0;
	bool m_quit = false;
};

} // namespace desktophost
