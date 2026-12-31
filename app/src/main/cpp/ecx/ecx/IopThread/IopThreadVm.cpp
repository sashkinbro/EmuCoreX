// SPDX-FileCopyrightText: 2026 ARMSX2 Contributors
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "IopThread/IopThreadVm.h"
#include "IopThread/CycleClock.h"

#include "Common.h"
#include "Config.h"
#include "Counters.h"
#include "DebugTools/Breakpoints.h"
#include "GSDumpReplayer.h"
#include "Host.h"
#include "Hw.h"
#include "IopCounters.h"
#include "IopDma.h"
#include "IopHw.h"
#include "IopMem.h"
#include "IopThread/IopPlacement.h"
#include "IopThread/OwnerAsserts.h"
#include "IopThread/SharedWord.h"
#include "Patch.h"
#include "PerformanceMetrics.h"
#include "R3000A.h"
#include "R5900.h"
#include "SIO/Sio.h"
#include "SPU2/spu2.h"
#include "VMManager.h"


#include "common/Assertions.h"
#include "common/Console.h"

#include "fmt/format.h"
#include "cpuinfo.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <atomic>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

namespace IopThread
{
	static CycleClock32 s_ee_clock;
	u64 EeCycle() { return s_ee_clock.Observe(cpuRegs.cycle); }

	// Bit masks of the performance tier and of the cores outside it.
	static std::pair<u64, u64> CoreMasks()
	{
		// The topology is fixed, and reading it takes two sysfs files per core. An incomplete reading
		// is not kept, so a core whose files are missing now is looked at again next time.
		static std::atomic<u64> s_known_mask{0}, s_known_slow_mask{0};
		if (const u64 known = s_known_mask.load(std::memory_order_acquire); known != 0)
			return {known, s_known_slow_mask.load(std::memory_order_relaxed)};

		std::vector<CpuCapacity> capacities;
		const bool have_cpuinfo = cpuinfo_initialize();
		const u32 count = have_cpuinfo ? cpuinfo_get_processors_count() : std::thread::hardware_concurrency();
		for (u32 index = 0; index < count; ++index)
		{
			const cpuinfo_processor* processor = have_cpuinfo ? cpuinfo_get_processor(index) : nullptr;
			if (processor && processor->smt_id != 0)
				continue;
			const u32 cpu = processor ? processor->linux_id : index;
			if (cpu >= 64)
				continue;
			CpuCapacity reading;
			reading.processor_id = cpu;
			if (processor && processor->core)
			{
				reading.microarchitecture = processor->core->uarch;
				reading.frequency_hz = processor->core->frequency;
			}
			const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(cpu);
			std::ifstream capacity_input(base + "/cpu_capacity");
			capacity_input >> reading.capacity;
			std::ifstream frequency_input(base + "/cpufreq/cpuinfo_max_freq");
			u64 frequency_khz = 0;
			if (frequency_input >> frequency_khz && frequency_khz > 0 && frequency_khz < 1000000000)
				reading.frequency_hz = frequency_khz * 1000;
			capacities.push_back(reading);
		}
		const u64 mask = PerformanceMask(capacities), slow_mask = SlowMask(capacities);
		if (std::ranges::all_of(capacities, [](const CpuCapacity& cpu) { return cpu.capacity != 0; }) ||
			std::ranges::all_of(capacities, [](const CpuCapacity& cpu) { return cpu.frequency_hz != 0; }))
		{
			s_known_slow_mask.store(slow_mask, std::memory_order_relaxed);
			s_known_mask.store(mask, std::memory_order_release);
		}
		return {mask, slow_mask};
	}

	u64 PerformanceCoreMask() { return CoreMasks().first; }
	u64 SlowCoreMask() { return CoreMasks().second; }
	u64 IopSlowCoreMask(bool mtvu)
	{
		return ChooseIopCores(CurrentHostInfo(), mtvu) == IopCores::Slow ? SlowCoreMask() : 0;
	}

