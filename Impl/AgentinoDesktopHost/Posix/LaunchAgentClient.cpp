#include "LaunchAgentClient.h"

#include <nlohmann/json.hpp>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace desktophost::launchagent
{

namespace
{

// Messages before the start are short; anything far larger is not from the agent.
constexpr size_t MaxLineSize = 64 * 1024;

// Not through Log(): there is no agent to send the lines to yet; launchd keeps stderr.
void Report(const std::string& text)
{
	std::fprintf(stderr, "AgentinoDesktopHost: %s\n", text.c_str());
	std::fflush(stderr);
}

std::string ErrnoText()
{
	return std::strerror(errno);
}

/// The socket and its folder belong to root, nobody else can write to the folder.
bool IsSocketOfRoot(const std::string& path, std::string& error)
{
	struct stat socketStatus{};
	if (lstat(path.c_str(), &socketStatus) != 0){
		error = "no socket of the agent at " + path + ": " + ErrnoText();
		return false;
	}
	if (!S_ISSOCK(socketStatus.st_mode) || socketStatus.st_uid != 0){
		error = path + " is not a socket of root";
		return false;
	}

	const size_t slash = path.rfind('/');
	const std::string folder = slash == 0 ? std::string("/") : path.substr(0, slash);
	struct stat folderStatus{};
	if (slash == std::string::npos || lstat(folder.c_str(), &folderStatus) != 0 || !S_ISDIR(folderStatus.st_mode)
				|| folderStatus.st_uid != 0 || (folderStatus.st_mode & (S_IWGRP | S_IWOTH)) != 0){
		error = "the folder of " + path + " is not of root only";
		return false;
	}
	return true;
}

/// User of the process on the other end of \p descriptor.
bool PeerUid(int descriptor, uid_t& uid)
{
#if defined(__APPLE__) || defined(__FreeBSD__)
	gid_t gid = 0;
	return getpeereid(descriptor, &uid, &gid) == 0;
#else
	struct ucred credentials{};
	socklen_t size = sizeof(credentials);
	if (getsockopt(descriptor, SOL_SOCKET, SO_PEERCRED, &credentials, &size) != 0){
		return false;
	}
	uid = credentials.uid;
	return true;
#endif
}

int Connect(const std::string& path, std::string& error)
{
	sockaddr_un address{};
	if (path.size() >= sizeof(address.sun_path)){
		error = "the path of the socket is too long";
		return -1;
	}
	address.sun_family = AF_UNIX;
	std::memcpy(address.sun_path, path.c_str(), path.size() + 1);

	const int descriptor = socket(AF_UNIX, SOCK_STREAM, 0);
	if (descriptor < 0){
		error = "socket: " + ErrnoText();
		return -1;
	}
	fcntl(descriptor, F_SETFD, FD_CLOEXEC);
#if defined(SO_NOSIGPIPE)
	const int on = 1;
	setsockopt(descriptor, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif

	if (connect(descriptor, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0){
		error = "connect to " + path + ": " + ErrnoText();
		close(descriptor);
		return -1;
	}

	uid_t peer = 1;
	if (!PeerUid(descriptor, peer) || peer != 0){
		error = "the process on the other end of " + path + " is not of root";
		close(descriptor);
		return -1;
	}
	return descriptor;
}

bool WriteLine(int descriptor, const std::string& line)
{
	const std::string data = line + '\n';
	size_t written = 0;
	while (written < data.size()){
		const ssize_t count = write(descriptor, data.data() + written, data.size() - written);
		if (count < 0 && errno == EINTR){
			continue;
		}
		if (count <= 0){
			return false;
		}
		written += size_t(count);
	}
	return true;
}

/**
	One line, read byte by byte: what follows the start message belongs to the session and stays
	in the socket for the channel of the session.
*/
bool ReadLine(int descriptor, std::string& line)
{
	line.clear();
	for (;;){
		char character = 0;
		const ssize_t count = read(descriptor, &character, 1);
		if (count < 0 && errno == EINTR){
			continue;
		}
		if (count <= 0){
			return false;
		}
		if (character == '\n'){
			return true;
		}
		if (line.size() >= MaxLineSize){
			return false;
		}
		line.push_back(character);
	}
}

enum class Outcome
{
	Started,
	Closed,    ///< The agent went away or refused: wait and connect again.
	Malformed  ///< Not the protocol of the agent.
};

Outcome Serve(int descriptor, const Arguments& arguments, std::vector<std::string>& sessionArguments)
{
	const nlohmann::json hello = {
		{"t", "hello"},
		{"version", 1},
		{"pid", static_cast<long long>(getpid())},
		{"uid", static_cast<long long>(getuid())},
		{"session", arguments.sessionType}};
	if (!WriteLine(descriptor, hello.dump())){
		return Outcome::Closed;
	}

	std::string line;
	while (ReadLine(descriptor, line)){
		if (line.empty()){
			continue;
		}
		const nlohmann::json message = nlohmann::json::parse(line, nullptr, false);
		if (!message.is_object()){
			Report("the agent sent no JSON object");
			return Outcome::Malformed;
		}
		if (message.value("t", "") != "start"){
			continue; // e.g. a keep-alive of a later agent
		}

		const auto found = message.find("args");
		if (found == message.end() || !found->is_array()){
			Report("the start message of the agent has no arguments");
			return Outcome::Malformed;
		}
		sessionArguments.clear();
		for (const nlohmann::json& item : *found){
			if (!item.is_string()){
				Report("an argument of the start message is not a string");
				return Outcome::Malformed;
			}
			sessionArguments.push_back(item.get<std::string>());
		}
		return Outcome::Started;
	}
	return Outcome::Closed;
}

} // namespace

bool ParseArguments(const std::vector<std::string>& commandLine, Arguments& arguments, std::string& error)
{
	if (commandLine.empty() || commandLine[0] != "--agent-socket"){
		return false;
	}

	Arguments parsed;
	for (size_t i = 0; i < commandLine.size(); ++i){
		const std::string& name = commandLine[i];
		if (i + 1 >= commandLine.size()){
			error = "no value of " + name;
			return true;
		}
		const std::string& value = commandLine[++i];
		if (name == "--agent-socket"){
			parsed.socketPath = value;
		}
		else if (name == "--session-type" && (value == "aqua" || value == "loginwindow")){
			parsed.sessionType = value;
		}
		else{
			error = "unknown argument of a launch agent: " + name + " " + value;
			return true;
		}
	}
	if (parsed.socketPath.empty() || parsed.socketPath[0] != '/'){
		error = "the socket of the agent needs an absolute path";
		return true;
	}

	arguments = parsed;
	return true;
}

bool WaitForSession(const Arguments& arguments, std::vector<std::string>& sessionArguments)
{
	std::string lastError;
	for (;;){
		std::string error;
		int descriptor = -1;
		if (IsSocketOfRoot(arguments.socketPath, error)){
			descriptor = Connect(arguments.socketPath, error);
		}
		if (descriptor < 0){
			// The agent is not running (yet): once per change of the reason, not every second.
			if (error != lastError){
				Report("waiting for the agent: " + error);
				lastError = error;
			}
			std::this_thread::sleep_for(std::chrono::seconds(1));
			continue;
		}
		lastError.clear();

		const Outcome outcome = Serve(descriptor, arguments, sessionArguments);
		if (outcome == Outcome::Started){
			// The socket becomes the channel of the session (StdioChannel).
			if (dup2(descriptor, STDIN_FILENO) < 0 || dup2(descriptor, STDOUT_FILENO) < 0){
				Report("dup2: " + ErrnoText());
				close(descriptor);
				return false;
			}
			if (descriptor > STDERR_FILENO){
				close(descriptor);
			}
			return true;
		}

		close(descriptor);
		if (outcome == Outcome::Malformed){
			return false;
		}
		// Closed by the agent: it may have refused this process, do not knock every second.
		Report("the agent closed the connection, connecting again");
		std::this_thread::sleep_for(std::chrono::seconds(5));
	}
}

} // namespace desktophost::launchagent
