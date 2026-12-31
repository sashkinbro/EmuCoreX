// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "Gif_Unit.h"
#include "MTGS.h"
#include "MTVU.h"
#include "VMManager.h"
#include "Vif_Dynarec.h"
#include "VU1Fingerprint.h"


#include <thread>
#include <utility>
#ifdef __linux__
#include <unistd.h>
#endif

#define MTVU_ALWAYS_KICK 0
#define MTVU_SYNC_MODE 0

// Rounds up a size in bytes for size in u32's
static __fi u32 size_u32(u32 x) { return (x + 3) >> 2; }

enum MTVU_EVENT
{
	MTVU_VU_EXECUTE,     // Execute VU program
	MTVU_VU_WRITE_MICRO, // Write to VU micro-mem
	MTVU_VU_WRITE_DATA,  // Write to VU data-mem
	MTVU_VU_WRITE_VIREGS,// Write to VU registers
	MTVU_VU_WRITE_VFREGS,// Write to VU registers
	MTVU_VIF_WRITE_COL,  // Write to Vif col reg
	MTVU_VIF_WRITE_ROW,  // Write to Vif row reg
	MTVU_VIF_UNPACK,     // Execute Vif Unpack
	MTVU_NULL_PACKET,    // Go back to beginning of buffer
	MTVU_RESET
};

// Called on Saving/Loading states...
bool SaveStateBase::mtvuFreeze()
{
	if (!FreezeTag("MTVU"))
		return false;

	pxAssert(vu1Thread.IsDone());
	if (!IsSaving())
	{
		vu1Thread.Reset();
		// VU1 memory/registers are shared with the CPU thread. Keep the worker
		// idle until all archive entries have been restored; queued writes here
		// can overwrite the newly loaded memory with the pre-load contents.
	}
	for (size_t i = 0; i < 4; ++i)
	{
		unsigned int v = vu1Thread.vuCycles[i].load();
		Freeze(v);
		if (!IsSaving())
			vu1Thread.vuCycles[i].store(v);
	}

	u32 gsInterrupts = vu1Thread.mtvuInterrupts.load();
	if (IsSaving() && vu1Thread.HasPendingVUEnd())
		gsInterrupts |= VU_Thread::InterruptFlagVUEBit;
	Freeze(gsInterrupts);
	vu1Thread.mtvuInterrupts.store(gsInterrupts);
	u64 gsSignal = vu1Thread.gsSignal.load();
	Freeze(gsSignal);
	vu1Thread.gsSignal.store(gsSignal);
	u64 gsLabel = vu1Thread.gsLabel.load();
	Freeze(gsLabel);
	vu1Thread.gsLabel.store(gsLabel);

	Freeze(vu1Thread.vuCycleIdx);
	return IsOkay();
}

void MTVU_ResyncAfterStateLoad()
{
	if (!THREAD_VU1)
		return;

	// Only the VIF unpack masks have private worker copies. VU1 memory and
	// registers were restored in place, and PreLoadPrep cleared the JIT caches.
	vu1Thread.WriteCol(vif1);
	vu1Thread.WriteRow(vif1);
	vu1Thread.WaitVU(SYNCPROF_CALLER(Internal));
}

VU_Thread::VU_Thread()
{
	Reset();
}

VU_Thread::~VU_Thread()
{
	Close();
}

void VU_Thread::Open()
{
	if (IsOpen())
		return;

	Reset();
	semaEvent.Reset();
	SYNCPROF_SET_TAG(semaEvent, Mtvu);
	m_shutdown_flag.store(false, std::memory_order_release);
	m_thread.SetStackSize(VMManager::EMU_THREAD_STACK_SIZE);
	m_thread.Start([this]() { ExecuteRingBuffer(); });
}

void VU_Thread::Close()
{
	if (!IsOpen())
		return;

	m_shutdown_flag.store(true, std::memory_order_release);
	semaEvent.NotifyOfWork();
	m_thread.Join();
}

static MTGS::ReadSpinLearner s_vu_wait_spin_learner;

