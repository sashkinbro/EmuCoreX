// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// EE-7 slab limits: a block that needs more hot code than its slab has left must never reach
// the cold stubs behind the hot zone, whichever slab it is in and however long it is. Also: slabs
// are filled with hot and cold code in whatever ratio the game emits.
// Also covers the end of the IOP code cache, which has VIF code right behind it.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

struct EmuCoreXOracleEeSlabStats
{
    u64 abandons, truncations, overruns, thunk_spills, max_step_bytes, max_cold_bytes, step_reserve, cold_reserve;
    u64 hot_bytes, cold_bytes, slabs, slab_size, full_resets;
};
extern "C" void EmuCoreXOracleSetEeSlabLayout(bool last_slab, u32 hot_room, u32 hot_size);
extern "C" void EmuCoreXOracleGetEeSlabStats(EmuCoreXOracleEeSlabStats* stats, bool reset);
extern "C" void EmuCoreXOracleSetIopCacheRoom(u32 bytes);
extern "C" bool EmuCoreXOracleGetEeCompiledBlock(u32 guest_pc, const void** host, u32* bytes);

namespace
{
static void EeSlabLimitsTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_vu_flag_hack = EmuConfig.Speedhacks.vuFlagHack;
    ScopedGuard restore([&]() {
        EmuConfig.Speedhacks.vuFlagHack = saved_vu_flag_hack;
        EmuCoreXOracleSetEeSlabLayout(false, 0, 0);
        Cpu = &recCpu;
        Cpu->Reset();
    });

    // Enough for a block to start (32 KiB), far too little for the long one.
    constexpr u32 kNearlyFull = 72 * 1024;
    constexpr u32 kSmallHotZone = 96 * 1024;
    constexpr u32 kCycleBudget = 1000000;

    // One guest page each, so that a block can be close to 1024 instructions long.
    constexpr u32 kEntryPc = 0x00300000;
    constexpr u32 kLongPc = 0x00304000;
    constexpr u32 kLoopPc = 0x00308000;
    constexpr u32 kExitPc = kEntryPc + 0x100;
    constexpr u32 kHaltPc = kEntryPc + 0x200;

