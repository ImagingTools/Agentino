#pragma once

#include "ComPtr.h"

#include "../Platform.h"

#include <d3d11.h>
#include <dxgi1_6.h>

#include <cstdint>
#include <string>
#include <vector>

namespace desktophost
{

/**
	DXGI Desktop Duplication of one output.

	Creates its own D3D11 device on the adapter of the output (video support enabled, so the
	same device also drives the video processor and the hardware encoder). Every new desktop
	image is copied into \ref LatestFrame right away, so the duplication frame is released
	quickly and the rest of the pipeline works on a texture it owns. An encoder that works in
	memory gets the image through a staging texture (\ref LatestCpuFrame).

	Duplication of the logon, lock or UAC screen needs the capture thread on that desktop;
	Open() attaches the thread to the input desktop (see InputDesktop).
*/
class DxgiCapture: public IScreenCapture
{
public:
	// reimplemented (IScreenCapture)
	std::string Name() const override;
	std::vector<OutputDescription> EnumerateOutputs() override;
	OpenResult Open(int monitorIndex, std::string& error) override;
	void Close() override;
	Result Acquire(unsigned timeoutMs, int64_t& presentTicks, CursorUpdate& cursor) override;
	bool HasFrame() const override { return m_hasFrame; }
	int Width() const override { return m_width; }
	int Height() const override { return m_height; }
	Rect DesktopRect() const override { return m_desktopRect; }
	CpuFrame LatestCpuFrame() override;

	ID3D11Device* Device() const { return m_device.Get(); }
	ID3D11DeviceContext* Context() const { return m_context.Get(); }
	ID3D11Texture2D* LatestFrame() const { return m_latestFrame.Get(); }
	LUID AdapterLuid() const { return m_adapterLuid; }

private:
	bool ReadCursorShape(const DXGI_OUTDUPL_FRAME_INFO& frameInfo, CursorUpdate& cursor);
	void Unmap();

	ComPtr<ID3D11Device> m_device;
	ComPtr<ID3D11DeviceContext> m_context;
	ComPtr<IDXGIOutputDuplication> m_duplication;
	ComPtr<ID3D11Texture2D> m_latestFrame;
	ComPtr<ID3D11Texture2D> m_stagingFrame; // created on the first LatestCpuFrame()
	bool m_stagingMapped = false;
	LUID m_adapterLuid{};
	Rect m_desktopRect;
	std::string m_openedDescription; ///< Logged by the last Open().
	int m_width = 0;
	int m_height = 0;
	bool m_hasFrame = false;
	std::vector<uint8_t> m_shapeBuffer;
};

} // namespace desktophost
