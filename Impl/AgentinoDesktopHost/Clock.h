#pragma once

#include <cstdint>

namespace desktophost
{

/**
	Time helpers. All latency numbers are based on one wall clock (Unix epoch, ms),
	so that the viewer can compare the host capture time with its own display time after
	compensating the clock offset measured by ping/pong.
*/
namespace clock
{

void Init();

int64_t QpcNow();
double QpcToMs(int64_t qpcDelta);

/// Wall clock (Unix epoch, milliseconds with fraction) of a QPC value.
double WallMsFromQpc(int64_t qpc);
double WallNowMs();

/// NTP 64-bit timestamp (abs-capture-time RTP header extension) of a wall clock value.
uint64_t NtpFromWallMs(double wallMs);

} // namespace clock

} // namespace desktophost