	Thread g_thread;

	bool g_start_hold_pending = false;

	u64 g_slice_target = 0;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
} // namespace IopThread
int g_iopProgressRule = 0; // 1: not told within a slice, 2: with the events that are due
IopThread::Thread* g_iopProgressThread = nullptr; // a thread of a test in place of g_thread
void (*g_iopProgressSeen)(u64 pos) = nullptr;
namespace IopThread
{
#define PROGRESS_RULE(n) (g_iopProgressRule != (n))
#else
#define PROGRESS_RULE(n) true
#endif

	void PublishSliceProgress()
	{
		if (!PROGRESS_RULE(1))
			return;
		// What the slice has left, in EE cycles, and how long ago the first event that is due should have come: those run after
		// this, so the IOP is done with what comes before them.
		const s64 left = static_cast<s64>(psxRegs.iopBreak) + psxRegs.iopCycleEE;
		const s64 late = PROGRESS_RULE(2) ? std::max<s64>(static_cast<s32>(psxRegs.cycle - psxRegs.iopNextEventCycle), 0) * 8 : -1;
		const u64 pos = g_slice_target - std::max<s64>(left + late, 0) - 1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (g_iopProgressThread)
		{
			g_iopProgressThread->PublishProgress(pos);
			g_iopProgressSeen(pos);
			return;
		}
#endif
		g_thread.PublishProgress(pos);
	}

	std::atomic<bool> g_pause_requested{false};

	namespace
	{
		// Minimum Threaded slice size; 0 runs a slice whenever there is budget. With 0 the IOP, faster than the EE
		// at this, runs after every event test of the EE for the few cycles it has got: some 5000 slices a frame, each with the
		// way in and out of its recompiled code. An item, an event or a waiting EE does not wait for the minimum, and
		// the IOP may be six times as far behind anyway (the lag bound).
		s32 s_min_slice = 4096;
		bool s_lag_wait_sleeps = true;

		// The testing knob for the idle-watch window (Params::idle_spin_ns).
		u32 s_idle_spin_ns = kDefaultIdleSpinNs;

		// Held for as long as the VM stays paused.
		std::optional<ScopedHold> s_pause_hold;

		// The hold that keeps a Threaded thread started inside an event test stopped until the next one (g_start_hold_pending).
		std::optional<ScopedHold> s_start_hold;

		// The table the IOP thread applies E2I items with. Null is the real one (tests swap it).
		const E2IActions* s_e2i_actions = nullptr;

		// The IOP's position in EE cycles: where the EE is, less the IOP time still owed.
		// EEsCycle is negative when the IOP has run past the EE.
		u64 IopPosition()
		{
			return EeCycle() - static_cast<s64>(EEsCycle);
		}

		// The Lockstep slice: the same code Off runs on the EE thread, iopRunSliceOnIopThread(). This only keeps
		// the thread object's view of the IOP's position in step with the books; a reset or a state load moves
		// the books itself and calls ResyncClocks().
		u64 RunIopSlice(u64 from, u64 /*target*/)
		{
			iopRunSliceOnIopThread();
			return std::max(from, IopPosition());
		}

		// The Threaded slice. The budget comes from the thread's watermark instead of EEsCycle, and the EE's
		// books (EEsCycle, EEoCycle) are not touched. A slice gets at most half the s32 range, which a hold's
		// catch-up after a very long stop could otherwise exceed.
		u64 RunIopSliceThreaded(u64 from, u64 target)
		{
			IOP_SIDE_ASSERT();

			const s64 owed = static_cast<s64>(target - from);
			const s32 budget = static_cast<s32>(std::clamp<s64>(owed, INT32_MIN / 2, INT32_MAX / 2));
			s32 remaining = budget;

			if (budget > 0)
				iopEventAction = true;
			if (iopEventAction)
			{
				g_slice_target = target;
				remaining = psxCpu->ExecuteBlock(budget);
				g_slice_target = 0;
				iopEventAction = false;
			}
			iopEventTest();

			// The IOP ran `budget - remaining` cycles: past the target by the block it overshot with when
			// `remaining` is negative. It never moves back.
			const s64 ran = static_cast<s64>(budget) - static_cast<s64>(remaining);
			return from + static_cast<u64>(std::max<s64>(ran, 0));
		}

