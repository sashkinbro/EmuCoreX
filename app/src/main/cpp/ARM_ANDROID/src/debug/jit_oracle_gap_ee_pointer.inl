// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite ee-pointer-rand: loads and stores by one register share a host register with its address in this process (recHostPointer).
// Random programs with many of them against the interpreter. The addresses are RAM, memory that only the slow path reaches, both ends
// of the address space with displacements across them, and displacements at the limits of the instruction. The base registers change in
// every way: arithmetic, loads by themselves, 128-bit and FPU moves, calls that link into them while the delay slot uses them, and in
// functions that are taken into the caller. Then the same with parts of it broken, which the programs have to notice.

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

extern "C" u64 EmuCoreXOracleSetPointerRule(int rule);
extern "C" u64 EmuCoreXOracleTakeGuardFaults();

namespace gapee
{
constexpr u32 kPtrRam = 0x00330800u, kPtrFar = 0x00340000u, kPtrTable = 0x00350000u;
constexpr u32 kPtrSlowPage = 0x42000000u, kPtrSlow = kPtrSlowPage + 0x800u; // a buffer of its own: no access by address works
constexpr u32 kPtrHighPage = 0xffffc000u, kPtrHighPhys = 0x00310000u, kPtrPageSize = 0x4000u;
constexpr u32 kPtrBelow = 0x140u, kPtrAbove = 0x340u; // what is reached around a base
constexpr u32 kPtrBases = 8;
alignas(0x4000) static u8 s_ptrSlow[kPtrPageSize];
static const u32 kPtrFarOffsets[] = {0xff0, 0x1ff0, 0x3fe0, 0x7fd0};
static u32 s_ptrBases[kPtrBases];

static std::vector<std::pair<u32, u32>> ptrWindows()
{
	std::vector<std::pair<u32, u32>> w = {{kPtrRam - kPtrBelow, kPtrBelow + kPtrAbove + 0x100}, {kPtrSlow - kPtrBelow, kPtrBelow + kPtrAbove + 0x100},
		{0xfffffd00u, 0x300}, {0, 0x480}};
	for (const u32 offset : kPtrFarOffsets)
		w.emplace_back(kPtrFar + offset, 0x40);
	return w;
}

static void ptrPrep(void*)
{
	u32 salt = 1;
	for (const auto& [start, size] : ptrWindows())
	{
		for (u32 i = 0; i < size; ++i)
			memWrite8(start + i, static_cast<u8>((i * 29 + salt * 71) ^ (i >> 5)));
		salt++;
	}
	for (u32 i = 0; i < kPtrBases; ++i)
		memWrite32(kPtrTable + i * 4, s_ptrBases[i]);
}

struct PtrProg
{
	Asm a;
	GPR_reg init[32];
};

// $2..$11 data, $12 scratch, $16..$19 bases, $20..$23 values for them, $24 far base, $25 table of bases, $30 turns, $31 link and base.
// The even ones and what goes into them are multiples of 16, the others of 8: LQ and SQ round down, LQC2 and SQC2 must not have to.
static void genPointerProgram(Rng& r, PtrProg& p)
{
	Asm& a = p.a;
	a = Asm();
	std::memset(p.init, 0, sizeof(p.init));
	for (u32 i = 2; i <= 11; ++i)
		rand128(r, p.init[i]);
	const auto base_value = [&](u32 i) -> u32 {
		const u32 at = r.below(0x100 / 16) * 16 + (i & 1) * 8;
		switch (r.below(5))
		{
			case 0: return kPtrSlow + at;
			case 1: return 0u - 0x100u + at;
			case 2: return at;
			default: return kPtrRam + at;
		}
	};
	for (u32 i = 0; i < kPtrBases; ++i)
		s_ptrBases[i] = base_value(i);
	for (u32 i = 16; i <= 23; ++i)
		p.init[i].UD[0] = static_cast<u64>(static_cast<s64>(static_cast<s32>(base_value(i))));
	p.init[24].UD[0] = kPtrFar;
	p.init[25].UD[0] = kPtrTable;

	struct M { u32 op, size; bool load, gpr; };
	static const M kM[] = {{0x20, 1, true, true}, {0x24, 1, true, true}, {0x21, 2, true, true}, {0x25, 2, true, true}, {0x23, 4, true, true},
		{0x27, 4, true, true}, {0x37, 8, true, true}, {0x1e, 16, true, true}, {0x28, 1, false, true}, {0x29, 2, false, true}, {0x2b, 4, false, true},
		{0x3f, 8, false, true}, {0x1f, 16, false, true}, {0x31, 4, true, false}, {0x39, 4, false, false}, {0x36, 16, true, false}, {0x3e, 16, false, false}};
	u32 favourite = 16; // most accesses go by one register for a while
	const auto access = [&](u32 base, s32 low, s32 high) {
		const M& m = kM[r.below(std::size(kM) - ((base & 1) ? 2 : 0))]; // the last two are LQC2 and SQC2
		const u32 align = m.op == 0x1e || m.op == 0x1f ? (r.below(8) ? 16 : 8) : m.size;
		const s32 offset = low + static_cast<s32>(r.below(static_cast<u32>(high - low) / align) * align);
		const u32 rt = m.gpr ? (r.below(12) ? 2 + r.below(10) : 0) : m.size == 16 ? r.below(8) : r.below(8);
		a.emit(iI(m.op, base, rt, static_cast<u32>(offset)));
	};
	const auto far_access = [&]() {
		const s32 at = static_cast<s32>(kPtrFarOffsets[r.below(4)]);
		access(24, at, at + 0x30);
	};
	const auto plain = [&](bool link) {
		if (r.below(6) == 0)
			favourite = 16 + r.below(4);
		switch (r.below(18))
		{
			case 0: a.emit(ADDU(2 + r.below(10), 2 + r.below(10), r.below(2) ? favourite : 2 + r.below(10))); break;
			case 1: a.emit(ADDIU(2 + r.below(10), 2 + r.below(10), static_cast<int>(r.below(200)) - 100)); break;
			case 2: case 3: far_access(); break;
			case 4: access(16 + r.below(4), -0x100, 0x200); break;
			case 5: // LW of a base
			{
				const u32 b = 16 + r.below(4);
				a.emit(iI(0x23, 25, b, (r.below(kPtrBases / 2) * 2 + (b & 1)) * 4));
				break;
			}
			case 6: access(link ? 31 : favourite, -0x100, 0x200); break;
			default: access(favourite, -0x100, 0x200); break;
		}
	};
	const auto value_for = [&](u32 b) { return 20 + r.below(2) * 2 + (b & 1); };
	const auto change = [&]() {
		const u32 b = r.below(3) ? favourite : 16 + r.below(4), from = value_for(b);
		switch (r.below(7))
		{
			case 0: a.emit(OR(b, from, 0)); break;
			case 1: a.emit(ADDIU(b, from, static_cast<int>(r.below(4)) * 16 - 32)); break;
			case 2: a.emit(Mmi(0x29, 18, from, 0, b)); break; // POR
			case 3: a.emit(MTHI(from)); a.emit(MFHI(b)); break;
			case 4: a.emit(0x44800000u | from << 16 | 10u << 11); a.emit(0x44000000u | b << 16 | 10u << 11); break; // MTC1, MFC1
			case 5: // by itself
				a.emit(OR(b, 25, 0));
				a.emit(iI(0x23, b, 2 + r.below(10), 4));
				a.emit(iI(0x23, b, 2 + r.below(10), 8));
				a.emit(iI(0x23, b, b, (r.below(kPtrBases / 2) * 2 + (b & 1)) * 4));
				break;
			default: // the turn's own steps, taken back
				a.emit(ADDIU(24, 24, 16));
				access(24, 0xff0 - 16, 0xff0 + 0x10);
				access(24, 0x1ff0 - 16, 0x1ff0 + 0x10);
				a.emit(ADDIU(24, 24, -16));
				break;
		}
	};

	const u32 leaf[2] = {a.newLabel(), a.newLabel()}, start = a.newLabel(), end = a.newLabel();
	a.emit(OR(31, 21, 0));
	a.emit(ADDIU(30, 0, 3));
	a.bind(start);
	for (u32 pieces = 4 + r.below(8); pieces; --pieces)
	{
		for (u32 n = 2 + r.below(9); n; --n)
			plain(true);
		switch (r.below(6))
		{
			case 0: change(); break;
			case 1: // over some of it, with an access in the delay slot
			{
				const u32 over = a.newLabel();
				static const u32 kOps[] = {4, 5, 20, 21};
				a.emit(iI(12, 2 + r.below(10), 12, 1u << r.below(8)));
				a.branch(kOps[r.below(4)], 12, 0, over);
				access(favourite, -0x100, 0x200);
				for (u32 n = 1 + r.below(5); n; --n)
					plain(true);
				if (r.below(2))
					change();
				a.bind(over);
				break;
			}
			case 2: // the call changes the register its delay slot reads by
			{
				const u32 next = a.newLabel(), b = r.below(2) ? favourite : 31u;
				a.emit(OR(b, value_for(b), 0));
				access(b, -0x100, 0x200);
				access(b, -0x100, 0x200);
				if (b == 31)
					a.jump(3, next);
				else
				{
					a.loadAddr(12, next);
					a.emit(JALR(b, 12));
				}
				a.emit(iI(0x23, b, 2 + r.below(10), (r.below(16) - 8u) * 4));
				a.bind(next);
				a.emit(iI(0x23, b, 2 + r.below(10), 4));
				a.emit(iI(0x23, b, 2 + r.below(10), 8));
				a.emit(OR(b, value_for(b), 0));
				break;
			}
			case 3:
				a.jump(3, leaf[r.below(2)]);
				a.emit(r.below(2) ? 0u : ADDIU(favourite, value_for(favourite), 16));
				a.emit(OR(31, value_for(31), 0));
				break;
			default: break;
		}
	}
	a.emit(ADDIU(30, 30, -1));
	a.branch(5, 30, 0, start);
	access(favourite, -0x100, 0x200);
	a.jump(2, end);
	a.emit(0);
	for (const u32 label : leaf)
	{
		a.bind(label);
		for (u32 n = 1 + r.below(8); n; --n)
			plain(false);
		if (r.below(2))
		{
			const u32 b = 16 + r.below(4);
			a.emit(OR(b, value_for(b), 0));
		}
		a.emit(JR(31));
		access(favourite, -0x100, 0x200);
	}
	a.bind(end);
	a.finalize();
}

static void runPointerRand()
{
	vtlb_VMapBuffer(kPtrSlowPage, s_ptrSlow, kPtrPageSize);
	vtlb_VMap(kPtrHighPage, kPtrHighPhys, kPtrPageSize);
	EmuCoreXOracleTakeGuardFaults();

	const auto programs = [](u32 count, bool stop) {
		u32 wrong = 0;
		for (u32 k = 0; k < count && !(stop && wrong) && wrong < 5; ++k)
		{
			Rng r(baseSeed() * 0x2545f4914f6cdd1dull + k * 6151ull + 1234567);
			PtrProg p;
			genPointerProgram(r, p);
			std::vector<u32> code(PAD_WORDS, 0u);
			code.insert(code.end(), p.a.w.begin(), p.a.w.end());
			appendSentinel(code);
			RunOpt o;
			o.interpSteps = 3000;
			o.budget = 30000;
			o.prep = ptrPrep;
			o.obs = ptrWindows();
			const EESnapshot ref = gapRun(false, code, p.init, nullptr, o);
			const std::vector<u8> ref_mem = g_lastObs;
			o.jitVariant = k & 1; // the second run has code whose accesses have been replaced
			const EESnapshot got = gapRun(true, code, p.init, nullptr, o);
			gCase();
			DiffOpt d;
			d.cmpFpr = d.cmpVf = true;
			std::vector<Dif> diffs;
			snapDiff(ref, got, d, diffs);
			if (diffs.empty() && ref_mem == g_lastObs)
				continue;
			wrong++;
			if (stop)
				continue;
			if (!diffs.empty())
				compareRecord(ref, got, d, "k=" + std::to_string(k), code, p.init);
			else
			{
				size_t at = 0;
				while (ref_mem[at] == g_lastObs[at])
					++at;
				gFail("MEM", "k=" + std::to_string(k) + " byte " + std::to_string(at) + " of the windows interp=" + hx(ref_mem[at]) + " jit=" + hx(g_lastObs[at]));
			}
		}
		return wrong;
	};

	const u32 n = knob("GAP_N", 2000);
	gBegin("ee-pointer-rand");
	const u64 before = EmuCoreXOracleSetPointerRule(static_cast<int>(knob("PTR_RULE", 0))); // 4: without pointers
	programs(n, false);
	const u64 pointers = EmuCoreXOracleSetPointerRule(0) - before, guards = EmuCoreXOracleTakeGuardFaults();
	std::printf("ee-pointer-rand: %llu pointers, %llu accesses behind an end of the address space\n", static_cast<unsigned long long>(pointers),
		static_cast<unsigned long long>(guards));
	if (pointers < n * 3ull)
		gFail("COUNT", "too few pointers");
	if (guards < n / 10)
		gFail("COUNT", "too few accesses across the ends");
	gEnd();

	static const char* const kRules[] = {"a pointer that outlives its register", "a lost displacement", "a pointer of 128-bit accesses that is not rounded"};
	for (int rule = 1; rule <= 3; ++rule)
	{
		EmuCoreXOracleSetPointerRule(rule);
		const u32 noticed = programs(200, true);
		EmuCoreXOracleSetPointerRule(0);
		gBegin(std::string("ee-pointer-rand notices ") + kRules[rule - 1]);
		if (!noticed)
			gFail("BREAK", "unnoticed");
		gEnd();
	}
	vtlb_VMapUnmap(kPtrHighPage, kPtrPageSize);
	vtlb_VMapUnmap(kPtrSlowPage, kPtrPageSize);
}
} // namespace gapee
#endif
