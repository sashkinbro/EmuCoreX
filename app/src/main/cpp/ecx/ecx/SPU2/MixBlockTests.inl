// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite spu2-block: the samples made as a block (spu2MixBlock) against the same samples made one by one: random voices, envelopes,
// slides, loops, noise, modulation, effects and streams, with keys and registers changing between the calls. After every call the
// cores, the sound memory, the positions and what goes to the speakers are the same bit for bit. Then with a rule left out.

namespace spu2block
{
struct Rand
{
	u32 state;
	u32 operator()(u32 n)
	{
		state ^= state << 13; state ^= state >> 17; state ^= state << 5;
		return state % n;
	}
	bool one(u32 n) { return (*this)(n) == 0; }
	s32 volume() { return static_cast<s16>((*this)(0x10000)); }
};

static u16 s_stream[2][0x4000];

static void FillMemory(Rand& r)
{
	for (u32 a = 0; a < 0x100000; a += 8)
	{
		// Mostly short sounds: an end every dozen of blocks, now and then with a loop.
		const u32 flags = r.one(12) ? (r(2) ? 3 : 1) | (r.one(4) ? 4 : 0) : r.one(9) ? 4 : r.one(20) ? 2 : 0;
		_spu2mem[a] = static_cast<s16>((flags << 8) | (r(5) << 4) | r(13));
		for (u32 i = 1; i < 8; i++)
			_spu2mem[a + i] = static_cast<s16>(r(0x10000));
	}
	for (auto& core : s_stream)
		for (u16& v : core)
			v = static_cast<u16>(r(0x10000));
}

static u32 Address(Rand& r, bool wild)
{
	return (wild && r.one(3) ? r(0x2800) : 0x3000 + r(0x40000)) & ~7u;
}

static void ChangeVoice(Rand& r, V_Voice& vc, bool wild, bool effects)
{
	switch (r(4))
	{
		case 0: vc.Pitch = static_cast<u16>(r(0x4000)); break;
		case 1: vc.Pitch = static_cast<u16>(0x400 + r(0x1000)); break;
		case 2: vc.Pitch = r(2) ? 0 : 0x1000; break;
		default: vc.Pitch = static_cast<u16>(r(0x10000)); break;
	}
	vc.ADSR.reg32 = r(0x10000) | (r(0x10000) << 16);
	if (r(2)) // the fast ones, or nothing would happen within the test
	{
		vc.ADSR.AttackShift = r(14);
		vc.ADSR.DecayShift = r(12);
		vc.ADSR.SustainShift = r(16);
		vc.ADSR.ReleaseShift = r(14);
	}
	vc.ADSR.UpdateCache();
	for (V_VolumeSlide* const v : {&vc.Volume.Left, &vc.Volume.Right})
		v->RegSet(static_cast<u16>(r.one(6) ? 0x8000 | r(0x8000) : r(0x8000)));
	vc.StartA = Address(r, wild);
	if (effects && r.one(5))
		vc.StartA = 0xE0000 + (r(0x8000) & ~7u);
	if (r.one(3))
	{
		vc.LoopStartA = Address(r, wild);
		vc.LoopMode = 1;
	}
	vc.Noise = r.one(12);
	vc.Modulated = r.one(8);
}

static void Setup(Rand& r, bool wild, bool effects)
{
	for (int c = 0; c < 2; c++)
	{
		V_Core& core = Cores[c];
		std::memset(static_cast<void*>(&core), 0, sizeof(core));
		core.Init(c);
		core.MasterVol = V_VolumeSlideLR(static_cast<s16>(r(0x4000)), static_cast<s32>(r(0x8000)));
		if (r.one(4))
			core.MasterVol.Left.RegSet(static_cast<u16>(0x8000 | r(0x8000)));
		core.ExtVol = V_VolumeLR(r.volume());
		core.InpVol = V_VolumeLR(r.volume());
		core.FxVol = V_VolumeLR(r.volume());
		for (s32* const gate : {&core.DryGate.InpL, &core.DryGate.SndR, &core.DryGate.ExtL, &core.WetGate.SndL, &core.WetGate.InpR, &core.WetGate.ExtR})
			*gate = r(3) ? -1 : 0;
		core.NoiseClk = static_cast<u8>(r(64));
		core.Mute = r.one(10);
		core.FxEnable = effects && r(3);
		core.EffectsStartA = effects ? 0xE0000 : 0xF0000 + c * 0x8000;
		core.EffectsEndA = effects ? 0xEFFFF : core.EffectsStartA + 0x7fff;
		for (u32* field = &core.Revb.SAME_L_SRC; field <= &core.Revb.DIFF_R_DST; field++) *field = r(0x4000);
		for (u32* field = &core.Revb.COMB1_L_SRC; field <= &core.Revb.COMB4_R_SRC; field++) *field = r(0x4000);
		for (u32* field = &core.Revb.APF1_L_DST; field <= &core.Revb.APF2_R_DST; field++) *field = 0x1000 + r(0x4000);
		core.Revb.APF1_SIZE = r(0x800); core.Revb.APF2_SIZE = r(0x800);
		for (s16* const v : {&core.Revb.IN_COEF_L, &core.Revb.IN_COEF_R, &core.Revb.APF1_VOL, &core.Revb.APF2_VOL, &core.Revb.IIR_VOL,
				 &core.Revb.WALL_VOL, &core.Revb.COMB1_VOL, &core.Revb.COMB2_VOL, &core.Revb.COMB3_VOL, &core.Revb.COMB4_VOL})
			*v = static_cast<s16>(r.volume());
		for (uint v = 0; v < V_Core::NumVoices; v++)
		{
			ChangeVoice(r, core.Voices[v], wild, effects);
			core.Voices[v].LoopStartA = core.Voices[v].StartA;
			for (s32* const gate : {&core.VoiceGates[v].DryL, &core.VoiceGates[v].DryR, &core.VoiceGates[v].WetL, &core.VoiceGates[v].WetR})
				*gate = r(4) ? -1 : 0;
		}
		core.KeyOn = r(0x1000000);
	}
}

static void Change(Rand& r, bool wild, bool effects, bool irq)
{
	V_Core& core = Cores[r(2)];
	switch (r(8))
	{
		case 0: core.KeyOn = r(0x1000000) & r(0x1000000); break;
		case 1: core.KeyOff = r(0x1000000) & r(0x1000000); break;
		case 2: case 3: ChangeVoice(r, core.Voices[r(24)], wild, effects); break;
		case 4: // a stream
			core.AutoDMACtrl = static_cast<u16>(core.Index + 1);
			core.InputPosWrite = r(2) ? 0 : 0x100;
			core.DMAPtr = s_stream[core.Index];
			core.InputDataProgress = 0;
			core.InputDataLeft = 0x100 * (1 + r(16));
			core.AdmaInProgress = true;
			break;
		case 5:
			if (irq)
			{
				core.IRQEnable = r(2);
				core.IRQA = r(3) ? core.Voices[r(24)].NextA + r(64) : 0x400 + r(0x2000);
				Spdif.Info = 0;
			}
			break;
		default: break;
	}
}

// Runs a program of random calls, one state and one sum of the samples after each.
static std::vector<u64> Run(u32 seed, int rule, std::vector<StereoOut32>& sound, u32& blocks, u32 calls = 60)
{
	Rand r{seed * 2654435761u | 1u};
	for (int i = 0; i < 8; i++) r(2);
	const bool wild = r.one(3), effects = r(2), irq = r.one(3);
	EmuConfig.SPU2.InterpolationMode = static_cast<EcxConfig::SPU2Options::SPU2InterpolationMode>(r.one(3) ? r(4) : static_cast<u32>(EcxConfig::SPU2Options::SPU2InterpolationMode::Gaussian));
	EmuConfig.SPU2.LightweightMode = r.one(8);
	std::memset(pcm_cache_data, 0, sizeof(pcm_cache_data));
	std::memset(s_voice_block, 0, sizeof(s_voice_block));
	std::memset(&Spdif, 0, sizeof(Spdif));
	FillMemory(r);
	Setup(r, wild, effects);
	Cycles = r(1000);
	OutPos = static_cast<u16>(r(0x200));
	PlayMode = r.one(12) ? 2 : 0;
	psxRegs.cycle = 1000000;
	lClocks = psxRegs.cycle;
	sound.clear();
	g_spu2TestOutput = &sound;
	s_block_break = rule;
	s_blocks_made = 0;
	std::vector<u64> sums;
	for (u32 step = 0; step < calls; step++)
	{
		if (r(3)) Change(r, wild, effects, irq);
		psxRegs.cycle += r(4) ? 768 * (1 + r(40)) + r(768) : r(1600);
		TimeUpdate(psxRegs.cycle);
		u64 sum = 1469598103934665603ull;
		const auto add = [&](const void* data, size_t size) {
			const u64* p = static_cast<const u64*>(data);
			for (size_t i = 0; i < size / 8; i++) sum = (sum ^ p[i]) * 1099511628211ull + (sum >> 47);
		};
		add(Cores, sizeof(Cores));
		add(_spu2mem, step % 10 == 9 ? sizeof(_spu2mem) : 0x5000);
		const u64 rest[4] = {OutPos, Cycles, Spdif.Info, lClocks};
		add(rest, sizeof(rest));
		add(sound.data(), sound.size() * sizeof(StereoOut32) / 8 * 8);
		sums.push_back(sum);
	}
	blocks = s_blocks_made;
	s_block_break = 0;
	g_spu2TestOutput = nullptr;
	return sums;
}
// Which fields two ways of making the same samples leave different.
static void Explain(u32 seed, u32 calls)
{
	std::vector<StereoOut32> sound;
	u32 blocks;
	static std::array<u8, sizeof(Cores)> cores;
	static std::vector<s16> memory;
	Run(seed, -1, sound, blocks, calls);
	std::memcpy(cores.data(), Cores, sizeof(Cores));
	memory.assign(std::begin(_spu2mem), std::end(_spu2mem));
	Run(seed, 0, sound, blocks, calls);
	const V_Core* const one = reinterpret_cast<const V_Core*>(cores.data());
	for (int c = 0; c < 2; c++)
		for (uint v = 0; v < V_Core::NumVoices; v++)
		{
			const V_Voice &a = one[c].Voices[v], &b = Cores[c].Voices[v];
			if (std::memcmp(&a, &b, sizeof(a)))
				std::printf("  voice %d.%u: phase %u/%u value %x/%x counter %x/%x next %x/%x loop %x/%x sp %x/%x read %u/%u write %u/%u out %d/%d prev %d/%d flags %x/%x buffer %d vol %x/%x pitch %x\n", c, v,
					a.ADSR.Phase, b.ADSR.Phase, a.ADSR.Value, b.ADSR.Value, a.ADSR.Counter, b.ADSR.Counter, a.NextA, b.NextA, a.LoopStartA, b.LoopStartA, a.SP, b.SP,
					a.DecPosRead, b.DecPosRead, a.DecPosWrite, b.DecPosWrite, a.OutX, b.OutX, a.Prev1, b.Prev1, a.LoopFlags, b.LoopFlags,
					a.SBuffer == b.SBuffer, a.Volume.Left.Value, b.Volume.Left.Value, a.Pitch);
		}
	const auto mark = [&](const char* name, const void* x, size_t size) {
		const size_t offset = static_cast<const u8*>(x) - reinterpret_cast<const u8*>(Cores);
		if (std::memcmp(cores.data() + offset, x, size))
			std::printf("  %s\n", name);
	};
	for (V_Core& core : Cores)
	{
		mark("gates", core.VoiceGates, sizeof(core.VoiceGates));
		mark("master volume", &core.MasterVol, sizeof(core.MasterVol));
		mark("noise", &core.NoiseCnt, 8);
		mark("stream", &core.InputDataLeft, 16);
		mark("effect samples in", core.RevbDownBuf, sizeof(core.RevbDownBuf));
		mark("effect samples out", core.RevbUpBuf, sizeof(core.RevbUpBuf));
		mark("registers", &core.Regs, sizeof(core.Regs));
	}
	std::printf("  play mode %d mute %d/%d effects %d/%d light %d interpolation %d\n", PlayMode, Cores[0].Mute, Cores[1].Mute, Cores[0].FxEnable, Cores[1].FxEnable,
		EmuConfig.SPU2.LightweightMode, static_cast<int>(EmuConfig.SPU2.InterpolationMode));
	u32 shown = 0;
	for (u32 a = 0; a < memory.size() && shown < 4; a++)
		if (memory[a] != _spu2mem[a] && ++shown)
			std::printf("  memory %05x: %d/%d\n", a, memory[a], _spu2mem[a]);
}

static void Prepare()
{
	::spu2Mix = MULTI_ISA_SELECT(spu2Mix);
	::spu2MixBlock = MULTI_ISA_SELECT(spu2MixBlock);
	::ReverbUpsample = MULTI_ISA_SELECT(ReverbUpsample);
	::ReverbDownsample = MULTI_ISA_SELECT(ReverbDownsample);
}
} // namespace spu2block

