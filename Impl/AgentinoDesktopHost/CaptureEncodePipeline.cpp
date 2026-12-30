#include "CaptureEncodePipeline.h"

#include "Clock.h"
#include "InputDesktop.h"
#include "Log.h"

#include <objbase.h>

#include <algorithm>
#include <chrono>

namespace desktophost
{

CaptureEncodePipeline::CaptureEncodePipeline(const Options& options, Listener& listener)
	:m_options(options),
	m_listener(listener),
	m_targetBitrate(options.startBitrate),
	m_monitor(options.monitor)
{
}

CaptureEncodePipeline::~CaptureEncodePipeline()
{
	Stop();
}

void CaptureEncodePipeline::Start()
{
	if (m_running.exchange(true)){
		return;
	}
	m_thread = std::thread([this]() { Run(); });
}

void CaptureEncodePipeline::Stop()
{
	if (!m_running.exchange(false)){
		return;
	}
	if (m_thread.joinable()){
		m_thread.join();
	}
}

void CaptureEncodePipeline::RequestKeyFrame()
{
	m_keyFrameRequested = true;
}

void CaptureEncodePipeline::SetTargetBitrate(uint32_t bitrate)
{
	m_targetBitrate = bitrate;
}

void CaptureEncodePipeline::SetMonitor(int monitorIndex)
{
	m_monitor = monitorIndex;
	m_monitorChanged = true;
}

int CaptureEncodePipeline::ResolveMonitor(int requested, const std::vector<OutputDescription>& outputs)
{
	if (requested >= 0 && requested < static_cast<int>(outputs.size())){
		return requested;
	}
	for (size_t index = 0; index < outputs.size(); ++index){
		if (outputs[index].primary){
			return static_cast<int>(index);
		}
	}
	return 0;
}

bool CaptureEncodePipeline::Initialize()
{
	// Duplication of the logon, lock or UAC screen needs this thread on that desktop. Access is
	// lost on every desktop switch, so each new start follows the input desktop again.
	inputdesktop::AttachThread();

	// Outputs come and go (a monitor unplugged, a remote session without the second screen):
	// whatever was asked for, capture something that exists.
	const std::vector<OutputDescription> outputs = DesktopCapture::EnumerateOutputs();
	const int requested = m_monitor;
	const int monitor = ResolveMonitor(requested, outputs);
	if (requested >= 0 && monitor != requested && m_lastInitError.empty()){
		Log("Monitor {} not found ({} outputs), capturing monitor {}", requested, outputs.size(), monitor);
	}

	std::string error;
	if (!m_capture.Open(monitor, error)){
		if (error != m_lastInitError){
			Log("Capture unavailable: {} (retrying)", error);
			m_lastInitError = error;
		}
		return false;
	}

	int width = m_capture.Width();
	int height = m_capture.Height();
	if (m_options.maxWidth > 0 && width > m_options.maxWidth){
		height = static_cast<int>(static_cast<int64_t>(height) * m_options.maxWidth / width);
		width = m_options.maxWidth;
	}
	width &= ~1;
	height &= ~1;

	if (!m_converter.Init(m_capture.Device(), m_capture.Context(), m_capture.Width(), m_capture.Height(), width, height, error)){
		Log("Converter: {}", error);
		m_capture.Close();
		return false;
	}

	const uint32_t bitrate = m_targetBitrate;
	if (!m_encoder.Init(
				m_capture.Device(),
				m_capture.Context(),
				m_capture.AdapterLuid(),
				width,
				height,
				m_options.fps,
				bitrate,
				m_options.slices,
				m_options.forceSoftwareEncoder,
				[this](EncodedFrame&& frame) { OnEncoded(std::move(frame)); },
				error)){
		Log("Encoder: {}", error);
		m_converter.Reset();
		m_capture.Close();
		return false;
	}
	m_appliedBitrate = bitrate;
	m_lastInitError.clear();

	VideoFormat format;
	format.width = width;
	format.height = height;
	format.captureWidth = m_capture.Width();
	format.captureHeight = m_capture.Height();
	format.desktopRect = m_capture.DesktopRect();
	format.encoder = m_encoder.Name();
	format.hardware = m_encoder.IsHardware();
	format.monitor = monitor;
	format.monitors = outputs;
	m_listener.OnVideoFormat(format);

	m_keyFrameRequested = true;
	return true;
}

void CaptureEncodePipeline::Teardown()
{
	m_encoder.Shutdown();
	m_converter.Reset();
	m_capture.Close();
	m_initialized = false;
}

void CaptureEncodePipeline::Run()
{
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

	const double frameIntervalMs = 1000.0 / m_options.fps;
	double nextEncodeMs = 0;
	double statsStartMs = clock::QpcToMs(clock::QpcNow());
	bool dirty = false;
	bool pendingKeyFrame = true;
	int64_t latestCaptureQpc = 0;

	while (m_running){
		if (m_monitorChanged.exchange(false) && m_initialized){
			Log("Switching to monitor {}", static_cast<int>(m_monitor));
			Teardown();
		}
		if (!m_initialized){
			m_initialized = Initialize();
			if (!m_initialized){
				std::this_thread::sleep_for(std::chrono::milliseconds(500));
				continue;
			}
			dirty = false;
			pendingKeyFrame = true;
		}

		double nowMs = clock::QpcToMs(clock::QpcNow());
		const unsigned timeoutMs = dirty ? static_cast<unsigned>(std::clamp(nextEncodeMs - nowMs, 0.0, frameIntervalMs)) : 100;

		CursorUpdate cursor;
		int64_t presentQpc = 0;
		const DesktopCapture::Result result = m_capture.Acquire(timeoutMs, presentQpc, cursor);

		if (cursor.positionChanged || cursor.shapeChanged){
			m_listener.OnCursor(cursor);
		}

		if (result == DesktopCapture::Result::AccessLost || result == DesktopCapture::Result::Error){
			Log("Desktop duplication lost (mode change or desktop switch), restarting the pipeline");
			Teardown();
			continue;
		}
		if (result == DesktopCapture::Result::NewFrame){
			dirty = true;
			latestCaptureQpc = presentQpc != 0 ? presentQpc : clock::QpcNow();
			++m_capturedFrames;
		}

		if (m_keyFrameRequested.exchange(false)){
			pendingKeyFrame = true;
			if (!dirty && m_capture.HasFrame()){
				// Static screen: encode the last image again as a key frame.
				dirty = true;
				latestCaptureQpc = clock::QpcNow();
			}
		}

		const uint32_t targetBitrate = m_targetBitrate;
		if (targetBitrate != m_appliedBitrate){
			m_encoder.SetBitrate(targetBitrate);
			m_appliedBitrate = targetBitrate;
		}

		nowMs = clock::QpcToMs(clock::QpcNow());
		if (dirty && nowMs >= nextEncodeMs){
			ID3D11Texture2D* nv12 = m_converter.Convert(m_capture.LatestFrame());
			if (nv12 != nullptr && m_encoder.Encode(nv12, latestCaptureQpc, pendingKeyFrame)){
				pendingKeyFrame = false;
			}
			dirty = false;
			// Keep the cadence, but don't burst after an idle period.
			nextEncodeMs = (nowMs - nextEncodeMs > frameIntervalMs) ? nowMs + frameIntervalMs : nextEncodeMs + frameIntervalMs;
		}

		if (nowMs - statsStartMs >= 1000.0){
			PublishStats(nowMs - statsStartMs);
			statsStartMs = nowMs;
		}
	}

	Teardown();
	CoUninitialize();
}

void CaptureEncodePipeline::OnEncoded(EncodedFrame&& frame)
{
	++m_encodedFrames;
	m_encodedBytes += static_cast<int64_t>(frame.data.size());
	if (frame.keyFrame){
		++m_keyFrames;
	}
	const auto encodeUs = static_cast<int64_t>(frame.encodeMs * 1000.0);
	m_encodeUsSum += encodeUs;
	int64_t previousMax = m_encodeUsMax;
	while (encodeUs > previousMax && !m_encodeUsMax.compare_exchange_weak(previousMax, encodeUs)){
	}

	m_listener.OnEncodedFrame(std::move(frame));
}

void CaptureEncodePipeline::PublishStats(double elapsedMs)
{
	const int encodedFrames = m_encodedFrames.exchange(0);
	const int64_t encodedBytes = m_encodedBytes.exchange(0);
	const int64_t encodeUsSum = m_encodeUsSum.exchange(0);

	PipelineStats stats;
	stats.captureFps = m_capturedFrames * 1000.0 / elapsedMs;
	stats.encodedFps = encodedFrames * 1000.0 / elapsedMs;
	stats.kbps = static_cast<double>(encodedBytes) * 8.0 / elapsedMs;
	stats.encodeMsAvg = encodedFrames > 0 ? static_cast<double>(encodeUsSum) / encodedFrames / 1000.0 : 0.0;
	stats.encodeMsMax = static_cast<double>(m_encodeUsMax.exchange(0)) / 1000.0;
	stats.keyFrames = m_keyFrames.exchange(0);
	stats.targetBitrate = m_appliedBitrate;
	m_capturedFrames = 0;

	m_listener.OnPipelineStats(stats);
}

} // namespace desktophost
