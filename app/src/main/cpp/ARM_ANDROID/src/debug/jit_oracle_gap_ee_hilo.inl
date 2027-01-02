// SPDX-FileCopyrightText: 2026 EmuCoreX
// SPDX-License-Identifier: GPL-3.0+
// ee-hilo-rand: random programs around HI and LO: every instruction that writes or reads one of their halves or both, with other
// work, memory accesses and branches in between. The recompiler leaves out a half that is written again before it is read, so each
// program is compared with the interpreter to the last bit, and all of it that is still in HI and LO at the end as well.
// Rules that are wrong on purpose must be noticed: 2 a branch does not matter, 3 a 128-bit read does not matter, 4 a write of the
// low half is one of both.
#pragma once

extern "C" void EmuCoreXOracleSetHiLoRule(int rule);

namespace gapee
{
static std::vector<u32> hiloProgram(Rng& r, bool traps)
{
	static const std::vector<u32> hilo = [] {
		std::vector<u32> v;
		// The first ones also mean that games use them the most.
		for (const char* n : {"MULT", "MULT", "MULT", "MULTU", "MFLO", "MFHI", "PHMADH", "PHMADH", "PMULTH", "PHMSBH", "MULT1", "MULTU1", "DIV", "DIVU", "DIV1",
				 "DIVU1", "MADD", "MADDU", "MADD1", "MADDU1", "MTHI", "MTLO", "MTHI1", "MTLO1", "MFHI1", "MFLO1", "PMFHL", "PMTHL", "PMADDW", "PMSUBW", "PMULTW",
				 "PMADDH", "PMSUBH", "PDIVW", "PDIVBW", "PMFHI", "PMFLO", "PMTHI", "PMTLO", "PMADDUW", "PMULTUW", "PDIVUW"})
			v.push_back(findOp(n));
		return v;
	}();
	static const u32 others[] = {findOp("ADDU"), findOp("DADDU"), findOp("PADDW"), findOp("PCPYLD"), findOp("SLL"), findOp("ORI"), findOp("LUI")};
	constexpr u32 kBase = 23;
	std::vector<u32> code(PAD_WORDS, NOP);
	code.push_back(MTHI(24));
	code.push_back(MTLO(25));
	code.push_back(MTHI1(26));
	code.push_back(MTLO1(27));
	const auto any = [&]() -> u32 {
		const u32 k = r.below(20);
		if (k == 0) // LQ, SQ, LW, SW
		{
			static constexpr u32 ops[] = {30, 31, 35, 43};
			return MipsI(ops[r.below(4)], kBase, 1 + r.below(22), r.below(16) * 16);
		}
		const u32 op = k < 5 ? others[r.below(static_cast<u32>(std::size(others)))] : r.below(2) ? hilo[r.below(12)] : hilo[r.below(static_cast<u32>(hilo.size()))];
		IntInst i = genInst(r, op);
		// Few registers, so that results are used again; not the ones the program needs itself.
		const auto low = [](u32 reg) { return reg ? 1 + reg % 9 : 0; };
		i.rs = low(i.rs), i.rt = low(i.rt), i.rd = low(i.rd);
		return encodeInt(i);
	};
	for (u32 n = 8 + r.below(24); n; n--)
	{
		if (traps && r.below(5) == 0) // about half of them leave the block here
		{
			const u32 k = r.below(16), a = 1 + r.below(9), b = 1 + r.below(9);
			static constexpr u32 reg[] = {48, 49, 50, 51, 52, 54}, imm[] = {8, 9, 10, 11, 12, 14};
			if (k == 0)
				code.push_back(ADDIU(3, 0, 1)); // the number of a call that the core does not listen to
			code.push_back(k == 0 ? SYSCALL() : k == 1 ? BREAK() : k < 9 ? iR(a, b, 0, 0, reg[r.below(6)]) : MipsI(1, a, imm[r.below(6)], r.next() & 0xffff));
			continue;
		}
		if (r.below(7))
		{
			code.push_back(any());
			continue;
		}
		static constexpr u32 branches[] = {4, 5, 6, 7, 20, 21, 22, 23}; // BEQ BNE BLEZ BGTZ and the likely ones
		const u32 op = branches[r.below(8)], over = 1 + r.below(4);
		code.push_back(MipsI(op, 1 + r.below(9), (op & 2) ? 0 : 1 + r.below(9), over + 1));
		for (u32 k = 0; k <= over; k++)
			code.push_back(any()); // the first one in the delay slot
	}
	appendSentinel(code);
	return code;
}

static void runHiLoRand()
{
	const auto programs = [](u32 count, u32 salt, int rule, bool traps) {
		u32 wrong = 0;
		for (u32 k = 0; k < count && !(rule && wrong); k++)
		{
			Rng r(baseSeed() * 0x9e3779b97f4a7c15ull + salt * 7919ull + k * 6151ull + 99);
			GPR_reg init[32]{};
			for (u32 i = 1; i < 28; i++)
				rand128(r, init[i]);
			init[23].UD[0] = EE_TEST_SCRATCH;
			const std::vector<u32> code = hiloProgram(r, traps);
			RunOpt ro;
			ro.interpSteps = static_cast<u32>(code.size()) + 8;
			ro.stopAtVector = traps;
			u32 cp0[32] = {};
			cp0[12] = 0x20000000u | r.below(2) << 16;
			DiffOpt diff;
			if (traps)
				diff.cp0Mask = (1u << 12) | (1u << 13) | (1u << 14);
			const EESnapshot ref = gapRun(false, code, init, traps ? cp0 : nullptr, ro);
			EmuCoreXOracleSetHiLoRule(rule);
			const EESnapshot got = gapRun(true, code, init, traps ? cp0 : nullptr, ro);
			EmuCoreXOracleSetHiLoRule(0);
			gCase();
			std::vector<Dif> d;
			snapDiff(ref, got, diff, d);
			if (d.empty())
				continue;
			if (!wrong++ && !rule)
				compareRecord(ref, got, diff, "k=" + std::to_string(k), code, init);
		}
		return wrong;
	};
	for (const bool traps : {false, true})
	{
		gBegin(traps ? "ee-hilo-rand traps" : "ee-hilo-rand");
		if (const u32 wrong = programs(knob("GAP_N", 4000), 1, 0, traps); wrong > 0)
			gFail("MORE", std::to_string(wrong) + " programs");
		gEnd();
	}
	// P-1: superblock guard branch whose delay slot writes HI/LO while the fallthrough overwrites HI/LO before reading.
	{
		gBegin("ee-hilo-superblock-delay-slot");
		u32 wrong = 0;
		for (int kind = 0; kind < 4; ++kind)
		{
			GPR_reg init[32]{};
			init[1].UD[0] = 0x12345678u;
			init[2].UD[0] = 0x12345678u; // equal -> BEQ taken (side exit)
			init[3].UD[0] = 0x00001003u;
			init[4].UD[0] = 0x00002007u;
			init[5].UD[0] = 0x00000005u;
			init[6].UD[0] = 0x0000000bu;
			init[24].UD[0] = 0xdeadbeefu;
			init[25].UD[0] = 0xcafebabeu;
			init[26].UD[0] = 0x11223344u;
			init[27].UD[0] = 0x55667788u;
			std::vector<u32> code(PAD_WORDS, NOP);
			code.push_back(MTHI(24));
			code.push_back(MTLO(25));
			code.push_back(MTHI1(26));
			code.push_back(MTLO1(27));
			// BEQ $1, $2, +3 (jumps over fallthrough MULT/MULT1 overwrite to taken label)
			code.push_back(MipsI(4, 1, 2, 3));
			// Delay slot writes HI/LO (or HI1/LO1) via MULT/MULTU/MULT1/MULTU1.
			const u32 slot = kind == 0 ? iR(3, 4, 0, 0, 24) : // MULT
				kind == 1 ? iR(3, 4, 0, 0, 25) : // MULTU
				kind == 2 ? (28u << 26 | iR(3, 4, 0, 0, 24)) : // MULT1
				(28u << 26 | iR(3, 4, 0, 0, 25)); // MULTU1
			code.push_back(slot);
			// Fallthrough path immediately overwrites both halves before reading them.
			code.push_back(kind < 2 ? iR(5, 6, 0, 0, 24) : (28u << 26 | iR(5, 6, 0, 0, 24)));
			code.push_back(MipsI(4, 0, 0, 1)); // end fallthrough
			code.push_back(NOP);
			// Taken label: read both halves.
			code.push_back(kind < 2 ? iR(0, 0, 8, 0, 16) : (28u << 26 | iR(0, 0, 8, 0, 16))); // MFHI / MFHI1
			code.push_back(kind < 2 ? iR(0, 0, 9, 0, 18) : (28u << 26 | iR(0, 0, 9, 0, 18))); // MFLO / MFLO1
			appendSentinel(code);
			RunOpt ro;
			ro.interpSteps = static_cast<u32>(code.size()) + 8;
			DiffOpt diff;
			const EESnapshot ref = gapRun(false, code, init, nullptr, ro);
			const EESnapshot got = gapRun(true, code, init, nullptr, ro);
			gCase();
			std::vector<Dif> d;
			snapDiff(ref, got, diff, d);
			if (!d.empty())
			{
				if (!wrong++)
					compareRecord(ref, got, diff, "sb-delay kind=" + std::to_string(kind), code, init);
			}
		}
		if (wrong)
			gFail("SB_DELAY", std::to_string(wrong) + " cases");
		gEnd();
	}
	// D-1: exhaustive edge-case check for branchless ARM64 DIV/DIVU/DIV1/DIVU1.
	{
		gBegin("ee-hilo-div-edges");
		constexpr u32 kEdges[][2] = {
			{0x80000000u, 0xffffffffu}, // INT_MIN / -1
			{0x80000000u, 0x00000000u}, // INT_MIN / 0
			{0x00000001u, 0x00000000u}, // +1 / 0
			{0xffffffffu, 0x00000000u}, // -1 / 0
			{0x00000000u, 0x00000000u}, // 0 / 0
			{0x7fffffffu, 0xffffffffu}, // INT_MAX / -1
			{0x7fffffffu, 0x00000000u}, // INT_MAX / 0
			{0x12345678u, 0x00000007u},
			{0xedcba988u, 0x00000007u},
			{0xedcba988u, 0xfffffff9u},
		};
		u32 wrong = 0;
		for (int kind = 0; kind < 4; ++kind)
		{
			for (const auto& edge : kEdges)
			{
				GPR_reg init[32]{};
				init[1].SD[0] = static_cast<s32>(edge[0]);
				init[2].SD[0] = static_cast<s32>(edge[1]);
				std::vector<u32> code(PAD_WORDS, NOP);
				const u32 div_op = kind == 0 ? iR(1, 2, 0, 0, 26) : // DIV
					kind == 1 ? iR(1, 2, 0, 0, 27) : // DIVU
					kind == 2 ? (28u << 26 | iR(1, 2, 0, 0, 26)) : // DIV1
					(28u << 26 | iR(1, 2, 0, 0, 27)); // DIVU1
				code.push_back(div_op);
				code.push_back(kind < 2 ? iR(0, 0, 8, 0, 16) : (28u << 26 | iR(0, 0, 8, 0, 16)));
				code.push_back(kind < 2 ? iR(0, 0, 9, 0, 18) : (28u << 26 | iR(0, 0, 9, 0, 18)));
				appendSentinel(code);
				RunOpt ro;
				ro.interpSteps = static_cast<u32>(code.size()) + 8;
				DiffOpt diff;
				const EESnapshot ref = gapRun(false, code, init, nullptr, ro);
				const EESnapshot got = gapRun(true, code, init, nullptr, ro);
				gCase();
				std::vector<Dif> d;
				snapDiff(ref, got, diff, d);
				if (!d.empty() && !wrong++)
					compareRecord(ref, got, diff, "div-edge kind=" + std::to_string(kind), code, init);
			}
		}
		if (wrong)
			gFail("DIV_EDGE", std::to_string(wrong) + " cases");
		gEnd();
	}
	for (const int rule : {2, 3, 4, 5})
	{
		gBegin("ee-hilo-rand notices rule " + std::to_string(rule));
		if (!programs(2000, 1, rule, rule == 5))
			gFail("BREAK", "a wrong rule went unnoticed");
		gEnd();
	}
}
} // namespace gapee
