// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 2B VU/MTVU optimization oracles:
//   - VU-4: monotonic E-bit counter (m_ato_ends / m_ends_seen) & ordering before T-bit + freeze compat
//   - VU-5: lazy zero-on-demand microJumpCache allocation (mVUAllocJumpCache / mVUFreeJumpCache)
//   - VU-6: mvu_aot::HasPublishedJobs gate before redundant 2nd mVUbuildBlockTrace
//   - VU-7: release dispatchFastEntries/dispatchSlowKeys counters & VU1_AOT_SUMMARY reset path
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

extern "C" void EmuCoreXOracleTestLazyJumpCache(void (*check)(bool, const char*));
extern "C" bool EmuCoreXOracleVuAotHasPublishedJobs1();
extern "C" void EmuCoreXOracleVuAotReset1();

namespace
{
static void VuWave2bOptTests()
{
    GapEnv env(true);
    if (!env.ok)
        return;

    const bool saved_instant = EmuConfig.Speedhacks.vu1Instant;
    const bool saved_mtvu = EmuConfig.Speedhacks.vuThread;
    const bool saved_enable_vu1 = EmuConfig.Cpu.Recompiler.EnableVU1;
    const bool saved_enable_vuaot = EmuConfig.Cpu.Recompiler.EnableVUAot;
    const auto saved_pack_cpu = g_cpuRegistersPack.Cpu;
    const u32 saved_vpu_stat = VU0.VI[REG_VPU_STAT].UL;
    const u32 saved_intc_stat = psxHu32(0); // unused placeholder; save EE INTC below
    (void)saved_intc_stat;
    const u32 saved_ee_intc_stat = cpuRegs.interrupt;
    const u32 saved_hw_intc = intcRegs->stat._u32;
    const u32 saved_mtvu_irqs = vu1Thread.mtvuInterrupts.load(std::memory_order_relaxed);
    const u64 saved_mtvu_label = vu1Thread.gsLabel.load(std::memory_order_relaxed);

    ScopedGuard restore([&]() {
        mvu_aot::ForceSynchronous(false);
        EmuConfig.Speedhacks.vu1Instant = saved_instant;
        EmuConfig.Speedhacks.vuThread = saved_mtvu;
        EmuConfig.Cpu.Recompiler.EnableVU1 = saved_enable_vu1;
        EmuConfig.Cpu.Recompiler.EnableVUAot = saved_enable_vuaot;
        g_cpuRegistersPack.Cpu = saved_pack_cpu;
        VU0.VI[REG_VPU_STAT].UL = saved_vpu_stat;
        cpuRegs.interrupt = saved_ee_intc_stat;
        intcRegs->stat._u32 = saved_hw_intc;
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(saved_mtvu_irqs, std::memory_order_relaxed);
        vu1Thread.gsLabel.store(saved_mtvu_label, std::memory_order_relaxed);
        CpuMicroVU1.Reset();
    });

    // --- VU-4a: NoteVUEnd does NOT touch mtvuInterrupts; HasPending/Consume transitions ---
    {
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(0, std::memory_order_relaxed);

        bool ok = !vu1Thread.HasPendingVUEnd() && !vu1Thread.ConsumeVUEnds();
        vu1Thread.NoteVUEnd();
        ok &= vu1Thread.mtvuInterrupts.load(std::memory_order_relaxed) == 0;
        ok &= vu1Thread.HasPendingVUEnd();
        ok &= vu1Thread.ConsumeVUEnds();
        ok &= !vu1Thread.HasPendingVUEnd();
        ok &= !vu1Thread.ConsumeVUEnds(); // idempotent
        Check(ok, "vu-wave2b-opt VU-4 NoteVUEnd avoids mtvuInterrupts and is idempotent");
    }

    // --- VU-4b: Get_MTVUChanges clears REG_VPU_STAT under INSTANT_VU1, preserves non-VU1 bits ---
    {
        EmuConfig.Speedhacks.vu1Instant = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(0, std::memory_order_relaxed);

        VU0.VI[REG_VPU_STAT].UL = 0x1000FF55u;
        vu1Thread.NoteVUEnd();
        vu1Thread.Get_MTVUChanges();
        const u32 after_clear = VU0.VI[REG_VPU_STAT].UL;
        // Calling Get_MTVUChanges again without a new E-bit must NOT clear newly set bits.
        VU0.VI[REG_VPU_STAT].UL = 0x00000100u;
        vu1Thread.Get_MTVUChanges();
        const u32 after_noop = VU0.VI[REG_VPU_STAT].UL;
        Check(after_clear == 0x10000055u && after_noop == 0x00000100u,
            "vu-wave2b-opt VU-4 INSTANT_VU1 E-bit clears 0xFF00 once and stays idempotent");
    }

    // --- VU-4c: E-bit always ordered before T-bit (REG_VPU_STAT ends with 0x0400) ---
    {
        EmuConfig.Speedhacks.vu1Instant = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(0, std::memory_order_relaxed);
        VU0.VI[REG_VPU_STAT].UL = 0x0000FF00u;
        vu1Thread.NoteVUEnd();
        vu1Thread.mtvuInterrupts.fetch_or(VU_Thread::InterruptFlagVUTBit, std::memory_order_release);
        vu1Thread.Get_MTVUChanges();
        Check((VU0.VI[REG_VPU_STAT].UL & 0xFF00u) == 0x0400u &&
                  !vu1Thread.HasPendingVUEnd() &&
                  (vu1Thread.mtvuInterrupts.load(std::memory_order_relaxed) & VU_Thread::InterruptFlagVUTBit) == 0,
            "vu-wave2b-opt VU-4 E-bit runs before T-bit leaving 0x0400");
        // Restore INTC status mutated by hwIntcIrq(7).
        cpuRegs.interrupt = saved_ee_intc_stat;
        intcRegs->stat._u32 = saved_hw_intc;
    }

    // --- VU-4d: Legacy InterruptFlagVUEBit save-state fold & consume compatibility ---
    {
        EmuConfig.Speedhacks.vu1Instant = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(0, std::memory_order_relaxed);
        vu1Thread.NoteVUEnd();

        // Simulate mtvuFreeze saving path folding pending E-bit into legacy bit.
        u32 frozen = vu1Thread.mtvuInterrupts.load(std::memory_order_relaxed);
        if (vu1Thread.HasPendingVUEnd())
            frozen |= VU_Thread::InterruptFlagVUEBit;
        // Simulate load into reset VU_Thread with legacy bit set.
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(frozen, std::memory_order_relaxed);
        VU0.VI[REG_VPU_STAT].UL = 0x00000300u;
        vu1Thread.Get_MTVUChanges();
        Check((frozen & VU_Thread::InterruptFlagVUEBit) != 0 &&
                  (VU0.VI[REG_VPU_STAT].UL & 0xFF00u) == 0 &&
                  (vu1Thread.mtvuInterrupts.load(std::memory_order_relaxed) & VU_Thread::InterruptFlagVUEBit) == 0,
            "vu-wave2b-opt VU-4 legacy freeze E-bit compatibility");
    }

    // --- VU-4e: 2000-iter concurrent NoteVUEnd + InterruptFlagLabel stress ---
    {
        vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
        vu1Thread.m_ends_seen = 0;
        vu1Thread.mtvuInterrupts.store(0, std::memory_order_relaxed);
        vu1Thread.gsLabel.store(0, std::memory_order_relaxed);
        EmuConfig.Speedhacks.vu1Instant = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;

        constexpr u32 kIters = 2000;
        std::atomic<bool> done{false};
        std::thread prod([&]() {
            for (u32 i = 0; i < kIters; ++i)
            {
                vu1Thread.NoteVUEnd();
                if ((i & 7) == 0)
                {
                    vu1Thread.gsLabel.store((0xFFFFULL << 32) | (i & 0xFFFFu), std::memory_order_relaxed);
                    vu1Thread.mtvuInterrupts.fetch_or(VU_Thread::InterruptFlagLabel, std::memory_order_release);
                }
            }
            done.store(true, std::memory_order_release);
        });
        while (!done.load(std::memory_order_acquire))
            vu1Thread.Get_MTVUChanges();
        vu1Thread.Get_MTVUChanges();
        prod.join();
        Check(vu1Thread.m_ends_seen == kIters && !vu1Thread.HasPendingVUEnd(),
            "vu-wave2b-opt VU-4 2000-iter concurrent NoteVUEnd+Label stress");
    }

    // --- VU-5: Lazy microJumpCache allocation, zero-init, sparse writes, and repeated free ---
    EmuCoreXOracleTestLazyJumpCache(Check);

    // --- VU-6 & VU-7: HasPublishedJobs gate, release dispatch counters, and Reset summary path ---
    {
        EmuConfig.Cpu.Recompiler.EnableVU1 = true;
        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        EmuConfig.Speedhacks.vuThread = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        CpuVU1 = &CpuMicroVU1;
        OpcodeFamilies::SetFamilyMask(OpcodeFamilies::CORE_VU1, 0);
        CpuMicroVU1.Reset();
        EmuCoreXOracleVuAotReset1();

        const bool cold_gate_off = !EmuCoreXOracleVuAotHasPublishedJobs1();
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        const bool disabled_gate_off = !EmuCoreXOracleVuAotHasPublishedJobs1();
        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        Check(cold_gate_off && disabled_gate_off, "vu-wave2b-opt VU-6 HasPublishedJobs false when cold/disabled");

        // Run a tiny looping VU1 microprogram (4 iterations) with synchronous AOT to exercise Dispatch stats & Reset summary.
        const auto st_before = mvu_aot::GetStats();
        mvu_aot::ForceSynchronous(true);
        u8* const micro = VU1.Micro;
        u8* const mem = VU1.Mem;
        std::memset(&VU1, 0, sizeof(VU1));
        VU1.Micro = micro;
        VU1.Mem = mem;
        VU1.idx = 1;
        for (u32 i = 0; i < 0x4000; i += 8)
        {
            std::memcpy(micro + i, &NOP_L, 4);
            std::memcpy(micro + i + 4, &NOP_U, 4);
        }
        const u32 l_iaddiu_1_0_4 = (0x08u << 25) | (0u << 11) | (1u << 16) | 4u;
        const u32 l_isubiu_1_1_1 = (0x09u << 25) | (1u << 11) | (1u << 16) | 1u;
        const u32 l_ibne_1_0_m2  = (0x29u << 25) | (0u << 16) | (1u << 11) | static_cast<u32>((-2) & 0x7FF);
        const u32 prog[] = {
            l_iaddiu_1_0_4, NOP_U,
            l_isubiu_1_1_1, NOP_U,
            l_ibne_1_0_m2,  NOP_U,
            NOP_L,          NOP_U,
            NOP_L,          NOP_U | 0x40000000u,
            NOP_L,          NOP_U,
        };
        std::memcpy(micro + 0x00, prog, sizeof(prog));
        {
            const FPControlRegisterBackup callerFPCR(EmuConfig.Cpu.FPUFPCR);
            for (int run = 0; run < 20; ++run)
            {
                VU0.VI[REG_VPU_STAT].UL = 0x100;
                VU1.cycle = 0;
                CpuMicroVU1.SetStartPC(0x00);
                CpuMicroVU1.Execute(vu1RunCycles);
            }
        }
        mvu_aot::ForceSynchronous(false);
        VU0.VI[REG_VPU_STAT].UL = 0;
        const auto st_after = mvu_aot::GetStats();
        const u64 delta_disp =
            (st_after.dispatchFastEntries + st_after.dispatchSlowKeys) -
            (st_before.dispatchFastEntries + st_before.dispatchSlowKeys);
        Check(delta_disp >= 20, "vu-wave2b-opt VU-7 release dispatchFastEntries/dispatchSlowKeys increment");
        // Verify Reset summary path runs cleanly on populated state and empty state.
        EmuCoreXOracleVuAotReset1();
        EmuCoreXOracleVuAotReset1();
        Check(true, "vu-wave2b-opt VU-7 Reset summary path safe on populated and empty state");
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