void VU_Thread::Reset()
{
	vuCycleIdx = 0;
	m_ato_write_pos = 0;
	m_write_pos = 0;
	m_read_pos = 0;
	m_ato_read_sequence = 0;
	m_read_sequence = 0;
	m_write_sequence = 0;
	m_cached_read_sequence = 0;
	m_committed_write_pos = 0;
	m_safe_end = 0;
	m_batch_depth = 0;
	s_vu_wait_spin_learner.Reset();
	std::memset(&vif, 0, sizeof(vif));
	std::memset(&vifRegs, 0, sizeof(vifRegs));
	for (size_t i = 0; i < 4; ++i)
		vu1Thread.vuCycles[i] = 0;
	vu1Thread.m_ato_ends.store(0, std::memory_order_relaxed);
	vu1Thread.m_ends_seen = 0;
	vu1Thread.mtvuInterrupts = 0;
}

void VU_Thread::ExecuteRingBuffer()
{
	Threading::SetNameOfCurrentThread("MTVU");

	// Set VU1 thread to slightly higher priority for better performance
#ifdef __linux__
	Threading::ThreadHandle::GetForCallingThread().SetNicePriority(-4);
#endif

	for (;;)
	{
		semaEvent.WaitForWorkWithSpin();
		if (m_shutdown_flag.load(std::memory_order_acquire))
			break;

		constexpr u32 READ_POS_PUBLISH_BATCH_WORDS = _16kb / sizeof(u32);
		// The place is kept here, not in the object: the packets are read from it, so that the compiler would have to
		// write and read it again for nearly every word. What was read since the last time it was published goes over
		// the end of the buffer at most once: a packet is far shorter than the buffer.
		s32 pos = m_read_pos;
		s32 published_pos = pos;
		const auto publish = [&]() {
			m_read_sequence += static_cast<u32>(pos - published_pos) & (buffer_size - 1);
			published_pos = pos;
			CommitReadPos();
		};
		const auto read = [&]() { return buffer[pos++]; };
		const auto copy = [&](void* dest, u32 size) {
			memcpy(dest, &buffer[pos], size);
			pos += size_u32(size);
		};
		s32 committed_write_pos = GetWritePos();
		for (;;)
		{
			// The acquire which captured committed_write_pos makes every packet up to
			// that position visible. Drain the snapshot without reloading the producer's
			// cache line for every packet, then acquire a new snapshot before sleeping.
			while (pos != committed_write_pos)
			{
				const s32 packet_pos = pos;
				const u32 tag = read();
				if (tag == MTVU_VIF_UNPACK) [[likely]] // nine of ten packets
				{
					const nVifUnpackKey& key = reinterpret_cast<const nVifUnpackKey&>(buffer[pos]);
					const u32 words = buffer[pos + size_u32(sizeof(key))];
					const s32 after = pos + size_u32(sizeof(key)) + 1;
					const s32 data = VIF_RULE(6) ? AlignData(after) : after;
					pos = AlignData(after) + words;
					dVifUnpackMTVU(key, reinterpret_cast<const u8*>(&buffer[data]), vif);
				}
				else switch (tag)
				{
				case MTVU_VU_EXECUTE:
				{
					VU1.cycle = 0;
					s32 addr = read();
					vifRegs.top = read();
					vifRegs.itop = read();
					vuFBRST = read();
					if (addr != -1)
						VU1.VI[REG_TPC].UL = addr & 0x7FF;
					CpuVU1->SetStartPC(VU1.VI[REG_TPC].UL << 3);

					// Publish consumed ring words before a potentially long VU1 program so EE
					// does not stall waiting on up to 16 KiB of already-read space.
					// (this packet is counted when it is done)
					if (published_pos != packet_pos)
					{
						const s32 after = std::exchange(pos, packet_pos);
						publish();
						pos = after;
					}

					CpuVU1->Execute(vu1RunCycles);

					gifUnit.gifPath[GIF_PATH_1].FinishGSPacketMTVU();
					semaXGkick.Post();
					vuCycles[vuCycleIdx].store(VU1.cycle, std::memory_order_relaxed);
					vuCycleIdx = (vuCycleIdx + 1) & 3;
					break;
				}
				case MTVU_VU_WRITE_MICRO:
				{
					u32 vu_micro_addr = read();
					u32 size = read();
					CpuVU1->Clear(vu_micro_addr, size);
					copy(&VU1.Micro[vu_micro_addr], size);
					if (VU1Fingerprint::Enabled())
					{
						VU1Fingerprint::OnUpload(1, vu_micro_addr, &VU1.Micro[vu_micro_addr], size);
					}
					break;
				}
				case MTVU_VU_WRITE_DATA:
				{
					u32 vu_data_addr = read();
					u32 size = read();
					copy(&VU1.Mem[vu_data_addr], size);
					break;
				}
				case MTVU_VU_WRITE_VIREGS:
					copy(&VU1.VI, sizeof(VU1.VI));
					break;
				case MTVU_VU_WRITE_VFREGS:
					copy(&VU1.VF, sizeof(VU1.VF));
					break;
				case MTVU_VIF_WRITE_COL:
					copy(&vif.MaskCol, sizeof(vif.MaskCol));
					break;
				case MTVU_VIF_WRITE_ROW:
					copy(&vif.MaskRow, sizeof(vif.MaskRow));
					break;
				case MTVU_NULL_PACKET:
					pos = 0;
					if (!VIF_RULE(7))
						published_pos = 0;
					break;
					jNO_DEFAULT;
				}

				if ((static_cast<u32>(pos - published_pos) & (buffer_size - 1)) >= READ_POS_PUBLISH_BATCH_WORDS)
					publish();
			}

			const s32 next_committed_write_pos = GetWritePos();
			if (next_committed_write_pos == committed_write_pos)
				break;
			committed_write_pos = next_committed_write_pos;
		}

		// Make IsDone()/WaitVU and the producer observe the exact final position.
		m_read_pos = pos;
		if (published_pos != pos)
			publish();
	}

	semaEvent.Kill();
}


