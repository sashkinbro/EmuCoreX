// SPDX-FileCopyrightText: 2026 EmuCoreX
// SPDX-License-Identifier: GPL-3.0+
// ee-fpu-rand: random chains of FPU instructions. The recompiler knows which numbers cannot be Inf or NaN and leaves their
// clamps out, lets a branch use the flags of its compare, and keeps the division by zero away from the block. Each program
// runs with all of that and with none of it (rule 1), and must end in the same state to the bit, in every clamping and
// rounding mode. Rules that are wrong on purpose must be noticed: 2 every number is finite, 3 a finite result whatever the
// rounding, 4 the flags survive anything, 5 the wrong condition for the division by zero, 6 a quotient and a root are not
// rounded to nearest, 7 half of the last bit is added to an infinity as well.
#pragma once

extern "C" void EmuCoreXOracleSetFpuRule(int rule);
extern "C" void EmuCoreXOracleGetFpuCounts(u64* out);

namespace gapee
{
struct FpuMode
{
	const char* name;
	bool overflow, extra, guarded, flush;
	FPRoundMode round;
};

static constexpr FpuMode kFpuModes[] = {
	{"games", true, false, true, true, FPRoundMode::ChopZero},
	{"extra", true, true, true, true, FPRoundMode::ChopZero},
	{"no clamps", false, false, true, true, FPRoundMode::ChopZero},
	{"nearest", true, false, false, true, FPRoundMode::Nearest},
	{"extra up", true, true, false, true, FPRoundMode::PositiveInfinity},
	{"no flush", true, false, true, false, FPRoundMode::ChopZero},
};

static u32 fpuNumber(Rng& r)
{
	static constexpr u32 special[] = {0, 0x80000000u, 1, 0x80000001u, 0x007fffffu, 0x00800000u, 0x3f800000u, 0xbf800000u, 0x7f7fffffu,
		0xff7fffffu, 0x7f800000u, 0xff800000u, 0x7fc00000u, 0xffc00000u, 0x7f800001u, 0xffffffffu, 0x7effffffu, 0x3e800000u, 0x40490fdbu};
	const u32 any = static_cast<u32>(r.next());
	switch (r.below(4))
	{
		case 0: return special[r.below(static_cast<u32>(std::size(special)))];
		case 1: return any;
		case 2: return (any & 0x80ffffffu) | ((0x70u + r.below(16)) << 23); // near one
		default: return (any & 0x80ffffffu) | ((0xf0u + r.below(15)) << 23); // near the largest
	}
}

static std::vector<u32> fpuProgram(Rng& r)
{
	std::vector<u32> code;
	const auto f = [&] { return 1 + r.below(9); }; // few registers: long chains
	const auto arith = [&] {
		static constexpr u32 fn[] = {0x00, 0x00, 0x01, 0x01, 0x02, 0x02, 0x02, 0x03, 0x03, 0x04, 0x05, 0x06, 0x07, 0x16, 0x18, 0x19, 0x1a, 0x1a, 0x1c, 0x1c, 0x1d,
			0x1e, 0x1f, 0x28, 0x29};
		const u32 op = fn[r.below(static_cast<u32>(std::size(fn)))];
		return MipsCop1(16, f(), f(), f(), op);
	};
	const auto load = [&] { return MipsI(r.below(3) ? 49 : 57, 16, f(), r.below(32) * 4); };
	const auto other = [&]() -> u32 {
		switch (r.below(9))
		{
			case 0: return MipsR(8 + r.below(4), 8 + r.below(4), 8 + r.below(4), 0, 0x2a); // SLT
			case 1: return MipsI(11, 8 + r.below(4), 8 + r.below(4), r.below(0x8000)); // SLTIU
			case 2: return MipsI(9, 8 + r.below(4), 8 + r.below(4), r.below(0x8000)); // ADDIU
			case 3: return MipsCop1(4, 8 + r.below(4), f(), 0, 0); // MTC1
			case 4: return MipsCop1(0, 8 + r.below(4), f(), 0, 0); // MFC1
			case 5: return MipsCop1(2, 8 + r.below(4), 31, 0, 0); // CFC1
			case 6: return r.below(3) ? 0u : MipsCop1(6, 8 + r.below(4), 31, 0, 0); // CTC1
			case 7: return MipsCop1(20, 0, f(), f(), 0x20); // CVT.S
			default: return MipsCop1(16, 0, f(), f(), 0x24); // CVT.W
		}
	};
	const u32 parts = 2 + r.below(5);
	for (u32 p = 0; p < parts; p++)
	{
		for (u32 n = 1 + r.below(7); n; n--)
			code.push_back(r.below(8) == 0 ? other() : r.below(6) == 0 ? load() : arith());
		static constexpr u32 compares[] = {0x32, 0x34, 0x36, 0x34, 0x36, 0x30};
		code.push_back(MipsCop1(16, f(), f(), 0, compares[r.below(6)]));
		for (u32 n = r.below(3); n; n--)
			code.push_back(r.below(2) ? 0u : r.below(3) == 0 ? arith() : r.below(3) == 0 ? load() : other());
		if (r.below(5) == 0)
			continue; // no branch: the flag goes on
		const u32 over = 1 + r.below(3);
		code.push_back(MipsCop1(8, r.below(4), 0, 0, 0) | (over + 1)); // BC1F, BC1T, BC1FL, BC1TL over some
		code.push_back(r.below(2) ? 0u : r.below(2) ? arith() : other());
		for (u32 n = 0; n < over; n++)
			code.push_back(arith());
	}
	return code;
}

static void runFpuRand()
{
	const auto saved = EmuConfig.Cpu.Recompiler;
	const FPControlRegister saved_fpcr = EmuConfig.Cpu.FPUFPCR;
	const auto programs = [](u32 count, u32 salt, int rule, const char* name) {
		u32 wrong = 0;
		for (u32 k = 0; k < count && !(rule && wrong); ++k)
		{
			Rng r(baseSeed() * 0x2545f4914f6cdd1dull + salt * 7919ull + k * 6151ull + 1234);
			u32 fpr[32], fcr[32]{};
			for (u32& x : fpr)
				x = fpuNumber(r);
			fcr[31] = 0x01000001u;
			GPR_reg gpr[32]{};
			for (u32 i = 8; i < 12; i++)
				gpr[i].SD[0] = static_cast<s32>(r.below(2) ? fpuNumber(r) : 0x01000001u | (r.below(2) << 23));
			gpr[16].SD[0] = EE_TEST_SCRATCH;
			std::vector<u32> code;
			for (u32 i = 0; i < 24; i++) // numbers to load
			{
				const u32 x = fpuNumber(r);
				code.push_back(MipsI(15, 0, 2, x >> 16));
				code.push_back(MipsI(13, 2, 2, x & 0xffff));
				code.push_back(MipsI(43, 16, 2, i * 4));
			}
			const std::vector<u32> body = fpuProgram(r);
			code.insert(code.end(), body.begin(), body.end());
			EmuCoreXOracleSetFpuRule(1);
			const EESnapshot ref = RunEEProgram(true, code, true, nullptr, nullptr, gpr, fpr, fcr);
			EmuCoreXOracleSetFpuRule(rule);
			const EESnapshot got = RunEEProgram(true, code, true, nullptr, nullptr, gpr, fpr, fcr);
			EmuCoreXOracleSetFpuRule(0);
			gCase();
			const bool same = !std::memcmp(ref.fpr, got.fpr, sizeof(ref.fpr)) && ref.fcr31 == got.fcr31 && ref.acc == got.acc && ref.pc == got.pc &&
							  !std::memcmp(ref.gpr, got.gpr, sizeof(ref.gpr)) && !std::memcmp(ref.scratch, got.scratch, sizeof(ref.scratch));
			if (same)
				continue;
			if (!wrong++ && !rule)
			{
				std::string text = std::string(name) + " k=" + std::to_string(k) + " fcr31 " + std::to_string(ref.fcr31) + "/" + std::to_string(got.fcr31);
				char line[64];
				for (u32 i = 0; i < 32; i++)
				{
					if (ref.fpr[i] == got.fpr[i])
						continue;
					std::snprintf(line, sizeof(line), " f%u %08x/%08x (was %08x)", i, ref.fpr[i], got.fpr[i], fpr[i]);
					text += line;
				}
				for (const u32 op : body)
				{
					std::snprintf(line, sizeof(line), " %08x", op);
					text += line;
				}
				gFail("STATE", text);
			}
		}
		return wrong;
	};
	const auto use = [&](const FpuMode& m) {
		EmuConfig.Cpu.Recompiler.fpuOverflow = m.overflow;
		EmuConfig.Cpu.Recompiler.fpuExtraOverflow = m.extra;
		EmuConfig.Cpu.Recompiler.fpuGuardedAddSub = m.guarded;
		EmuConfig.Cpu.FPUFPCR = saved_fpcr;
		EmuConfig.Cpu.FPUFPCR.SetRoundMode(m.round);
		EmuConfig.Cpu.FPUFPCR.SetFlushToZero(m.flush);
	};
	u64 before[4], after[4];
	for (u32 i = 0; i < std::size(kFpuModes); i++)
	{
		const FpuMode& m = kFpuModes[i];
		use(m);
		gBegin(std::string("ee-fpu-rand ") + m.name);
		EmuCoreXOracleGetFpuCounts(before);
		programs(knob("GAP_N", 1500) / (i ? 3 : 1), 11 + i, 0, m.name);
		EmuCoreXOracleGetFpuCounts(after);
		for (u32 n = 0; n < 4; n++)
			after[n] -= before[n];
		std::printf("ee-fpu-rand %s: %llu numbers known to be finite, %llu not; %llu branches on the flags of the compare, %llu not\n", m.name,
			static_cast<unsigned long long>(after[0]), static_cast<unsigned long long>(after[1]), static_cast<unsigned long long>(after[2]), static_cast<unsigned long long>(after[3]));
		if (after[2] * 15 < knob("GAP_N", 1500) || (m.overflow && after[0] * 3 < knob("GAP_N", 1500) * 2))
			gFail("COUNT", "nothing was left out");
		gEnd();
	}
	// Quotients and roots alone, many of them, also around the smallest and the largest number: they are made as doubles.
	const auto quotients = [&](u32 count, u32 salt, int rule) {
		u32 wrong = 0;
		for (u32 k = 0; k < count && !(rule && wrong); ++k)
		{
			Rng r(baseSeed() * 0x9e3779b97f4a7c15ull + salt * 7919ull + k * 104729ull);
			u32 fpr[32], fcr[32]{};
			for (u32 i = 0; i < 32; i++)
			{
				fpr[i] = fpuNumber(r);
				if (r.below(2)) // a small one by a large one, or the other way round: results on the edge
					fpr[i] = (fpr[i] & 0x807fffffu) | (((i & 1) ? 0xbcu : 0x3cu) + r.below(8)) << 23;
				if (r.below(6) == 0)
					fpr[i] = r.below(2) ? fpr[i] | 0x7fffffu : fpr[i] & 0xff800003u;
			}
			fcr[31] = 0x01000001u;
			GPR_reg gpr[32]{};
			gpr[16].SD[0] = EE_TEST_SCRATCH;
			std::vector<u32> code;
			for (u32 n = 0; n < 60; n++)
			{
				const u32 i = 1 + n % 12;
				if (r.below(8) == 0)
					code.push_back(MipsCop1(16, 0, 14 + r.below(8), 14 + r.below(8), 0x07)); // NEG.S: finite from here on
				code.push_back(r.below(4) ? MipsCop1(16, 14 + r.below(18), 14 + r.below(18), i, 0x03) : MipsCop1(16, 14 + r.below(18), 0, i, 0x04));
				code.push_back(MipsI(57, 16, i, n * 4)); // SWC1
				if (r.below(5) == 0)
					code.push_back(MipsCop1(2, 4 + i % 8, 31, 0, 0)); // CFC1
			}
			EmuCoreXOracleSetFpuRule(1);
			const EESnapshot ref = RunEEProgram(true, code, true, nullptr, nullptr, gpr, fpr, fcr);
			EmuCoreXOracleSetFpuRule(rule);
			const EESnapshot got = RunEEProgram(true, code, true, nullptr, nullptr, gpr, fpr, fcr);
			EmuCoreXOracleSetFpuRule(0);
			gCase();
			if (!std::memcmp(ref.fpr, got.fpr, sizeof(ref.fpr)) && ref.fcr31 == got.fcr31 && !std::memcmp(ref.gpr, got.gpr, sizeof(ref.gpr)) &&
				!std::memcmp(ref.scratch, got.scratch, sizeof(ref.scratch)))
				continue;
			if (!wrong++ && !rule)
				gFail("DIV", "k=" + std::to_string(k));
		}
		return wrong;
	};
	for (u32 i = 0; i < std::size(kFpuModes); i++)
	{
		use(kFpuModes[i]);
		gBegin(std::string("ee-fpu-rand quotients and roots, ") + kFpuModes[i].name);
		quotients(knob("GAP_N", 1500) / (i ? 30 : 5), 77 + i, 0);
		gEnd();
	}
	for (const int rule : {5, 6, 7})
	{
		use(kFpuModes[0]);
		gBegin("ee-fpu-rand quotients notice rule " + std::to_string(rule));
		if (!quotients(400, 77, rule))
			gFail("BREAK", "a wrong rule went unnoticed");
		gEnd();
	}

	const struct { int rule; u32 mode; } broken[] = {{2, 0}, {3, 3}, {4, 0}, {5, 0}};
	for (const auto& b : broken)
	{
		use(kFpuModes[b.mode]);
		const u32 noticed = programs(400, 11 + b.mode, b.rule, "broken");
		gBegin("ee-fpu-rand notices rule " + std::to_string(b.rule));
		if (!noticed)
			gFail("BREAK", "a wrong rule went unnoticed");
		gEnd();
	}

	// The flags written in the delay slot of the branch on them belong to the next branch.
	use(kFpuModes[0]);
	gBegin("ee-fpu-rand flags in the delay slot");
	for (u32 k = 0; k < 16; k++)
	{
		GPR_reg gpr[32]{};
		gpr[8].SD[0] = 0x01000001u | ((k & 1) << 23);
		gpr[9].SD[0] = 0x01000001u | (((k >> 1) & 1) << 23);
		const u32 slot = (k & 8) ? MipsCop1(16, 1, 1, 0, 0x30) : MipsCop1(6, 9, 31, 0, 0); // C.F or CTC1
		const std::vector<u32> code = {MipsCop1(6, 8, 31, 0, 0), 0, MipsCop1(8, (k >> 2) & 1, 0, 0, 0) | 2, slot, MipsI(9, 0, 10, 1), MipsI(9, 11, 11, 1)};
		const EESnapshot ref = RunEEProgram(false, code, true, nullptr, nullptr, gpr), got = RunEEProgram(true, code, true, nullptr, nullptr, gpr);
		gCase();
		if (ref.gpr[10] != got.gpr[10] || ref.fcr31 != got.fcr31 || ref.gpr[11] != 1 || got.gpr[11] != 1)
			gFail("SLOT", "k=" + std::to_string(k));
	}
	gEnd();

	// What does not depend on the clamping mode, against the interpreter: numbers as they are, and the same ones known to be finite.
	gBegin("ee-fpu-rand conversions and signs");
	for (u32 k = 0; k < 300; k++)
	{
		Rng r(baseSeed() * 7919ull + k * 31ull);
		u32 fpr[32]{};
		for (u32& x : fpr)
			x = fpuNumber(r);
		std::vector<u32> code;
		for (u32 i = 1; i < 9; i++)
		{
			const u32 from = k & 1 ? 20u : i;
			if (k & 1)
				code.push_back(MipsCop1(16, 0, i, 20, 0x07)); // NEG.S makes it finite
			code.push_back(MipsCop1(16, 0, from, 8 + i, 0x24)); // CVT.W
			code.push_back(MipsCop1(0, 7 + i, 8 + i, 0, 0)); // MFC1
			code.push_back(MipsCop1(20, 0, 8 + i, 20 + i % 3, 0x20)); // CVT.S
		}
		const EESnapshot ref = RunEEProgram(false, code, true, nullptr, nullptr, nullptr, fpr), got = RunEEProgram(true, code, true, nullptr, nullptr, nullptr, fpr);
		gCase();
		if (std::memcmp(ref.fpr, got.fpr, sizeof(ref.fpr)) || std::memcmp(ref.gpr, got.gpr, sizeof(ref.gpr)))
			gFail("CONVERT", "k=" + std::to_string(k));
	}
	gEnd();
	EmuConfig.Cpu.Recompiler = saved;
	EmuConfig.Cpu.FPUFPCR = saved_fpcr;
}
} // namespace gapee