extern "C" void EmuCoreXOracleTestSpu2Block(void (*check)(bool, const char*))
{
	using namespace spu2block;
	Prepare();
	const auto count_env = std::getenv("SPU2_COUNT"), seed_env = std::getenv("SPU2_SEED");
	const u32 count = count_env ? std::atoi(count_env) : 300, from = seed_env ? std::atoi(seed_env) : 1;
	std::vector<StereoOut32> one, block;
	u32 wrong = 0, blocks = 0, loud = 0, samples = 0;
	std::vector<std::vector<u64>> expected;
	for (u32 seed = from; seed < from + count; seed++)
	{
		u32 none, made;
		expected.push_back(Run(seed, -1, one, none));
		const std::vector<u64> got = Run(seed, 0, block, made);
		blocks += made;
		samples += static_cast<u32>(one.size());
		for (const StereoOut32& s : one) loud += s.Left != 0;
		if (got != expected.back() && wrong++ < 8)
		{
			u32 step = 0, at = 0;
			while (step < got.size() && got[step] == expected.back()[step]) step++;
			while (at < one.size() && at < block.size() && one[at].Left == block[at].Left && one[at].Right == block[at].Right) at++;
			std::printf("SPU2 seed %u differs after call %u, the sound from sample %u of %zu/%zu\n", seed, step, at, one.size(), block.size());
			Explain(seed, step + 1);
		}
	}
	std::printf("SPU2 programs=%u wrong=%u samples=%u with sound=%u blocks=%u\n", count, wrong, samples, loud, blocks);
	check(wrong == 0, "blocks of samples leave what single samples leave");
	check(blocks > count * 10, "most of the samples are made in blocks");
	check(loud > samples / 4, "the programs are heard");
	static constexpr const char* kRules[] = {"the envelope up to the end of a sound", "the areas of the effects", "the mixer's own memory",
		"modulation", "the noise of each sample", "interrupts"};
	for (int rule = 1; rule <= 6; rule++)
	{
		u32 seen = 0;
		for (u32 seed = from; seed < from + count && !seen; seed++)
		{
			u32 made;
			if (Run(seed, rule, block, made) != expected[seed - from]) seen = seed;
		}
		std::printf("SPU2 without %s: noticed by program %u\n", kRules[rule - 1], seen);
		check(seen != 0, "the programs notice the rule left out");
	}
}

