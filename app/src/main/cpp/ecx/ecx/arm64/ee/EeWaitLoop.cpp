// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "arm64/ee/EeWaitLoop.h"

#include "R5900.h"
#include "vtlb.h"

#include <arm_neon.h>
#include <array>
#include <bit>
#include <type_traits>
#include <utility>
#include <cstring>

namespace
{
constexpr u32 kLoops = 512;
constexpr u32 kMaxTurn = 1024; // guest instructions of a turn, runs of NOPs count as one
constexpr u32 kMaxWays = 32;

std::array<EeWaitLoop, kLoops> s_loops;
u32 s_loopCount = 0;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
u64 s_skipped = 0, s_missed = 0, s_known = 0;
int s_break = 0;
#define WAITLOOP_BREAK(rule) (s_break == (rule))
#else
#define WAITLOOP_BREAK(rule) false
#endif

struct Code
{
	u32 word;
	u32 Op() const { return word >> 26; }
	u32 Rs() const { return word >> 21 & 31; }
	u32 Rt() const { return word >> 16 & 31; }
	u32 Rd() const { return word >> 11 & 31; }
	u32 Sa() const { return word >> 6 & 31; }
	u32 Fn() const { return word & 63; }
	s64 Imm() const { return static_cast<s16>(word); }
	u32 Target(u32 pc) const { return pc + 4 + static_cast<u32>(static_cast<s32>(static_cast<s16>(word)) * 4); }
	u32 Jump(u32 pc) const { return ((pc + 4) & 0xf0000000) | (word & 0x03ffffff) << 2; }
};

enum class Kind : u8
{
	Other, // does more than a wait loop may
	Plain, // changes one register at most
	Branch, // to Target()
	Jump, // J
	Call, // JAL
	Return, // JR $ra
};

struct Meaning
{
	Kind kind = Kind::Other;
	u8 reads[2] = {0, 0};
	u8 write = 0;
	bool likely = false;
};

Meaning Decode(Code c)
{
	const u8 rs = static_cast<u8>(c.Rs()), rt = static_cast<u8>(c.Rt()), rd = static_cast<u8>(c.Rd());
	switch (c.Op())
	{
		case 0:
			switch (c.Fn())
			{
				case 0: case 2: case 3: // SLL SRL SRA
				case 56: case 58: case 59: case 60: case 62: case 63: // DSLL DSRL DSRA, 32
					return {Kind::Plain, {rt, 0}, rd};
				case 4: case 6: case 7: case 20: case 22: case 23: // SLLV SRLV SRAV DSLLV DSRLV DSRAV
				case 33: case 35: case 36: case 37: case 38: case 39: // ADDU SUBU AND OR XOR NOR
				case 42: case 43: case 45: case 47: // SLT SLTU DADDU DSUBU
					return {Kind::Plain, {rs, rt}, rd};
				case 8:
					return {rs == 31 ? Kind::Return : Kind::Other, {31, 0}, 0};
				case 15: // SYNC
					return {Kind::Plain, {}, 0};
				default:
					return {};
			}
		case 1:
			if (rt <= 3) // BLTZ BGEZ BLTZL BGEZL
				return {Kind::Branch, {rs, 0}, 0, rt >= 2};
			return {};
		case 2:
			return {Kind::Jump};
		case 3:
			return {Kind::Call, {}, 31};
		case 4: case 5: case 20: case 21: // BEQ BNE BEQL BNEL
			return {Kind::Branch, {rs, rt}, 0, c.Op() >= 20};
		case 6: case 7: case 22: case 23: // BLEZ BGTZ BLEZL BGTZL
			return {rt == 0 ? Kind::Branch : Kind::Other, {rs, 0}, 0, c.Op() >= 20};
		case 9: case 10: case 11: case 12: case 13: case 14: case 25: // ADDIU SLTI SLTIU ANDI ORI XORI DADDIU
			return {Kind::Plain, {rs, 0}, rt};
		case 15: // LUI
			return {Kind::Plain, {}, rt};
		case 32: case 33: case 35: case 36: case 37: case 39: case 55: // LB LH LW LBU LHU LWU LD
			return {Kind::Plain, {rs, 0}, rt};
		default:
			return {};
	}
}

// One turn along one way through the code: what it read before writing it, and what it wrote.
struct Way
{
	u32 pc = 0;
	u32 reads = 0, writes = 0;
	u32 back = 0; // where the call being made returns to

