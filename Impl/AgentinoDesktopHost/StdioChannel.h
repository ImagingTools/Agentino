#pragma once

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
	(on Windows PROC_THREAD_ATTRIBUTE_HANDLE_LIST), so nobody else can talk to the helper.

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
	/// Reads what is there, blocking; 0 at the end of input or when stopped.
	size_t ReadSome(char* buffer, size_t size);
	bool WriteAll(const char* data, size_t size);

#if defined(_WIN32)
	void* m_input = nullptr;  // HANDLE
	void* m_output = nullptr; // HANDLE
#else
	int m_wakeRead = -1;  // self-pipe that unblocks the reader on Stop()
	int m_wakeWrite = -1;
#endif
	MessageHandler m_handler;
	std::thread m_reader;
	std::mutex m_writeMutex;
	std::atomic<bool> m_stopping{false};
};

} // namespace desktophost
