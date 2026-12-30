#include "H264Encoder.h"

#include "ComPtr.h"
#include "WinText.h"

#include "../Clock.h"
#include "../Log.h"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <strmif.h>
#include <codecapi.h>
#include <wmcodecdsp.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>

namespace desktophost
{

namespace
{

struct NalUnit
{
	size_t payloadBegin = 0;
	size_t end = 0;
	uint8_t type = 0;
};

std::vector<NalUnit> SplitAnnexB(const std::vector<std::byte>& data)
{
	auto at = [&data](size_t i) { return static_cast<uint8_t>(data[i]); };

	std::vector<std::pair<size_t, size_t>> startCodes; // (start code begin, payload begin)
	const size_t size = data.size();
	size_t i = 0;
	while (i + 3 <= size){
		if (i + 4 <= size && at(i) == 0 && at(i + 1) == 0 && at(i + 2) == 0 && at(i + 3) == 1){
			startCodes.emplace_back(i, i + 4);
			i += 4;
		}
		else if (at(i) == 0 && at(i + 1) == 0 && at(i + 2) == 1){
			startCodes.emplace_back(i, i + 3);
			i += 3;
		}
		else{
			++i;
		}
	}

	std::vector<NalUnit> result;
	for (size_t k = 0; k < startCodes.size(); ++k){
		NalUnit nal;
		nal.payloadBegin = startCodes[k].second;
		nal.end = k + 1 < startCodes.size() ? startCodes[k + 1].first : size;
		if (nal.payloadBegin < nal.end){
			nal.type = at(nal.payloadBegin) & 0x1F;
			result.push_back(nal);
		}
	}
	return result;
}

HRESULT SetCodecUInt(ICodecAPI* codecApi, const GUID& id, uint32_t value)
{
	VARIANT variant;
	VariantInit(&variant);
	variant.vt = VT_UI4;
	variant.ulVal = value;
	return codecApi->SetValue(&id, &variant);
}

HRESULT SetCodecBool(ICodecAPI* codecApi, const GUID& id, bool value)
{
	VARIANT variant;
	VariantInit(&variant);
	variant.vt = VT_BOOL;
	variant.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
	return codecApi->SetValue(&id, &variant);
}

void SetColorAttributes(IMFMediaType* type)
{
	type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
	type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
	type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
	type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
}

} // namespace

struct H264Encoder::State
{
	ComPtr<IMFTransform> transform;
	ComPtr<ICodecAPI> codecApi;
	ComPtr<IMFMediaEventGenerator> eventGenerator;
	ComPtr<IMFDXGIDeviceManager> deviceManager;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11Texture2D> staging;

	std::string name;
	bool hardware = false;
	bool async = false;
	bool providesSamples = false;
	DWORD outputBufferSize = 0;
	int width = 0;
	int height = 0;
	int fps = 0;
	int slices = -1; ///< -1 = auto, 0 = encoder default
	OutputCallback callback;

	std::mutex inputMutex;
	std::condition_variable inputCondition;
	int needInput = 0;
	std::atomic<bool> stopping{false};

	struct Pending
	{
		int64_t captureTicks = 0;
		int64_t submitTicks = 0;
	};
	std::mutex pendingMutex;
	std::map<LONGLONG, Pending> pending;
	LONGLONG lastSampleTime = -1;

	std::mutex outputMutex;
	int loggedFrames = 0;
	std::vector<std::byte> sps;
	std::vector<std::byte> pps;

	std::atomic<uint32_t> requestedBitrate{0};
	uint32_t appliedBitrate = 0;

	bool Configure(uint32_t bitrate, std::string& error);
	void RefreshOutputStreamInfo();
	HRESULT DrainOutput();
	void Deliver(IMFSample* sample);
	ComPtr<IMFSample> CreateInputSample(ID3D11Texture2D* nv12);
};

namespace
{

/// Event loop of an async MFT; keeps the encoder state alive while an event request is pending.
class EventCallback final: public IMFAsyncCallback
{
public:
	explicit EventCallback(std::shared_ptr<H264Encoder::State> state): m_state(std::move(state)) {}

	STDMETHODIMP QueryInterface(REFIID riid, void** object) override
	{
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFAsyncCallback)){
			*object = static_cast<IMFAsyncCallback*>(this);
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}

	STDMETHODIMP_(ULONG) AddRef() override { return ++m_references; }

