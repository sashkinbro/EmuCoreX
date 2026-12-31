// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Host/AudioStream.h"
#include "Config.h"
#include "SPU2/Debug.h"
#include "SPU2/defs.h"
#include "SPU2/spu2.h"
#include "SPU2/interpolate_table.h"
#include "DEV9/ACJV.h"

#include "common/Assertions.h"

#include <cstring>

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "R3000A.h"
extern u64 lClocks;
#endif

#if defined(ARCH_ARM64)
#include <arm_neon.h>
#endif

// LOOP/END sets the ENDX bit and sets NAX to LSA, and the voice is muted if LOOP is not set
// LOOP seems to only have any effect on the block with LOOP/END set, where it prevents muting the voice
// (the documented requirement that every block in a loop has the LOOP bit set is nonsense according to tests)
// LOOP/START sets LSA to NAX unless LSA was written manually since sound generation started
// (see LoopMode, the method by which this is achieved on the real SPU2 is unknown)
#define XAFLAG_LOOP_END (1ul << 0)
#define XAFLAG_LOOP (1ul << 1)
#define XAFLAG_LOOP_START (1ul << 2)

#if MULTI_ISA_COMPILE_ONCE
// decoded pcm data, used to cache the decoded data so that it needn't be decoded
// multiple times.  Cache chunks are decoded when the mixer requests the blocks, and
// invalided when DMA transfers and memory writes are performed.
PcmCacheEntry pcm_cache_data[pcm_BlockCount];

int g_counter_cache_hits = 0;
int g_counter_cache_misses = 0;
int g_counter_cache_ignores = 0;
#endif

MULTI_ISA_UNSHARED_START

static const s32 tbl_XA_Factor[16][2] =
	{
		{0, 0},
		{60, 0},
		{115, -52},
		{98, -55},
		{122, -60}};

static void __forceinline XA_decode_block(s16* buffer, const s16* block, s32& prev1, s32& prev2)
{
	const s32 header = *block;
	const s32 shift = (header & 0xF) + 16;
	const int id = header >> 4 & 0xF;
	if (id > 4 && SPU2::MsgToConsole())
		SPU2::ConLog("* SPU2: Unknown ADPCM coefficients table id %d\n", id);
	const s32 pred1 = tbl_XA_Factor[id][0];
	const s32 pred2 = tbl_XA_Factor[id][1];

	const s8* blockbytes = (s8*)&block[1];
	const s8* blockend = &blockbytes[13];

	for (; blockbytes <= blockend; ++blockbytes)
	{
		s32 data = ((*blockbytes) << 28) & 0xF0000000;
		s32 pcm = (data >> shift) + (((pred1 * prev1) + (pred2 * prev2) + 32) >> 6);

		pcm = std::clamp<s32>(pcm, -0x8000, 0x7fff);
		*(buffer++) = pcm;

		data = ((*blockbytes) << 24) & 0xF0000000;
		s32 pcm2 = (data >> shift) + (((pred1 * pcm) + (pred2 * prev1) + 32) >> 6);

		pcm2 = std::clamp<s32>(pcm2, -0x8000, 0x7fff);
		*(buffer++) = pcm2;

		prev2 = pcm;
		prev1 = pcm2;
	}
}

// The decoded block each voice is in (V_Voice::SBuffer).
alignas(16) static s16 s_voice_block[2][V_Core::NumVoices][28];

static void __forceinline IncrementNextA(V_Core& thiscore, uint voiceidx, bool any_irq)
{
	V_Voice& vc(thiscore.Voices[voiceidx]);

	// Important!  Both cores signal IRQ when an address is read, regardless of
	// which core actually reads the address.

	if (any_irq) [[unlikely]]
	{
		for (int i = 0; i < 2; i++)
		{
			if (Cores[i].IRQEnable && (vc.NextA == Cores[i].IRQA))
			{
				//if( IsDevBuild )
				//	ConLog(" * SPU2 Core %d: IRQ Requested (IRQA (%05X) passed; voice %d).\n", i, Cores[i].IRQA, thiscore.Index * 24 + voiceidx);

				SetIrqCall(i);
			}
		}
	}

	vc.NextA++;
	vc.NextA &= 0xFFFFF;
}

// The decoded block NextA is in, made or taken from the cache on entering it.
static __forceinline void LoadBlock(V_Core& thiscore, uint voiceidx)
{
	V_Voice& vc(thiscore.Voices[voiceidx]);

	if (vc.SBuffer == nullptr)
	{
		const int cacheIdx = (vc.NextA & 0xFFFF8) / pcm_WordsPerBlock;
		PcmCacheEntry& cacheLine = pcm_cache_data[cacheIdx];

		// The voice plays a copy: another voice may come into the same block with other
		// previous samples (a loop entered from its end) and decode the line over again.
		vc.SBuffer = s_voice_block[thiscore.Index][voiceidx];

		if (cacheLine.Validated && vc.Prev1 == cacheLine.Prev1 && vc.Prev2 == cacheLine.Prev2)
		{
			std::memcpy(vc.SBuffer, cacheLine.Sampledata, sizeof(cacheLine.Sampledata));

			// Cached block!  Read from the cache directly.
			// Make sure to propagate the prev1/prev2 ADPCM:

			vc.Prev1 = vc.SBuffer[27];
			vc.Prev2 = vc.SBuffer[26];

			//ConLog( "* SPU2: Cache Hit! NextA=0x%x, cacheIdx=0x%x\n", vc.NextA, cacheIdx );

			if (IsDevBuild)
				g_counter_cache_hits++;
		}
		else
		{
			// Only flag the cache if it's a non-dynamic memory range.
			if (vc.NextA >= SPU2_DYN_MEMLINE)
			{
				cacheLine.Validated = true;
				cacheLine.Prev1 = vc.Prev1;
				cacheLine.Prev2 = vc.Prev2;
			}

			if (IsDevBuild)
			{
				if (vc.NextA < SPU2_DYN_MEMLINE)
					g_counter_cache_ignores++;
				else
					g_counter_cache_misses++;
			}


			s16* memptr = GetMemPtr(vc.NextA & 0xFFFF8);
			XA_decode_block(vc.SBuffer, memptr, vc.Prev1, vc.Prev2);
			if (cacheLine.Validated)
				std::memcpy(cacheLine.Sampledata, vc.SBuffer, sizeof(cacheLine.Sampledata));
		}
	}
}