// Should only be called by ReserveSpaceSlow()
__ri void VU_Thread::WaitOnSize(s32 size)
{
#ifdef EMUCOREX_SYNC_PROF
	SyncProf::BlockTimer prof(SyncProf::SiteVuWaitOnSize, false);
#endif
	const u64 pending_write_sequence = m_write_sequence + UncommittedWords();
	for (;;)
	{
		const u64 cached_used_words = pending_write_sequence - m_cached_read_sequence;
		pxAssert(cached_used_words <= static_cast<u64>(buffer_size));
		if ((cached_used_words + static_cast<u64>(size) + SAFETY_WORDS) < static_cast<u64>(buffer_size))
			break;

		m_cached_read_sequence = m_ato_read_sequence.load(std::memory_order_acquire);
		const u64 used_words = pending_write_sequence - m_cached_read_sequence;
		pxAssert(used_words <= static_cast<u64>(buffer_size));
		if ((used_words + static_cast<u64>(size) + SAFETY_WORDS) < static_cast<u64>(buffer_size))
			break;

		{          // Let MTVU run to free up buffer space
#ifdef EMUCOREX_SYNC_PROF
			prof.Arm();
#endif
			if (m_write_pos != m_committed_write_pos)
				CommitWritePos();
			KickStart();
			// Locking might trigger a full flush of the ring buffer. Yield
			// will be more aggressive, and only flush the minimal size.
			// Performance will be smoother but it will consume extra CPU cycle
			// on the EE thread (not an issue on 4 cores).
			std::this_thread::yield();
		}
	}
}

// Makes sure theres enough room in the ring buffer
// to write a continuous 'size * sizeof(u32)' bytes
__ri void VU_Thread::ReserveSpaceSlow(s32 size)
{
	pxAssert(m_write_pos < buffer_size);
	pxAssert(size < buffer_size);
	pxAssert(size > 0);

	if (m_write_pos + size > (buffer_size - 1))
	{
		// The sequence advances over the whole unused tail, not only the null
		// packet. Reserve that tail before wrapping so occupancy stays exact.
		WaitOnSize(buffer_size - m_write_pos);
		Write(MTVU_NULL_PACKET);
		// Reset local write pointer/position
		m_write_pos = 0;
		CommitWritePos();
		if (m_batch_depth > 0)
			KickStart();
	}

	WaitOnSize(size);
	m_safe_end = SafeEnd(m_write_pos, m_write_sequence + UncommittedWords() - m_cached_read_sequence);
}

