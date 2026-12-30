#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace desktophost
{

struct Options;

/// Rectangle in pixels; right and bottom are exclusive.
struct Rect
{
	int left = 0;
	int top = 0;
	int right = 0;
	int bottom = 0;

	int Width() const { return right - left; }
	int Height() const { return bottom - top; }
};

struct CursorUpdate
{
	bool positionChanged = false;
	bool visible = false;
	int x = 0; ///< Relative to the captured output, physical pixels.
	int y = 0;

	bool shapeChanged = false;
	int width = 0;
	int height = 0;
	int hotX = 0;
	int hotY = 0;
	std::vector<uint8_t> rgba;
};

/// A monitor of the computer.
struct OutputDescription
{
	std::string adapterName; ///< UTF-8
	std::string deviceName;  ///< UTF-8, shown to the viewer.
	Rect desktopRect;        ///< In the coordinates of the virtual desktop.
	bool primary = false;    ///< The output at the origin of the virtual desktop.
};

/// Image of the screen in memory: 32-bit pixels B, G, R, X; \ref stride bytes per row.
struct CpuFrame
{
	const uint8_t* data = nullptr;
	int width = 0;
	int height = 0;
	int stride = 0;
};

struct EncodedFrame
{
	std::vector<std::byte> data; ///< H.264 Annex-B access unit.
	bool keyFrame = false;
	int64_t captureTicks = 0;
	double encodeMs = 0;         ///< Submitted -> encoded output.
};

/**
	Capture of one monitor. Used from one thread (the capture thread of the pipeline) only.
*/
class IScreenCapture
{
public:
	enum class Result
	{
		NewFrame,   ///< A new image is there.
		NoNewFrame, ///< Only the cursor changed, or timeout.
		AccessLost, ///< Mode change, desktop switch (UAC, lock): Open() again.
		Error
	};

	virtual ~IScreenCapture() = default;

	/// Name for the log, e.g. "DXGI Desktop Duplication".
	virtual std::string Name() const = 0;
	/// Monitors this capture can open, in the order of their indexes.
	virtual std::vector<OutputDescription> EnumerateOutputs() = 0;
	enum class OpenResult
	{
		Opened,
		Failed,     ///< For now, e.g. another desktop is shown: try again later.
		Unsupported ///< Never on this computer or session: try another capture.
	};

	virtual OpenResult Open(int monitorIndex, std::string& error) = 0;
	virtual void Close() = 0;
	/**
		Waits up to \p timeoutMs for a new image.
		\param presentTicks Ticks of the clock (see clock::TicksNow) when the image was shown, 0 if unknown.
	*/
	virtual Result Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor) = 0;
	/// True once an image was captured since Open().
	virtual bool HasFrame() const = 0;
	virtual int Width() const = 0;
	virtual int Height() const = 0;
	/// The captured output in the coordinates of the virtual desktop.
	virtual Rect DesktopRect() const = 0;
	/// The latest image in memory, copied from the graphics card if needed; empty on failure.
	virtual CpuFrame LatestCpuFrame() = 0;
};

/**
	H.264 encoder fed by a screen capture. An encoder takes the image in the form it can
	use: one of the platform (a texture of the graphics card) or the one in memory.
*/
class IVideoEncoder
{
public:
	/// Called from the thread of Encode() or a thread of the encoder.
	using FrameHandler = std::function<void(EncodedFrame&&)>;

	struct Config
	{
		int width = 0;   ///< Encoded size, even.
		int height = 0;
		int fps = 30;
		uint32_t bitrate = 0;
		int slices = -1; ///< -1: the default of the encoder for low latency, 0: the encoder's own default.
	};

	virtual ~IVideoEncoder() = default;

	/// False when this encoder cannot take the images of \p capture or cannot start.
	virtual bool Init(IScreenCapture& capture, const Config& config, FrameHandler handler, std::string& error) = 0;
	virtual void Shutdown() = 0;
	/// Encodes the latest image of \p capture; false if it was not accepted.
	virtual bool Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame) = 0;
	/// Applied before the next frame.
	virtual void SetBitrate(uint32_t bitrate) = 0;
	virtual std::string Name() const = 0;
	virtual bool IsHardware() const = 0;
};

/**
	Injection of the viewer's input. Called from the threads of the data channels, one call at a time.
*/
class IInputBackend
{
public:
	virtual ~IInputBackend() = default;

	/// Absolute pointer position in the coordinates of the virtual desktop.
	virtual void MoveTo(double x, double y) = 0;
	/// 0 left, 1 middle, 2 right, 3 back, 4 forward.
	virtual void Button(int button, bool down) = 0;
	/// Steps of 120 per notch; positive \p deltaY away from the user, positive \p deltaX to the right.
	virtual void Wheel(int deltaX, int deltaY) = 0;
	/// Key by its USB HID usage (page 7, keyboard): the physical key, not a character.
	virtual void Key(uint16_t usage, bool down) = 0;
};

