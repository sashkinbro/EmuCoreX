// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "IopThread/OwnerAsserts.h"
#include "SPU2/spu2.h"
#include "SPU2/defs.h"
#include "SPU2/Debug.h"
#include "SPU2/Dma.h"
#include "Common.h"
#include "IopCounters.h"
#include "IopHw.h"
#include "IopMem.h"
#include "DEV9/ACJV.h"
#include "Host/AudioStream.h"
#include "Host.h"
#include "GS/GSCapture.h"
#include "MTGS.h"
#include "R3000A.h"
#include "VMManager.h"

#include "common/Error.h"
#include "common/Console.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <vector>

const StereoOut32 StereoOut32::Empty(0, 0);

namespace SPU2
{
	static void CreateOutputStream();
	static void UpdateSampleRate();
	static float GetNominalRate();
	static void InternalReset(bool psxmode);
} // namespace SPU2

u64 lClocks = 0;

static bool s_audio_capture_active = false;
static bool s_psxmode = false;
static bool s_output_muted = false;

static std::unique_ptr<AudioStream> s_output_stream;
static std::atomic<AudioBackend> s_output_backend{AudioBackend::Null};
static std::array<float, AudioStream::CHUNK_SIZE * 2> s_current_chunk;
static u32 s_current_chunk_pos;
static u32 s_standard_volume = 0;
static u32 s_fast_forward_volume = 0;

float DCFilterIn[2], DCFilterOut[2];

u32 SPU2::GetConsoleSampleRate()
{
	return s_psxmode ? PSX_SAMPLE_RATE : (PSXCLK / 768);
}

static void EndWait();

// --------------------------------------------------------------------------------------
//  DMA 4/7 Callbacks from Core Emulator
// --------------------------------------------------------------------------------------


void SPU2readDMA4Mem(u16* pMem, u32 size) // size now in 16bit units
{
	IOP_SIDE_ASSERT();
	TimeUpdate(psxRegs.cycle);

	SPU2::FileLog("[%10d] SPU2 readDMA4Mem size %x\n", Cycles, size << 1);
	Cores[0].DoDMAread(pMem, size);
	EndWait();
}

void SPU2writeDMA4Mem(u16* pMem, u32 size) // size now in 16bit units
{
	IOP_SIDE_ASSERT();
	TimeUpdate(psxRegs.cycle);

	SPU2::FileLog("[%10d] SPU2 writeDMA4Mem size %x at address %x\n", Cycles, size << 1, Cores[0].TSA);

	Cores[0].DoDMAwrite(pMem, size);
	EndWait();
}

void SPU2interruptDMA4()
{
	SPU2::FileLog("[%10d] SPU2 interruptDMA4\n", Cycles);
	if (Cores[0].DmaMode)
		Cores[0].Regs.STATX |= 0x80;
	Cores[0].Regs.STATX &= ~0x400;
	Cores[0].TSA = Cores[0].ActiveTSA;
}

void SPU2interruptDMA7()
{
	SPU2::FileLog("[%10d] SPU2 interruptDMA7\n", Cycles);
	if (Cores[1].DmaMode)
		Cores[1].Regs.STATX |= 0x80;
	Cores[1].Regs.STATX &= ~0x400;
	Cores[1].TSA = Cores[1].ActiveTSA;
}

void SPU2readDMA7Mem(u16* pMem, u32 size)
{
	IOP_SIDE_ASSERT();
	TimeUpdate(psxRegs.cycle);

	SPU2::FileLog("[%10d] SPU2 readDMA7Mem size %x\n", Cycles, size << 1);
	Cores[1].DoDMAread(pMem, size);
	EndWait();
}

void SPU2writeDMA7Mem(u16* pMem, u32 size)
{
	IOP_SIDE_ASSERT();
	TimeUpdate(psxRegs.cycle);

	SPU2::FileLog("[%10d] SPU2 writeDMA7Mem size %x at address %x\n", Cycles, size << 1, Cores[1].TSA);

	Cores[1].DoDMAwrite(pMem, size);
	EndWait();
}