// Use this when reading write_pos from vu thread
__fi s32 VU_Thread::GetWritePos()
{
	return m_ato_write_pos.load(std::memory_order_acquire);
}

// Gets the effective write pointer after
__fi u32* VU_Thread::GetWritePtr()
{
	pxAssert(m_write_pos < buffer_size);
	return &buffer[m_write_pos];
}

__fi u64 VU_Thread::UncommittedWords() const
{
	return (m_write_pos >= m_committed_write_pos) ?
		static_cast<u64>(m_write_pos - m_committed_write_pos) :
		static_cast<u64>(buffer_size - m_committed_write_pos + m_write_pos);
}

__fi void VU_Thread::CommitWritePos()
{
	const u64 committed_words = UncommittedWords();
	m_write_sequence += committed_words;
	m_committed_write_pos = m_write_pos;
	m_ato_write_pos.store(m_write_pos, std::memory_order_release);

	if (MTVU_ALWAYS_KICK)
		KickStart();
	if (MTVU_SYNC_MODE)
		WaitVU(SYNCPROF_CALLER(Internal));
}

__fi void VU_Thread::FlushPendingWrites()
{
	if (m_write_pos != m_committed_write_pos)
	{
		CommitWritePos();
		KickStart();
	}
}

__fi void VU_Thread::CommitOrDefer()
{
	if (m_batch_depth == 0 || MTVU_ALWAYS_KICK || MTVU_SYNC_MODE ||
		UncommittedWords() >= (_16kb / sizeof(u32)))
	{
		CommitWritePos();
		KickStart();
	}
}

__fi void VU_Thread::CommitReadPos()
{
	m_ato_read_sequence.store(m_read_sequence, std::memory_order_release);
}

__fi void VU_Thread::Write(u32 val)
{
	GetWritePtr()[0] = val;
	m_write_pos += 1;
}

__fi void VU_Thread::Write(const void* src, u32 size)
{
	memcpy(GetWritePtr(), src, size);
	m_write_pos += size_u32(size);
}

// Returns Average number of vu Cycles from last 4 runs
// Used for vu cycle stealing hack
u32 VU_Thread::Get_vuCycles()
{
	return (vuCycles[0].load(std::memory_order_relaxed) +
			vuCycles[1].load(std::memory_order_relaxed) +
			vuCycles[2].load(std::memory_order_relaxed) +
			vuCycles[3].load(std::memory_order_relaxed)) >>
		   2;
}