extern "C" void EmuCoreXOracleBenchSpu2Block()
{
	using namespace spu2block;
	Prepare();
	for (const u32 step : {1u, 8u, 16u, 32u})
		for (const int rule : {-1, 0})
		{
			Rand r{77};
			EmuConfig.SPU2.InterpolationMode = EcxConfig::SPU2Options::SPU2InterpolationMode::Gaussian;
			EmuConfig.SPU2.LightweightMode = false;
			FillMemory(r);
			for (u32 a = 0x2800; a < 0x100000; a += 8) // long loops, 32 of 48 voices heard
				_spu2mem[a] = static_cast<s16>((_spu2mem[a] & 0xff) | ((a & 0x7f8) == 0x7f8 ? 0x300 : 0));
			Setup(r, false, true);
			for (V_Core& core : Cores)
				for (uint v = 0; v < V_Core::NumVoices; v++)
				{
					V_Voice& vc = core.Voices[v];
					vc.Noise = vc.Modulated = false;
					vc.Pitch = static_cast<u16>(0x600 + v * 0x80);
					vc.Volume.Left.RegSet(0x1000); vc.Volume.Right.RegSet(0x1000);
					vc.StartA = vc.LoopStartA = 0x4000 + v * 0x1000;
					vc.LoopMode = 1;
					vc.ADSR.reg32 = 0x1FC080FF & ~0x7fffu;
					vc.ADSR.UpdateCache();
				}
			for (V_Core& core : Cores) core.KeyOn = 0xFFFF;
			std::vector<StereoOut32> sound;
			g_spu2TestOutput = &sound;
			s_block_break = rule;
			lClocks = psxRegs.cycle = 0;
			PlayMode = 0;
			const auto begin = std::chrono::steady_clock::now();
			for (u32 done = 0; done < 96000; done += step)
			{
				psxRegs.cycle += 768 * step;
				TimeUpdate(psxRegs.cycle);
				if (sound.size() > 4096) sound.clear();
			}
			const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
			std::printf("SPU2BENCH by %2u %s: %.0f ns a sample\n", step, rule ? "one by one" : "blocks    ", ns / 96000);
			g_spu2TestOutput = nullptr;
			s_block_break = 0;
		}
}
