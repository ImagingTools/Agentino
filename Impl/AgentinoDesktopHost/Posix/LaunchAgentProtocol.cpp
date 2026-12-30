#include "LaunchAgentProtocol.h"

#include <nlohmann/json.hpp>

namespace desktophost::launchagent
{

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

std::string HelloLine(const Arguments& arguments, long long pid, long long uid)
{
	const nlohmann::json hello = {
		{"t", "hello"},
		{"version", 1},
		{"pid", pid},
		{"uid", uid},
		{"session", arguments.sessionType}};
	return hello.dump();
}

AgentLine ParseAgentLine(const std::string& line, std::vector<std::string>& sessionArguments, std::string& error)
{
	if (line.empty()){
		return AgentLine::Other;
	}
	const nlohmann::json message = nlohmann::json::parse(line, nullptr, false);
	if (!message.is_object()){
		error = "the agent sent no JSON object";
		return AgentLine::Malformed;
	}
	const auto type = message.find("t");
	if (type == message.end() || !type->is_string() || type->get<std::string>() != "start"){
		return AgentLine::Other;
	}

	const auto found = message.find("args");
	if (found == message.end() || !found->is_array()){
		error = "the start message of the agent has no arguments";
		return AgentLine::Malformed;
	}
	std::vector<std::string> parsed;
	for (const nlohmann::json& item : *found){
		if (!item.is_string()){
			error = "an argument of the start message is not a string";
			return AgentLine::Malformed;
		}
		parsed.push_back(item.get<std::string>());
	}
	sessionArguments = std::move(parsed);
	return AgentLine::Start;
}

} // namespace desktophost::launchagent