void VU_Thread::Apply_MTVUChanges(u32 interrupts)
{
	if (interrupts & InterruptFlagSignal)
	{
		std::atomic_thread_fence(std::memory_order_acquire);
		const u64 signal = gsSignal.load(std::memory_order_relaxed);
		// If load of signal was moved after clearing the flag, the other thread could write a new value before we load without noticing the double signal
		// Prevent that with release semantics
		mtvuInterrupts.fetch_and(~InterruptFlagSignal, std::memory_order_acq_rel);
		GUNIT_WARN("SIGNAL firing");
		const u32 signalMsk = (u32)(signal >> 32);
		const u32 signalData = (u32)signal;
		if (CSRreg.SIGNAL)
		{
			GUNIT_WARN("Queue SIGNAL");
			gifUnit.gsSIGNAL.queued = true;
			//DevCon.Warning("Firing pending signal");
			gifUnit.gsSIGNAL.data[0] = signalData;
			gifUnit.gsSIGNAL.data[1] = signalMsk;
		}
		else
		{
			CSRreg.SIGNAL = true;
			GSSIGLBLID.SIGID = (GSSIGLBLID.SIGID & ~signalMsk) | (signalData & signalMsk);

			if (!GSIMR.SIGMSK)
				gsIrq();
		}
	}
	if (interrupts & InterruptFlagFinish)
	{
		mtvuInterrupts.fetch_and(~InterruptFlagFinish, std::memory_order_acq_rel);
		GUNIT_WARN("Finish firing");
		gifUnit.gsFINISH.gsFINISHFired = false;
		gifUnit.gsFINISH.gsFINISHPending = true;

		if (!gifUnit.checkPaths(false, true, true, true))
			Gif_FinishIRQ();
	}
	if (interrupts & InterruptFlagLabel)
	{
		mtvuInterrupts.fetch_and(~InterruptFlagLabel, std::memory_order_acq_rel);
		// If other thread updates gsLabel for a second interrupt, that's okay.  Worst case we think there's a label interrupt but gsLabel is 0
		// We do not want the exchange of gsLabel to move ahead of clearing the flag, or the other thread could add more work before we clear the flag, resulting in an update with the flag unset
		// acquire semantics should supply that guarantee
		const u64 label = gsLabel.exchange(0, std::memory_order_relaxed);
		GUNIT_WARN("LABEL firing");
		const u32 labelMsk = (u32)(label >> 32);
		const u32 labelData = (u32)label;
		GSSIGLBLID.LBLID = (GSSIGLBLID.LBLID & ~labelMsk) | (labelData & labelMsk);
	}
	if (interrupts & InterruptFlagVUEBit)
	{
		mtvuInterrupts.fetch_and(~InterruptFlagVUEBit, std::memory_order_acq_rel);

		if(INSTANT_VU1)
			VU0.VI[REG_VPU_STAT].UL &= ~0xFF00;
		//DevCon.Warning("E-Bit registered %x", VU0.VI[REG_VPU_STAT].UL);
	}
	if (interrupts & InterruptFlagVUTBit)
	{
		mtvuInterrupts.fetch_and(~InterruptFlagVUTBit, std::memory_order_acq_rel);
		VU0.VI[REG_VPU_STAT].UL &= ~0xFF00;
		VU0.VI[REG_VPU_STAT].UL |= 0x0400;
		//DevCon.Warning("T-Bit registered %x", VU0.VI[REG_VPU_STAT].UL);
		hwIntcIrq(7);
	}
}

void VU_Thread::KickStart()
{
#ifdef EMUCOREX_SYNC_PROF
	SyncProf::Count(SyncProf::SiteVuKick);
#endif
	semaEvent.NotifyOfWork();
}

bool VU_Thread::IsDone()
{
	return (m_write_pos == m_committed_write_pos) &&
		(m_ato_read_sequence.load(std::memory_order_acquire) == m_write_sequence);
}