/// Largest clipboard text in UTF-8 that goes either way: one message of a data channel.
constexpr size_t MaxClipboardTextBytes = 128 * 1024;

/**
	Text of the clipboard of the session, both ways. Only text up to \ref MaxClipboardTextBytes;
	a text put on the clipboard for the viewer does not come back to it as a change.
*/
class IClipboard
{
public:
	/// Text copied on this computer, UTF-8; called on a thread of the clipboard.
	using TextHandler = std::function<void(const std::string& text)>;

	virtual ~IClipboard() = default;

	/// Starts listening to the clipboard.
	virtual void Start() = 0;
	virtual void Stop() = 0;
	/// Puts the text (UTF-8) on the clipboard; from any thread.
	virtual void SetText(const std::string& text) = 0;
};

/**
	Event loop of the main thread: the windows of the helper live there, and the other threads
	hand their events over with Post().
*/
class IMainLoop
{
public:
	virtual ~IMainLoop() = default;

	/// From any thread; the task runs on the main thread, it is dropped once the loop has ended.
	virtual void Post(std::function<void()> task) = 0;
	/// One timer: \p tick runs on the main thread every \p intervalMs.
	virtual void StartTimer(unsigned intervalMs, std::function<void()> tick) = 0;
	virtual void StopTimer() = 0;
	/// Runs until Quit().
	virtual void Run() = 0;
	virtual void Quit() = 0;
};

/**
	What the user at the computer sees: the question whether the operator may connect, and the
	banner of a running session with a button to end it. Used from the main thread.
*/
class IConsentUi
{
public:
	enum class Answer
	{
		Allowed,
		Denied,
		TimedOut
	};

	virtual ~IConsentUi() = default;

	/**
		Asks the user; no answer in \p timeoutSec means "denied".
		\param handler Called once on the main loop, outside of any window procedure.
		\return False if the question cannot be shown.
	*/
	virtual bool AskConfirmation(const std::string& operatorName, bool viewOnly, int timeoutSec, std::function<void(Answer)> handler) = 0;
	virtual void CloseConfirmation() = 0;
	/**
		Shows the banner of the session.
		\param disconnect Called on the main loop when the user ends the session.
	*/
	virtual bool ShowBanner(const std::string& operatorName, std::function<void()> disconnect) = 0;
	virtual void SetBannerConnected(bool connected) = 0;
	virtual void CloseBanner() = 0;
};

/**
	Platform layer of the helper: one implementation per operating system (Windows/, Posix/).
	The rest of the helper is the same everywhere.
*/
namespace platform
{

/// Process-wide set-up before anything else (DPI awareness, timer resolution, COM, Media Foundation).
void InitProcess();
void ShutdownProcess();
/// Set-up of the capture thread (COM, priority).
void InitWorkerThread();
void ExitWorkerThread();

/// Arguments of the command line without the program name, UTF-8.
std::vector<std::string> CommandLineArguments(int argc, char** argv);
/// The helper was started by hand, not by the agent: tells the user so.
void ReportStartedWithoutAgent();

/// \param endSession Called on the main thread when the user logs off; the process may be ended soon after.
std::unique_ptr<IMainLoop> CreateMainLoop(std::function<void()> endSession);
std::unique_ptr<IConsentUi> CreateConsentUi(IMainLoop& loop);
/// Captures in the order to try them: the first one that opens is used.
std::vector<std::unique_ptr<IScreenCapture>> CreateScreenCaptures(const Options& options);
/// Encoders in the order to try them with the capture in use.
std::vector<std::unique_ptr<IVideoEncoder>> CreateVideoEncoders(const Options& options);
std::unique_ptr<IInputBackend> CreateInputBackend();
std::unique_ptr<IClipboard> CreateClipboard(IClipboard::TextHandler handler, bool dryRun);

/// User logged on to the session of the helper, empty when nobody is (logon screen).
std::string SessionUserName();
/**
	False while the screen is locked or another screen than the user's desktop is shown
	(logon, secure prompt): nobody can answer a question there.
	\param screenName Name of the shown screen for the log.
*/
bool IsUserScreen(std::string& screenName);
/// Where and as whom the helper runs, for the log.
std::string DescribeProcess();
/**
	Permissions of the system the session needs (macOS: Screen Recording, Accessibility for input).
	What is missing is asked for where the system can ask the user (the dialog or the page of the
	settings), the session does not wait for it.
	\param input The session injects input.
	\param missing Names of the missing permissions for the log.
*/
bool CheckPermissions(bool input, std::string& missing);

} // namespace platform

} // namespace desktophost
