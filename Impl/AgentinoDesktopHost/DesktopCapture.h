#pragma once

#include "ComPtr.h"

#include <d3d11.h>
#include <dxgi1_6.h>

#include <cstdint>
#include <string>
#include <vector>

namespace desktophost
{

struct CursorUpdate
{
	bool positionChanged = false;
	bool visible = false;
	int x = 0; ///< Relative to the captured output, physical pixels.
	int y = 0;

	bool shapeChanged = false;
	int width = 0;
	int height = 0;
	int hotX = 0;
	int hotY = 0;
	std::vector<uint8_t> rgba;
};

struct OutputDescription
{
	std::wstring adapterName;
	std::wstring deviceName;
	RECT desktopRect{};
	bool primary = false; ///< The output at the origin of the virtual desktop.
};

/**
	DXGI Desktop Duplication of one output.

	Creates its own D3D11 device on the adapter of the output (video support enabled, so the
	same device also drives the video processor and the hardware encoder). Every new desktop
	image is copied into \ref LatestFrame right away, so the duplication frame is released
	quickly and the rest of the pipeline works on a texture it owns.
*/
class DesktopCapture
{
public:
	enum class Result
	{
		NewFrame,   ///< LatestFrame() holds a new image.
		NoNewFrame, ///< Only the cursor changed, or timeout.
		AccessLost, ///< Mode change, desktop switch (UAC, lock): Open() again.
		Error
	};

	static std::vector<OutputDescription> EnumerateOutputs();

	bool Open(int monitorIndex, std::string& error);
	void Close();

	Result Acquire(unsigned timeoutMs, int64_t& presentQpc, CursorUpdate& cursor);

	ID3D11Device* Device() const { return m_device.Get(); }
	ID3D11DeviceContext* Context() const { return m_context.Get(); }
	ID3D11Texture2D* LatestFrame() const { return m_latestFrame.Get(); }
	LUID AdapterLuid() const { return m_adapterLuid; }
	RECT DesktopRect() const { return m_desktopRect; }
	int Width() const { return m_width; }
	int Height() const { return m_height; }
	bool HasFrame() const { return m_hasFrame; }

private:
	bool ReadCursorShape(const DXGI_OUTDUPL_FRAME_INFO& frameInfo, CursorUpdate& cursor);

	ComPtr<ID3D11Device> m_device;
	ComPtr<ID3D11DeviceContext> m_context;
	ComPtr<IDXGIOutputDuplication> m_duplication;
	ComPtr<ID3D11Texture2D> m_latestFrame;
	LUID m_adapterLuid{};
	RECT m_desktopRect{};
	int m_width = 0;
	int m_height = 0;
	bool m_hasFrame = false;
	std::vector<uint8_t> m_shapeBuffer;
};

} // namespace desktophost