void VU_Thread::WaitVU(SYNCPROF_CALLER_DEF)
{
	MTVU_LOG("MTVU - WaitVU!");
	FlushPendingWrites();
	const bool need_wait = !IsDone();
#ifdef EMUCOREX_SYNC_PROF
	SyncProf::BlockTimer prof(SyncProf::SiteWaitVUFirst + static_cast<uint32_t>(sp_caller), need_wait);
#endif
	if (need_wait && s_vu_wait_spin_learner.ShouldSpin())
	{
		const u64 freq = GetTickFrequency();
		const u64 t0 = GetCPUTicks();
		semaEvent.WaitForEmptyWithSpin();
		if (freq > 0)
		{
			const u64 elapsed_ns = ((GetCPUTicks() - t0) * 1'000'000'000ULL) / freq;
			s_vu_wait_spin_learner.RecordResult(elapsed_ns <= SPIN_TIME_NS);
		}
	}
	else
	{
		semaEvent.WaitForEmpty();
	}
}

void VU_Thread::ExecuteVU(u32 vu_addr, u32 vif_top, u32 vif_itop, u32 fbrst)
{
	MTVU_LOG("MTVU - ExecuteVU!");
#ifdef EMUCOREX_SYNC_PROF
	SyncProf::Count(SyncProf::SiteVuExecute);
#endif
	Get_MTVUChanges(); // Clear any pending interrupts
	ReserveSpace(5);
	Write(MTVU_VU_EXECUTE);
	Write(vu_addr);
	Write(vif_top);
	Write(vif_itop);
	Write(fbrst);
	CommitWritePos();
	gifUnit.TransferGSPacketData(GIF_TRANS_MTVU, NULL, 0);
	KickStart();
	// The VU thread writes its cycle counts after every program: look at them only when they matter.
	const u32 cycles = (!INSTANT_VU1 || EmuConfig.Speedhacks.EECycleSkip) ? std::max(Get_vuCycles(), 4u) : 0;
	const u32 skip_cycles = std::min(cycles, 3000u) * EmuConfig.Speedhacks.EECycleSkip;
	cpuRegs.cycle += skip_cycles;
	VU0.cycle += skip_cycles;
	Get_MTVUChanges();

	if (!INSTANT_VU1)
	{
		VU0.VI[REG_VPU_STAT].UL |= 0x100;
		CPU_INT(VU_MTVU_BUSY, cycles);
	}
}

void VU_Thread::VifUnpack(vifStruct& _vif, VIFregisters& _vifRegs, const u8* data, u32 size)
{
	MTVU_LOG("MTVU - VifUnpack!");
	// (TOP and ITOP go with the program, nothing reads them before it)
	const u32 wl = _vifRegs.cycle.wl ? _vifRegs.cycle.wl : 256;
	const nVifUnpackKey key = nVifUnpackKey::Make(_vif, _vifRegs, _vifRegs.cycle.cl < wl);
	ReserveSpace(1 + size_u32(sizeof(key)) + 1 + DATA_ALIGN + size_u32(size));
	// (as Write() does, with the place read and written once)
	const s32 pos = m_write_pos, words = pos + 1 + size_u32(sizeof(key)), start = AlignData(words + 1);
	buffer[pos] = MTVU_VIF_UNPACK;
	std::memcpy(&buffer[pos + 1], &key, sizeof(key));
	buffer[words] = size_u32(size);
	StreamCopy(&buffer[start], data, size);
	m_write_pos = start + size_u32(size);
	CommitOrDefer();
}

const u32* VU_Thread::VifCodes(vifStruct& _vif, VIFregisters& _vifRegs, const u32* data, u32& words)
{
	constexpr u32 kFormats = 0xF777; // of the 16 ways to pack there are
	const u32 mask = _vifRegs.mask, mode = _vifRegs.mode & 0xff, tops = g_vifLoopRule != 8 ? _vifRegs.tops : 0;
	u32 cl = _vifRegs.cycle.cl, wl = _vifRegs.cycle.wl;
	u32 left = words, code = 0, unpacks = 0, unpack = 0, aligned = 0, addr = 0;
	const u32* at = data;
	s32 pos = m_write_pos;
	while (left)
	{
		const u32 next = *at, cmd = next >> 24;
		if (cmd - 0x60 < 0x20 && ((kFormats >> (cmd & 15)) & 1))
		{
			const u32 num = (next >> 16) & 0xff, rows = num ? num : 256, cycle = wl ? wl : 256;
			const bool fill = cl < cycle;
			const u32 read = fill ? cl * (rows / cycle) + std::min(rows % cycle, cl) : rows;
			const u32 size = (read * nVifT[cmd & 15] + 3) >> 2;
			if (size >= left || !size) // not all there, or nothing to read
				break;

			unpack = next;
			aligned = 4 - ((left - 1) & 3);
			addr = ((next + (((next >> 15) & 1) ? tops : 0)) << 4) & 0x3ff0;
			const u32 type = (cmd & 0x1f) | ((next >> 14) & 1) << 5;

			// (a word more than the data: see nVifUnpack())
			constexpr s32 kHead = 1 + sizeof(nVifUnpackKey) / sizeof(u32) + 1;
			const s32 needed = kHead + DATA_ALIGN + size + 1;
			if (pos + needed > m_safe_end) [[unlikely]]
			{
				m_write_pos = pos;
				ReserveSpaceSlow(needed);
				pos = m_write_pos;
			}
			u32* const out = &buffer[pos];
			const s32 start = AlignData(pos + kHead);
			out[0] = MTVU_VIF_UNPACK;
			// (nVifUnpackKey::Make())
			out[1] = type << 8 | num;
			out[2] = fill || (cmd & 0x10) ? mask : 0;
			out[3] = (wl << 24 | cl << 16 | aligned << 8 | mode) & ((type & 15) == 9 ? 0xFFFFFFFF : 0xFFFF01FF);
			out[4] = addr;
			out[5] = size + 1;
			StreamCopy(&buffer[start], at + 1, (size + 1) * sizeof(u32));
			pos = start + size + 1;
			if (static_cast<u32>(pos - m_committed_write_pos) >= _16kb / sizeof(u32)) [[unlikely]]
			{
				m_write_pos = pos;
				CommitOrDefer();
			}
			++unpacks;
			at += size + 1;
			left -= size + 1;
			code = next;
			continue;
		}
		if (cmd == 0)
		{
			// (MSKPATH3 stalls the NOP in front of it)
			if (left > 1 && (at[1] & 0x7f000001) == 0x06000001 && g_vifLoopRule != 2)
				break;
		}
		else if (cmd == 1)
		{
			cl = next & 0xff;
			wl = (next >> 8) & 0xff;
		}
		else
			break;
		code = next;
		++at;
		--left;
	}
	if (at == data)
		return data;

	if (g_vifLoopRule != 5)
		_vifRegs.code = code;
	_vifRegs.cycle.cl = static_cast<u8>(cl);
	_vifRegs.cycle.wl = static_cast<u8>(wl);
	if (unpacks)
	{
		m_write_pos = pos;
		if (m_batch_depth == 0 || MTVU_ALWAYS_KICK || MTVU_SYNC_MODE) [[unlikely]]
			CommitOrDefer();
		// What vifUnpackSetup() and nVifUnpack() leave behind the last one
		if (g_vifLoopRule != 7)
			_vif.unpackcalls += unpacks;
		_vif.tag.addr = addr;
		_vif.tag.size = 0;
		_vif.tag.cmd = unpack >> 24;
		_vif.cl = 0;
		_vif.usn = static_cast<u8>((unpack >> 14) & 1);
		_vif.start_aligned = static_cast<u8>(aligned);
		_vifRegs.num = 0;
	}
	words = left;
	return at;
}

void VU_Thread::WriteMicroMem(u32 vu_micro_addr, const void* data, u32 size)
{
	MTVU_LOG("MTVU - WriteMicroMem!");
	ReserveSpace(3 + size_u32(size));
	Write(MTVU_VU_WRITE_MICRO);
	Write(vu_micro_addr);
	Write(size);
	Write(data, size);
	CommitOrDefer();
}

void VU_Thread::WriteDataMem(u32 vu_data_addr, const void* data, u32 size)
{
	MTVU_LOG("MTVU - WriteDataMem!");
	ReserveSpace(3 + size_u32(size));
	Write(MTVU_VU_WRITE_DATA);
	Write(vu_data_addr);
	Write(size);
	Write(data, size);
	CommitOrDefer();
}

void VU_Thread::WriteVIRegs(REG_VI* viRegs)
{
	MTVU_LOG("MTVU - WriteRegs!");
	ReserveSpace(1 + size_u32(sizeof(VU1.VI)));
	Write(MTVU_VU_WRITE_VIREGS);
	Write(viRegs, sizeof(VU1.VI));
	CommitWritePos();
	KickStart();
}

void VU_Thread::WriteVFRegs(VECTOR* vfRegs)
{
	MTVU_LOG("MTVU - WriteRegs!");
	ReserveSpace(1 + size_u32(sizeof(VU1.VF)));
	Write(MTVU_VU_WRITE_VFREGS);
	Write(vfRegs, sizeof(VU1.VF));
	CommitWritePos();
	KickStart();
}

void VU_Thread::WriteCol(vifStruct& _vif)
{
	MTVU_LOG("MTVU - WriteCol!");
	ReserveSpace(1 + size_u32(sizeof(_vif.MaskCol)));
	Write(MTVU_VIF_WRITE_COL);
	Write(&_vif.MaskCol, sizeof(_vif.MaskCol));
	CommitOrDefer();
}

void VU_Thread::WriteRow(vifStruct& _vif)
{
	MTVU_LOG("MTVU - WriteRow!");
	ReserveSpace(1 + size_u32(sizeof(_vif.MaskRow)));
	Write(MTVU_VIF_WRITE_ROW);
	Write(&_vif.MaskRow, sizeof(_vif.MaskRow));
	CommitOrDefer();
}