	STDMETHODIMP_(ULONG) Release() override
	{
		const ULONG references = --m_references;
		if (references == 0){
			delete this;
		}
		return references;
	}

	STDMETHODIMP GetParameters(DWORD*, DWORD*) override { return E_NOTIMPL; }

	STDMETHODIMP Invoke(IMFAsyncResult* result) override
	{
		ComPtr<IMFMediaEvent> event;
		if (FAILED(m_state->eventGenerator->EndGetEvent(result, &event))){
			return S_OK; // shut down
		}

		MediaEventType type = MEUnknown;
		event->GetType(&type);
		switch (type){
		case METransformNeedInput:
			{
				std::lock_guard lock(m_state->inputMutex);
				++m_state->needInput;
			}
			m_state->inputCondition.notify_all();
			break;

		case METransformHaveOutput:
			{
				const HRESULT hr = m_state->DrainOutput();
				if (FAILED(hr) && hr != MF_E_TRANSFORM_STREAM_CHANGE){
					Log("Encoder ProcessOutput failed: {}", HrToString(hr));
				}
			}
			break;

		case MEError:
			{
				HRESULT status = S_OK;
				event->GetStatus(&status);
				Log("Encoder error event: {}", HrToString(status));
			}
			break;

		default:
			break;
		}

		if (!m_state->stopping){
			m_state->eventGenerator->BeginGetEvent(this, nullptr);
		}
		return S_OK;
	}

private:
	std::atomic<ULONG> m_references{1};
	std::shared_ptr<H264Encoder::State> m_state;
};

} // namespace