		// The sound is mixed when the IOP has nothing to run, not while the EE waits for it. A block of 32 samples is the cheapest
		// for each sample, but on a slow core with many voices it takes as long as the lag bound (83 us).
		bool MixIdleSound()
		{
			static u32 s_samples = 32;
			const auto begin = std::chrono::steady_clock::now();
			if (!SPU2::MixIdle(s_samples))
				return false;
			const auto took = std::chrono::steady_clock::now() - begin;
			if (took > std::chrono::microseconds(60) && s_samples > 8)
				s_samples /= 2;
			else if (took < std::chrono::microseconds(30) && s_samples < 32)
				s_samples *= 2;
			return true;
		}

		// What the EE does with an item the IOP queued. A CallOnEE is run by the thread object.
		void HandleI2EItem(const I2EItem& item)
		{
			switch (item.kind)
			{
				case I2EKind::SbusIrq:
					// INTC_STAT is written on the EE thread only: the EE JIT loads it inline when the IntcStat
					// speedhack is off.
					hwIntcIrq(INTC_SBUS);
					break;
				case I2EKind::PauseRequest:
					// SetPaused takes a hold, which must not happen inside a hold's own spin, so the event test
					// makes the pause (DrainEeQueue).
					g_pause_requested.store(true, std::memory_order_release);
					break;
				default:
					pxFailRel("unknown IOP-to-EE item kind");
					break;
			}
		}

		// The EE-side books from where the IOP is: it is owed what the EE has run beyond its published position.
		// Valid only while the IOP is held or stopped.
		void BooksFromThread()
		{
			EEsCycle = static_cast<s32>(cpuRegs.cycle - g_thread.PublishedPos());
			EEoCycle = cpuRegs.cycle;
		}

		Params MakeParams()
		{
			Params params;
			params.mode = s_mode;
			params.lag = ClampLag(EmuConfig.Speedhacks.iopThreadLag);
			params.min_slice = GetMode() == IopThreadMode::Threaded ? s_min_slice : 0;
			params.lag_wait_sleeps = s_lag_wait_sleeps;
			params.idle_spin_ns = s_idle_spin_ns;
			params.start_ee_cycle = EeCycle();
			params.start_iop_pos = IopPosition();
			params.fpcr = EmuConfig.Cpu.FPUFPCR;
			params.stack_size = VMManager::EMU_THREAD_STACK_SIZE;
			if (s_mode == IopThreadMode::Threaded)
			{
				params.run_slice = RunIopSliceThreaded;
				params.has_event = [] { return iopEventAction; };
				params.idle_work = MixIdleSound;
				params.handle_i2e = HandleI2EItem;
				params.on_hold_acquired = BooksFromThread;
			}
			else
			{
				params.run_slice = RunIopSlice;
			}
			params.apply_item = [](const E2IItem& item) { ApplyE2IItem(item, s_e2i_actions ? *s_e2i_actions : kRealE2IActions); };
			params.ee_cycle = [] { return EeCycle(); };
			params.should_stop = [] {
				const VMState state = VMManager::GetState();
				return state == VMState::Stopping || state == VMState::Shutdown;
			};
			return params;
		}

		void SetMode(IopThreadMode mode)
		{
			s_mode = mode;
			SPU2::SetIdleMixing(mode == IopThreadMode::Threaded);
			g_intEventTestShared = cpuEventTestFor(mode);
		}

