#include "BitrateControl.h"

#include <algorithm>

namespace desktophost
{

namespace
{

/// The encoder produced less than this share of the target: application limited.
constexpr double ApplicationLimitedShare = 0.5;
/// Largest cut of one step while application limited.
constexpr double ApplicationLimitedCut = 0.7;
constexpr double FastIncrease = 1.25;
constexpr double SlowIncrease = 1.05;

} // namespace

uint32_t DecreasedBitrate(uint32_t current, double receivedKbps, double sendingKbps, double loss, uint32_t minBitrate, uint32_t maxBitrate)
{
	const double delivered = receivedKbps * 1000.0 * (1.0 - std::min(loss, 0.5));
	double proposal = delivered > 0 ? delivered * 0.85 : current * ApplicationLimitedCut;
	if (sendingKbps * 1000.0 < current * ApplicationLimitedShare){
		proposal = std::max(proposal, current * ApplicationLimitedCut);
	}

	const double target = std::clamp(proposal, static_cast<double>(minBitrate), static_cast<double>(maxBitrate));

	return std::min(current, static_cast<uint32_t>(target));
}

uint32_t IncreasedBitrate(uint32_t current, uint32_t recoveryBitrate, uint32_t maxBitrate)
{
	const double factor = current < recoveryBitrate / 2 ? FastIncrease : SlowIncrease;

	return static_cast<uint32_t>(std::min<double>(current * factor + 1000, maxBitrate));
}

} // namespace desktophost
