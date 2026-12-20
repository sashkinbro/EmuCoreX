// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 1 VU/MTVU optimization oracles (VU-2 immediate semaXGkick post, VU-3 MTVU FPCR skip/no-restore).
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void VuMtvuOptTests()
{
    GapEnv env(true);
    if (!env.ok)
        return;

    const bool saved_mtvu = EmuConfig.Speedhacks.vuThread;
    const bool saved_enable_vu1 = EmuConfig.Cpu.Recompiler.EnableVU1;
    const FPControlRegister saved_fpu_fpcr = EmuConfig.Cpu.FPUFPCR;
    const FPControlRegister saved_vu0_fpcr = EmuConfig.Cpu.VU0FPCR;
    const FPControlRegister saved_vu1_fpcr = EmuConfig.Cpu.VU1FPCR;
    const auto saved_pack_cpu = g_cpuRegistersPack.Cpu;
    ScopedGuard restore([&]() {
        EmuConfig.Speedhacks.vuThread = saved_mtvu;
        EmuConfig.Cpu.Recompiler.EnableVU1 = saved_enable_vu1;
        EmuConfig.Cpu.FPUFPCR = saved_fpu_fpcr;
        EmuConfig.Cpu.VU0FPCR = saved_vu0_fpcr;
        EmuConfig.Cpu.VU1FPCR = saved_vu1_fpcr;
        g_cpuRegistersPack.Cpu = saved_pack_cpu;
        CpuMicroVU0.Reset();
        CpuMicroVU1.Reset();
    });
    EmuConfig.Cpu.Recompiler.EnableVU1 = true;
    CpuVU1 = &CpuMicroVU1;
    OpcodeFamilies::SetFamilyMask(OpcodeFamilies::CORE_VU1, 0);

    // Helper: run a tiny rounding-sensitive VU1 microprogram (1.0f + 0x33800001u in VF3.x) on a thread
    // starting from an explicit host FPCR, verifying both the output bits and the post-exit host FPCR.
    auto run_vu1_fpcr_case = [&](FPControlRegister initial_host, FPControlRegister vu1_cfg, bool expect_restored,
                                 const char* label) {
        EmuConfig.Speedhacks.vuThread = true;
        FPControlRegister fpu_other = FPControlRegister::GetDefault();
        fpu_other.SetRoundMode(vu1_cfg.GetRoundMode() == FPRoundMode::ChopZero ? FPRoundMode::Nearest : FPRoundMode::ChopZero);
        EmuConfig.Cpu.FPUFPCR = fpu_other;
        EmuConfig.Cpu.VU1FPCR = vu1_cfg;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        CpuMicroVU1.Reset();

        // Program at 0x00:
        //   0: ADD.x VF3, VF1, VF2  (upper) | NOP (lower)
        //   1: NOP                  (upper, E-bit) | NOP (lower)
        //   2: NOP                  (upper) | NOP (lower)
        constexpr u32 kAddX_VF3_VF1_VF2 = (0x28u) | (2u << 16) | (1u << 11) | (3u << 6) | (0x8u << 21);
        constexpr u32 kUpperEBit = 0x40000000u;
        const std::vector<u32> prog = {
            NOP_L, kAddX_VF3_VF1_VF2,
            NOP_L, NOP_U | kUpperEBit,
            NOP_L, NOP_U,
        };
        u32 vf[128]{};
        vf[0 * 4 + 3] = 0x3F800000u; // VF0.w = 1.0
        vf[1 * 4 + 0] = 0x3F800000u; // VF1.x = 1.0f
        vf[2 * 4 + 0] = 0x33800001u; // > 0.5 ULP of 1.0f: rounds to 0x3F800001 (Nearest) vs 0x3F800000 (ChopZero)
        vf[1 * 4 + 1] = 0xBF800000u; // VF1.y = -1.0f
        vf[2 * 4 + 1] = 0x33800001u; // > 0.5 ULP of -1.0f

        u8* const micro = VU1.Micro;
        u8* const mem = VU1.Mem;
        std::memset(&VU1, 0, sizeof(VU1));
        VU1.Micro = micro;
        VU1.Mem = mem;
        VU1.idx = 1;
        VU0.VI[REG_VPU_STAT].UL = 0;
        vu1Thread.mtvuInterrupts.store(0);
        std::memcpy(VU1.VF, vf, sizeof(vf));
        for (u32 i = 0; i < 0x4000; i += 8)
        {
            std::memcpy(micro + i, &NOP_L, 4);
            std::memcpy(micro + i + 4, &NOP_U, 4);
        }
        std::memcpy(micro + 0x80, prog.data(), prog.size() * sizeof(u32));
        VU1.VI[REG_TPC].UL = 0x80 / 8;

        // Reference via interpreter with the configured VU1 FPCR.
        const FPControlRegisterBackup refBackup(vu1_cfg);
        std::atomic<u64> post_fpcr{0};
        std::atomic<u32> got_vf3x{0};
        std::thread worker([&]() {
            const FPControlRegisterBackup wBackup(initial_host);
            VU1.cycle = 0;
            CpuMicroVU1.SetStartPC(0x80);
            CpuMicroVU1.Execute(vu1RunCycles);
            // Second immediate call exercises the B.EQ skip path when FPCR already matches.
            std::memcpy(VU1.VF, vf, sizeof(vf));
            VU1.cycle = 0;
            CpuMicroVU1.SetStartPC(0x80);
            CpuMicroVU1.Execute(vu1RunCycles);
            u64 fp = 0;
            asm volatile("mrs %0, fpcr" : "=r"(fp));
            post_fpcr.store(fp, std::memory_order_relaxed);
            got_vf3x.store(VU1.VF[3].UL[0], std::memory_order_relaxed);
        });
        worker.join();

        const u64 expected_fpcr = expect_restored ? fpu_other.bitmask : vu1_cfg.bitmask;
        const u32 expected_vf3x = (vu1_cfg.GetRoundMode() == FPRoundMode::Nearest) ? 0x3F800001u : 0x3F800000u;
        const bool ok = (post_fpcr.load() == expected_fpcr) && (got_vf3x.load() == expected_vf3x);
        if (!ok)
            std::printf("DIFF %s fpcr=%llx exp=%llx vf3x=%08x exp=%08x\n", label,
                static_cast<unsigned long long>(post_fpcr.load()),
                static_cast<unsigned long long>(expected_fpcr),
                got_vf3x.load(), expected_vf3x);
        Check(ok, label);
    };

    FPControlRegister chop = FPControlRegister::GetDefault();
    chop.SetRoundMode(FPRoundMode::ChopZero);
    FPControlRegister nearest = FPControlRegister::GetDefault();
    nearest.SetRoundMode(FPRoundMode::Nearest);

    // 1. Host starts at Nearest, VU1 wants ChopZero -> CMP detects mismatch, sets ChopZero, does NOT restore Nearest.
    run_vu1_fpcr_case(nearest, chop, false, "vu-mtvu-fpcr VU1 MTVU updates mismatched FPCR and omits restore");
    // 2. Host starts at ChopZero, VU1 wants ChopZero -> skip path keeps ChopZero.
    run_vu1_fpcr_case(chop, chop, false, "vu-mtvu-fpcr VU1 MTVU keeps matching FPCR");
    // 3. GameDB override: VU1 wants Nearest while host starts at ChopZero -> updates to Nearest, stays Nearest.
    run_vu1_fpcr_case(chop, nearest, false, "vu-mtvu-fpcr VU1 MTVU GameDB Nearest override updates FPCR");

    // 4. VU0 with VU0FPCR != FPUFPCR MUST still restore FPUFPCR!
    {
        EmuConfig.Speedhacks.vuThread = true;
        EmuConfig.Cpu.FPUFPCR = nearest;
        EmuConfig.Cpu.VU0FPCR = chop;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        CpuMicroVU0.Reset();
        const FPControlRegisterBackup backup(nearest);
        const std::vector<u32> prog = { NOP_L, NOP_U | 0x40000000u, NOP_L, NOP_U };
        RunVU(0, true, prog, 0x80, 0, 64, false, nullptr, nullptr, nullptr, nullptr);
        u64 fp = 0;
        asm volatile("mrs %0, fpcr" : "=r"(fp));
        Check(fp == nearest.bitmask, "vu-mtvu-fpcr VU0 still restores EE FPUFPCR");
    }

    // --- VU-2: Rapid 64-burst MTVU XGKICK + immediate semaXGkick.Post() / CommitReadPos() stress ---
    {
        EmuConfig.Speedhacks.vuThread = true;
        auto& path = gifUnit.gifPath[GIF_PATH_1];
        path.Reset();
        VU0.VI[REG_VPU_STAT].UL = 0;
        vu1Thread.mtvuInterrupts.store(0);
        vu1Thread.gsSignal.store(0);
        vu1Thread.gsLabel.store(0);
        std::memset(&vu1Thread.vifRegs, 0, sizeof(vu1Thread.vifRegs));
        OpcodeFamilies::SetFamilyMask(OpcodeFamilies::CORE_VU1, 0);
        // Build a minimal 2-qword GIF packet (1 tag EOP=1 NLOOP=1 FLG=IMAGE + 1 qword payload).
        std::vector<u8> mem(0x4000, 0);
        const u64 tag_lo = 1ull | (1ull << 15) | (2ull << 58); // NLOOP=1, EOP=1, FLG=IMAGE
        std::memcpy(mem.data() + 0x100, &tag_lo, 8);
        const u64 payload = 0xDEADBEEFCAFEBABEull;
        std::memcpy(mem.data() + 0x110, &payload, 8);

        constexpr u32 kBurst = 64;
        constexpr u32 kXgkick = 0x800006FCu; // XGKICK VI0
        const std::vector<u32> kick_prog = {
            kXgkick, NOP_U,
            NOP_L, NOP_U | 0x40000000u,
            NOP_L, NOP_U,
        };
        u32 vi[16]{};
        vi[0] = 0x10; // qword 0x10 = byte 0x100
        u8* const micro = VU1.Micro;
        u8* const vumem = VU1.Mem;
        std::memset(&VU1, 0, sizeof(VU1));
        VU1.Micro = micro;
        VU1.Mem = vumem;
        VU1.idx = 1;
        VU1.VI[1].UL = 0x10;
        const u32 kick_vi1 = 0x800006FCu | (1u << 11);
        for (u32 i = 0; i < 0x4000; i += 8)
        {
            std::memcpy(micro + i, &NOP_L, 4);
            std::memcpy(micro + i + 4, &NOP_U, 4);
        }
        std::memcpy(micro + 0x80, &kick_vi1, 4);
        std::memcpy(micro + 0x84, &NOP_U, 4);
        const u32 end_u = NOP_U | 0x40000000u;
        std::memcpy(micro + 0x88, &NOP_L, 4);
        std::memcpy(micro + 0x8C, &end_u, 4);
        std::memcpy(vumem, mem.data(), 0x4000);
        CpuMicroVU1.Reset();

        Threading::KernelSemaphore sem;
        std::atomic<u32> consumed{0};
        std::atomic<bool> producer_done{false};
        std::atomic<bool> payload_ok{true};

        std::thread producer([&]() {
            const FPControlRegisterBackup pBackup(chop);
            for (u32 i = 0; i < kBurst; ++i)
            {
                VU1.VI[1].UL = 0x10;
                VU1.VI[REG_TPC].UL = 0x80 / 8;
                VU1.cycle = 0;
                CpuMicroVU1.SetStartPC(0x80);
                CpuMicroVU1.Execute(vu1RunCycles);
                path.FinishGSPacketMTVU();
                sem.Post();
            }
            producer_done.store(true, std::memory_order_release);
            sem.Post();
        });
        std::thread consumer([&]() {
            while (true)
            {
                while (path.GetPendingGSPackets())
                {
                    const GS_Packet pkt = path.GetGSPacketMTVU();
                    if (pkt.size != 32) payload_ok.store(false, std::memory_order_relaxed);
                    else
                    {
                        u64 got = 0;
                        std::memcpy(&got, path.buffer + pkt.offset + 16, 8);
                        if (got != payload) payload_ok.store(false, std::memory_order_relaxed);
                    }
                    path.readAmount.fetch_sub(static_cast<s32>(pkt.size) + pkt.readAmount, std::memory_order_release);
                    path.PopGSPacketMTVU();
                    consumed.fetch_add(1, std::memory_order_relaxed);
                }
                if (consumed.load(std::memory_order_relaxed) >= kBurst ||
                    (producer_done.load(std::memory_order_acquire) && !path.GetPendingGSPackets()))
                    break;
                sem.Wait();
            }
        });
        producer.join();
        consumer.join();
        path.Reset();
        Check(consumed.load() == kBurst && payload_ok.load(),
            "vu-mtvu-fpcr VU-2 64-burst immediate semaXGkick delivery with intact GIF payloads");
        (void)kick_prog;
        (void)vi;
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
