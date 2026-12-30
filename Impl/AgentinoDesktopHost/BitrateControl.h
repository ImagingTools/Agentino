#pragma once

#include <cstdint>

namespace desktophost
{

/**
	Steps of the bitrate control of \ref SessionHub, apart so that they can be tested.

	\param current Target bitrate now (bit/s).
	\param receivedKbps Rate the most congested viewer received in its last report.
	\param sendingKbps Rate the encoder produced in the last second.
	\param loss Share of lost and NACKed packets reported by that viewer.

	Congestion (queue over 40 ms or loss over 10%): the target becomes 0.85 x the received rate,
	as in GCC, while the encoder fills the target. A sender producing far less than its target
	(static screen) is application limited: what the viewer received is what there was to send,
	not what the link carries, so the target is cut by 30% at most per step instead. Otherwise
	one key frame after a still screen (a short queue spike) would cut the target to the minimum.
*/
uint32_t DecreasedBitrate(uint32_t current, double receivedKbps, double sendingKbps, double loss, uint32_t minBitrate, uint32_t maxBitrate);

/**
	One probe step up (once a second). Below half of \p recoveryBitrate (the target before the
	last decrease, 0 if none) the target grows by 25% per step: back to that rate in seconds, not
	in minutes. Above it by 5% per step, as before.
*/
uint32_t IncreasedBitrate(uint32_t current, uint32_t recoveryBitrate, uint32_t maxBitrate);

} // namespace desktophost
