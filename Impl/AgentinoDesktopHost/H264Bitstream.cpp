#include "H264Bitstream.h"

#include <iterator>

namespace desktophost
{

namespace
{

constexpr std::byte StartCode[] = {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{1}};

} // namespace

void AppendAnnexBNal(std::vector<std::byte>& data, const uint8_t* nal, size_t size)
{
	data.insert(data.end(), std::begin(StartCode), std::end(StartCode));
	const auto* bytes = reinterpret_cast<const std::byte*>(nal);
	data.insert(data.end(), bytes, bytes + size);
}

bool AppendAvccAsAnnexB(std::vector<std::byte>& data, const uint8_t* avcc, size_t size, int lengthSize)
{
	if (lengthSize < 1 || lengthSize > 4 || (avcc == nullptr && size > 0)){
		return false;
	}
	const auto prefix = static_cast<size_t>(lengthSize);
	size_t offset = 0;
	while (offset < size){
		if (size - offset < prefix){
			return false;
		}
		size_t length = 0;
		for (size_t i = 0; i < prefix; ++i){
			length = (length << 8) | avcc[offset + i];
		}
		offset += prefix;
		if (length > size - offset){
			return false;
		}
		if (length > 0){
			AppendAnnexBNal(data, avcc + offset, length);
		}
		offset += length;
	}
	return true;
}

} // namespace desktophost
