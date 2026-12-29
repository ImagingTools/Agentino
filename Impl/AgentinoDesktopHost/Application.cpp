// AgentinoDesktopHost: remote desktop helper. The agent starts it in the user's session with pipes
// as the standard handles; see StdioChannel for the protocol. On Windows a service starts it with
// the SYSTEM token, so that capture and input follow the logon, lock and UAC screens too (see
// Windows/InputDesktop); an agent started by hand starts it as the user.
//
// This file is the same on every platform; the platform layer (Platform.h) brings the event loop,
// the windows, capture, encoders, input and the clipboard.

#include "Application.h"

#include "CaptureEncodePipeline.h"
#include "Clock.h"
#include "InputInjector.h"
#include "Log.h"
#include "Options.h"
#include "Platform.h"
#include "SessionHub.h"
#include "StdioChannel.h"

#include <rtc/rtc.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace desktophost
{

namespace
{

class Application
{
public:
	Application(const Options& options, StdioChannel& channel)
		:m_options(options),
		m_channel(channel),
		m_input(options.dryInput ? nullptr : platform::CreateInputBackend(), options.dryInput),
		m_hub(options, m_input),
		m_pipeline(options, m_hub)
	{
		m_hub.AttachPipeline(&m_pipeline);
	}

	int Run()
	{
		m_loop = platform::CreateMainLoop([this] {
			Finish("closed", "logoff");
			Shutdown(); // the process may be ended soon after
		});
		if (!m_loop){
			SendState("closed", "no-desktop");
			return ExitNoDesktop;
		}
		m_consent = platform::CreateConsentUi(*m_loop);

		IMainLoop* loop = m_loop.get();
		m_hub.SetSignalSender([this](const nlohmann::json& message) {
			m_channel.Write({{"t", "signal"}, {"data", message}});
		});
		m_hub.SetConnectionListener([this, loop](bool connected) {
			loop->Post([this, connected] { OnConnectionChanged(connected); });
		});
		m_channel.StartReading([this, loop](nlohmann::json* message) {
			if (message == nullptr){
				loop->Post([this] {
					Log("Agent closed the channel");
					Finish("closed", "agent-gone");
				});
				return;
			}
			std::shared_ptr<nlohmann::json> owned(message);
			loop->Post([this, owned] { OnChannelMessage(*owned); });
		});

		// Only a user at the computer can allow a session: nobody logged on, or the lock screen
		// (also a secure prompt) where the question would not be seen, refuse at once.
		std::string screenName;
		std::string missingPermissions;
		if (!platform::CheckPermissions(!m_options.viewOnly && !m_options.dryInput, missingPermissions)){
			Log("Permissions of the system missing: {}", missingPermissions);
			Finish("rejected", "macos-permission");
		}
		else if (m_options.requireConfirmation && platform::SessionUserName().empty()){
			Log("Nobody is logged on to the session: no one can confirm");
			Finish("rejected", "no-user");
		}
		else if (m_options.requireConfirmation && !platform::IsUserScreen(screenName)){
			Log("The screen shown is '{}': no one can confirm", screenName);
			Finish("rejected", "locked");
		}
		else if (m_options.requireConfirmation){
			SendState("waiting-confirmation");
			const bool shown = m_consent != nullptr && m_consent->AskConfirmation(m_options.operatorName, m_options.viewOnly, m_options.confirmTimeoutSec,
						[this](IConsentUi::Answer answer) { OnConfirmed(answer); });
			if (!shown){
				Log("Cannot show the confirmation window");
				Finish("rejected", "no-desktop");
			}
			else{
				Log("Waiting for the user's confirmation ({} s)", m_options.confirmTimeoutSec);
			}
		}
		else{
			Accept();
		}

		m_loop->StartTimer(1000, [this] { OnHousekeeping(); });
		m_loop->Run();

		Shutdown();
		// No more messages of the agent: they would go to the loop that ends here.
		m_channel.Stop();
		return m_exitCode;
	}

private:
	void OnChannelMessage(const nlohmann::json& message)
	{
		const std::string type = message.value("t", "");
		if (type == "signal" && message.contains("data")){
			const nlohmann::json& data = message["data"];
			if (data.is_object() && data.value("type", "") == "sas"){
				// Ctrl+Alt+Del cannot be injected; the agent (a service) calls SendSAS.
				if (m_state == State::Accepted && !m_options.viewOnly){
					Log("Ctrl+Alt+Del requested by the operator");
					m_channel.Write({{"t", "sas"}});
				}
				return;
			}
			if (m_state == State::Accepted){
				m_hub.OnViewerSignal(data);
			}
			else if (m_state == State::Confirming && data.is_object() && data.value("type", "") == "hello"){
				// The viewer may connect before the user answers; it is served once allowed.
				m_pendingHello = data;
			}
		}
		else if (type == "config" && message.contains("iceServers") && message["iceServers"].is_array()){
			// Servers of the peer connections, sent by the agent ahead of every signal
			std::vector<IceServer> servers;
			for (const nlohmann::json& item : message["iceServers"]){
				try {
					if (item.is_object()){
						servers.push_back(IceServer{item.value("url", ""), item.value("username", ""), item.value("credential", "")});
					}
				}
				catch (const std::exception& exception){
					Log("ICE server of the agent left out: {}", exception.what());
				}
			}
			m_hub.SetIceServers(servers);
		}
		else if (type == "close"){
			const std::string reason = message.value("reason", "agent");
			Log("Close requested by the agent: {}", reason);
			Finish("closed", reason);
		}
	}

	void OnConfirmed(IConsentUi::Answer answer)
	{
		if (m_consent){
			m_consent->CloseConfirmation();
		}
		if (m_state != State::Confirming){
			return;
		}
		switch (answer){
		case IConsentUi::Answer::Allowed:
			Log("Allowed by the user");
			Accept();
			break;
		case IConsentUi::Answer::Denied:
			Log("Denied by the user");
			Finish("rejected", "user");
			break;
		case IConsentUi::Answer::TimedOut:
			Log("No answer from the user in {} s", m_options.confirmTimeoutSec);
			Finish("rejected", "timeout");
			break;
		}
	}

	void Accept()
	{
		m_state = State::Accepted;
		m_idleSinceTicks = clock::TicksNow();
		SendState("accepted");

		m_pipeline.Start();

		const bool shown = m_consent != nullptr && m_consent->ShowBanner(m_options.operatorName, [this] {
			Log("Session ended by the user");
			Finish("closed", "user");
		});
		if (!shown){
			Log("Cannot show the session banner");
		}

		if (m_pendingHello){
			m_hub.OnViewerSignal(*m_pendingHello);
			m_pendingHello.reset();
		}
	}

	void OnConnectionChanged(bool connected)
	{
		if (m_state != State::Accepted || connected == m_connected){
			return;
		}
		m_connected = connected;
		if (!connected){
			m_idleSinceTicks = clock::TicksNow();
		}
		if (m_consent){
			m_consent->SetBannerConnected(connected);
		}
		SendState(connected ? "connected" : "disconnected");
	}

	void OnHousekeeping()
	{
		m_hub.CollectClosedSessions();
		if (m_state == State::Accepted && !m_connected && m_options.idleTimeoutSec > 0){
			const double idleMs = clock::TicksToMs(clock::TicksNow() - m_idleSinceTicks);
			if (idleMs > m_options.idleTimeoutSec * 1000.0){
				Log("No viewer for {} s", m_options.idleTimeoutSec);
				Finish("closed", "idle");
			}
		}
	}

	void SendState(const char* state, const std::string& reason = {})
	{
		nlohmann::json message = {{"t", "state"}, {"state", state}};
		if (!reason.empty()){
			message["reason"] = reason;
		}
		m_channel.Write(message);
	}

	/// Reports the final state once and leaves the event loop.
	void Finish(const char* state, const std::string& reason)
	{
		if (m_state == State::Finished){
			return;
		}
		m_state = State::Finished;
		SendState(state, reason);
		m_loop->Quit();
	}

	void Shutdown()
	{
		if (m_shutDown){
			return;
		}
		m_shutDown = true;
		if (m_loop){
			m_loop->StopTimer();
		}
		if (m_consent){
			m_consent->CloseConfirmation();
			m_consent->CloseBanner();
		}
		m_hub.Stop();
		m_pipeline.Stop();
		m_input.ReleaseAll();
		m_hub.CollectClosedSessions();
	}

	enum class State
	{
		Confirming,
		Accepted,
		Finished
	};

	const Options& m_options;
	StdioChannel& m_channel;
	// Before the session objects: their threads may still post to the loop while they stop.
	std::unique_ptr<IMainLoop> m_loop;
	std::unique_ptr<IConsentUi> m_consent;
	InputInjector m_input;
	SessionHub m_hub;
	CaptureEncodePipeline m_pipeline;

	std::optional<nlohmann::json> m_pendingHello;

	State m_state = State::Confirming;
	bool m_connected = false;
	bool m_shutDown = false;
	int64_t m_idleSinceTicks = 0;
	int m_exitCode = ExitOk;
};

} // namespace

int RunHelper(const std::vector<std::string>& arguments)
{
	StdioChannel channel;
	if (!channel.IsAvailable()){
		platform::ReportStartedWithoutAgent();
		return ExitNoChannel;
	}
	LogSink() = [&channel](const std::string& text) {
		channel.Write({{"t", "log"}, {"text", text}});
	};

	Options options;
	std::string error;
	if (!options.Parse(arguments, error)){
		Log("{}", error);
		channel.Write({{"t", "state"}, {"state", "closed"}, {"reason", "bad-arguments"}});
		LogSink() = nullptr;
		return ExitBadArguments;
	}

	clock::Init();
	platform::InitProcess();
	// libdatachannel would log to the console, which is the signaling channel here.
	rtc::InitLogger(rtc::LogLevel::Warning, [](rtc::LogLevel, std::string message) {
		Log("rtc: {}", message);
	});

	Log("Started {}, user '{}', operator '{}', confirmation {}, view only {}",
				platform::DescribeProcess(),
				platform::SessionUserName(),
				options.operatorName,
				options.requireConfirmation ? "on" : "off",
				options.viewOnly ? "yes" : "no");

	int exitCode = ExitOk;
	{
		Application application(options, channel);
		exitCode = application.Run();
	}

	rtc::InitLogger(rtc::LogLevel::None);
	platform::ShutdownProcess();

	channel.Stop();
	LogSink() = nullptr;
	return exitCode;
}

} // namespace desktophost
