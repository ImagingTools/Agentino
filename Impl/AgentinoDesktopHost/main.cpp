// AgentinoDesktopHost: remote desktop helper. The agent service starts it in the console session
// with pipes as the standard handles; see StdioChannel for the protocol. A service starts it with
// the SYSTEM token, so that capture and input follow the logon, lock and UAC screens too (see
// InputDesktop); an agent started by hand starts it as the user.
//
// Lifetime: confirmation (unless --no-confirmation; refused when nobody is logged on or the
// screen is locked) -> capture and the session banner ->
// exit on "close" from the agent, end of input, the banner's "Disconnect", refusal, or after
// --idle-timeout seconds without a connected viewer.

#include "CaptureEncodePipeline.h"
#include "Clock.h"
#include "ConfirmWindow.h"
#include "InputDesktop.h"
#include "InputInjector.h"
#include "Log.h"
#include "Options.h"
#include "SessionBanner.h"
#include "SessionHub.h"
#include "StdioChannel.h"

#include <windows.h>
#include <shellapi.h>
#include <timeapi.h>
#include <mfapi.h>
#include <objbase.h>

#include <rtc/rtc.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace desktophost;

namespace
{

constexpr wchar_t ControllerClassName[] = L"AgentinoDesktopHostController";

constexpr UINT WM_APP_CHANNEL_MESSAGE = WM_APP + 1; // lParam: nlohmann::json*, owned by the receiver
constexpr UINT WM_APP_CHANNEL_CLOSED = WM_APP + 2;
constexpr UINT WM_APP_CONNECTION = WM_APP + 3;      // wParam: connected
constexpr UINT WM_APP_CONFIRMED = WM_APP + 4;       // wParam: ConfirmWindow::Result
constexpr UINT WM_APP_DISCONNECT = WM_APP + 5;
constexpr UINT_PTR HousekeepingTimer = 1;

enum ExitCode
{
	ExitOk = 0,
	ExitBadArguments = 2,
	ExitNoChannel = 3,
	ExitNoDesktop = 4
};

class Application
{
public:
	Application(const Options& options, StdioChannel& channel)
		:m_options(options),
		m_channel(channel),
		m_input(options.dryInput),
		m_hub(options, m_input),
		m_pipeline(options, m_hub)
	{
		m_hub.AttachPipeline(&m_pipeline);
	}

	int Run()
	{
		if (!CreateController()){
			SendState("closed", "no-desktop");
			return ExitNoDesktop;
		}

		const HWND controller = m_controller;
		m_hub.SetSignalSender([this](const nlohmann::json& message) {
			m_channel.Write({{"t", "signal"}, {"data", message}});
		});
		m_hub.SetConnectionListener([controller](bool connected) {
			PostMessageW(controller, WM_APP_CONNECTION, connected ? 1 : 0, 0);
		});
		m_channel.StartReading([controller](nlohmann::json* message) {
			if (message == nullptr){
				PostMessageW(controller, WM_APP_CHANNEL_CLOSED, 0, 0);
			}
			else if (!PostMessageW(controller, WM_APP_CHANNEL_MESSAGE, 0, reinterpret_cast<LPARAM>(message))){
				delete message;
			}
		});

		// Only a user at the computer can allow a session: nobody logged on, or the lock screen
		// (also a secure UAC prompt) where the window would not be seen, refuse at once.
		if (m_options.requireConfirmation && inputdesktop::SessionUserName().empty()){
			Log("Nobody is logged on to the session: no one can confirm");
			Finish("rejected", "no-user");
		}
		else if (m_options.requireConfirmation && !inputdesktop::IsUserDesktop()){
			Log("The input desktop is '{}': no one can confirm", Narrow(inputdesktop::Name()));
			Finish("rejected", "locked");
		}
		else if (m_options.requireConfirmation){
			SendState("waiting-confirmation");
			m_confirm = std::make_unique<ConfirmWindow>(Widen(m_options.operatorName), m_options.viewOnly, m_options.confirmTimeoutSec,
						[controller](ConfirmWindow::Result result) {
							// Handled outside of the window procedure: the handler destroys the window.
							PostMessageW(controller, WM_APP_CONFIRMED, static_cast<WPARAM>(result), 0);
						});
			if (!m_confirm->Show()){
				Log("Cannot show the confirmation window: {}", GetLastError());
				Finish("rejected", "no-desktop");
			}
			else{
				Log("Waiting for the user's confirmation ({} s)", m_options.confirmTimeoutSec);
			}
		}
		else{
			Accept();
		}

		SetTimer(m_controller, HousekeepingTimer, 1000, nullptr);

		MSG message;
		while (GetMessageW(&message, nullptr, 0, 0) > 0){
			if (m_confirm && m_confirm->Handle() != nullptr && IsDialogMessageW(m_confirm->Handle(), &message)){
				continue;
			}
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}

		Shutdown();
		return m_exitCode;
	}

private:
	bool CreateController()
	{
		const HINSTANCE instance = GetModuleHandleW(nullptr);
		WNDCLASSEXW windowClass = {sizeof(windowClass)};
		windowClass.lpfnWndProc = ControllerProc;
		windowClass.hInstance = instance;
		windowClass.lpszClassName = ControllerClassName;
		if (RegisterClassExW(&windowClass) == 0){
			return false;
		}
		// A hidden top-level window rather than a message-only one: only top-level windows
		// get WM_QUERYENDSESSION / WM_ENDSESSION on log off.
		m_controller = CreateWindowExW(WS_EX_TOOLWINDOW, ControllerClassName, L"AgentinoDesktopHost", WS_POPUP,
					0, 0, 0, 0, nullptr, nullptr, instance, this);
		return m_controller != nullptr;
	}