    const auto mmi2 = [](u32 rs, u32 rt, u32 rd, u32 sa) {
        return (28u << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | 0x09u;
    };
    const auto pdivbw = [&](u32 rs, u32 rt) { return mmi2(rs, rt, 0, 0x1d); };
    const auto pmflo = [&](u32 rd) { return mmi2(0, 0, rd, 0x09); };
    const auto pmfhi = [&](u32 rd) { return mmi2(0, 0, rd, 0x08); };
    const auto paddw = [](u32 rd, u32 rs, u32 rt) {
        return (28u << 26) | (rs << 21) | (rt << 16) | (rd << 11) | 0x08u;
    };
    const auto jump = [](u32 target) { return (2u << 26) | ((target >> 2) & 0x03ffffffu); };
    const auto beq = [](u32 rs, u32 rt, u32 pc, u32 target) {
        return (4u << 26) | (rs << 21) | (rt << 16) | (((target - pc - 4) >> 2) & 0xffffu);
    };
    const auto addiu = [](u32 rt, u32 rs, s16 imm) {
        return (9u << 26) | (rs << 21) | (rt << 16) | (static_cast<u32>(imm) & 0xffffu);
    };
    const auto vop = [](u32 fd, u32 fs, u32 ft, u32 funct) {
        return (18u << 26) | (1u << 25) | (0x0fu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | funct;
    };
    const auto cfc2 = [](u32 rt, u32 rd) { return (18u << 26) | (2u << 21) | (rt << 16) | (rd << 11); };
    const auto lw = [](u32 rt, s16 off, u32 rs) {
        return (35u << 26) | (rs << 21) | (rt << 16) | (static_cast<u32>(off) & 0xffffu);
    };
    const auto add_s = [](u32 fd, u32 fs, u32 ft) {
        return (17u << 26) | (16u << 21) | (ft << 16) | (fs << 11) | (fd << 6);
    };
    const auto write = [](u32 addr, const std::vector<u32>& words) {
        for (size_t i = 0; i < words.size(); ++i)
            memWrite32(addr + static_cast<u32>(i * 4), words[i]);
    };

    GPR_reg gpr[32]{};
    for (u32 r = 8; r < 16; ++r)
    {
        // r8..r11 stay constant divisors, r12..r15 are accumulated dividends.
        for (u32 lane = 0; lane < 4; ++lane)
            gpr[r].UL[lane] = (r < 12) ? (r * 3 + lane + 5) : (0x01234567u * (r - 11) + lane * 0x1111u);
    }
    gpr[4].UD[0] = 1;            // first pass takes the fall-through of the entry block
    gpr[5].UD[0] = EE_TEST_SCRATCH;
    gpr[6].UD[0] = 0x10000020;   // T0_COMP: every access faults and gets a backpatch thunk

    const auto setup_state = [&]() {
        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        std::memset(&fpuRegs, 0, sizeof(fpuRegs));
        std::memset(&VU0.VF, 0, sizeof(VU0.VF));
        std::memset(&VU0.VI, 0, sizeof(VU0.VI));
        std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
        VU0.macflag = VU0.statusflag = VU0.clipflag = 0;
        VU0.VF[0].f.w = 1.0f;
        for (u32 v = 1; v < 8; ++v)
            for (u32 lane = 0; lane < 4; ++lane)
                VU0.VF[v].F[lane] = static_cast<float>(v) * 1.25f + static_cast<float>(lane) * 40.0f;
        for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
            memWrite8(EE_TEST_SCRATCH + i, static_cast<u8>(i * 7 + 3));
        std::memcpy(cpuRegs.GPR.r, gpr, sizeof(gpr));
        for (u32 f = 0; f < 32; ++f)
            fpuRegs.fpr[f].UL = 0x3f800000u + f * 0x00200000u;
        cpuRegs.pc = kEntryPc;
        EEsCycle = 0;
        EEoCycle = 0;
    };
    const auto interp = [&](u32 steps) {
        const FPControlRegisterBackup fpcr(EmuConfig.Cpu.FPUFPCR);
        setup_state();
        Cpu = &intCpu;
        Cpu->Reset();
        EmuCoreXOracleEESteps(steps);
        EESnapshot out;
        CaptureEE(out);
        return out;
    };
    const auto jit = [&](bool last_slab, u32 hot_room, u32 hot_size) {
        const FPControlRegisterBackup fpcr(EmuConfig.Cpu.FPUFPCR);
        setup_state();
        EmuCoreXOracleSetEeSlabLayout(last_slab, hot_room, hot_size);
        Cpu = &recCpu;
        Cpu->Reset();
        EmuCoreXEEForceExitAfterCycles(kCycleBudget);
        Cpu->Execute();
        EESnapshot out;
        CaptureEE(out);
        return out;
    };
    const auto same = [&](const EESnapshot& ref, const EESnapshot& got, bool vu0, const char* label) {
        bool ok = true;
        const auto diff = [&](const char* what, const void* a, const void* b, size_t size) {
            if (std::memcmp(a, b, size) == 0)
                return;
            std::printf("DIFF %s %s pc=%08x\n", label, what, got.pc);
            ok = false;
        };
        diff("GPR", ref.gpr, got.gpr, sizeof(ref.gpr));
        diff("GPR upper", ref.gpr_upper, got.gpr_upper, sizeof(ref.gpr_upper));
        diff("HI", &ref.hi, &got.hi, sizeof(ref.hi));
        diff("LO", &ref.lo, &got.lo, sizeof(ref.lo));
        diff("HI1", &ref.hi1, &got.hi1, sizeof(ref.hi1));
        diff("LO1", &ref.lo1, &got.lo1, sizeof(ref.lo1));
        diff("FPR", ref.fpr, got.fpr, sizeof(ref.fpr));
        diff("scratch", ref.scratch, got.scratch, sizeof(ref.scratch));
        if (vu0)
        {
            diff("VF", ref.vu0_vf, got.vu0_vf, sizeof(ref.vu0_vf));
            diff("VI", ref.vu0_vi, got.vu0_vi, sizeof(ref.vu0_vi));
        }
        if (got.pc < kHaltPc || got.pc >= kHaltPc + 8)
        {
            std::printf("DIFF %s stopped at %08x\n", label, got.pc);
            ok = false;
        }
        Check(ok, label);
    };
    const auto take_stats = []() {
        EmuCoreXOracleEeSlabStats st{};
        EmuCoreXOracleGetEeSlabStats(&st, true);
        return st;
    };

    // Entry: superblock with a cold stub, first thing in the slab's cold zone. Pass 1 falls through
    // into the long block, which comes back with a0 == 0; pass 2 leaves through the cold stub.
    write(kEntryPc, {beq(4, 0, kEntryPc, kExitPc), 0u, addiu(16, 16, 1), addiu(17, 16, 2), jump(kLongPc), 0u});
    write(kExitPc, {addiu(18, 16, 40), jump(kHaltPc), 0u});
    write(kHaltPc, {0x1000ffffu, 0u});
    write(kLoopPc, {addiu(4, 0, 0), jump(kEntryPc), 0u});

    std::vector<u32> heavy;
    for (u32 i = 0; heavy.size() < 1000; ++i)
    {
        heavy.push_back(pdivbw(12 + (i & 3), 8 + (i % 3)));
        heavy.push_back((i & 1) ? pmflo(20) : pmfhi(20));
        heavy.push_back(paddw(12 + ((i + 1) & 3), 12 + ((i + 1) & 3), 20));
    }
    heavy.push_back(jump(kLoopPc));
    heavy.push_back(0u);
    write(kLongPc, heavy);
    const u32 steps = static_cast<u32>(heavy.size()) + 64;

    // 1. Reference run in an empty cache; also proves that the test block is long enough to matter.
    const EESnapshot ref = interp(steps);
    (void)take_stats();
    const EESnapshot plain = jit(false, 0, 0);
    u32 long_bytes = 0;
    EmuCoreXOracleGetEeCompiledBlock(kLongPc, nullptr, &long_bytes);
    auto st = take_stats();
    std::printf("INFO ee-slab-limits long block %u bytes, largest step %llu, largest cold %llu\n", long_bytes,
        static_cast<unsigned long long>(st.max_step_bytes), static_cast<unsigned long long>(st.max_cold_bytes));
    same(ref, plain, false, "slab_empty_cache");
    Check(st.abandons == 0 && st.truncations == 0 && long_bytes > kSmallHotZone,
        "slab_long_block_exceeds_the_room");

    // 2. The long block starts in a nearly full slab. Without the limit it runs over the entry
    //    block's cold stub, which pass 2 then executes.
    const EESnapshot nearly_full = jit(false, kNearlyFull, 0);
    st = take_stats();
    same(ref, nearly_full, false, "slab_nearly_full_neighbour_stub_intact");
    Check(st.abandons == 1 && st.truncations == 0 && st.overruns == 0, "slab_nearly_full_moves_to_next_slab");

    // 3. Same in the last slab: the retry needs a cache reset in the middle of execution.
    const EESnapshot last = jit(true, kNearlyFull, 0);
    st = take_stats();
    same(ref, last, false, "slab_last_one_resets_and_reenters");
    Check(st.abandons == 1 && st.overruns == 0, "slab_last_one_abandons_once");

    // 4. The block does not fit even an empty slab and has to be cut.
    const EESnapshot cut = jit(false, 0, kSmallHotZone);
    st = take_stats();
    same(ref, cut, false, "slab_oversized_block_cut");
    Check(st.truncations >= 1 && st.overruns == 0, "slab_oversized_block_is_truncated");
    const EESnapshot cut_last = jit(true, 0, kSmallHotZone);
    st = take_stats();
    same(ref, cut_last, false, "slab_oversized_block_cut_across_reset");
    Check(st.truncations >= 1 && st.overruns == 0, "slab_oversized_block_is_truncated_across_reset");

    // 5. Cutting must not lose VU0 flags: with vuFlagHack the status flag is denormalized between
    //    the first and last status write of a block, so a cut has to redo the analysis.
    //    The divisions only make the block long enough.
    std::vector<u32> cop2;
    for (u32 i = 0; cop2.size() < 1000; ++i)
    {
        cop2.push_back(vop(5, 5, 1, 0x2c));          // VSUB: crosses zero now and then
        cop2.push_back(vop(6, 5, 2, 0x2a));          // VMUL
        cop2.push_back(vop(5, 5, 3 + (i & 1), 0x28)); // VADD
        cop2.push_back(pdivbw(12 + (i & 3), 8 + (i % 3)));
        if (i % 40 == 39)
        {
            cop2.push_back(cfc2(21, 16));             // status flag
            cop2.push_back(paddw(22, 22, 21));
            cop2.push_back(cfc2(21, 17));             // mac flag
            cop2.push_back(paddw(23, 23, 21));
        }
    }
    cop2.push_back(cfc2(24, 16));
    cop2.push_back(jump(kLoopPc));
    cop2.push_back(0u);
    write(kLongPc, cop2);
    for (const bool flag_hack : {false, true})
    {
        EmuConfig.Speedhacks.vuFlagHack = flag_hack;
        const EESnapshot whole = jit(false, 0, 0);
        u32 cop2_bytes = 0;
        EmuCoreXOracleGetEeCompiledBlock(kLongPc, nullptr, &cop2_bytes);
        (void)take_stats();
        const EESnapshot split = jit(false, 0, kSmallHotZone);
        st = take_stats();
        std::printf("INFO ee-slab-limits cop2 block %u bytes, cuts %llu\n", cop2_bytes,
            static_cast<unsigned long long>(st.truncations));
        same(whole, split, true, flag_hack ? "slab_cop2_cut_vuflaghack" : "slab_cop2_cut");
        Check(st.truncations >= 1 && st.overruns == 0,
            flag_hack ? "slab_cop2_cut_vuflaghack_truncated" : "slab_cop2_cut_truncated");
    }
    EmuConfig.Speedhacks.vuFlagHack = saved_vu_flag_hack;

    // 6. Fastmem thunks of one block overfill the last slab before any compile can reset the cache.
    std::vector<u32> faults;
    for (u32 f = 0; f < 14; ++f)
        faults.push_back(add_s(f, f + 1, f));
    for (u32 i = 0; i < 960; ++i)
        faults.push_back(lw(20 + (i & 3), 0, 6));
    for (u32 f = 0; f < 14; ++f)
        faults.push_back(add_s(f, (f + 1) % 14, f));
    faults.push_back(lw(20, 0, 5));
    faults.push_back(jump(kLoopPc));
    faults.push_back(0u);
    write(kLongPc, faults);
    const EESnapshot faults_ref = interp(steps);
    (void)take_stats();
    const EESnapshot faults_jit = jit(true, kNearlyFull, 0);
    st = take_stats();
    std::printf("INFO ee-slab-limits thunks past the last slab: %llu\n",
        static_cast<unsigned long long>(st.thunk_spills));
    same(faults_ref, faults_jit, false, "slab_thunks_past_last_slab");
    Check(st.thunk_spills > 0 && st.overruns == 0, "slab_thunks_use_the_tail");

    // 7. Several slabs full of superblocks. Pass 1 falls through every guard, pass 2 leaves every
    //    block through its cold stub, so each of them has to be in place and in reach.
    constexpr u32 kFillPc = 0x00400000;
    constexpr u32 kFillBlocks = 12000;
    constexpr u32 kFillWords = 16;
    for (u32 b = 0; b < kFillBlocks; ++b)
    {
        const u32 pc = kFillPc + b * kFillWords * 4;
        const u32 next = pc + kFillWords * 4;
        std::vector<u32> words = {beq(4, 0, pc, next), addiu(17, 17, 1)};
        for (u32 i = 0; i < 5; ++i)
        {
            words.push_back(lw(20, static_cast<s16>((b + i) % 32 * 4), 5));
            words.push_back(paddw(18, 18, 20));
        }
        words.push_back(addiu(16, 16, 1));
        words.push_back(0u);
        words.push_back(jump(next));
        words.push_back(addiu(19, 19, 3));
        write(pc, words);
    }
    const u32 fill_end = kFillPc + kFillBlocks * kFillWords * 4;
    write(fill_end, {beq(4, 0, fill_end, fill_end + 0x40), 0u, addiu(4, 0, 0), jump(kFillPc), 0u});
    write(fill_end + 0x40, {jump(kHaltPc), 0u});
    write(kEntryPc, {jump(kFillPc), 0u});
    const EESnapshot fill_ref = interp(kFillBlocks * (kFillWords + 2) + 64);
    EmuCoreXOracleResetEeSuperblockStats();
    (void)take_stats();
    const EESnapshot fill = jit(false, 0, 0);
    st = take_stats();
    u64 cold_blocks = 0, min_disp = 0, max_disp = 0;
    EmuCoreXOracleGetEeSuperblockColdMetrics(&cold_blocks, &min_disp, &max_disp);
    std::printf("INFO ee-slab-limits fill: hot %llu cold %llu bytes in %llu slabs, stub distance %llu..%llu\n",
        static_cast<unsigned long long>(st.hot_bytes), static_cast<unsigned long long>(st.cold_bytes),
        static_cast<unsigned long long>(st.slabs), static_cast<unsigned long long>(min_disp),
        static_cast<unsigned long long>(max_disp));
    same(fill_ref, fill, false, "slab_fill_every_block_and_stub_runs");
    Check(cold_blocks >= kFillBlocks && max_disp < st.slab_size, "slab_fill_stubs_in_branch_range");
    Check(st.slabs >= 3 && (st.hot_bytes + st.cold_bytes) * 10 >= (st.slabs - 1) * st.slab_size * 8,
        "slab_fill_uses_most_of_each_slab");

    // 8. The reserves the limits rely on, against the largest step and stub group seen above.
    Check(st.max_step_bytes <= st.step_reserve / 2 && st.max_cold_bytes <= st.cold_reserve / 4,
        "slab_reserves_have_headroom");
}

static void IopCacheEndTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    psxCpu = &psxRec;
    psxRec.Reserve();

    // 960 unaligned loads need well over the 64 KiB kept free behind the reset threshold.
    const auto mem = [](u32 op, u32 rt, u32 off) { return (op << 26) | (16u << 21) | (rt << 16) | off; };
    std::vector<u32> code = {(15u << 26) | (16u << 16) | (IOP_TEST_SCRATCH >> 16)}; // LUI s0
    for (u32 i = 0; i < 480; ++i)
    {
        const u32 rt = 8 + (i & 7);
        code.push_back(mem(0x22, rt, (i % 24) + 3)); // LWL
        code.push_back(mem(0x26, rt, i % 24));       // LWR
    }
    for (u32 r = 8; r < 16; ++r)
        code.push_back(mem(0x2b, r, 64 + (r - 8) * 4)); // SW

    const IOPSnapshot ref = RunIOPProgram(false, code);
    u8* const behind = SysMemory::GetIOPRecEnd();
    constexpr size_t kGuard = 256 * 1024;
    const std::vector<u8> before(behind, behind + kGuard);
    EmuCoreXOracleSetIopCacheRoom(16);
    const IOPSnapshot got = RunIOPProgram(true, code);
    Check(std::memcmp(before.data(), behind, kGuard) == 0, "iop_cache_end_not_overrun");
    Check(std::memcmp(ref.gpr, got.gpr, sizeof(ref.gpr)) == 0 && ref.pc == got.pc &&
            std::memcmp(ref.scratch, got.scratch, sizeof(ref.scratch)) == 0,
        "iop_cache_end_split_matches_interpreter");
    RunIOPProgram(true, code); // back to a normal cache
}
} // namespace

#endif
