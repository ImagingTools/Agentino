#pragma once

#include "../Platform.h"

#include <atomic>
#include <functional>
#include <memory>

namespace desktophost
{

/**
	Event loop of the main thread on macOS: the one of AppKit (NSApplication), so that the windows
	of the helper work. Tasks of other threads go to the main dispatch queue.

	SIGTERM, SIGHUP and SIGINT end the session like a log off on Windows: launchd sends SIGTERM to
	the launch agents of a session that ends.
*/
class MacMainLoop: public IMainLoop
{
public:
	explicit MacMainLoop(std::function<void()> endSession);
	~MacMainLoop() override;

	/// Installs the handlers of the termination signals; false on failure.
	bool Create();

	// reimplemented (IMainLoop)
	void Post(std::function<void()> task) override;
	void StartTimer(unsigned intervalMs, std::function<void()> tick) override;
	void StopTimer() override;
	void Run() override;
	void Quit() override;

private:
	struct Sources;

	std::function<void()> m_endSession;
	/// False once the loop has ended: tasks posted later are dropped.
	std::shared_ptr<std::atomic<bool>> m_alive;
	std::unique_ptr<Sources> m_sources;
	bool m_quit = false;
	bool m_running = false;
};

} // namespace desktophost
