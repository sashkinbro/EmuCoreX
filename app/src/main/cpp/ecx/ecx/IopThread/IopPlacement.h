// SPDX-FileCopyrightText: 2026 ARMSX2 Contributors
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

// Where the IOP thread runs, as pure functions of the host's processors and the settings, kept
// apart from the OS calls so a test can describe a device. VMManager::SetEmuThreadAffinities pins
// the EE, GS and VU1 threads; with the IOP thread running concurrently it is one more busy thread
// and takes a place in the same plans.
//
// The same file holds the one rule shared with ResolveMode: which processors are the performance
// tier. ResolveMode counts them to decide whether the host has a core to spare, and the Android
// tier mode confines the emulation threads to them, so both read the same mask.

#pragma once

#include "IopThread/IopThreadMode.h"

#include "common/EcxTypes.h"

#include <cstddef>
#include <vector>

namespace IopThread
{
	struct CpuCapacity
	{
		u32 processor_id = 0; // the OS's number for it (Linux: linux_id); the mask bit is this number
		u32 capacity = 0; // scheduler cpu_capacity; 0 when unavailable, never a frequency
		bool first_thread = true; // false for the second hardware thread of a core, which is never pinned to
		u64 frequency_hz = 0; // cpuinfo_max_freq, else cpuinfo's frequency; 0 when unavailable
		u32 microarchitecture = 0; // cpuinfo_uarch; unknown when the OS cannot identify the core
	};

	/// Capacity fallback for unidentified cores. Oryon performance cores can rate 762/1024,
	/// and all-big Dimensity parts also have a slower performance tier. Core types take priority:
	/// known little cores are excluded on mixed CPUs even if their reported capacities are equal.
	inline constexpr double kPerformanceClusterRatio = 0.50;
	/// Frequencies do not compare different microarchitectures as well as scheduler capacities.
	inline constexpr double kFrequencyClusterRatio = 0.75;

	/// Known performance cores plus unidentified cores supported by a complete capacity or
	/// frequency reading. A homogeneous little-core CPU keeps its own cores (e.g. A523/A55).
	/// Capacity and frequency units are never mixed. Missing readings do not discard known core
	/// types, but an entirely unidentified CPU without a complete reading returns 0.
	u64 PerformanceMask(const std::vector<CpuCapacity>& cpus);

	/// What ResolveMode needs to know about a host, from the topology: the performance-core count is
	/// the number of processors in the mask.
	HostCpuInfo MakeHostInfo(bool is_arm64, u32 total_cores, u64 performance_mask, u64 slow_mask = 0);
	/// The first-thread processors PerformanceMask leaves out; 0 when it could not tell the cores apart.
	u64 SlowMask(const std::vector<CpuCapacity>& cpus);

	/// Where the IOP thread goes. Its work is a fraction of a frame, and the EE carries it when it has no thread.
	enum class IopCores : u8
	{
		None, // no thread: the IOP runs on the EE thread
		Performance, // beside the other emulation threads, one performance core still free for the GPU driver / GS back thread
		Slow, // the performance tier is full: on the slow cores, where it is in nobody's way
	};
	/// Slow needs a performance core for each of EE, GS and VU1, and kMinSlowCores slow ones: one for the IOP and one for
	/// the OS and the audio. With fewer performance cores the other threads already overflow onto the slow ones.
	inline constexpr u32 kMinSlowCores = 2;
	IopCores ChooseIopCores(const HostCpuInfo& host, bool mtvu);
	bool HasIopThreadCores(const HostCpuInfo& host, bool mtvu);

	/// The processor numbers in the order pinned threads take them: fastest first, one entry per core (the second hardware
	/// thread of a core is left out). The key is the capacity, then the frequency cpuinfo reports, then the processor number,
	/// so equal cores keep their number order.
	///
	/// The capacity comes first because it is the one reading every target has. On the SD865 and the MQ65 under ROCKNIX cpuinfo
	/// sees one cluster of eight cores and no frequency, so a list ordered by frequency alone comes out 0, 1, 2 ... and the
	/// EE thread is pinned to cpu 0, a little core, with the GS and the VU1 thread on the other little ones.
	std::vector<u32> OrderProcessors(const std::vector<CpuCapacity>& cpus);