void SPU2::CreateOutputStream()
{
	// The stream the IOP thread writes is replaced: the CPU thread holds the IOP (IOP thread design 8.10).
	IOP_SIDE_ASSERT();
	// Initialize volume and mute settings on new session.
	if (!s_output_stream)
	{
		s_standard_volume = EmuConfig.SPU2.StandardVolume;
		s_fast_forward_volume = EmuConfig.SPU2.FastForwardVolume;
		s_output_muted = EmuConfig.SPU2.OutputMuted;
	}
	// Else persist volume through stream recreates.
	else if (!s_output_muted)
		SPU2::SaveOutputVolume();

	const u32 sample_rate = GetConsoleSampleRate();
	s_output_stream.reset();
	s_output_backend.store(AudioBackend::Null, std::memory_order_release);

	Error error;
	AudioBackend active_backend = EmuConfig.SPU2.Backend;
	s_output_stream = AudioStream::CreateStream(active_backend, sample_rate, EmuConfig.SPU2.StreamParameters,
		EmuConfig.SPU2.DriverName.c_str(), EmuConfig.SPU2.DeviceName.c_str(), EmuConfig.SPU2.IsTimeStretchEnabled(), &error);
#ifdef __ANDROID__
	if (!s_output_stream && active_backend == AudioBackend::OpenSLES)
	{
		const std::string opensles_error(error.GetDescription());
		Error fallback_error;
		active_backend = AudioBackend::SDL;
		s_output_stream = AudioStream::CreateStream(active_backend, sample_rate, EmuConfig.SPU2.StreamParameters,
			EmuConfig.SPU2.DriverName.c_str(), EmuConfig.SPU2.DeviceName.c_str(), EmuConfig.SPU2.IsTimeStretchEnabled(),
			&fallback_error);
		if (s_output_stream)
		{
			WARNING_LOG("OpenSL ES initialization failed ({}); using AAudio fallback.", opensles_error);
		}
		else
		{
			Error::SetStringFmt(&error, "OpenSL ES failed: {}; AAudio fallback failed: {}", opensles_error,
				fallback_error.GetDescription());
		}
	}
#endif
	if (!s_output_stream)
	{
		Host::ReportErrorAsync("Error",
			fmt::format("Failed to create or configure audio stream, falling back to null output. The error was:\n{}",
				error.GetDescription()));

		s_output_stream = AudioStream::CreateNullStream(sample_rate, EmuConfig.SPU2.StreamParameters.buffer_ms);
	}
	else
	{
		s_output_backend.store(active_backend, std::memory_order_release);
	}

	SPU2::UpdateOutputVolume();
	s_output_stream->SetNominalRate(GetNominalRate());
	s_output_stream->SetPaused(VMManager::GetState() == VMState::Paused);
}

void SPU2::UpdateSampleRate()
{
	if (s_output_stream && s_output_stream->GetSampleRate() == GetConsoleSampleRate())
		return;

	CreateOutputStream();

	// Can't be capturing when the sample rate changes.
	if (IsAudioCaptureActive())
	{
		MTGS::RunOnGSThread(&GSEndCapture);
		MTGS::WaitGS(false, false, false);
	}
}

u32 SPU2::GetOutputVolume()
{
	return s_output_stream ? s_output_stream->GetOutputVolume() : 0;
}

AudioBackend SPU2::GetOutputBackend()
{
	return s_output_backend.load(std::memory_order_acquire);
}

void SPU2::SetOutputVolume(u32 volume)
{
	// The Android JNI setters call this from their own thread with no hold; the design leaves that race (8.10),
	// and this assert reports it in a Devel build running Lockstep.
	IOP_SIDE_ASSERT();
	if (VMManager::GetTargetSpeed() == 1.0f)
		s_standard_volume = volume;
	else
		s_fast_forward_volume = volume;

	if (s_output_stream)
		SPU2::UpdateOutputVolume();
}

float SPU2::GetNominalRate()
{
	// Adjust nominal rate when syncing to host.
	return VMManager::IsTargetSpeedAdjustedToHost() ? VMManager::GetTargetSpeed() : 1.0f;
}

bool SPU2::SetOutputMuted(const bool muted)
{
	// See SetOutputVolume.
	IOP_SIDE_ASSERT();
	// User setting takes precedence. Unmute not guaranteed by design.
	if (!s_output_stream || (!muted && EmuConfig.SPU2.OutputMuted))
		return false;

	if (muted == s_output_muted)
		return true;

	if (muted)
		SPU2::SaveOutputVolume();

	s_output_muted = muted;
	SPU2::UpdateOutputVolume();
	return true;
}

bool SPU2::IsOutputMuted()
{
	return s_output_muted;
}

void SPU2::UpdateOutputVolume()
{
	s_output_stream->SetOutputVolume(s_output_muted ?
										 0 : (VMManager::GetTargetSpeed() == 1.0f ?
										 	s_standard_volume : s_fast_forward_volume));
}

