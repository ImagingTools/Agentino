#include "DxgiCapture.h"

#include "InputDesktop.h"
#include "WinText.h"

#include "../Log.h"

#include <format>

namespace desktophost
{

namespace
{

struct OutputLocation
{
	ComPtr<IDXGIAdapter1> adapter;
	ComPtr<IDXGIOutput> output;
};

std::vector<OutputLocation> EnumerateOutputLocations()
{
	std::vector<OutputLocation> result;

	ComPtr<IDXGIFactory1> factory;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))){
		return result;
	}

	ComPtr<IDXGIAdapter1> adapter;
	for (UINT adapterIndex = 0; factory->EnumAdapters1(adapterIndex, &adapter) != DXGI_ERROR_NOT_FOUND; ++adapterIndex){
		ComPtr<IDXGIOutput> output;
		for (UINT outputIndex = 0; adapter->EnumOutputs(outputIndex, &output) != DXGI_ERROR_NOT_FOUND; ++outputIndex){
			DXGI_OUTPUT_DESC description;
			if (SUCCEEDED(output->GetDesc(&description)) && description.AttachedToDesktop){
				result.push_back({adapter, output});
			}
			output.Reset();
		}
		adapter.Reset();
	}

	return result;
}

Rect ToRect(const RECT& rect)
{
	return Rect{rect.left, rect.top, rect.right, rect.bottom};
}

} // namespace

std::string DxgiCapture::Name() const
{
	return "DXGI Desktop Duplication";
}

std::vector<OutputDescription> DxgiCapture::EnumerateOutputs()
{
	std::vector<OutputDescription> result;
	for (const OutputLocation& location : EnumerateOutputLocations()){
		DXGI_ADAPTER_DESC1 adapterDescription;
		location.adapter->GetDesc1(&adapterDescription);
		DXGI_OUTPUT_DESC outputDescription;
		location.output->GetDesc(&outputDescription);
		const RECT& rect = outputDescription.DesktopCoordinates;
		result.push_back({Narrow(adapterDescription.Description), Narrow(outputDescription.DeviceName), ToRect(rect), rect.left == 0 && rect.top == 0});
	}
	return result;
}

