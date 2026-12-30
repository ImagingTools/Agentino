#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace desktophost
{

/**
	QP of the encoded frames, read from the H.264 stream itself: any encoder, no encoder API.

	Keeps the parameter sets (SPS, PPS) of the stream and reads the slice headers up to
	slice_qp_delta: QP = 26 + pic_init_qp_minus26 + slice_qp_delta. The QP of a frame is the mean
	of its slices. Macroblocks may differ by mb_qp_delta; the slice QP is the base the rate control
	chose, enough to tell a blurred frame (high QP) from a sharp one.

	Not supported (the frame gives -1): slice groups, weighted prediction, slices before their
	parameter sets.
*/
class H264SliceQp
{
public:
	/// QP of the frame \p annexB (all its NAL units), -1 if no slice could be read.
	int FrameQp(const std::vector<std::byte>& annexB);

private:
	struct Sps
	{
		bool separateColourPlane = false;
		int log2MaxFrameNum = 4;
		int pocType = 0;
		int log2MaxPocLsb = 4;
		bool deltaPicOrderAlwaysZero = false;
		bool frameMbsOnly = true;
	};
	struct Pps
	{
		int spsId = 0;
		bool cabac = false;
		bool bottomFieldPicOrderPresent = false;
		int numRefIdxL0Default = 1;
		int numRefIdxL1Default = 1;
		bool weightedPred = false;
		int weightedBipredIdc = 0;
		int picInitQp = 26;
		bool redundantPicCntPresent = false;
	};

	bool ParseSps(const std::vector<uint8_t>& rbsp);
	bool ParsePps(const std::vector<uint8_t>& rbsp);
	/// QP of one slice, -1 if not readable.
	int ParseSliceQp(const std::vector<uint8_t>& rbsp, int nalRefIdc, int nalType) const;

	std::map<int, Sps> m_sps;
	std::map<int, Pps> m_pps;
};

} // namespace desktophost
