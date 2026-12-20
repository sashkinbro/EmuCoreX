// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 3B EE-5 oracle: fused LWL/LWR, LDL/LDR, SWL/SWR, SDL/SDR pairs (both orders,
// all offsets, runtime & constant base, negative/positive immediates, GPR.UD[1] preservation),
// cycle-count parity, non-fusion guards (rt==rs, rt==0, offset mismatch/wrap, delay slot),
// MMIO backpatch thunk + vtlb_IsFaultingPC fallback with live GPRs & Q16..Q28 XMMs,
// page-boundary unmapped straddle, and SMC write-protected code page straddle.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void EeWave3UnalignedPairTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_fastmem = EmuConfig.Cpu.Recompiler.EnableFastmem;
    ScopedGuard restore_cfg([&]() {
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });

    auto cmp_state = [&](const EESnapshot& ref, const EESnapshot& jit, const char* label,
                         bool cmp_cycle = false, bool cmp_fpu = false, bool cmp_scratch = true) {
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
        if (ok && cmp_cycle && jit.cycle != ref.cycle)
        {
            std::printf("DIFF %s CYCLE jit=%u ref=%u\n", label, jit.cycle, ref.cycle);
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

    auto rerun_without_reset = [&](const GPR_reg* gpr_init, const u32* fpr_init = nullptr) {
        cpuRegs.pc = EE_TEST_PC;
        cpuRegs.cycle = 0;
        cpuRegs.branch = 0;
        cpuRegs.nextEventCycle = 0x7fffffffu;
        EEsCycle = 0;
        EEoCycle = 0;
        std::memset(cpuRegs.GPR.r, 0, sizeof(cpuRegs.GPR.r));
        if (gpr_init)
            std::memcpy(cpuRegs.GPR.r, gpr_init, sizeof(cpuRegs.GPR.r));
        std::memset(&fpuRegs, 0, sizeof(fpuRegs));
        if (fpr_init)
            for (u32 r = 0; r < 32; ++r)
                fpuRegs.fpr[r].UL = fpr_init[r];
        for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
            memWrite8(EE_TEST_SCRATCH + i, static_cast<u8>(i * 13 + 7));
        EmuCoreXEEForceExitAfterFirstBlock();
        Cpu->Execute();
        EESnapshot out;
        CaptureEE(out);
        return out;
    };

    constexpr u32 OP_LWL = 0x22u;
    constexpr u32 OP_LWR = 0x26u;
    constexpr u32 OP_LDL = 0x1Au;
    constexpr u32 OP_LDR = 0x1Bu;
    constexpr u32 OP_SWL = 0x2Au;
    constexpr u32 OP_SWR = 0x2Eu;
    constexpr u32 OP_SDL = 0x2Cu;
    constexpr u32 OP_SDR = 0x2Du;

    auto mips_ls = [](u32 op, u32 rs, u32 rt, s32 imm) -> u32 {
        return MipsI(op, rs, rt, static_cast<u32>(static_cast<u16>(imm)));
    };
    auto mmi_paddw = [](u32 rs, u32 rt, u32 rd) -> u32 {
        return (0x1Cu << 26) | (rs << 21) | (rt << 16) | (rd << 11) | 0x08u;
    };
    auto cop1_add_s = [](u32 fs, u32 ft, u32 fd) -> u32 {
        return (0x11u << 26) | (0x10u << 21) | (ft << 16) | (fs << 11) | (fd << 6);
    };

    EmuConfig.Cpu.Recompiler.EnableFastmem = true;
    g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

    // Seed scratch with high-bit bytes so sign-extension of bit-31 is thoroughly tested.
    // --- Test 1: All 4 pairs x both orders x all offsets x runtime & const base + GPR.UD[1] preservation ---
    {
        bool all_loads_ok = true;
        bool all_stores_ok = true;
        bool all_cycles_ok = true;

        GPR_reg gpr_init[32]{};
        gpr_init[4].UD[0] = EE_TEST_SCRATCH + 16; // runtime base
        gpr_init[8].UD[0] = 0xDEADBEEFCAFEBABEull;
        gpr_init[8].UD[1] = 0x123456789ABCDEF0ull; // upper 64 must survive fused loads!
        gpr_init[9].UD[0] = 0x0011223344556677ull;
        gpr_init[9].UD[1] = 0xFEDCBA9876543210ull;

        struct PairSpec { u32 op_hi, op_lo; int w; bool is_load; };
        const PairSpec specs[] = {
            {OP_LWL, OP_LWR, 4, true},
            {OP_LDL, OP_LDR, 8, true},
            {OP_SWL, OP_SWR, 4, false},
            {OP_SDL, OP_SDR, 8, false},
        };

        for (const auto& sp : specs)
        {
            for (int hi_first = 0; hi_first <= 1; ++hi_first)
            {
                const int max_off = sp.w * 2;
                for (int off = 0; off < max_off; ++off)
                {
                    for (int mode = 0; mode < 3; ++mode)
                    {
                        // mode 0: runtime base, positive imm
                        // mode 1: runtime base, negative imm
                        // mode 2: const base (LUI + ORI inside block)
                        std::vector<u32> prog;
                        const u32 base_reg = 4;
                        s32 lo_imm = off;
                        GPR_reg g[32]{};
                        std::memcpy(g, gpr_init, sizeof(g));
                        if (mode == 1)
                        {
                            g[4].UD[0] = EE_TEST_SCRATCH + 48;
                            lo_imm = -32 + off;
                        }
                        else if (mode == 2)
                        {
                            const u32 addr = EE_TEST_SCRATCH + 16;
                            prog.push_back(MipsI(0x0Fu, 0, 5, (addr >> 16) & 0xffffu)); // LUI a1
                            prog.push_back(MipsI(0x0Du, 5, 5, addr & 0xffffu));         // ORI a1
                        }
                        const u32 rs = (mode == 2) ? 5 : base_reg;
                        const u32 rt = (sp.is_load ? 8u : 9u);
                        // Make rt dirty in XMM before fused load to verify GPR.UD[1] survives!
                        if (sp.is_load)
                            prog.push_back(mmi_paddw(rt, 0, rt));
                        const s32 hi_imm = lo_imm + (sp.w - 1);
                        if (hi_first)
                        {
                            prog.push_back(mips_ls(sp.op_hi, rs, rt, hi_imm));
                            prog.push_back(mips_ls(sp.op_lo, rs, rt, lo_imm));
                        }
                        else
                        {
                            prog.push_back(mips_ls(sp.op_lo, rs, rt, lo_imm));
                            prog.push_back(mips_ls(sp.op_hi, rs, rt, hi_imm));
                        }
                        if (!sp.is_load)
                        {
                            // Also test rt == 0 and rt == rs store pairs
                            if (hi_first)
                            {
                                prog.push_back(mips_ls(sp.op_hi, rs, 0, hi_imm + 16));
                                prog.push_back(mips_ls(sp.op_lo, rs, 0, lo_imm + 16));
                                prog.push_back(mips_ls(sp.op_hi, rs, rs, hi_imm + 32));
                                prog.push_back(mips_ls(sp.op_lo, rs, rs, lo_imm + 32));
                            }
                            else
                            {
                                prog.push_back(mips_ls(sp.op_lo, rs, 0, lo_imm + 16));
                                prog.push_back(mips_ls(sp.op_hi, rs, 0, hi_imm + 16));
                                prog.push_back(mips_ls(sp.op_lo, rs, rs, lo_imm + 32));
                                prog.push_back(mips_ls(sp.op_hi, rs, rs, hi_imm + 32));
                            }
                        }

                        const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, g);
                        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
                        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
                        const EESnapshot jit_unfused = RunEEProgram(true, prog, false, nullptr, nullptr, g);
                        EmuConfig.Cpu.Recompiler.EnableFastmem = true;
                        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
                        const EESnapshot jit = RunEEProgram(true, prog, false, nullptr, nullptr, g);
                        const bool eq_gpr = std::memcmp(jit.gpr, ref.gpr, sizeof(ref.gpr)) == 0 &&
                                            std::memcmp(jit.gpr_upper, ref.gpr_upper, sizeof(ref.gpr_upper)) == 0;
                        const bool eq_scr = std::memcmp(jit.scratch, ref.scratch, sizeof(ref.scratch)) == 0;
                        const bool eq_cyc = (jit.cycle == jit_unfused.cycle);
                        if (!eq_gpr || !eq_scr)
                        {
                            std::printf("DIFF ee-wave3-unaligned-pair op=%x/%x hi_first=%d off=%d mode=%d gpr=%d scr=%d\n",
                                sp.op_hi, sp.op_lo, hi_first, off, mode, eq_gpr, eq_scr);
                            if (sp.is_load) all_loads_ok = false; else all_stores_ok = false;
                        }
                        if (!eq_cyc)
                        {
                            std::printf("DIFF ee-wave3-unaligned-pair CYCLE op=%x/%x hi_first=%d off=%d mode=%d fused=%u unfused=%u\n",
                                sp.op_hi, sp.op_lo, hi_first, off, mode, jit.cycle, jit_unfused.cycle);
                            all_cycles_ok = false;
                        }
                    }
                }
            }
        }
        Check(all_loads_ok, "ee-wave3-unaligned-pair LWL/LWR & LDL/LDR matrix + UD[1]");
        Check(all_stores_ok, "ee-wave3-unaligned-pair SWL/SWR & SDL/SDR matrix + rt=0/rt=rs");
        Check(all_cycles_ok, "ee-wave3-unaligned-pair cycle count parity");
    }

    // --- Test 2: Non-fusion guards (rt==rs load, rt==0 load, offset mismatch, 16-bit wrap, rs/rt mismatch, delay slot) ---
    {
        GPR_reg g[32]{};
        g[4].UD[0] = EE_TEST_SCRATCH + 32;
        g[5].UD[0] = EE_TEST_SCRATCH + 40;
        g[8].UD[0] = 0x8011223344556677ull;
        g[9].UD[0] = 0x0102030405060708ull;

        struct GuardCase { const char* name; std::vector<u32> prog; bool multi; };
        std::vector<GuardCase> cases;
        // Seed 0(a0) with valid mapped pointer 0x00101028 so the 2nd load in rt==rs
        // (which uses the overwritten a0 as base!) stays inside mapped RAM on both intCpu & recCpu.
        cases.push_back({"LWL+LWR rt==rs", {
            MipsI(0x0Fu, 0, 10, 0x0010u), MipsI(0x0Du, 10, 10, 0x1028u),
            MipsI(0x2Bu, 4, 10, 0),
            mips_ls(OP_LWL, 4, 4, 3), mips_ls(OP_LWR, 4, 4, 0)
        }, false});
        cases.push_back({"LDL+LDR rt==rs", {
            MipsI(0x0Fu, 0, 10, 0x0010u), MipsI(0x0Du, 10, 10, 0x1028u),
            MipsI(0x3Fu, 4, 10, 0),
            mips_ls(OP_LDL, 4, 4, 7), mips_ls(OP_LDR, 4, 4, 0)
        }, false});
        cases.push_back({"LWL+LWR rt==0",  {mips_ls(OP_LWL, 4, 0, 3), mips_ls(OP_LWR, 4, 0, 0)}, false});
        cases.push_back({"LWL+LWR off+2",  {mips_ls(OP_LWL, 4, 8, 2), mips_ls(OP_LWR, 4, 8, 0)}, false});
        cases.push_back({"LWL+LWR off+4",  {mips_ls(OP_LWL, 4, 8, 4), mips_ls(OP_LWR, 4, 8, 0)}, false});
        cases.push_back({"LWL+LWR rs diff",{mips_ls(OP_LWL, 4, 8, 3), mips_ls(OP_LWR, 5, 8, 0)}, false});
        cases.push_back({"LWL+LWR rt diff",{mips_ls(OP_LWL, 4, 8, 3), mips_ls(OP_LWR, 4, 9, 0)}, false});
        for (u32 i = 0; i < 4; ++i)
            memWrite8(0x00111020u + i, static_cast<u8>(0xA1u + i * 17u));
        cases.push_back({"LWL+LWR 16-bit wrap", {
            MipsI(0x0Fu, 0, 6, 0x0010u), MipsI(0x0Du, 6, 6, 0x9023u),
            mips_ls(OP_LWL, 6, 8, 0x7ffd), mips_ls(OP_LWR, 6, 8, -32768)
        }, false});
        // Delay slot LWL followed by LWR at branch target
        cases.push_back({"delay-slot LWL / target LWR", {
            MipsI(0x04u, 0, 0, 1),          // BEQ zero, zero, +1 (skip 1 word)
            mips_ls(OP_LWL, 4, 8, 3),       // delay slot
            0x00000000u,
            mips_ls(OP_LWR, 4, 8, 0),       // target
        }, true});

        for (const auto& c : cases)
        {
            const EESnapshot ref = RunEEProgram(false, c.prog, c.multi, nullptr, nullptr, g);
            const EESnapshot jit = RunEEProgram(true, c.prog, c.multi, nullptr, nullptr, g);
            char lbl[96];
            std::snprintf(lbl, sizeof(lbl), "ee-wave3-unaligned-pair guard %s", c.name);
            cmp_state(ref, jit, lbl, false, false, true);
        }
    }

    // --- Test 3: MMIO backpatch thunk + vtlb_IsFaultingPC fallback with live GPRs & Q16..Q28 XMMs ---
    {
        const u32 mmio_ops[][2] = {
            {OP_LWL, OP_LWR},
            {OP_LWR, OP_LWL},
            {OP_SWL, OP_SWR},
            {OP_SWR, OP_SWL},
        };
        const char* mmio_names[] = {"LWL+LWR", "LWR+LWL", "SWL+SWR", "SWR+SWL"};
        u32 fpr_init[32]{};
        for (u32 f = 0; f < 16; ++f)
            fpr_init[f] = 0x3F800000u + f * 0x00200000u;

        for (size_t k = 0; k < 4; ++k)
        {
            const bool is_load = (k < 2);
            for (int off = 0; off < 4; ++off)
            {
                GPR_reg g[32]{};
                g[4].UD[0] = 0x10000020ull; // T0_COMP deterministic MMIO
                g[5].UD[0] = EE_TEST_SCRATCH;
                for (u32 r = 8; r < 18; ++r)
                {
                    g[r].UD[0] = 0x1122334455660000ull + r;
                    g[r].UD[1] = 0xAA55AA5500000000ull + r;
                }
                std::vector<u32> prog;
                // Keep 14 FPU regs live across the faulting fused pair (populates Q16..Q28!).
                for (u32 f = 0; f < 14; ++f)
                    prog.push_back(cop1_add_s(f, f + 1, f));
                const s32 hi_off = off + 3;
                const s32 lo_off = off;
                const u32 rt = is_load ? 2u : 9u;
                if (k % 2 == 0)
                {
                    prog.push_back(mips_ls(mmio_ops[k][0], 4, rt, hi_off));
                    prog.push_back(mips_ls(mmio_ops[k][1], 4, rt, lo_off));
                }
                else
                {
                    prog.push_back(mips_ls(mmio_ops[k][0], 4, rt, lo_off));
                    prog.push_back(mips_ls(mmio_ops[k][1], 4, rt, hi_off));
                }
                for (u32 f = 0; f < 14; ++f)
                    prog.push_back(cop1_add_s(f, (f + 1) % 14, f));
                prog.push_back(MipsI(0x2Bu, 5, 8, 0)); // SW t0, 0(a1)

                const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, g, fpr_init);
                const EESnapshot jit1 = RunEEProgram(true, prog, false, nullptr, nullptr, g, fpr_init);
                const EESnapshot jit2 = rerun_without_reset(g, fpr_init);
                char l1[96], l2[96];
                std::snprintf(l1, sizeof(l1), "ee-wave3-unaligned-pair MMIO %s off=%d run1", mmio_names[k], off);
                std::snprintf(l2, sizeof(l2), "ee-wave3-unaligned-pair MMIO %s off=%d run2(thunk)", mmio_names[k], off);
                cmp_state(ref, jit1, l1, false, true, true);
                cmp_state(ref, jit2, l2, false, true, true);
            }
        }
    }

    // --- Test 4: Page-boundary straddle into unmapped page (0x01FFFFFD / 0x01FFFFF9) ---
    {
        struct BoundarySpec { const char* name; u32 op1, op2; int w; u32 base; bool hi_first; };
        const BoundarySpec bspecs[] = {
            {"LWL+LWR unmapped", OP_LWL, OP_LWR, 4, 0x01FFFFFDu, true},
            {"LWR+LWL unmapped", OP_LWR, OP_LWL, 4, 0x01FFFFFDu, false},
            {"LDL+LDR unmapped", OP_LDL, OP_LDR, 8, 0x01FFFFF9u, true},
            {"LDR+LDL unmapped", OP_LDR, OP_LDL, 8, 0x01FFFFF9u, false},
            {"SWL+SWR unmapped", OP_SWL, OP_SWR, 4, 0x01FFFFFDu, true},
            {"SWR+SWL unmapped", OP_SWR, OP_SWL, 4, 0x01FFFFFDu, false},
            {"SDL+SDR unmapped", OP_SDL, OP_SDR, 8, 0x01FFFFF9u, true},
            {"SDR+SDL unmapped", OP_SDR, OP_SDL, 8, 0x01FFFFF9u, false},
        };
        for (const auto& bs : bspecs)
        {
            GPR_reg g[32]{};
            g[4].UD[0] = bs.base;
            g[8].UD[0] = 0x1122334455667788ull;
            g[9].UD[0] = 0xAABBCCDDEEFF0011ull;
            // Seed valid tail bytes right before 0x02000000.
            for (u32 a = bs.base; a < 0x02000000u; ++a)
                memWrite8(a, static_cast<u8>(0xC0u + (a & 0x1fu)));

            std::vector<u32> prog;
            if (bs.hi_first)
            {
                prog.push_back(mips_ls(bs.op1, 4, 8, bs.w - 1));
                prog.push_back(mips_ls(bs.op2, 4, 8, 0));
            }
            else
            {
                prog.push_back(mips_ls(bs.op1, 4, 8, 0));
                prog.push_back(mips_ls(bs.op2, 4, 8, bs.w - 1));
            }
            const bool is_load = (bs.op1 == OP_LWL || bs.op1 == OP_LWR || bs.op1 == OP_LDL || bs.op1 == OP_LDR);
            const EESnapshot jit1 = RunEEProgram(true, prog, false, nullptr, nullptr, g);
            const EESnapshot jit2 = rerun_without_reset(g);
            bool ok = true;
            if (is_load)
            {
                // Recompiler unmapped reads return 0 (vtlb_Miss compatibility path), never crash!
                ok = (jit1.gpr[8] == jit2.gpr[8]);
            }
            else
            {
                // Valid bytes before 0x02000000 must be written identically on run1 & run2.
                for (u32 a = bs.base; a < 0x02000000u; ++a)
                {
                    const u8 expected = static_cast<u8>((g[8].UD[0] >> ((a - bs.base) * 8)) & 0xffu);
                    if (memRead8(a) != expected)
                    {
                        std::printf("DIFF ee-wave3-unaligned-pair %s addr=%08x got=%02x exp=%02x\n",
                            bs.name, a, memRead8(a), expected);
                        ok = false;
                        break;
                    }
                }
            }
            char lbl[96];
            std::snprintf(lbl, sizeof(lbl), "ee-wave3-unaligned-pair %s (run1+run2)", bs.name);
            Check(ok, lbl);
        }
    }

    // --- Test 5: SMC write-protected code page straddle (SWL+SWR / SDL+SDR across 0x00104000) ---
    for (int is64 = 0; is64 <= 1; ++is64)
    {
        constexpr u32 kCodeTarget = 0x00104000u; // exact 16K page boundary, outside EE_TEST_SCRATCH
        const u32 orig_inst = MipsI(0x09u, 0, 2, 11);  // ADDIU v0, zero, 11
        const u32 patch_inst = MipsI(0x09u, 0, 2, 77); // ADDIU v0, zero, 77

        std::vector<u32> p;
        // a0 = 0x00103FFE (32-bit) or 0x00103FFC (64-bit), straddling 0x00104000.
        p.push_back(MipsI(0x0Fu, 0, 4, 0x0010u));
        p.push_back(MipsI(0x0Du, 4, 4, is64 ? 0x3FFCu : 0x3FFEu));
        // t0 = patch value positioned so bytes at kCodeTarget equal patch_inst
        const u64 patch_val = is64 ? (static_cast<u64>(patch_inst) << 32) : (static_cast<u64>(patch_inst) << 16);
        p.push_back(MipsI(0x0Fu, 0, 5, 0x0010u));
        p.push_back(MipsI(0x0Du, 5, 5, 0x4000u));
        // Call kCodeTarget first (write-protects page 0x00104000).
        p.push_back(MipsR(5, 0, 31, 0, 0x09)); // JALR ra, a1
        p.push_back(0);
        // Straddle-write patch_inst into kCodeTarget using fused SWL/SWR or SDL/SDR!
        if (is64)
        {
            p.push_back(mips_ls(OP_SDL, 4, 8, 7));
            p.push_back(mips_ls(OP_SDR, 4, 8, 0));
        }
        else
        {
            p.push_back(mips_ls(OP_SWL, 4, 8, 3));
            p.push_back(mips_ls(OP_SWR, 4, 8, 0));
        }
        // Call kCodeTarget a second time — must execute patch_inst (v0 = 77)!
        p.push_back(MipsR(5, 0, 31, 0, 0x09));
        p.push_back(0);
        // Preserve v0 in v1 (from 2nd call) and exit.
        p.push_back(MipsR(2, 0, 3, 0, 0x21)); // ADDU v1, v0, zero

        auto write_target = [&]() {
            memWrite32(kCodeTarget + 0, orig_inst);
            memWrite32(kCodeTarget + 4, MipsR(31, 0, 0, 0, 0x08)); // JR ra
            memWrite32(kCodeTarget + 8, 0);
        };

        GPR_reg g[32]{};
        g[8].UD[0] = patch_val;

        write_target();
        const EESnapshot ref = RunEEProgram(false, p, true, nullptr, nullptr, g);
        write_target();
        const EESnapshot jit = RunEEProgram(true, p, true, nullptr, nullptr, g);
        char lbl[96];
        std::snprintf(lbl, sizeof(lbl), "ee-wave3-unaligned-pair SMC page-straddle %s", is64 ? "SDL+SDR" : "SWL+SWR");
        Check(jit.gpr[3] == ref.gpr[3] && jit.gpr[3] == 77u, lbl);
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