DxgiCapture::OpenResult DxgiCapture::Open(int monitorIndex, std::string& error)
{
	Close();

	// Duplication of the logon, lock or UAC screen needs this thread on that desktop. Access is
	// lost on every desktop switch, so each new start follows the input desktop again.
	inputdesktop::AttachThread();

	std::vector<OutputLocation> outputs = EnumerateOutputLocations();
	if (monitorIndex < 0 || monitorIndex >= static_cast<int>(outputs.size())){
		error = std::format("Monitor {} not found ({} outputs)", monitorIndex, outputs.size());
		// No output at all: a session without a display driver that duplication works with
		return outputs.empty() ? OpenResult::Unsupported : OpenResult::Failed;
	}
	OutputLocation& location = outputs[static_cast<size_t>(monitorIndex)];

	DXGI_ADAPTER_DESC1 adapterDescription;
	location.adapter->GetDesc1(&adapterDescription);
	m_adapterLuid = adapterDescription.AdapterLuid;

	DXGI_OUTPUT_DESC outputDescription;
	location.output->GetDesc(&outputDescription);
	m_desktopRect = ToRect(outputDescription.DesktopCoordinates);

	const D3D_FEATURE_LEVEL featureLevels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
	HRESULT hr = D3D11CreateDevice(
				location.adapter.Get(),
				D3D_DRIVER_TYPE_UNKNOWN,
				nullptr,
				D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
				featureLevels,
				ARRAYSIZE(featureLevels),
				D3D11_SDK_VERSION,
				&m_device,
				nullptr,
				&m_context);
	if (FAILED(hr)){
		error = std::format("D3D11CreateDevice failed: {}", HrToString(hr));
		return OpenResult::Unsupported;
	}

	// The hardware encoder uses the device from its own threads.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(m_device.As(&multithread))){
		multithread->SetMultithreadProtected(TRUE);
	}

	ComPtr<IDXGIOutput5> output5;
	ComPtr<IDXGIOutput1> output1;
	if (SUCCEEDED(location.output.As(&output5))){
		const DXGI_FORMAT formats[] = {DXGI_FORMAT_B8G8R8A8_UNORM};
		hr = output5->DuplicateOutput1(m_device.Get(), 0, ARRAYSIZE(formats), formats, &m_duplication);
	}
	else if (SUCCEEDED(location.output.As(&output1))){
		hr = output1->DuplicateOutput(m_device.Get(), &m_duplication);
	}
	else{
		hr = E_NOINTERFACE;
	}
	if (FAILED(hr)){
		error = std::format("DuplicateOutput failed: {}", HrToString(hr));
		Close();
		// E_ACCESSDENIED and the like pass (another desktop, a full-screen game); these do not
		return (hr == DXGI_ERROR_UNSUPPORTED || hr == E_NOINTERFACE) ? OpenResult::Unsupported : OpenResult::Failed;
	}

	DXGI_OUTDUPL_DESC duplicationDescription;
	m_duplication->GetDesc(&duplicationDescription);
	m_width = static_cast<int>(duplicationDescription.ModeDesc.Width);
	m_height = static_cast<int>(duplicationDescription.ModeDesc.Height);
	if (duplicationDescription.Rotation != DXGI_MODE_ROTATION_IDENTITY && duplicationDescription.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED){
		Log("Warning: rotated output is captured without rotation (not handled yet)");
	}

	D3D11_TEXTURE2D_DESC textureDescription{};
	textureDescription.Width = static_cast<UINT>(m_width);
	textureDescription.Height = static_cast<UINT>(m_height);
	textureDescription.MipLevels = 1;
	textureDescription.ArraySize = 1;
	textureDescription.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	textureDescription.SampleDesc.Count = 1;
	textureDescription.Usage = D3D11_USAGE_DEFAULT;
	textureDescription.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	hr = m_device->CreateTexture2D(&textureDescription, nullptr, &m_latestFrame);
	if (FAILED(hr)){
		error = std::format("CreateTexture2D failed: {}", HrToString(hr));
		Close();
		return OpenResult::Failed;
	}

	m_hasFrame = false;
	// Once per change: the pipeline opens the capture again while no encoder starts.
	std::string description = std::format("Capturing {} on {} ({}x{} at {},{})",
				Narrow(outputDescription.DeviceName),
				Narrow(adapterDescription.Description),
				m_width,
				m_height,
				m_desktopRect.left,
				m_desktopRect.top);
	if (description != m_openedDescription){
		Log("{}", description);
		m_openedDescription = std::move(description);
	}
	return OpenResult::Opened;
}

void DxgiCapture::Close()
{
	Unmap();
	m_stagingFrame.Reset();
	m_duplication.Reset();
	m_latestFrame.Reset();
	m_context.Reset();
	m_device.Reset();
	m_hasFrame = false;
}

DxgiCapture::Result DxgiCapture::Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor)
{
	if (!m_duplication){
		return Result::Error;
	}

	DXGI_OUTDUPL_FRAME_INFO frameInfo{};
	ComPtr<IDXGIResource> resource;
	HRESULT hr = m_duplication->AcquireNextFrame(timeoutMs, &frameInfo, &resource);
	if (hr == DXGI_ERROR_WAIT_TIMEOUT){
		return Result::NoNewFrame;
	}
	if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL){
		return Result::AccessLost;
	}
	if (FAILED(hr)){
		Log("AcquireNextFrame failed: {}", HrToString(hr));
		return Result::Error;
	}

	Result result = Result::NoNewFrame;

	if (frameInfo.LastPresentTime.QuadPart != 0 || !m_hasFrame){
		ComPtr<ID3D11Texture2D> texture;
		if (SUCCEEDED(resource.As(&texture))){
			m_context->CopyResource(m_latestFrame.Get(), texture.Get());
			m_hasFrame = true;
			presentTicks = frameInfo.LastPresentTime.QuadPart;
			result = Result::NewFrame;
		}
	}

	if (frameInfo.LastMouseUpdateTime.QuadPart != 0){
		cursor.positionChanged = true;
		cursor.visible = frameInfo.PointerPosition.Visible != FALSE;
		cursor.x = frameInfo.PointerPosition.Position.x;
		cursor.y = frameInfo.PointerPosition.Position.y;
	}
	if (frameInfo.PointerShapeBufferSize != 0){
		ReadCursorShape(frameInfo, cursor);
	}

	m_duplication->ReleaseFrame();
	return result;
}

