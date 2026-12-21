// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Runs one EE block through every RAM mirror that recLUT accepts as a PC.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
static void EeCodeMirrorTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    u32 physical = 0x00200000u;
    for (const u32 mirror : {0x00000000u, 0x20000000u, 0x30000000u, 0x80000000u, 0xa0000000u})
    {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        std::memset(&fpuRegs, 0, sizeof(fpuRegs));
        const auto run = [&](u32 value) {
            const u32 code[] = {
                0x24080000u | value, // addiu t0, zero, value
                0x25290001u,         // addiu t1, t1, 1
                0x1000ffffu,         // b .
                0u,
            };
            std::memcpy(eeMem->Main + physical, code, sizeof(code));
            cpuRegs.pc = mirror | physical;
            cpuRegs.cycle = 0;
            cpuRegs.branch = 0;
            EEsCycle = 0;
            EEoCycle = 0;
            EmuCoreXEEForceExitAfterCycles(64);
            Cpu->Execute();
            return cpuRegs.GPR.n.t0.UL[0];
        };
        Cpu = &recCpu;
        Cpu->Reset();
        const u32 first = run(0x123);
        // The recompiler must also find this block again when its code changes.
        Cpu->Clear(physical, 4);
        const u32 second = run(0x456);
        std::printf("EE_CODE_MIRROR pc=%08x first=%x second=%x\n", mirror | physical, first, second);
        Check(first == 0x123, "ee-code-mirror block compiles and runs");
        Check(second == 0x456, "ee-code-mirror cleared block is compiled again");
        physical += 0x4000u; // a page of its own on 4 KiB and 16 KiB devices
    }
}
#endif
