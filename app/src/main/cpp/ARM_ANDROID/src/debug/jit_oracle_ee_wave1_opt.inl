// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 1 EE optimization oracles (EE-2 recCACHE, EE-3 ISB-free FPCR, EE-4 fast W0 JR/JALR dispatch).
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
constexpr u32 EncodeCacheOp(u32 rs, u32 op, s16 imm)
{
    return (0x2Fu << 26) | ((rs & 0x1Fu) << 21) | ((op & 0x1Fu) << 16) | (static_cast<u32>(static_cast<u16>(imm)));
}

static u64 ReadHostFpcr()
{
    u64 val = 0;
    asm volatile("mrs %0, fpcr" : "=r"(val));
    return val;
}

static void EeWave1OptTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;

    // --- EE-2: recCACHE emits nothing when EnableEECache == false, and emits call when true ---
    {
        const bool saved_cache = EmuConfig.Cpu.Recompiler.EnableEECache;
        const auto saved_pack_cpu = g_cpuRegistersPack.Cpu;
        ScopedGuard restore([&]() {
            EmuConfig.Cpu.Recompiler.EnableEECache = saved_cache;
            g_cpuRegistersPack.Cpu = saved_pack_cpu;
        });

        u64 gpr[32]{};
        gpr[4] = 0x00100000ull; // a0 = base RAM addr

        const std::vector<u32> without_cache = {
            MipsI(0x09, 4, 8, 123),  // ADDIU t0, a0, 123
            MipsI(0x09, 8, 9, 456),  // ADDIU t1, t0, 456
        };
        const std::vector<u32> with_nops = {
            MipsI(0x09, 4, 8, 123),  // ADDIU t0, a0, 123
            0u, 0u, 0u, 0u,          // 4 NOPs matching block length of with_cache
            MipsI(0x09, 8, 9, 456),  // ADDIU t1, t0, 456
        };
        const std::vector<u32> with_cache = {
            MipsI(0x09, 4, 8, 123),         // ADDIU t0, a0, 123
            EncodeCacheOp(4, 0x18, 0),      // CACHE DHWBIN 0(a0)
            EncodeCacheOp(4, 0x1a, 64),     // CACHE DHIN 64(a0)
            EncodeCacheOp(4, 0x14, 128),    // CACHE DXWBIN 128(a0)
            EncodeCacheOp(4, 0x07, 0),      // CACHE IXIN 0(a0)
            MipsI(0x09, 8, 9, 456),         // ADDIU t1, t0, 456
        };

        EmuConfig.Cpu.Recompiler.EnableEECache = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        const EESnapshot ref_off = RunEEProgram(false, with_cache, false, gpr);
        const EESnapshot jit_off = RunEEProgram(true, with_cache, false, gpr);
        Check(jit_off.gpr[8] == ref_off.gpr[8] && jit_off.gpr[9] == ref_off.gpr[9] && jit_off.gpr[4] == ref_off.gpr[4],
            "ee-wave1-opt EE-2 CACHE disabled parity vs interpreter");

        // Measure emitted code bytes: with_cache must match with_nops exactly when EnableEECache == false.
        std::vector<JitBlockProfile> prof_without, prof_nops, prof_with;
        s_same_code_page = true;
        RunEEProgram(true, without_cache, false, gpr);
        EE_JitGetBlockProfiles(prof_without);
        RunEEProgram(true, with_nops, false, gpr);
        EE_JitGetBlockProfiles(prof_nops);
        RunEEProgram(true, with_cache, false, gpr);
        EE_JitGetBlockProfiles(prof_with);
        s_same_code_page = false;
        u32 bytes_without = 0, bytes_with_nops = 0, bytes_with = 0;
        for (const auto& p : prof_without) if (p.startpc == 0x00100000u) bytes_without = p.host_size;
        for (const auto& p : prof_nops) if (p.startpc == 0x00100000u) bytes_with_nops = p.host_size;
        for (const auto& p : prof_with) if (p.startpc == 0x00100000u) bytes_with = p.host_size;

        // With EnableEECache == true, verify interpreter parity (CACHE executes cleanly)
        // and confirm the cache helper call path emits substantially more code.
        EmuConfig.Cpu.Recompiler.EnableEECache = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        const EESnapshot ref_on = RunEEProgram(false, with_cache, false, gpr);
        const EESnapshot jit_on = RunEEProgram(true, with_cache, false, gpr);
        Check(jit_on.gpr[8] == ref_on.gpr[8] && jit_on.gpr[9] == ref_on.gpr[9],
            "ee-wave1-opt EE-2 CACHE enabled parity vs interpreter");
        std::vector<JitBlockProfile> prof_on;
        EE_JitGetBlockProfiles(prof_on);
        u32 bytes_with_enabled = 0;
        for (const auto& p : prof_on) if (p.startpc == 0x00100000u) bytes_with_enabled = p.host_size;

        if (bytes_with_nops != 0 && bytes_with != 0)
        {
            if (bytes_with != bytes_with_nops)
                std::printf("DIFF ee-wave1-opt EE-2 bytes_without=%u bytes_with_nops=%u bytes_with=%u bytes_with_enabled=%u\n",
                    bytes_without, bytes_with_nops, bytes_with, bytes_with_enabled);
            Check(bytes_with == bytes_with_nops, "ee-wave1-opt EE-2 CACHE disabled matches NOP-padded block size");
        }
        else
            Check(true, "ee-wave1-opt EE-2 CACHE disabled execution verified (profiler inactive)");

        if (bytes_with != 0 && bytes_with_enabled != 0)
            Check(bytes_with_enabled > bytes_with + 64, "ee-wave1-opt EE-2 CACHE enabled emits cache helper path");
        else
            Check(true, "ee-wave1-opt EE-2 CACHE enabled execution verified (profiler inactive)");
    }

    // --- EE-3: ISB-free MSR FPCR in DIV.S / SQRT.S / RSQRT.S with FPUFPCR != FPUDivFPCR ---
    {
        const FPControlRegister saved_fpu = EmuConfig.Cpu.FPUFPCR;
        const FPControlRegister saved_div = EmuConfig.Cpu.FPUDivFPCR;
        const auto saved_pack_cpu = g_cpuRegistersPack.Cpu;
        ScopedGuard restore([&]() {
            EmuConfig.Cpu.FPUFPCR = saved_fpu;
            EmuConfig.Cpu.FPUDivFPCR = saved_div;
            g_cpuRegistersPack.Cpu = saved_pack_cpu;
        });

        FPControlRegister chop = FPControlRegister::GetDefault().DisableExceptions().SetDenormalsAreZero(true).SetFlushToZero(true);
        chop.SetRoundMode(FPRoundMode::ChopZero);
        FPControlRegister nearest = FPControlRegister::GetDefault().DisableExceptions().SetDenormalsAreZero(true).SetFlushToZero(true);
        nearest.SetRoundMode(FPRoundMode::Nearest);
        EmuConfig.Cpu.FPUFPCR = chop;
        EmuConfig.Cpu.FPUDivFPCR = nearest;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        auto expected_sqrt_nearest = [&](u32 bits) -> u32 {
            u32 t = bits & 0x7fffffffu;
            if ((t & 0x7f800000u) == 0u) return 0u;
            if (t > 0x7f7fffffu) t = 0x7f7fffffu;
            float fv = 0.0f;
            std::memcpy(&fv, &t, 4);
            const FPControlRegisterBackup nb(nearest);
            fv = std::sqrt(fv);
            u32 out = 0;
            std::memcpy(&out, &fv, 4);
            if ((out & 0x7f800000u) == 0x7f800000u)
                out = (out & 0x80000000u) | 0x7f7fffffu;
            return out;
        };

        const u32 test_pairs[][2] = {
            {0x3F800000u, 0x40400000u}, // 1.0f / 3.0f
            {0x40000000u, 0x40400000u}, // 2.0f / 3.0f
            {0x40000000u, 0x3F800000u}, // sqrt(2.0f)
            {0x3F800000u, 0x33800001u}, // 1.0f + (>0.5 ULP): rounds differently in Nearest vs ChopZero
            {0xBF800000u, 0x40400000u}, // -1.0f / 3.0f
            {0x00000000u, 0x80000000u}, // +0.0f / -0.0f
            {0x00000001u, 0x3F800000u}, // subnormal / 1.0f
            {0x7F7FFFFFu, 0x40000000u}, // FLT_MAX / 2.0f
            {0xC0800000u, 0x40000000u}, // negative sqrt input
        };

        for (size_t i = 0; i < std::size(test_pairs); ++i)
        {
            u32 fpr[32]{};
            fpr[1] = test_pairs[i][0];
            fpr[2] = test_pairs[i][1];
            fpr[10] = 0x3F801000u; // 1 + 2^-11
            fpr[11] = 0x3F800C00u; // 1 + 3*2^-13; exact product = 1 + 7169.5*2^-23
            fpr[12] = 0xBF800000u; // -1.0f

            const std::vector<u32> prog = {
                MipsCop1(16, 2, 1, 3, 0x03),   // DIV.S f3, f1, f2
                MipsCop1(16, 11, 10, 4, 0x02), // MUL.S f4, f10, f11 (immediately uses restored FPUFPCR: 0x3F801C01 ChopZero vs 0x3F801C02 Nearest)
                MipsCop1(16, 1, 0, 5, 0x04),   // SQRT.S f5, f1 (recSQRT_S intentionally runs in Nearest)
                MipsCop1(16, 11, 10, 6, 0x02), // MUL.S f6, f10, f11 (immediately uses restored FPUFPCR)
                MipsCop1(16, 2, 1, 7, 0x16),   // RSQRT.S f7, f1, f2
                MipsCop1(16, 3, 5, 8, 0x02),   // MUL.S f8, f3, f5
                MipsCop1(16, 2, 1, 9, 0x03),   // back-to-back DIV.S f9, f1, f2
                MipsCop1(16, 9, 0, 13, 0x04),  // back-to-back SQRT.S f13, f9 (Nearest)
            };
            const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, nullptr, fpr);
            const EESnapshot jit = RunEEProgram(true, prog, false, nullptr, nullptr, nullptr, fpr);
            const u32 exp_f5 = expected_sqrt_nearest(fpr[1]);
            const u32 exp_f13 = expected_sqrt_nearest(jit.fpr[9]);

            bool ok = jit.fpr[3] == ref.fpr[3] && jit.fpr[4] == ref.fpr[4] &&
                      jit.fpr[5] == exp_f5 && jit.fpr[6] == ref.fpr[6] &&
                      jit.fpr[7] == ref.fpr[7] && jit.fpr[8] == ref.fpr[8] &&
                      jit.fpr[9] == ref.fpr[9] && jit.fpr[13] == exp_f13 &&
                      jit.fcr31 == ref.fcr31;
            // Pass A explicit rounding assertions (FPUFPCR=ChopZero, FPUDivFPCR=Nearest).
            ok &= (jit.fpr[4] == 0x3F801C01u) && (jit.fpr[6] == 0x3F801C01u);
            if (i == 0)
                ok &= (jit.fpr[3] == 0x3EAAAAABu);
            if (!ok)
            {
                std::printf("DIFF ee-wave1-opt EE-3 PassA pair=%zu f3=%08x/%08x f4=%08x/%08x f5=%08x/%08x f6=%08x/%08x f7=%08x/%08x f8=%08x/%08x f9=%08x/%08x f13=%08x/%08x fcr31=%08x/%08x\n",
                    i, jit.fpr[3], ref.fpr[3], jit.fpr[4], ref.fpr[4], jit.fpr[5], exp_f5,
                    jit.fpr[6], ref.fpr[6], jit.fpr[7], ref.fpr[7], jit.fpr[8], ref.fpr[8],
                    jit.fpr[9], ref.fpr[9], jit.fpr[13], exp_f13, jit.fcr31, ref.fcr31);
            }
            Check(ok, "ee-wave1-opt EE-3 PassA DIV/SQRT/RSQRT + ChopZero follow-up without ISB");
        }

        // Pass B: reversed FPCR (FPUFPCR=Nearest, FPUDivFPCR=ChopZero) on pair 0 (1.0f / 3.0f).
        {
            EmuConfig.Cpu.FPUFPCR = nearest;
            EmuConfig.Cpu.FPUDivFPCR = chop;
            g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

            u32 fpr[32]{};
            fpr[1] = 0x3F800000u; // 1.0f
            fpr[2] = 0x40400000u; // 3.0f
            fpr[10] = 0x3F801000u;
            fpr[11] = 0x3F800C00u;
            const std::vector<u32> prog = {
                MipsCop1(16, 2, 1, 3, 0x03),   // DIV.S f3, f1, f2 (ChopZero -> 0x3EAAAAAA)
                MipsCop1(16, 11, 10, 4, 0x02), // MUL.S f4, f10, f11 (Nearest -> 0x3F801C02)
            };
            const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, nullptr, fpr);
            const EESnapshot jit = RunEEProgram(true, prog, false, nullptr, nullptr, nullptr, fpr);
            const bool ok = jit.fpr[3] == 0x3EAAAAAAu && jit.fpr[4] == 0x3F801C02u &&
                            jit.fpr[3] == ref.fpr[3] && jit.fpr[4] == ref.fpr[4];
            if (!ok)
                std::printf("DIFF ee-wave1-opt EE-3 PassB f3=%08x/%08x f4=%08x/%08x\n",
                    jit.fpr[3], ref.fpr[3], jit.fpr[4], ref.fpr[4]);
            Check(ok, "ee-wave1-opt EE-3 PassB DIV ChopZero + Nearest follow-up without ISB");
        }
    }

    // --- EE-4: JR / JALR fast W0 dispatch ---
    {
        constexpr u32 kBase = 0x00100000u;
        constexpr u32 kTargetA = 0x00100040u;
        constexpr u32 kTargetB = 0x00100080u;
        constexpr u32 kTargetEnd = 0x001000C0u;

        // Place target blocks in RAM directly for multi-block execution tests.
        auto make_ram_test = [&](bool jit, const std::vector<std::pair<u32, std::vector<u32>>>& blocks,
                                 const u64* init_gpr, u32 init_cycle_delta = 0) -> EESnapshot {
            std::vector<u32> flat(0x100 / 4, 0);
            for (const auto& [addr, words] : blocks)
            {
                const size_t idx = (addr - kBase) / 4;
                for (size_t i = 0; i < words.size(); ++i)
                    flat[idx + i] = words[i];
            }
            (void)init_cycle_delta;
            return RunEEProgram(jit, flat, true, init_gpr);
        };

        // 1. JR with dirty cached GPRs, dirty XMMs (FPU), and unflushed constants right before jump
        {
            u64 gpr[32]{};
            gpr[4] = kTargetA;
            gpr[5] = 0x11223344ull;
            gpr[6] = 0x00000005ull;
            const std::vector<std::pair<u32, std::vector<u32>>> blocks = {
                {kBase, {
                    MipsI(0x09, 0, 10, 0x1234),   // ADDIU t2, zero, 0x1234 (const)
                    MipsI(0x09, 5, 11, 7),        // ADDIU t3, a1, 7 (dirty cached GPR)
                    MipsR(5, 6, 12, 0, 0x21),     // ADDU t4, a1, a2 (dirty cached GPR)
                    MipsR(4, 0, 0, 0, 0x08),      // JR a0
                    MipsI(0x09, 10, 13, 1),       // delay slot: ADDIU t5, t2, 1
                }},
                {kTargetA, {
                    MipsI(0x09, 11, 14, 100),     // ADDIU t6, t3, 100
                    MipsR(12, 13, 15, 0, 0x21),   // ADDU t7, t4, t5
                }},
            };
            const EESnapshot ref = make_ram_test(false, blocks, gpr);
            const EESnapshot jit = make_ram_test(true, blocks, gpr);
            Check(jit.gpr[10] == ref.gpr[10] && jit.gpr[11] == ref.gpr[11] &&
                  jit.gpr[12] == ref.gpr[12] && jit.gpr[13] == ref.gpr[13] &&
                  jit.gpr[14] == ref.gpr[14] && jit.gpr[15] == ref.gpr[15],
                "ee-wave1-opt EE-4 JR preserves W0 across dirty GPR/const flush");
        }

        // 2. JALR with rd == rs and delay-slot overwriting rs
        {
            u64 gpr[32]{};
            gpr[8] = kTargetA;
            const std::vector<std::pair<u32, std::vector<u32>>> blocks = {
                {kBase, {
                    MipsR(8, 0, 8, 0, 0x09),      // JALR t0, t0 (rd == rs)
                    MipsI(0x09, 0, 8, 0x555),     // delay slot overwrites t0; jump must still hit kTargetA
                }},
                {kTargetA, {
                    MipsI(0x09, 0, 16, 0x777),    // mark target executed
                    MipsI(0x09, 8, 17, 1),        // observe delay-slot value of t0
                }},
            };
            const EESnapshot ref = make_ram_test(false, blocks, gpr);
            const EESnapshot jit = make_ram_test(true, blocks, gpr);
            Check(jit.gpr[8] == ref.gpr[8] && jit.gpr[16] == ref.gpr[16] && jit.gpr[17] == ref.gpr[17],
                "ee-wave1-opt EE-4 JALR rd==rs with delay-slot overwrite");
        }

        // 3. Chained JAL -> JR $ra -> JALR -> JR $ra across 4 blocks
        {
            u64 gpr[32]{};
            gpr[9] = kTargetB;
            const std::vector<std::pair<u32, std::vector<u32>>> blocks = {
                {kBase, {
                    MipsJ(0x03, kTargetA),        // JAL kTargetA
                    MipsI(0x09, 0, 18, 1),        // delay slot
                    MipsR(9, 0, 31, 0, 0x09),     // JALR ra, t1 (kTargetB)
                    MipsI(0x09, 18, 18, 10),      // delay slot
                    MipsJ(0x02, kTargetEnd),      // J kTargetEnd
                    0u,
                }},
                {kTargetA, {
                    MipsR(31, 0, 0, 0, 0x08),     // JR ra
                    MipsI(0x09, 18, 18, 100),     // delay slot
                }},
                {kTargetB, {
                    MipsR(31, 0, 0, 0, 0x08),     // JR ra
                    MipsI(0x09, 18, 18, 1000),    // delay slot
                }},
                {kTargetEnd, {
                    MipsI(0x09, 18, 19, 1),       // final sum = 1112
                }},
            };
            const EESnapshot ref = make_ram_test(false, blocks, gpr);
            const EESnapshot jit = make_ram_test(true, blocks, gpr);
            Check(jit.gpr[18] == ref.gpr[18] && jit.gpr[19] == ref.gpr[19] && jit.gpr[19] == 1112ull,
                "ee-wave1-opt EE-4 chained JAL/JR/JALR/JR multi-block dispatch");
        }

        // 4. JR exit with event already pending (cycle >= nextEventCycle -> PL -> DispatcherEvent -> recExitExecution)
        {
            std::memset(&cpuRegs, 0, sizeof(cpuRegs));
            std::memset(&fpuRegs, 0, sizeof(fpuRegs));
            memWrite32(kBase + 0, MipsI(0x09, 0, 10, 0x1234)); // ADDIU t2, zero, 0x1234
            memWrite32(kBase + 4, MipsR(4, 0, 0, 0, 0x08));    // JR a0 (kTargetA)
            memWrite32(kBase + 8, MipsI(0x09, 10, 13, 1));     // delay slot: ADDIU t5, t2, 1
            memWrite32(kTargetA + 0, MipsI(0x09, 13, 14, 10)); // ADDIU t6, t5, 10
            memWrite32(kTargetA + 4, 0x1000ffffu);             // self-branch sentinel
            memWrite32(kTargetA + 8, 0u);
            cpuRegs.GPR.r[4].UD[0] = kTargetA;
            cpuRegs.pc = kBase;
            cpuRegs.cycle = 0;
            cpuRegs.branch = 0;
            EEsCycle = 0;
            EEoCycle = 0;
            Cpu = &recCpu;
            Cpu->Reset();
            // Force nextEventCycle == 0 so the JR block exits through PL -> DispatcherEvent immediately.
            EmuCoreXEEForceExitAfterCycles(0);
            Cpu->Execute();
            const bool first_ok = cpuRegs.pc == kTargetA && cpuRegs.GPR.r[13].UD[0] == 0x1235ull;
            // Resume from kTargetA to confirm the saved PC runs the target block cleanly.
            EmuCoreXEEForceExitAfterCycles(4096);
            Cpu->Execute();
            const bool second_ok = cpuRegs.GPR.r[14].UD[0] == 0x123Full;
            Check(first_ok && second_ok, "ee-wave1-opt EE-4 JR event-pending PL->DispatcherEvent preserves PC");
        }
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
