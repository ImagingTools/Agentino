#include "MfVideoEncoder.h"

#include "DxgiCapture.h"

namespace desktophost
{

MfVideoEncoder::MfVideoEncoder(bool forceSoftware)
	:m_forceSoftware(forceSoftware)
{
}

bool MfVideoEncoder::Init(IScreenCapture& capture, const Config& config, FrameHandler handler, std::string& error)
{
	auto* dxgi = dynamic_cast<DxgiCapture*>(&capture);
	if (dxgi == nullptr){
		error = "Media Foundation takes only the DXGI capture";
		return false;
	}

	if (!m_converter.Init(dxgi->Device(), dxgi->Context(), dxgi->Width(), dxgi->Height(), config.width, config.height, error)){
		error = "Converter: " + error;
		return false;
	}

	if (!m_encoder.Init(
				dxgi->Device(),
				dxgi->Context(),
				dxgi->AdapterLuid(),
				config.width,
				config.height,
				config.fps,
				config.bitrate,
				config.slices,
				m_forceSoftware,
				std::move(handler),
				error)){
		m_converter.Reset();
		return false;
	}
	return true;
}

void MfVideoEncoder::Shutdown()
{
	m_encoder.Shutdown();
	m_converter.Reset();
}

bool MfVideoEncoder::Encode(IScreenCapture& capture, int64_t captureTicks, bool keyFrame)
{
	auto* dxgi = dynamic_cast<DxgiCapture*>(&capture);
	if (dxgi == nullptr){
		return false;
	}
	ID3D11Texture2D* nv12 = m_converter.Convert(dxgi->LatestFrame());
	return nv12 != nullptr && m_encoder.Encode(nv12, captureTicks, keyFrame);
}

void MfVideoEncoder::SetBitrate(uint32_t bitrate)
{
	m_encoder.SetBitrate(bitrate);
}

std::string MfVideoEncoder::Name() const
{
	return m_encoder.Name();
}

bool MfVideoEncoder::IsHardware() const
{
	return m_encoder.IsHardware();
}

} // namespace desktophost
