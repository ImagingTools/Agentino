#pragma once

#include <cstdint>

namespace desktophost
{

/**
	Time helpers. All latency numbers are based on one wall clock (Unix epoch, ms),
	so that the viewer can compare the host capture time with its own display time after
	compensating the clock offset measured by ping/pong.

	Ticks are the monotonic clock of the platform: QueryPerformanceCounter on Windows (the
	present times of DXGI Desktop Duplication are in it), CLOCK_MONOTONIC in nanoseconds elsewhere.
*/
namespace clock
{

void Init();

int64_t TicksNow();
double TicksToMs(int64_t ticksDelta);

/// Wall clock (Unix epoch, milliseconds with fraction) of a tick value.
double WallMsFromTicks(int64_t ticks);
double WallNowMs();

/// NTP 64-bit timestamp (abs-capture-time RTP header extension) of a wall clock value.
uint64_t NtpFromWallMs(double wallMs);

} // namespace clock

} // namespace desktophost
