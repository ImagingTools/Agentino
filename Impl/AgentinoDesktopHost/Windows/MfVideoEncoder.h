#pragma once

#include "H264Encoder.h"
#include "VideoConverter.h"

#include "../Platform.h"

namespace desktophost
{

/**
	H.264 on Media Foundation for the DXGI capture: the image stays on the graphics card, the
	video processor turns it into NV12 (see VideoConverter) and the encoder of the same adapter
	encodes it (see H264Encoder). Takes no other capture.
*/
class MfVideoEncoder: public IVideoEncoder
{
public:
	/// \param forceSoftware The Microsoft software encoder even where a hardware one is there.
	explicit MfVideoEncoder(bool forceSoftware);

	// reimplemented (IVideoEncoder)
	bool Init(IScreenCapture& capture, const Config& config, FrameHandler handler, std::string& error) override;
	void Shutdown() override;
	bool Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame) override;
	void SetBitrate(uint32_t bitrate) override;
	std::string Name() const override;
	bool IsHardware() const override;

private:
	const bool m_forceSoftware;
	VideoConverter m_converter;
	H264Encoder m_encoder;
};

} // namespace desktophost
