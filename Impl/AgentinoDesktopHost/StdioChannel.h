#pragma once

#include <windows.h>

#include <nlohmann/json.hpp>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace desktophost
{

/**
	Line-delimited JSON over the standard handles: the only channel between this process and
	the agent service. The agent creates anonymous pipes and passes only them to the process
	(PROC_THREAD_ATTRIBUTE_HANDLE_LIST), so nobody else can talk to the helper.

	Agent -> helper: {"t":"signal","data":{...}}, {"t":"close","reason":"..."}.
	Helper -> agent: {"t":"state","state":"...","reason":"..."}, {"t":"signal","data":{...}},
	{"t":"log","text":"..."}, {"t":"sas"} (Ctrl+Alt+Del asked by the operator, not in view-only).
	A viewer asks for Ctrl+Alt+Del with the signaling message {"type":"sas"}.
*/
class StdioChannel
{
public:
	/// Called on the reader thread for each received message; a null message means end of input.
	using MessageHandler = std::function<void(nlohmann::json* message)>;

	StdioChannel();
	~StdioChannel();

	/// False when the process was started without usable standard handles.
	bool IsAvailable() const;
	void StartReading(MessageHandler handler);
	/// Thread-safe. Never logs: Log() calls this method while holding the log mutex.
	bool Write(const nlohmann::json& message);
	/// Unblocks the reader and waits for it.
	void Stop();

private:
	void ReadLoop();

	HANDLE m_input = nullptr;
	HANDLE m_output = nullptr;
	MessageHandler m_handler;
	std::thread m_reader;
	std::mutex m_writeMutex;
	std::atomic<bool> m_stopping{false};
};

} // namespace desktophost