	void Take(const Meaning& m)
	{
		reads |= (1u << m.reads[0] | 1u << m.reads[1]) & ~writes;
		writes |= 1u << m.write;
	}
};

// The ways are followed side by side, a stretch up to the next branch of each in turn, for the way back is mostly near.
bool Search(u32 start)
{
	std::array<Way, kMaxWays> ways;
	u32 count = 1, left = kMaxTurn;
	ways[0].pc = start;

	for (u32 next = 0; next < count; ++next)
	{
		Way way = ways[next];
		Meaning m;
		Code c;
		bool readable = false;
		for (;; way.pc += 4)
		{
			if (left-- == 0)
				return false;
			c.word = vtlb_ramRead<mem32_t>(way.pc, &readable);
			m = readable ? Decode(c) : Meaning{};
			way.Take(m);
			if (m.kind != Kind::Plain)
				break;
		}
		if (m.kind == Kind::Other)
			continue;
		const Meaning slot = Decode(Code{vtlb_ramRead<mem32_t>(way.pc + 4, &readable)});
		if (!readable)
			continue;

		const auto add = [&](Way w, u32 to, bool anywhere) {
			// Up is another loop, or this one with a lower block; a call and its return go anywhere.
			if (count < kMaxWays && (anywhere || to > w.pc))
			{
				w.pc = to;
				ways[count++] = w;
			}
		};
		if (m.kind == Kind::Branch && (m.likely || slot.kind == Kind::Plain))
		{
			Way straight = way;
			if (!m.likely)
				straight.Take(slot);
			add(straight, way.pc + 8, false);
		}
		if (slot.kind != Kind::Plain)
			continue;
		way.Take(slot);

		const u32 back = way.back;
		switch (m.kind)
		{
			case Kind::Return:
				way.back = 0;
				if (back == start && back != 0 && !(way.reads & way.writes & ~1u))
					return true;
				if (back > start)
					add(way, back, true);
				break;
			case Kind::Call:
				way.back = way.pc + 8;
				if (back == 0)
					add(way, c.Jump(way.pc), true);
				break;
			default:
			{
				const u32 to = m.kind == Kind::Jump ? c.Jump(way.pc) : c.Target(way.pc);
				if (to == start && back == 0)
				{
					if (!(way.reads & way.writes & ~1u))
						return true;
				}
				else
					add(way, to, false);
				break;
			}
		}
	}
	return false;
}

// How many of `words` words from `code` on are zero before the first other one? (Waits are made of hundreds of NOPs.)
u32 Nops(const u8* code, u32 words)
{
	u32 n = 0;
	for (; n + 16 <= words; n += 16)
	{
		const uint32x4x4_t v = vld1q_u32_x4(reinterpret_cast<const u32*>(code + n * 4));
		const uint32x4_t any = vorrq_u32(vorrq_u32(v.val[0], v.val[1]), vorrq_u32(v.val[2], v.val[3]));
		if (vmaxvq_u32(any) != 0)
			break;
	}
	for (u32 word; n < words; ++n)
	{
		std::memcpy(&word, code + n * 4, 4);
		if (word != 0)
			break;
	}
	return n;
}

// What a turn that changed nothing has looked at: its registers, its loads and its code. While all of that is the same, so is the turn.
struct Note
{
	static constexpr u32 kRegisters = 12, kLoads = 12, kPieces = 8, kWords = 128;

	bool valid;
	u8 registers, loads, pieces, words;
	u32 made, used; // a loop that always finds something new is not worth the notes
	u8 reg[kRegisters];
	u8 size[kLoads];
	u32 address[kLoads];
	struct { u32 pc, words; bool nops; } piece[kPieces]; // each on one page; NOPs are not in `code`
	u64 value[kRegisters];
	u64 loaded[kLoads];
	u32 code[kWords];

	void Begin()
	{
		valid = true;
		registers = loads = pieces = words = 0;
	}

	bool Worth() const { return made < 64 || used >= made; }

	void AddLoad(u32 from, u32 bytes, u64 raw)
	{
		if (loads == kLoads)
			valid = false;
		if (!valid)
			return;
		address[loads] = from;
		size[loads] = static_cast<u8>(bytes);
		loaded[loads++] = raw;
	}