	static LRESULT CALLBACK ControllerProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if (message == WM_NCCREATE){
			SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
		}
		auto* self = reinterpret_cast<Application*>(GetWindowLongPtrW(window, GWLP_USERDATA));
		if (self != nullptr){
			LRESULT result = 0;
			if (self->HandleControllerMessage(message, wParam, lParam, result)){
				return result;
			}
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}

	bool HandleControllerMessage(UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
	{
		switch (message){
		case WM_APP_CHANNEL_MESSAGE:{
			const std::unique_ptr<nlohmann::json> channelMessage(reinterpret_cast<nlohmann::json*>(lParam));
			OnChannelMessage(*channelMessage);
			return true;
		}
		case WM_APP_CHANNEL_CLOSED:
			Log("Agent closed the channel");
			Finish("closed", "agent-gone");
			return true;
		case WM_APP_CONNECTION:
			OnConnectionChanged(wParam != 0);
			return true;
		case WM_APP_CONFIRMED:
			OnConfirmed(static_cast<ConfirmWindow::Result>(wParam));
			return true;
		case WM_APP_DISCONNECT:
			Log("Session ended by the user");
			Finish("closed", "user");
			return true;
		case WM_TIMER:
			if (wParam == HousekeepingTimer){
				OnHousekeeping();
				return true;
			}
			return false;
		case WM_QUERYENDSESSION:
			result = TRUE;
			return true;
		case WM_ENDSESSION:
			if (wParam != 0){
				Finish("closed", "logoff");
				Shutdown(); // the process may be terminated once this message returns
			}
			return true;
		}
		return false;
	}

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

	void OnConfirmed(ConfirmWindow::Result result)
	{
		m_confirm.reset();
		if (m_state != State::Confirming){
			return;
		}
		switch (result){
		case ConfirmWindow::Result::Allowed:
			Log("Allowed by the user");
			Accept();
			break;
		case ConfirmWindow::Result::Denied:
			Log("Denied by the user");
			Finish("rejected", "user");
			break;
		case ConfirmWindow::Result::TimedOut:
			Log("No answer from the user in {} s", m_options.confirmTimeoutSec);
			Finish("rejected", "timeout");
			break;
		}
	}

	void Accept()
	{
		m_state = State::Accepted;
		m_idleSinceQpc = clock::QpcNow();
		SendState("accepted");

		m_pipeline.Start();

		const HWND controller = m_controller;
		m_banner = std::make_unique<SessionBanner>(Widen(m_options.operatorName), [controller] {
			PostMessageW(controller, WM_APP_DISCONNECT, 0, 0);
		});
		if (!m_banner->Show()){
			Log("Cannot show the session banner: {}", GetLastError());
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
			m_idleSinceQpc = clock::QpcNow();
		}
		if (m_banner){
			m_banner->SetConnected(connected);
		}
		SendState(connected ? "connected" : "disconnected");
	}

	void OnHousekeeping()
	{
		m_hub.CollectClosedSessions();
		if (m_state == State::Accepted && !m_connected && m_options.idleTimeoutSec > 0){
			const double idleMs = clock::QpcToMs(clock::QpcNow() - m_idleSinceQpc);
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

	/// Reports the final state once and leaves the message loop.
	void Finish(const char* state, const std::string& reason)
	{
		if (m_state == State::Finished){
			return;
		}
		m_state = State::Finished;
		SendState(state, reason);
		PostQuitMessage(0);
	}

	void Shutdown()
	{
		if (m_shutDown){
			return;
		}
		m_shutDown = true;
		if (m_controller != nullptr){
			KillTimer(m_controller, HousekeepingTimer);
		}
		m_confirm.reset();
		m_banner.reset();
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
	InputInjector m_input;
	SessionHub m_hub;
	CaptureEncodePipeline m_pipeline;

	HWND m_controller = nullptr;
	std::unique_ptr<ConfirmWindow> m_confirm;
	std::unique_ptr<SessionBanner> m_banner;
	std::optional<nlohmann::json> m_pendingHello;

	State m_state = State::Confirming;
	bool m_connected = false;
	bool m_shutDown = false;
	int64_t m_idleSinceQpc = 0;
	int m_exitCode = ExitOk;
};

std::vector<std::string> CommandLineArguments()
{
	std::vector<std::string> result;
	int count = 0;
	wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	if (arguments == nullptr){
		return result;
	}
	for (int i = 1; i < count; ++i){ // without the program name
		result.push_back(Narrow(arguments[i]));
	}
	LocalFree(arguments);
	return result;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	// Physical pixels everywhere: DXGI output size, cursor position and SendInput mapping.
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	StdioChannel channel;
	if (!channel.IsAvailable()){
		MessageBoxW(nullptr,
					L"AgentinoDesktopHost is started by the Agentino agent and cannot be run on its own.",
					L"AgentinoDesktopHost",
					MB_ICONINFORMATION | MB_OK);
		return ExitNoChannel;
	}
	LogSink() = [&channel](const std::string& text) {
		channel.Write({{"t", "log"}, {"text", text}});
	};

	Options options;
	std::string error;
	if (!options.Parse(CommandLineArguments(), error)){
		Log("{}", error);
		channel.Write({{"t", "state"}, {"state", "closed"}, {"reason", "bad-arguments"}});
		LogSink() = nullptr;
		return ExitBadArguments;
	}

	clock::Init();
	// FramePacer works in 1 ms steps; the default 15.6 ms timer resolution delays packets.
	timeBeginPeriod(1);
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	MFStartup(MF_VERSION, MFSTARTUP_FULL);
	// libdatachannel would log to the console, which is the signaling channel here.
	rtc::InitLogger(rtc::LogLevel::Warning, [](rtc::LogLevel, std::string message) {
		Log("rtc: {}", message);
	});

	DWORD sessionId = 0;
	ProcessIdToSessionId(GetCurrentProcessId(), &sessionId);
	Log("Started in session {} as {}, user '{}', input desktop '{}', operator '{}', confirmation {}, view only {}",
				sessionId,
				inputdesktop::IsLocalSystem() ? "LocalSystem" : "the user",
				Narrow(inputdesktop::SessionUserName()),
				Narrow(inputdesktop::Name()),
				options.operatorName,
				options.requireConfirmation ? "on" : "off",
				options.viewOnly ? "yes" : "no");

	int exitCode = ExitOk;
	{
		Application application(options, channel);
		exitCode = application.Run();
	}

	rtc::InitLogger(rtc::LogLevel::None);
	MFShutdown();
	CoUninitialize();
	timeEndPeriod(1);

	channel.Stop();
	LogSink() = nullptr;
	return exitCode;
}
