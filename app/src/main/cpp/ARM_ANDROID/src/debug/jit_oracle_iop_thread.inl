// SPDX-FileCopyrightText: 2026 EmuCoreX Contributors
// SPDX-License-Identifier: GPL-3.0+
// Included after the IOP fixture helpers in jit_oracle.cpp. Its parent includes
// IopThread/IopThread.h outside the oracle's anonymous namespace.
void IopThreadNativeTests()
{
    EmuCoreXOracleSetSkipEvents(1);
    cpuinfo_initialize();
    EmuConfig = Pcsx2Config();
    EmuConfig.Speedhacks.vuThread = false;
    EmuConfig.Speedhacks.WaitLoop = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "IOP worker oracle allocates emulator memory");
        return;
    }
    SysMemory::Reset();
    psxCpu = &psxRec;
    psxCpu->Reserve();
    const auto saved_cpu = psxCpu;
    const auto saved_fpcr = FPControlRegister::GetCurrent();
    float existing_iop_usage = 0.0f;
    float existing_iop_time = 0.0f;
    const bool can_check_iop_metric_lifecycle =
        !PerformanceMetrics::GetIOPThreadMetrics(existing_iop_usage, existing_iop_time);
    bool checked_iop_metric_lifecycle = false;
    bool checked_nice = false;
    rlimit nice_limit{};
    getrlimit(RLIMIT_NICE, &nice_limit);
    for (const auto mode : {IopThreadMode::Lockstep, IopThreadMode::Threaded})
    {
        for (const bool jit : {false, true})
        {
            for (const s32 budget : {1, 7, 8, 17, 48, 4096})
            {
                auto code = IOPValueSetup();
                code.push_back(MipsR(8, 9, 10, 0, 33));
                code.push_back(MipsR(8, 9, 0, 0, 24));
                code.push_back(MipsR(0, 0, 11, 0, 18));
                code.push_back(MipsI(43, 22, 11, 0));
                const IOPSnapshot expected = RunIOPProgram(jit, code, budget);
                const auto expected_regs = psxRegs;
                IOPSnapshot actual{};
                psxRegisters actual_regs{};
                IopThread::Thread worker;
                IopThread::Params params;
                params.mode = mode;
                params.fpcr = EmuConfig.Cpu.FPUFPCR;
                params.run_slice = [&](u64 from, u64 target) {
                    actual = RunIOPProgram(jit, code, budget);
                    actual_regs = psxRegs;
                    return target;
                };
                const bool started = worker.Start(std::move(params));
                Check(started, "IOP reference starts a real worker");
                if (!started) continue;
                // RLIMIT_NICE 24 is what allows nice -4. The oracle's own thread runs at 0 or above.
                if (!checked_nice && (nice_limit.rlim_cur >= 24 || geteuid() == 0))
                {
                    Check(getpriority(PRIO_PROCESS, 0) != -4 &&
                            getpriority(PRIO_PROCESS, worker.GetThreadHandle().GetNativeId()) == -4,
                        "IOP worker sets its own nice value instead of inheriting its creator's");
                    checked_nice = true;
                }
                if (mode == IopThreadMode::Lockstep)
                    worker.LockstepRunSlice(budget);
                else
                {
                    worker.PublishWatermark(budget);
                    // Catch up to the published watermark and acquire the CPU state before inspecting it.
                    IopThread::ScopedHold hold(worker);
                }
                if (can_check_iop_metric_lifecycle && !checked_iop_metric_lifecycle)
                {
                    PerformanceMetrics::SetIOPThread(worker.GetThreadHandle());
                    float usage = -1.0f;
                    float average_time = -1.0f;
                    const bool active_metric = PerformanceMetrics::GetIOPThreadMetrics(usage, average_time);
                    Check(active_metric, "IOP metric exposes an active real worker handle");
                    Check(std::isfinite(usage) && usage >= 0.0f && std::isfinite(average_time) && average_time >= 0.0f,
                        "IOP active worker metric snapshot is finite and non-negative");
                    Check(usage == 0.0f && average_time == 0.0f,
                        "new IOP worker resets the previous sample before collection");
                    PerformanceMetrics::SetIOPThread(Threading::ThreadHandle());
                    usage = -1.0f;
                    average_time = -1.0f;
                    const bool stopped_metric = PerformanceMetrics::GetIOPThreadMetrics(usage, average_time);
                    Check(!stopped_metric && usage == 0.0f && average_time == 0.0f,
                        "IOP metric clears the stopped worker row and stale sample");
                    checked_iop_metric_lifecycle = true;
                }
                worker.Stop();
                CompareIOP(expected, actual, jit ? "IOP JIT inline/worker equality" : "IOP interpreter inline/worker equality");
                Check(actual_regs.cycle == expected_regs.cycle &&
                        actual_regs.iopCycleEE == expected_regs.iopCycleEE &&
                        actual_regs.iopCycleEECarry == expected_regs.iopCycleEECarry &&
                        actual_regs.iopBreak == expected_regs.iopBreak,
                    "IOP worker preserves exact cycle budget, overshoot and carry");
                Check(FPControlRegister::GetCurrent().bitmask == saved_fpcr.bitmask,
                    "IOP worker preserves caller FPCR");
            }
        }
    }
    psxCpu = saved_cpu;
}

