// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite spu2-wait: the counter event that waits for several samples (SPU2waitTicks) against the event of every sample.
// A random program of the IOP writes and reads the sound registers, starts transfers and streams, sets its counters and
// watches the interrupts. What it reads, when each interrupt comes, the sound and the state at the end have to be the same.

extern bool has_to_call_irq_dma[2];

namespace spu2wait
{
struct Rand
{
	u32 state;
	u32 operator()(u32 n)
	{
		state ^= state << 13; state ^= state >> 17; state ^= state << 5;
		return state % n;
	}
};

struct Result
{
	std::vector<u64> seen; // (cycle << 32 | what) of everything the program can notice
	std::vector<StereoOut32> sound;
	std::vector<u8> state;
	u32 updates = 0, interrupts = 0, idle = 0;
	bool operator==(const Result& o) const
	{
		return seen == o.seen && state == o.state && sound.size() == o.sound.size() &&
			   !std::memcmp(sound.data(), o.sound.data(), sound.size() * sizeof(StereoOut32));
	}
};

static void Access(Rand& r, Result& result, bool irq)
{
	const auto see = [&](u32 what) { result.seen.push_back((static_cast<u64>(psxRegs.cycle) << 32) | what); };
	const u32 core = r(2), base = 0x1f900000 + core * 0x400, voice = r(24);
	switch (r(20))
	{
		case 0: SPU2write(base + 0x1A0 + r(2) * 2, static_cast<u16>(r(0x10000))); break; // KON
		case 1: SPU2write(base + 0x1A4 + r(2) * 2, static_cast<u16>(r(0x10000) & r(0x10000))); break; // KOFF
		case 2: case 3: SPU2write(base + voice * 0x10 + r(5) * 2, static_cast<u16>(r(0x8000))); break;
		case 4: see(SPU2read(base + voice * 0x10 + 0xA)); break; // ENVX
		case 5: see(SPU2read(base + 0x340 + r(3) * 2)); break; // ENDX, STATX
		case 6: see(SPU2read(base + 0x1C0 + voice * 12 + 8 + r(2) * 2)); break; // NAX
		case 7: // the voice's start
			SPU2write(base + 0x1C0 + voice * 12, static_cast<u16>(r(4)));
			SPU2write(base + 0x1C2 + voice * 12, static_cast<u16>(0x3000 + r(0x8000)) & ~7);
			break;
		case 8: case 9: // a transfer
		case 10: case 11: case 12:
		{
			u32& chcr = core ? HW_DMA7_CHCR : HW_DMA4_CHCR;
			if (chcr & 0x01000000)
			{
				see(core ? HW_DMA7_MADR : HW_DMA4_MADR);
				break;
			}
			const bool stream = r(3) != 0;
			SPU2write(base + 0x1B0, stream ? static_cast<u16>(core + 1) : 0);
			if (!stream)
			{
				SPU2write(base + 0x1A8, static_cast<u16>(4 + r(8)));
				SPU2write(base + 0x1AA, 0);
			}
			chcr |= 0x01000000;
			const u32 words = 0x200 * (1 + r(stream ? 4 : 2));
			u16* const from = reinterpret_cast<u16*>(iopMem->Main + 0x10000 + r(64) * 0x1000);
			if (core)
				SPU2writeDMA7Mem(from, words);
			else
				SPU2writeDMA4Mem(from, words);
			break;
		}
		case 13: case 14: see(core ? HW_DMA7_MADR : HW_DMA4_MADR); break;
		case 15: // a counter with an interrupt, pulsed or toggled
		{
			// (hblanks are not counted here, so of 0, 1 and 3 only the first gets its other source)
			const int c = r(6);
			const u32 rate = c == 0 ? r(2) << 8 : c == 2 ? r(2) << 9 : c > 3 ? r(4) << 13 : 0;
			const u32 mode = 0x10 | (r(2) << 3) | (r(2) << 6) | (r(2) << 7) | rate;
			const u32 target = 100 + r(20000);
			if (c < 3)
			{
				psxRcntWmode16(c, mode & ~7u);
				psxRcntWtarget16(c, target);
			}
			else
			{
				psxRcntWmode32(c, mode & ~7u);
				psxRcntWtarget32(c, target);
			}
			break;
		}
		case 16: see(psxRcntRcount32(3 + r(3))); break;
		case 17:
			if (irq)
			{
				SPU2write(base + 0x19C, static_cast<u16>(r(4)));
				SPU2write(base + 0x19E, static_cast<u16>(r(0x10000)));
				SPU2write(base + 0x19A, static_cast<u16>(0xC000 | (r(2) << 6) | (r(64) << 8)));
			}
			break;
		case 18: see(psxRcntRcount16(r(3))); break;
		default: see(SPU2read(base + 0x1AC)); break;
	}
}

// (idle: the thread of the IOP, which mixes what waits at times of its own)
static Result Run(u32 seed, int rule, bool idle = false)
{
	SPU2::SetIdleMixing(idle);
	Rand when{seed * 97u | 1u};
	const u32 often = 1 + when(60);
	Rand r{seed * 2654435761u | 1u};
	for (int i = 0; i < 8; i++) r(2);
	Result result;
	const bool irq = r(4) == 0;
	const u32 busy = 1 + r(40); // how seldom the program touches the hardware
	std::memset(static_cast<void*>(Cores), 0, sizeof(Cores)); // (Init leaves a part of it)
	SPU2::InternalReset(false);
	for (u32 a = 0; a < 0x100000; a++)
		_spu2mem[a] = static_cast<s16>((a & 7) ? r(0x10000) : (r(5) << 4) | r(13) | (r(12) ? 0 : r(2) ? 0x300 : 0x100));
	for (u32 i = 0; i < 0x20000; i++)
		reinterpret_cast<u16*>(iopMem->Main + 0x10000)[i] = static_cast<u16>(r(0x10000));
	std::memset(&psxRegs, 0, sizeof(psxRegs));
	std::memset(iopHw, 0, 0x10000);
	std::memset(pcm_cache_data, 0, sizeof(pcm_cache_data));
	has_to_call_irq_dma[0] = has_to_call_irq_dma[1] = false;
	Cycles = 0;
	OutPos = 0;
	PlayMode = 0;
	psxRegs.cycle = 100000 + r(5000);
	lClocks = psxRegs.cycle;
	psxRcntInit();
	for (u32 core = 0; core < 2; core++)
	{
		const u32 base = 0x1f900000 + core * 0x400;
		SPU2write(base + 0x19A, 0xC000);
		SPU2write(0x1f900760 + core * 0x28, 0x3fff);
		SPU2write(0x1f900762 + core * 0x28, 0x3fff);
		SPU2write(0x1f90076C + core * 0x28, 0x7fff);
		SPU2write(0x1f90076E + core * 0x28, 0x7fff);
		SPU2write(base + 0x198, 0xfff);
		for (u32 reg = 0x188; reg < 0x18C; reg += 2) SPU2write(base + reg, 0xffff);
		for (u32 v = 0; v < 24; v++)
		{
			SPU2write(base + v * 0x10, 0x1000);
			SPU2write(base + v * 0x10 + 2, 0x1000);
			SPU2write(base + v * 0x10 + 4, static_cast<u16>(0x400 + r(0x2000)));
			SPU2write(base + v * 0x10 + 6, static_cast<u16>(r(0x4000)));
			SPU2write(base + v * 0x10 + 8, static_cast<u16>(r(0x10000)));
			SPU2write(base + 0x1C0 + v * 12, static_cast<u16>(r(4)));
			SPU2write(base + 0x1C2 + v * 12, static_cast<u16>((0x3000 + r(0x8000)) & ~7));
		}
	}
	g_spu2TestOutput = &result.sound;
	g_spu2WaitRule = rule;
	u32 last_interrupts = 0, last_chcr = 0;
	const u32 end = psxRegs.cycle + 768 * 700;
	while (static_cast<s32>(end - psxRegs.cycle) > 0)
	{
		psxRegs.cycle += 1 + r(200);
		if (static_cast<s32>(psxRegs.cycle - psxNextStartCounter) >= psxNextDeltaCounter)
		{
			psxRcntUpdate();
			result.updates++;
		}
		const u32 interrupts = psxHu32(0x1070);
		const u32 chcr = ((HW_DMA4_CHCR >> 24) & 1) | ((HW_DMA7_CHCR >> 23) & 2);
		if (interrupts != last_interrupts || chcr != last_chcr)
		{
			result.seen.push_back((static_cast<u64>(psxRegs.cycle) << 32) | (interrupts & 0xffffff) | (chcr << 28));
			result.interrupts++;
			if (r(3) == 0) psxHu32(0x1070) = 0;
			last_interrupts = psxHu32(0x1070);
			last_chcr = chcr;
		}
		// Between two slices, which end with the events that are due.
		if (idle && when(often) == 0)
			for (u32 n = when(6); n; n--)
				if (SPU2::MixIdle(8u << when(3)))
					result.idle++;
		if (r(busy) == 0)
			Access(r, result, irq);
	}
	SPU2async();
	const auto add = [&](const void* data, size_t size) {
		result.state.insert(result.state.end(), static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
	};
	add(Cores, sizeof(Cores));
	add(_spu2mem, sizeof(_spu2mem[0]) * 0x100000);
	add(&OutPos, sizeof(OutPos));
	add(&lClocks, sizeof(lClocks));
	g_spu2TestOutput = nullptr;
	g_spu2WaitRule = 0;
	SPU2::SetIdleMixing(false);
	return result;
}
} // namespace spu2wait

extern "C" void EmuCoreXOracleTestSpu2Wait(void (*check)(bool, const char*))
{
	using namespace spu2wait;
	const auto count_env = std::getenv("SPU2_COUNT"), seed_env = std::getenv("SPU2_SEED");
	const u32 count = count_env ? std::atoi(count_env) : 200, from = seed_env ? std::atoi(seed_env) : 1;
	check(Run(from, 1) == Run(from, 1), "a program does the same every time");
	u32 wrong = 0, wrong_idle = 0, idle = 0, updates[3] = {}, interrupts = 0;
	const auto same_reads = [](const Result& a, const Result& b) { return a.seen == b.seen; };
	for (u32 seed = from; seed < from + count; seed++)
	{
		const Result one = Run(seed, 1), wait = Run(seed, 0);
		updates[0] += one.updates;
		updates[1] += wait.updates;
		interrupts += one.interrupts;
		const Result lazy = Run(seed, 0, true);
		updates[2] += lazy.updates;
		idle += lazy.idle;
		if (!(one == lazy) && wrong_idle++ < 8)
			std::printf("WAIT seed %u: idle mixing differs, seen %d state %d sound %zu/%zu\n", seed, one.seen == lazy.seen, one.state == lazy.state, one.sound.size(), lazy.sound.size());
		if (one == wait || wrong++ >= 8)
			continue;
		size_t at = 0, state = 0, sound = 0;
		while (at < one.seen.size() && at < wait.seen.size() && one.seen[at] == wait.seen[at]) at++;
		while (state < one.state.size() && one.state[state] == wait.state[state]) state++;
		while (sound < one.sound.size() && sound < wait.sound.size() && one.sound[sound].Left == wait.sound[sound].Left && one.sound[sound].Right == wait.sound[sound].Right) sound++;
		std::printf("WAIT seed %u: seen %zu of %zu/%zu", seed, at, one.seen.size(), wait.seen.size());
		if (at < one.seen.size() && at < wait.seen.size())
			std::printf(" (cycle %llu: %llx / cycle %llu: %llx)", one.seen[at] >> 32, one.seen[at] & 0xffffffff, wait.seen[at] >> 32, wait.seen[at] & 0xffffffff);
		std::printf(" sound %zu of %zu/%zu, state byte %zu of %zu (a core is %zu)\n", sound, one.sound.size(), wait.sound.size(), state, one.state.size(), sizeof(V_Core));
	}
	std::printf("WAIT programs=%u wrong=%u updates %u -> %u, interrupts=%u; idle: wrong=%u updates %u, %u pieces\n", count, wrong, updates[0], updates[1], interrupts, wrong_idle, updates[2], idle);
	check(wrong_idle == 0, "a program of the IOP does not notice that the sound is mixed at idle times");
	check(idle > count * 5 && updates[2] < updates[1], "the sound is mixed at idle times");
	check(wrong == 0, "a program of the IOP does not notice the waiting");
	check(updates[1] < updates[0] * 3 / 4, "the updates of the counters are fewer");
	check(interrupts > count * 10, "the programs get interrupts");
	for (int rule = 2; rule <= 3; rule++)
	{
		u32 seen = 0;
		for (u32 seed = from; seed < from + count && !seen; seed++)
			if (!same_reads(Run(seed, 1), Run(seed, rule))) seen = seed;
		std::printf("WAIT without rule %d: noticed by program %u\n", rule, seen);
		check(seen != 0, "the programs notice the rule left out");
	}
	// P-5: multiple KON/KOFF writes within one 768-cycle tick must accumulate instead of overwriting.
	{
		for (int c = 0; c < 2; c++)
		{
			Cores[c].KeyOn = 0;
			Cores[c].KeyOff = 0;
			const u32 base = c == 0 ? 0x1a0 : 0x5a0;
			SPU2_FastWrite(base + 0, 0x0003); // voices 0,1 ON
			SPU2_FastWrite(base + 0, 0x000c); // voices 2,3 ON
			SPU2_FastWrite(base + 2, 0x0001); // voice 16 ON
			SPU2_FastWrite(base + 2, 0x0002); // voice 17 ON
			check(Cores[c].KeyOn == 0x0003000fu, "P-5 KON writes accumulate across both halves within a tick");
			SPU2_FastWrite(base + 4, 0x0005); // voices 0,2 OFF
			SPU2_FastWrite(base + 4, 0x0010); // voice 4 OFF
			SPU2_FastWrite(base + 6, 0x0004); // voice 18 OFF
			SPU2_FastWrite(base + 6, 0x0008); // voice 19 OFF
			check(Cores[c].KeyOff == 0x000c0015u, "P-5 KOFF writes accumulate across both halves within a tick");
			Cores[c].KeyOn = 0;
			Cores[c].KeyOff = 0;
		}
	}
}
