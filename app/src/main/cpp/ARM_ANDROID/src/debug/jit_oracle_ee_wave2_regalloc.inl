// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 2A EE-1 oracle: callee-saved X20-X23 allocation for X86TYPE_GPR,
// survival across C calls/VTLB/COP0, MODE_CALLEESAVED stress (SDL/SDR/SWL/SWR/LDL/LDR
// in JALR delay slots), COP2 macro interleaving, and IOP (X86TYPE_PSX) isolation.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void EeWave2RegallocTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_fastmem = EmuConfig.Cpu.Recompiler.EnableFastmem;
    ScopedGuard restore_cfg([&]() {
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });

    // --- Test 0: PROCESS_EE_SET_* / EEREC_* 5-bit packing round-trip (covers X20-X23..X31) ---
    {
        bool pack_ok = true;
        for (int s = 0; s < 32 && pack_ok; ++s)
        {
            const int t = (s * 7 + 3) & 31;
            const int d = (s * 13 + 5) & 31;
            const int lo = (s * 19 + 11) & 31;
            const int hi = (s * 23 + 17) & 31;
            const int info = PROCESS_EE_SET_S(s) | PROCESS_EE_SET_T(t) | PROCESS_EE_SET_D(d) |
                             PROCESS_EE_SET_LO(lo) | PROCESS_EE_SET_HI(hi);
            if (info < 0 ||
                (info & PROCESS_EE_XMM) != 0 ||
                (info & PROCESS_EE_S) == 0 ||
                (info & PROCESS_EE_T) == 0 ||
                (info & PROCESS_EE_D) == 0 ||
                (info & PROCESS_EE_LO) == 0 ||
                (info & PROCESS_EE_HI) == 0 ||
                EEREC_S != s || EEREC_T != t || EEREC_D != d ||
                EEREC_LO != lo || EEREC_HI != hi)
            {
                std::printf("DIFF ee-wave2-regalloc info-pack s=%d t=%d d=%d lo=%d hi=%d info=%08x\n", s, t, d, lo, hi, info);
                pack_ok = false;
            }
        }
        Check(pack_ok, "ee-wave2-regalloc PROCESS_EE_SET/EEREC 5-bit packing");
    }

    auto compare_gpr_and_scratch = [&](const EESnapshot& ref, const EESnapshot& jit, const char* label, bool cmp_scratch = true) {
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

    // Helper: emit 16 distinct GPR modifications (r8..r23 = t0..t7, s0..s7) to fill 12 caller-saved + 4 callee-saved GPRs.
    auto append_16_live_updates = [](std::vector<u32>& p, u32 salt) {
        for (u32 r = 8; r < 24; ++r)
            p.push_back(MipsI(0x09, r, r, static_cast<u32>((r * 37u + salt) & 0x7ffu))); // ADDIU r, r, imm
        for (u32 r = 8; r < 24; ++r)
            p.push_back(MipsR(r, ((r + 3) & 7) + 8, r, 0, 0x26)); // XOR r, r, partner
    };
    auto append_16_checksum = [](std::vector<u32>& p, u32 dst) {
        p.push_back(MipsR(0, 0, dst, 0, 0x21)); // ADDU dst, zero, zero
        for (u32 r = 8; r < 24; ++r)
        {
            p.push_back(MipsR(dst, r, dst, 0, 0x21));     // ADDU dst, dst, r
            p.push_back(MipsR(0, dst, dst, (r & 7), 0x00)); // SLL dst, dst, r&7 (mix order)
        }
    };

    u64 init_gpr[32]{};
    init_gpr[4] = EE_TEST_SCRATCH + 3; // unaligned base pointer
    init_gpr[5] = EE_TEST_SCRATCH + 16; // aligned base pointer
    init_gpr[6] = 0x1122334455667788ull;
    init_gpr[7] = 0xAABBCCDDEEFF0011ull;
    for (u32 r = 8; r < 24; ++r)
        init_gpr[r] = 0x1000000000000000ull + (r * 0x01020304ull);

    // --- Test 1: 16-live-GPR pressure (overflows caller-saved into X20-X23) ---
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        std::vector<u32> prog;
        append_16_live_updates(prog, 13);
        append_16_live_updates(prog, 97);
        append_16_checksum(prog, 2); // v0
        const EESnapshot ref = RunEEProgram(false, prog, false, init_gpr);
        const EESnapshot jit = RunEEProgram(true, prog, false, init_gpr);
        compare_gpr_and_scratch(ref, jit, "ee-wave2-regalloc 16-live-GPR pressure");
    }

    // --- Test 2: Survival across slow-path VTLB, unaligned accesses, and COP0 ---
    for (bool fastmem : {false, true})
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = fastmem;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        std::vector<u32> prog;
        append_16_live_updates(prog, 29);
        prog.push_back(MipsI(0x2B, 5, 8, 0));    // SW t0, 0(a1)
        prog.push_back(MipsI(0x23, 5, 9, 0));    // LW t1, 0(a1)
        prog.push_back(MipsI(0x3F, 5, 10, 8));   // SD t2, 8(a1)
        prog.push_back(MipsI(0x37, 5, 11, 8));   // LD t3, 8(a1)
        prog.push_back(MipsI(0x2A, 4, 12, 3));   // SWL t4, 3(a0)
        prog.push_back(MipsI(0x2E, 4, 12, 0));   // SWR t4, 0(a0)
        prog.push_back(MipsI(0x22, 4, 13, 3));   // LWL t5, 3(a0)
        prog.push_back(MipsI(0x26, 4, 13, 0));   // LWR t5, 0(a0)
        // COP0 MTC0/MFC0 on Index/Random-free register (CP0.EntryLo0 = 2, safe scratch)
        prog.push_back((0x10u << 26) | (0x04u << 21) | (14u << 16) | (2u << 11)); // MTC0 t6, EntryLo0
        prog.push_back((0x10u << 26) | (0x00u << 21) | (15u << 16) | (2u << 11)); // MFC0 t7, EntryLo0
        append_16_live_updates(prog, 61);
        append_16_checksum(prog, 2);
        const EESnapshot ref = RunEEProgram(false, prog, false, init_gpr);
        const EESnapshot jit = RunEEProgram(true, prog, false, init_gpr);
        compare_gpr_and_scratch(ref, jit, fastmem
            ? "ee-wave2-regalloc 16-live survive fastmem+unaligned+COP0"
            : "ee-wave2-regalloc 16-live survive slowmem+unaligned+COP0");
    }

    // --- Test 3: Worst-case MODE_CALLEESAVED pressure (JALR + SDL/SDR/SWL/SWR/LDL/LDR in delay slot) ---
    {
        struct DelayCase { const char* name; u32 op; u32 base_reg; u32 rt_reg; s16 off; };
        const DelayCase cases[] = {
            {"SDL", 0x2Cu, 4, 6, 7},
            {"SDR", 0x2Du, 4, 6, 0},
            {"SWL", 0x2Au, 4, 6, 3},
            {"SWR", 0x2Eu, 4, 6, 0},
            {"LDL", 0x1Au, 4, 20, 7},
            {"LDR", 0x1Bu, 4, 20, 0},
            {"SDL_alias_rs", 0x2Cu, 24, 24, 0}, // base == rt (t8 = 24)
            {"LDL_alias_rs", 0x1Au, 24, 24, 3}, // base == rt
        };
        constexpr u32 kBase = EE_TEST_PC;
        constexpr u32 kTarget = EE_TEST_PC + 0x100;

        for (bool fastmem : {false, true})
        {
            EmuConfig.Cpu.Recompiler.EnableFastmem = fastmem;
            g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
            for (const auto& dc : cases)
            {
                std::vector<u32> flat(0x200 / 4, 0);
                std::vector<u32> head;
                append_16_live_updates(head, 17);
                // JALR $ra, $t9 (t9 = 25 -> kTarget)
                head.push_back(MipsR(25, 0, 31, 0, 0x09));
                // Delay slot: unaligned op needing MODE_CALLEESAVED temps while 16 GPRs are live!
                head.push_back(MipsI(dc.op, dc.base_reg, dc.rt_reg, static_cast<u32>(static_cast<u16>(dc.off))));
                for (size_t i = 0; i < head.size(); ++i) flat[i] = head[i];

                std::vector<u32> tail;
                append_16_checksum(tail, 2);
                tail.push_back(MipsI(0x37, 5, 3, 16)); // LD v1, 16(a1)
                const size_t tidx = (kTarget - kBase) / 4;
                for (size_t i = 0; i < tail.size(); ++i) flat[tidx + i] = tail[i];

                u64 gpr[32]{};
                std::memcpy(gpr, init_gpr, sizeof(gpr));
                gpr[24] = EE_TEST_SCRATCH + 24 + 5; // aligned+5 unaligned inside scratch
                gpr[25] = kTarget;
                gpr[4] = EE_TEST_SCRATCH + 16 + 3;  // unaligned inside scratch

                char label[128];
                std::snprintf(label, sizeof(label), "ee-wave2-regalloc JALR+%s fastmem=%d", dc.name, fastmem ? 1 : 0);
                const EESnapshot ref = RunEEProgram(false, flat, true, gpr);
                const EESnapshot jit = RunEEProgram(true, flat, true, gpr);
                compare_gpr_and_scratch(ref, jit, label);
            }
        }
    }

    // --- Test 4: Heavy COP2 macro mode interleaved with 16 live GPRs ---
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        u32 vf_init[128]{};
        vf_init[0 * 4 + 3] = 0x3F800000u; // VF0.w = 1.0f
        for (u32 v = 1; v < 8; ++v)
            for (u32 c = 0; c < 4; ++c)
                vf_init[v * 4 + c] = 0x3F800000u + ((v * 4 + c) * 0x010000u);

        auto mips_qmtc2 = [](u32 rt, u32 fs) { return (0x12u << 26) | (0x05u << 21) | (rt << 16) | (fs << 11); };
        auto mips_qmfc2 = [](u32 rt, u32 fs) { return (0x12u << 26) | (0x01u << 21) | (rt << 16) | (fs << 11); };
        auto mips_ctc2  = [](u32 rt, u32 id) { return (0x12u << 26) | (0x06u << 21) | (rt << 16) | (id << 11); };
        auto mips_cfc2  = [](u32 rt, u32 id) { return (0x12u << 26) | (0x02u << 21) | (rt << 16) | (id << 11); };
        auto mips_vadd  = [](u32 fd, u32 fs, u32 ft) { return (0x12u << 26) | (1u << 25) | (0xFu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x28u; };
        auto mips_vmul  = [](u32 fd, u32 fs, u32 ft) { return (0x12u << 26) | (1u << 25) | (0xFu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x2Au; };

        std::vector<u32> prog;
        append_16_live_updates(prog, 41);
        prog.push_back(mips_ctc2(8, 1));        // CTC2 t0, vi01
        prog.push_back(mips_vadd(3, 1, 2));     // VADD.xyzw vf3, vf1, vf2
        prog.push_back(mips_vmul(4, 3, 2));     // VMUL.xyzw vf4, vf3, vf2
        prog.push_back(mips_qmfc2(24, 4));      // QMFC2 t8, vf4
        prog.push_back(mips_qmtc2(24, 5));      // QMTC2 t8, vf5
        prog.push_back(mips_vadd(6, 5, 1));     // VADD.xyzw vf6, vf5, vf1
        prog.push_back(mips_cfc2(25, 1));       // CFC2 t9, vi01
        append_16_live_updates(prog, 73);
        append_16_checksum(prog, 2);

        const EESnapshot ref = RunEEProgram(false, prog, false, init_gpr, nullptr, nullptr, nullptr, nullptr, vf_init);
        const EESnapshot jit = RunEEProgram(true, prog, false, init_gpr, nullptr, nullptr, nullptr, nullptr, vf_init);
        bool vf_ok = std::memcmp(jit.vu0_vf, ref.vu0_vf, sizeof(ref.vu0_vf)) == 0 &&
                     jit.vu0_vi[1] == ref.vu0_vi[1];
        Check(vf_ok, "ee-wave2-regalloc COP2 macro VF/VI parity with 16 live GPRs");
        compare_gpr_and_scratch(ref, jit, "ee-wave2-regalloc COP2 macro 16-live GPR parity");
    }

    // --- Test 5: IOP isolation (X86TYPE_PSX must NOT touch callee-saved X20-X23) ---
    {
        psxCpu = &psxRec;
        psxRec.Reserve();
        psxRec.Reset();
        std::vector<u32> iop_prog;
        for (u32 r = 8; r < 24; ++r)
            iop_prog.push_back(MipsI(0x09, 0, r, 0x100u + r * 17u));
        for (u32 r = 8; r < 24; ++r)
            iop_prog.push_back(MipsR(r, ((r + 5) & 7) + 8, r, 0, 0x26)); // XOR
        for (u32 r = 8; r < 24; ++r)
            iop_prog.push_back(MipsI(0x2B, 2, r, (r - 8) * 4)); // SW r, off(v0) — setup below uses scratch
        // Replace stores with checksum in v1 to avoid touching arbitrary v0.
        iop_prog.resize(32);
        iop_prog.push_back(MipsR(0, 0, 3, 0, 0x21));
        for (u32 r = 8; r < 24; ++r)
            iop_prog.push_back(MipsR(3, r, 3, 0, 0x21));
        const IOPSnapshot ref = RunIOPProgram(false, iop_prog);
        const IOPSnapshot jit = RunIOPProgram(true, iop_prog);
        bool ok = true;
        for (u32 r = 0; r < 32; ++r)
            if (jit.gpr[r] != ref.gpr[r]) ok = false;
        Check(ok, "ee-wave2-regalloc IOP 16-live-GPR isolation parity");
        // Restore parked IOP interpreter for any subsequent suite.
        psxCpu = &psxInt;
        psxInt.Reset();
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