	void AddCode(u32 pc, const void* from, u32 count)
	{
		const bool nops = count >= 8;
		if (!nops && words + count > kWords)
			valid = false;
		if (!valid)
			return;
		if (!nops && pieces && !piece[pieces - 1].nops && piece[pieces - 1].pc + piece[pieces - 1].words * 4 == pc && (pc & vtlb_private::VTLB_PAGE_MASK))
			piece[pieces - 1].words += count;
		else if (pieces == kPieces)
			valid = false;
		else
			piece[pieces++] = {pc, count, nops};
		if (nops)
			return;
		std::memcpy(&code[words], from, count * 4);
		words += static_cast<u8>(count);
	}

	void End(u32 touched)
	{
		if (static_cast<u32>(std::popcount(touched)) > kRegisters)
			valid = false;
		if (!valid)
			return;
		for (; touched; touched &= touched - 1)
		{
			const u32 i = std::countr_zero(touched);
			reg[registers] = static_cast<u8>(i);
			value[registers++] = cpuRegs.GPR.r[i].UD[0];
		}
		made++;
	}

	bool Holds() const
	{
		if (!valid)
			return false;
		for (u32 i = 0; i < registers && !WAITLOOP_BREAK(4); ++i)
		{
			if (cpuRegs.GPR.r[reg[i]].UD[0] != value[i])
				return false;
		}
		for (u32 i = 0; i < loads && !WAITLOOP_BREAK(3); ++i)
		{
			const auto vmv = vtlb_private::vtlbdata.vmap[address[i] >> vtlb_private::VTLB_PAGE_BITS];
			if (vmv.isHandler(address[i])) [[unlikely]]
				return false;
			const void* const at = reinterpret_cast<const void*>(vmv.assumePtr(address[i]));
			u64 now;
			switch (size[i])
			{
				case 1: now = *static_cast<const volatile u8*>(at); break;
				case 2: now = *static_cast<const volatile u16*>(at); break;
				case 4: now = *static_cast<const volatile u32*>(at); break;
				default: now = *static_cast<const volatile u64*>(at); break;
			}
			if (now != loaded[i])
				return false;
		}
		const u32* expected = code;
		for (u32 i = 0; i < pieces && !WAITLOOP_BREAK(5); ++i)
		{
			const auto vmv = vtlb_private::vtlbdata.vmap[piece[i].pc >> vtlb_private::VTLB_PAGE_BITS];
			if (vmv.isHandler(piece[i].pc)) [[unlikely]]
				return false;
			const u8* const at = reinterpret_cast<const u8*>(vmv.assumePtr(piece[i].pc));
			if (piece[i].nops)
			{
				if (Nops(at, piece[i].words) != piece[i].words)
					return false;
				continue;
			}
			if (std::memcmp(at, expected, piece[i].words * 4) != 0)
				return false;
			expected += piece[i].words;
		}
		return true;
	}
};

std::array<Note, kLoops> s_notes;

struct Turn
{
	u64 r[32];
	u32 pc;
	u32 touched = 0; // registers read or written, with a note only
	Note* note = nullptr;

	template <typename T>
	bool Load(u32 address, u64& value)
	{
		if (address & (sizeof(T) - 1))
			return false;
		bool readable = false;
		if constexpr (sizeof(T) == 8)
			value = vtlb_ramRead<mem64_t>(address, &readable);
		else if constexpr (sizeof(T) == 4)
			value = static_cast<u64>(static_cast<s64>(static_cast<T>(vtlb_ramRead<mem32_t>(address, &readable))));
		else if constexpr (sizeof(T) == 2)
			value = static_cast<u64>(static_cast<s64>(static_cast<T>(vtlb_ramRead<mem16_t>(address, &readable))));
		else
			value = static_cast<u64>(static_cast<s64>(static_cast<T>(vtlb_ramRead<mem8_t>(address, &readable))));
		if (note)
			note->AddLoad(address, sizeof(T), static_cast<std::make_unsigned_t<T>>(value));
		return readable;
	}

	static u64 Word(u64 value) { return static_cast<u64>(static_cast<s64>(static_cast<s32>(value))); }