		// Stops the thread. A Threaded thread leaves the IOP where it was, which the EE-side books (a savestate's
		// and Off's) must say: the caller holds the IOP, so the position cannot move between the two lines.
		void StopRunningThread()
		{
			if (g_thread.Mode() == IopThreadMode::Threaded)
				BooksFromThread();
			// Clear under the metrics lock before Stop() joins and closes the handle.
			PerformanceMetrics::SetIOPThread(Threading::ThreadHandle());
			g_thread.Stop();
		}
	} // namespace

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	u64 OracleRunSlice(u64 from, u64 target) { return RunIopSliceThreaded(from, target); }
#endif

	HostCpuInfo CurrentHostInfo()
	{
		constexpr bool is_arm64 = true;
		return MakeHostInfo(is_arm64, std::thread::hardware_concurrency(), PerformanceCoreMask(), SlowCoreMask());
	}

	VmConditions CurrentVmConditions()
	{
		VmConditions vm;
		// PS1 mode is only meaningful once the VM has reset the IOP's registers: before that the
		// register page can still hold the last session's value.
		vm.ps1_mode = VMManager::HasValidVM() && (SharedWord::LoadRelaxed(psxHu32(HW_ICFG)) & (1 << 3)) != 0;
		vm.arcade = VMManager::IsArcadeActive();
		vm.gs_dump_replay = GSDumpReplayer::IsReplayingDump();
		vm.iop_breakpoints = !CBreakPoints::GetBreakpoints(BREAKPOINT_IOP, true).empty() ||
							 !CBreakPoints::GetMemChecks(BREAKPOINT_IOP).empty();
		vm.recompiler_test_harness = IsRecompilerTestHarness();
		return vm;
	}

	void ChooseMode()
	{
		ChooseModeFor(CurrentHostInfo(), CurrentVmConditions());
	}

	void ChooseModeFor(const HostCpuInfo& host, const VmConditions& vm)
	{
		EcxConfig requested = EmuConfig;
#if defined(__ANDROID__) && defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		char mode[PROP_VALUE_MAX] = {};
		__system_property_get("debug.emucorex.iop_mode", mode);
		if (std::string_view(mode) == "off")
			requested.Speedhacks.iopThread = false;
		else if (std::string_view(mode) == "lockstep" || std::string_view(mode) == "threaded")
		{
			requested.Speedhacks.iopThread = true;
			requested.Speedhacks.iopThreadLockstep = std::string_view(mode) == "lockstep";
		}
#endif
		SetMode(ResolveMode(requested, host, vm));
		Console.WriteLn("IOP mode: requested=%s effective=%s ARM64=%d cores=%u performance=%u PS1=%d arcade=%d replay=%d debug=%d harness=%d",
			!requested.Speedhacks.iopThread ? "Off" : requested.Speedhacks.iopThreadLockstep ? "Lockstep" : "Threaded",
			GetMode() == IopThreadMode::Off ? "Off" : GetMode() == IopThreadMode::Lockstep ? "Lockstep" : "Threaded",
			host.is_arm64, host.total_cores, host.performance_cores, vm.ps1_mode, vm.arcade, vm.gs_dump_replay,
			vm.iop_breakpoints, vm.recompiler_test_harness);
	}

	void ChooseModeForReset()
	{
		// The reset puts the IOP back in PS2 mode. The PS1 flag it is going to clear is still set at
		// this point, and would hold the mode at Off for as long as the VM lives.
		VmConditions vm = CurrentVmConditions();
		vm.ps1_mode = false;
		ChooseModeFor(CurrentHostInfo(), vm);
	}

	void DemoteForPs1Switch()
	{
		if (s_mode == IopThreadMode::Off)
			return;

		SetMode(IopThreadMode::Off);
		if (g_thread.IsRunning())
		{
			StopRunningThread();
			Console.WriteLn(Color_StrongGreen, "IOP thread: stopped for the PS1 mode switch.");
		}

		// The EE JIT's dispatcher calls the event test instance of the mode it was generated for. Asking
		// for a reset regenerates it for Off. The EE is inside a memory handler here, so the JIT only
		// notes the request and leaves its loop at the next event test (recResetEE).
		if (Cpu)
			Cpu->Reset();
	}

