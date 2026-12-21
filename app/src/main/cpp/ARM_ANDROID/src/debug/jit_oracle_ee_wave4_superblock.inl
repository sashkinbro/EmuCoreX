// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 4C EE-7 oracle: Superblocks across forward conditional branches
// (BEQ/BNE/BLTZ/BGEZ/BLEZ/BGTZ) with out-of-line cold exit stubs, full compile-state
// snapshotting, side-exit liveness union, segmented COP2 passes, SL-1/EE-8/short-link
// coexistence, SMC invalidation, cycle-event slices, and ProtMode_Manual guard.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void EeWave4SuperblockTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_fastmem = EmuConfig.Cpu.Recompiler.EnableFastmem;
    const bool saved_waitloop = EmuConfig.Speedhacks.WaitLoop;
    const bool saved_vu_flag_hack = EmuConfig.Speedhacks.vuFlagHack;
    ScopedGuard restore_cfg([&]() {
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        EmuConfig.Speedhacks.WaitLoop = saved_waitloop;
        EmuConfig.Speedhacks.vuFlagHack = saved_vu_flag_hack;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });

    u32 next_page_pc = 0x00200000u;
    auto alloc_code_page = [&]() -> u32 {
        const u32 p = next_page_pc;
        next_page_pc += 0x4000u;
        return p;
    };

    auto cmp_state = [&](const EESnapshot& ref, const EESnapshot& jit, const char* label,
                         bool cmp_fpu = false, bool cmp_hilo = false, bool cmp_vu0 = false, bool cmp_scratch = true) {
        bool ok = true;
        for (u32 r = 0; r < 32; ++r)
        {
            if (jit.gpr[r] != ref.gpr[r] || jit.gpr_upper[r] != ref.gpr_upper[r])
            {
                std::printf("DIFF %s GPR[%u] jit=%016llx:%016llx ref=%016llx:%016llx\n",
                    label, r,
                    static_cast<unsigned long long>(jit.gpr_upper[r]),
                    static_cast<unsigned long long>(jit.gpr[r]),
                    static_cast<unsigned long long>(ref.gpr_upper[r]),
                    static_cast<unsigned long long>(ref.gpr[r]));
                ok = false;
                break;
            }
        }
        if (ok && cmp_hilo && (jit.lo != ref.lo || jit.hi != ref.hi))
        {
            std::printf("DIFF %s HILO jit=%016llx/%016llx ref=%016llx/%016llx\n",
                label,
                static_cast<unsigned long long>(jit.hi), static_cast<unsigned long long>(jit.lo),
                static_cast<unsigned long long>(ref.hi), static_cast<unsigned long long>(ref.lo));
            ok = false;
        }
        if (ok && cmp_fpu)
        {
            for (u32 f = 0; f < 32; ++f)
            {
                if (jit.fpr[f] != ref.fpr[f])
                {
                    std::printf("DIFF %s FPR[%u] jit=%08x ref=%08x\n", label, f, jit.fpr[f], ref.fpr[f]);
                    ok = false;
                    break;
                }
            }
        }
        if (ok && cmp_vu0)
        {
            for (u32 i = 0; i < 32; ++i)
            {
                if (jit.vu0_vi[i] != ref.vu0_vi[i])
                {
                    std::printf("DIFF %s VU0.VI[%u] jit=%08x ref=%08x\n", label, i, jit.vu0_vi[i], ref.vu0_vi[i]);
                    ok = false;
                    break;
                }
            }
        }
        if (ok && cmp_scratch && std::memcmp(jit.scratch, ref.scratch, sizeof(ref.scratch)) != 0)
        {
            for (size_t i = 0; i < sizeof(ref.scratch); ++i)
            {
                if (jit.scratch[i] != ref.scratch[i])
                {
                    std::printf("DIFF %s SCRATCH[%zu] jit=%02x ref=%02x\n", label, i, jit.scratch[i], ref.scratch[i]);
                    break;
                }
            }
            ok = false;
        }
        Check(ok, label);
    };

    // MIPS encoders local to this suite
    auto enc_r = [](u32 rs, u32 rt, u32 rd, u32 sa, u32 funct) -> u32 {
        return (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | funct;
    };
    auto enc_i = [](u32 op, u32 rs, u32 rt, s16 imm) -> u32 {
        return (op << 26) | (rs << 21) | (rt << 16) | (static_cast<u32>(imm) & 0xffffu);
    };
    auto enc_j = [](u32 op, u32 target) -> u32 {
        return (op << 26) | ((target >> 2) & 0x03ffffffu);
    };
    auto enc_addiu = [&](u32 rt, u32 rs, s16 imm) { return enc_i(9, rs, rt, imm); };
    auto enc_addu = [&](u32 rd, u32 rs, u32 rt) { return enc_r(rs, rt, rd, 0, 0x21); };
    auto enc_mult = [&](u32 rs, u32 rt) { return enc_r(rs, rt, 0, 0, 0x18); };
    auto enc_mflo = [&](u32 rd) { return enc_r(0, 0, rd, 0, 0x12); };
    auto enc_mfhi = [&](u32 rd) { return enc_r(0, 0, rd, 0, 0x10); };
    auto enc_lq = [&](u32 rt, s16 off, u32 rs) { return enc_i(30, rs, rt, off); };
    auto enc_sq = [&](u32 rt, s16 off, u32 rs) { return enc_i(31, rs, rt, off); };
    auto enc_lwc1 = [&](u32 ft, s16 off, u32 rs) { return enc_i(49, rs, ft, off); };
    auto enc_swc1 = [&](u32 ft, s16 off, u32 rs) { return enc_i(57, rs, ft, off); };
    auto enc_add_s = [](u32 fd, u32 fs, u32 ft) -> u32 {
        return (17u << 26) | (16u << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0u;
    };
    auto enc_paddw = [](u32 rd, u32 rs, u32 rt) -> u32 {
        return (28u << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (0x00u << 6) | 0x08u;
    };
    auto enc_beq = [&](u32 rs, u32 rt, s16 off) { return enc_i(4, rs, rt, off); };
    auto enc_bne = [&](u32 rs, u32 rt, s16 off) { return enc_i(5, rs, rt, off); };
    auto enc_blez = [&](u32 rs, s16 off) { return enc_i(6, rs, 0, off); };
    auto enc_bgtz = [&](u32 rs, s16 off) { return enc_i(7, rs, 0, off); };
    auto enc_bltz = [&](u32 rs, s16 off) { return enc_i(1, rs, 0, off); };
    auto enc_bgez = [&](u32 rs, s16 off) { return enc_i(1, rs, 1, off); };
    auto enc_jal = [&](u32 target) { return enc_j(3, target); };
    auto enc_jmp = [&](u32 target) { return enc_j(2, target); };
    auto enc_jr = [&](u32 rs) { return enc_r(rs, 0, 0, 0, 0x08); };
    auto enc_halt = []() -> u32 { return 0x1000ffffu; };
    auto enc_ctc2 = [](u32 rt, u32 rd) -> u32 { return (18u << 26) | (6u << 21) | (rt << 16) | (rd << 11); };
    auto enc_cfc2 = [](u32 rt, u32 rd) -> u32 { return (18u << 26) | (2u << 21) | (rt << 16) | (rd << 11); };
    auto enc_vadd_xyzw = [](u32 fd, u32 fs, u32 ft) -> u32 {
        return (18u << 26) | (1u << 25) | (0x0fu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x28u;
    };
    auto enc_vmul_xyzw = [](u32 fd, u32 fs, u32 ft) -> u32 {
        return (18u << 26) | (1u << 25) | (0x0fu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x2au;
    };
    auto emit_words = [&](u32 addr, const std::vector<u32>& words) {
        for (size_t i = 0; i < words.size(); ++i)
            memWrite32(addr + static_cast<u32>(i * 4), words[i]);
    };

    auto run_jit = [&](u32 budget, u32 entry_pc, const std::function<void()>& setup_mem,
                       const GPR_reg* gpr_init, const u32* fpr_init, EESnapshot& out, bool do_reset = true) {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        if (do_reset)
        {
            std::memset(&cpuRegs, 0, sizeof(cpuRegs));
            std::memset(&fpuRegs, 0, sizeof(fpuRegs));
            std::memset(&VU0.VF, 0, sizeof(VU0.VF));
            std::memset(&VU0.VI, 0, sizeof(VU0.VI));
            std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
            for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
                memWrite8(EE_TEST_SCRATCH + i, static_cast<u8>((i * 7 + 3) & 0xffu));
            if (setup_mem)
                setup_mem();
            if (gpr_init)
                std::memcpy(cpuRegs.GPR.r, gpr_init, sizeof(cpuRegs.GPR.r));
            if (fpr_init)
                for (u32 r = 0; r < 32; ++r)
                    fpuRegs.fpr[r].UL = fpr_init[r];
            cpuRegs.pc = entry_pc;
            cpuRegs.cycle = 0;
            cpuRegs.branch = 0;
            EEsCycle = 0;
            EEoCycle = 0;
            Cpu = &recCpu;
            Cpu->Reset();
        }
        EmuCoreXEEForceExitAfterCycles(budget);
        Cpu->Execute();
        CaptureEE(out);
    };

    auto run_interp = [&](u32 max_steps, u32 entry_pc, const std::function<void()>& setup_mem,
                          const GPR_reg* gpr_init, const u32* fpr_init, EESnapshot& out) {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        std::memset(&fpuRegs, 0, sizeof(fpuRegs));
        std::memset(&VU0.VF, 0, sizeof(VU0.VF));
        std::memset(&VU0.VI, 0, sizeof(VU0.VI));
        std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
        for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
            memWrite8(EE_TEST_SCRATCH + i, static_cast<u8>((i * 7 + 3) & 0xffu));
        if (setup_mem)
            setup_mem();
        if (gpr_init)
            std::memcpy(cpuRegs.GPR.r, gpr_init, sizeof(cpuRegs.GPR.r));
        if (fpr_init)
            for (u32 r = 0; r < 32; ++r)
                fpuRegs.fpr[r].UL = fpr_init[r];
        cpuRegs.pc = entry_pc;
        cpuRegs.cycle = 0;
        cpuRegs.branch = 0;
        EEsCycle = 0;
        EEoCycle = 0;
        Cpu = &intCpu;
        Cpu->Reset();
        EmuCoreXOracleEESteps(max_steps);
        CaptureEE(out);
    };

    auto make_gprs = []() {
        std::array<GPR_reg, 32> g{};
        return g;
    };

    // 1. All 6 forward guard opcodes (BEQ/BNE/BLTZ/BGEZ/BLEZ/BGTZ) — taken & not-taken
    //    with dirty GPR, dirty 128-bit MMI, dirty FPU, and dirty const across the guard.
    struct BranchSpec { const char* name; u32 op; u32 rt; s64 taken_a0; s64 fall_a0; };
    const BranchSpec specs[] = {
        {"beq",  4, 5,  42,  99},
        {"bne",  5, 5,  99,  42},
        {"bltz", 1, 0,  -5,   5},
        {"bgez", 1, 1,   5,  -5},
        {"blez", 6, 0,   0,   5},
        {"bgtz", 7, 0,   5,   0},
    };
    for (const auto& sp : specs)
    {
        for (int take = 0; take < 2; ++take)
        {
            const u32 base = alloc_code_page();
            const u32 halt_pc = base + 0x100;
            const u32 target_pc = base + 0x80;
            const u32 br_insn = (sp.op << 26) | (4u << 21) | (sp.rt << 16) |
                (static_cast<u32>((target_pc - (base + 0x1C)) >> 2) & 0xffffu);

            std::vector<u32> main_code = {
                enc_addiu(16, 0, 77),        // dirty const
                enc_addu(17, 6, 7),          // dirty GPR
                enc_lq(18, 0, 8),            // 128-bit MMI in XMM
                enc_paddw(18, 18, 18),       // dirty 128-bit XMM
                enc_lwc1(1, 0, 8),
                enc_add_s(2, 1, 1),          // dirty FPU
                br_insn,                     // @ base + 0x18 (forward guard -> target_pc)
                enc_addiu(19, 0, 123),       // delay slot (swapped)
                enc_addiu(20, 0, 55),        // fall-through hot path
                enc_sq(18, 16, 8),
                enc_swc1(2, 32, 8),
                enc_jmp(halt_pc),
                0u,
            };
            std::vector<u32> target_code = {
                enc_addiu(20, 0, 99),
                enc_sq(18, 16, 8),
                enc_swc1(2, 32, 8),
                enc_jmp(halt_pc),
                0u,
            };
            auto setup = [&]() {
                emit_words(base, main_code);
                emit_words(target_pc, target_code);
                emit_words(halt_pc, {enc_halt(), 0u});
            };
            auto g = make_gprs();
            g[4].SD[0] = take ? sp.taken_a0 : sp.fall_a0;
            g[5].SD[0] = 42;
            g[6].UD[0] = 100;
            g[7].UD[0] = 23;
            g[8].UD[0] = EE_TEST_SCRATCH;
            u32 fpr[32] = {};
            fpr[1] = 0x40200000u; // 2.5f

            EESnapshot ref, jit;
            run_interp(1000, base, setup, g.data(), fpr, ref);
            EmuCoreXOracleResetEeSuperblockStats();
            run_jit(4096, base, setup, g.data(), fpr, jit);
            u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
            EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
            char lbl[96];
            std::snprintf(lbl, sizeof(lbl), "sb_%s_%s_active", sp.name, take ? "taken" : "fall");
            Check(sb >= 1 && guards >= 1 && stubs >= 1, lbl);
            std::snprintf(lbl, sizeof(lbl), "sb_%s_%s_parity", sp.name, take ? "taken" : "fall");
            cmp_state(ref, jit, lbl, true, false, false, true);
        }
    }

    // 1b. BLEZ / BGTZ when $rs is cached in XMM (from LQ/PADDW) — both taken and not-taken
    for (int is_bgtz = 0; is_bgtz < 2; ++is_bgtz)
    {
        for (int take = 0; take < 2; ++take)
        {
            const u32 base = alloc_code_page();
            const u32 target_pc = base + 0x80;
            const u32 halt_pc = base + 0x100;
            const s16 off = static_cast<s16>((target_pc - (base + 0x0C)) >> 2);
            std::vector<u32> main_code = {
                enc_lq(4, 0, 8),
                enc_paddw(4, 4, 4),          // $a0 now live in XMM
                is_bgtz ? enc_bgtz(4, off) : enc_blez(4, off),
                enc_addiu(16, 0, 11),
                enc_addiu(17, 0, 22),
                enc_jmp(halt_pc),
                0u,
            };
            auto setup = [&]() {
                memWrite64(EE_TEST_SCRATCH, take ? (is_bgtz ? 5ull : static_cast<u64>(-5ll))
                                                 : (is_bgtz ? static_cast<u64>(-5ll) : 5ull));
                emit_words(base, main_code);
                emit_words(target_pc, {enc_addiu(17, 0, 33), enc_jmp(halt_pc), 0u});
                emit_words(halt_pc, {enc_halt(), 0u});
            };
            auto g = make_gprs();
            g[8].UD[0] = EE_TEST_SCRATCH;
            EESnapshot ref, jit;
            run_interp(1000, base, setup, g.data(), nullptr, ref);
            EmuCoreXOracleResetEeSuperblockStats();
            run_jit(4096, base, setup, g.data(), nullptr, jit);
            u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
            EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
            Check(sb >= 1 && guards >= 1, is_bgtz ? "sb_bgtz_xmm_active" : "sb_blez_xmm_active");
            cmp_state(ref, jit, is_bgtz ? (take ? "sb_bgtz_xmm_taken" : "sb_bgtz_xmm_fall")
                                        : (take ? "sb_blez_xmm_taken" : "sb_blez_xmm_fall"));
        }
    }

    // 2. Non-swapped delay slot (swap == false: delay slot modifies $rs) — taken & not-taken
    for (int take = 0; take < 2; ++take)
    {
        const u32 base = alloc_code_page();
        const u32 target_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        std::vector<u32> main_code = {
            enc_addiu(16, 4, 1),
            enc_bne(4, 5, static_cast<s16>((target_pc - (base + 0x08)) >> 2)),
            enc_addiu(4, 4, 100), // modifies $a0 in delay slot -> swap == false!
            enc_addiu(17, 4, 2),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(target_pc, {enc_addiu(17, 4, 50), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = take ? 10 : 7;
        g[5].SD[0] = 7;
        EESnapshot ref, jit;
        run_interp(1000, base, setup, g.data(), nullptr, ref);
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, base, setup, g.data(), nullptr, jit);
        u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
        EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
        Check(sb >= 1 && guards >= 1 && stubs >= 1, take ? "sb_noswap_taken_active" : "sb_noswap_fall_active");
        cmp_state(ref, jit, take ? "sb_noswap_taken_parity" : "sb_noswap_fall_parity");
    }

    // 3. 4-guard superblock chain (max kMaxSuperblockSideExits = 4) — test all 5 exits
    {
        const u32 base = alloc_code_page();
        const u32 t1 = base + 0x100, t2 = base + 0x120, t3 = base + 0x140, t4 = base + 0x160;
        const u32 halt_pc = base + 0x180;
        auto boff = [&](u32 br_pc, u32 tgt) { return static_cast<s16>((tgt - (br_pc + 4)) >> 2); };

        std::vector<u32> main_code = {
            enc_addiu(16, 0, 1),
            enc_beq(4, 16, boff(base + 0x04, t1)),  // guard 1
            enc_addiu(17, 17, 1),
            enc_addiu(16, 0, 2),
            enc_bne(5, 16, boff(base + 0x10, t2)),  // guard 2
            enc_addiu(17, 17, 2),
            enc_bltz(6, boff(base + 0x18, t3)),     // guard 3
            enc_addiu(17, 17, 4),
            enc_bgez(7, boff(base + 0x20, t4)),     // guard 4
            enc_addiu(17, 17, 8),
            enc_addiu(18, 0, 999),                  // full fall-through
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(t1, {enc_addiu(18, 0, 111), enc_jmp(halt_pc), 0u});
            emit_words(t2, {enc_addiu(18, 0, 222), enc_jmp(halt_pc), 0u});
            emit_words(t3, {enc_addiu(18, 0, 333), enc_jmp(halt_pc), 0u});
            emit_words(t4, {enc_addiu(18, 0, 444), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };

        struct ExitCase { s64 a0, a1, a2, a3; const char* lbl; };
        const ExitCase cases[] = {
            {1, 2,  1, -1, "sb_4guard_exit1"},
            {0, 9,  1, -1, "sb_4guard_exit2"},
            {0, 2, -3, -1, "sb_4guard_exit3"},
            {0, 2,  1,  5, "sb_4guard_exit4"},
            {0, 2,  1, -1, "sb_4guard_fallthrough"},
        };
        for (size_t idx = 0; idx < std::size(cases); ++idx)
        {
            auto g = make_gprs();
            g[4].SD[0] = cases[idx].a0;
            g[5].SD[0] = cases[idx].a1;
            g[6].SD[0] = cases[idx].a2;
            g[7].SD[0] = cases[idx].a3;
            EESnapshot ref, jit;
            run_interp(1000, base, setup, g.data(), nullptr, ref);
            if (idx == 0)
            {
                EmuCoreXOracleResetEeSuperblockStats();
                run_jit(4096, base, setup, g.data(), nullptr, jit, true);
                u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
                EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
                Check(sb >= 1 && guards >= 4 && stubs >= 4, "sb_4guard_stats");
            }
            else
            {
                run_jit(4096, base, setup, g.data(), nullptr, jit, true);
            }
            cmp_state(ref, jit, cases[idx].lbl);
        }
    }

    // 4. Dead-write-before-guard liveness hazard (GPR + LO/HI + FPU + 128-bit MMI)
    for (int take = 0; take < 2; ++take)
    {
        const u32 base = alloc_code_page();
        const u32 target_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        std::vector<u32> main_code = {
            enc_addiu(8, 0, 55),        // written before guard, overwritten on fall-through
            enc_mult(8, 9),             // LO/HI written before guard
            enc_lq(10, 0, 11),          // 128-bit written before guard
            enc_lwc1(1, 0, 11),         // FPU written before guard
            enc_bne(4, 0, static_cast<s16>((target_pc - (base + 0x14)) >> 2)),
            0u,
            // Overwrite ALL 4 on hot fall-through!
            enc_addiu(8, 0, 999),
            enc_mult(8, 8),
            enc_addiu(10, 0, 777),
            enc_add_s(1, 1, 1),
            enc_jmp(halt_pc),
            0u,
        };
        std::vector<u32> target_code = {
            enc_mflo(16),
            enc_mfhi(17),
            enc_sq(10, 16, 11),
            enc_swc1(1, 32, 11),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(target_pc, target_code);
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = take ? 1 : 0;
        g[9].SD[0] = 17;
        g[11].UD[0] = EE_TEST_SCRATCH;
        u32 fpr[32] = {};
        fpr[1] = 0x3f800000u;
        EESnapshot ref, jit;
        run_interp(1000, base, setup, g.data(), fpr, ref);
        run_jit(4096, base, setup, g.data(), fpr, jit);
        cmp_state(ref, jit, take ? "sb_liveness_hazard_taken" : "sb_liveness_hazard_fall", true, true);
    }

    // 5a & 5b. Constant-folded internal guards (never-taken fallthrough & always-taken with willbranch3==1)
    {
        const u32 base = alloc_code_page();
        const u32 target_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        std::vector<u32> main_code = {
            enc_addiu(4, 0, 10),
            enc_addiu(5, 0, 20),
            enc_beq(4, 5, static_cast<s16>((target_pc - (base + 0x0C)) >> 2)), // const NOT taken
            enc_addiu(16, 0, 1),
            enc_addiu(17, 0, 2),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(target_pc, {enc_addiu(17, 0, 99), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        EESnapshot ref, jit;
        run_interp(1000, base, setup, g.data(), nullptr, ref);
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, base, setup, g.data(), nullptr, jit);
        u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
        EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
        Check(cfall >= 1, "sb_const_not_taken_folded");
        cmp_state(ref, jit, "sb_const_not_taken_parity");

        // 5b: Constant always-taken guard while willbranch3 == 1 (merge target ahead)
        const u32 base2 = alloc_code_page();
        const u32 tgt2 = base2 + 0x20;
        const u32 halt2 = base2 + 0x80;
        std::vector<u32> code2 = {
            enc_addiu(4, 0, 10),
            enc_addiu(5, 0, 10),
            enc_beq(4, 5, static_cast<s16>((tgt2 - (base2 + 0x0C)) >> 2)), // const ALWAYS taken
            enc_addiu(16, 0, 7),
            enc_addiu(17, 0, 88), // skipped
            enc_addiu(18, 0, 99), // skipped
            0u,
            0u,
            // tgt2 (base2 + 0x20):
            enc_addiu(19, 0, 55),
            enc_jmp(halt2),
            0u,
        };
        auto setup2 = [&]() {
            emit_words(base2, code2);
            emit_words(halt2, {enc_halt(), 0u});
        };
        run_interp(1000, base2, setup2, g.data(), nullptr, ref);
        run_jit(4096, base2, setup2, g.data(), nullptr, jit);
        cmp_state(ref, jit, "sb_const_always_taken_willbranch3_parity");
    }

    // 6. Diamond merge (min_forward_target) + recShortBlockLink (short <=6 insts)
    for (int take = 0; take < 2; ++take)
    {
        const u32 base = alloc_code_page();
        const u32 merge_pc = base + 0x10;
        const u32 halt_pc = base + 0x80;
        std::vector<u32> main_code = {
            enc_beq(4, 0, static_cast<s16>((merge_pc - (base + 0x04)) >> 2)), // merge_pc = +3
            enc_addiu(16, 0, 1),
            enc_addiu(17, 0, 22),
            0u,
            // merge_pc (base + 0x10):
            enc_addiu(18, 17, 5),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = take ? 0 : 1;
        g[17].SD[0] = 10;
        EESnapshot ref, jit;
        run_interp(1000, base, setup, g.data(), nullptr, ref);
        run_jit(4096, base, setup, g.data(), nullptr, jit);
        cmp_state(ref, jit, take ? "sb_shortlink_merge_taken" : "sb_shortlink_merge_fall");
    }

    // 7. SL-1 + Superblock synergy (self-loop with forward early-exit guard!)
    for (int early_exit = 0; early_exit < 2; ++early_exit)
    {
        const u32 base = alloc_code_page();
        const u32 break_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        std::vector<u32> loop_code = {
            enc_addiu(6, 6, 3),                                          // acc += 3
            enc_addiu(5, 5, -1),                                         // i--
            enc_beq(5, 7, static_cast<s16>((break_pc - (base + 0x0C)) >> 2)), // forward early exit!
            enc_addiu(8, 8, 1),                                          // delay slot
            enc_bne(5, 0, -5),                                           // backward self-loop edge
            0u,
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, loop_code);
            emit_words(break_pc, {enc_addiu(9, 0, 77), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[5].SD[0] = 10;
        g[6].SD[0] = 0;
        g[7].SD[0] = early_exit ? 6 : 99;
        g[8].SD[0] = 0;
        EESnapshot ref, jit;
        run_interp(2000, base, setup, g.data(), nullptr, ref);
        EmuCoreXOracleResetEeSelfLoopStats();
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, base, setup, g.data(), nullptr, jit);
        u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
        u64 sl_blocks = 0, sl_pins = 0, sl_be = 0;
        EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
        EmuCoreXOracleGetEeSelfLoopStats(&sl_blocks, &sl_pins, &sl_be);
        Check(sb >= 1 && sl_blocks >= 1 && sl_be >= 1,
            early_exit ? "sb_sl1_synergy_early_active" : "sb_sl1_synergy_full_active");
        cmp_state(ref, jit, early_exit ? "sb_sl1_synergy_early_parity" : "sb_sl1_synergy_full_parity");
    }

    // 8. EE-8 (BL/RET) + Superblock synergy (2 forward guards ending in JAL -> JR $ra)
    for (int take = 0; take < 2; ++take)
    {
        const u32 base = alloc_code_page();
        const u32 helper_pc = base + 0x100;
        const u32 exit_pc = base + 0x140;
        const u32 halt_pc = base + 0x180;
        std::vector<u32> main_code = {
            enc_beq(4, 0, static_cast<s16>((exit_pc - (base + 0x04)) >> 2)),
            enc_addiu(16, 0, 1),
            enc_bne(5, 0, static_cast<s16>((exit_pc - (base + 0x0C)) >> 2)),
            enc_addiu(16, 16, 2),
            enc_jal(helper_pc),
            enc_addiu(16, 16, 4),
            enc_addu(17, 2, 0),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(helper_pc, {enc_jr(31), enc_addiu(2, 16, 50)});
            emit_words(exit_pc, {enc_addiu(17, 0, 999), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = take ? 0 : 1;
        g[5].SD[0] = 0;
        EESnapshot ref, jit;
        run_interp(1000, base, setup, g.data(), nullptr, ref);
        EmuCoreXOracleResetEeSuperblockStats();
        EmuCoreXOracleResetEeRetStackStats();
        run_jit(4096, base, setup, g.data(), nullptr, jit);
        u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
        EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
        Check(sb >= 1 && guards >= 2, take ? "sb_blret_taken_active" : "sb_blret_fall_active");
        cmp_state(ref, jit, take ? "sb_blret_taken_parity" : "sb_blret_fall_parity");
    }

    // 9. COP2 segmented passes (VADD/VMUL + CFC2 Status/MAC across forward guard, vuFlagHack ON)
    EmuConfig.Speedhacks.vuFlagHack = true;
    g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    for (int take = 0; take < 2; ++take)
    {
        const u32 base = alloc_code_page();
        const u32 exit_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        std::vector<u32> main_code = {
            enc_ctc2(0, 16),              // clear Status flag
            enc_vadd_xyzw(3, 1, 2),       // segment 1 COP2 op
            enc_beq(4, 0, static_cast<s16>((exit_pc - (base + 0x0C)) >> 2)),
            0u,
            enc_vmul_xyzw(4, 3, 2),       // segment 2 COP2 op
            enc_cfc2(16, 16),             // read Status flag
            enc_cfc2(17, 17),             // read MAC flag
            enc_jmp(halt_pc),
            0u,
        };
        std::vector<u32> exit_code = {
            enc_cfc2(16, 16),             // side exit reads Status flag written in segment 1!
            enc_cfc2(17, 17),             // side exit reads MAC flag written in segment 1!
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(base, main_code);
            emit_words(exit_pc, exit_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            VU0.VF[1].f.x = 1.0f; VU0.VF[1].f.y = -2.0f; VU0.VF[1].f.z = 0.0f; VU0.VF[1].f.w = 3.0f;
            VU0.VF[2].f.x = -1.0f; VU0.VF[2].f.y = 2.0f; VU0.VF[2].f.z = 0.0f; VU0.VF[2].f.w = 4.0f;
        };
        auto g = make_gprs();
        g[4].SD[0] = take ? 0 : 1;
        EESnapshot ref, jit;
        // Preserve VF inputs identically across interp & jit via custom reset
        run_interp(1000, base, setup, g.data(), nullptr, ref);
        run_jit(4096, base, setup, g.data(), nullptr, jit);
        cmp_state(ref, jit, take ? "sb_cop2_seg_taken_parity" : "sb_cop2_seg_fall_parity", false, false, true);
    }

    // 10. SMC invalidation inside superblock (Cpu->Clear + modify post-guard insn)
    {
        const u32 base = alloc_code_page();
        const u32 exit_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        auto setup = [&]() {
            emit_words(base, {
                enc_addiu(16, 0, 1),
                enc_beq(4, 0, static_cast<s16>((exit_pc - (base + 0x08)) >> 2)),
                0u,
                enc_addiu(17, 0, 111), // modified to 222 on second run
                enc_jmp(halt_pc),
                0u,
            });
            emit_words(exit_pc, {enc_addiu(17, 0, 333), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = 1;
        EESnapshot out1, out2;
        run_jit(4096, base, setup, g.data(), nullptr, out1, true);
        Check(out1.gpr[17] == 111, "sb_smc_before_clear");
        memWrite32(base + 0x0C, enc_addiu(17, 0, 222));
        Cpu->Clear(base + 0x0C, 1);
        cpuRegs.pc = base;
        cpuRegs.GPR.r[4].SD[0] = 1;
        cpuRegs.GPR.r[17].SD[0] = 0;
        run_jit(4096, base, nullptr, nullptr, nullptr, out2, false);
        Check(out2.gpr[17] == 222, "sb_smc_after_clear_fall");
    }

    // 11. Cycle event slices across multi-guard superblock + ProtMode_Manual skip guard
    {
        const u32 base = alloc_code_page();
        const u32 exit_pc = base + 0x80;
        const u32 halt_pc = base + 0x100;
        auto setup = [&]() {
            emit_words(base, {
                enc_addiu(16, 0, 5),
                enc_addiu(17, 0, 0),
                enc_beq(4, 0, static_cast<s16>((exit_pc - (base + 0x0C)) >> 2)),
                enc_addiu(17, 17, 1),
                enc_bne(5, 0, static_cast<s16>((exit_pc - (base + 0x14)) >> 2)),
                enc_addiu(17, 17, 2),
                enc_addiu(18, 17, 10),
                enc_jmp(halt_pc),
                0u,
            });
            emit_words(exit_pc, {enc_addiu(18, 17, 90), enc_jmp(halt_pc), 0u});
            emit_words(halt_pc, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = 1;
        g[5].SD[0] = 0;
        EESnapshot ref;
        run_interp(1000, base, setup, g.data(), nullptr, ref);
        bool all_ok = true;
        for (u32 budget : {3u, 5u, 7u, 13u})
        {
            EESnapshot jit;
            run_jit(budget, base, setup, g.data(), nullptr, jit, true);
            for (u32 s = 1; s < 64 && cpuRegs.pc != halt_pc; ++s)
                run_jit(budget, base, nullptr, nullptr, nullptr, jit, false);
            if (jit.pc != halt_pc || jit.gpr[18] != ref.gpr[18])
            {
                std::printf("DIFF sb_event_slice_%u pc=%08x r18=%llu ref=%llu\n",
                    budget, jit.pc, static_cast<unsigned long long>(jit.gpr[18]),
                    static_cast<unsigned long long>(ref.gpr[18]));
                all_ok = false;
                break;
            }
        }
        Check(all_ok, "sb_event_boundary_slices_parity");

        // ProtMode_Manual page (0x00081000) must NOT compile as a superblock
        constexpr u32 kManPc = 0x00081000u;
        auto setup_man = [&]() {
            emit_words(kManPc, {
                enc_beq(4, 0, static_cast<s16>(((kManPc + 0x40) - (kManPc + 0x04)) >> 2)),
                0u,
                enc_addiu(16, 0, 42),
                enc_jmp(kManPc + 0x80),
                0u,
            });
            emit_words(kManPc + 0x40, {enc_addiu(16, 0, 99), enc_jmp(kManPc + 0x80), 0u});
            emit_words(kManPc + 0x80, {enc_halt(), 0u});
        };
        g[4].SD[0] = 1;
        EESnapshot jit_man;
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, kManPc, setup_man, g.data(), nullptr, jit_man, true);
        u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
        EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
        Check(sb == 0 && guards == 0 && jit_man.gpr[16] == 42, "sb_guard_manual_page_skipped");
    }

    // 12. SL-10 cold-island separation, btarget == i + 12 skip guard, and slab reset survival
    {
        // 12a. Trivial 1-instruction skip (btarget == i + 12) must NOT emit a superblock cold stub
        const u32 base_short = alloc_code_page();
        const u32 halt_short = base_short + 0x80;
        auto setup_short = [&]() {
            emit_words(base_short, {
                enc_beq(4, 0, 2),       // btarget = base_short + 0x0C == i + 12 (1-insn skip)
                0u,
                enc_addiu(16, 0, 55),
                enc_jmp(halt_short),
                0u,
            });
            emit_words(halt_short, {enc_halt(), 0u});
        };
        auto g = make_gprs();
        g[4].SD[0] = 1;
        EESnapshot ref_s, jit_s;
        run_interp(1000, base_short, setup_short, g.data(), nullptr, ref_s);
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, base_short, setup_short, g.data(), nullptr, jit_s);
        u64 sb = 0, guards = 0, stubs = 0, cfall = 0;
        EmuCoreXOracleGetEeSuperblockStats(&sb, &guards, &stubs, &cfall);
        Check(sb == 0 && guards == 0 && stubs == 0 && jit_s.gpr[16] == ref_s.gpr[16],
            "sb_sl10_skip_1insn_guard");

        // 12b. Cold stubs must reside in the separate SL-10 cold island (64 KiB <= disp < 1 MiB)
        const u32 base_cold = alloc_code_page();
        const u32 exit_cold = base_cold + 0x80;
        const u32 halt_cold = base_cold + 0x100;
        auto setup_cold = [&]() {
            emit_words(base_cold, {
                enc_beq(4, 0, static_cast<s16>((exit_cold - (base_cold + 0x04)) >> 2)),
                0u,
                enc_addiu(16, 0, 10),
                enc_addiu(17, 0, 20),
                enc_jmp(halt_cold),
                0u,
            });
            emit_words(exit_cold, {enc_addiu(16, 0, 99), enc_jmp(halt_cold), 0u});
            emit_words(halt_cold, {enc_halt(), 0u});
        };
        EESnapshot jit_c1, jit_c2;
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, base_cold, setup_cold, g.data(), nullptr, jit_c1, true);
        u64 cold_blocks = 0, min_disp = 0, max_disp = 0;
        EmuCoreXOracleGetEeSuperblockColdMetrics(&cold_blocks, &min_disp, &max_disp);
        Check(cold_blocks >= 1 && min_disp >= (64u * 1024u) && max_disp < (1024u * 1024u),
            "sb_sl10_cold_island_displacement");

        // 12c. SMC Clear + recompile on a block with SL-10 cold stubs (retires cold source_links)
        g[4].SD[0] = 0;
        run_jit(4096, base_cold, setup_cold, g.data(), nullptr, jit_c2, true);
        Check(jit_c2.gpr[16] == 99, "sb_sl10_cold_taken_before_smc");
        memWrite32(exit_cold, enc_addiu(16, 0, 77));
        Cpu->Clear(exit_cold, 1);
        Cpu->Clear(base_cold, 4);
        cpuRegs.pc = base_cold;
        cpuRegs.GPR.r[4].SD[0] = 0;
        cpuRegs.GPR.r[16].SD[0] = 0;
        run_jit(4096, base_cold, nullptr, nullptr, nullptr, jit_c2, false);
        Check(jit_c2.gpr[16] == 77, "sb_sl10_cold_source_link_retired_on_smc");

        // 12d. Force slab reset mid-execution on a fresh non-manual page and verify cold island re-emits cleanly
        const u32 base_reset = alloc_code_page();
        const u32 exit_reset = base_reset + 0x80;
        const u32 halt_reset = base_reset + 0x100;
        auto setup_reset = [&]() {
            emit_words(base_reset, {
                enc_beq(4, 0, static_cast<s16>((exit_reset - (base_reset + 0x04)) >> 2)),
                0u,
                enc_addiu(16, 0, 10),
                enc_addiu(17, 0, 20),
                enc_jmp(halt_reset),
                0u,
            });
            emit_words(exit_reset, {enc_addiu(16, 0, 99), enc_jmp(halt_reset), 0u});
            emit_words(halt_reset, {enc_halt(), 0u});
        };
        EmuCoreXOracleForceNextRecompileReset();
        EmuCoreXOracleResetEeSuperblockStats();
        run_jit(4096, base_reset, setup_reset, g.data(), nullptr, jit_c2, true);
        cold_blocks = min_disp = max_disp = 0;
        EmuCoreXOracleGetEeSuperblockColdMetrics(&cold_blocks, &min_disp, &max_disp);
        const bool d_ok = (jit_c2.gpr[16] == 99 && cold_blocks >= 1 &&
            min_disp >= (64u * 1024u) && max_disp < (1024u * 1024u));
        if (!d_ok)
            std::printf("DIFF sb_sl10_reset_reemit_clean r16=%llu cold_blocks=%llu min=%llu max=%llu pc=%08x\n",
                static_cast<unsigned long long>(jit_c2.gpr[16]),
                static_cast<unsigned long long>(cold_blocks),
                static_cast<unsigned long long>(min_disp),
                static_cast<unsigned long long>(max_disp),
                jit_c2.pc);
        Check(d_ok, "sb_sl10_reset_reemit_clean");
    }
}
} // namespace

#endif