bool H264Encoder::State::Configure(uint32_t bitrate, std::string& error)
{
	HRESULT hr = S_OK;

	ComPtr<IMFAttributes> attributes;
	if (SUCCEEDED(transform->GetAttributes(&attributes)) && attributes){
		UINT32 isAsync = 0;
		attributes->GetUINT32(MF_TRANSFORM_ASYNC, &isAsync);
		if (isAsync){
			attributes->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
			async = true;
		}
		attributes->SetUINT32(MF_LOW_LATENCY, TRUE);
	}

	if (hardware){
		UINT resetToken = 0;
		hr = MFCreateDXGIDeviceManager(&resetToken, &deviceManager);
		if (SUCCEEDED(hr)){
			hr = deviceManager->ResetDevice(device.Get(), resetToken);
		}
		if (SUCCEEDED(hr)){
			hr = transform->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, reinterpret_cast<ULONG_PTR>(deviceManager.Get()));
		}
		if (FAILED(hr)){
			error = std::format("D3D manager not accepted: {}", HrToString(hr));
			return false;
		}
	}

	// Rate control must be set before the output type on some hardware encoders.
	if (SUCCEEDED(transform.As(&codecApi))){
		struct Setting
		{
			const char* name;
			HRESULT hr;
		};
		const Setting settings[] = {
			{"RateControlMode=CBR", SetCodecUInt(codecApi.Get(), CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_CBR)},
			{"MeanBitRate", SetCodecUInt(codecApi.Get(), CODECAPI_AVEncCommonMeanBitRate, bitrate)},
			{"LowLatencyMode", SetCodecBool(codecApi.Get(), CODECAPI_AVLowLatencyMode, true)},
			{"GOPSize", SetCodecUInt(codecApi.Get(), CODECAPI_AVEncMPVGOPSize, static_cast<uint32_t>(fps) * 300)},
			{"BPictureCount=0", SetCodecUInt(codecApi.Get(), CODECAPI_AVEncMPVDefaultBPictureCount, 0)},
		};
		for (const Setting& setting : settings){
			if (FAILED(setting.hr)){
				Log("  encoder setting {} not applied: {}", setting.name, HrToString(setting.hr));
			}
		}

		// Each slice is its own RTP packet (libdatachannel doesn't aggregate NAL units), and the
		// Microsoft software encoder uses ~11 slices for 1080p: hundreds of tiny packets/s.
		// 1 slice halves its speed (no parallelism); 4 is the measured compromise.
		// Hardware encoders use 1 slice by default.
		const int effectiveSlices = slices >= 0 ? slices : (hardware ? 0 : 4);
		if (effectiveSlices > 0){
			const auto sliceCount = static_cast<uint32_t>(effectiveSlices);
			const uint32_t macroblockRows = static_cast<uint32_t>((height + 15) / 16);
			const uint32_t rowsPerSlice = (macroblockRows + sliceCount - 1) / sliceCount;
			HRESULT sliceHr = SetCodecUInt(codecApi.Get(), CODECAPI_AVEncSliceControlMode, 2); // size in macroblock rows
			if (SUCCEEDED(sliceHr)){
				sliceHr = SetCodecUInt(codecApi.Get(), CODECAPI_AVEncSliceControlSize, rowsPerSlice);
			}
			if (FAILED(sliceHr)){
				Log("  encoder setting SliceControl ({} slices) not applied: {}", sliceCount, HrToString(sliceHr));
			}
		}
	}
	else{
		Log("  encoder has no ICodecAPI: bitrate and key frames can't be controlled");
	}

	const UINT32 profiles[] = {eAVEncH264VProfile_ConstrainedBase, eAVEncH264VProfile_Base, eAVEncH264VProfile_Main};
	const char* profileNames[] = {"Constrained Baseline", "Baseline", "Main"};
	hr = E_FAIL;
	for (size_t i = 0; i < std::size(profiles) && FAILED(hr); ++i){
		ComPtr<IMFMediaType> outputType;
		MFCreateMediaType(&outputType);
		outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
		outputType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
		MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(width), static_cast<UINT32>(height));
		MFSetAttributeRatio(outputType.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
		MFSetAttributeRatio(outputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
		outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
		outputType->SetUINT32(MF_MT_MPEG2_PROFILE, profiles[i]);
		SetColorAttributes(outputType.Get());
		hr = transform->SetOutputType(0, outputType.Get(), 0);
		if (SUCCEEDED(hr)){
			Log("  H.264 profile: {}", profileNames[i]);
		}
	}
	if (FAILED(hr)){
		error = std::format("SetOutputType failed: {}", HrToString(hr));
		return false;
	}

	ComPtr<IMFMediaType> inputType;
	MFCreateMediaType(&inputType);
	inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	inputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
	MFSetAttributeSize(inputType.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(width), static_cast<UINT32>(height));
	MFSetAttributeRatio(inputType.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
	MFSetAttributeRatio(inputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
	inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	SetColorAttributes(inputType.Get());
	hr = transform->SetInputType(0, inputType.Get(), 0);
	if (FAILED(hr)){
		// Some encoders only accept their own enumerated type.
		for (DWORD i = 0; FAILED(hr); ++i){
			ComPtr<IMFMediaType> availableType;
			if (FAILED(transform->GetInputAvailableType(0, i, &availableType))){
				break;
			}
			GUID subtype{};
			availableType->GetGUID(MF_MT_SUBTYPE, &subtype);
			if (subtype != MFVideoFormat_NV12){
				continue;
			}
			MFSetAttributeSize(availableType.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(width), static_cast<UINT32>(height));
			MFSetAttributeRatio(availableType.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1);
			hr = transform->SetInputType(0, availableType.Get(), 0);
		}
	}
	if (FAILED(hr)){
		error = std::format("SetInputType(NV12) failed: {}", HrToString(hr));
		return false;
	}

	RefreshOutputStreamInfo();

	transform->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
	transform->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
	transform->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);

	if (!hardware){
		D3D11_TEXTURE2D_DESC stagingDescription{};
		stagingDescription.Width = static_cast<UINT>(width);
		stagingDescription.Height = static_cast<UINT>(height);
		stagingDescription.MipLevels = 1;
		stagingDescription.ArraySize = 1;
		stagingDescription.Format = DXGI_FORMAT_NV12;
		stagingDescription.SampleDesc.Count = 1;
		stagingDescription.Usage = D3D11_USAGE_STAGING;
		stagingDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		hr = device->CreateTexture2D(&stagingDescription, nullptr, &staging);
		if (FAILED(hr)){
			error = std::format("NV12 staging texture failed: {}", HrToString(hr));
			return false;
		}
	}

	appliedBitrate = bitrate;
	return true;
}

void H264Encoder::State::RefreshOutputStreamInfo()
{
	MFT_OUTPUT_STREAM_INFO info{};
	if (SUCCEEDED(transform->GetOutputStreamInfo(0, &info))){
		providesSamples = (info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
		outputBufferSize = info.cbSize;
	}
	if (outputBufferSize == 0){
		outputBufferSize = static_cast<DWORD>(width * height * 2);
	}
}

HRESULT H264Encoder::State::DrainOutput()
{
	std::lock_guard lock(outputMutex);

	MFT_OUTPUT_DATA_BUFFER output{};
	output.dwStreamID = 0;

	ComPtr<IMFSample> ownSample;
	if (!providesSamples){
		ComPtr<IMFMediaBuffer> buffer;
		MFCreateSample(&ownSample);
		MFCreateMemoryBuffer(outputBufferSize, &buffer);
		ownSample->AddBuffer(buffer.Get());
		output.pSample = ownSample.Get();
	}

	DWORD status = 0;
	const HRESULT hr = transform->ProcessOutput(0, 1, &output, &status);
	if (output.pEvents){
		output.pEvents->Release();
	}

	if (hr == MF_E_TRANSFORM_STREAM_CHANGE){
		ComPtr<IMFMediaType> type;
		if (SUCCEEDED(transform->GetOutputAvailableType(0, 0, &type))){
			transform->SetOutputType(0, type.Get(), 0);
		}
		RefreshOutputStreamInfo();
		return hr;
	}

	ComPtr<IMFSample> sample;
	if (providesSamples){
		sample.Attach(output.pSample); // the MFT allocated it, we own the reference
	}
	else{
		sample = ownSample;
	}

	if (SUCCEEDED(hr) && sample){
		Deliver(sample.Get());
	}
	return hr;
}

void H264Encoder::State::Deliver(IMFSample* sample)
{
	ComPtr<IMFMediaBuffer> buffer;
	if (FAILED(sample->ConvertToContiguousBuffer(&buffer))){
		return;
	}

	EncodedFrame frame;
	BYTE* data = nullptr;
	DWORD length = 0;
	if (FAILED(buffer->Lock(&data, nullptr, &length))){
		return;
	}
	frame.data.assign(reinterpret_cast<std::byte*>(data), reinterpret_cast<std::byte*>(data) + length);
	buffer->Unlock();
	if (frame.data.empty()){
		return;
	}

	LONGLONG sampleTime = 0;
	sample->GetSampleTime(&sampleTime);
	{
		std::lock_guard lock(pendingMutex);
		auto it = pending.find(sampleTime);
		if (it == pending.end() && !pending.empty()){
			it = pending.begin();
		}
		if (it != pending.end()){
			frame.captureTicks = it->second.captureTicks;
			frame.encodeMs = clock::TicksToMs(clock::TicksNow() - it->second.submitTicks);
			pending.erase(pending.begin(), std::next(it));
		}
	}

	// Make every IDR decodable on its own: repeat SPS/PPS if the encoder didn't.
	bool hasIdr = false;
	bool hasSps = false;
	const std::vector<NalUnit> nals = SplitAnnexB(frame.data);
	if (loggedFrames < 3){
		++loggedFrames;
		std::string types;
		for (const NalUnit& nal : nals){
			types += std::format("{}({}) ", nal.type, nal.end - nal.payloadBegin);
		}
		Log("encoded frame: {} bytes, NAL units type(size): {}", frame.data.size(), types);
	}
	for (const NalUnit& nal : nals){
		const auto begin = frame.data.begin() + static_cast<std::ptrdiff_t>(nal.payloadBegin);
		const auto end = frame.data.begin() + static_cast<std::ptrdiff_t>(nal.end);
		if (nal.type == 7){
			hasSps = true;
			sps.assign(begin, end);
		}
		else if (nal.type == 8){
			pps.assign(begin, end);
		}
		else if (nal.type == 5){
			hasIdr = true;
		}
	}
	if (hasIdr && !hasSps && !sps.empty() && !pps.empty()){
		const std::byte startCode[] = {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{1}};
		std::vector<std::byte> prefix;
		prefix.insert(prefix.end(), std::begin(startCode), std::end(startCode));
		prefix.insert(prefix.end(), sps.begin(), sps.end());
		prefix.insert(prefix.end(), std::begin(startCode), std::end(startCode));
		prefix.insert(prefix.end(), pps.begin(), pps.end());
		frame.data.insert(frame.data.begin(), prefix.begin(), prefix.end());
	}
	frame.keyFrame = hasIdr;

	if (!stopping && callback){
		callback(std::move(frame));
	}
}

ComPtr<IMFSample> H264Encoder::State::CreateInputSample(ID3D11Texture2D* nv12)
{
	ComPtr<IMFMediaBuffer> buffer;
	HRESULT hr = S_OK;

	if (hardware){
		hr = MFCreateDXGISurfaceBuffer(__uuidof(ID3D11Texture2D), nv12, 0, FALSE, &buffer);
		if (FAILED(hr)){
			Log("MFCreateDXGISurfaceBuffer failed: {}", HrToString(hr));
			return nullptr;
		}
		ComPtr<IMF2DBuffer> buffer2d;
		DWORD length = 0;
		if (SUCCEEDED(buffer.As(&buffer2d)) && SUCCEEDED(buffer2d->GetContiguousLength(&length))){
			buffer->SetCurrentLength(length);
		}
	}
	else{
		context->CopyResource(staging.Get(), nv12);
		D3D11_MAPPED_SUBRESOURCE mapped{};
		hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
		if (FAILED(hr)){
			Log("Map(NV12 staging) failed: {}", HrToString(hr));
			return nullptr;
		}

		const DWORD size = static_cast<DWORD>(width * height * 3 / 2);
		MFCreateMemoryBuffer(size, &buffer);
		BYTE* target = nullptr;
		buffer->Lock(&target, nullptr, nullptr);
		const auto* source = static_cast<const BYTE*>(mapped.pData);
		for (int y = 0; y < height; ++y){
			std::memcpy(target + y * width, source + y * mapped.RowPitch, static_cast<size_t>(width));
		}
		const BYTE* sourceUv = source + mapped.RowPitch * static_cast<UINT>(height);
		BYTE* targetUv = target + width * height;
		for (int y = 0; y < height / 2; ++y){
			std::memcpy(targetUv + y * width, sourceUv + y * mapped.RowPitch, static_cast<size_t>(width));
		}
		buffer->Unlock();
		buffer->SetCurrentLength(size);
		context->Unmap(staging.Get(), 0);
	}

	ComPtr<IMFSample> sample;
	MFCreateSample(&sample);
	sample->AddBuffer(buffer.Get());
	return sample;
}

H264Encoder::H264Encoder() = default;

H264Encoder::~H264Encoder()
{
	Shutdown();
}

bool H264Encoder::Init(
			ID3D11Device* device,
			ID3D11DeviceContext* context,
			LUID adapterLuid,
			int width,
			int height,
			int fps,
			uint32_t bitrate,
			int slices,
			bool forceSoftware,
			OutputCallback callback,
			std::string& error)
{
	Shutdown();

	auto makeState = [&]() {
		auto state = std::make_shared<State>();
		state->device = device;
		state->context = context;
		state->width = width;
		state->height = height;
		state->fps = fps;
		state->slices = slices;
		state->callback = callback;
		return state;
	};

	if (!forceSoftware){
		MFT_REGISTER_TYPE_INFO inputInfo{MFMediaType_Video, MFVideoFormat_NV12};
		MFT_REGISTER_TYPE_INFO outputInfo{MFMediaType_Video, MFVideoFormat_H264};
		ComPtr<IMFAttributes> enumAttributes;
		MFCreateAttributes(&enumAttributes, 1);
		enumAttributes->SetBlob(MFT_ENUM_ADAPTER_LUID, reinterpret_cast<const UINT8*>(&adapterLuid), sizeof(adapterLuid));

		IMFActivate** activates = nullptr;
		UINT32 count = 0;
		const HRESULT hr = MFTEnum2(
					MFT_CATEGORY_VIDEO_ENCODER,
					MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
					&inputInfo,
					&outputInfo,
					enumAttributes.Get(),
					&activates,
					&count);
		if (FAILED(hr)){
			Log("MFTEnum2 failed: {}", HrToString(hr));
		}

		for (UINT32 i = 0; i < count; ++i){
			if (!m_state){
				auto state = makeState();
				state->hardware = true;

				LPWSTR friendlyName = nullptr;
				UINT32 nameLength = 0;
				if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &friendlyName, &nameLength))){
					state->name = Narrow(friendlyName);
					CoTaskMemFree(friendlyName);
				}
				Log("Trying hardware encoder: {}", state->name);

				std::string attemptError;
				if (SUCCEEDED(activates[i]->ActivateObject(IID_PPV_ARGS(&state->transform))) && state->Configure(bitrate, attemptError)){
					m_state = state;
				}
				else{
					Log("  rejected: {}", attemptError);
					if (state->transform){
						activates[i]->ShutdownObject();
					}
				}
			}
			activates[i]->Release();
		}
		CoTaskMemFree(activates);

		if (!m_state){
			Log("No usable hardware H.264 encoder, using the software one");
		}
	}

	if (!m_state){
		auto state = makeState();
		state->name = "Microsoft H.264 software encoder";
		HRESULT hr = CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&state->transform));
		if (FAILED(hr)){
			error = std::format("Software H.264 encoder unavailable: {}", HrToString(hr));
			return false;
		}
		if (!state->Configure(bitrate, error)){
			return false;
		}
		m_state = state;
	}

	if (m_state->async){
		if (FAILED(m_state->transform.As(&m_state->eventGenerator))){
			error = "Async encoder without event generator";
			m_state.reset();
			return false;
		}
		auto* eventCallback = new EventCallback(m_state);
		m_state->eventGenerator->BeginGetEvent(eventCallback, nullptr);
		eventCallback->Release();
	}

	Log("Encoder: {} ({}x{}, {} fps, {} kbps{})",
				m_state->name,
				width,
				height,
				fps,
				bitrate / 1000,
				m_state->async ? ", async" : "");
	return true;
}