	bool PlacesThread()
	{
		return g_thread.IsRunning() && g_thread.Mode() == IopThreadMode::Threaded;
	}

	u32 PlacementToken()
	{
		return g_thread.IsRunning() ? g_thread.StartCount() : 0;
	}

	void SyncThread()
	{
		if (g_thread.IsRunning())
		{
			if (g_thread.Mode() == s_mode)
			{
				// The lag bound is the EE's to change; nothing else of Start()'s parameters is meant to change under a
				// running thread.
				if (s_mode == IopThreadMode::Threaded)
					g_thread.SetLag(ClampLag(EmuConfig.Speedhacks.iopThreadLag));
				return;
			}
			StopRunningThread();
			Console.WriteLn(Color_StrongGreen, "IOP thread: stopped.");
		}
		if (s_mode != IopThreadMode::Off)
		{
			if (!g_thread.Start(MakeParams()))
			{
				SetMode(IopThreadMode::Off);
				Console.Error("IOP thread: startup failed, effective mode is Off.");
				return;
			}
			PerformanceMetrics::SetIOPThread(g_thread.GetThreadHandle());

			const char* const names[] = {"Off", "Lockstep", "Threaded"};
			Console.WriteLn(Color_StrongGreen, "IOP thread: started in %s mode.", names[static_cast<int>(GetMode())]);
			if (s_mode == IopThreadMode::Threaded)
			{
				Console.WriteLn(Color_StrongGreen, "IOP thread: lag bound %d EE cycles, minimum slice %d, idle watch %u us.", g_thread.Lag(),
					static_cast<int>(s_min_slice), s_idle_spin_ns / 1000u);
				if (eeEventTestIsActive && !s_start_hold)
				{
					// Started from inside an event test: stopped until the next one (see g_start_hold_pending).
					s_start_hold.emplace(g_thread, HoldKind::Emulation);
					g_start_hold_pending = true;
				}
			}
		}
	}

	void ReleaseStartHold()
	{
		g_start_hold_pending = false;
		s_start_hold.reset();
	}

	void StopThread()
	{
		ScopedHold stopping_hold(g_thread);
		// The pause hold goes first, while the thread it was taken on still exists.
		s_pause_hold.reset();
		ReleaseStartHold();
		SetMode(IopThreadMode::Off);
		if (g_thread.IsRunning())
		{
			StopRunningThread();
			Console.WriteLn(Color_StrongGreen, "IOP thread: stopped.");
		}
		g_pause_requested.store(false, std::memory_order_relaxed);
	}

	void OnCpuConfigChanged()
	{
		ChooseMode();
		SyncThread();
		if (g_thread.IsRunning())
			g_thread.ReapplyFpcr(EmuConfig.Cpu.FPUFPCR);
	}

	void ResyncClocks()
	{
		s_ee_clock.Reset(cpuRegs.cycle);
		if (g_thread.IsRunning())
			g_thread.Resync(EeCycle(), IopPosition());
	}

	void OnVmPaused(bool paused)
	{
		if (paused)
		{
			if (!s_pause_hold)
				s_pause_hold.emplace(g_thread);
		}
		else
		{
			s_pause_hold.reset();
		}
	}

	bool DeferredPausePending()
	{
		return g_pause_requested.load(std::memory_order_acquire);
	}

	void ClearDeferredPause()
	{
		g_pause_requested.store(false, std::memory_order_relaxed);
	}

	void AssertHeldOrStopped()
	{
		pxAssertMsg(!g_thread.IsRunning() || g_thread.HoldDepth() > 0,
			"the recompilers are reset or state is loaded with the IOP thread running and no hold taken");
	}