void SPU2::SaveOutputVolume()
{
	if (!s_output_muted)
	{
		if (VMManager::GetTargetSpeed() == 1.0f)
			s_standard_volume = GetOutputVolume();
		else
			s_fast_forward_volume = GetOutputVolume();
	}
}

void SPU2::SetOutputPaused(bool paused)
{
	s_output_stream->SetPaused(paused);
}

void SPU2::SetAudioCaptureActive(bool active)
{
	s_audio_capture_active = active;
}

bool SPU2::IsAudioCaptureActive()
{
	return s_audio_capture_active;
}

void SPU2::InternalReset(bool psxmode)
{
	spu2Mix = MULTI_ISA_SELECT(spu2Mix);
	spu2MixBlock = MULTI_ISA_SELECT(spu2MixBlock);
	ReverbDownsample = MULTI_ISA_SELECT(ReverbDownsample);
	ReverbUpsample = MULTI_ISA_SELECT(ReverbUpsample);

	s_current_chunk_pos = 0;
	s_psxmode = psxmode;
	if (!s_psxmode)
	{
		memset(spu2regs, 0, 0x010000);
		memset(_spu2mem, 0, 0x200000);
		memset(_spu2mem + 0x2800, 7, 0x10); // from BIOS reversal. Locks the voices so they don't run free.
		memset(_spu2mem + 0xe870, 7, 0x10); // Loop which gets left over by the BIOS, Megaman X7 relies on it being there.

		memset(DCFilterIn, 0, sizeof(DCFilterIn));
		memset(DCFilterOut, 0, sizeof(DCFilterOut));

		Spdif.Info = 0; // Reset IRQ Status if it got set in a previously run game

		Cores[0].Init(0);
		Cores[1].Init(1);
	}
}

void SPU2::Reset(bool psxmode)
{
	InternalReset(psxmode);
	UpdateSampleRate();
}

void SPU2::OnTargetSpeedChanged()
{
	IOP_SIDE_ASSERT();
	if (!s_output_stream)
		return;

	if (!s_output_stream->IsStretchEnabled())
	{
		s_output_stream->EmptyBuffer();
		s_current_chunk_pos = 0;
	}

	s_output_stream->SetNominalRate(GetNominalRate());

	// Flipped save as speed has already changed.
	if (!s_output_muted)
	{
		if (VMManager::GetTargetSpeed() == 1.0f)
		{
			s_fast_forward_volume = GetOutputVolume();
			s_output_stream->SetOutputVolume(s_standard_volume);
		}
		else
		{
			s_standard_volume = GetOutputVolume();
			s_output_stream->SetOutputVolume(s_fast_forward_volume);
		}
	}
}

bool SPU2::Open()
{
#ifdef ECX_DEVBUILD
	if (SPU2::AccessLog())
		SPU2::OpenFileLog();
#endif

#ifdef ECX_DEVBUILD
	DMALogOpen();

	FileLog("[%10d] SPU2 Open\n", Cycles);
#endif

	lClocks = psxRegs.cycle;

	InternalReset(false);

	CreateOutputStream();
#ifdef ECX_DEVBUILD
	WaveDump::Open();
#endif

	return true;
}

void SPU2::Close()
{
	FileLog("[%10d] SPU2 Close\n", Cycles);

	s_output_stream.reset();
	s_output_backend.store(AudioBackend::Null, std::memory_order_release);

#ifdef ECX_DEVBUILD
	WaveDump::Close();
	DMALogClose();

	DoFullDump();
	CloseFileLog();
#endif
}

bool SPU2::IsRunningPSXMode()
{
	return s_psxmode;
}