static __forceinline void GetNextDataBuffered(V_Core& thiscore, uint voiceidx)
{
	V_Voice& vc(thiscore.Voices[voiceidx]);
	LoadBlock(thiscore, voiceidx);

	// Get the sample index for NextA, we have to subtract 1 to ignore the loop header
	int sampleIdx = ((vc.NextA % pcm_WordsPerBlock) - 1) * 4;
	for (int i = 0; i < 4; i++)
	{
		vc.DecodeFifo[(vc.DecPosWrite + i) % 32] = vc.SBuffer[sampleIdx + i];
	}
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
//                                                                                     //

static __forceinline s32 ApplyVolume(s32 data, s32 volume)
{
	return (volume * data) >> 15;
}

static __forceinline StereoOut32 ApplyVolume(const StereoOut32& data, const V_VolumeLR& volume)
{
	return StereoOut32(
		ApplyVolume(data.Left, volume.Left),
		ApplyVolume(data.Right, volume.Right));
}

static __forceinline StereoOut32 ApplyVolume(const StereoOut32& data, const V_VolumeSlideLR& volume)
{
	return StereoOut32(
		ApplyVolume(data.Left, volume.Left.Value),
		ApplyVolume(data.Right, volume.Right.Value));
}

static __forceinline void UpdateBlockHeader(V_Core& thiscore, uint voiceidx, bool any_irq)
{
	V_Core& tc(thiscore);
	V_Voice& vc(tc.Voices[voiceidx]);

	if (any_irq) [[unlikely]]
	{
		for (int i = 0; i < 2; i++)
			if (Cores[i].IRQEnable && Cores[i].IRQA == (vc.NextA & 0xFFFF8))
				SetIrqCall(i);
	}

	s16* memptr = GetMemPtr(vc.NextA & 0xFFFF8);
	vc.LoopFlags = *memptr >> 8; // grab loop flags from the upper byte.

	if ((vc.LoopFlags & XAFLAG_LOOP_START) && !vc.LoopMode)
	{
		vc.LoopStartA = vc.NextA & 0xFFFF8;
	}
}

static __forceinline void DecodeSamples(uint coreidx, uint voiceidx, bool any_irq)
{
	V_Core& thiscore(Cores[coreidx]);
	V_Voice& vc(thiscore.Voices[voiceidx]);

	// Update the block header on every audio frame
	UpdateBlockHeader(thiscore, voiceidx, any_irq);

	// When a voice is started at 0 pitch, NAX quickly advances to SSA + 5
	// So that would mean the decode buffer holds around 12 samples
	if (((int)(vc.DecPosWrite - vc.DecPosRead)) > 12) {
		// Sufficient data buffered
		return;
	}

	if (vc.ADSR.Phase > V_ADSR::PHASE_STOPPED)
	{
		GetNextDataBuffered(thiscore, voiceidx);
	}

	vc.DecPosWrite += 4;

	IncrementNextA(thiscore, voiceidx, any_irq);
	if ((vc.NextA & 7) == 0)
	{
		if (vc.LoopFlags & XAFLAG_LOOP_END)
		{
			thiscore.Regs.ENDX |= (1 << voiceidx);
			vc.NextA = vc.LoopStartA;
			if (!(vc.LoopFlags & XAFLAG_LOOP))
			{
				vc.Stop();

				if (IsDevBuild)
				{
					if (SPU2::MsgVoiceOff())
						SPU2::ConLog("* SPU2: Voice Off by EndPoint: %d \n", voiceidx);
				}
			}
		}

		IncrementNextA(thiscore, voiceidx, any_irq);
		vc.SBuffer = nullptr;
	}
}

static void __forceinline UpdatePitch(uint coreidx, uint voiceidx)
{
	V_Voice& vc(Cores[coreidx].Voices[voiceidx]);
	s32 pitch;

	// [Air] : re-ordered comparisons: Modulated is much more likely to be zero than voice,
	//   and so the way it was before it's have to check both voice and modulated values
	//   most of the time.  Now it'll just check Modulated and short-circuit past the voice
	//   check (not that it amounts to much, but eh every little bit helps).
	if ((vc.Modulated == 0) || (voiceidx == 0))
		pitch = vc.Pitch;
	else
		pitch = std::clamp((vc.Pitch * (32768 + Cores[coreidx].Voices[voiceidx - 1].OutX)) >> 15, 0, 0x3fff);

	pitch = std::min(pitch, 0x3FFF);
	vc.SP += pitch;
}

static __forceinline void CalculateADSR(V_Core& thiscore, uint voiceidx)
{
	V_Voice& vc(thiscore.Voices[voiceidx]);

	if (vc.ADSR.Phase == V_ADSR::PHASE_STOPPED)
	{
		vc.ADSR.Value = 0;
		return;
	}

	if (!vc.ADSR.Calculate(thiscore.Index | (voiceidx << 1)))
	{
		if (IsDevBuild)
		{
			if (SPU2::MsgVoiceOff())
				SPU2::ConLog("* SPU2: Voice Off by ADSR: %d \n", voiceidx);
		}
		vc.Stop();
	}

	pxAssume(vc.ADSR.Value >= 0); // ADSR should never be negative...
}

static __forceinline void ConsumeSamples(V_Core& thiscore, uint voiceidx)
{
	V_Voice& vc(thiscore.Voices[voiceidx]);

	int consumed = vc.SP >> 12;
	vc.SP &= 0xfff;
	vc.DecPosRead += consumed;
}

// One sample between p1 and p2, `fraction` (12 bits) of the way.
static __forceinline s32 Interpolate(EcxConfig::SPU2Options::SPU2InterpolationMode interp_mode, u32 fraction, s32 p0, s32 p1, s32 p2, s32 p3)
{
	switch (interp_mode)
	{
		case EcxConfig::SPU2Options::SPU2InterpolationMode::Nearest:
			return (fraction < 0x800) ? p1 : p2;

		case EcxConfig::SPU2Options::SPU2InterpolationMode::Linear:
			return p1 + static_cast<s32>((static_cast<s64>(p2 - p1) * static_cast<s32>(fraction)) >> 12);

		case EcxConfig::SPU2Options::SPU2InterpolationMode::Cubic:
		{
			const s64 t = fraction;
			const s64 t2 = (t * t) >> 12;
			const s64 t3 = (t2 * t) >> 12;
			const s64 value =
				(2LL * p1) +
				((static_cast<s64>(-p0 + p2) * t) >> 12) +
				((static_cast<s64>(2 * p0 - 5 * p1 + 4 * p2 - p3) * t2) >> 12) +
				((static_cast<s64>(-p0 + 3 * p1 - 3 * p2 + p3) * t3) >> 12);
			return std::clamp<s32>(static_cast<s32>(value / 2), -0x8000, 0x7fff);
		}

		case EcxConfig::SPU2Options::SPU2InterpolationMode::Gaussian:
		default:
		{
			const u32 phase = fraction >> 4;
			s32 out = 0;
			out += (interpTable[phase][0] * p0) >> 15;
			out += (interpTable[phase][1] * p1) >> 15;
			out += (interpTable[phase][2] * p2) >> 15;
			out += (interpTable[phase][3] * p3) >> 15;
			return out;
		}
	}
}

static __forceinline s32 GetVoiceValues(V_Core& thiscore, uint voiceidx,
	EcxConfig::SPU2Options::SPU2InterpolationMode interp_mode)
{
	V_Voice& vc(thiscore.Voices[voiceidx]);
	const u32 idx = vc.DecPosRead & 31u;
	if (interp_mode == EcxConfig::SPU2Options::SPU2InterpolationMode::Gaussian && idx <= 28u)
	{
		const int32x4_t samples = vld1q_s32(&vc.DecodeFifo[idx]);
		const int32x4_t coeffs = vmovl_s16(vld1_s16(interpTable[(vc.SP & 0x0ff0) >> 4].data()));
		return vaddvq_s32(vshrq_n_s32(vmulq_s32(coeffs, samples), 15));
	}
	return Interpolate(interp_mode, vc.SP & 0x0fff, vc.DecodeFifo[idx], vc.DecodeFifo[(idx + 1) & 31u],
		vc.DecodeFifo[(idx + 2) & 31u], vc.DecodeFifo[(idx + 3) & 31u]);
}

// This is Dr. Hell's noise algorithm as implemented in pcsxr
// Supposedly this is 100% accurate
static __forceinline void UpdateNoise(V_Core& thiscore)
{
	static const uint8_t noise_add[64] = {
		1, 0, 0, 1, 0, 1, 1, 0,
		1, 0, 0, 1, 0, 1, 1, 0,
		1, 0, 0, 1, 0, 1, 1, 0,
		1, 0, 0, 1, 0, 1, 1, 0,
		0, 1, 1, 0, 1, 0, 0, 1,
		0, 1, 1, 0, 1, 0, 0, 1,
		0, 1, 1, 0, 1, 0, 0, 1,
		0, 1, 1, 0, 1, 0, 0, 1};

	static const uint16_t noise_freq_add[5] = {
		0, 84, 140, 180, 210};


	u32 level = 0x8000 >> (thiscore.NoiseClk >> 2);
	level <<= 16;

	thiscore.NoiseCnt += 0x10000;

	thiscore.NoiseCnt += noise_freq_add[thiscore.NoiseClk & 3];
	if ((thiscore.NoiseCnt & 0xffff) >= noise_freq_add[4])
	{
		thiscore.NoiseCnt += 0x10000;
		thiscore.NoiseCnt -= noise_freq_add[thiscore.NoiseClk & 3];
	}

	if (thiscore.NoiseCnt >= level)
	{
		while (thiscore.NoiseCnt >= level)
			thiscore.NoiseCnt -= level;

		thiscore.NoiseOut = (thiscore.NoiseOut << 1) | noise_add[(thiscore.NoiseOut >> 10) & 63];
	}
}

static __forceinline s32 GetNoiseValues(V_Core& thiscore)
{
	return (s16)thiscore.NoiseOut;
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
//                                                                                     //

// writes a signed value to the SPU2 ram
// Performs no cache invalidation -- use only for dynamic memory ranges
// of the SPU2 (between 0x0000 and SPU2_DYN_MEMLINE)
static __forceinline void spu2M_WriteFast(u32 addr, s16 value, bool any_irq)
{
	// Fixes some of the oldest hangs in ecx's history! :p
	if (any_irq) [[unlikely]]
	{
		for (int i = 0; i < 2; i++)
		{
			if (Cores[i].IRQEnable && Cores[i].IRQA == addr)
			{
				//printf("Core %d special write IRQ Called (IRQ passed). IRQA = %x\n",i,addr);
				SetIrqCall(i);
			}
		}
	}
// throw an assertion if the memory range is invalid:
#ifndef DEBUG_FAST
	pxAssume(addr < SPU2_DYN_MEMLINE);
#endif
	*GetMemPtr(addr) = value;
}


static __forceinline StereoOut32 MixVoice(uint coreidx, uint voiceidx, bool any_irq,
	EcxConfig::SPU2Options::SPU2InterpolationMode interp_mode)
{
	V_Core& thiscore(Cores[coreidx]);
	V_Voice& vc(thiscore.Voices[voiceidx]);

	// Most games don't use much volume slide effects.  So only call the UpdateVolume
	// methods when needed by checking the flag outside the method here...
	// (Note: Ys 6 : Ark of Nephistm uses these effects)

	vc.Volume.Update();

	DecodeSamples(coreidx, voiceidx, any_irq);

	StereoOut32 voiceOut(0, 0);
	s32 Value = 0;

	if (vc.ADSR.Phase > V_ADSR::PHASE_STOPPED)
	{
		if (vc.Noise)
			Value = GetNoiseValues(thiscore);
		else
			Value = GetVoiceValues(thiscore, voiceidx, interp_mode);

		// Update and Apply ADSR  (applies to normal and noise sources)

		CalculateADSR(thiscore, voiceidx);
		Value = ApplyVolume(Value, vc.ADSR.Value);
		vc.OutX = Value;

		if (IsDevBuild)
			DebugCores[coreidx].Voices[voiceidx].displayPeak = std::max(DebugCores[coreidx].Voices[voiceidx].displayPeak, (s32)vc.OutX);

		voiceOut = ApplyVolume(StereoOut32(Value, Value), vc.Volume);
	}

	// SPU2 Note: The spu2 continues to process voices for eternity, always, so we
	// have to run through all the motions of updating the voice regardless of it's
	// audible status.  Otherwise IRQs might not trigger and emulation might fail.

	UpdatePitch(coreidx, voiceidx);

	ConsumeSamples(thiscore, voiceidx);

	// Write-back of raw voice data (post ADSR applied)
	if (voiceidx == 1)
		spu2M_WriteFast(((0 == coreidx) ? 0x400 : 0xc00) + OutPos, Value, any_irq);
	else if (voiceidx == 3)
		spu2M_WriteFast(((0 == coreidx) ? 0x600 : 0xe00) + OutPos, Value, any_irq);

	return voiceOut;
}

static __forceinline void MixCoreVoices(VoiceMixSet& dest, const uint coreidx, bool any_irq,
	EcxConfig::SPU2Options::SPU2InterpolationMode interp_mode)
{
	V_Core& thiscore(Cores[coreidx]);

	for (uint voiceidx = 0; voiceidx < V_Core::NumVoices; ++voiceidx)
	{
		StereoOut32 VVal(MixVoice(coreidx, voiceidx, any_irq, interp_mode));

		// Note: Results from MixVoice are ranged at 16 bits.

		dest.Dry.Left += VVal.Left & thiscore.VoiceGates[voiceidx].DryL;
		dest.Dry.Right += VVal.Right & thiscore.VoiceGates[voiceidx].DryR;
		dest.Wet.Left += VVal.Left & thiscore.VoiceGates[voiceidx].WetL;
		dest.Wet.Right += VVal.Right & thiscore.VoiceGates[voiceidx].WetR;
	}
}

static __forceinline StereoOut32 MixCore(const uint coreidx, const VoiceMixSet& inVoices, const StereoOut32& Input, const StereoOut32& Ext, bool any_irq)
{
	V_Core& thiscore(Cores[coreidx]);

	thiscore.MasterVol.Update();
	UpdateNoise(thiscore);

	// Saturate final result to standard 16 bit range.
	const VoiceMixSet Voices(clamp_mix(inVoices.Dry), clamp_mix(inVoices.Wet));

	// Write Mixed results To Output Area
	spu2M_WriteFast(((0 == thiscore.Index) ? 0x1000 : 0x1800) + OutPos, Voices.Dry.Left, any_irq);
	spu2M_WriteFast(((0 == thiscore.Index) ? 0x1200 : 0x1A00) + OutPos, Voices.Dry.Right, any_irq);
	spu2M_WriteFast(((0 == thiscore.Index) ? 0x1400 : 0x1C00) + OutPos, Voices.Wet.Left, any_irq);
	spu2M_WriteFast(((0 == thiscore.Index) ? 0x1600 : 0x1E00) + OutPos, Voices.Wet.Right, any_irq);

	// Write mixed results to logfile (if enabled)

#ifdef ECX_DEVBUILD
	WaveDump::WriteCore(thiscore.Index, CoreSrc_DryVoiceMix, Voices.Dry);
	WaveDump::WriteCore(thiscore.Index, CoreSrc_WetVoiceMix, Voices.Wet);
#endif

	// Mix in the Input data

	StereoOut32 TD(
		Input.Left & thiscore.DryGate.InpL,
		Input.Right & thiscore.DryGate.InpR);

	// Mix in the Voice data
	TD.Left += Voices.Dry.Left & thiscore.DryGate.SndL;
	TD.Right += Voices.Dry.Right & thiscore.DryGate.SndR;

	// Mix in the External (nothing/core0) data
	TD.Left += Ext.Left & thiscore.DryGate.ExtL;
	TD.Right += Ext.Right & thiscore.DryGate.ExtR;

	// ----------------------------------------------------------------------------
	//    Reverberation Effects Processing
	// ----------------------------------------------------------------------------
	// SPU2 has an FxEnable bit which seems to disable all reverb processing *and*
	// output, but does *not* disable the advancing buffers.  IRQs are not triggered
	// and reverb is rendered silent.
	//
	// Technically we should advance the buffers even when fx are disabled.  However
	// there are two things that make this very unlikely to matter:
	//
	//  1. Any SPU2 app wanting to avoid noise or pops needs to clear the reverb buffers
	//     when adjusting settings anyway; so the read/write positions in the reverb
	//     buffer after FxEnabled is set back to 1 doesn't really matter.
	//
	//  2. Writes to ESA (and possibly EEA) reset the buffer pointers to 0.
	//
	// On the other hand, updating the buffer is cheap and easy, so might as well. ;)

	StereoOut32 TW;

	// Mix Input, Voice, and External data:

	TW.Left = Input.Left & thiscore.WetGate.InpL;
	TW.Right = Input.Right & thiscore.WetGate.InpR;

	TW.Left += Voices.Wet.Left & thiscore.WetGate.SndL;
	TW.Right += Voices.Wet.Right & thiscore.WetGate.SndR;
	TW.Left += Ext.Left & thiscore.WetGate.ExtL;
	TW.Right += Ext.Right & thiscore.WetGate.ExtR;

	// The lightweight Android mode keeps wet-only voices audible, but routes them
	// directly instead of running the considerably heavier SPU2 reverb pipeline.
	if (EmuConfig.SPU2.LightweightMode)
		return TD + TW;

#ifdef ECX_DEVBUILD
	WaveDump::WriteCore(thiscore.Index, CoreSrc_PreReverb, TW);
#endif

	StereoOut32 RV = thiscore.DoReverb(TW);

#ifdef ECX_DEVBUILD
	WaveDump::WriteCore(thiscore.Index, CoreSrc_PostReverb, RV);
#endif

	// Mix Dry + Wet
	// (master volume is applied later to the result of both outputs added together).
	return TD + ApplyVolume(RV, thiscore.FxVol);
}

void spu2Mix()
{
	// Note: Playmode 4 is SPDIF, which overrides other inputs.
	// When SPDIF is active (e.g. Time Crisis 4 EXSOUND board), read core 0
	// input at HiFi rate (2x) since the S/PDIF transmitter consumes data at
	// double the normal ADMA rate.
	// ReadInput_HiFi returns packed 32-bit values; split into two 16-bit
	// samples for left and right channels.
	const bool arcade_spdif = (PlayMode & 4) && !ACJV::GetGameId().empty();
	const bool any_irq = (Cores[0].IRQEnable | Cores[1].IRQEnable) != 0;
	const auto interp_mode = EmuConfig.SPU2.InterpolationMode;
	StereoOut32 RawInput0;
	if (arcade_spdif)
	{
		StereoOut32 hifi = Cores[0].ReadInput_HiFi();
		RawInput0.Left = (s16)(hifi.Left & 0xFFFF);
		RawInput0.Right = (s16)(hifi.Left >> 16);
	}
	else
	{
		RawInput0 = Cores[0].ReadInput();
	}
	StereoOut32 InputData[2] =
		{
			// SPDIF is on Core 0:
			// Fixme:
			// 1. We do not have an AC3 decoder for the bitstream.
			// 2. Games usually provide a normal ADMA stream as well and want to see it getting read!
			/*(PlayMode&4) ? StereoOut32::Empty : */ ApplyVolume(RawInput0, Cores[0].InpVol),

			// CDDA is on Core 1:
			(PlayMode & 8) ? StereoOut32::Empty : ApplyVolume(Cores[1].ReadInput(), Cores[1].InpVol)};

#ifdef ECX_DEVBUILD
	WaveDump::WriteCore(0, CoreSrc_Input, InputData[0]);
	WaveDump::WriteCore(1, CoreSrc_Input, InputData[1]);
#endif

	// Todo: Replace me with memzero initializer!
	VoiceMixSet VoiceData[2] = {{StereoOut32(), StereoOut32()}, {StereoOut32(), StereoOut32()}}; // mixed voice data for each core.

	MixCoreVoices(VoiceData[0], 0, any_irq, interp_mode);
	MixCoreVoices(VoiceData[1], 1, any_irq, interp_mode);

	StereoOut32 Ext(MixCore(0, VoiceData[0], InputData[0], StereoOut32::Empty, any_irq));

	// When PlayMode=4 (SPDIF), the game routes ADMA input to the S/PDIF
	// transmitter (e.g. Time Crisis 4 EXSOUND board). Since we don't emulate S/PDIF
	// output, mix the raw ADMA input directly (bypassing InpVol/MMIX, as
	// real SPDIF output is a direct digital stream).
	if (arcade_spdif)
	{
		Ext.Left += RawInput0.Left;
		Ext.Right += RawInput0.Right;
	}

	if ((!arcade_spdif && (PlayMode & 4)) || (Cores[0].Mute != 0))
		Ext = StereoOut32::Empty;
	else
	{
		Ext = ApplyVolume(clamp_mix(Ext), Cores[0].MasterVol);
	}

	// Commit Core 0 output to ram before mixing Core 1:
	spu2M_WriteFast(0x800 + OutPos, Ext.Left, any_irq);
	spu2M_WriteFast(0xA00 + OutPos, Ext.Right, any_irq);

#ifdef ECX_DEVBUILD
	WaveDump::WriteCore(0, CoreSrc_External, Ext);
#endif

	Ext = ApplyVolume(Ext, Cores[1].ExtVol);
	StereoOut32 Out(MixCore(1, VoiceData[1], InputData[1], Ext, any_irq));

	if (PlayMode & 8)
	{
		// Experimental CDDA support
		// The CDDA overrides all other mixer output.  It's a direct feed!

		Out = Cores[1].ReadInput_HiFi();
		//WaveLog::WriteCore( 1, "CDDA-32", OutL, OutR );
	}
	else
	{
		Out = ApplyVolume(clamp_mix(Out), Cores[1].MasterVol);
	}

#ifdef ECX_DEVBUILD
	// Log final output to wavefile.
	WaveDump::WriteCore(1, CoreSrc_External, Out);
#endif

	spu2Output(Out);

	// Update AutoDMA output positioning
	OutPos++;
	if (OutPos >= 0x200)
		OutPos = 0;

	if constexpr (IsDevBuild)
	{
		// used to throttle the output rate of cache stat reports
		static int p_cachestat_counter = 0;

		p_cachestat_counter++;
		if (p_cachestat_counter > (48000 * 10))
		{
			p_cachestat_counter = 0;
			if (SPU2::MsgCache())
			{
				SPU2::ConLog(" * SPU2 > CacheStats > Hits: %d  Misses: %d  Ignores: %d\n",
					g_counter_cache_hits,
					g_counter_cache_misses,
					g_counter_cache_ignores);
			}

			g_counter_cache_hits =
				g_counter_cache_misses =
					g_counter_cache_ignores = 0;
		}
	}
}

// ----------------------------------------------------------------------------
//  Several samples at a time
// ----------------------------------------------------------------------------
// Between two accesses of the IOP nothing changes the registers, so the samples which are due
// can be made voice by voice instead of sample by sample: a voice's state is then loaded once
// for all of them, its envelope is worked out in runs, and the rest goes four samples at once.
// The result is the same bit for bit; whatever the voices could notice of one another or of
// the mixer's writes within the samples keeps the block from being used (CanMixBlock) or is
// carried over (OutX for a modulated voice).

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static int s_block_break = 0; // which rule a test leaves out
static u32 s_blocks_made = 0;
#define BLOCK_RULE(n) (s_block_break != (n))
#else
#define BLOCK_RULE(n) true
#endif

struct BlockMix
{
	alignas(16) s32 dryL[SPU2_MIX_BLOCK];
	alignas(16) s32 dryR[SPU2_MIX_BLOCK];
	alignas(16) s32 wetL[SPU2_MIX_BLOCK];
	alignas(16) s32 wetR[SPU2_MIX_BLOCK];
};

// The envelope's next `count` samples. Returns how many of them are heard, the one in which
// the voice stops included.
static u32 RunEnvelope(V_ADSR& adsr, s32* env, u32 count)
{
	u32 i = 0;
	bool settled = false; // the last sample left the phase as it was
	while (i < count)
	{
		if (settled)
		{
			// Nothing happens until the counter is full.
			const V_ADSR::CachedADSR& p = adsr.CachedPhases[adsr.Phase];
			u32 inc = 0x8000 >> std::max(0, p.Shift - 11);
			if (p.Exp && !p.Decr && adsr.Value > 0x6000)
				inc >>= 2;
			inc = std::max<u32>(1, inc);
			const u32 left = adsr.Counter < 0x8000 ? (0x8000 - adsr.Counter + inc - 1) / inc - 1 : 0;
			const u32 quiet = std::min(left, count - i);
			for (const u32 end = i + quiet; i < end; i++)
				env[i] = adsr.Value;
			adsr.Counter += quiet * inc;
			if (i == count)
				break;
		}
		const u8 phase = adsr.Phase;
		if (!adsr.Calculate(0))
		{
			adsr.Value = 0;
			adsr.Phase = V_ADSR::PHASE_STOPPED;
			env[i++] = 0;
			break;
		}
		env[i++] = adsr.Value;
		settled = adsr.Phase == phase;
	}
	return i;
}

static __forceinline void AddGated(s32* to, const s32* value, const s32* volume, s32 gate, u32 count)
{
	const int32x4_t mask = vdupq_n_s32(gate);
	for (u32 i = 0; i < count; i += 4)
	{
		const int32x4_t v = vshrq_n_s32(vmulq_s32(vld1q_s32(volume + i), vld1q_s32(value + i)), 15);
		vst1q_s32(to + i, vaddq_s32(vld1q_s32(to + i), vandq_s32(v, mask)));
	}
}

// `noise`: the core's noise in each sample, `modulator`: the previous voice's OutX in each
// sample or null, `outx`: where this one's go when the next voice asks for them, or null.
static __forceinline void MixVoiceBlock(BlockMix& dest, uint coreidx, uint voiceidx, u32 count,
	EcxConfig::SPU2Options::SPU2InterpolationMode interp_mode, const s32* noise, const s32* modulator, s32* outx)
{
	V_Core& thiscore(Cores[coreidx]);
	V_Voice& vc(thiscore.Voices[voiceidx]);

	alignas(16) s32 env[SPU2_MIX_BLOCK + 4];
	alignas(16) s32 value[SPU2_MIX_BLOCK + 4];
	alignas(16) s32 volL[SPU2_MIX_BLOCK + 4];
	alignas(16) s32 volR[SPU2_MIX_BLOCK + 4];
	s16 samples[16 + 4 * SPU2_MIX_BLOCK + 4];
	u32 at[SPU2_MIX_BLOCK]; // 20:12 fixed point into `samples`

	const bool slides = vc.Volume.Left.Enable || vc.Volume.Right.Enable;
	if (slides) [[unlikely]]
		for (u32 i = 0; i < count; i++)
		{
			vc.Volume.Update();
			volL[i] = vc.Volume.Left.Value;
			volR[i] = vc.Volume.Right.Value;
		}

	const u32 adsr_counter = vc.ADSR.Counter;
	const s32 adsr_value = vc.ADSR.Value;
	const u8 adsr_phase = vc.ADSR.Phase;
	u32 heard = 0;
	if (adsr_phase > V_ADSR::PHASE_STOPPED)
		heard = RunEnvelope(vc.ADSR, env, count);

	// The FIFO's samples first, then what the voice decodes for each sample.
	const u32 first = vc.DecPosRead;
	const u32 buffered = vc.DecPosWrite - first;
	u32 write = buffered, decoded = buffered;
	if (heard)
		for (u32 i = 0; i < buffered; i++)
			samples[i] = static_cast<s16>(vc.DecodeFifo[(first + i) & 31]);

	u32 pos = static_cast<u32>(vc.SP);
	const u32 pitch = std::min<u32>(vc.Pitch, 0x3FFF);
	UpdateBlockHeader(thiscore, voiceidx, false);
	bool header = false;
	for (u32 i = 0; i < count; i++)
	{
		if (header)
		{
			UpdateBlockHeader(thiscore, voiceidx, false);
			header = false;
		}
		at[i] = pos;
		if (static_cast<s32>(write - (pos >> 12)) <= 12)
		{
			if (i < heard)
			{
				LoadBlock(thiscore, voiceidx);
				std::memcpy(&samples[write], &vc.SBuffer[((vc.NextA % pcm_WordsPerBlock) - 1) * 4], 4 * sizeof(s16));
				decoded = write + 4;
			}
			write += 4;

			vc.NextA = (vc.NextA + 1) & 0xFFFFF;
			if ((vc.NextA & 7) == 0)
			{
				if (vc.LoopFlags & XAFLAG_LOOP_END)
				{
					thiscore.Regs.ENDX |= (1 << voiceidx);
					vc.NextA = vc.LoopStartA;
					if (!(vc.LoopFlags & XAFLAG_LOOP))
					{
						if (i < heard && BLOCK_RULE(1))
						{
							// Silent from this sample on, so the envelope went too far.
							vc.ADSR.Counter = adsr_counter;
							vc.ADSR.Value = adsr_value;
							vc.ADSR.Phase = adsr_phase;
							heard = RunEnvelope(vc.ADSR, env, i);
						}
						vc.Stop();
					}
				}
				vc.NextA = (vc.NextA + 1) & 0xFFFFF;
				vc.SBuffer = nullptr;
				header = true;
			}
		}
		pos += modulator ? static_cast<u32>(std::clamp((vc.Pitch * (32768 + modulator[i])) >> 15, 0, 0x3fff)) : pitch;
	}
	vc.SP = static_cast<s32>(pos & 0xfff);
	vc.DecPosRead = first + (pos >> 12);
	vc.DecPosWrite = first + write;
	for (u32 i = std::max(buffered, decoded > 32 ? decoded - 32 : 0u); i < decoded; i++)
		vc.DecodeFifo[(first + i) & 31] = samples[i];

	if (heard)
	{
		if (vc.Noise) [[unlikely]]
			std::memcpy(value, noise, heard * sizeof(s32));
		else if (interp_mode == EcxConfig::SPU2Options::SPU2InterpolationMode::Gaussian)
			for (u32 i = 0; i < heard; i++)
			{
				const int16x4_t coeffs = vld1_s16(interpTable[(at[i] >> 4) & 0xff].data());
				value[i] = vaddvq_s32(vshrq_n_s32(vmull_s16(coeffs, vld1_s16(&samples[at[i] >> 12])), 15));
			}
		else
			for (u32 i = 0; i < heard; i++)
			{
				const s16* const p = &samples[at[i] >> 12];
				value[i] = Interpolate(interp_mode, at[i] & 0xfff, p[0], p[1], p[2], p[3]);
			}
		for (u32 i = 0; i < heard; i += 4)
			vst1q_s32(value + i, vshrq_n_s32(vmulq_s32(vld1q_s32(value + i), vld1q_s32(env + i)), 15));
		vc.OutX = value[heard - 1];

		if (!slides)
		{
			const int32x4_t left = vdupq_n_s32(vc.Volume.Left.Value), right = vdupq_n_s32(vc.Volume.Right.Value);
			for (u32 i = 0; i < heard; i += 4)
			{
				vst1q_s32(volL + i, left);
				vst1q_s32(volR + i, right);
			}
		}
		for (u32 i = heard; i & 3; i++)
			value[i] = 0;
		const V_VoiceGates& gates = thiscore.VoiceGates[voiceidx];
		if (gates.DryL)
			AddGated(dest.dryL, value, volL, gates.DryL, heard);
		if (gates.DryR)
			AddGated(dest.dryR, value, volR, gates.DryR, heard);
		if (gates.WetL)
			AddGated(dest.wetL, value, volL, gates.WetL, heard);
		if (gates.WetR)
			AddGated(dest.wetR, value, volR, gates.WetR, heard);
	}
	if (outx)
		for (u32 i = 0; i < count; i++)
			outx[i] = i < heard ? value[i] : vc.OutX;

	if (voiceidx == 1 || voiceidx == 3)
	{
		s16* const to = GetMemPtr((coreidx ? 0xc00 : 0x400) + (voiceidx == 3 ? 0x200 : 0));
		for (u32 i = 0; i < count; i++)
			to[(OutPos + i) & 0x1ff] = i < heard ? static_cast<s16>(value[i]) : 0;
	}
}

// How many of the next `count` samples can be made as a block: all of them, or none.
static bool CanMixBlock(u32 count)
{
	if (((Cores[0].IRQEnable || Cores[1].IRQEnable) && BLOCK_RULE(6)) || (PlayMode & 12))
		return false;

	// The mixer's own writes: the first 0x2800 words and the areas of the effects.
	u32 fx_start[2], fx_end[2];
	for (int c = 0; c < 2; c++)
	{
		const V_Core& core = Cores[c];
		fx_start[c] = 1;
		fx_end[c] = 0;
		if (core.FxEnable && core.EffectsStartA < core.EffectsEndA && !EmuConfig.SPU2.LightweightMode)
		{
			fx_start[c] = core.EffectsStartA & 0x3fffff;
			fx_end[c] = (core.EffectsEndA & 0x3fffff) | 0xffff;
			if (BLOCK_RULE(2) && (fx_start[c] < SPU2_DYN_MEMLINE || fx_end[c] > 0xfffff))
				return false;
		}
	}
	const u32 reach = 2 * count + 16; // a word for each sample at most, and the headers
	const auto quiet = [&](u32 address) {
		const u32 from = address & 0xFFFF8, to = from + reach;
		return ((from >= SPU2_DYN_MEMLINE && to <= 0xfffff) || !BLOCK_RULE(3)) &&
			(((to < fx_start[0] || from > fx_end[0]) && (to < fx_start[1] || from > fx_end[1])) || !BLOCK_RULE(2));
	};
	for (const V_Core& core : Cores)
		for (const V_Voice& vc : core.Voices)
			if (!quiet(vc.NextA) || !quiet(vc.LoopStartA) || vc.DecPosWrite - vc.DecPosRead > 16 || static_cast<u32>(vc.SP) > 0xfff)
				return false;
	return true;
}

bool spu2MixBlock(u32 count)
{
	if (IsDevBuild || count < 4 || count > SPU2_MIX_BLOCK || !CanMixBlock(count))
		return false;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_block_break < 0)
		return false;
	s_blocks_made++;
#endif
	const auto interp_mode = EmuConfig.SPU2.InterpolationMode;
	const u16 out = OutPos;
	StereoOut32 input[2][SPU2_MIX_BLOCK];
	for (u32 i = 0; i < count; i++)
	{
		OutPos = (out + i) & 0x1ff;
		input[0][i] = ApplyVolume(Cores[0].ReadInput(), Cores[0].InpVol);
		input[1][i] = ApplyVolume(Cores[1].ReadInput(), Cores[1].InpVol);
	}
	OutPos = out;

	BlockMix mix[2];
	std::memset(mix, 0, sizeof(mix));
	for (uint c = 0; c < 2; c++)
	{
		V_Core& core = Cores[c];
		s32 noise[SPU2_MIX_BLOCK], outx[2][SPU2_MIX_BLOCK];
		bool any_noise = false;
		for (const V_Voice& vc : core.Voices)
			any_noise |= vc.Noise;
		if (any_noise)
		{
			// (MixCore moves it on for good)
			const u32 old_count = core.NoiseCnt, old_out = core.NoiseOut;
			for (u32 i = 0; i < count; i++)
			{
				noise[i] = GetNoiseValues(core);
				if (BLOCK_RULE(5))
					UpdateNoise(core);
			}
			core.NoiseCnt = old_count;
			core.NoiseOut = old_out;
		}
		for (uint v = 0; v < V_Core::NumVoices; v++)
		{
			const bool next = v + 1 < V_Core::NumVoices && core.Voices[v + 1].Modulated;
			MixVoiceBlock(mix[c], c, v, count, interp_mode, noise, v && core.Voices[v].Modulated && BLOCK_RULE(4) ? outx[~v & 1] : nullptr, next ? outx[v & 1] : nullptr);
		}
	}

	for (u32 i = 0; i < count; i++)
	{
		Cycles++;
		const VoiceMixSet voices[2] = {
			{StereoOut32(mix[0].dryL[i], mix[0].dryR[i]), StereoOut32(mix[0].wetL[i], mix[0].wetR[i])},
			{StereoOut32(mix[1].dryL[i], mix[1].dryR[i]), StereoOut32(mix[1].wetL[i], mix[1].wetR[i])}};
		StereoOut32 Ext(MixCore(0, voices[0], input[0][i], StereoOut32::Empty, false));
		Ext = Cores[0].Mute ? StereoOut32::Empty : ApplyVolume(clamp_mix(Ext), Cores[0].MasterVol);
		spu2M_WriteFast(0x800 + OutPos, Ext.Left, false);
		spu2M_WriteFast(0xA00 + OutPos, Ext.Right, false);
		Ext = ApplyVolume(Ext, Cores[1].ExtVol);
		const StereoOut32 Out(MixCore(1, voices[1], input[1][i], Ext, false));
		spu2Output(ApplyVolume(clamp_mix(Out), Cores[1].MasterVol));
		OutPos = (OutPos + 1) & 0x1ff;
	}
	return true;
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include "MixBlockTests.inl"
#endif

MULTI_ISA_UNSHARED_END