	Stats GetStats()
	{
		return g_thread.GetStats();
	}

	namespace
	{
		ViolationHandler s_violation_handler = &FailOnViolation;
		std::atomic<u64> s_violations{0};
	} // namespace

	ViolationHandler SetViolationHandler(ViolationHandler handler)
	{
		return std::exchange(s_violation_handler, handler ? handler : &FailOnViolation);
	}

	u64 ViolationCount()
	{
		return s_violations.load(std::memory_order_relaxed);
	}

	void ResetViolationCount()
	{
		s_violations.store(0, std::memory_order_relaxed);
	}

	namespace
	{
		const char* SideName(Side side)
		{
			switch (side)
			{
				case Side::Iop:
					return "IOP";
				case Side::Ee:
					return "EE";
				case Side::BlockingHostCall:
					return "blocking host call";
			}
			return "?";
		}
	} // namespace

	void FailOnViolation(Side side, const char* where)
	{
		Console.Error("IOP thread ownership: %s", where);
		switch (side)
		{
			case Side::Iop:
				pxFailRel("an IOP-side entry point was called from the EE thread with no hold and no queued item");
				break;
			case Side::Ee:
				pxFailRel("an EE-side entry point was called from the IOP thread in Threaded mode");
				break;
			case Side::BlockingHostCall:
				pxFailRel("Host::RunOnCPUThread(fn, true) was called from the IOP thread, which would wait for a CPU thread that waits for it");
				break;
		}
	}

	void LogViolation(Side side, const char* where)
	{
		// One line per site: a run that trips a site thousands of times says so once.
		static std::mutex mutex;
		static std::set<std::string> seen;
		const std::string key = std::string(SideName(side)) + ":" + where;
		{
			std::lock_guard lock(mutex);
			if (!seen.insert(key).second)
				return;
		}
		Console.Error("IOP thread ownership: %s (%s), called from %s", where, SideName(side),
			g_thread.OnIopThread() ? "the IOP thread" : "a thread that is not the IOP thread");
	}

	bool IopSideAllowed()
	{
		if (s_mode == IopThreadMode::Off || g_thread.OnIopThread())
			return true;
		// With no thread running nothing runs beside the caller, whatever the mode says. A hold stops the IOP,
		// and so does a CallOnEE function: the IOP is blocked in it, at a known point (the SIF pump runs there).
		return g_thread.IopIsStopped();
	}

	bool EeSideAllowed()
	{
		// Lockstep lets the IOP thread call into the EE directly: the EE is blocked in the handoff.
		return s_mode != IopThreadMode::Threaded || !g_thread.OnIopThread();
	}

	bool BlockingHostCallAllowed()
	{
		return !g_thread.OnIopThread();
	}

	void CheckBlockingHostCall(const char* where)
	{
		if (BlockingHostCallAllowed())
			return;
		s_violations.fetch_add(1, std::memory_order_relaxed);
		s_violation_handler(Side::BlockingHostCall, where);
	}

	void CheckIopSide(const char* where)
	{
		if (IopSideAllowed())
			return;
		// Counted here, so that every handler is counted, including one that returns to the caller.
		s_violations.fetch_add(1, std::memory_order_relaxed);
		s_violation_handler(Side::Iop, where);
	}

	void CheckEeSide(const char* where)
	{
		if (EeSideAllowed())
			return;
		s_violations.fetch_add(1, std::memory_order_relaxed);
		s_violation_handler(Side::Ee, where);
	}

	const E2IActions kRealE2IActions = {
		[] { psxHBlankStart(); },
		[] { psxHBlankEnd(); },
		[] { psxVBlankStart(); },
		[] { psxVBlankEnd(); },
		[](u32 line) { iopIntcIrq(line); },
		[](u32 job) {
			switch (job)
			{
				case E2IJob::AutoEjectTick:
					AutoEject::CountDownTicks();
					break;
				case E2IJob::MemcardBusyTick:
					MemcardBusy::Decrement();
					break;
				case E2IJob::VsyncPatchesIop:
					Patch::ApplyVsyncPatchesIOP();
					break;
				default:
					pxFailRel("unknown E2I job");
					break;
			}
		},
	};

