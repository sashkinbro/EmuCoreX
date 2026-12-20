// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 2A SYS-1 & SYS-3 oracles: ARM64 WFE ShortSpinOn wake latency & stress,
// WorkSema/UserspaceSemaphore spin-wait stress, MTGS::ReadSpinLearner state machine,
// and AndroidAdpf::TestPolicy.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void SysWave2OptTests()
{
    // --- SYS-3a: ShortSpinOn untouched hardware WFE wake latency ---
    {
        std::atomic<s32> atom{0};
        std::array<u32, 5> samples_ns{};
        u64 max_wall_ns = 0;
        for (size_t i = 0; i < samples_ns.size(); ++i)
        {
            const auto t0 = std::chrono::steady_clock::now();
            samples_ns[i] = ShortSpinOn(atom, 0);
            const u64 wall_ns = static_cast<u64>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
            max_wall_ns = std::max(max_wall_ns, wall_ns);
        }
        std::array<u32, 5> sorted = samples_ns;
        std::sort(sorted.begin(), sorted.end());
        std::printf("WFE_LATENCY median_us=%.2f max_wall_us=%.2f samples_ns=[%u,%u,%u,%u,%u]\n",
            static_cast<double>(sorted[2]) / 1000.0,
            static_cast<double>(max_wall_ns) / 1000.0,
            samples_ns[0], samples_ns[1], samples_ns[2], samples_ns[3], samples_ns[4]);
        Check(max_wall_ns < 10'000'000ULL, "sys-wave2-opt ShortSpinOn WFE wakes in <10ms on untouched atomic");
    }

    // --- SYS-3b: ShortSpinOn producer-consumer (200 iterations) ---
    {
        constexpr u32 kIters = 200;
        u32 ok_count = 0;
        for (u32 i = 0; i < kIters; ++i)
        {
            std::atomic<s32> flag{0};
            std::thread prod([&]() {
                std::this_thread::sleep_for(std::chrono::microseconds(5));
                flag.store(1, std::memory_order_release);
            });
            u32 spins = 0;
            while (flag.load(std::memory_order_acquire) == 0 && spins < 10000)
            {
                ShortSpinOn(flag, 0);
                ++spins;
            }
            prod.join();
            if (flag.load(std::memory_order_acquire) == 1)
                ++ok_count;
        }
        Check(ok_count == kIters, "sys-wave2-opt ShortSpinOn 200 producer-consumer wakeups");
    }

    // --- SYS-3c: WorkSema (WaitForWorkWithSpin / WaitForEmptyWithSpin) & UserspaceSemaphore (WaitWithSpin) stress ---
    {
        constexpr u32 kItems = 500;
        Threading::WorkSema ws;
        std::atomic<u32> done_count{0};
        std::atomic<bool> stop{false};
        std::thread worker([&]() {
            while (true)
            {
                ws.WaitForWorkWithSpin();
                if (stop.load(std::memory_order_acquire))
                    break;
                done_count.fetch_add(1, std::memory_order_release);
            }
        });
        bool empty_ok = true;
        for (u32 i = 0; i < kItems; ++i)
        {
            ws.NotifyOfWork();
            if (!ws.WaitForEmptyWithSpin())
                empty_ok = false;
        }
        stop.store(true, std::memory_order_release);
        ws.NotifyOfWork();
        worker.join();
        ws.Kill();
        const bool dead_ok = !ws.WaitForEmptyWithSpin();
        Check(empty_ok && dead_ok && done_count.load(std::memory_order_acquire) >= 1,
            "sys-wave2-opt WorkSema WaitForWorkWithSpin/WaitForEmptyWithSpin/Kill 500 iters");
    }
    {
        constexpr u32 kItems = 500;
        Threading::UserspaceSemaphore sem;
        std::atomic<u32> received{0};
        std::thread waiter([&]() {
            for (u32 i = 0; i < kItems; ++i)
            {
                sem.WaitWithSpin();
                received.fetch_add(1, std::memory_order_relaxed);
            }
        });
        for (u32 i = 0; i < kItems; ++i)
            sem.Post();
        waiter.join();
        Check(received.load(std::memory_order_acquire) == kItems,
            "sys-wave2-opt UserspaceSemaphore WaitWithSpin 500 iters");
    }

    // --- SYS-3c2: Single-pulse WFE cap transitions cleanly across fast (25us) and sleep (300us) wakeups ---
    {
        for (const u32 delay_us : {25u, 300u})
        {
            Threading::WorkSema ws;
            std::atomic<bool> worker_ready{false};
            std::atomic<bool> done{false};
            ws.NotifyOfWork();
            std::thread worker([&]() {
                worker_ready.store(true, std::memory_order_release);
                std::this_thread::sleep_for(std::chrono::microseconds(delay_us));
                // WorkSema requires calling WaitForWorkWithSpin until it acknowledges empty/sleeping.
                while (!done.load(std::memory_order_acquire))
                    ws.WaitForWorkWithSpin();
            });
            while (!worker_ready.load(std::memory_order_acquire))
                std::this_thread::yield();
            const bool ws_ok = ws.WaitForEmptyWithSpin();
            done.store(true, std::memory_order_release);
            ws.NotifyOfWork();
            worker.join();

            Threading::UserspaceSemaphore sem;
            std::thread poster([&]() {
                std::this_thread::sleep_for(std::chrono::microseconds(delay_us));
                sem.Post();
            });
            sem.WaitWithSpin();
            poster.join();

            char label[128];
            std::snprintf(label, sizeof(label), "sys-wave2-opt WFE cap wakeup delay=%uus (WorkSema+UserspaceSemaphore)", delay_us);
            Check(ws_ok, label);
        }
    }

    // --- SYS-3d: MTGS::ReadSpinLearner state machine ---
    {
        MTGS::ReadSpinLearner l;
        bool ok = true;
        // Starts spinning
        ok &= l.ShouldSpin() && l.spinning;
        // Fast readbacks stay spinning
        l.RecordResult(true);
        l.RecordResult(true);
        ok &= l.ShouldSpin() && l.spinning && l.consecutive_slow == 0;
        // 3 slow readbacks keep spinning
        for (int i = 0; i < 3; ++i)
        {
            l.RecordResult(false);
            ok &= l.spinning;
        }
        // 4th slow readback transitions to sleep mode
        l.RecordResult(false);
        ok &= !l.spinning;
        // In sleep mode: 31 false, 32nd true (probe)
        for (int i = 0; i < 31; ++i)
            ok &= !l.ShouldSpin();
        ok &= l.ShouldSpin();
        // Failed probe stays in sleep mode
        l.RecordResult(false);
        ok &= !l.spinning;
        // Next 31 false, 32nd true
        for (int i = 0; i < 31; ++i)
            ok &= !l.ShouldSpin();
        ok &= l.ShouldSpin();
        // Fast probe transitions back to spinning
        l.RecordResult(true);
        ok &= l.spinning && l.consecutive_slow == 0 && l.sleep_count == 0;
        // Reset restores defaults
        for (int i = 0; i < 4; ++i) l.RecordResult(false);
        ok &= !l.spinning;
        l.Reset();
        ok &= l.spinning && l.consecutive_slow == 0 && l.sleep_count == 0;
        Check(ok, "sys-wave2-opt MTGS::ReadSpinLearner state transitions");
    }

    // --- SYS-1: AndroidAdpf policy & lifecycle smoke test ---
    AndroidAdpf::TestPolicy(Check);
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