	bool Plain(Code c)
	{
		const u64 s = r[c.Rs()], t = r[c.Rt()];
		const u32 sa = c.Sa();
		const u32 address = static_cast<u32>(s) + static_cast<u32>(c.Imm());
		u64 v = 0;
		u32 to = c.Rt();
		switch (c.Op())
		{
			case 0:
				to = c.Rd();
				switch (c.Fn())
				{
					case 0: v = Word(static_cast<u32>(t) << sa); break;
					case 2: v = Word(static_cast<u32>(t) >> sa); break;
					case 3: v = Word(static_cast<u64>(static_cast<s32>(t) >> sa)); break;
					case 4: v = Word(static_cast<u32>(t) << (s & 31)); break;
					case 6: v = Word(static_cast<u32>(t) >> (s & 31)); break;
					case 7: v = Word(static_cast<u64>(static_cast<s32>(t) >> (s & 31))); break;
					case 20: v = t << (s & 63); break;
					case 22: v = t >> (s & 63); break;
					case 23: v = static_cast<u64>(static_cast<s64>(t) >> (s & 63)); break;
					case 33: v = Word(s + t); break;
					case 35: v = Word(s - t); break;
					case 36: v = s & t; break;
					case 37: v = s | t; break;
					case 38: v = s ^ t; break;
					case 39: v = ~(s | t); break;
					case 42: v = static_cast<s64>(s) < static_cast<s64>(t); break;
					case 43: v = s < t; break;
					case 45: v = s + t; break;
					case 47: v = s - t; break;
					case 56: v = t << sa; break;
					case 58: v = t >> sa; break;
					case 59: v = static_cast<u64>(static_cast<s64>(t) >> sa); break;
					case 60: v = t << (sa + 32); break;
					case 62: v = t >> (sa + 32); break;
					case 63: v = static_cast<u64>(static_cast<s64>(t) >> (sa + 32)); break;
					default: to = 0; break; // SYNC
				}
				break;
			case 9: v = Word(s + static_cast<u64>(c.Imm())); break;
			case 10: v = static_cast<s64>(s) < c.Imm(); break;
			case 11: v = s < static_cast<u64>(c.Imm()); break;
			case 12: v = s & (c.word & 0xffff); break;
			case 13: v = s | (c.word & 0xffff); break;
			case 14: v = s ^ (c.word & 0xffff); break;
			case 15: v = Word(static_cast<u64>(c.word) << 16); break;
			case 25: v = s + static_cast<u64>(c.Imm()); break;
			case 32: if (!Load<s8>(address, v)) return false; break;
			case 33: if (!Load<s16>(address, v)) return false; break;
			case 35: if (!Load<s32>(address, v)) return false; break;
			case 36: if (!Load<u8>(address, v)) return false; break;
			case 37: if (!Load<u16>(address, v)) return false; break;
			case 39: if (!Load<u32>(address, v)) return false; break;
			case 55: if (!Load<u64>(address, v)) return false; break;
			default: return false;
		}
		r[to] = v;
		r[0] = 0;
		return true;
	}

	bool Jumps(Code c) const
	{
		const s64 s = static_cast<s64>(r[c.Rs()]);
		switch (c.Op())
		{
			case 1: return (c.Rt() & 1) ? s >= 0 : s < 0;
			case 4: case 20: return r[c.Rs()] == r[c.Rt()];
			case 5: case 21: return r[c.Rs()] != r[c.Rt()];
			case 6: case 22: return s <= 0;
			default: return s > 0;
		}
	}

	void Touch(const Meaning& m) { touched |= 1u << m.reads[0] | 1u << m.reads[1] | 1u << m.write; }