void SPU2::CheckForConfigChanges(const EcxConfig& old_config)
{
	IOP_SIDE_ASSERT();
	const EcxConfig::SPU2Options& opts = EmuConfig.SPU2;
	const EcxConfig::SPU2Options& old_opts = old_config.SPU2;

	// No need to reinit for volume change.
	if (opts.OutputMuted != old_opts.OutputMuted)
		SPU2::SetOutputMuted(opts.OutputMuted);

	bool volume_settings_changed = false;
	if (opts.StandardVolume != old_opts.StandardVolume)
	{
		s_standard_volume = opts.StandardVolume;
		volume_settings_changed = true;
	}

	if (opts.FastForwardVolume != old_opts.FastForwardVolume)
	{
		s_fast_forward_volume = opts.FastForwardVolume;
		volume_settings_changed = true;
	}

	if (volume_settings_changed)
		SPU2::UpdateOutputVolume();

	// Things which require re-initialzing the output.
	if (opts.Backend != old_opts.Backend ||
		opts.StreamParameters != old_opts.StreamParameters ||
		opts.DriverName != old_opts.DriverName ||
		opts.DeviceName != old_opts.DeviceName)
	{
		CreateOutputStream();
	}
	else if (opts.IsTimeStretchEnabled() != old_opts.IsTimeStretchEnabled())
	{
		s_output_stream->SetStretchEnabled(opts.IsTimeStretchEnabled());
	}

#ifdef ECX_DEVBUILD
	// AccessLog controls file output.
	if (opts.AccessLog != old_opts.AccessLog)
	{
		if (AccessLog())
			OpenFileLog();
		else
			CloseFileLog();
	}
#endif
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern std::vector<StereoOut32>* g_spu2TestOutput;
int g_spu2WaitRule = 0; // 1: never wait, 2: a refill of a stream may wait as well, 3: an access does not end the waiting
#define WAIT_RULE(n) (g_spu2WaitRule != (n))
#else
#define WAIT_RULE(n) true
#endif

// How many samples may wait at most. More than a block of the mixer only where MixIdle() is called: elsewhere the wait would
// make one long stop out of several short ones.
static std::atomic<u32> s_longest_wait{SPU2_MIX_BLOCK};

void SPU2::SetIdleMixing(bool enabled)
{
	s_longest_wait.store(enabled ? SPU2_MIX_BLOCK * 8 : SPU2_MIX_BLOCK, std::memory_order_relaxed);
}

u32 SPU2waitTicks()
{
	// Interrupts and transfers are checked sample by sample, as are the rarer modes and what
	// else lives off this counter (DEV9async).
	if (!WAIT_RULE(1) || s_psxmode || (PlayMode & 14) || EmuConfig.DEV9.EthEnable || EmuConfig.DEV9.HddEnable || !ACJV::GetGameId().empty())
		return 1;
	bool stream = false;
	for (const V_Core& core : Cores)
	{
		if (core.IRQEnable || core.DMAICounter > 0 || core.InputDataTransferred)
			return 1;
		stream |= core.InputDataLeft >= 0x100;
	}
	// A stream is refilled at every 0x80th sample, from memory that the IOP may change after that.
	const u32 refill = ((0x80 - (OutPos & 0x7f)) & 0x7f) + 1;
	const u32 longest = s_longest_wait.load(std::memory_order_relaxed);
	return stream && WAIT_RULE(2) ? std::min(refill, longest) : longest;
}

bool SPU2::MixIdle(u32 samples)
{
	// What would be told to the IOP has its own time, not the one when there is nothing else to do. (Its event comes with
	// every sample then, so there is hardly anything to mix.)
	if (SPU2waitTicks() == 1)
		return false;
	const s32 due = static_cast<s32>(psxRegs.cycle - static_cast<u32>(lClocks)) / 768;
	if (due < static_cast<s32>(samples))
		return false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (!g_spu2TestOutput)
#endif
	if (!s_output_stream) // the machine is being closed
		return false;
	TimeUpdate(lClocks + samples * 768);
	return true;
}

// After an access of the IOP: what it started may not be able to wait any more.
static void EndWait()
{
	if (psxCounters[6].deltaCycles <= psxCounters[6].rate || !WAIT_RULE(3))
		return;
	const s32 left = std::max<s32>(static_cast<u32>(lClocks) + psxCounters[6].rate * SPU2waitTicks() - psxRegs.cycle, 1);
	if (static_cast<s32>(psxCounters[6].startCycle + psxCounters[6].deltaCycles - psxRegs.cycle) > left)
	{
		CounterUpdate(left);
		psxSetNextBranch(psxRegs.cycle, left);
	}
}

void SPU2async()
{
	IOP_SIDE_ASSERT();
	TimeUpdate(psxRegs.cycle);
}

u16 SPU2read(u32 rmem)
{
	IOP_SIDE_ASSERT();

	u16 ret = 0xDEAD;
	u32 core = 0;
	const u32 mem = rmem & 0xFFFF;
	u32 omem = mem;

	if (mem & 0x400)
	{
		omem ^= 0x400;
		core = 1;
	}

	if (omem == 0x1f9001AC)
	{
		TimeUpdate(psxRegs.cycle); // the word may be one the mixer writes
		Cores[core].ActiveTSA = Cores[core].TSA;
		for (int i = 0; i < 2; i++)
		{
			if (Cores[i].IRQEnable && (Cores[i].IRQA == Cores[core].ActiveTSA))
			{
				SetIrqCall(i);
			}
		}
		ret = Cores[core].DmaRead();
	}
	else
	{
		TimeUpdate(psxRegs.cycle);

		if (rmem >> 16 == 0x1f80)
		{
			ret = Cores[0].ReadRegPS1(rmem);
		}
		else if (mem >= 0x800)
		{
			ret = spu2Ru16(mem);
			if (SPU2::MsgToConsole())
				SPU2::ConLog("* SPU2: Read from reg>=0x800: %x value %x\n", mem, ret);
		}
		else
		{
			ret = *(regtable[(mem >> 1)]);
#ifdef ECX_DEVBUILD
			//FileLog("[%10d] SPU2 read mem %x (core %d, register %x): %x\n",Cycles, mem, core, (omem & 0x7ff), ret);
			SPU2::WriteRegLog("read", rmem, ret);
#endif
		}
	}

	return ret;
}

void SPU2write(u32 rmem, u16 value)
{
	IOP_SIDE_ASSERT();

	// Note: Reverb/Effects are very sensitive to having precise update timings.
	// If the SPU2 isn't in in sync with the IOP, samples can end up playing at rather
	// incorrect pitches and loop lengths.

	TimeUpdate(psxRegs.cycle);

	if (rmem >> 16 == 0x1f80)
		Cores[0].WriteRegPS1(rmem, value);
	else
	{
#ifdef ECX_DEVBUILD
		SPU2::WriteRegLog("write", rmem, value);
#endif
		SPU2_FastWrite(rmem, value);
	}
	EndWait();
}

s32 SPU2freeze(FreezeAction mode, freezeData* data)
{
	pxAssume(data != nullptr);
	if (!data)
	{
		printf("SPU2 savestate null pointer!\n");
		return -1;
	}

	if (mode == FreezeAction::Size)
	{
		data->size = SPU2Savestate::SizeIt();
		return 0;
	}

	pxAssume(mode == FreezeAction::Load || mode == FreezeAction::Save);

	if (data->data == nullptr)
	{
		printf("SPU2 savestate null pointer!\n");
		return -1;
	}

	auto& spud = (SPU2Savestate::DataBlock&)*(data->data);

	switch (mode)
	{
		case FreezeAction::Load:
			return SPU2Savestate::ThawIt(spud);
		case FreezeAction::Save:
			TimeUpdate(psxRegs.cycle); // the samples that wait for the counter event
			return SPU2Savestate::FreezeIt(spud);

			jNO_DEFAULT;
	}

	// technically unreachable, but kills a warning:
	return 0;
}

static void DCFilter(float *input)
{
	// A simple DC blocking high-pass filter
	// Implementation from http://peabody.sapp.org/class/dmp2/lab/dcblock/
	float output[2];
	output[0] = (input[0] - DCFilterIn[0] + ((0.995f * DCFilterOut[0])));
	output[1] = (input[1] - DCFilterIn[1] + ((0.995f * DCFilterOut[1])));

	DCFilterIn[0] = input[0];
	DCFilterIn[1] = input[1];
	DCFilterOut[0] = output[0];
	DCFilterOut[1] = output[1];

	input[0] = output[0];
	input[1] = output[1];
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
std::vector<StereoOut32>* g_spu2TestOutput = nullptr; // where a test wants the samples instead of the stream
#endif

__forceinline void spu2Output(StereoOut32 out)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (g_spu2TestOutput)
	{
		g_spu2TestOutput->push_back(out);
		return;
	}
#endif
	float conv[2];

	conv[0] = static_cast<float>(clamp_mix(out.Left)) / INT16_MAX;
	conv[1] = static_cast<float>(clamp_mix(out.Right)) / INT16_MAX;

	/* Some games pause voices with the volume left on leaving us with
     * significant DC offset, so we filter it out (e.x. SSX 3)*/
	DCFilter(conv);

	s_current_chunk[s_current_chunk_pos++] = conv[0];
	s_current_chunk[s_current_chunk_pos++] = conv[1];
	if (s_current_chunk_pos == s_current_chunk.size())
	{
		s_current_chunk_pos = 0;

		s_output_stream->WriteChunk(s_current_chunk.data());

		if (SPU2::IsAudioCaptureActive()) [[unlikely]]
			GSCapture::DeliverAudioPacket(s_current_chunk.data());
	}
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include "WaitTests.inl"
#endif
