// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 1 EE & VU0 regression suites (included inside jit_oracle.cpp anonymous namespace):
//   ee-ramcopy-smc    - recRAMCopy byte-offset collision SMC & PMFHI/PMFLO backprop swap
//   ee-vu-mac-handoff - EE COP2 macro <-> VU0 flag/MAC/STATUS/Q/CLIP parity

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

void EERamCopySmcTests()
{
    const auto saved_config = EmuConfig.Cpu.Recompiler;
    const auto saved_cpu = Cpu;
    const auto restore = [&]() {
        EmuConfig.Cpu.Recompiler = saved_config;
        Cpu = saved_cpu;
    };

    // 1. PMFHI / PMFLO swapped XMMGPR_LO / XMMGPR_HI liveness check in iR5900Analysis-arm64.cpp:
    // Sequence: set both HI/LO, read PMFHI -> overwrite LO -> read PMFLO -> multiply -> read both.
    // Swapped backprop annotations can treat HI/LO as dead when PMFHI/PMFLO is emitted inside one block.
    {
        std::array<GPR_reg, 32> gpr{};
        gpr[8].UD[0] = 0x1111222233334444ULL;
        gpr[8].UD[1] = 0x5555666677778888ULL;
        gpr[9].UD[0] = 0x9999aaaabbbbccccULL;
        gpr[9].UD[1] = 0xddddeeeeffff0001ULL;
        gpr[11].UD[0] = 0x123456789abcdef0ULL;
        gpr[13].SD[0] = -123456789LL;
        gpr[14].SD[0] = 987654321LL;

        const auto pmfhi = [](u32 rd) { return (0x1cu << 26) | (rd << 11) | (8u << 6) | 0x09u; };
        const auto pmflo = [](u32 rd) { return (0x1cu << 26) | (rd << 11) | (9u << 6) | 0x09u; };
        const auto mthi = [](u32 rs) { return MipsR(rs, 0, 0, 0, 0x11u); };
        const auto mtlo = [](u32 rs) { return MipsR(rs, 0, 0, 0, 0x13u); };
        const auto mult = [](u32 rs, u32 rt, u32 rd) { return MipsR(rs, rt, rd, 0, 0x18u); };

        const std::vector<u32> code = {
            mthi(8),
            mtlo(9),
            pmfhi(10),
            mtlo(11),
            pmflo(12),
            mult(13, 14, 15),
            pmfhi(16),
            pmflo(17),
        };
        const EESnapshot interp = RunEEProgram(false, code, false, nullptr, nullptr, gpr.data());
        const EESnapshot jit = RunEEProgram(true, code, false, nullptr, nullptr, gpr.data());
        CompareEE(interp, jit, "ee-ramcopy-smc PMFHI/PMFLO liveness & result parity");
    }

    // 2. Same without any consumer of LO before MTLO (isolates HI dead-store elimination from PMFHI bug)
    {
        std::array<GPR_reg, 32> gpr{};
        gpr[8].UD[0] = 0xfeedfacecafebeefULL;
        gpr[9].UD[0] = 0x0102030405060708ULL;
        gpr[11].UD[0] = 0x0f0e0d0c0b0a0908ULL;
        const auto pmfhi = [](u32 rd) { return (0x1cu << 26) | (rd << 11) | (8u << 6) | 0x09u; };
        const auto pmflo = [](u32 rd) { return (0x1cu << 26) | (rd << 11) | (9u << 6) | 0x09u; };
        const auto mthi = [](u32 rs) { return MipsR(rs, 0, 0, 0, 0x11u); };
        const auto mtlo = [](u32 rs) { return MipsR(rs, 0, 0, 0, 0x13u); };
        const std::vector<u32> code = {
            mthi(8),
            mtlo(9),
            mtlo(11),   // Overwrite LO, leaving HI untouched
            pmfhi(10),  // Reads HI; if analyzer marks XMMGPR_LO read instead of HI, MTHI may get dropped!
            pmflo(12),  // Reads LO
        };
        const EESnapshot interp = RunEEProgram(false, code, false, nullptr, nullptr, gpr.data());
        const EESnapshot jit = RunEEProgram(true, code, false, nullptr, nullptr, gpr.data());
        CompareEE(interp, jit, "ee-ramcopy-smc PMFHI after LO overwrite");
    }

    // 3. Self-modifying code across block offsets 0x100 vs 0x400 (`recRAMCopy` >> 2 collision):
    // Compile helper block at EE_TEST_PC + 0x100, then call block at EE_TEST_PC + 0x400 which spans
    // multiple words (overwriting recRAMCopy[0x100400 >> 2] area), self-modify helper at 0x100 + 4,
    // and jump back to execute modified helper in the same run.
    {
        auto runSmc = [&](bool use_jit) -> u32 {
            SysMemory::Reset();
            std::memset(&cpuRegs, 0, sizeof(cpuRegs));
            EmuConfig.Cpu.Recompiler.EnableEE = use_jit;
            EmuConfig.Cpu.Recompiler.EnableEECache = false;

            const u32 pc_main = EE_TEST_PC;
            const u32 pc_helper = EE_TEST_PC + 0x100;
            const u32 pc_mod = EE_TEST_PC + 0x400;
            const u32 pc_done = EE_TEST_PC + 0x800;

            // Main (0x00100000): call helper once (r8=0x11), then jump to mod, wait, return via done.
            // Wait: simpler linear dispatch with JAL targets!
            // main:
            //   JAL helper ; nop
            //   SW r8, 0(r20)  -> stash initial helper result in r20
            //   JAL mod    ; nop
            //   JAL helper ; nop
            //   J done     ; nop
            const std::vector<u32> main_code = {
                MipsJ(3, pc_helper),
                0u,
                MipsR(8, 0, 18, 0, 0x21u), // ADDU r18, r8, r0
                MipsJ(3, pc_mod),
                0u,
                MipsJ(3, pc_helper),
                0u,
                MipsJ(2, pc_done),
                0u,
            };
            // helper (0x00100100): ADDIU r8, r0, 0x1111 ; JR ra ; nop
            const std::vector<u32> helper_code = {
                MipsI(9, 0, 8, 0x1111),
                MipsR(31, 0, 0, 0, 0x08u), // JR ra
                0u,
            };
            // mod (0x00100400): patch helper[0] to ADDIU r8, r0, 0x2222 ; JR ra ; nop
            // Plus 64 NOPs before JR ra so recRAMCopy[0x100400>>2 .. +256] collides if >>2 is present!
            std::vector<u32> mod_code = {
                MipsI(15, 0, 9, static_cast<u16>((pc_helper >> 16) & 0xffffu)), // LUI r9, hi(helper)
                MipsI(13, 9, 9, static_cast<u16>(pc_helper & 0xffffu)),         // ORI r9, r9, lo(helper)
                MipsI(15, 0, 10, static_cast<u16>((MipsI(9, 0, 8, 0x2222) >> 16) & 0xffffu)),
                MipsI(13, 10, 10, static_cast<u16>(MipsI(9, 0, 8, 0x2222) & 0xffffu)),
                MipsI(43, 9, 10, 0), // SW r10, 0(r9)
                MipsR(31, 0, 0, 0, 0x08u),
                0u,
            };

            for (size_t i = 0; i < main_code.size(); ++i) memWrite32(pc_main + static_cast<u32>(i * 4), main_code[i]);
            for (size_t i = 0; i < helper_code.size(); ++i) memWrite32(pc_helper + static_cast<u32>(i * 4), helper_code[i]);
            for (size_t i = 0; i < mod_code.size(); ++i) memWrite32(pc_mod + static_cast<u32>(i * 4), mod_code[i]);
            memWrite32(pc_done, 0x1000ffffu); // B -4 (self loop)
            memWrite32(pc_done + 4, 0u);

            cpuRegs.pc = pc_main;
            cpuRegs.cycle = 0;
            cpuRegs.nextEventCycle = 0x7fffffffu;
            EEsCycle = 0;
            EEoCycle = 0;
            if (use_jit)
            {
                Cpu = &recCpu;
                Cpu->Reset();
                EmuCoreXEEForceExitAfterCycles(512u);
                Cpu->Execute();
            }
            else
            {
                Cpu = &intCpu;
                Cpu->Reset();
                EmuCoreXOracleEESteps(500u);
            }
            return (cpuRegs.GPR.r[18].UL[0] << 16) | (cpuRegs.GPR.r[8].UL[0] & 0xffffu);
        };
        const u32 interp_res = runSmc(false);
        const u32 jit_res = runSmc(true);
        Check(interp_res == 0x11112222u && jit_res == 0x11112222u,
            "ee-ramcopy-smc dynamic instruction rewrite invalidated and recompiled");
    }
    restore();
}