CpuFrame DxgiCapture::LatestCpuFrame()
{
	Unmap();
	if (!m_hasFrame || !m_latestFrame){
		return {};
	}

	if (!m_stagingFrame){
		D3D11_TEXTURE2D_DESC description{};
		m_latestFrame->GetDesc(&description);
		description.Usage = D3D11_USAGE_STAGING;
		description.BindFlags = 0;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		description.MiscFlags = 0;
		const HRESULT hr = m_device->CreateTexture2D(&description, nullptr, &m_stagingFrame);
		if (FAILED(hr)){
			Log("Staging texture: {}", HrToString(hr));
			return {};
		}
	}

	m_context->CopyResource(m_stagingFrame.Get(), m_latestFrame.Get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	const HRESULT hr = m_context->Map(m_stagingFrame.Get(), 0, D3D11_MAP_READ, 0, &mapped);
	if (FAILED(hr)){
		Log("Map of the staging texture: {}", HrToString(hr));
		return {};
	}
	m_stagingMapped = true;
	return CpuFrame{static_cast<const uint8_t*>(mapped.pData), m_width, m_height, static_cast<int>(mapped.RowPitch)};
}

void DxgiCapture::Unmap()
{
	if (m_stagingMapped){
		m_context->Unmap(m_stagingFrame.Get(), 0);
		m_stagingMapped = false;
	}
}

bool DxgiCapture::ReadCursorShape(const DXGI_OUTDUPL_FRAME_INFO& frameInfo, CursorUpdate& cursor)
{
	m_shapeBuffer.resize(frameInfo.PointerShapeBufferSize);
	UINT required = 0;
	DXGI_OUTDUPL_POINTER_SHAPE_INFO shape{};
	if (FAILED(m_duplication->GetFramePointerShape(static_cast<UINT>(m_shapeBuffer.size()), m_shapeBuffer.data(), &required, &shape))){
		return false;
	}

	const bool monochrome = shape.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME;
	const int width = static_cast<int>(shape.Width);
	const int height = static_cast<int>(monochrome ? shape.Height / 2 : shape.Height);
	if (width <= 0 || height <= 0){
		return false;
	}

	cursor.shapeChanged = true;
	cursor.width = width;
	cursor.height = height;
	cursor.hotX = static_cast<int>(shape.HotSpot.x);
	cursor.hotY = static_cast<int>(shape.HotSpot.y);
	cursor.rgba.assign(static_cast<size_t>(width * height * 4), 0);

	for (int y = 0; y < height; ++y){
		for (int x = 0; x < width; ++x){
			uint8_t* target = &cursor.rgba[static_cast<size_t>((y * width + x) * 4)];

			if (monochrome){
				// AND mask (first half) and XOR mask (second half), 1 bit per pixel.
				const uint8_t bit = static_cast<uint8_t>(0x80 >> (x % 8));
				const bool andBit = (m_shapeBuffer[static_cast<size_t>(y * static_cast<int>(shape.Pitch) + x / 8)] & bit) != 0;
				const bool xorBit = (m_shapeBuffer[static_cast<size_t>((y + height) * static_cast<int>(shape.Pitch) + x / 8)] & bit) != 0;
				if (andBit && !xorBit){
					continue; // transparent
				}
				// Screen inversion (AND=1, XOR=1) can't be shown in a CSS cursor: draw it black.
				const uint8_t value = (!andBit && xorBit) ? 0xFF : 0x00;
				target[0] = value;
				target[1] = value;
				target[2] = value;
				target[3] = 0xFF;
				continue;
			}

			const uint8_t* source = &m_shapeBuffer[static_cast<size_t>(y * static_cast<int>(shape.Pitch) + x * 4)];
			target[0] = source[2];
			target[1] = source[1];
			target[2] = source[0];
			if (shape.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_COLOR){
				target[3] = source[3];
			}
			else{
				// Masked color: mask 0 = opaque color, mask 0xFF = XOR with the screen (approximated).
				const bool xorPixel = source[3] != 0;
				const bool black = source[0] == 0 && source[1] == 0 && source[2] == 0;
				target[3] = (xorPixel && black) ? 0x00 : 0xFF;
			}
		}
	}

	return true;
}

} // namespace desktophost