	void ApplyE2IItem(const E2IItem& item, const E2IActions& actions)
	{
		switch (item.kind)
		{
			case E2IKind::HBlankStart:
				actions.hblank_start();
				break;
			case E2IKind::HBlankEnd:
				actions.hblank_end();
				break;
			case E2IKind::VBlankStart:
				actions.vblank_start();
				break;
			case E2IKind::VBlankEnd:
				actions.vblank_end();
				break;
			case E2IKind::IopIrq:
				actions.iop_irq(item.arg);
				break;
			case E2IKind::Call:
				actions.job(item.arg);
				break;
			default:
				pxFailRel("unknown E2I item kind");
				break;
		}
	}

	const E2IActions* SetE2IActionsForTests(const E2IActions* actions)
	{
		return std::exchange(s_e2i_actions, actions);
	}

	void ApplyOnIop(u16 kind, u32 arg)
	{
		// The stamp is the EE's cycle at the moment Off would have made the direct call.
		const u64 stamp = EeCycle();
		if (g_thread.IsRunning())
		{
			if (g_thread.Mode() == IopThreadMode::Lockstep)
			{
				if (g_thread.PostE2I(stamp, kind, arg))
				{
					// The EE waits here until the IOP thread has applied the item, so it takes effect at this
					// point of the EE's execution and not later.
					g_thread.LockstepApplyUpTo(stamp);
					return;
				}
			}
			else
			{
				// Threaded: the IOP applies it when its own clock reaches the stamp, and the EE goes on.
				if (g_thread.PostE2I(stamp, kind, arg))
					return;
				// The queue can fail only while the IOP is held or blocked in a CallOnEE function (the lag bound
				// keeps the ring nearly empty otherwise), or when the VM is going away. If the IOP is stopped,
				// apply the item here; if the VM is going away, drop it.
				pxAssertMsg(g_thread.IopIsStopped() || VMManager::GetState() == VMState::Stopping || VMManager::GetState() == VMState::Shutdown,
					"an EE-to-IOP item could not be queued");
				if (!g_thread.IopIsStopped())
					return;
			}
		}

		// No IOP thread (Off, or a mode switch or a shutdown in progress), or it is stopped: the call Off makes.
		ApplyE2IItem(E2IItem{stamp, kind, 0, arg}, s_e2i_actions ? *s_e2i_actions : kRealE2IActions);
	}

	bool TryPostToIop(HostCommandQueue::Command command)
	{
		return g_thread.TryPostHostCommand(std::move(command)) != 0;
	}

	void PostToCpuThread(std::function<void()> fn)
	{
		Host::RunOnCPUThread(std::move(fn), false);
	}

	bool LockstepActive()
	{
		return g_thread.IsRunning() && g_thread.Mode() == IopThreadMode::Lockstep;
	}

	void RunLockstepSlice()
	{
		g_thread.LockstepRunSlice(EeCycle());

		// A pause the IOP asked for from inside the slice: the CPU thread makes it, and leaves its
		// execution loop, exactly where Off would have made it.
		if (g_pause_requested.load(std::memory_order_acquire)) [[unlikely]]
		{
			g_pause_requested.store(false, std::memory_order_relaxed);
			VMManager::SetPaused(true);
			Cpu->ExitExecution();
		}
	}

	void RequestPause()
	{
		if (g_thread.OnIopThread())
		{
			if (s_mode == IopThreadMode::Threaded)
			{
				// The EE makes the pause at its next event test. A full queue is emptied by the EE; if the
				// object is stopping the item is not needed.
				g_thread.PostI2E(I2EKind::PauseRequest);
				return;
			}
			g_pause_requested.store(true, std::memory_order_release);
			return;
		}

		VMManager::SetPaused(true);
		Cpu->ExitExecution();
	}

