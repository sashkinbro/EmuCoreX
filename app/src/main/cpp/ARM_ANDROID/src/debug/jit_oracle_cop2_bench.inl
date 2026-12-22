// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite cop2-bench: nanoseconds and host bytes per iteration of COP2 loops as games write them. Not part of the default list;
// run it on two builds to compare them. Included from jit_oracle.cpp's anonymous namespace after jit_oracle_cop2_pool.inl.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

// mode 0: vuFlagHack, the app's default. 1: exact flags, as the game database asks for God of War. 2: exact flags computed after
// every instruction, for comparison.
static void Cop2BenchTests(int mode)
{
    using cop2pool::macro;
    using cop2pool::transfer;
    GapEnv env(false);
    if (!env.ok)
        return;
    x86p::configure(1, 0);
    const bool saved_flag_hack = EmuConfig.Speedhacks.vuFlagHack;
    EmuConfig.Speedhacks.vuFlagHack = mode == 0;
    cop2native::EmuCoreXOracleSetCop2Break(mode == 2 ? 7 : 0);
    static const char* const suffix[] = {"", "/exact", "/eager"};
    g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    ScopedGuard restore([&]() { cop2native::EmuCoreXOracleSetCop2Break(0); EmuConfig.Speedhacks.vuFlagHack = saved_flag_hack; });

    const auto op = [](const char* name, u32 mask, u32 fd, u32 fs, u32 ft) {
        const x86p::UOp* found = nullptr;
        for (const x86p::UOp& o : x86p::upperOps())
            if (o.name == name)
                found = &o;
        Check(found != nullptr, name);
        return found ? macro(x86p::encodeUpper(*found, mask, fs, ft, fd)) : 0u;
    };
    const auto lqc2 = [](u32 vf, u32 slot) { return MipsI(0x36, 4, vf, slot * 16); };
    const auto sqc2 = [](u32 vf, u32 slot) { return MipsI(0x3e, 4, vf, slot * 16); };
    // out = matrix(m..m+3) * v
    const auto transform = [&](std::vector<u32>& p, u32 out, u32 m, u32 v) {
        p.push_back(op("MULAx", 0xf, 0, m, v));
        p.push_back(op("MADDAy", 0xf, 0, m + 1, v));
        p.push_back(op("MADDAz", 0xf, 0, m + 2, v));
        p.push_back(op("MADDw", 0xf, out, m + 3, v));
    };
    const auto divide = [](u32 fs, u32 fsf, u32 ft, u32 ftf) {
        return macro((ftf << 23) | (fsf << 21) | (ft << 16) | (fs << 11) | (0x0eu << 6) | 0x3cu);
    };
    const auto rsqrt = [](u32 fs, u32 fsf, u32 ft, u32 ftf) {
        return macro((ftf << 23) | (fsf << 21) | (ft << 16) | (fs << 11) | (0x0eu << 6) | 0x3eu);
    };

    std::vector<std::pair<const char*, std::vector<u32>>> kernels;
    {
        std::vector<u32> p{lqc2(8, 0)};
        transform(p, 9, 4, 8);
        p.push_back(sqc2(9, 4));
        kernels.emplace_back("transform", p);
    }
    {
        std::vector<u32> p{lqc2(8, 0)};
        transform(p, 9, 4, 8);
        p.push_back(divide(0, 3, 9, 3));
        p.push_back(op("MULq", 0xe, 9, 9, 0));
        p.push_back(op("FTOI4", 0xf, 0, 9, 10));
        p.push_back(sqc2(10, 4));
        kernels.emplace_back("perspective", p);
    }
    {
        std::vector<u32> p{lqc2(8, 0)};
        p.push_back(op("MUL", 0xe, 9, 8, 8));
        p.push_back(op("ADDy", 0x8, 9, 9, 9));
        p.push_back(op("ADDz", 0x8, 9, 9, 9));
        p.push_back(rsqrt(0, 3, 9, 0));
        p.push_back(op("MULq", 0xe, 10, 8, 0));
        p.push_back(sqc2(10, 4));
        kernels.emplace_back("normalize", p);
    }
    {
        std::vector<u32> p;
        for (u32 r = 0; r < 4; ++r)
            p.push_back(lqc2(8 + r, r));
        for (u32 r = 0; r < 4; ++r)
            transform(p, 12 + r, 4, 8 + r);
        for (u32 r = 0; r < 4; ++r)
            p.push_back(sqc2(12 + r, 4 + r));
        kernels.emplace_back("matrix", p);
    }
    {
        // Three points at once with their colours and normals held in registers: more live VFs than the old pool had.
        std::vector<u32> p;
        for (u32 r = 0; r < 3; ++r)
            p.push_back(lqc2(8 + r, r));
        for (u32 r = 0; r < 3; ++r)
            transform(p, 11 + r, 4, 8 + r);
        for (u32 r = 0; r < 3; ++r)
            transform(p, 14 + r, 20, 8 + r);
        for (u32 r = 0; r < 3; ++r)
        {
            p.push_back(op("MAXx", 0xf, 14 + r, 14 + r, 0));
            p.push_back(op("MULA", 0xf, 0, 24, 14 + r));
            p.push_back(op("MADD", 0xf, 17 + r, 25, 14 + r));
        }
        for (u32 r = 0; r < 3; ++r)
        {
            p.push_back(sqc2(11 + r, 4 + r));
            p.push_back(sqc2(17 + r, 8 + r));
        }
        kernels.emplace_back("lit-triangle", p);
    }
    {
        std::vector<u32> p{lqc2(8, 0)};
        transform(p, 9, 4, 8);
        p.push_back(op("CLIP", 0xe, 0, 9, 9));
        p.push_back(transfer(2, 10, 18)); // CFC2 clip flag
        p.push_back(MipsI(0x0c, 10, 10, 0x3f));
        p.push_back(MipsI(0x2b, 4, 10, 0x80)); // SW
        kernels.emplace_back("clip+store", p);
    }
    {
        std::vector<u32> p{transfer(5, 12, 8)}; // QMTC2
        transform(p, 9, 4, 8);
        p.push_back(transfer(1, 13, 9)); // QMFC2
        p.push_back(MipsI(0x2b, 4, 13, 0x84)); // SW
        p.push_back(transfer(5, 14, 10));
        p.push_back(op("SUB", 0xe, 10, 10, 9));
        p.push_back(sqc2(10, 4));
        kernels.emplace_back("gpr+store", p);
    }

    for (const auto& [kernel, body] : kernels)
    {
        const std::string full_name = std::string(kernel) + suffix[mode];
        const char* const name = full_name.c_str();
        // loop: body; addiu t1, 1; b loop; nop
        std::vector<u32> code = body;
        code.push_back(MipsI(0x09, 9, 9, 1));
        code.push_back(MipsI(0x04, 0, 0, static_cast<u16>(-static_cast<int>(code.size()) - 1)));
        code.push_back(0);
        double best = 1e30;
        u32 bytes = 0;
        for (u32 sample = 0; sample < 9; ++sample)
        {
            std::memset(&cpuRegs, 0, sizeof(cpuRegs));
            std::memset(&fpuRegs, 0, sizeof(fpuRegs));
            std::memset(&VU0.VI, 0, sizeof(VU0.VI));
            for (u32 i = 0; i < 128; ++i)
                VU0.VF[i / 4].UL[i % 4] = 0x3f000000u + i * 0x1357u;
            std::memset(&VU0.VF[0], 0, sizeof(VU0.VF[0]));
            VU0.VF[0].UL[3] = 0x3f800000u;
            for (u32 i = 0; i < code.size(); ++i)
                memWrite32(EE_TEST_PC + i * 4, code[i]);
            for (u32 i = 0; i < EE_SCRATCH_SIZE / 4; ++i)
                memWrite32(EE_TEST_SCRATCH + i * 4, 0x3f000000u + i * 0x2468u);
            cpuRegs.GPR.r[4].UD[0] = EE_TEST_SCRATCH;
            for (u32 g = 12; g < 15; ++g)
                for (u32 l = 0; l < 4; ++l)
                    cpuRegs.GPR.r[g].UL[l] = 0x3f000000u + g * 0x1111u + l * 0x222u;
            cpuRegs.pc = EE_TEST_PC;
            cpuRegs.nextEventCycle = 0x7fffffffu;
            EEsCycle = EEoCycle = 0;
            Cpu = &recCpu;
            Cpu->Reset();
            EmuCoreXEEForceExitAfterCycles(4000000u);
            const auto start = std::chrono::steady_clock::now();
            Cpu->Execute();
            const auto stop = std::chrono::steady_clock::now();
            const u32 iterations = cpuRegs.GPR.r[9].UL[0];
            if (iterations > 1000)
                best = std::min(best, std::chrono::duration<double, std::nano>(stop - start).count() / iterations);
            std::vector<JitBlockProfile> profiles;
            EE_JitGetBlockProfiles(profiles);
            bytes = 0;
            for (const JitBlockProfile& block : profiles)
                if (block.type == 0 && block.startpc == EE_TEST_PC)
                    bytes = block.host_size;
        }
        Check(best < 1e29, name);
        std::printf("BENCH cop2 %-13s %7.2f ns/iter  %5u bytes  %zu guest ops\n", name, best, bytes, body.size());
        const void* host = nullptr;
        u32 host_size = 0;
        if (EmuCoreXOracleGetEeCompiledBlock(EE_TEST_PC, &host, &host_size))
        {
            std::printf("CODE %s ", name);
            for (u32 i = 0; i + 4 <= host_size; i += 4)
                std::printf("%08x", *reinterpret_cast<const u32*>(static_cast<const u8*>(host) + i));
            std::printf("\n");
        }
    }
}
#endif
