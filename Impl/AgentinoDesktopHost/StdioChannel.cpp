#include "StdioChannel.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace desktophost
{

namespace
{

// A signaling message is a few kilobytes; anything far larger is not from the agent.
constexpr size_t MaxLineSize = 1024 * 1024;

#if defined(_WIN32)
bool IsUsable(HANDLE handle)
{
	return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetFileType(handle) != FILE_TYPE_UNKNOWN;
}
#else
bool IsUsable(int descriptor)
{
	struct stat status{};
	// A terminal is a person, not the agent.
	return fstat(descriptor, &status) == 0 && !isatty(descriptor);
}
#endif

} // namespace

StdioChannel::StdioChannel()
#if defined(_WIN32)
	:m_input(GetStdHandle(STD_INPUT_HANDLE)),
	m_output(GetStdHandle(STD_OUTPUT_HANDLE))
#endif
{
#if !defined(_WIN32)
	int wake[2] = {-1, -1};
	if (pipe(wake) == 0){
		fcntl(wake[0], F_SETFD, FD_CLOEXEC);
		fcntl(wake[1], F_SETFD, FD_CLOEXEC);
		m_wakeRead = wake[0];
		m_wakeWrite = wake[1];
	}
#endif
}

StdioChannel::~StdioChannel()
{
	Stop();
#if !defined(_WIN32)
	if (m_wakeRead >= 0){
		close(m_wakeRead);
	}
	if (m_wakeWrite >= 0){
		close(m_wakeWrite);
	}
#endif
}

bool StdioChannel::IsAvailable() const
{
#if defined(_WIN32)
	return IsUsable(m_input) && IsUsable(m_output);
#else
	return IsUsable(STDIN_FILENO) && IsUsable(STDOUT_FILENO) && m_wakeRead >= 0;
#endif
}

void StdioChannel::StartReading(MessageHandler handler)
{
	m_handler = std::move(handler);
	m_reader = std::thread([this] { ReadLoop(); });
}

bool StdioChannel::Write(const nlohmann::json& message)
{
	// Invalid UTF-8 (e.g. from a log line) must not throw: replace it.
	std::string line = message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
	line += '\n';

	std::lock_guard lock(m_writeMutex);
	return WriteAll(line.data(), line.size());
}

bool StdioChannel::WriteAll(const char* data, size_t size)
{
	while (size > 0){
#if defined(_WIN32)
		DWORD written = 0;
		if (!WriteFile(m_output, data, static_cast<DWORD>(size), &written, nullptr) || written == 0){
			return false;
		}
#else
		const ssize_t written = write(STDOUT_FILENO, data, size);
		if (written < 0 && errno == EINTR){
			continue;
		}
		if (written <= 0){
			return false;
		}
#endif
		data += written;
		size -= static_cast<size_t>(written);
	}
	return true;
}

void StdioChannel::Stop()
{
	if (!m_reader.joinable()){
		return;
	}
	m_stopping = true;
#if defined(_WIN32)
	// ReadFile on an anonymous pipe is synchronous; cancel it from here.
	CancelSynchronousIo(m_reader.native_handle());
#else
	const char wake = 1;
	[[maybe_unused]] const ssize_t written = write(m_wakeWrite, &wake, 1);
#endif
	m_reader.join();
}

size_t StdioChannel::ReadSome(char* buffer, size_t size)
{
#if defined(_WIN32)
	DWORD read = 0;
	if (!ReadFile(m_input, buffer, static_cast<DWORD>(size), &read, nullptr)){
		return 0;
	}
	return read;
#else
	for (;;){
		pollfd descriptors[2] = {{STDIN_FILENO, POLLIN, 0}, {m_wakeRead, POLLIN, 0}};
		if (poll(descriptors, 2, -1) < 0){
			if (errno == EINTR){
				continue;
			}
			return 0;
		}
		if (descriptors[1].revents != 0 || m_stopping){
			return 0;
		}
		const ssize_t read = ::read(STDIN_FILENO, buffer, size);
		if (read < 0 && errno == EINTR){
			continue;
		}
		return read > 0 ? static_cast<size_t>(read) : 0;
	}
#endif
}

void StdioChannel::ReadLoop()
{
	std::string pending;
	char buffer[64 * 1024];
	for (;;){
		const size_t read = ReadSome(buffer, sizeof(buffer));
		if (read == 0){
			break;
		}
		pending.append(buffer, read);

		size_t start = 0;
		for (;;){
			const size_t end = pending.find('\n', start);
			if (end == std::string::npos){
				break;
			}
			std::string_view line(pending.data() + start, end - start);
			if (!line.empty() && line.back() == '\r'){
				line.remove_suffix(1);
			}
			start = end + 1;
			if (line.empty()){
				continue;
			}
			nlohmann::json message = nlohmann::json::parse(line, nullptr, false);
			if (!message.is_discarded() && message.is_object()){
				m_handler(new nlohmann::json(std::move(message)));
			}
		}
		pending.erase(0, start);
		if (pending.size() > MaxLineSize){
			break;
		}
	}

	if (!m_stopping){
		m_handler(nullptr);
	}
}

} // namespace desktophost
