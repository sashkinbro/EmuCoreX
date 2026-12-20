// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 2C oracle (vu-wave2c-dispatch): verifies VU-1 multi-program / multi-entry
// O(1) fast dispatch cache, QuietCold warming + exact tier-up boundary,
// QuietDeclined caching, config mutation safety, and Reset generation invalidation.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
void RunVuWave2cDispatchTests()
{
    cpuinfo_initialize();
    const Pcsx2Config savedCfg = EmuConfig;
    const auto savedCache = EmuFolders::Cache;
    EmuConfig = Pcsx2Config();
    EmuConfig.Speedhacks.vuThread = false;
    EmuConfig.Speedhacks.vuFlagHack = false;
    EmuFolders::Cache.clear();
    if (!SysMemory::Allocate())
    {
        Check(false, "vu-wave2c-dispatch allocate VU memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    const ScopedGuard cleanup([&] {
        mvu_aot::HoldWorker(false);
        mvu_aot::TestHoldReadyPublication(false);
        mvu_aot::WaitWorker();
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        mvu_aot::ForceSynchronous(false);
        mvu_aot::CountEntries(false);
        mvu_aot::SetTierUpRuns(200);
        mvu_aot::SetJumpTierUpRuns(32);
        CpuMicroVU1.Reset();
        EmuConfig = savedCfg;
        EmuFolders::Cache = savedCache;
    });

    const u32 add = (15u << 21) | (2u << 16) | (1u << 11) | (3u << 6) | 0x28u;
    const u32 mul = (15u << 21) | (2u << 16) | (1u << 11) | (4u << 6) | 0x2au;
    const u32 esum = 0x8000077eu | (1u << 11);
    const u32 div = 0x800003bcu | (1u << 11) | (2u << 16);

    auto makeBranchProg = [&](u32 markerA, u32 markerB) {
        std::vector<u32> code;
        for (u32 pc = 0x80; pc <= 0xc0; pc += 8) code.insert(code.end(), {NOP_L, NOP_U});
        const auto put = [&](u32 pc, u32 lower, u32 upper = NOP_U) {
            code[(pc - 0x80) / 4] = lower;
            code[(pc - 0x80) / 4 + 1] = upper;
        };
        put(0x80, esum, add);
        put(0x88, div, mul);
        put(0x90, (0x20u << 25) | 3u, add); // B +3 -> 0xb0
        put(0x98, (8u << 25) | (11u << 16) | markerB);
        put(0xb0, (8u << 25) | (10u << 16) | markerA, add);
        put(0xb8, NOP_L, NOP_U | 0x40000000u);
        return code;
    };

    // 1. Multi-program alternation (4 distinct microprograms rotated in a loop)
    {
        std::array<std::vector<u32>, 4> progs = {
            makeBranchProg(0x111, 0x211),
            makeBranchProg(0x122, 0x222),
            makeBranchProg(0x133, 0x233),
            makeBranchProg(0x144, 0x244),
        };
        std::array<Snapshot, 4> expected{};
        std::array<std::array<u32, 12>, 4> expRings{};
        std::array<u32, 12> rings{};
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        mvu_aot::ForceSynchronous(false);
        CpuMicroVU1.Reset();
        for (size_t i = 0; i < 4; ++i)
            expected[i] = RunPersistedVU(1, progs[i], 0x80, 128, false, expRings[i]);

        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        mvu_aot::ForceSynchronous(true);
        mvu_aot::CountEntries(true);
        CpuMicroVU1.Reset();
        // Warm up each of the 4 distinct microprograms into AOT.
        for (size_t i = 0; i < 4; ++i)
        {
            rings = {};
            const auto actual = RunPersistedVU(1, progs[i], 0x80, 128, false, rings);
            Compare(expected[i], actual, "vu-wave2c-dispatch multi-prog cold native parity");
        }
        mvu_aot::ForceSynchronous(false);
        // Prime the 8-slot programCache & 4-slot fastEntries in async mode.
        for (int round = 0; round < 3; ++round)
            for (size_t i = 0; i < 4; ++i)
            {
                mvu_aot::WaitWorker();
                rings = {};
                RunPersistedVU(1, progs[i], 0x80, 128, false, rings);
            }
        Check(mvu_aot::PendingCount() == 0 && mvu_aot::ReadyCountForTest() == 0,
            "vu-wave2c-dispatch multi-prog warmup drained");

        const auto before = mvu_aot::GetStats();
        for (int round = 0; round < 8; ++round)
        {
            for (size_t i = 0; i < 4; ++i)
            {
                rings = {};
                const auto actual = RunPersistedVU(1, progs[i], 0x80, 128, false, rings);
                Compare(expected[i], actual, "vu-wave2c-dispatch multi-prog alternating parity");
            }
        }
        const auto after = mvu_aot::GetStats();
        Check(after.dispatchFastEntries == before.dispatchFastEntries + 32 &&
            after.dispatchSlowKeys == before.dispatchSlowKeys,
            "vu-wave2c-dispatch 4-prog alternation hits 32/32 fast path");
        std::printf("VU_W2C_MULTI_PROG fast=%llu slow=%llu\n",
            static_cast<unsigned long long>(after.dispatchFastEntries - before.dispatchFastEntries),
            static_cast<unsigned long long>(after.dispatchSlowKeys - before.dispatchSlowKeys));
    }

    // 2. Multi-entry alternation within one microprogram (3 entry PCs: 0x80, 0xD0, 0x120)
    {
        std::vector<u32> code;
        for (u32 pc = 0x80; pc <= 0x160; pc += 8) code.insert(code.end(), {NOP_L, NOP_U});
        const auto put = [&](u32 pc, u32 lower, u32 upper = NOP_U) {
            code[(pc - 0x80) / 4] = lower;
            code[(pc - 0x80) / 4 + 1] = upper;
        };
        const u32 entries[3] = {0x80, 0xD0, 0x120};
        const u32 markers[3] = {0x501, 0x502, 0x503};
        for (size_t i = 0; i < 3; ++i)
        {
            const u32 base = entries[i];
            put(base + 0x00, esum, add);
            put(base + 0x08, (0x20u << 25) | 3u, mul); // B +3 -> base + 0x28
            put(base + 0x10, (8u << 25) | (11u << 16) | (markers[i] + 0x10u));
            put(base + 0x28, (8u << 25) | (10u << 16) | markers[i], add);
            put(base + 0x30, NOP_L, NOP_U | 0x40000000u);
        }
        std::array<Snapshot, 3> expected{};
        std::array<u32, 12> rings{};
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        mvu_aot::ForceSynchronous(false);
        CpuMicroVU1.Reset();
        for (size_t i = 0; i < 3; ++i)
            expected[i] = RunPersistedVU(1, code, 0x80, 128, false, rings, entries[i]);

        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        mvu_aot::ForceSynchronous(true);
        CpuMicroVU1.Reset();
        for (size_t i = 0; i < 3; ++i)
        {
            rings = {};
            const auto actual = RunPersistedVU(1, code, 0x80, 128, false, rings, entries[i]);
            Compare(expected[i], actual, "vu-wave2c-dispatch multi-entry cold native parity");
        }
        mvu_aot::ForceSynchronous(false);
        for (int round = 0; round < 3; ++round)
            for (size_t i = 0; i < 3; ++i)
            {
                mvu_aot::WaitWorker();
                rings = {};
                RunPersistedVU(1, code, 0x80, 128, false, rings, entries[i]);
            }
        const auto before = mvu_aot::GetStats();
        for (int round = 0; round < 8; ++round)
        {
            for (size_t i = 0; i < 3; ++i)
            {
                rings = {};
                const auto actual = RunPersistedVU(1, code, 0x80, 128, false, rings, entries[i]);
                Compare(expected[i], actual, "vu-wave2c-dispatch multi-entry alternating parity");
            }
        }
        const auto after = mvu_aot::GetStats();
        Check(after.dispatchFastEntries == before.dispatchFastEntries + 24 &&
            after.dispatchSlowKeys == before.dispatchSlowKeys,
            "vu-wave2c-dispatch 3-entry alternation hits 24/24 fast path");
        std::printf("VU_W2C_MULTI_ENTRY fast=%llu slow=%llu\n",
            static_cast<unsigned long long>(after.dispatchFastEntries - before.dispatchFastEntries),
            static_cast<unsigned long long>(after.dispatchSlowKeys - before.dispatchSlowKeys));
    }

    // 3. QuietCold warming + exact tier-up boundary (SetTierUpRuns(16))
    {
        auto code = makeBranchProg(0x601, 0x602);
        std::array<u32, 12> rings{};
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        mvu_aot::ForceSynchronous(false);
        const auto expected = RunPersistedVU(1, code, 0x80, 128, true, rings);

        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        mvu_aot::ForceSynchronous(false);
        mvu_aot::SetTierUpRuns(16);
        CpuMicroVU1.Reset();
        const auto before = mvu_aot::GetStats();
        for (int run = 0; run < 15; ++run)
        {
            rings = {};
            const auto actual = RunPersistedVU(1, code, 0x80, 128, false, rings);
            Compare(expected, actual, "vu-wave2c-dispatch QuietCold parity");
        }
        const auto after15 = mvu_aot::GetStats();
        Check(after15.dispatchSlowKeys == before.dispatchSlowKeys + 1 &&
            after15.dispatchFastEntries == before.dispatchFastEntries + 14,
            "vu-wave2c-dispatch QuietCold runs 1..15 = 1 slow + 14 fast");

        // Config mutation must force slow path on QuietCold.
        const bool savedFastCdvd = EmuConfig.Speedhacks.fastCDVD;
        EmuConfig.Speedhacks.fastCDVD = !savedFastCdvd;
        mvu_aot::SetTierUpRuns(32); // keep cold for the config check
        const auto cfgBefore = mvu_aot::GetStats();
        rings = {};
        RunPersistedVU(1, code, 0x80, 128, false, rings);
        const auto cfgAfter = mvu_aot::GetStats();
        Check(cfgAfter.dispatchSlowKeys == cfgBefore.dispatchSlowKeys + 1 &&
            cfgAfter.dispatchFastEntries == cfgBefore.dispatchFastEntries,
            "vu-wave2c-dispatch QuietCold config mutation forces slow path");
        EmuConfig.Speedhacks.fastCDVD = savedFastCdvd;

        // Now cross the exact tier-up boundary (runs is 16 -> set threshold to 17).
        mvu_aot::SetTierUpRuns(17);
        const auto bndBefore = mvu_aot::GetStats();
        rings = {};
        RunPersistedVU(1, code, 0x80, 128, false, rings);
        const auto bndAfter = mvu_aot::GetStats();
        Check(bndAfter.dispatchSlowKeys == bndBefore.dispatchSlowKeys + 1 &&
            bndAfter.dispatchFastEntries == bndBefore.dispatchFastEntries,
            "vu-wave2c-dispatch QuietCold tier-up boundary exits to slow path");
        // Let the submitted AOT job finish and publish, then verify transition to Native fast path.
        for (int run = 0; run < 8; ++run)
        {
            mvu_aot::WaitWorker();
            rings = {};
            RunPersistedVU(1, code, 0x80, 128, false, rings);
        }
        const auto natBefore = mvu_aot::GetStats();
        rings = {};
        const auto natActual = RunPersistedVU(1, code, 0x80, 128, false, rings);
        Compare(expected, natActual, "vu-wave2c-dispatch QuietCold->Native transition parity");
        const auto natAfter = mvu_aot::GetStats();
        Check(natAfter.dispatchFastEntries == natBefore.dispatchFastEntries + 1 &&
            natAfter.dispatchSlowKeys == natBefore.dispatchSlowKeys,
            "vu-wave2c-dispatch transitions cleanly from QuietCold to Native fast path");
        mvu_aot::SetTierUpRuns(200);
    }

    // 4. QuietDeclined caching + config mutation safety + Reset invalidation
    {
        // Single linear non-looping block is declined by RegionTier ("single block, no loop").
        std::vector<u32> singleBlock = {
            esum, add,
            (8u << 25) | (10u << 16) | 0x777u, mul,
            NOP_L, NOP_U | 0x40000000u,
            NOP_L, NOP_U,
        };
        std::array<u32, 12> rings{};
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        mvu_aot::ForceSynchronous(false);
        const auto expected = RunPersistedVU(1, singleBlock, 0x80, 128, true, rings);

        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        mvu_aot::SetTierUpRuns(1);
        mvu_aot::ForceSynchronous(true);
        CpuMicroVU1.Reset();
        // Run once synchronously so RegionTier declines and records it.
        rings = {};
        const auto declinedRun = RunPersistedVU(1, singleBlock, 0x80, 128, false, rings);
        Compare(expected, declinedRun, "vu-wave2c-dispatch declined single-block parity");

        mvu_aot::ForceSynchronous(false);
        // Prime QuietDeclined slot.
        rings = {};
        RunPersistedVU(1, singleBlock, 0x80, 128, false, rings);
        const auto before = mvu_aot::GetStats();
        for (int run = 0; run < 20; ++run)
        {
            rings = {};
            const auto actual = RunPersistedVU(1, singleBlock, 0x80, 128, false, rings);
            Compare(expected, actual, "vu-wave2c-dispatch QuietDeclined parity");
        }
        const auto after = mvu_aot::GetStats();
        Check(after.dispatchFastEntries == before.dispatchFastEntries + 20 &&
            after.dispatchSlowKeys == before.dispatchSlowKeys,
            "vu-wave2c-dispatch QuietDeclined hits 20/20 fast path");

        // Config mutation forces slow path on QuietDeclined.
        const bool savedFastCdvd = EmuConfig.Speedhacks.fastCDVD;
        EmuConfig.Speedhacks.fastCDVD = !savedFastCdvd;
        const auto cfgBefore = mvu_aot::GetStats();
        rings = {};
        RunPersistedVU(1, singleBlock, 0x80, 128, false, rings);
        const auto cfgAfter = mvu_aot::GetStats();
        Check(cfgAfter.dispatchSlowKeys == cfgBefore.dispatchSlowKeys + 1 &&
            cfgAfter.dispatchFastEntries == cfgBefore.dispatchFastEntries,
            "vu-wave2c-dispatch QuietDeclined config mutation forces slow path");
        EmuConfig.Speedhacks.fastCDVD = savedFastCdvd;

        // Reset / generation invalidation forces slow path on first call.
        CpuMicroVU1.Reset();
        const auto rstBefore = mvu_aot::GetStats();
        rings = {};
        RunPersistedVU(1, singleBlock, 0x80, 128, false, rings);
        const auto rstAfter = mvu_aot::GetStats();
        Check(rstAfter.dispatchSlowKeys == rstBefore.dispatchSlowKeys + 1 &&
            rstAfter.dispatchFastEntries == rstBefore.dispatchFastEntries,
            "vu-wave2c-dispatch Reset invalidates fast dispatch cache");
        mvu_aot::SetTierUpRuns(200);
    }
}
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
