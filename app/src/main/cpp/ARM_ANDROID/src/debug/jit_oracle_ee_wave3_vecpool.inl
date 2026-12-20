// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 3A EE-9 oracle: expanded EE vector register pool (EE_XMM_COUNT=29, 27 usable NEON regs),
// Q16..Q28-first preference, COP2 < iREGCNT_XMM-1 isolation, recQMTC2 rename guard,
// 24-live FPU + clamp constants (S8/S9), 20-live 128-bit MMI + LO/HI, fastmem fault/backpatch
// ABI preservation for Q16..Q28, conditional branch Save/LoadBranchState, and TEQ trap path.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void EeWave3VecpoolTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_fastmem = EmuConfig.Cpu.Recompiler.EnableFastmem;
    ScopedGuard restore_cfg([&]() {
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });

    auto f32_bits = [](float v) -> u32 {
        u32 bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        return bits;
    };

    auto compare_full = [&](const EESnapshot& ref, const EESnapshot& jit, const char* label,
                            bool cmp_fpu = true, bool cmp_vu0 = true, bool cmp_scratch = true) {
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
        if (ok && (jit.hi != ref.hi || jit.lo != ref.lo || jit.hi1 != ref.hi1 || jit.lo1 != ref.lo1))
        {
            std::printf("DIFF %s HILO jit=%016llx/%016llx:%016llx/%016llx ref=%016llx/%016llx:%016llx/%016llx\n",
                label,
                static_cast<unsigned long long>(jit.hi1), static_cast<unsigned long long>(jit.hi),
                static_cast<unsigned long long>(jit.lo1), static_cast<unsigned long long>(jit.lo),
                static_cast<unsigned long long>(ref.hi1), static_cast<unsigned long long>(ref.hi),
                static_cast<unsigned long long>(ref.lo1), static_cast<unsigned long long>(ref.lo));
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
            if (ok && (jit.acc != ref.acc || jit.fcr31 != ref.fcr31))
            {
                std::printf("DIFF %s FPU_CTL acc=%08x/%08x fcr31=%08x/%08x\n",
                    label, jit.acc, ref.acc, jit.fcr31, ref.fcr31);
                ok = false;
            }
        }
        if (ok && cmp_vu0)
        {
            if (std::memcmp(jit.vu0_vf, ref.vu0_vf, sizeof(ref.vu0_vf)) != 0)
            {
                for (u32 i = 0; i < 128; ++i)
                {
                    if (jit.vu0_vf[i] != ref.vu0_vf[i])
                    {
                        std::printf("DIFF %s VF[%u].%c jit=%08x ref=%08x\n",
                            label, i / 4, "xyzw"[i & 3], jit.vu0_vf[i], ref.vu0_vf[i]);
                        break;
                    }
                }
                ok = false;
            }
            else if (std::memcmp(jit.vu0_acc, ref.vu0_acc, sizeof(ref.vu0_acc)) != 0)
            {
                std::printf("DIFF %s VU0.ACC jit=%08x,%08x,%08x,%08x ref=%08x,%08x,%08x,%08x\n",
                    label,
                    jit.vu0_acc[0], jit.vu0_acc[1], jit.vu0_acc[2], jit.vu0_acc[3],
                    ref.vu0_acc[0], ref.vu0_acc[1], ref.vu0_acc[2], ref.vu0_acc[3]);
                ok = false;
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

    // --- Test 1: Allocator contract (sizes, Q16..Q28-first, Q8/Q9 skip, Q15 last, COP2 < 15) ---
    {
        Check(EE_XMM_COUNT == 29 && iREGCNT_XMM == 16 &&
              std::size(xmmregs) == 29 && std::size(g_xmmtypes) == 29,
              "ee-wave3-vecpool allocator array dimensions");

        _initXMMregs();
        bool high_first_ok = true;
        bool no_clamp_ok = true;
        bool q15_last_ok = true;
        int seen[29]{};
        for (int n = 0; n < 27; ++n)
        {
            const int r = _allocTempXMMreg(XMMT_INT);
            if (r < 0 || r >= 29 || seen[r] != 0)
            {
                high_first_ok = false;
                break;
            }
            seen[r] = 1;
            if (r == 8 || r == 9)
                no_clamp_ok = false;
            // First 13 slots must come from Q16..Q28.
            if (n < 13 && (r < 16 || r >= 29))
                high_first_ok = false;
            // Next 13 slots must come from Q0..Q7, Q10..Q14.
            if (n >= 13 && n < 26 && (r < 0 || r >= 15))
                high_first_ok = false;
            // Very last (27th) slot must be Q15 (VU_HOST_XMMPQ).
            if (n == 26 && r != 15)
                q15_last_ok = false;
        }
        Check(high_first_ok, "ee-wave3-vecpool allocates Q16..Q28 first then Q0..Q14 (27 unique)");
        Check(no_clamp_ok, "ee-wave3-vecpool skips pinned Q8/Q9 clamp constants");
        Check(q15_last_ok, "ee-wave3-vecpool reserves Q15 (VU_HOST_XMMPQ) as last slot");

        // COP2 VF allocation must stay strictly < 15 even when Q16..Q28 are completely empty.
        _initXMMregs();
        bool cop2_ok = true;
        for (int vf = 1; vf <= 13; ++vf)
        {
            const int r = _allocVFtoXMMreg(vf, MODE_WRITE); // MODE_WRITE emits no code
            if (r < 0 || r >= 15 || r == 8 || r == 9)
            {
                std::printf("DIFF ee-wave3-vecpool _allocVFtoXMMreg(%d) returned %d\n", vf, r);
                cop2_ok = false;
                break;
            }
        }
        Check(cop2_ok, "ee-wave3-vecpool COP2 _allocVFtoXMMreg stays in Q0..Q7/Q10..Q14");
        _initXMMregs();
    }

    // MIPS encoding helpers
    auto cop1_s = [](u32 fs, u32 ft, u32 fd, u32 funct) -> u32 {
        return (0x11u << 26) | (0x10u << 21) | (ft << 16) | (fs << 11) | (fd << 6) | funct;
    };
    auto mmi_r = [](u32 rs, u32 rt, u32 rd, u32 sa, u32 funct) -> u32 {
        return (0x1Cu << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | funct;
    };
    auto paddw  = [&](u32 rs, u32 rt, u32 rd) { return mmi_r(rs, rt, rd, 0x00u, 0x08u); };
    auto psubw  = [&](u32 rs, u32 rt, u32 rd) { return mmi_r(rs, rt, rd, 0x01u, 0x08u); };
    auto pextlw = [&](u32 rs, u32 rt, u32 rd) { return mmi_r(rs, rt, rd, 0x12u, 0x08u); };
    auto pextuw = [&](u32 rs, u32 rt, u32 rd) { return mmi_r(rs, rt, rd, 0x12u, 0x28u); };
    auto pmaddw = [&](u32 rs, u32 rt, u32 rd) { return mmi_r(rs, rt, rd, 0x00u, 0x09u); };
    auto pmfhl  = [&](u32 rd)                 { return mmi_r(0, 0, rd, 0x00u, 0x30u); };
    auto pmthl  = [&](u32 rs)                 { return mmi_r(rs, 0, 0, 0x00u, 0x31u); };

    auto mips_qmtc2 = [](u32 rt, u32 fs) { return (0x12u << 26) | (0x05u << 21) | (rt << 16) | (fs << 11); };
    auto mips_qmfc2 = [](u32 rt, u32 fs) { return (0x12u << 26) | (0x01u << 21) | (rt << 16) | (fs << 11); };
    auto mips_vadd  = [](u32 fd, u32 fs, u32 ft) { return (0x12u << 26) | (1u << 25) | (0xFu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x28u; };
    auto mips_vmul  = [](u32 fd, u32 fs, u32 ft) { return (0x12u << 26) | (1u << 25) | (0xFu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x2Au; };
    auto mips_vdiv  = [](u32 fs, u32 fsf, u32 ft, u32 ftf) {
        return (0x12u << 26) | (1u << 25) | (ftf << 23) | (fsf << 21) | (ft << 16) | (fs << 11) | (0x0Eu << 6) | 0x3Cu;
    };
    auto mips_vaddq = [](u32 fd, u32 fs) {
        return (0x12u << 26) | (1u << 25) | (0xFu << 21) | (fs << 11) | (fd << 6) | 0x20u;
    };

    // --- Test 2: 24-live FPU pressure + clamp constants (S8/S9) across special values ---
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        u32 fpr_init[32]{};
        for (u32 f = 0; f < 24; ++f)
            fpr_init[f] = f32_bits(1.25f + static_cast<float>(f) * 0.75f);
        fpr_init[24] = 0x7F7FFFFFu; // +FLT_MAX
        fpr_init[25] = 0xFF7FFFFFu; // -FLT_MAX
        fpr_init[26] = 0x7FC00000u; // QNaN
        fpr_init[27] = 0x00000000u; // +0.0f
        fpr_init[28] = 0x80000000u; // -0.0f
        fpr_init[29] = f32_bits(1.0e20f); // large finite float for DIV.S parity across interp/JIT
        fpr_init[30] = f32_bits(9.0f);
        fpr_init[31] = f32_bits(4.0f);

        std::vector<u32> prog;
        // Touch f0..f23 so all 24 occupy Q16..Q28 + Q0..Q7/Q10..Q14 simultaneously.
        for (u32 f = 0; f < 24; ++f)
            prog.push_back(cop1_s(f, (f + 1) % 24, f, 0x00)); // ADD.S f, f, f+1
        for (u32 f = 0; f < 24; ++f)
            prog.push_back(cop1_s(f, (f + 5) % 24, f, 0x02)); // MUL.S f, f, f+5
        prog.push_back(cop1_s(0, 1, 0, 0x18));   // ADDA.S f0, f1
        prog.push_back(cop1_s(2, 3, 2, 0x1C));   // MADD.S f2, f2, f3
        prog.push_back(cop1_s(24, 25, 4, 0x28)); // MAX.S f4, +FLT_MAX, -FLT_MAX
        prog.push_back(cop1_s(24, 25, 5, 0x29)); // MIN.S f5, +FLT_MAX, -FLT_MAX
        prog.push_back(cop1_s(27, 28, 6, 0x00)); // ADD.S f6, +0, -0
        prog.push_back(cop1_s(26, 1, 7, 0x00));  // ADD.S f7, NaN, f1
        prog.push_back(cop1_s(29, 30, 8, 0x03)); // DIV.S f8, 1e20, 9.0
        prog.push_back(cop1_s(0, 30, 9, 0x04));  // SQRT.S f9, ft=f30 (9.0 -> 3.0)
        prog.push_back(cop1_s(0, 31, 10, 0x04)); // SQRT.S f10, ft=f31 (4.0 -> 2.0)
        // Re-read all 24 FPU regs in reverse order to ensure none were clobbered.
        for (u32 f = 23; f >= 1; --f)
            prog.push_back(cop1_s(f, f - 1, f, 0x00)); // ADD.S f, f, f-1
        // Verify f24/f25 (+-FLT_MAX) via MIN/MAX against result.
        prog.push_back(cop1_s(23, 24, 22, 0x29)); // MIN.S f22, f23, +FLT_MAX
        prog.push_back(cop1_s(22, 25, 21, 0x28)); // MAX.S f21, f22, -FLT_MAX

        const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, nullptr, fpr_init);
        const EESnapshot jit = RunEEProgram(true, prog, false, nullptr, nullptr, nullptr, fpr_init);
        compare_full(ref, jit, "ee-wave3-vecpool 24-live FPU + S8/S9 clamps", true, false, false);
    }

    // --- Test 3: 20-live 128-bit MMI + LO/HI pressure ---
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        GPR_reg gpr_init[32]{};
        gpr_init[4].UD[0] = EE_TEST_SCRATCH;
        for (u32 r = 8; r < 28; ++r)
        {
            gpr_init[r].UD[0] = 0x0102030405060708ull ^ (u64(r) * 0x0011223300445566ull);
            gpr_init[r].UD[1] = 0x8877665544332211ull ^ (u64(r) * 0x01030507090B0D0Full);
        }

        std::vector<u32> prog;
        // Seed HI/LO from r8, then run 20-live 128-bit MMI ops filling Q16..Q28 + Q0..Q14.
        prog.push_back(pmthl(8));
        for (u32 r = 8; r < 28; ++r)
            prog.push_back(paddw(r, ((r - 8 + 1) % 20) + 8, r));
        for (u32 r = 8; r < 28; ++r)
            prog.push_back(psubw(r, ((r - 8 + 7) % 20) + 8, r));
        prog.push_back(pmaddw(9, 10, 11));
        prog.push_back(pextlw(12, 13, 14));
        prog.push_back(pextuw(15, 16, 17));
        prog.push_back(pmfhl(18));
        for (u32 r = 8; r < 24; ++r)
            prog.push_back(MipsI(0x1F, 4, r, (r - 8) * 16)); // SQ r, off(a0)

        const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, gpr_init);
        const EESnapshot jit = RunEEProgram(true, prog, false, nullptr, nullptr, gpr_init);
        compare_full(ref, jit, "ee-wave3-vecpool 20-live 128-bit MMI + LO/HI", false, false, true);
    }

    // --- Test 4: Mixed EE FPU/MMI (Q16..Q28) + COP2 macro + QMTC2 rename guard ---
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        GPR_reg gpr_init[32]{};
        gpr_init[4].UD[0] = EE_TEST_SCRATCH;
        for (u32 r = 8; r < 20; ++r)
        {
            gpr_init[r].UD[0] = 0x1020304050607080ull + u64(r) * 0x11111111ull;
            gpr_init[r].UD[1] = 0x0102030405060708ull + u64(r) * 0x02020202ull;
        }
        // r20 is written by PADDW right before QMTC2 and never used afterward (dead -> triggers can_rename!).
        gpr_init[20].UD[0] = 0x3F8000003FC00000ull; // {1.5f, 1.0f}
        gpr_init[20].UD[1] = 0x4000000040400000ull; // {3.0f, 2.0f}

        u32 fpr_init[32]{};
        for (u32 f = 0; f < 16; ++f)
            fpr_init[f] = f32_bits(2.0f + static_cast<float>(f) * 0.5f);

        u32 vf_init[128]{};
        vf_init[0 * 4 + 3] = 0x3F800000u; // VF0.w = 1.0
        for (u32 v = 1; v < 10; ++v)
            for (u32 c = 0; c < 4; ++c)
                vf_init[v * 4 + c] = f32_bits(1.0f + static_cast<float>(v * 4 + c) * 0.25f);

        std::vector<u32> prog;
        // Fill Q16..Q28 with live FPU + MMI values.
        for (u32 f = 0; f < 10; ++f)
            prog.push_back(cop1_s(f, f + 1, f, 0x00)); // ADD.S f, f, f+1
        for (u32 r = 8; r < 16; ++r)
            prog.push_back(paddw(r, r + 1, r));
        // Produce r20 via MMI (lands in Q16..Q28), then immediately QMTC2 r20, vf11 as its LAST use!
        prog.push_back(paddw(20, 0, 20));
        prog.push_back(mips_qmtc2(20, 11));           // exercises recQMTC2 rename guard for Q16..Q28!
        // Heavy COP2 macro using VDIV (Q15 PQ!), VADDQ, VADD, VMUL, LQC2/SQC2, QMFC2.
        prog.push_back(mips_vadd(3, 1, 2));           // VADD vf3, vf1, vf2
        prog.push_back(mips_vmul(4, 3, 11));          // VMUL vf4, vf3, vf11
        prog.push_back(mips_vdiv(4, 0, 2, 1));        // VDIV Q, vf4.x, vf2.y
        prog.push_back(mips_vaddq(5, 4));             // VADDq vf5, vf4, Q
        prog.push_back(MipsI(0x3E, 4, 5, 0));         // SQC2 vf5, 0(a0)
        prog.push_back(MipsI(0x36, 4, 6, 0));         // LQC2 vf6, 0(a0)
        prog.push_back(mips_qmfc2(21, 6));            // QMFC2 s5, vf6
        // Now consume all live EE FPU + MMI regs that sat in Q16..Q28 across COP2!
        for (u32 f = 0; f < 10; ++f)
            prog.push_back(cop1_s(f, (f + 3) % 10, f, 0x02)); // MUL.S
        for (u32 r = 8; r < 16; ++r)
            prog.push_back(psubw(r, ((r - 8 + 1) & 7) + 8, r));
        prog.push_back(MipsI(0x1F, 4, 21, 16));       // SQ s5, 16(a0)

        const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, gpr_init, fpr_init, nullptr, vf_init);
        const EESnapshot jit = RunEEProgram(true, prog, false, nullptr, nullptr, gpr_init, fpr_init, nullptr, vf_init);
        compare_full(ref, jit, "ee-wave3-vecpool mixed Q16..Q28 + COP2 + QMTC2 rename guard", true, true, true);
    }

    // --- Test 5: Fastmem fault & backpatch ABI preservation with 18+ FPU/MMI regs live in Q16..Q28 ---
    for (bool fastmem : {false, true})
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = fastmem;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        GPR_reg gpr_init[32]{};
        gpr_init[4].UD[0] = 0x10000020ull; // T0_COMP MMIO (deterministic, faults in fastmem!)
        gpr_init[5].UD[0] = EE_TEST_SCRATCH;
        for (u32 r = 8; r < 18; ++r)
        {
            gpr_init[r].UD[0] = 0xA0B0C0D000000000ull + u64(r) * 0x12345678ull;
            gpr_init[r].UD[1] = 0x0F1E2D3C4B5A6978ull + u64(r) * 0x00110022ull;
        }
        u32 fpr_init[32]{};
        for (u32 f = 0; f < 16; ++f)
            fpr_init[f] = f32_bits(3.0f + static_cast<float>(f) * 1.125f);

        std::vector<u32> prog;
        for (u32 f = 0; f < 12; ++f)
            prog.push_back(cop1_s(f, f + 1, f, 0x00)); // fills Q16..Q27
        for (u32 r = 8; r < 16; ++r)
            prog.push_back(paddw(r, r + 1, r));       // fills Q28 + Q0..Q7
        // Faulting MMIO read (T0_COMP) while 20 vector regs are live!
        prog.push_back(MipsI(0x23, 4, 2, 0));         // LW v0, 0(a0) -> MMIO
        // Consume all live vector regs after the fault/backpatch thunk returns.
        for (u32 f = 0; f < 12; ++f)
            prog.push_back(cop1_s(f, (f + 1) % 12, f, 0x02));
        for (u32 r = 8; r < 16; ++r)
            prog.push_back(psubw(r, r + 1, r));
        prog.push_back(MipsI(0x1F, 5, 8, 0));         // SQ t0, 0(a1)

        // Run the compiled block TWICE without Cpu->Reset() so iteration #1 triggers
        // fastmem fault & emits the backpatch thunk, and iteration #2 executes the patched thunk!
        const EESnapshot ref = RunEEProgram(false, prog, false, nullptr, nullptr, gpr_init, fpr_init);
        const EESnapshot jit1 = RunEEProgram(true, prog, false, nullptr, nullptr, gpr_init, fpr_init);
        // Re-execute the exact same compiled block WITHOUT resetting the JIT cache.
        cpuRegs.pc = EE_TEST_PC;
        cpuRegs.cycle = 0;
        cpuRegs.branch = 0;
        cpuRegs.nextEventCycle = 0x7fffffffu;
        EEsCycle = 0;
        EEoCycle = 0;
        std::memcpy(cpuRegs.GPR.r, gpr_init, sizeof(cpuRegs.GPR.r));
        for (u32 r = 0; r < 32; ++r)
            fpuRegs.fpr[r].UL = fpr_init[r];
        fpuRegs.ACC.UL = 0;
        fpuRegs.fprc[31] = 0;
        for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
            memWrite8(EE_TEST_SCRATCH + i, static_cast<u8>(i * 13 + 7));
        EmuCoreXEEForceExitAfterFirstBlock();
        Cpu->Execute();
        EESnapshot jit2;
        CaptureEE(jit2);
        char lbl1[96], lbl2[96];
        std::snprintf(lbl1, sizeof(lbl1), "ee-wave3-vecpool MMIO ABI fastmem=%d run1", fastmem ? 1 : 0);
        std::snprintf(lbl2, sizeof(lbl2), "ee-wave3-vecpool MMIO ABI fastmem=%d run2(patched)", fastmem ? 1 : 0);
        compare_full(ref, jit1, lbl1, true, false, true);
        compare_full(ref, jit2, lbl2, true, false, true);
    }

    // --- Test 6: Conditional branch (Save/LoadBranchState) + non-taken TEQ trap with 18+ live vector regs ---
    for (int taken : {0, 1})
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        constexpr u32 kBase = EE_TEST_PC;
        constexpr u32 kTarget = EE_TEST_PC + 0x80;
        std::vector<u32> flat(0x100 / 4, 0);

        GPR_reg gpr_init[32]{};
        gpr_init[4].UD[0] = taken ? 1u : 0u;
        gpr_init[5].UD[0] = 0u;
        gpr_init[6].UD[0] = 7u; // != 0 so TEQ never traps
        for (u32 r = 8; r < 16; ++r)
        {
            gpr_init[r].UD[0] = 0x55AA55AA00000000ull + u64(r) * 0x10101ull;
            gpr_init[r].UD[1] = 0x123456789ABCDEF0ull ^ u64(r);
        }
        u32 fpr_init[32]{};
        for (u32 f = 0; f < 14; ++f)
            fpr_init[f] = f32_bits(0.5f + static_cast<float>(f));

        std::vector<u32> head;
        for (u32 f = 0; f < 12; ++f)
            head.push_back(cop1_s(f, f + 1, f, 0x00));
        for (u32 r = 8; r < 16; ++r)
            head.push_back(paddw(r, r + 1, r));
        // Non-taken TEQ a1, a2 (exercises recTrapTakenPath_emit_oaknut saved_xmmregs[EE_XMM_COUNT]!).
        head.push_back(MipsR(5, 6, 0, 0, 0x34));      // TEQ a1, a2
        // Branch offset from delay slot pc -> kTarget
        const u32 branch_idx = static_cast<u32>(head.size());
        const s32 off = static_cast<s32>((kTarget - (kBase + (branch_idx + 1) * 4)) / 4);
        head.push_back(MipsI(0x05, 4, 0, static_cast<u32>(static_cast<u16>(off)))); // BNE a0, zero, kTarget
        head.push_back(cop1_s(0, 1, 2, 0x02));        // delay slot: MUL.S f2, f0, f1
        for (u32 f = 0; f < 12; ++f)
            head.push_back(cop1_s(f, 12, f, 0x00));   // fallthrough path
        for (u32 r = 8; r < 16; ++r)
            head.push_back(psubw(r, 8, r));
        for (size_t i = 0; i < head.size(); ++i) flat[i] = head[i];

        std::vector<u32> tail;
        for (u32 f = 0; f < 12; ++f)
            tail.push_back(cop1_s(f, 13, f, 0x02));   // taken path
        for (u32 r = 8; r < 16; ++r)
            tail.push_back(paddw(r, 9, r));
        const size_t tidx = (kTarget - kBase) / 4;
        for (size_t i = 0; i < tail.size(); ++i) flat[tidx + i] = tail[i];

        char label[96];
        std::snprintf(label, sizeof(label), "ee-wave3-vecpool branch+TEQ Q16..Q28 taken=%d", taken);
        const EESnapshot ref = RunEEProgram(false, flat, true, nullptr, nullptr, gpr_init, fpr_init);
        const EESnapshot jit = RunEEProgram(true, flat, true, nullptr, nullptr, gpr_init, fpr_init);
        compare_full(ref, jit, label, true, false, false);
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
