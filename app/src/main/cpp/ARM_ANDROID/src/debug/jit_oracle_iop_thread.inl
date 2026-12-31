// SPDX-FileCopyrightText: 2026 EmuCoreX Contributors
// SPDX-License-Identifier: GPL-3.0+
// Included after the IOP fixture helpers in jit_oracle.cpp. Its parent includes
// IopThread/IopThread.h outside the oracle's anonymous namespace.
void IopThreadNativeTests()
{
    EmuCoreXOracleSetSkipEvents(1);
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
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

    // How long the IOP watches before it sleeps, and the idle time it reports. Both come from a counter of the CPU, not
    // from the system's clock, so they are held against that clock here.
    for (const u32 spin_us : {500u, 3000u, 20000u})
    {
        using Clock = std::chrono::steady_clock;
        const auto us = [](Clock::duration d) { return std::chrono::duration<double, std::micro>(d).count(); };
        Thread worker;
        Params params;
        params.mode = IopThreadMode::Threaded;
        params.idle_spin_ns = spin_us * 1000;
        params.run_slice = [](u64, u64 target) { return target; };
        // The counter of the CPU goes on while the phone is suspended (its screen off), steady_clock does not.
        const auto suspended = [] {
            timespec all{}, awake{};
            clock_gettime(CLOCK_MONOTONIC, &awake);
            clock_gettime(CLOCK_BOOTTIME, &all);
            return (all.tv_sec - awake.tv_sec) * 1e6 + (all.tv_nsec - awake.tv_nsec) / 1e3;
        };
        const double suspended_before = suspended();
        const auto begin = Clock::now();
        if (!worker.Start(std::move(params)))
        {
            Check(false, "the IOP starts for the test of its idle time");
            break;
        }
        double soonest = 1e9, wall = 0;
        for (u64 cycle = 1; cycle <= 15; ++cycle)
        {
            while (!worker.IsAsleep())
                std::this_thread::sleep_for(std::chrono::microseconds(20));
            const auto sent = Clock::now();
            worker.PublishWatermark(cycle);
            // The last time when it was not idle yet for sure: this thread may be held up as well.
            auto idle_from = sent;
            for (;;)
            {
                const auto look = Clock::now();
                if (worker.PublishedPos() >= cycle)
                    break;
                idle_from = look;
                std::this_thread::yield();
            }
            while (!worker.IsAsleep())
                std::this_thread::sleep_for(std::chrono::microseconds(20));
            soonest = std::min(soonest, us(Clock::now() - sent));
            // It may be held up on its way there, but it never goes to sleep early.
            if (us(Clock::now() - idle_from) < spin_us * 0.9 - 100)
                soonest = 0;
        }
        worker.KickIop(1);
        wall = us(Clock::now() - begin);
        const double idle_before = worker.GetStats().idle_ns / 1000.0;
        worker.Stop();
        const double stop = us(Clock::now() - begin) - wall, slept = std::max(suspended() - suspended_before, 0.0);
        const double idle = worker.GetStats().idle_ns / 1000.0;
        std::printf("IOPSLEEP watches %u us: asleep after %.0f us at best, idle %.0f of %.0f us, before the stop %.0f, which took %.0f us; the device was suspended for %.0f us\n", spin_us, soonest, idle, wall,
            idle_before, stop, slept);
        Check(soonest >= spin_us * 0.9 && soonest <= spin_us * 1.1 + 1000, "the IOP watches as long as it was told");
        Check(idle >= wall * 0.85 && idle <= (wall + slept) * 1.05, "the IOP reports the time it was idle");
    }
}

