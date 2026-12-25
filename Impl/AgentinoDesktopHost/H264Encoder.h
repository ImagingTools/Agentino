#pragma once

#include <d3d11.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace desktophost
{

struct EncodedFrame
{
	std::vector<std::byte> data; ///< H.264 Annex-B access unit.
	bool keyFrame = false;
	int64_t captureQpc = 0;
	double encodeMs = 0;         ///< ProcessInput -> encoded output.
};

/**
	H.264 encoder on Media Foundation.

	Prefers the hardware encoder MFT of the capture adapter (async MFT, D3D11 textures in,
	no copy to system memory). Falls back to the Microsoft software encoder (NV12 read back
	to system memory). Encoded frames are delivered through the callback, from an MF work
	queue thread for the hardware encoder and from the Encode() caller for the software one.

	Low latency settings: CBR, low latency mode, no B frames, very long GOP (key frames
	are produced on demand: new viewer, PLI from the browser).
*/
class H264Encoder
{
public:
	using OutputCallback = std::function<void(EncodedFrame&&)>;

	H264Encoder();
	~H264Encoder();

	bool Init(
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
				std::string& error);
	void Shutdown();

	/// Submits one NV12 frame; returns false if the encoder didn't accept it in time.
	bool Encode(ID3D11Texture2D* nv12, int64_t captureQpc, bool forceKeyFrame);

	/// Applied before the next submitted frame.
	void SetBitrate(uint32_t bitrate);

	std::string Name() const;
	bool IsHardware() const;

	struct State;

private:
	std::shared_ptr<State> m_state;
};

} // namespace desktophost
