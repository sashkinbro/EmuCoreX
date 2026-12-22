// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "HostSys.h"
#include <algorithm>
#include "Console.h"
#include "VectorIntrin.h"

#ifdef __ANDROID__
#include <android/set_abort_message.h>
#endif

#include "cpuinfo.h"

static void MultiPause()
{
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
	__asm__ __volatile__("yield" ::: "memory");
}

static u32 MeasurePauseTime()
{
	// GetCPUTicks may have resolution as low as 1µs
	// One call to MultiPause could take anywhere from 20ns (fast Haswell) to 400ns (slow Skylake)
	// We want a measurement of reasonable resolution, but don't want to take too long
	// So start at a fairly small number and increase it if it's too fast
	for (int testcnt = 64; true; testcnt *= 2)
	{
		u64 start = GetCPUTicks();
		for (int i = 0; i < testcnt; i++)
		{
			MultiPause();
		}
		u64 time = GetCPUTicks() - start;
		if (time > 100)
		{
			u64 nanos = (time * 1000000000) / GetTickFrequency();
			return (nanos / testcnt) + 1;
		}
	}
}

__noinline static u32 InitializePauseTime()
{
	u32 pause = MeasurePauseTime();
	// Take a few measurements in case something weird happens during one
	// (e.g. OS interrupt)
	for (int i = 0; i < 4; i++)
		pause = std::min(pause, MeasurePauseTime());
	DevCon.WriteLn("MultiPause time: %uns", pause);
	return pause;
}

u32 ShortSpin()
{
	// Function-local static initialization is thread-safe, unlike the old global
	// load/store pair when multiple worker threads reached ShortSpin together.
	static const u32 pause_time = InitializePauseTime();
	const u32 inc = pause_time;

	u32 time = 0;
	// Sleep for approximately 500ns
	for (; time < 500; time += inc)
		MultiPause();

	return time;
}

u32 ShortSpinOn(const std::atomic<s32>& atom, s32 expected)
{
	static_assert(sizeof(std::atomic<s32>) == sizeof(s32) && alignof(std::atomic<s32>) == alignof(s32));
	const u64 freq = GetTickFrequency();
	const u64 start = GetCPUTicks();
	const s32* ptr = reinterpret_cast<const s32*>(&atom);
	s32 loaded = expected;
	__asm__ __volatile__(
		"sevl\n\t"
		"wfe\n\t"
		"ldaxr %w[val], [%[ptr]]\n\t"
		"cmp %w[val], %w[exp]\n\t"
		"b.ne 1f\n\t"
		"wfe\n\t"
		"1:\n\t"
		"clrex\n\t"
		: [val] "=&r"(loaded)
		: [ptr] "r"(ptr), [exp] "r"(expected)
		: "cc", "memory");
	const u64 elapsed_ticks = GetCPUTicks() - start;
	const u64 ns = freq ? ((elapsed_ticks * 1'000'000'000ULL) / freq) : 500ULL;
	return static_cast<u32>(std::clamp<u64>(ns, 50ULL, 100'000'000ULL));
}

static u32 GetSpinTime()
{
	if (char* req = getenv("WAIT_SPIN_MICROSECONDS"))
	{
		return 1000 * atoi(req);
	}
	else
	{
		return 50 * 1000; // 50µs
	}
}

const u32 SPIN_TIME_NS = GetSpinTime();

void AbortWithMessage(const char* msg)
{
#ifdef __ANDROID__
	// Logcat alone is not retained in Play's native reports. debuggerd reads this
	// message into the tombstone, preserving the assertion's file, line and condition.
	android_set_abort_message(msg ? msg : "EmuCoreX fatal error");
#endif
	abort();
}

// MacOS version is in DarwinMisc
static CPUInfo CalcCPUInfo()
{
	CPUInfo out;
	out.name = cpuinfo_get_package(0)->name;
	out.num_threads = cpuinfo_get_processors_count();
	out.num_clusters = cpuinfo_get_clusters_count();
	out.num_big_cores = 0;
	out.num_small_cores = 0;
	const cpuinfo_cluster* clusters = cpuinfo_get_clusters();
	uint64_t big_freq = 0;
	for (uint32_t i = 0; i < out.num_clusters; i++)
	{
		const cpuinfo_cluster& cluster = clusters[i];
		if (cluster.frequency > big_freq)
		{
			out.num_small_cores += out.num_big_cores;
			out.num_big_cores = cluster.core_count;
			big_freq = cluster.frequency;
		}
		else if (cluster.frequency == big_freq)
		{
			out.num_big_cores += cluster.core_count;
		}
		else
		{
			out.num_small_cores += cluster.core_count;
		}
	}
	return out;
}

const CPUInfo& GetCPUInfo()
{
	static const CPUInfo info = CalcCPUInfo();
	return info;
}
