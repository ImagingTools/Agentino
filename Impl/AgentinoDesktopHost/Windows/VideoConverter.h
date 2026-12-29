#pragma once

#include "ComPtr.h"

#include <d3d11.h>

#include <string>
#include <vector>

namespace desktophost
{

/**
	BGRA -> NV12 (BT.709, limited range) conversion and scaling on the GPU with the
	D3D11 video processor. Output textures come from a small ring, because the
	hardware encoder may still read a texture while the next frame is converted.
*/
class VideoConverter
{
public:
	bool Init(ID3D11Device* device, ID3D11DeviceContext* context, int inputWidth, int inputHeight, int outputWidth, int outputHeight, std::string& error);
	void Reset();

	/// Converts \p bgra (inputWidth x inputHeight) into the next ring texture and returns it.
	ID3D11Texture2D* Convert(ID3D11Texture2D* bgra);

	int OutputWidth() const { return m_outputWidth; }
	int OutputHeight() const { return m_outputHeight; }

private:
	static constexpr int RingSize = 8;

	ComPtr<ID3D11VideoDevice> m_videoDevice;
	ComPtr<ID3D11VideoContext> m_videoContext;
	ComPtr<ID3D11VideoProcessorEnumerator> m_enumerator;
	ComPtr<ID3D11VideoProcessor> m_processor;

	ComPtr<ID3D11Texture2D> m_inputTexture;
	ComPtr<ID3D11VideoProcessorInputView> m_inputView;

	std::vector<ComPtr<ID3D11Texture2D>> m_outputTextures;
	std::vector<ComPtr<ID3D11VideoProcessorOutputView>> m_outputViews;
	int m_nextOutput = 0;
	int m_outputWidth = 0;
	int m_outputHeight = 0;
};

} // namespace desktophost