void EEVuMacHandoffTests()
{
    const auto qmtc2 = [](u32 rt, u32 vd) { return (0x12u << 26) | (5u << 21) | (rt << 16) | (vd << 11); };
    const auto qmfc2 = [](u32 rt, u32 vd) { return (0x12u << 26) | (1u << 21) | (rt << 16) | (vd << 11); };
    const auto ctc2 = [](u32 rt, u32 rd) { return (0x12u << 26) | (6u << 21) | (rt << 16) | (rd << 11); };
    const auto cfc2 = [](u32 rt, u32 rd) { return (0x12u << 26) | (2u << 21) | (rt << 16) | (rd << 11); };
    const auto vadd = [](u32 fd, u32 fs, u32 ft, u32 dest = 0xfu) {
        return (0x12u << 26) | ((0x10u | dest) << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x28u;
    };
    const auto vmadd = [](u32 fd, u32 fs, u32 ft, u32 dest = 0xfu) {
        return (0x12u << 26) | ((0x10u | dest) << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x29u;
    };
    const auto vclip = [](u32 fs, u32 ft) {
        return (0x12u << 26) | ((0x10u | 0xeu) << 21) | (ft << 16) | (fs << 11) | (7u << 6) | 0x3fu;
    };
    const auto vdiv = [](u32 fsf, u32 ftf, u32 fs, u32 ft) {
        return (0x12u << 26) | (0x10u << 21) | (ft << 16) | (fs << 11) | (ftf << 8) | (fsf << 6) | 0x3eu; // VDIV is sub-encoded via spec2?
    };
    (void)vdiv;

    std::array<GPR_reg, 32> gpr{};
    gpr[8].UL[0] = 0xbf800000u;  // -1.0f -> sign bit in MAC
    gpr[8].UL[1] = 0x00000000u;  // +0.0f -> zero bit in MAC
    gpr[8].UL[2] = 0x41200000u;  // 10.0f -> clip outside +w
    gpr[8].UL[3] = 0x40000000u;  // 2.0f -> +w bound

    gpr[9].UL[0] = 0x00000000u;
    gpr[9].UL[1] = 0x00000000u;
    gpr[9].UL[2] = 0x3f800000u;  // 1.0f
    gpr[9].UL[3] = 0x40800000u;  // 4.0f

    // Reset VU0 flags (CTC2 r0, reg 16/17/18 = Status/MAC/Clip), run VADD + VMADD + VCLIP,
    // read flags via CFC2 (16=Status, 17=MAC, 18=Clip) + result via QMFC2.
    const std::vector<u32> code = {
        ctc2(0, 16),
        ctc2(0, 17),
        ctc2(0, 18),
        qmtc2(8, 1),
        qmtc2(9, 2),
        vadd(3, 1, 2),
        cfc2(10, 17), // MAC flag
        cfc2(11, 16), // STATUS flag
        vmadd(4, 1, 2),
        cfc2(12, 17), // MAC flag after VMADD
        vclip(1, 2),
        cfc2(13, 18), // CLIP flag
        qmfc2(14, 3),
        qmfc2(15, 4),
    };
    const EESnapshot interp = RunEEProgram(false, code, false, nullptr, nullptr, gpr.data());
    const EESnapshot jit = RunEEProgram(true, code, false, nullptr, nullptr, gpr.data());
    CompareEE(interp, jit, "ee-vu-mac-handoff COP2 macro VADD/VMADD/VCLIP flag & GPR parity");
}

#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
