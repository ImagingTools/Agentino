#include "StdioChannel.h"

namespace desktophost
{

namespace
{

// A signaling message is a few kilobytes; anything far larger is not from the agent.
constexpr size_t MaxLineSize = 1024 * 1024;

bool IsUsable(HANDLE handle)
{
	return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetFileType(handle) != FILE_TYPE_UNKNOWN;
}

} // namespace

StdioChannel::StdioChannel()
	:m_input(GetStdHandle(STD_INPUT_HANDLE)),
	m_output(GetStdHandle(STD_OUTPUT_HANDLE))
{
}

StdioChannel::~StdioChannel()
{
	Stop();
}

bool StdioChannel::IsAvailable() const
{
	return IsUsable(m_input) && IsUsable(m_output);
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
	const char* data = line.data();
	size_t left = line.size();
	while (left > 0){
		DWORD written = 0;
		if (!WriteFile(m_output, data, static_cast<DWORD>(left), &written, nullptr) || written == 0){
			return false;
		}
		data += written;
		left -= written;
	}
	return true;
}

void StdioChannel::Stop()
{
	if (!m_reader.joinable()){
		return;
	}
	m_stopping = true;
	// ReadFile on an anonymous pipe is synchronous; cancel it from here.
	CancelSynchronousIo(m_reader.native_handle());
	m_reader.join();
}

void StdioChannel::ReadLoop()
{
	std::string pending;
	char buffer[64 * 1024];
	for (;;){
		DWORD read = 0;
		if (!ReadFile(m_input, buffer, sizeof(buffer), &read, nullptr) || read == 0){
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
