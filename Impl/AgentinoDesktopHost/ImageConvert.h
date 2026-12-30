#pragma once

#include "Platform.h"

#include <cstdint>
#include <vector>

namespace desktophost
{

/// Planar YUV 4:2:0 image (I420): the input of the software encoders.
class I420Image
{
public:
	/// \p width and \p height are even.
	void Resize(int width, int height);

	int Width() const { return m_width; }
	int Height() const { return m_height; }
	uint8_t* Y() { return m_data.data(); }
	uint8_t* U() { return m_data.data() + static_cast<size_t>(m_width) * m_height; }
	uint8_t* V() { return U() + static_cast<size_t>(m_width / 2) * (m_height / 2); }
	int YStride() const { return m_width; }
	int UvStride() const { return m_width / 2; }

private:
	int m_width = 0;
	int m_height = 0;
	std::vector<uint8_t> m_data;
};

/**
	Converts the screen image to \p target (BT.601, limited range: what the browsers assume for
	H.264 without color information). A source larger than \p target is scaled down by area
	averaging; one extra column or row (odd sizes) is cut off instead.
	\param scratch Buffer of the scaled image, kept between calls.
*/
void ConvertToI420(const CpuFrame& source, I420Image& target, std::vector<uint8_t>& scratch);

/// Scales a BGRX image to \p width x \p height by area averaging (downscale) or the nearest pixel (upscale).
void ScaleBgra(const CpuFrame& source, int width, int height, std::vector<uint8_t>& target);

} // namespace desktophost
