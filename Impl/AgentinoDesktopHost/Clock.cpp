#include "Clock.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

#include <climits>

namespace desktophost::clock
{

namespace
{

int64_t s_ticksPerSecond = 1;
int64_t s_ticksBase = 0;
double s_wallBaseMs = 0;

double PreciseWallMs()
{
#if defined(_WIN32)
	FILETIME fileTime;
	GetSystemTimePreciseAsFileTime(&fileTime);
	ULARGE_INTEGER value;
	value.LowPart = fileTime.dwLowDateTime;
	value.HighPart = fileTime.dwHighDateTime;
	// 100 ns ticks since 1601-01-01 -> ms since 1970-01-01
	return static_cast<double>(value.QuadPart - 116444736000000000ULL) / 10000.0;
#else
	timespec now{};
	clock_gettime(CLOCK_REALTIME, &now);
	return static_cast<double>(now.tv_sec) * 1000.0 + static_cast<double>(now.tv_nsec) / 1e6;
#endif
}

} // namespace

void Init()
{
#if defined(_WIN32)
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	s_ticksPerSecond = frequency.QuadPart;
#else
	s_ticksPerSecond = 1'000'000'000;
#endif
	// Take the pair whose tick read is the tightest around the wall clock read.
	int64_t bestSpan = INT64_MAX;
	for (int i = 0; i < 10; ++i){
		const int64_t before = TicksNow();
		const double wall = PreciseWallMs();
		const int64_t after = TicksNow();
		if (after - before < bestSpan){
			bestSpan = after - before;
			s_ticksBase = before + (after - before) / 2;
			s_wallBaseMs = wall;
		}
	}
}

int64_t TicksNow()
{
#if defined(_WIN32)
	LARGE_INTEGER counter;
	QueryPerformanceCounter(&counter);
	return counter.QuadPart;
#else
	timespec now{};
	clock_gettime(CLOCK_MONOTONIC, &now);
	return static_cast<int64_t>(now.tv_sec) * 1'000'000'000 + now.tv_nsec;
#endif
}

double TicksToMs(int64_t ticksDelta)
{
	return static_cast<double>(ticksDelta) * 1000.0 / static_cast<double>(s_ticksPerSecond);
}

double WallMsFromTicks(int64_t ticks)
{
	return s_wallBaseMs + TicksToMs(ticks - s_ticksBase);
}

double WallNowMs()
{
	return WallMsFromTicks(TicksNow());
}

uint64_t NtpFromWallMs(double wallMs)
{
	constexpr uint64_t unixToNtpSeconds = 2208988800ULL;
	const uint64_t totalUs = static_cast<uint64_t>(wallMs * 1000.0);
	const uint64_t seconds = totalUs / 1000000ULL + unixToNtpSeconds;
	const uint64_t fraction = ((totalUs % 1000000ULL) << 32) / 1000000ULL;
	return (seconds << 32) | fraction;
}

} // namespace desktophost::clock
