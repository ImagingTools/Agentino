#include "Clock.h"

#include <windows.h>

namespace desktophost::clock
{

namespace
{

int64_t s_qpcFrequency = 1;
int64_t s_qpcBase = 0;
double s_wallBaseMs = 0;

double PreciseWallMs()
{
	FILETIME fileTime;
	GetSystemTimePreciseAsFileTime(&fileTime);
	ULARGE_INTEGER value;
	value.LowPart = fileTime.dwLowDateTime;
	value.HighPart = fileTime.dwHighDateTime;
	// 100 ns ticks since 1601-01-01 -> ms since 1970-01-01
	return static_cast<double>(value.QuadPart - 116444736000000000ULL) / 10000.0;
}

} // namespace

void Init()
{
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	s_qpcFrequency = frequency.QuadPart;

	// Take the pair whose QPC read is the tightest around the wall clock read.
	int64_t bestSpan = INT64_MAX;
	for (int i = 0; i < 10; ++i){
		const int64_t before = QpcNow();
		const double wall = PreciseWallMs();
		const int64_t after = QpcNow();
		if (after - before < bestSpan){
			bestSpan = after - before;
			s_qpcBase = before + (after - before) / 2;
			s_wallBaseMs = wall;
		}
	}
}

int64_t QpcNow()
{
	LARGE_INTEGER counter;
	QueryPerformanceCounter(&counter);
	return counter.QuadPart;
}

double QpcToMs(int64_t qpcDelta)
{
	return static_cast<double>(qpcDelta) * 1000.0 / static_cast<double>(s_qpcFrequency);
}

double WallMsFromQpc(int64_t qpc)
{
	return s_wallBaseMs + QpcToMs(qpc - s_qpcBase);
}

double WallNowMs()
{
	return WallMsFromQpc(QpcNow());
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
