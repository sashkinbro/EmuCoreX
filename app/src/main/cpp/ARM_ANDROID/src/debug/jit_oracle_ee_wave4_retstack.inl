// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 4B EE-8 oracle: BL/RET host return stack + ReenterRecompiledCode.
// Each test case uses a fresh 16 KiB-aligned code page starting at 0x00200000
// (disjoint from EE_TEST_SCRATCH=0x00101000) so tests work identically on 4K and 16K devices.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void EeWave4RetStackTests()
{
    EmuCoreXOracleSetInline(1); // real calls of the short functions here
    GapEnv env(false);
    if (!env.ok)
        return;

    const bool saved_fastmem = EmuConfig.Cpu.Recompiler.EnableFastmem;
    const bool saved_waitloop = EmuConfig.Speedhacks.WaitLoop;
    ScopedGuard restore_cfg([&]() {
        EmuCoreXEEOracleSetCompileCallback(nullptr);
        EmuConfig.Cpu.Recompiler.EnableFastmem = saved_fastmem;
        EmuConfig.Speedhacks.WaitLoop = saved_waitloop;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });

    u32 next_page_pc = 0x00200000u;
    auto alloc_code_page = [&]() -> u32 {
        const u32 p = next_page_pc;
        next_page_pc += 0x4000u;
        return p;
    };

    auto cmp_state = [&](const EESnapshot& ref, const EESnapshot& jit, const char* label,
                         bool cmp_scratch = true, bool cmp_cp0 = false) {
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
        if (ok && cmp_cp0 && jit.cp0[14] != ref.cp0[14])
        {
            std::printf("DIFF %s CP0.EPC jit=%08x ref=%08x\n", label, jit.cp0[14], ref.cp0[14]);
            ok = false;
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
    auto enc_j = [](u32 op, u32 target) -> u32 {
        return (op << 26) | ((target >> 2) & 0x03ffffffu);
    };
    auto enc_addiu = [&](u32 rt, u32 rs, s16 imm) { return enc_i(9, rs, rt, imm); };
    auto enc_ori = [&](u32 rt, u32 rs, u16 imm) { return enc_i(13, rs, rt, static_cast<s16>(imm)); };
    auto enc_lui = [&](u32 rt, u16 imm) { return enc_i(15, 0, rt, static_cast<s16>(imm)); };
    auto enc_addu = [&](u32 rd, u32 rs, u32 rt) { return enc_r(rs, rt, rd, 0, 0x21); };
    auto enc_xor = [&](u32 rd, u32 rs, u32 rt) { return enc_r(rs, rt, rd, 0, 0x26); };
    auto enc_andi = [&](u32 rt, u32 rs, u16 imm) { return enc_i(12, rs, rt, static_cast<s16>(imm)); };
    auto enc_sll = [&](u32 rd, u32 rt, u32 sa) { return enc_r(0, rt, rd, sa, 0x00); };
    auto enc_lw = [&](u32 rt, s16 off, u32 rs) { return enc_i(35, rs, rt, off); };
    auto enc_sw = [&](u32 rt, s16 off, u32 rs) { return enc_i(43, rs, rt, off); };
    auto enc_beq = [&](u32 rs, u32 rt, s16 off) { return enc_i(4, rs, rt, off); };
    auto enc_bne = [&](u32 rs, u32 rt, s16 off) { return enc_i(5, rs, rt, off); };
    auto enc_jal = [&](u32 target) { return enc_j(3, target); };
    auto enc_jmp = [&](u32 target) { return enc_j(2, target); };
    auto enc_jr = [&](u32 rs) { return enc_r(rs, 0, 0, 0, 0x08); };
    auto enc_jalr = [&](u32 rd, u32 rs) { return enc_r(rs, 0, rd, 0, 0x09); };
    auto enc_mtc0 = [&](u32 rt, u32 rd) { return (16u << 26) | (4u << 21) | (rt << 16) | (rd << 11); };
    auto enc_eret = []() -> u32 { return 0x42000018u; };
    auto enc_halt = []() -> u32 { return 0x1000ffffu; };
    auto enc_li32 = [&](std::vector<u32>& code, u32 rt, u32 val) {
        code.push_back(enc_lui(rt, static_cast<u16>(val >> 16)));
        code.push_back(enc_ori(rt, rt, static_cast<u16>(val & 0xffffu)));
    };
    auto emit_words = [&](u32 addr, const std::vector<u32>& words) {
        for (size_t i = 0; i < words.size(); ++i)
            memWrite32(addr + static_cast<u32>(i * 4), words[i]);
    };

    auto run_jit = [&](u32 budget, u32 entry_pc, const std::function<void()>& setup_mem,
                       const GPR_reg* gpr_init, EESnapshot& out, bool do_reset = true) {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        if (do_reset)
        {
            std::memset(&cpuRegs, 0, sizeof(cpuRegs));
            std::memset(&fpuRegs, 0, sizeof(fpuRegs));
            std::memset(&VU0.VF, 0, sizeof(VU0.VF));
            std::memset(&VU0.VI, 0, sizeof(VU0.VI));
            std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
            for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
                memWrite8(EE_TEST_SCRATCH + i, 0);
            if (setup_mem)
                setup_mem();
            if (gpr_init)
                std::memcpy(cpuRegs.GPR.r, gpr_init, sizeof(cpuRegs.GPR.r));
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

    auto run_interp = [&](u32 max_steps, u32 entry_pc, const std::function<void()>& setup_mem,
                          const GPR_reg* gpr_init, EESnapshot& out) {
        const FPControlRegisterBackup eeFpcrBackup(EmuConfig.Cpu.FPUFPCR);
        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        std::memset(&fpuRegs, 0, sizeof(fpuRegs));
        std::memset(&VU0.VF, 0, sizeof(VU0.VF));
        std::memset(&VU0.VI, 0, sizeof(VU0.VI));
        std::memset(&VU0.ACC, 0, sizeof(VU0.ACC));
        for (u32 i = 0; i < EE_SCRATCH_SIZE; ++i)
            memWrite8(EE_TEST_SCRATCH + i, 0);
        if (setup_mem)
            setup_mem();
        if (gpr_init)
            std::memcpy(cpuRegs.GPR.r, gpr_init, sizeof(cpuRegs.GPR.r));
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

    auto run_until_pc_jit = [&](u32 slice_budget, u32 max_slices, u32 entry_pc, u32 halt_pc,
                                const std::function<void()>& setup_mem, const GPR_reg* gpr_init, EESnapshot& out) {
        run_jit(slice_budget, entry_pc, setup_mem, gpr_init, out, true);
        for (u32 s = 1; s < max_slices && cpuRegs.pc != halt_pc; ++s)
            run_jit(slice_budget, entry_pc, nullptr, nullptr, out, false);
    };

    auto make_gprs = []() {
        std::array<GPR_reg, 32> g{};
        return g;
    };

    // 1. Nested JAL / JR $ra chains + shared helper called from 3 distinct sites in a loop
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 helper_pc = base + 0x100;
        const u32 fn1_pc = base + 0x140;
        const u32 fn2_pc = base + 0x1C0;
        const u32 halt_pc = base + 0x80;

        // Recursive-free 20-level chain generated in helper bank
        const u32 chain_base = base + 0x240;
        constexpr u32 kChainDepth = 20;

        std::vector<u32> main_code = {
            enc_addiu(16, 0, 4), // $s0 = loop count
            enc_addiu(17, 0, 0), // $s1 = accumulator
            // loop (base + 0x08):
            enc_jal(helper_pc),
            enc_addiu(4, 17, 1), // delay slot: $a0 = $s1 + 1
            enc_jal(fn1_pc),
            enc_addu(17, 17, 2), // delay slot: $s1 += $v0
            enc_jal(helper_pc),
            enc_addiu(4, 17, 3),
            enc_addu(17, 17, 2),
            enc_jal(fn2_pc),
            enc_addiu(4, 17, 5),
            enc_addu(17, 17, 2),
            enc_jal(chain_base),
            enc_addiu(4, 17, 7),
            enc_addu(17, 17, 2),
            enc_addiu(16, 16, -1),
            enc_bne(16, 0, -15), // back to loop (offset = +2 - 17 = -15)
            0u,
            enc_jmp(halt_pc),
            0u,
        };
        std::vector<u32> helper_code = {
            enc_sll(2, 4, 1),
            enc_jr(31),
            enc_addiu(2, 2, 11),
        };
        std::vector<u32> fn1_code = {
            enc_addiu(29, 29, -16),
            enc_sw(31, 0, 29),
            enc_jal(helper_pc),
            enc_addiu(4, 4, 2),
            enc_lw(31, 0, 29),
            enc_addiu(29, 29, 16),
            enc_jr(31),
            enc_addiu(2, 2, 13),
        };
        std::vector<u32> fn2_code = {
            enc_addiu(29, 29, -16),
            enc_sw(31, 0, 29),
            enc_jal(fn1_pc),
            enc_addiu(4, 4, 4),
            enc_lw(31, 0, 29),
            enc_addiu(29, 29, 16),
            enc_jr(31),
            enc_xor(2, 2, 4),
        };

        auto setup = [&]() {
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(helper_pc, helper_code);
            emit_words(fn1_pc, fn1_code);
            emit_words(fn2_pc, fn2_code);
            for (u32 d = 0; d < kChainDepth; ++d)
            {
                const u32 cur = chain_base + d * 0x20;
                if (d + 1 < kChainDepth)
                {
                    emit_words(cur, {
                        enc_addiu(29, 29, -16),
                        enc_sw(31, 0, 29),
                        enc_jal(chain_base + (d + 1) * 0x20),
                        enc_addiu(4, 4, static_cast<s16>(d + 1)),
                        enc_lw(31, 0, 29),
                        enc_addiu(29, 29, 16),
                        enc_jr(31),
                        enc_addiu(2, 2, static_cast<s16>(d + 3)),
                    });
                }
                else
                {
                    emit_words(cur, {
                        enc_jr(31),
                        enc_addu(2, 4, 0),
                    });
                }
            }
        };

        auto g = make_gprs();
        g[29].UD[0] = EE_TEST_SCRATCH + 0x800;
        EESnapshot ref, jit;
        run_interp(8000, main_pc, setup, g.data(), ref);
        EmuCoreXOracleResetEeRetStackStats();
        run_jit(16384, main_pc, setup, g.data(), jit);
        u64 call_imm = 0, call_reg = 0, ret_sites = 0, reenters = 0;
        EmuCoreXOracleGetEeRetStackStats(&call_imm, &call_reg, &ret_sites, &reenters);
        Check(call_imm >= 3 + kChainDepth - 1 && ret_sites >= 3 + kChainDepth, "retstack_nested_stats");
        Check(reenters == 0, "retstack_nested_no_reenter");
        cmp_state(ref, jit, "retstack_nested_chain_parity");
    }

    // 2. JALR $ra, $rs indirect calls (virtual dispatch loop calling 2 distinct targets)
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 halt_pc = base + 0x80;
        const u32 target_a = base + 0x100;
        const u32 target_b = base + 0x140;

        std::vector<u32> main_code;
        enc_li32(main_code, 18, target_a); // $s2 = target_a
        enc_li32(main_code, 19, target_b); // $s3 = target_b
        main_code.push_back(enc_addiu(16, 0, 6)); // $s0 = count
        main_code.push_back(enc_addiu(17, 0, 0)); // $s1 = acc
        // loop (idx 6):
        const size_t loop_idx = main_code.size();
        main_code.push_back(enc_andi(8, 16, 1));
        main_code.push_back(enc_beq(8, 0, 2)); // taken -> lands on jalr (loop_idx + 4)
        main_code.push_back(enc_addu(9, 18, 0)); // delay: $t1 = target_a
        main_code.push_back(enc_addu(9, 19, 0)); // not-taken: $t1 = target_b
        main_code.push_back(enc_jalr(31, 9));
        main_code.push_back(enc_addu(4, 17, 16));
        main_code.push_back(enc_addu(17, 17, 2));
        main_code.push_back(enc_addiu(16, 16, -1));
        const s16 back_off = static_cast<s16>(static_cast<s32>(loop_idx) - static_cast<s32>(main_code.size()) - 1);
        main_code.push_back(enc_bne(16, 0, back_off));
        main_code.push_back(0u);
        main_code.push_back(enc_jmp(halt_pc));
        main_code.push_back(0u);

        auto setup = [&]() {
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(target_a, {enc_sll(2, 4, 1), enc_jr(31), enc_addiu(2, 2, 7)});
            emit_words(target_b, {enc_addiu(2, 4, 19), enc_jr(31), enc_xor(2, 2, 4)});
        };

        auto g = make_gprs();
        EESnapshot ref, jit;
        run_interp(4000, main_pc, setup, g.data(), ref);
        EmuCoreXOracleResetEeRetStackStats();
        run_jit(8192, main_pc, setup, g.data(), jit);
        u64 call_imm = 0, call_reg = 0, ret_sites = 0, reenters = 0;
        EmuCoreXOracleGetEeRetStackStats(&call_imm, &call_reg, &ret_sites, &reenters);
        Check(call_reg >= 1 && ret_sites >= 2, "retstack_jalr_stats");
        cmp_state(ref, jit, "retstack_jalr_parity");
    }

    // 3. JAL .+8 (get-PC idiom where target == ret_pc) followed by normal JAL/JR $ra
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 helper_pc = base + 0x100;
        const u32 halt_pc = base + 0x80;

        std::vector<u32> main_code = {
            enc_jal(main_pc + 8),     // target == ret_pc (0x200008) -> plain SetBranchImm
            enc_addiu(16, 0, 123),
            enc_addu(17, 31, 0),      // save captured PC
            enc_jal(helper_pc),
            enc_addiu(4, 16, 5),
            enc_addu(18, 2, 0),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(helper_pc, {enc_jr(31), enc_addiu(2, 4, 42)});
        };

        auto g = make_gprs();
        EESnapshot ref, jit;
        run_interp(1000, main_pc, setup, g.data(), ref);
        EmuCoreXOracleResetEeRetStackStats();
        run_jit(4096, main_pc, setup, g.data(), jit);
        u64 call_imm = 0, call_reg = 0, ret_sites = 0, reenters = 0;
        EmuCoreXOracleGetEeRetStackStats(&call_imm, &call_reg, &ret_sites, &reenters);
        // Exactly 1 real JAL (helper_pc); JAL .+8 must NOT be counted as SetBranchCallImm.
        Check(call_imm == 1 && ret_sites == 1, "retstack_getpc_idiom_stats");
        Check(jit.gpr[17] == main_pc + 8, "retstack_getpc_idiom_ra");
        cmp_state(ref, jit, "retstack_getpc_idiom_parity");
    }

    // 4. Deep direct & mutual recursion exceeding kMaxEeCallStackDepth (depth = 80 > 64)
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 halt_pc = base + 0x80;
        const u32 rec_sum_pc = base + 0x100;
        const u32 even_pc = base + 0x180;
        const u32 odd_pc = base + 0x200;

        std::vector<u32> main_code = {
            enc_jal(rec_sum_pc),
            enc_addiu(4, 0, 80),
            enc_addu(16, 2, 0),
            enc_jal(even_pc),
            enc_addiu(4, 0, 80),
            enc_addu(17, 2, 0),
            enc_jal(even_pc),
            enc_addiu(4, 0, 79),
            enc_addu(18, 2, 0),
            enc_jmp(halt_pc),
            0u,
        };
        // sum(n): if n == 0 return 0; else return n + sum(n - 1)
        std::vector<u32> rec_sum_code = {
            enc_bne(4, 0, 3),
            0u,
            enc_jr(31),
            enc_addu(2, 0, 0),
            enc_addiu(29, 29, -16),
            enc_sw(31, 0, 29),
            enc_sw(4, 4, 29),
            enc_jal(rec_sum_pc),
            enc_addiu(4, 4, -1),
            enc_lw(4, 4, 29),
            enc_lw(31, 0, 29),
            enc_addiu(29, 29, 16),
            enc_jr(31),
            enc_addu(2, 2, 4),
        };
        // even(n): if n == 0 return 1; else return odd(n - 1)
        std::vector<u32> even_code = {
            enc_bne(4, 0, 3),
            0u,
            enc_jr(31),
            enc_addiu(2, 0, 1),
            enc_addiu(29, 29, -16),
            enc_sw(31, 0, 29),
            enc_jal(odd_pc),
            enc_addiu(4, 4, -1),
            enc_lw(31, 0, 29),
            enc_addiu(29, 29, 16),
            enc_jr(31),
            enc_addiu(2, 2, 1),
        };
        // odd(n): if n == 0 return 0; else return even(n - 1)
        std::vector<u32> odd_code = {
            enc_bne(4, 0, 3),
            0u,
            enc_jr(31),
            enc_addu(2, 0, 0),
            enc_addiu(29, 29, -16),
            enc_sw(31, 0, 29),
            enc_jal(even_pc),
            enc_addiu(4, 4, -1),
            enc_lw(31, 0, 29),
            enc_addiu(29, 29, 16),
            enc_jr(31),
            enc_addiu(2, 2, 2),
        };

        auto setup = [&]() {
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(rec_sum_pc, rec_sum_code);
            emit_words(even_pc, even_code);
            emit_words(odd_pc, odd_code);
        };

        auto g = make_gprs();
        g[29].UD[0] = EE_TEST_SCRATCH + 0xF00;
        EESnapshot ref, jit;
        run_interp(20000, main_pc, setup, g.data(), ref);
        run_jit(32768, main_pc, setup, g.data(), jit);
        Check(jit.gpr[16] == 3240, "retstack_deep_recursion_sum_80");
        cmp_state(ref, jit, "retstack_deep_recursion_parity");
    }

    // 5. Unbalanced calls / longjmp-style $ra rewrite (in callee AND in delay slot)
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 halt_pc = base + 0x80;
        const u32 outer_pc = base + 0x100;
        const u32 inner_rewrite_pc = base + 0x140;
        const u32 delay_rewrite_pc = base + 0x180;
        const u32 resync_pc = base + 0x1C0;
        const u32 escape_pc = base + 0x200;

        std::vector<u32> main_code;
        enc_li32(main_code, 18, escape_pc); // $s2 = escape target
        main_code.push_back(enc_jal(outer_pc));
        main_code.push_back(enc_addiu(16, 0, 10));
        // escape_pc jumps here:
        const u32 after_escape_pc = main_pc + static_cast<u32>(main_code.size() * 4);
        main_code.push_back(enc_jal(delay_rewrite_pc));
        main_code.push_back(enc_addiu(17, 0, 20));
        main_code.push_back(enc_jal(resync_pc));
        main_code.push_back(enc_addiu(4, 16, 5));
        main_code.push_back(enc_addu(19, 2, 0));
        main_code.push_back(enc_jmp(halt_pc));
        main_code.push_back(0u);

        std::vector<u32> escape_code;
        enc_li32(escape_code, 8, after_escape_pc);
        escape_code.push_back(enc_jr(8));
        escape_code.push_back(enc_addiu(16, 16, 7));

        auto setup = [&]() {
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(outer_pc, {
                enc_addiu(29, 29, -16),
                enc_sw(31, 0, 29),
                enc_jal(inner_rewrite_pc),
                enc_addiu(16, 16, 1),
                enc_lw(31, 0, 29),
                enc_addiu(29, 29, 16),
                enc_jr(31),
                enc_addiu(16, 16, 99), // skipped
            });
            // Overwrites $ra before JR $ra -> ReturnMissJr must unwind SP
            emit_words(inner_rewrite_pc, {
                enc_addu(31, 18, 0),
                enc_jr(31),
                enc_addiu(16, 16, 2),
            });
            // Modifies $ra inside JR $ra delay slot (target uses OLD $ra, new $ra returned)
            emit_words(delay_rewrite_pc, {
                enc_jr(31),
                enc_addiu(31, 0, 0x1234),
            });
            emit_words(resync_pc, {
                enc_jr(31),
                enc_addiu(2, 4, 100),
            });
            emit_words(escape_pc, escape_code);
        };

        auto g = make_gprs();
        g[29].UD[0] = EE_TEST_SCRATCH + 0x800;
        EESnapshot ref, jit;
        run_interp(2000, main_pc, setup, g.data(), ref);
        run_jit(4096, main_pc, setup, g.data(), jit);
        Check(jit.gpr[16] == 20 && jit.gpr[19] == 125, "retstack_unbalanced_result");
        cmp_state(ref, jit, "retstack_unbalanced_longjmp_parity");
    }

    // 6. Non-$ra JR $v0 jump table + JALR $s0, $t0 (_Rd_ != 31)
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 halt_pc = base + 0x80;
        const u32 case0_pc = base + 0x100;
        const u32 case1_pc = base + 0x140;
        const u32 nonra_callee = base + 0x180;
        const u32 table_addr = EE_TEST_SCRATCH + 0x100;

        std::vector<u32> main_code;
        enc_li32(main_code, 8, table_addr);
        main_code.push_back(enc_addiu(16, 0, 0)); // $s0 = acc
        main_code.push_back(enc_lw(2, 0, 8));
        main_code.push_back(enc_jr(2));
        main_code.push_back(enc_addiu(16, 16, 1));
        const u32 after_jt = main_pc + static_cast<u32>(main_code.size() * 4);
        main_code.push_back(enc_lw(2, 4, 8));
        main_code.push_back(enc_jr(2));
        main_code.push_back(enc_addiu(16, 16, 2));
        const u32 after_jt2 = main_pc + static_cast<u32>(main_code.size() * 4);
        enc_li32(main_code, 8, nonra_callee);
        main_code.push_back(enc_jalr(17, 8)); // _Rd_ = $s1 (NOT $ra)
        main_code.push_back(enc_addiu(16, 16, 3));
        main_code.push_back(enc_jmp(halt_pc));
        main_code.push_back(0u);

        std::vector<u32> c0;
        enc_li32(c0, 9, after_jt);
        c0.push_back(enc_jr(9));
        c0.push_back(enc_addiu(16, 16, 10));

        std::vector<u32> c1;
        enc_li32(c1, 9, after_jt2);
        c1.push_back(enc_jr(9));
        c1.push_back(enc_addiu(16, 16, 20));

        auto setup = [&]() {
            memWrite32(table_addr + 0, case0_pc);
            memWrite32(table_addr + 4, case1_pc);
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(case0_pc, c0);
            emit_words(case1_pc, c1);
            emit_words(nonra_callee, {enc_jr(17), enc_addiu(16, 16, 40)});
        };

        auto g = make_gprs();
        EESnapshot ref, jit;
        run_interp(2000, main_pc, setup, g.data(), ref);
        EmuCoreXOracleResetEeRetStackStats();
        run_jit(4096, main_pc, setup, g.data(), jit);
        u64 call_imm = 0, call_reg = 0, ret_sites = 0, reenters = 0;
        EmuCoreXOracleGetEeRetStackStats(&call_imm, &call_reg, &ret_sites, &reenters);
        Check(call_imm == 0 && call_reg == 0 && ret_sites == 0, "retstack_non_ra_bypassed");
        cmp_state(ref, jit, "retstack_non_ra_parity");
    }

    // 7. ERET mid-call chain (resets host SP to eeHostStackBase)
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 halt_pc = base + 0x80;
        const u32 c1_pc = base + 0x100;
        const u32 c2_pc = base + 0x140;
        const u32 resume_pc = base + 0x180;

        std::vector<u32> main_code = {
            enc_jal(c1_pc),
            enc_addiu(16, 0, 1),
            enc_addiu(16, 16, 100), // never reached due to ERET
            enc_jmp(halt_pc),
            0u,
        };
        std::vector<u32> c1_code = {
            enc_jal(c2_pc),
            enc_addiu(16, 16, 2),
            enc_jr(31),
            enc_addiu(16, 16, 200),
        };
        std::vector<u32> c2_code;
        enc_li32(c2_code, 8, resume_pc);
        c2_code.push_back(enc_mtc0(8, 14)); // EPC = resume_pc
        c2_code.push_back(enc_addiu(9, 0, 2));
        c2_code.push_back(enc_mtc0(9, 12)); // Status.EXL = 1
        c2_code.push_back(enc_eret());
        std::vector<u32> resume_code = {
            enc_addiu(16, 16, 4),
            enc_jal(base + 0x1C0), // fresh JAL/JR $ra after ERET must work cleanly
            enc_addiu(4, 16, 1),
            enc_addu(17, 2, 0),
            enc_jmp(halt_pc),
            0u,
        };
        auto setup = [&]() {
            emit_words(main_pc, main_code);
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(c1_pc, c1_code);
            emit_words(c2_pc, c2_code);
            emit_words(resume_pc, resume_code);
            emit_words(base + 0x1C0, {enc_jr(31), enc_addiu(2, 4, 30)});
        };

        auto g = make_gprs();
        EESnapshot ref, jit;
        run_interp(2000, main_pc, setup, g.data(), ref);
        run_jit(4096, main_pc, setup, g.data(), jit);
        Check(jit.gpr[16] == 7 && jit.gpr[17] == 38, "retstack_eret_result");
        cmp_state(ref, jit, "retstack_eret_parity", true, true);
    }

    // 8a/8b/8c. Mid-call SMC invalidation via Cpu->Clear(...) inside callee compile callback
    auto run_smc_subcase = [&](bool clear_caller, bool clear_ret_target, const char* label) {
        const u32 base = alloc_code_page();
        const u32 warm_r_pc = base;        // jump here first to pre-compile R
        const u32 caller_pc = base + 0x80; // caller block A
        const u32 ret_pc = base + 0x88;    // return target block R
        const u32 callee_pc = base + 0x140;
        const u32 halt_pc = base + 0x200;

        auto setup = [&]() {
            emit_words(warm_r_pc, {
                enc_bne(4, 0, 2), // if $a0 != 0 -> caller_pc
                0u,
                enc_jmp(ret_pc),  // warm-up: compile R first
                0u,
                enc_jmp(caller_pc),
                0u,
            });
            emit_words(caller_pc, {
                enc_jal(callee_pc),
                enc_addiu(16, 0, 10),
                // ret_pc = caller_pc + 8:
                enc_addiu(17, 0, 111), // originally 111; patched to 222 if clear_ret_target
                enc_jmp(halt_pc),
                0u,
            });
            emit_words(callee_pc, {
                enc_jr(31),
                enc_addiu(16, 16, 5),
            });
            emit_words(halt_pc, {enc_halt(), 0u});
        };

        auto g = make_gprs();
        g[4].UD[0] = 0; // warm-up pass compiles ret_pc
        EESnapshot tmp;
        EmuCoreXEEOracleSetCompileCallback(nullptr);
        run_jit(4096, warm_r_pc, setup, g.data(), tmp, true);

        // Now execute caller_pc -> JAL callee_pc. On compile of callee_pc,
        // caller_pc's frame {ret_pc, &resume_label} is live on host SP!
        static bool s_did_clear = false;
        static u32 s_callee_pc = 0;
        static u32 s_caller_pc = 0;
        static u32 s_ret_pc = 0;
        static bool s_clear_caller = false;
        static bool s_clear_ret = false;
        static u32 s_patched_insn = 0;
        s_did_clear = false;
        s_callee_pc = callee_pc;
        s_caller_pc = caller_pc;
        s_ret_pc = ret_pc;
        s_clear_caller = clear_caller;
        s_clear_ret = clear_ret_target;
        s_patched_insn = enc_addiu(17, 0, 222);

        EmuCoreXEEOracleSetCompileCallback([](u32 startpc) {
            if (!s_did_clear && (startpc & 0x1fffffffu) == (s_callee_pc & 0x1fffffffu))
            {
                s_did_clear = true;
                if (s_clear_ret)
                {
                    memWrite32(s_ret_pc, s_patched_insn);
                    Cpu->Clear(s_ret_pc, 1);
                }
                if (s_clear_caller)
                {
                    Cpu->Clear(s_caller_pc, 1);
                }
            }
        });

        cpuRegs.GPR.r[4].UD[0] = 1;
        cpuRegs.GPR.r[16].UD[0] = 0;
        cpuRegs.GPR.r[17].UD[0] = 0;
        cpuRegs.pc = warm_r_pc;
        EESnapshot out;
        run_jit(4096, warm_r_pc, nullptr, nullptr, out, false);
        EmuCoreXEEOracleSetCompileCallback(nullptr);

        const u64 expected_r17 = clear_ret_target ? 222 : 111;
        const bool ok = s_did_clear && out.gpr[16] == 15 && out.gpr[17] == expected_r17;
        if (!ok)
        {
            std::printf("DIFF %s did_clear=%d r16=%llu r17=%llu expected_r17=%llu pc=%08x\n",
                label, s_did_clear ? 1 : 0,
                static_cast<unsigned long long>(out.gpr[16]),
                static_cast<unsigned long long>(out.gpr[17]),
                static_cast<unsigned long long>(expected_r17),
                out.pc);
        }
        Check(ok, label);
    };
    run_smc_subcase(false, true,  "retstack_smc_clear_ret_target");
    run_smc_subcase(true,  true,  "retstack_smc_clear_caller_and_ret_target");
    run_smc_subcase(true,  false, "retstack_smc_clear_caller_only");

    // 9. Mid-call recResetRaw() + ReenterRecompiledCode inside a 4-deep nested JAL chain
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 b_pc = base + 0x100;
        const u32 c_pc = base + 0x140;
        const u32 d_pc = base + 0x180;
        const u32 halt_pc = base + 0x80;

        auto setup = [&]() {
            emit_words(main_pc, {
                enc_jal(b_pc),
                enc_addiu(16, 0, 1),
                enc_addu(17, 2, 0),
                enc_jmp(halt_pc),
                0u,
            });
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(b_pc, {
                enc_addiu(29, 29, -16),
                enc_sw(31, 0, 29),
                enc_jal(c_pc),
                enc_addiu(16, 16, 2),
                enc_lw(31, 0, 29),
                enc_addiu(29, 29, 16),
                enc_jr(31),
                enc_addiu(2, 2, 10),
            });
            emit_words(c_pc, {
                enc_addiu(29, 29, -16),
                enc_sw(31, 0, 29),
                enc_jal(d_pc),
                enc_addiu(16, 16, 4),
                enc_lw(31, 0, 29),
                enc_addiu(29, 29, 16),
                enc_jr(31),
                enc_addiu(2, 2, 20),
            });
            emit_words(d_pc, {
                enc_jr(31),
                enc_addiu(2, 16, 8),
            });
        };

        auto g = make_gprs();
        g[29].UD[0] = EE_TEST_SCRATCH + 0x800;
        EESnapshot ref, jit;
        run_interp(2000, main_pc, setup, g.data(), ref);

        static bool s_forced = false;
        static u32 s_trigger_pc = 0;
        s_forced = false;
        s_trigger_pc = d_pc;
        EmuCoreXOracleResetEeRetStackStats();
        EmuCoreXEEOracleSetCompileCallback([](u32 startpc) {
            if (!s_forced && (startpc & 0x1fffffffu) == (s_trigger_pc & 0x1fffffffu))
            {
                s_forced = true;
                EmuCoreXOracleForceNextRecompileReset();
            }
        });
        run_jit(4096, main_pc, setup, g.data(), jit);
        EmuCoreXEEOracleSetCompileCallback(nullptr);

        u64 call_imm = 0, call_reg = 0, ret_sites = 0, reenters = 0;
        EmuCoreXOracleGetEeRetStackStats(&call_imm, &call_reg, &ret_sites, &reenters);
        Check(s_forced && reenters >= 1, "retstack_reenter_triggered");
        cmp_state(ref, jit, "retstack_reenter_parity");
    }

    // 10. Mid-call cycle events (DispatcherEvent) firing across JAL and JR $ra boundaries
    {
        const u32 base = alloc_code_page();
        const u32 main_pc = base;
        const u32 halt_pc = base + 0x80;
        const u32 helper_pc = base + 0x100;
        const u32 leaf_pc = base + 0x140;

        auto setup = [&]() {
            emit_words(main_pc, {
                enc_addiu(16, 0, 5),
                enc_addiu(17, 0, 0),
                // loop:
                enc_jal(helper_pc),
                enc_addiu(4, 17, 1),
                enc_addu(17, 17, 2),
                enc_addiu(16, 16, -1),
                enc_bne(16, 0, -5),
                0u,
                enc_jmp(halt_pc),
                0u,
            });
            emit_words(halt_pc, {enc_halt(), 0u});
            emit_words(helper_pc, {
                enc_addiu(29, 29, -16),
                enc_sw(31, 0, 29),
                enc_jal(leaf_pc),
                enc_addiu(4, 4, 3),
                enc_lw(31, 0, 29),
                enc_addiu(29, 29, 16),
                enc_jr(31),
                enc_addiu(2, 2, 5),
            });
            emit_words(leaf_pc, {
                enc_jr(31),
                enc_addiu(2, 4, 7),
            });
        };

        auto g = make_gprs();
        g[29].UD[0] = EE_TEST_SCRATCH + 0x800;
        EESnapshot ref;
        run_interp(4000, main_pc, setup, g.data(), ref);

        // Slice at very small cycle budgets (3, 5, 7, 11) so DispatcherEvent hits right at JAL / JR $ra.
        bool all_ok = true;
        for (u32 budget : {3u, 5u, 7u, 11u})
        {
            EESnapshot jit;
            run_until_pc_jit(budget, 128, main_pc, halt_pc, setup, g.data(), jit);
            if (jit.pc != halt_pc)
            {
                std::printf("DIFF retstack_event_slice_%u did not reach halt pc=%08x\n", budget, jit.pc);
                all_ok = false;
                break;
            }
            for (u32 r = 0; r < 32; ++r)
            {
                if (jit.gpr[r] != ref.gpr[r] || jit.gpr_upper[r] != ref.gpr_upper[r])
                {
                    std::printf("DIFF retstack_event_slice_%u GPR[%u] jit=%016llx ref=%016llx\n",
                        budget, r, static_cast<unsigned long long>(jit.gpr[r]), static_cast<unsigned long long>(ref.gpr[r]));
                    all_ok = false;
                    break;
                }
            }
        }
        Check(all_ok, "retstack_event_boundary_slices_parity");
    }
    EmuCoreXOracleSetInline(0);
}
} // namespace

#endif
