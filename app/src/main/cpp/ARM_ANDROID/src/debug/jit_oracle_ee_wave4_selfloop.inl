// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 4A EE-6 oracle: SL-1 loop-carried GPR residency in self-loops.
// Each test case uses a fresh 16 KiB-aligned code page starting at 0x00200000 (disjoint from
// EE_TEST_SCRATCH=0x00101000) so every case compiles on a genuine ProtMode_Write page on both
// 4 KiB and 16 KiB Android devices and truly exercises SL-1 pinning, backedge_site, and
// backedge_stub.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void EeWave4SelfLoopTests()
{
    EmuCoreXOracleSetEePins(0); // the counts below are those of the loop alone; ee-pins has loops with both
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_fastmem = EmuConfig.Cpu.Recompiler.EnableFastmem;
    const bool saved_waitloop = EmuConfig.Speedhacks.WaitLoop;
    ScopedGuard restore_cfg([&]() {
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        EmuConfig.Speedhacks.WaitLoop = saved_waitloop;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });

    u32 next_page_pc = 0x00200000u;
    auto alloc_code_page = [&]() -> u32 {
        const u32 p = next_page_pc;
        next_page_pc += 0x4000u; // 16 KiB stride (works on 4K and 16K devices)
        return p;
    };

    auto cmp_state = [&](const EESnapshot& ref, const EESnapshot& jit, const char* label,
                         bool cmp_fpu = false, bool cmp_scratch = true, bool cmp_hilo = false) {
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
                static_cast<unsigned long long>(jit.hi),
                static_cast<unsigned long long>(jit.lo),
                static_cast<unsigned long long>(ref.hi),
                static_cast<unsigned long long>(ref.lo));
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
    auto enc_addiu = [&](u32 rt, u32 rs, s16 imm) { return enc_i(9, rs, rt, imm); };
    auto enc_ori = [&](u32 rt, u32 rs, u16 imm) { return enc_i(13, rs, rt, static_cast<s16>(imm)); };
    auto enc_addu = [&](u32 rd, u32 rs, u32 rt) { return enc_r(rs, rt, rd, 0, 0x21); };
    auto enc_subu = [&](u32 rd, u32 rs, u32 rt) { return enc_r(rs, rt, rd, 0, 0x23); };
    auto enc_xor = [&](u32 rd, u32 rs, u32 rt) { return enc_r(rs, rt, rd, 0, 0x26); };
    auto enc_sll = [&](u32 rd, u32 rt, u32 sa) { return enc_r(0, rt, rd, sa, 0x00); };
    auto enc_mult = [&](u32 rs, u32 rt) { return enc_r(rs, rt, 0, 0, 0x18); };
    auto enc_mflo = [&](u32 rd) { return enc_r(0, 0, rd, 0, 0x12); };
    auto enc_lw = [&](u32 rt, s16 off, u32 rs) { return enc_i(35, rs, rt, off); };
    auto enc_sw = [&](u32 rt, s16 off, u32 rs) { return enc_i(43, rs, rt, off); };
    auto enc_lwl = [&](u32 rt, s16 off, u32 rs) { return enc_i(34, rs, rt, off); };
    auto enc_lwr = [&](u32 rt, s16 off, u32 rs) { return enc_i(38, rs, rt, off); };
    auto enc_sdl = [&](u32 rt, s16 off, u32 rs) { return enc_i(44, rs, rt, off); };
    auto enc_sdr = [&](u32 rt, s16 off, u32 rs) { return enc_i(45, rs, rt, off); };
    auto enc_lq = [&](u32 rt, s16 off, u32 rs) { return enc_i(30, rs, rt, off); };
    auto enc_sq = [&](u32 rt, s16 off, u32 rs) { return enc_i(31, rs, rt, off); };
    auto enc_beq = [&](u32 rs, u32 rt, s16 off) { return enc_i(4, rs, rt, off); };
    auto enc_bne = [&](u32 rs, u32 rt, s16 off) { return enc_i(5, rs, rt, off); };
    auto enc_blez = [&](u32 rs, s16 off) { return enc_i(6, rs, 0, off); };
    auto enc_bgtz = [&](u32 rs, s16 off) { return enc_i(7, rs, 0, off); };
    auto enc_beql = [&](u32 rs, u32 rt, s16 off) { return enc_i(20, rs, rt, off); };
    auto enc_bnel = [&](u32 rs, u32 rt, s16 off) { return enc_i(21, rs, rt, off); };
    auto enc_bltz = [&](u32 rs, s16 off) { return enc_i(1, rs, 0, off); };
    auto enc_bgez = [&](u32 rs, s16 off) { return enc_i(1, rs, 1, off); };
    auto enc_bgezl = [&](u32 rs, s16 off) { return enc_i(1, rs, 3, off); };
    auto enc_bltzal = [&](u32 rs, s16 off) { return enc_i(1, rs, 16, off); };
    auto enc_bgezal = [&](u32 rs, s16 off) { return enc_i(1, rs, 17, off); };
    auto enc_bc1f = [&](s16 off) { return enc_i(17, 8, 0, off); };
    auto enc_bc1tl = [&](s16 off) { return enc_i(17, 8, 3, off); };
    auto enc_ceqs = [&](u32 fs, u32 ft) { return (17u << 26) | (16u << 21) | (ft << 16) | (fs << 11) | 50u; };
    auto enc_clts = [&](u32 fs, u32 ft) { return (17u << 26) | (16u << 21) | (ft << 16) | (fs << 11) | 52u; };
    auto enc_adds = [&](u32 fd, u32 fs, u32 ft) { return (17u << 26) | (16u << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0u; };
    auto enc_paddw = [&](u32 rd, u32 rs, u32 rt) { return (28u << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (0u << 6) | 8u; };

    auto make_gprs = []() {
        std::array<GPR_reg, 32> g{};
        return g;
    };

    auto reset_stats = []() { EmuCoreXOracleResetEeSelfLoopStats(); };

    auto check_selfloop_active_at = [&](u32 loop_pc, const char* label, u64 min_pins = 1) {
        u64 blocks = 0, pins = 0, backedges = 0;
        EmuCoreXOracleGetEeSelfLoopStats(&blocks, &pins, &backedges);
        uptr site = 0, stub = 0;
        const bool found = EmuCoreXOracleGetEeBlockBackedge(loop_pc, &site, &stub);
        const void* host = nullptr;
        u32 bytes = 0;
        const bool has_block = EmuCoreXOracleGetEeCompiledBlock(loop_pc, &host, &bytes);
        const uptr begin = reinterpret_cast<uptr>(host);
        const uptr end = begin + bytes;
        const bool ok = blocks >= 1 && pins >= min_pins && backedges >= 1 &&
                        found && has_block && site >= begin && site + 4 <= end &&
                        stub >= begin && stub < end && stub > site;
        if (!ok)
        {
            std::printf("DIFF %s pc=%08x stats blocks=%llu pins=%llu backedges=%llu found=%d site=%llx stub=%llx [%llx,%llx)\n",
                label, loop_pc,
                static_cast<unsigned long long>(blocks),
                static_cast<unsigned long long>(pins),
                static_cast<unsigned long long>(backedges),
                found ? 1 : 0,
                static_cast<unsigned long long>(site),
                static_cast<unsigned long long>(stub),
                static_cast<unsigned long long>(begin),
                static_cast<unsigned long long>(end));
        }
        Check(ok, label);
    };

    auto run_custom_jit = [&](u32 budget, u32 entry_pc, const std::function<void()>& setup_mem,
                              const GPR_reg* gpr_init, const u32* fpr_init, EESnapshot& out,
                              bool do_reset = true) {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        if (do_reset)
        {
            std::memset(&cpuRegs, 0, sizeof(cpuRegs));
            std::memset(&fpuRegs, 0, sizeof(fpuRegs));
            std::memset(&VU0.VF, 0, sizeof(VU0.VF));
            std::memset(&VU0.VI, 0, sizeof(VU0.VI));
            std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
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

    auto run_custom_interp = [&](u32 max_steps, u32 entry_pc, const std::function<void()>& setup_mem,
                                 const GPR_reg* gpr_init, const u32* fpr_init, EESnapshot& out) {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        std::memset(&fpuRegs, 0, sizeof(fpuRegs));
        std::memset(&VU0.VF, 0, sizeof(VU0.VF));
        std::memset(&VU0.VI, 0, sizeof(VU0.VI));
        std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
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

    // Helper: runs a program on a fresh 16 KiB-aligned code page with trailing sentinel self-branch.
    // Writes code BEFORE Cpu->Reset() / Execute() so the host page stays ProtMode_Write.
    auto run_sl1_pair = [&](const std::vector<u32>& prog, const GPR_reg* g, const u32* fpr,
                            const char* active_label, u64 min_pins, const char* parity_label,
                            bool cmp_fpu = false, bool cmp_scratch = true, bool cmp_hilo = false,
                            const std::function<void()>& extra_mem = nullptr) {
        const u32 page_pc = alloc_code_page();
        auto setup = [&]() {
            for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
                memWrite8(EE_TEST_SCRATCH + i, static_cast<u8>(i * 13 + 7));
            if (extra_mem)
                extra_mem();
            for (size_t i = 0; i < prog.size(); ++i)
                memWrite32(page_pc + static_cast<u32>(i * 4), prog[i]);
            memWrite32(page_pc + static_cast<u32>(prog.size() * 4), 0x1000ffffu);
            memWrite32(page_pc + static_cast<u32>((prog.size() + 1) * 4), 0u);
        };
        EESnapshot ref, jit;
        run_custom_interp(4000, page_pc, setup, g, fpr, ref);
        reset_stats();
        run_custom_jit(4096, page_pc, setup, g, fpr, jit);
        if (active_label)
            check_selfloop_active_at(page_pc, active_label, min_pins);
        cmp_state(ref, jit, parity_label, cmp_fpu, cmp_scratch, cmp_hilo);
    };

    // 1. Tight arithmetic BNE loop (swap=false & swap=true)
    {
        auto g = make_gprs();
        g[4].UD[0] = 10;
        g[5].UD[0] = 3;
        g[6].UD[0] = 7;
        std::vector<u32> prog_noswap = {
            enc_addu(5, 5, 6),
            enc_xor(6, 6, 5),
            enc_bne(4, 0, -3),
            enc_addiu(4, 4, -1), // modifies rs -> swap=false
        };
        run_sl1_pair(prog_noswap, g.data(), nullptr, "sl1_bne_noswap_active", 3, "sl1_bne_noswap_parity");

        std::vector<u32> prog_swap = {
            enc_addiu(4, 4, -1),
            enc_addu(5, 5, 4),
            enc_bne(4, 0, -3),
            enc_addiu(6, 6, 5), // independent -> swap=true
        };
        run_sl1_pair(prog_swap, g.data(), nullptr, "sl1_bne_swap_active", 3, "sl1_bne_swap_parity");
    }

    // 2. BLTZ / BGEZ / BLEZ / BGTZ / BEQ self-loops (both swap and non-swap)
    {
        auto g = make_gprs();
        g[4].SD[0] = -8;
        g[5].SD[0] = 100;
        g[6].SD[0] = 3;
        run_sl1_pair({enc_addu(5, 5, 6), enc_bltz(4, -2), enc_addiu(4, 4, 1)},
                     g.data(), nullptr, "sl1_bltz_active", 2, "sl1_bltz");

        g[4].SD[0] = 8;
        run_sl1_pair({enc_addiu(4, 4, -1), enc_bgez(4, -2), enc_addu(5, 5, 6)},
                     g.data(), nullptr, "sl1_bgez_active", 2, "sl1_bgez");

        g[4].SD[0] = -7;
        run_sl1_pair({enc_addiu(4, 4, 1), enc_blez(4, -2), enc_xor(5, 5, 4)},
                     g.data(), nullptr, "sl1_blez_active", 2, "sl1_blez");

        g[4].SD[0] = 7;
        run_sl1_pair({enc_addiu(4, 4, -1), enc_bgtz(4, -2), enc_addu(5, 5, 4)},
                     g.data(), nullptr, "sl1_bgtz_active", 2, "sl1_bgtz");

        g[4].UD[0] = 0;
        g[7].UD[0] = 1;
        g[8].UD[0] = 0;
        run_sl1_pair({enc_addiu(8, 8, 1), enc_subu(4, 7, 7), enc_addiu(7, 7, -1), enc_beq(4, 7, -4), enc_addu(5, 5, 8)},
                     g.data(), nullptr, "sl1_beq_active", 3, "sl1_beq");
    }

    // 3. Memory memcpy/checksum (4 pins), 6-GPR spill pressure, linked-list (rt==rs)
    {
        auto g = make_gprs();
        g[4].UD[0] = EE_TEST_SCRATCH;
        g[5].UD[0] = EE_TEST_SCRATCH + 128;
        g[6].UD[0] = 16;
        g[7].UD[0] = 0x12345678u;
        run_sl1_pair({
            enc_lw(8, 0, 4),
            enc_addiu(4, 4, 4),
            enc_sw(8, 0, 5),
            enc_addiu(5, 5, 4),
            enc_addu(7, 7, 8),
            enc_addiu(6, 6, -1),
            enc_bne(6, 0, -7),
            0u,
        }, g.data(), nullptr, "sl1_memcpy_active", 4, "sl1_memcpy_checksum");

        g[4].UD[0] = 12;
        g[5].UD[0] = 1;
        g[6].UD[0] = 2;
        g[7].UD[0] = 3;
        g[8].UD[0] = 4;
        g[9].UD[0] = 5;
        run_sl1_pair({
            enc_addu(5, 5, 6),
            enc_addu(6, 6, 7),
            enc_addu(7, 7, 8),
            enc_addu(8, 8, 9),
            enc_xor(9, 9, 5),
            enc_addiu(4, 4, -1),
            enc_bne(4, 0, -7),
            enc_addu(10, 5, 9),
        }, g.data(), nullptr, "sl1_6gpr_active", 4, "sl1_6gpr_spill_pressure");

        g = make_gprs();
        g[4].UD[0] = EE_TEST_SCRATCH;
        auto setup_list = [&]() {
            for (u32 i = 0; i < 8; ++i)
            {
                const u32 node = EE_TEST_SCRATCH + i * 16;
                const u32 next = (i + 1 < 8) ? (EE_TEST_SCRATCH + (i + 1) * 16) : 0u;
                memWrite32(node, next);
                memWrite32(node + 4, (i + 1) * 0x111u);
            }
        };
        run_sl1_pair({
            enc_lw(5, 4, 4),
            enc_addu(6, 6, 5),
            enc_lw(4, 0, 4), // rt == rs
            enc_bne(4, 0, -4),
            enc_addiu(7, 7, 1),
        }, g.data(), nullptr, "sl1_linked_list_active", 2, "sl1_linked_list_parity", false, true, false, setup_list);
    }

    // 4. Branch-likely delay-slot-only writes (multi-iter AND 0-iter immediate exit!)
    {
        std::vector<u32> prog_bnel = {
            enc_addiu(4, 4, -1),
            enc_bnel(4, 0, -2),
            enc_addiu(5, 5, 11), // written ONLY in taken delay slot!
        };
        auto g = make_gprs();
        g[4].UD[0] = 6;
        g[5].UD[0] = 42;
        run_sl1_pair(prog_bnel, g.data(), nullptr, "sl1_bnel_active", 2, "sl1_bnel_multi_iter");

        g[4].UD[0] = 1;
        g[5].UD[0] = 0x55aa1234ULL;
        run_sl1_pair(prog_bnel, g.data(), nullptr, "sl1_bnel_zero_active", 2, "sl1_bnel_zero_iter");

        std::vector<u32> prog_beql = {
            enc_addiu(4, 4, -1),
            enc_beql(4, 0, -2),
            enc_addiu(5, 5, 9),
        };
        g[4].UD[0] = 2;
        g[5].UD[0] = 77;
        run_sl1_pair(prog_beql, g.data(), nullptr, nullptr, 2, "sl1_beql_zero_iter");
        g[4].UD[0] = 1;
        run_sl1_pair(prog_beql, g.data(), nullptr, "sl1_beql_active", 2, "sl1_beql_multi_iter");

        std::vector<u32> prog_bgezl = {
            enc_addiu(4, 4, -1),
            enc_bgezl(4, -2),
            enc_addiu(5, 5, 13),
        };
        g[4].SD[0] = 0;
        g[5].UD[0] = 99;
        run_sl1_pair(prog_bgezl, g.data(), nullptr, nullptr, 2, "sl1_bgezl_zero_iter");
        g[4].SD[0] = 5;
        run_sl1_pair(prog_bgezl, g.data(), nullptr, "sl1_bgezl_active", 2, "sl1_bgezl_multi_iter");
    }

    // 5. BLTZAL / BGEZAL ($ra integrity) & FPU BC1F / BC1TL loops
    {
        auto g = make_gprs();
        g[4].SD[0] = -5;
        g[5].UD[0] = 10;
        g[31].UD[0] = 0xdeadbeefULL;
        run_sl1_pair({enc_addu(5, 5, 4), enc_bltzal(4, -2), enc_addiu(4, 4, 1)},
                     g.data(), nullptr, "sl1_bltzal_active", 2, "sl1_bltzal_ra");

        g[4].SD[0] = 5;
        run_sl1_pair({enc_addiu(4, 4, -1), enc_bgezal(4, -2), enc_addiu(5, 5, 3)},
                     g.data(), nullptr, "sl1_bgezal_active", 2, "sl1_bgezal_ra");

        u32 fpr[32] = {};
        fpr[0] = 0x3f800000u; // 1.0f
        fpr[1] = 0x3f800000u; // 1.0f
        fpr[2] = 0x40c00000u; // 6.0f
        g = make_gprs();
        g[4].UD[0] = 0;
        g[5].UD[0] = 100;
        run_sl1_pair({
            enc_adds(0, 0, 1),
            enc_ceqs(0, 2),
            enc_addiu(4, 4, 1),
            enc_bc1f(-4),
            enc_addiu(5, 5, 7),
        }, g.data(), fpr, "sl1_bc1f_active", 2, "sl1_bc1f_fpu", true);

        fpr[0] = 0x3f800000u;
        run_sl1_pair({
            enc_adds(0, 0, 1),
            enc_clts(0, 2),
            enc_bc1tl(-3),
            enc_addiu(4, 4, 1),
        }, g.data(), fpr, "sl1_bc1tl_active", 1, "sl1_bc1tl_fpu", true);
    }

    // 6. NFS Carbon-style store + softmem (EnableFastmem=false) + MMIO fastmem backpatch
    {
        auto g = make_gprs();
        g[4].UD[0] = EE_TEST_SCRATCH;
        g[5].UD[0] = 10;
        g[6].UD[0] = 0xabc1u;
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        run_sl1_pair({
            enc_sw(6, 0, 4),
            enc_addiu(4, 4, 4),
            enc_addiu(6, 6, 17),
            enc_addiu(5, 5, -1),
            enc_bne(5, 0, -5),
            0u,
        }, g.data(), nullptr, "sl1_carbon_softmem_active", 3, "sl1_carbon_softmem_parity");

        // Fastmem ON with RCNT0_COUNT MMIO read triggers backpatch -> recClear -> backedge_stub!
        EmuConfig.Cpu.Recompiler.EnableFastmem = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        const u32 mmio_pc = alloc_code_page();
        g = make_gprs();
        g[5].UD[0] = 0x10000000u; // RCNT0_COUNT MMIO
        g[6].UD[0] = 6;
        g[7].UD[0] = 0;
        g[8].UD[0] = EE_TEST_SCRATCH;
        std::vector<u32> prog_mmio = {
            enc_lw(9, 0, 5),
            enc_sw(6, 0, 8),
            enc_addiu(8, 8, 4),
            enc_xor(7, 7, 6),
            enc_addiu(6, 6, -1),
            enc_bne(6, 0, -6),
            0u,
        };
        EESnapshot jit_mmio;
        auto setup_mmio = [&]() {
            for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
                memWrite8(EE_TEST_SCRATCH + i, 0x33);
            for (size_t i = 0; i < prog_mmio.size(); ++i)
                memWrite32(mmio_pc + static_cast<u32>(i * 4), prog_mmio[i]);
            memWrite32(mmio_pc + static_cast<u32>(prog_mmio.size() * 4), 0x1000ffffu);
            memWrite32(mmio_pc + static_cast<u32>((prog_mmio.size() + 1) * 4), 0u);
        };
        reset_stats();
        run_custom_jit(4096, mmio_pc, setup_mmio, g.data(), nullptr, jit_mmio);
        check_selfloop_active_at(mmio_pc, "sl1_mmio_backpatch_active", 3);
        bool mmio_ok = (jit_mmio.gpr[6] == 0) &&
                       (jit_mmio.gpr[7] == (6 ^ 5 ^ 4 ^ 3 ^ 2 ^ 1)) &&
                       (jit_mmio.gpr[8] == EE_TEST_SCRATCH + 24);
        for (u32 i = 0; i < 6 && mmio_ok; ++i)
        {
            u32 w = 0;
            std::memcpy(&w, &jit_mmio.scratch[i * 4], 4);
            mmio_ok = (w == 6u - i);
        }
        Check(mmio_ok, "sl1_mmio_backpatch_loop_parity");
    }

    // 7. 128-bit LQ/SQ/MMI coexistence (scalar pointers/counter pinned, 128-bit reg excluded)
    {
        auto g = make_gprs();
        g[4].UD[0] = EE_TEST_SCRATCH;
        g[5].UD[0] = EE_TEST_SCRATCH + 128;
        g[6].UD[0] = 4;
        g[10].UD[0] = 0x1122334455667788ULL;
        g[10].UD[1] = 0x99aabbccddeeff00ULL;
        run_sl1_pair({
            enc_lq(8, 0, 4),
            enc_paddw(8, 8, 10),
            enc_sq(8, 0, 5),
            enc_addiu(4, 4, 16),
            enc_addiu(5, 5, 16),
            enc_addiu(6, 6, -1),
            enc_bne(6, 0, -7),
            0u,
        }, g.data(), nullptr, "sl1_lq_sq_mmi_active", 3, "sl1_lq_sq_mmi_coexist");
    }

    // 8. Mid-loop disruption: pinned reg overwritten with constant, MULT/MFLO, unfused LWL+LWR/SDL+SDR
    {
        auto g = make_gprs();
        g[4].UD[0] = 5;
        g[5].UD[0] = 10;
        g[6].UD[0] = 3;
        run_sl1_pair({
            enc_addu(5, 5, 6),
            enc_ori(6, 0, 0x1234),
            enc_mult(5, 6),
            enc_mflo(7),
            enc_addiu(4, 4, -1),
            enc_bne(4, 0, -6),
            enc_addiu(6, 6, 1),
        }, g.data(), nullptr, "sl1_const_overwrite_active", 2, "sl1_const_overwrite_mult_mflo", false, true, true);

        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        g = make_gprs();
        g[4].UD[0] = EE_TEST_SCRATCH + 1;
        g[5].UD[0] = EE_TEST_SCRATCH + 129;
        g[6].UD[0] = 6;
        g[7].UD[0] = 0x55aa;
        run_sl1_pair({
            enc_lwl(8, 3, 4),
            enc_lwr(8, 0, 4),
            enc_sdl(8, 7, 5),
            enc_sdr(8, 0, 5),
            enc_addu(7, 7, 8),
            enc_addiu(4, 4, 8),
            enc_addiu(5, 5, 8),
            enc_addiu(6, 6, -1),
            enc_bne(6, 0, -9),
            0u,
        }, g.data(), nullptr, "sl1_unaligned_active", 2, "sl1_unaligned_calleesaved_pressure");
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    }

    // 9. Mid-loop event exit & resume (verifies dirty pinned regs spill cleanly at event boundary)
    {
        const u32 ev_pc = alloc_code_page();
        std::vector<u32> prog_ev = {
            enc_addu(5, 5, 4),
            enc_sll(6, 5, 1),
            enc_xor(7, 7, 6),
            enc_addiu(4, 4, -1),
            enc_bne(4, 0, -5),
            0u,
            0x1000ffffu, 0u,
        };
        auto g = make_gprs();
        g[4].UD[0] = 20;
        g[5].UD[0] = 7;
        g[6].UD[0] = 0;
        g[7].UD[0] = 0x1357u;
        auto setup_ev = [&]() {
            for (size_t i = 0; i < prog_ev.size(); ++i)
                memWrite32(ev_pc + static_cast<u32>(i * 4), prog_ev[i]);
        };
        EESnapshot ref_ev, jit_ev_mid, jit_ev_end;
        run_custom_interp(4000, ev_pc, setup_ev, g.data(), nullptr, ref_ev);

        reset_stats();
        run_custom_jit(12, ev_pc, setup_ev, g.data(), nullptr, jit_ev_mid, true);
        check_selfloop_active_at(ev_pc, "sl1_event_exit_active", 3);
        Check(jit_ev_mid.gpr[4] > 0 && jit_ev_mid.gpr[4] < 20 && jit_ev_mid.pc == ev_pc,
              "sl1_event_exit_stopped_mid_loop");
        run_custom_jit(4096, jit_ev_mid.pc, nullptr, nullptr, nullptr, jit_ev_end, false);
        cmp_state(ref_ev, jit_ev_end, "sl1_event_exit_resume_parity");
    }

    // 10. Mid-loop SMC self-modification (recClear -> backedge_site -> backedge_stub)
    //     + explicit recClear backedge jump-encoding check!
    {
        const u32 smc_pc = alloc_code_page();
        const u32 new_insn = enc_addiu(5, 5, 100);
        std::vector<u32> prog_smc_single = {
            enc_addiu(5, 5, 1),          // idx 0: patched on iter 1 to addiu a1, a1, 100
            enc_sw(7, 0, 8),             // idx 1: sw a3, 0(t0) -> modifies idx 0!
            enc_addiu(4, 4, -1),         // idx 2: a0--
            enc_bne(4, 0, -4),           // idx 3: bne a0, zero, -4 (self-loop!)
            0u,                          // idx 4: nop
            0x1000ffffu, 0u,
        };
        auto g = make_gprs();
        g[4].UD[0] = 8;
        g[5].UD[0] = 0;
        g[7].UD[0] = new_insn;
        g[8].UD[0] = smc_pc;
        auto setup_smc = [&]() {
            for (size_t i = 0; i < prog_smc_single.size(); ++i)
                memWrite32(smc_pc + static_cast<u32>(i * 4), prog_smc_single[i]);
        };
        EmuConfig.Cpu.Recompiler.EnableFastmem = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        EESnapshot ref_smc, jit_smc;
        run_custom_interp(4000, smc_pc, setup_smc, g.data(), nullptr, ref_smc);
        reset_stats();
        run_custom_jit(4096, smc_pc, setup_smc, g.data(), nullptr, jit_smc);
        Check(jit_smc.gpr[5] == 701 && jit_smc.gpr[4] == 0, "sl1_smc_self_modify_result");
        cmp_state(ref_smc, jit_smc, "sl1_smc_self_modify_parity");
        // Note: initial compile of smc_pc was SL-1 (blocks >= 1); SMC recompiled it as ProtMode_Manual.
        u64 smc_blocks = 0, smc_pins = 0, smc_be = 0;
        EmuCoreXOracleGetEeSelfLoopStats(&smc_blocks, &smc_pins, &smc_be);
        Check(smc_blocks >= 1 && smc_be >= 1, "sl1_smc_initial_block_was_sl1");

        // Explicit recClear() patch check on a freshly compiled clean self-loop
        const u32 clear_pc = alloc_code_page();
        std::vector<u32> prog_clear = {
            enc_addiu(5, 5, 3),
            enc_addiu(4, 4, -1),
            enc_bne(4, 0, -3),
            0u,
            0x1000ffffu, 0u,
        };
        auto setup_clear = [&]() {
            for (size_t i = 0; i < prog_clear.size(); ++i)
                memWrite32(clear_pc + static_cast<u32>(i * 4), prog_clear[i]);
        };
        EESnapshot tmp;
        g[4].UD[0] = 5;
        g[5].UD[0] = 0;
        reset_stats();
        run_custom_jit(4096, clear_pc, setup_clear, g.data(), nullptr, tmp);
        uptr site = 0, stub = 0;
        const bool got_be = EmuCoreXOracleGetEeBlockBackedge(clear_pc, &site, &stub);
        Check(got_be && site != 0 && stub != 0, "sl1_recclear_has_backedge");
        if (got_be && site != 0 && stub != 0)
        {
            const s64 expected_disp = static_cast<s64>(stub) - static_cast<s64>(site);
            const u32 expected_b = 0x14000000u | static_cast<u32>((expected_disp >> 2) & 0x03ffffffu);
            const u32 before_word = *reinterpret_cast<const u32*>(site);
            Cpu->Clear(clear_pc, 1);
            const u32 after_word = *reinterpret_cast<const u32*>(site);
            Check(before_word != expected_b && after_word == expected_b, "sl1_recclear_patches_backedge_to_stub");
        }
    }

    // 11. Non-eligibility guards: ProtMode_Manual page & WaitLoop (s_nBlockFF)
    {
        constexpr u32 kManualPc = 0x00081000u;
        std::vector<u32> prog_man = {
            enc_addiu(5, 5, 1),
            enc_addiu(4, 4, -1),
            enc_bne(4, 0, -3),
            0u,
            0x1000ffffu, 0u,
        };
        auto setup_man = [&]() {
            for (size_t i = 0; i < prog_man.size(); ++i)
                memWrite32(kManualPc + static_cast<u32>(i * 4), prog_man[i]);
        };
        auto g = make_gprs();
        g[4].UD[0] = 5;
        g[5].UD[0] = 0;
        EESnapshot ref_man, jit_man;
        run_custom_interp(4000, kManualPc, setup_man, g.data(), nullptr, ref_man);
        reset_stats();
        run_custom_jit(4096, kManualPc, setup_man, g.data(), nullptr, jit_man);
        uptr site = 0, stub = 0;
        EmuCoreXOracleGetEeBlockBackedge(kManualPc, &site, &stub);
        Check(site == 0 && stub == 0, "sl1_guard_manual_page_skipped");
        cmp_state(ref_man, jit_man, "sl1_guard_manual_page_parity");

        // WaitLoop (s_nBlockFF) guard on a fresh ProtMode_Write page
        const u32 wait_pc = alloc_code_page();
        EmuConfig.Speedhacks.WaitLoop = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        g = make_gprs();
        g[4].UD[0] = EE_TEST_SCRATCH;
        std::vector<u32> prog_wait = {
            enc_lw(5, 0, 4),
            enc_beq(5, 0, -2),
            0u,
            0x1000ffffu, 0u,
        };
        auto setup_wait = [&]() {
            memWrite32(EE_TEST_SCRATCH, 0);
            for (size_t i = 0; i < prog_wait.size(); ++i)
                memWrite32(wait_pc + static_cast<u32>(i * 4), prog_wait[i]);
        };
        EESnapshot jit_wait;
        reset_stats();
        run_custom_jit(64, wait_pc, setup_wait, g.data(), nullptr, jit_wait);
        site = stub = 0;
        EmuCoreXOracleGetEeBlockBackedge(wait_pc, &site, &stub);
        Check(site == 0 && stub == 0, "sl1_guard_waitloop_skipped");
    }
    EmuCoreXOracleSetEePins(-1);
}
} // namespace

#endif