	// Until the code is back at `start`. False if it does something a wait loop may not, or not in time.
	bool Run(u32 start)
	{
		pc = start;
		for (u32 left = kMaxTurn; left != 0; --left)
		{
			const auto vmv = vtlb_private::vtlbdata.vmap[pc >> vtlb_private::VTLB_PAGE_BITS];
			if (vmv.isHandler(pc) || (pc & 3))
				return false;
			const u8* const code = reinterpret_cast<const u8*>(vmv.assumePtr(pc));
			const u32 words = (vtlb_private::VTLB_PAGE_SIZE - (pc & vtlb_private::VTLB_PAGE_MASK)) / 4;
			Code c;
			std::memcpy(&c.word, code, 4);
			if (c.word == 0) // alignment and waits are long runs of NOPs
			{
				const u32 n = Nops(code, words);
				if (note)
					note->AddCode(pc, code, n);
				pc += n * 4;
				if (start > pc - n * 4 && start <= pc)
					return true;
				continue;
			}
			const Meaning m = Decode(c);
			if (m.kind == Kind::Other)
				return false;
			if (note)
			{
				note->AddCode(pc, code, 1);
				Touch(m);
			}
			if (m.kind == Kind::Plain)
			{
				if (!Plain(c))
					return false;
				pc += 4;
			}
			else
			{
				const bool jumps = m.kind != Kind::Branch || Jumps(c);
				const u32 to = m.kind == Kind::Branch ? c.Target(pc) : m.kind == Kind::Return ? static_cast<u32>(r[31]) :
				                                                                                c.Jump(pc);
				if (jumps || !m.likely)
				{
					if (m.kind == Kind::Call)
						r[31] = pc + 8;
					bool readable = false;
					const Code slot{vtlb_ramRead<mem32_t>(pc + 4, &readable)};
					const Meaning s = Decode(slot);
					if (!readable || s.kind != Kind::Plain || !Plain(slot))
						return false;
					if (note)
					{
						note->AddCode(pc + 4, &slot.word, 1);
						Touch(s);
					}
				}
				pc = jumps ? to : pc + 8;
			}
			if (pc == start)
				return true;
		}
		return false;
	}
};
} // namespace

bool recIsWaitLoop(u32 start)
{
	return Search(start);
}

EeWaitLoop* recNewWaitLoop(u32 start)
{
	if (s_loopCount == s_loops.size())
		return nullptr;
	EeWaitLoop& loop = s_loops[s_loopCount++];
	loop = {0, start, 0};
	Note& note = s_notes[&loop - s_loops.data()];
	note.valid = false;
	note.made = note.used = 0;
	return &loop;
}

void recForgetWaitLoops()
{
	s_loopCount = 0;
}

extern "C" u32 recTurnOfWaitLoop(EeWaitLoop* loop)
{
	Note& note = s_notes[loop - s_loops.data()];
	if (note.Holds())
	{
		note.used++;
		loop->misses = 0;
		loop->pause = 0;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_skipped++;
		s_known++;
#endif
		return 1;
	}

	Turn turn;
	for (u32 i = 0; i < 32; ++i)
		turn.r[i] = cpuRegs.GPR.r[i].UD[0];
	note.valid = false;
	if (note.Worth() && !WAITLOOP_BREAK(6))
	{
		turn.note = &note;
		note.Begin();
	}

	bool same = turn.Run(loop->start) || WAITLOOP_BREAK(2);
	for (u32 i = 1; i < 32 && same && !WAITLOOP_BREAK(1); ++i)
		same = turn.r[i] == cpuRegs.GPR.r[i].UD[0];

	if (same)
	{
		loop->misses = 0;
		loop->pause = 0;
		if (turn.note)
			note.End(turn.touched & ~1u);
	}
	else // the first turn after a change always misses; a loop that keeps missing does other work
	{
		loop->misses++;
		loop->pause = loop->misses < 8 ? 0 : loop->misses < 64 ? 16 : 1024;
	}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	(same ? s_skipped : s_missed)++;
#endif
	if (!same)
		note.valid = false;
	return same;
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
// 1: does not look at the registers, 2: takes a turn that leaves the loop for one that comes back,
// 3: a note without its loads, 4: without its registers, 5: without its code, 6: no notes.
extern "C" void EmuCoreXOracleSetWaitLoopBreak(int rule)
{
	s_break = rule;
}

extern "C" void EmuCoreXOracleTakeWaitLoopCounts(u64* skipped, u64* missed)
{
	*skipped = std::exchange(s_skipped, 0);
	*missed = std::exchange(s_missed, 0);
}

extern "C" u64 EmuCoreXOracleTakeWaitLoopNotes()
{
	return std::exchange(s_known, 0);
}

// A turn from `start` with the given registers, which it changes. False if it does not come back.
extern "C" bool EmuCoreXOracleTurnOfWaitLoop(u32 start, u64* regs)
{
	Turn turn;
	std::memcpy(turn.r, regs, sizeof(turn.r));
	const bool back = turn.Run(start);
	std::memcpy(regs, turn.r, sizeof(turn.r));
	return back;
}
#endif