void H264Encoder::Shutdown()
{
	std::shared_ptr<State> state = std::move(m_state);
	if (!state){
		return;
	}

	state->stopping = true;
	{
		std::lock_guard lock(state->inputMutex);
	}
	state->inputCondition.notify_all();

	ComPtr<IMFShutdown> shutdown;
	if (SUCCEEDED(state->transform.As(&shutdown))){
		shutdown->Shutdown();
	}
	else{
		state->transform->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
	}
}

bool H264Encoder::Encode(ID3D11Texture2D* nv12, int64_t captureTicks, bool forceKeyFrame)
{
	std::shared_ptr<State> state = m_state;
	if (!state){
		return false;
	}

	if (state->async){
		std::unique_lock lock(state->inputMutex);
		const bool ready = state->inputCondition.wait_for(lock, std::chrono::milliseconds(500), [&state]() {
			return state->needInput > 0 || state->stopping;
		});
		if (!ready || state->stopping){
			return false;
		}
		--state->needInput;
	}

	if (state->codecApi){
		const uint32_t requested = state->requestedBitrate.exchange(0);
		if (requested != 0 && requested != state->appliedBitrate){
			const HRESULT hr = SetCodecUInt(state->codecApi.Get(), CODECAPI_AVEncCommonMeanBitRate, requested);
			if (SUCCEEDED(hr)){
				state->appliedBitrate = requested;
			}
			else{
				Log("Bitrate change to {} kbps failed: {}", requested / 1000, HrToString(hr));
			}
		}
		if (forceKeyFrame){
			SetCodecUInt(state->codecApi.Get(), CODECAPI_AVEncVideoForceKeyFrame, 1);
		}
	}

	ComPtr<IMFSample> sample = state->CreateInputSample(nv12);
	if (!sample){
		return false;
	}

	LONGLONG sampleTime = static_cast<LONGLONG>(clock::TicksToMs(captureTicks) * 10000.0);
	{
		std::lock_guard lock(state->pendingMutex);
		if (sampleTime <= state->lastSampleTime){
			sampleTime = state->lastSampleTime + 1;
		}
		state->lastSampleTime = sampleTime;
		state->pending[sampleTime] = {captureTicks, clock::TicksNow()};
		while (state->pending.size() > 64){
			state->pending.erase(state->pending.begin());
		}
	}
	sample->SetSampleTime(sampleTime);
	sample->SetSampleDuration(10'000'000LL / state->fps);

	HRESULT hr = state->transform->ProcessInput(0, sample.Get(), 0);
	if (FAILED(hr)){
		Log("Encoder ProcessInput failed: {}", HrToString(hr));
		return false;
	}

	if (!state->async){
		for (;;){
			hr = state->DrainOutput();
			if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT){
				break;
			}
			if (FAILED(hr) && hr != MF_E_TRANSFORM_STREAM_CHANGE){
				Log("Encoder ProcessOutput failed: {}", HrToString(hr));
				break;
			}
		}
	}

	return true;
}

void H264Encoder::SetBitrate(uint32_t bitrate)
{
	if (m_state){
		m_state->requestedBitrate = bitrate;
	}
}

std::string H264Encoder::Name() const
{
	return m_state ? m_state->name : std::string();
}

bool H264Encoder::IsHardware() const
{
	return m_state && m_state->hardware;
}

} // namespace desktophost