// Suite iop-sleep: the IOP goes to sleep the moment it has nothing to do, and the EE gives it work at that very moment, in each
// of the three ways that rely on the sleep handshake. Nothing else may wake it here, so a wake-up that is lost shows as an IOP
// that does not come. Without any barrier it does get lost, which shows that the suite would notice.
void IopSleepHandshakeTests()
{
    using namespace IopThread;
    struct Result { u32 lost = 0; u64 sleeps = 0; bool membarrier = false; double seconds = 0; };
    const auto run = [](SleepBarrier barrier, u32 rounds, u32 seed) {
        Result result;
        Thread worker;
        std::atomic<u32> kicks{0}, items{0};
        Params params;
        params.mode = IopThreadMode::Threaded;
        params.idle_spin_ns = 0;
        params.sleep_barrier = barrier;
        params.run_slice = [](u64, u64 target) { return target; };
        params.apply_item = [&items](const E2IItem&) { items.fetch_add(1, std::memory_order_release); };
        params.apply_kicks = [&kicks](u32) { kicks.fetch_add(1, std::memory_order_release); };
        if (!worker.Start(std::move(params)))
            return result;
        const auto begin = std::chrono::steady_clock::now();
        std::mt19937 rng(seed);
        u64 cycle = 0;
        u32 sent_items = 0;
        for (u32 round = 0; round < rounds && result.lost < 20; ++round)
        {
            // The IOP has just finished the last piece of work and is somewhere on its way to sleep.
            // Going to sleep takes it some microseconds with membarrier, so the pauses reach over all of that.
            const auto pause_end = std::chrono::steady_clock::now() + std::chrono::nanoseconds(rng() % ((rng() & 1) ? 1500 : 40000));
            while (std::chrono::steady_clock::now() < pause_end)
                __asm__ __volatile__("nop");
            const u32 way = rng() % 3;
            const u32 kicks_before = kicks.load(std::memory_order_acquire);
            if (way == 0)
                worker.PublishWatermark(++cycle);
            else if (way == 1)
            {
                worker.PostE2I(++cycle, 100, round);
                ++sent_items;
            }
            else
                worker.KickIop(1);
            const auto done = [&]() {
                return worker.PublishedPos() >= cycle && items.load(std::memory_order_acquire) == sent_items &&
                    (way != 2 || kicks.load(std::memory_order_acquire) != kicks_before);
            };
            const auto sent = std::chrono::steady_clock::now();
            for (u32 n = 1; !done(); ++n)
            {
                if ((n & 255) == 0 && std::chrono::steady_clock::now() - sent > std::chrono::milliseconds(250))
                {
                    if (worker.GetStats().parks == 0 || !worker.IsAsleep())
                        continue; // only slow: the host has not run it yet
                    ++result.lost;
                    worker.Wake();
                    while (!done())
                        std::this_thread::yield();
                    break;
                }
            }
        }
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        const Stats stats = worker.GetStats();
        result.sleeps = stats.parks;
        result.membarrier = stats.sleep_barrier_membarrier != 0;
        worker.Stop();
        return result;
    };
    const u32 rounds = x86p::envKnob("IOP_SLEEP_N", 200000);
    const auto report = [](const char* name, const Result& r) {
        std::printf("IOPSLEEP %-10s sleeps=%llu lost=%u membarrier=%d %.1f s\n", name,
            static_cast<unsigned long long>(r.sleeps), r.lost, r.membarrier, r.seconds);
    };
    const Result normal = run(SleepBarrier::Auto, rounds, 1);
    report("auto", normal);
    Check(normal.sleeps > rounds / 10, "the IOP slept often enough to test the handshake");
    Check(normal.lost == 0, "no wake-up is lost with the default sleep barrier");
    const Result fence = run(SleepBarrier::Fence, rounds / 2, 2);
    report("fence", fence);
    Check(fence.sleeps > rounds / 20 && fence.lost == 0, "no wake-up is lost with fences on both sides");
    // Proof that the suite can see the problem. Not every CPU reorders the store and the load here, so it is no failure
    // when nothing is lost (Cortex-A76 / A55: 0, Cortex-X4 and Oryon: about 20).
    const Result none = run(SleepBarrier::None, rounds, 3);
    report("none", none);
    std::printf("IOPSLEEP this CPU %s a missing barrier\n", none.lost ? "shows" : "does not show");
}
