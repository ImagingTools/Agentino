#include "CaptureEncodePipeline.h"

#include "Clock.h"
#include "Log.h"
#include "StaticRefinement.h"

#include <algorithm>
#include <chrono>

namespace desktophost
{

CaptureEncodePipeline::CaptureEncodePipeline(const Options& options, Listener& listener)
	:m_options(options),
	m_listener(listener),
	m_targetBitrate(options.startBitrate),
	m_monitor(options.monitor),
	m_captures(platform::CreateScreenCaptures(options)),
	m_encoders(platform::CreateVideoEncoders(options))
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

void CaptureEncodePipeline::LogInitError(const std::string& error)
{
	if (error != m_lastInitError){
		Log("{} (retrying)", error);
		m_lastInitError = error;
	}
}

IScreenCapture* CaptureEncodePipeline::OpenCapture(int& monitor, std::vector<OutputDescription>& outputs)
{
	if (m_captures.empty()){
		LogInitError("No screen capture on this platform");
		return nullptr;
	}

	std::string unsupported;
	for (const std::unique_ptr<IScreenCapture>& capture : m_captures){
		// Outputs come and go (a monitor unplugged, a remote session without the second screen):
		// whatever was asked for, capture something that exists.
		outputs = capture->EnumerateOutputs();
		const int requested = m_monitor;
		monitor = ResolveMonitor(requested, outputs);
		if (requested >= 0 && monitor != requested && m_lastInitError.empty() && !outputs.empty()){
			Log("Monitor {} not found ({} outputs), capturing monitor {}", requested, outputs.size(), monitor);
		}

		std::string error;
		switch (capture->Open(monitor, error)){
		case IScreenCapture::OpenResult::Opened:
			if (!unsupported.empty() && unsupported != m_lastInitError){
				Log("{}", unsupported);
			}
			return capture.get();
		case IScreenCapture::OpenResult::Failed:
			// Try the same capture again later: one further down the list would not do better.
			LogInitError(std::format("Capture unavailable: {}: {}", capture->Name(), error));
			return nullptr;
		case IScreenCapture::OpenResult::Unsupported:
			unsupported += std::format("{}{} does not work here: {}", unsupported.empty() ? "" : "; ", capture->Name(), error);
			break;
		}
	}

	LogInitError(std::format("No screen capture works: {}", unsupported));
	return nullptr;
}

IVideoEncoder* CaptureEncodePipeline::StartEncoder(IScreenCapture& capture, const IVideoEncoder::Config& config)
{
	std::string errors;
	for (const std::unique_ptr<IVideoEncoder>& encoder : m_encoders){
		std::string error;
		if (encoder->Init(capture, config, [this](EncodedFrame&& frame) { OnEncoded(std::move(frame)); }, error)){
			if (!errors.empty()){
				Log("Encoders left out: {}", errors);
			}
			return encoder.get();
		}
		errors += (errors.empty() ? "" : "; ") + error;
	}

	LogInitError(std::format("No encoder for {}: {}", capture.Name(), errors.empty() ? "none on this platform" : errors));
	return nullptr;
}

bool CaptureEncodePipeline::Initialize()
{
	int monitor = 0;
	std::vector<OutputDescription> outputs;
	IScreenCapture* capture = OpenCapture(monitor, outputs);
	if (capture == nullptr){
		return false;
	}

	int width = capture->Width();
	int height = capture->Height();
	if (m_options.maxWidth > 0 && width > m_options.maxWidth){
		height = static_cast<int>(static_cast<int64_t>(height) * m_options.maxWidth / width);
		width = m_options.maxWidth;
	}
	width &= ~1;
	height &= ~1;

	IVideoEncoder::Config config;
	config.width = width;
	config.height = height;
	config.fps = m_options.fps;
	config.bitrate = m_targetBitrate;
	config.slices = m_options.slices;
	IVideoEncoder* encoder = StartEncoder(*capture, config);
	if (encoder == nullptr){
		capture->Close();
		return false;
	}

	m_capture = capture;
	m_encoder = encoder;
	m_appliedBitrate = config.bitrate;
	m_lastInitError.clear();

	VideoFormat format;
	format.width = width;
	format.height = height;
	format.captureWidth = capture->Width();
	format.captureHeight = capture->Height();
	format.desktopRect = capture->DesktopRect();
	format.capture = capture->Name();
	format.encoder = encoder->Name();
	format.hardware = encoder->IsHardware();
	format.monitor = monitor;
	format.monitors = outputs;
	m_listener.OnVideoFormat(format);

	m_keyFrameRequested = true;
	return true;
}

void CaptureEncodePipeline::Teardown()
{
	if (m_encoder != nullptr){
		m_encoder->Shutdown();
		m_encoder = nullptr;
	}
	if (m_capture != nullptr){
		m_capture->Close();
		m_capture = nullptr;
	}
}

void CaptureEncodePipeline::Run()
{
	platform::InitWorkerThread();

	const double frameIntervalMs = 1000.0 / m_options.fps;
	double nextEncodeMs = 0;
	double statsStartMs = clock::TicksToMs(clock::TicksNow());
	bool dirty = false;
	bool pendingKeyFrame = true;
	int64_t latestCaptureTicks = 0;
	StaticRefinement refinement(m_options.refineFrames, m_options.refineDelayMs);
	double lastEncodeMs = 0;

	while (m_running){
		if (m_monitorChanged.exchange(false) && m_capture != nullptr){
			Log("Switching to monitor {}", static_cast<int>(m_monitor));
			Teardown();
		}
		if (m_capture == nullptr){
			if (!Initialize()){
				std::this_thread::sleep_for(std::chrono::milliseconds(500));
				continue;
			}
			dirty = false;
			pendingKeyFrame = true;
			refinement.Cancel();
			// The Microsoft software encoder goes far over the budget with a sharp picture, Quick Sync with a blurred one
			refinement.SetSkipAfterOvershoot(!m_encoder->IsHardware());
		}

		double nowMs = clock::TicksToMs(clock::TicksNow());
		unsigned timeoutMs = 100;
		if (dirty){
			timeoutMs = static_cast<unsigned>(std::clamp(nextEncodeMs - nowMs, 0.0, frameIntervalMs));
		}
		else if (refinement.IsActive()){
			timeoutMs = static_cast<unsigned>(std::clamp(std::max(nextEncodeMs, refinement.StartMs()) - nowMs, 0.0, 100.0));
		}

		CursorUpdate cursor;
		int64_t presentTicks = 0;
		const IScreenCapture::Result result = m_capture->Acquire(timeoutMs, presentTicks, cursor);

		if (cursor.positionChanged || cursor.shapeChanged){
			m_listener.OnCursor(cursor);
		}

		if (result == IScreenCapture::Result::AccessLost || result == IScreenCapture::Result::Error){
			Log("Capture lost (mode change or desktop switch), restarting the pipeline");
			Teardown();
			continue;
		}
		if (result == IScreenCapture::Result::NewFrame){
			dirty = true;
			latestCaptureTicks = presentTicks != 0 ? presentTicks : clock::TicksNow();
			++m_capturedFrames;
			refinement.Cancel();
		}

		if (m_keyFrameRequested.exchange(false)){
			pendingKeyFrame = true;
			if (!dirty && m_capture->HasFrame()){
				// Static screen: encode the last image again as a key frame.
				dirty = true;
				latestCaptureTicks = clock::TicksNow();
			}
		}

		const uint32_t targetBitrate = m_targetBitrate;
		if (targetBitrate != m_appliedBitrate){
			m_encoder->SetBitrate(targetBitrate);
			m_appliedBitrate = targetBitrate;
		}

		nowMs = clock::TicksToMs(clock::TicksNow());
		if (!dirty && nowMs >= nextEncodeMs && m_capture->HasFrame()){
			const double frameBudgetBytes = static_cast<double>(m_appliedBitrate) / 8.0 / m_options.fps;
			if (refinement.IsDue(nowMs, m_lastFrameBytes, m_sliceQpVaries ? m_lastFrameQp.load() : -1, frameBudgetBytes)){
				// Still screen: the same image again sharpens what the bitrate blurred.
				if (m_encoder->Encode(*m_capture, clock::TicksNow(), false)){
					++m_refinedFrames;
				}
				refinement.OnRefined();
				lastEncodeMs = nowMs;
				nextEncodeMs = (nowMs - nextEncodeMs > frameIntervalMs) ? nowMs + frameIntervalMs : nextEncodeMs + frameIntervalMs;
			}
			else if (m_options.keepAliveMs > 0 && !refinement.IsActive() && nowMs - lastEncodeMs >= m_options.keepAliveMs){
				// Still screen: without a frame for 3 s the browser asks for a key frame, which within the
				// budget comes out blurred. The same image as a P frame is nearly empty and keeps the picture.
				if (m_encoder->Encode(*m_capture, clock::TicksNow(), false)){
					++m_keepAliveFrames;
				}
				lastEncodeMs = nowMs;
				nextEncodeMs = nowMs + frameIntervalMs;
			}
		}
		else if (dirty && nowMs >= nextEncodeMs){
			if (m_encoder->Encode(*m_capture, latestCaptureTicks, pendingKeyFrame)){
				pendingKeyFrame = false;
				refinement.Start(nowMs);
			}
			lastEncodeMs = nowMs;
			dirty = false;
			// Keep the cadence, but don't burst after an idle period.
			nextEncodeMs = (nowMs - nextEncodeMs > frameIntervalMs) ? nowMs + frameIntervalMs : nextEncodeMs + frameIntervalMs;
		}

		StaticRefinement::Summary summary;
		if (refinement.TakeSummary(summary) && m_refinementsLogged < 200){
			++m_refinementsLogged;
			const std::string qp = summary.startQp >= 0 ? std::format(", QP {} -> {}", summary.startQp, summary.endQp) : std::string();
			Log("refinement: {} frames, {}{}, {} -> {} bytes{}",
						summary.frames,
						summary.reason,
						qp,
						summary.startBytes,
						summary.endBytes,
						m_refinementsLogged == 200 ? " (no more refinement lines in this session)" : "");
		}

		if (nowMs - statsStartMs >= 1000.0){
			PublishStats(nowMs - statsStartMs);
			statsStartMs = nowMs;
		}
	}

	Teardown();
	platform::ExitWorkerThread();
}

void CaptureEncodePipeline::OnEncoded(EncodedFrame&& frame)
{
	++m_encodedFrames;
	m_encodedBytes += static_cast<int64_t>(frame.data.size());
	m_lastFrameBytes = static_cast<int64_t>(frame.data.size());
	const int qp = m_qpReader.FrameQp(frame.data);
	const int previousQp = m_lastFrameQp.exchange(qp);
	if (qp >= 0 && previousQp >= 0 && qp != previousQp){
		m_sliceQpVaries = true;
	}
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
	stats.refinedFrames = m_refinedFrames;
	stats.keepAliveFrames = m_keepAliveFrames;
	stats.targetBitrate = m_appliedBitrate;
	m_capturedFrames = 0;
	m_refinedFrames = 0;
	m_keepAliveFrames = 0;

	m_listener.OnPipelineStats(stats);
}

} // namespace desktophost