	/// Android's Performance Cores mode: every busy emulation thread is confined to the performance
	/// tier and the scheduler places them within it.
	struct TierPlan
	{
		u32 threads_to_place = 0; // EE and GS, plus the VU1 thread with MTVU, plus the IOP thread when it runs concurrently
		bool tier_fits = false; // the tier has a processor for each of them; otherwise nothing is confined
		bool back_thread_fits = false; // and one more for the GS back thread, which otherwise stays unpinned
	};
	TierPlan PlanTier(u64 performance_mask, bool mtvu, bool iop_thread);

	/// Android's ranked modes (1 to 6): each thread gets one processor from the list ordered fastest
	/// first. ee, vu and gs are ranks; the caller clamps them to the list. The IOP thread
	/// takes the first rank none of the others uses. -1 when there is no IOP thread to place or the
	/// list has no rank left for it: it is then left alone, never put on another thread's processor.
	struct RankPlan
	{
		int ee = 0;
		int vu = 0;
		int gs = 0;
		int iop = -1;
	};
	RankPlan PlanRanks(int affinity_mode, bool mtvu, bool iop_thread, size_t list_size);

	/// The desktop pin: indices into the processor list ordered fastest first. EE, then the VU1
	/// thread, then GS; the IOP thread takes the next slot, and the software renderer's threads start
	/// after it. -1 when the list has no slot left for it. The caller has already checked that the
	/// list holds the slots for EE, GS and, with MTVU, the VU1 thread.
	struct OrderedPlan
	{
		u32 ee = 0;
		u32 vu = 1;
		u32 gs = 1;
		int iop = -1;
		u32 first_software_thread = 2;
	};
	OrderedPlan PlanOrdered(size_t list_size, bool mtvu, bool iop_thread);

	/// A processor is "the prime core" when it is the only one at the top capacity and the rest of the tier is at
	/// least this far below it. The SD865 (1024 against 871) and the T820 (1024 against 869) qualify; a Dimensity
	/// 8300 (an X-class core a few percent over three more of its kind) and a part whose top cores are equal do not.
	inline constexpr double kPrimeCoreRatio = 1.10;

	/// The prime core and the rest of the performance tier. Both 0 when the tier has no single core that clearly
	/// outruns the others, or when it holds fewer than three processors (a prime core plus one other leaves nothing to
	/// share).
	struct PrimeSplit
	{
		u64 prime = 0; // exactly one bit
		u64 rest = 0; // the performance tier without the prime core
	};
	PrimeSplit PrimeCoreSplit(const std::vector<CpuCapacity>& cpus);

	/// The threads that can be the one the frame waits on, and so the one that wants the prime core.
	enum PrimeContender : int
	{
		kPrimeEE = 0,
		kPrimeVU,
		kPrimeGSFront,
		kPrimeGSBack,
		kPrimeContenderCount
	};

	/// What the last window measured: how much of a processor each thread used, in percent (100 = one whole core).
	struct PrimeLoad
	{
		bool present[kPrimeContenderCount] = {};
		double busy[kPrimeContenderCount] = {};
	};

	/// A challenger takes the prime core after being this far above the owner (percentage points) for this many
	/// windows in a row. The margin and the streak keep two threads that are about equally busy from trading the core
	/// back and forth; a move costs the thread its warm caches.
	inline constexpr double kPrimeMarginPercent = 10.0;
	inline constexpr u32 kPrimeWindows = 3;

	struct PrimeArbiter
	{
		int owner = -1; // the thread that has the prime core to itself; -1 until the first window names one
		int challenger = -1;
		u32 streak = 0;
	};

	/// Feeds one window into the arbiter and returns the owner. The first window names the busiest thread. A thread
	/// that is not running cannot own the core: the busiest thread that is running takes it at once.
	int PrimeArbiterUpdate(PrimeArbiter& arbiter, const PrimeLoad& load);
} // namespace IopThread
