#include "VideoConverter.h"

#include "../Log.h"

#include <format>

namespace desktophost
{

bool VideoConverter::Init(ID3D11Device* device, ID3D11DeviceContext* context, int inputWidth, int inputHeight, int outputWidth, int outputHeight, std::string& error)
{
	Reset();

	HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&m_videoDevice));
	if (SUCCEEDED(hr)){
		hr = context->QueryInterface(IID_PPV_ARGS(&m_videoContext));
	}
	if (FAILED(hr)){
		error = std::format("D3D11 video interfaces unavailable: {}", HrToString(hr));
		return false;
	}

	D3D11_VIDEO_PROCESSOR_CONTENT_DESC contentDescription{};
	contentDescription.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
	contentDescription.InputWidth = static_cast<UINT>(inputWidth);
	contentDescription.InputHeight = static_cast<UINT>(inputHeight);
	contentDescription.OutputWidth = static_cast<UINT>(outputWidth);
	contentDescription.OutputHeight = static_cast<UINT>(outputHeight);
	contentDescription.InputFrameRate = {60, 1};
	contentDescription.OutputFrameRate = {60, 1};
	contentDescription.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;

	hr = m_videoDevice->CreateVideoProcessorEnumerator(&contentDescription, &m_enumerator);
	if (SUCCEEDED(hr)){
		hr = m_videoDevice->CreateVideoProcessor(m_enumerator.Get(), 0, &m_processor);
	}
	if (FAILED(hr)){
		error = std::format("Video processor creation failed: {}", HrToString(hr));
		Reset();
		return false;
	}

	UINT formatSupport = 0;
	m_enumerator->CheckVideoProcessorFormat(DXGI_FORMAT_NV12, &formatSupport);
	if ((formatSupport & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_OUTPUT) == 0){
		error = "Video processor can't output NV12";
		Reset();
		return false;
	}

	D3D11_TEXTURE2D_DESC outputDescription{};
	outputDescription.Width = static_cast<UINT>(outputWidth);
	outputDescription.Height = static_cast<UINT>(outputHeight);
	outputDescription.MipLevels = 1;
	outputDescription.ArraySize = 1;
	outputDescription.Format = DXGI_FORMAT_NV12;
	outputDescription.SampleDesc.Count = 1;
	outputDescription.Usage = D3D11_USAGE_DEFAULT;
	outputDescription.BindFlags = D3D11_BIND_RENDER_TARGET;

	D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC outputViewDescription{};
	outputViewDescription.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;

	for (int i = 0; i < RingSize; ++i){
		ComPtr<ID3D11Texture2D> texture;
		ComPtr<ID3D11VideoProcessorOutputView> view;
		hr = device->CreateTexture2D(&outputDescription, nullptr, &texture);
		if (SUCCEEDED(hr)){
			hr = m_videoDevice->CreateVideoProcessorOutputView(texture.Get(), m_enumerator.Get(), &outputViewDescription, &view);
		}
		if (FAILED(hr)){
			error = std::format("NV12 output creation failed: {}", HrToString(hr));
			Reset();
			return false;
		}
		m_outputTextures.push_back(texture);
		m_outputViews.push_back(view);
	}

	// Desktop RGB is full range; the encoder signals BT.709 limited range in the VUI.
	D3D11_VIDEO_PROCESSOR_COLOR_SPACE inputColorSpace{};
	inputColorSpace.RGB_Range = 0; // 0-255
	m_videoContext->VideoProcessorSetStreamColorSpace(m_processor.Get(), 0, &inputColorSpace);

	D3D11_VIDEO_PROCESSOR_COLOR_SPACE outputColorSpace{};
	outputColorSpace.YCbCr_Matrix = 1; // BT.709
	outputColorSpace.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
	m_videoContext->VideoProcessorSetOutputColorSpace(m_processor.Get(), &outputColorSpace);

	m_videoContext->VideoProcessorSetStreamFrameFormat(m_processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
	m_videoContext->VideoProcessorSetStreamAutoProcessingMode(m_processor.Get(), 0, FALSE);

	const RECT sourceRect{0, 0, inputWidth, inputHeight};
	const RECT targetRect{0, 0, outputWidth, outputHeight};
	m_videoContext->VideoProcessorSetStreamSourceRect(m_processor.Get(), 0, TRUE, &sourceRect);
	m_videoContext->VideoProcessorSetStreamDestRect(m_processor.Get(), 0, TRUE, &targetRect);
	m_videoContext->VideoProcessorSetOutputTargetRect(m_processor.Get(), TRUE, &targetRect);

	m_outputWidth = outputWidth;
	m_outputHeight = outputHeight;
	m_nextOutput = 0;
	return true;
}

void VideoConverter::Reset()
{
	m_outputViews.clear();
	m_outputTextures.clear();
	m_inputView.Reset();
	m_inputTexture.Reset();
	m_processor.Reset();
	m_enumerator.Reset();
	m_videoContext.Reset();
	m_videoDevice.Reset();
	m_outputWidth = 0;
	m_outputHeight = 0;
}

ID3D11Texture2D* VideoConverter::Convert(ID3D11Texture2D* bgra)
{
	if (!m_processor){
		return nullptr;
	}

	// The capture keeps one BGRA texture for its lifetime: the view is created once.
	if (bgra != m_inputTexture.Get()){
		m_inputView.Reset();
		m_inputTexture = bgra;
		D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC inputViewDescription{};
		inputViewDescription.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
		const HRESULT viewHr = m_videoDevice->CreateVideoProcessorInputView(bgra, m_enumerator.Get(), &inputViewDescription, &m_inputView);
		if (FAILED(viewHr)){
			Log("CreateVideoProcessorInputView failed: {}", HrToString(viewHr));
			m_inputTexture.Reset();
			return nullptr;
		}
	}

	const int index = m_nextOutput;
	m_nextOutput = (m_nextOutput + 1) % RingSize;

	D3D11_VIDEO_PROCESSOR_STREAM stream{};
	stream.Enable = TRUE;
	stream.pInputSurface = m_inputView.Get();

	const HRESULT hr = m_videoContext->VideoProcessorBlt(m_processor.Get(), m_outputViews[static_cast<size_t>(index)].Get(), 0, 1, &stream);
	if (FAILED(hr)){
		Log("VideoProcessorBlt failed: {}", HrToString(hr));
		return nullptr;
	}

	return m_outputTextures[static_cast<size_t>(index)].Get();
}

} // namespace desktophost
