#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace desktophost
{

/// Appends one NAL unit with a 4-byte start code (Annex-B), as the viewer takes H.264.
void AppendAnnexBNal(std::vector<std::byte>& data, const uint8_t* nal, size_t size);

/**
	Appends the NAL units of an AVCC sample (each with its big-endian length of \p lengthSize
	bytes before it, as VideoToolbox gives them) with start codes instead. Empty units are left out.
	\return False if the sample does not end where its last unit ends; the complete units before
	that are appended.
*/
bool AppendAvccAsAnnexB(std::vector<std::byte>& data, const uint8_t* avcc, size_t size, int lengthSize);

} // namespace desktophost