// Suite iop-lagwait: the EE waits for the IOP and sleeps in WFE meanwhile. It has to go on as soon as the IOP publishes a
// position within the bound, run what the IOP asks it for at once, and give up when it is told to stop. A wake-up that does
// not come shows as a wait that lasts until the event stream ends it, up to some 100 us later (1 ms on some CPUs).
void IopLagWaitTests()
{
    using namespace IopThread;
    using Clock = std::chrono::steady_clock;
    struct Result { u32 early = 0, waits = 0, calls = 0, wrong_calls = 0, items = 0; double publish = 0, call = 0, item = 0, hold = 0; };
    const auto run = [](bool sleeps, int rule, u32 rounds, u32 seed) {
        Result result;
        g_iopLagWaitRule = rule;
        Thread worker;
        std::atomic<s64> published{0};
        const auto now = [] { return static_cast<s64>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count()); };
        std::vector<double> after_publish, after_call, after_item, after_hold;
        std::atomic<s64> posted{0};
        std::mt19937 iop_rng(seed + 1);
        std::thread::id ee = std::this_thread::get_id();
        struct Call { s64 posted, ran; bool on_ee; std::thread::id ee; };
        Params params;
        params.mode = IopThreadMode::Threaded;
        params.lag = 100;
        params.lag_wait_sleeps = sleeps;
        params.run_slice = [&](u64 from, u64 target) {
            // A slice of 2..30 us, some with a call to the EE in the middle, which is waiting for this slice then.
            const auto work = [&](u32 ns) { const s64 end = now() + ns; while (now() < end) __asm__ __volatile__("nop"); };
            work(2000 + iop_rng() % 28000);
            const u32 what = iop_rng() & 3;
            if (what == 1)
            {
                // The call below stops the IOP, which wakes the EE by itself (membarrier). This has only the post.
                posted.store(now(), std::memory_order_relaxed);
                worker.PostI2E(I2EKind::SbusIrq);
                work(5000 + iop_rng() % 5000);
            }
            else if (what == 0)
            {
                Call call{now(), 0, false, ee};
                if (worker.CallOnEE([&call, &now] {
                        call.ran = now();
                        call.on_ee = std::this_thread::get_id() == call.ee;
                    }))
                {
                    ++result.calls;
                    result.wrong_calls += !call.on_ee;
                    after_call.push_back((call.ran - call.posted) / 1000.0);
                }
                work(1000 + iop_rng() % 5000);
            }
            published.store(now(), std::memory_order_relaxed);
            return std::max(from, target);
        };
        params.handle_i2e = [&](const I2EItem&) { after_item.push_back((now() - posted.load(std::memory_order_relaxed)) / 1000.0); };
        if (!worker.Start(std::move(params)))
            return result;
        std::mt19937 rng(seed);
        u64 cycle = 0;
        for (u32 round = 0; round < rounds; ++round)
        {
            cycle += 101 + rng() % 400;
            worker.PublishWatermark(cycle);
            const u64 waits = worker.GetStats().lag_spins;
            const bool reached = worker.CheckLag(cycle);
            const s64 back = now();
            const u64 pos = worker.PublishedPos();
            if (!reached || static_cast<s64>(cycle - pos) > 100)
                ++result.early;
            if (worker.GetStats().lag_spins != waits && pos == cycle)
            {
                ++result.waits;
                after_publish.push_back((back - published.load(std::memory_order_relaxed)) / 1000.0);
            }
            if (worker.MayHaveI2E())
                worker.DrainI2E();
            if (round % 4 == 0)
            {
                // A hold a slice away: the IOP says that it stands still right after the slice.
                worker.PublishWatermark(++cycle);
                const s64 asked = now();
                const ScopedHold hold(worker, HoldKind::Emulation);
                const s64 held = now(), end = published.load(std::memory_order_relaxed);
                if (worker.PublishedPos() < cycle)
                    ++result.early;
                if (end > asked)
                    after_hold.push_back((held - end) / 1000.0);
            }
        }
        worker.Stop();
        g_iopLagWaitRule = 0;
        // The median: a thread that Android moves or stops for a moment must not decide this.
        const auto middle = [](std::vector<double>& v) {
            if (v.empty())
                return 1e9;
            std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
            return v[v.size() / 2];
        };
        result.publish = middle(after_publish);
        result.call = middle(after_call);
        result.items = static_cast<u32>(after_item.size());
        result.item = middle(after_item);
        result.hold = middle(after_hold);
        return result;
    };
    const u32 rounds = x86p::envKnob("IOP_LAGWAIT_N", 20000);
    const auto report = [](const char* name, const Result& r) {
        std::printf("IOPLAG %-16s waits=%u early=%u calls=%u wrong=%u items=%u median: on after %.2f us, call run after %.2f us, item after %.2f us, held after %.2f us\n", name, r.waits, r.early,
            r.calls, r.wrong_calls, r.items, r.publish, r.call, r.item, r.hold);
    };
    const Result polling = run(false, 0, rounds, 1);
    report("polling", polling);
    const Result asleep = run(true, 0, rounds, 1);
    report("asleep", asleep);
    Check(polling.waits > rounds / 2 && asleep.waits > rounds / 2 && asleep.calls > rounds / 20 && asleep.items > rounds / 20, "the EE waited often enough, with calls of the IOP in between");
    Check(polling.early == 0 && asleep.early == 0, "the EE goes on only when the IOP is within the bound");
    Check(polling.wrong_calls == 0 && asleep.wrong_calls == 0, "the IOP's calls run on the EE thread");
    Check(asleep.publish < polling.publish + 3, "a position that is published ends the EE's sleep at once");
    Check(asleep.call < polling.call + 3, "a call of the IOP ends the EE's sleep at once");
    Check(asleep.hold < polling.hold + 3, "an IOP that stands still ends the EE's sleep at once");
    Check(asleep.item < polling.item + 3, "an item of the IOP ends the EE's sleep at once");
    const Result no_watch = run(true, 1, rounds / 4, 2);
    report("line not watched", no_watch);
    Check(no_watch.hold > polling.hold + 3, "the suite notices a hold that does not watch for the answer");
    Check(no_watch.publish > polling.publish + 3, "the suite notices a sleep that does not watch the position");
    const Result no_event = run(true, 2, rounds / 4, 3);
    report("post without sev", no_event);
    Check(no_event.item > polling.item + 3, "the suite notices a post that does not end the sleep");

    // The shortest slice: the IOP leaves less than that alone, unless something waits for it.
    {
        Thread worker;
        std::atomic<u32> items{0};
        Params params;
        params.mode = IopThreadMode::Threaded;
        params.lag = 100;
        params.min_slice = 1000;
        params.run_slice = [](u64, u64 target) { return target; };
        params.apply_item = [&items](const E2IItem&) { items.fetch_add(1, std::memory_order_release); };
        const bool started = worker.Start(std::move(params));
        Check(started, "the IOP starts for the test of the shortest slice");
        const auto comes = [&worker](u64 pos) {
            const auto until = Clock::now() + std::chrono::seconds(2);
            while (worker.PublishedPos() < pos && Clock::now() < until)
                std::this_thread::yield();
            return worker.PublishedPos() == pos;
        };
        if (started)
        {
            worker.PublishWatermark(999);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            Check(worker.PublishedPos() == 0, "the IOP does not run for less than the shortest slice");
            worker.PublishWatermark(1000);
            Check(comes(1000), "the IOP runs for the shortest slice");
            worker.PostE2I(1300, 100, 0);
            worker.PublishWatermark(1300);
            Check(comes(1300) && items.load(std::memory_order_acquire) == 1, "an item does not wait for the shortest slice");
            worker.PublishWatermark(1600);
            Check(worker.CheckLag(1600) && worker.PublishedPos() == 1600, "an EE that waits is not kept by the shortest slice");
            worker.PublishWatermark(1900);
            {
                const ScopedHold hold(worker, HoldKind::Emulation);
                Check(worker.PublishedPos() == 1900, "a hold is not kept by the shortest slice");
            }
            worker.Stop();
        }
    }

    // An IOP that never comes: the EE gives up once it is told to.
    for (const bool sleeps : {false, true})
    {
        Thread worker;
        std::atomic<bool> stop{false}, release{false};
        Params params;
        params.mode = IopThreadMode::Threaded;
        params.lag = 100;
        params.lag_wait_sleeps = sleeps;
        params.run_slice = [&release](u64 from, u64) {
            while (!release.load(std::memory_order_acquire))
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            return from;
        };
        params.should_stop = [&stop] { return stop.load(std::memory_order_acquire); };
        if (!worker.Start(std::move(params)))
        {
            Check(false, "the IOP starts for the test of a wait that is given up");
            break;
        }
        std::atomic<s64> asked{0};
        std::thread other([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            asked.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
            stop.store(true, std::memory_order_release);
        });
        worker.PublishWatermark(1000);
        const bool reached = worker.CheckLag(1000);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch() - Clock::duration(asked.load())).count();
        other.join();
        release.store(true, std::memory_order_release);
        worker.Stop();
        std::printf("IOPLAG gave up %.2f ms after it was told, sleeps=%d\n", ms, sleeps);
        Check(!reached && ms < 50, "the wait ends when the emulator stops");
    }
}
