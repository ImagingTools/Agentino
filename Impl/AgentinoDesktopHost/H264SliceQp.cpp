#include "H264SliceQp.h"

namespace desktophost
{

namespace
{

/// Bits of an RBSP; reading past the end sets the error flag and gives zeros.
class BitReader
{
public:
	explicit BitReader(const std::vector<uint8_t>& data): m_data(data) {}

	bool Failed() const { return m_failed; }

	uint32_t Bits(int count)
	{
		uint32_t value = 0;
		for (int i = 0; i < count; ++i){
			value = (value << 1) | Bit();
		}
		return value;
	}

	uint32_t Bit()
	{
		if (m_position >= m_data.size() * 8){
			m_failed = true;
			return 0;
		}
		const uint32_t bit = (m_data[m_position / 8] >> (7 - m_position % 8)) & 1u;
		++m_position;
		return bit;
	}

	uint32_t Ue()
	{
		int zeros = 0;
		while (Bit() == 0){
			if (m_failed || ++zeros > 31){
				m_failed = true;
				return 0;
			}
		}
		return ((1u << zeros) - 1u) + Bits(zeros);
	}

	int32_t Se()
	{
		const uint32_t code = Ue();
		const auto magnitude = static_cast<int32_t>((code + 1) / 2);
		return (code & 1u) != 0 ? magnitude : -magnitude;
	}

private:
	const std::vector<uint8_t>& m_data;
	size_t m_position = 0;
	bool m_failed = false;
};

/// Payload of a NAL unit without its header byte and without the emulation prevention bytes.
std::vector<uint8_t> ToRbsp(const uint8_t* nal, size_t size)
{
	std::vector<uint8_t> rbsp;
	rbsp.reserve(size);
	int zeros = 0;
	for (size_t i = 1; i < size; ++i){
		if (zeros >= 2 && nal[i] == 3){
			zeros = 0;
			continue;
		}
		zeros = nal[i] == 0 ? zeros + 1 : 0;
		rbsp.push_back(nal[i]);
	}
	return rbsp;
}

void SkipScalingList(BitReader& reader, int size)
{
	int last = 8;
	int next = 8;
	for (int i = 0; i < size; ++i){
		if (next != 0){
			next = (last + reader.Se() + 256) % 256;
		}
		last = next == 0 ? last : next;
	}
}

bool HasChromaFormat(uint32_t profileIdc)
{
	switch (profileIdc){
		case 100: case 110: case 122: case 244: case 44: case 83: case 86:
		case 118: case 128: case 138: case 139: case 134: case 135:
			return true;
		default:
			return false;
	}
}

} // namespace

int H264SliceQp::FrameQp(const std::vector<std::byte>& annexB)
{
	const auto* data = reinterpret_cast<const uint8_t*>(annexB.data());
	const size_t size = annexB.size();

	int qpSum = 0;
	int slices = 0;
	size_t i = 0;
	while (i + 3 <= size){
		// Start code 00 00 01 (a 4-byte one ends the same way)
		if (!(data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1)){
			++i;
			continue;
		}
		const size_t begin = i + 3;
		size_t end = begin;
		while (end + 3 <= size && !(data[end] == 0 && data[end + 1] == 0 && (data[end + 2] == 1 || (data[end + 2] == 0 && end + 3 < size && data[end + 3] == 1)))){
			++end;
		}
		if (end + 3 > size){
			end = size;
		}
		i = end;
		if (begin >= end){
			continue;
		}

		const int nalRefIdc = (data[begin] >> 5) & 3;
		const int nalType = data[begin] & 0x1f;
		if (nalType != 1 && nalType != 5 && nalType != 7 && nalType != 8){
			continue;
		}
		// A slice header fits in its first bytes; the parameter sets are short
		const size_t length = (nalType == 1 || nalType == 5) && end - begin > 96 ? 96 : end - begin;
		const std::vector<uint8_t> rbsp = ToRbsp(data + begin, length);
		if (nalType == 7){
			ParseSps(rbsp);
		}
		else if (nalType == 8){
			ParsePps(rbsp);
		}
		else{
			const int qp = ParseSliceQp(rbsp, nalRefIdc, nalType);
			if (qp >= 0){
				qpSum += qp;
				++slices;
			}
		}
	}
	return slices > 0 ? (qpSum + slices / 2) / slices : -1;
}

bool H264SliceQp::ParseSps(const std::vector<uint8_t>& rbsp)
{
	BitReader reader(rbsp);
	Sps sps;
	const uint32_t profileIdc = reader.Bits(8);
	reader.Bits(16); // constraint flags, level
	const uint32_t id = reader.Ue();
	if (HasChromaFormat(profileIdc)){
		const uint32_t chromaFormatIdc = reader.Ue();
		if (chromaFormatIdc == 3){
			sps.separateColourPlane = reader.Bit() != 0;
		}
		reader.Ue(); // bit_depth_luma_minus8
		reader.Ue(); // bit_depth_chroma_minus8
		reader.Bit(); // qpprime_y_zero_transform_bypass_flag
		if (reader.Bit() != 0){ // seq_scaling_matrix_present_flag
			const int lists = chromaFormatIdc == 3 ? 12 : 8;
			for (int list = 0; list < lists; ++list){
				if (reader.Bit() != 0){
					SkipScalingList(reader, list < 6 ? 16 : 64);
				}
			}
		}
	}
	sps.log2MaxFrameNum = static_cast<int>(reader.Ue()) + 4;
	sps.pocType = static_cast<int>(reader.Ue());
	if (sps.pocType == 0){
		sps.log2MaxPocLsb = static_cast<int>(reader.Ue()) + 4;
	}
	else if (sps.pocType == 1){
		sps.deltaPicOrderAlwaysZero = reader.Bit() != 0;
		reader.Se(); // offset_for_non_ref_pic
		reader.Se(); // offset_for_top_to_bottom_field
		const uint32_t cycle = reader.Ue();
		for (uint32_t n = 0; n < cycle && !reader.Failed(); ++n){
			reader.Se();
		}
	}
	reader.Ue(); // max_num_ref_frames
	reader.Bit(); // gaps_in_frame_num_value_allowed_flag
	reader.Ue(); // pic_width_in_mbs_minus1
	reader.Ue(); // pic_height_in_map_units_minus1
	sps.frameMbsOnly = reader.Bit() != 0;

	if (reader.Failed() || id > 31 || sps.log2MaxFrameNum > 16 || sps.log2MaxPocLsb > 16){
		return false;
	}
	m_sps[static_cast<int>(id)] = sps;
	return true;
}

bool H264SliceQp::ParsePps(const std::vector<uint8_t>& rbsp)
{
	BitReader reader(rbsp);
	Pps pps;
	const uint32_t id = reader.Ue();
	pps.spsId = static_cast<int>(reader.Ue());
	pps.cabac = reader.Bit() != 0;
	pps.bottomFieldPicOrderPresent = reader.Bit() != 0;
	if (reader.Ue() != 0){ // num_slice_groups_minus1
		m_pps.erase(static_cast<int>(id));
		return false;
	}
	pps.numRefIdxL0Default = static_cast<int>(reader.Ue()) + 1;
	pps.numRefIdxL1Default = static_cast<int>(reader.Ue()) + 1;
	pps.weightedPred = reader.Bit() != 0;
	pps.weightedBipredIdc = static_cast<int>(reader.Bits(2));
	pps.picInitQp = 26 + reader.Se();
	reader.Se(); // pic_init_qs_minus26
	reader.Se(); // chroma_qp_index_offset
	reader.Bit(); // deblocking_filter_control_present_flag
	reader.Bit(); // constrained_intra_pred_flag
	pps.redundantPicCntPresent = reader.Bit() != 0;

	if (reader.Failed() || id > 255){
		return false;
	}
	m_pps[static_cast<int>(id)] = pps;
	return true;
}

int H264SliceQp::ParseSliceQp(const std::vector<uint8_t>& rbsp, int nalRefIdc, int nalType) const
{
	BitReader reader(rbsp);
	reader.Ue(); // first_mb_in_slice
	const uint32_t sliceType = reader.Ue() % 5;
	const uint32_t ppsId = reader.Ue();
	const auto ppsIt = m_pps.find(static_cast<int>(ppsId));
	if (reader.Failed() || ppsIt == m_pps.end()){
		return -1;
	}
	const Pps& pps = ppsIt->second;
	const auto spsIt = m_sps.find(pps.spsId);
	if (spsIt == m_sps.end()){
		return -1;
	}
	const Sps& sps = spsIt->second;

	const bool isP = sliceType == 0 || sliceType == 3; // P, SP
	const bool isB = sliceType == 1;
	const bool isI = sliceType == 2 || sliceType == 4; // I, SI

	if (sps.separateColourPlane){
		reader.Bits(2); // colour_plane_id
	}
	reader.Bits(sps.log2MaxFrameNum); // frame_num
	bool fieldPic = false;
	if (!sps.frameMbsOnly){
		fieldPic = reader.Bit() != 0;
		if (fieldPic){
			reader.Bit(); // bottom_field_flag
		}
	}
	if (nalType == 5){
		reader.Ue(); // idr_pic_id
	}
	if (sps.pocType == 0){
		reader.Bits(sps.log2MaxPocLsb);
		if (pps.bottomFieldPicOrderPresent && !fieldPic){
			reader.Se(); // delta_pic_order_cnt_bottom
		}
	}
	else if (sps.pocType == 1 && !sps.deltaPicOrderAlwaysZero){
		reader.Se();
		if (pps.bottomFieldPicOrderPresent && !fieldPic){
			reader.Se();
		}
	}
	if (pps.redundantPicCntPresent){
		reader.Ue();
	}
	if (isB){
		reader.Bit(); // direct_spatial_mv_pred_flag
	}
	if (isP || isB){
		if (reader.Bit() != 0){ // num_ref_idx_active_override_flag
			reader.Ue();
			if (isB){
				reader.Ue();
			}
		}
	}
	// ref_pic_list_modification
	for (int list = 0; list < (isB ? 2 : (isI ? 0 : 1)); ++list){
		if (reader.Bit() != 0){
			for (int n = 0; n < 64; ++n){
				const uint32_t idc = reader.Ue();
				if (idc == 3 || reader.Failed()){
					break;
				}
				reader.Ue(); // abs_diff_pic_num_minus1 or long_term_pic_num
			}
		}
	}
	if ((pps.weightedPred && isP) || (pps.weightedBipredIdc == 1 && isB)){
		return -1; // pred_weight_table: not needed by the encoders used
	}
	if (nalRefIdc != 0){
		// dec_ref_pic_marking
		if (nalType == 5){
			reader.Bit(); // no_output_of_prior_pics_flag
			reader.Bit(); // long_term_reference_flag
		}
		else if (reader.Bit() != 0){ // adaptive_ref_pic_marking_mode_flag
			for (int n = 0; n < 64; ++n){
				const uint32_t operation = reader.Ue();
				if (operation == 0 || reader.Failed()){
					break;
				}
				if (operation == 1 || operation == 3){
					reader.Ue(); // difference_of_pic_nums_minus1
				}
				if (operation == 2){
					reader.Ue(); // long_term_pic_num
				}
				if (operation == 3 || operation == 6){
					reader.Ue(); // long_term_frame_idx
				}
				if (operation == 4){
					reader.Ue(); // max_long_term_frame_idx_plus1
				}
			}
		}
	}
	if (pps.cabac && !isI){
		reader.Ue(); // cabac_init_idc
	}
	const int qp = pps.picInitQp + reader.Se();
	if (reader.Failed() || qp < 0 || qp > 51){
		return -1;
	}
	return qp;
}

} // namespace desktophost