	namespace
	{
		void PauseTheVm()
		{
			VMManager::SetPaused(true);
			Cpu->ExitExecution();
		}

		PauseAction s_pause_action = &PauseTheVm;
	} // namespace

	PauseAction SetPauseActionForTests(PauseAction action)
	{
		return std::exchange(s_pause_action, action ? action : &PauseTheVm);
	}

	void DrainEeQueue()
	{
		g_thread.DrainI2E();

		// A pause the IOP asked for. It is made here, in the event test, where Off makes it, and not in the item
		// handler, which also runs inside the EE's spins.
		if (g_pause_requested.load(std::memory_order_acquire))
		{
			g_pause_requested.store(false, std::memory_order_relaxed);
			s_pause_action();
		}
	}

	void RunSifPumpOnEe(void (*pump)())
	{
		if (!g_thread.OnIopThread())
		{
			pump();
			return;
		}
		// The IOP blocks until the EE has run the pump; false means the object was stopped first, and the pump is
		// not run (the VM is going away).
		g_thread.CallOnEE([pump] { pump(); });
	}

	void SetThreadedMinSlice(s32 min_slice)
	{
		s_min_slice = std::max<s32>(min_slice, 0);
	}

	s32 ThreadedMinSlice()
	{
		return s_min_slice;
	}

	void SetThreadedIdleSpinNs(u32 ns)
	{
		s_idle_spin_ns = ns;
	}

	u32 ThreadedIdleSpinNs()
	{
		return s_idle_spin_ns;
	}

	std::string FormatStats(const Stats& t, double frames)
	{
		const double f = std::max(frames, 1.0);
		return fmt::format("W1 {:.2f}/f {:.1f} us/f (found IOP asleep {:.2f}/f {:.1f} us/f, idle {:.2f}/f {:.1f} us/f) | W2 {:.2f}/f {:.1f} us/f | I2E {:.1f}/f | SIF pumps ee {:.2f}/f iop {:.2f}/f | IOP sleeps {:.1f}/f wakes {:.1f}/f idle {:.0f} us/f | slices {:.0f}/f",
			t.lag_spins / f, t.lag_stall_ns / 1000.0 / f, t.lag_spins_parked / f, t.lag_parked_stall_ns / 1000.0 / f,
			t.lag_spins_idle / f, t.lag_idle_stall_ns / 1000.0 / f,
			t.emu_hold_requests / f, t.emu_hold_stall_ns / 1000.0 / f, t.i2e_drained / f,
			t.sif_ee_pumps / f, t.calls_posted / f, t.parks / f, t.wakes_sent / f, t.idle_ns / 1000.0 / f, t.slices / f);
	}

	std::string OsdStatsLine()
	{
		if (s_mode != IopThreadMode::Threaded || !g_thread.IsRunning())
			return std::string();

		// Per frame over the time since the last call. The counters have one writer each and are read here
		// while they move, so the numbers are approximate.
		static Stats s_last = {};
		static u32 s_last_frame = 0;
		const Stats now = g_thread.GetStats();
		const u32 frame = g_FrameCount;
		const u32 frames = frame - s_last_frame;
		Stats delta = now;
		const u64* a = reinterpret_cast<const u64*>(&now);
		const u64* b = reinterpret_cast<const u64*>(&s_last);
		u64* d = reinterpret_cast<u64*>(&delta);
		static_assert(sizeof(Stats) % sizeof(u64) == 0);
		for (size_t i = 0; i < sizeof(Stats) / sizeof(u64); i++)
			d[i] = a[i] >= b[i] ? a[i] - b[i] : a[i];
		s_last = now;
		s_last_frame = frame;
		return frames ? "IOP " + FormatStats(delta, frames) : std::string();
	}

} // namespace IopThread
