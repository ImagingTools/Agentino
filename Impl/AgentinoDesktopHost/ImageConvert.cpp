#include "ImageConvert.h"

#include <algorithm>

namespace desktophost
{

namespace
{

/// Source pixels [first, last) that make up each target pixel along one axis.
struct Span
{
	int first = 0;
	int last = 0;
};

std::vector<Span> Spans(int sourceSize, int targetSize)
{
	std::vector<Span> result(static_cast<size_t>(targetSize));
	for (int i = 0; i < targetSize; ++i){
		Span& span = result[static_cast<size_t>(i)];
		span.first = static_cast<int>(static_cast<int64_t>(i) * sourceSize / targetSize);
		span.last = static_cast<int>(static_cast<int64_t>(i + 1) * sourceSize / targetSize);
		span.last = std::clamp(span.last, span.first + 1, sourceSize);
	}
	return result;
}

inline uint8_t ClampByte(int value)
{
	return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

inline uint8_t Luma(int r, int g, int b)
{
	return ClampByte(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
}

} // namespace

void I420Image::Resize(int width, int height)
{
	m_width = width;
	m_height = height;
	m_data.resize(static_cast<size_t>(width) * height * 3 / 2);
}

void ScaleBgra(const CpuFrame& source, int width, int height, std::vector<uint8_t>& target)
{
	target.resize(static_cast<size_t>(width) * height * 4);
	const std::vector<Span> columns = Spans(source.width, width);
	const std::vector<Span> rows = Spans(source.height, height);

	for (int y = 0; y < height; ++y){
		const Span& row = rows[static_cast<size_t>(y)];
		uint8_t* out = &target[static_cast<size_t>(y) * width * 4];
		for (int x = 0; x < width; ++x){
			const Span& column = columns[static_cast<size_t>(x)];
			unsigned sum[3] = {};
			for (int sy = row.first; sy < row.last; ++sy){
				const uint8_t* in = source.data + static_cast<size_t>(sy) * source.stride + static_cast<size_t>(column.first) * 4;
				for (int sx = column.first; sx < column.last; ++sx, in += 4){
					sum[0] += in[0];
					sum[1] += in[1];
					sum[2] += in[2];
				}
			}
			const unsigned count = static_cast<unsigned>((row.last - row.first) * (column.last - column.first));
			out[0] = static_cast<uint8_t>((sum[0] + count / 2) / count);
			out[1] = static_cast<uint8_t>((sum[1] + count / 2) / count);
			out[2] = static_cast<uint8_t>((sum[2] + count / 2) / count);
			out[3] = 0xFF;
			out += 4;
		}
	}
}

void ConvertToI420(const CpuFrame& source, I420Image& target, std::vector<uint8_t>& scratch)
{
	const int width = target.Width();
	const int height = target.Height();

	const uint8_t* pixels = source.data;
	int stride = source.stride;
	const bool crop = source.width - width >= 0 && source.width - width <= 1 && source.height - height >= 0 && source.height - height <= 1;
	if (!crop){
		ScaleBgra(source, width, height, scratch);
		pixels = scratch.data();
		stride = width * 4;
	}

	uint8_t* yPlane = target.Y();
	uint8_t* uPlane = target.U();
	uint8_t* vPlane = target.V();
	const int yStride = target.YStride();
	const int uvStride = target.UvStride();

	for (int y = 0; y < height; y += 2){
		const uint8_t* top = pixels + static_cast<size_t>(y) * stride;
		const uint8_t* bottom = top + stride;
		uint8_t* yTop = yPlane + static_cast<size_t>(y) * yStride;
		uint8_t* yBottom = yTop + yStride;
		uint8_t* u = uPlane + static_cast<size_t>(y / 2) * uvStride;
		uint8_t* v = vPlane + static_cast<size_t>(y / 2) * uvStride;

		for (int x = 0; x < width; x += 2){
			const uint8_t* p0 = top + x * 4;
			const uint8_t* p1 = p0 + 4;
			const uint8_t* p2 = bottom + x * 4;
			const uint8_t* p3 = p2 + 4;

			yTop[x] = Luma(p0[2], p0[1], p0[0]);
			yTop[x + 1] = Luma(p1[2], p1[1], p1[0]);
			yBottom[x] = Luma(p2[2], p2[1], p2[0]);
			yBottom[x + 1] = Luma(p3[2], p3[1], p3[0]);

			const int b = (p0[0] + p1[0] + p2[0] + p3[0] + 2) >> 2;
			const int g = (p0[1] + p1[1] + p2[1] + p3[1] + 2) >> 2;
			const int r = (p0[2] + p1[2] + p2[2] + p3[2] + 2) >> 2;
			u[x / 2] = ClampByte(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
			v[x / 2] = ClampByte(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
		}
	}
}

} // namespace desktophost
