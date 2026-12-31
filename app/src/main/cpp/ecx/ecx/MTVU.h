// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once
#include "KickSemaphore.h"
#include "common/Threading.h"
#include "Vif.h"
#include "Vif_Dma.h"
#include "VUmicro.h"

#include <atomic>
#include <thread>

#define MTVU_LOG(...) do{} while(0)
//#define MTVU_LOG DevCon.WriteLn

// Notes:
// - This class should only be accessed from the EE thread...
// - buffer_size must be power of 2
// - ring-buffer has no complete pending packets when read_pos==write_pos
class VU_Thread final {
	static const s32 buffer_size = (_1mb * 16) / sizeof(s32);
	// Data of a packet starts at a multiple of 16 bytes: see StreamCopy()
	static constexpr u64 SAFETY_WORDS = 1024; // never filled to the end
	static constexpr s32 DATA_ALIGN = 16 / sizeof(u32);
	static constexpr s32 AlignData(s32 pos) { return (pos + DATA_ALIGN - 1) & ~(DATA_ALIGN - 1); }

	alignas(__cachelinesize) u32 buffer[buffer_size];
	// Note: keep atomic on separate cache line to avoid CPU conflict
	alignas(__cachelinesize) std::atomic<int> m_ato_write_pos;    // Only modified by EE thread
	alignas(__cachelinesize) std::atomic<u64> m_ato_read_sequence; // Monotonic consumer progress
	// Local to the VU thread
	alignas(__cachelinesize) int  m_read_pos; // temporary read pos
	u64 m_read_sequence;
	// Local to the EE thread, on a line of its own
	alignas(__cachelinesize) int  m_write_pos; // temporary write pos
	int m_committed_write_pos;
	int m_safe_end; // so far the words are known to be free, and in one piece
	u64 m_write_sequence;
	u64 m_cached_read_sequence; // conservative consumer progress
	u32 m_batch_depth = 0;
	Threading::WorkSema semaEvent;
	std::atomic_bool m_shutdown_flag{false};

	Threading::Thread m_thread;

public:
	alignas(16)  vifStruct        vif;
	alignas(16)  VIFregisters     vifRegs;
	std::atomic<unsigned int> vuCycles[4]; // Used for VU cycle stealing hack
	u32 vuCycleIdx;  // Used for VU cycle stealing hack
	u32 vuFBRST;
	// The GS thread polls and takes this one. Beside the VIF registers, which this thread writes for every
	// packet, it took their line away from here all the time.
	alignas(__cachelinesize) KickSemaphore semaXGkick;

	enum InterruptFlag {
		InterruptFlagFinish = 1 << 0,
		InterruptFlagSignal = 1 << 1,
		InterruptFlagLabel  = 1 << 2,
		InterruptFlagVUEBit = 1 << 3,
		InterruptFlagVUTBit = 1 << 4,
	};

	alignas(__cachelinesize) std::atomic<u64> m_ato_ends{0}; // Monotonic VU1 E-bit counter (written by VU1 thread)
	alignas(__cachelinesize) u64 m_ends_seen{0};            // Consumed E-bit counter (EE thread only)
	std::atomic<u32> mtvuInterrupts; // Used for GS Signal, Finish etc, plus VU T-Bit (and legacy freeze E-Bit)
	std::atomic<u64> gsLabel; // Used for GS Label command
	std::atomic<u64> gsSignal; // Used for GS Signal command

	u32 microMemVersion = 1;

	std::atomic<u64> asyncQueuedOrder{0};
	std::atomic<u64> asyncAppliedOrder{0};
	std::atomic<u64> asyncQueuedExecuteOrder{0};
	std::atomic<u64> asyncExecutedOrder{0};

	VU_Thread();
	~VU_Thread();

	__fi const Threading::ThreadHandle& GetThreadHandle() const { return m_thread; }

	/// Returns true if the VU thread has been started.
	__fi bool IsOpen() const { return m_thread.Joinable(); }

	/// Ensures the VU thread is started.
	void Open();

	/// Shuts down the VU thread if it is currently running.
	void Close();

	void Reset();

	// Get MTVU to start processing its packets if it isn't already
	void KickStart();

	// Used for assertions...
	bool IsDone();

	// Waits till MTVU is done processing
	void WaitVU(SYNCPROF_CALLER_PARAM);

	__fi void NoteVUEnd()
	{
		m_ato_ends.store(m_ato_ends.load(std::memory_order_relaxed) + 1, std::memory_order_release);
	}

	__fi bool HasPendingVUEnd() const
	{
		return m_ato_ends.load(std::memory_order_acquire) != m_ends_seen;
	}

	__fi bool ConsumeVUEnds()
	{
		// Acquire only when there is something new: this runs in every event test, and an acquire load would
		// also wait for the release stores the EE has just made.
		const u64 ends = m_ato_ends.load(std::memory_order_relaxed);
		if (ends == m_ends_seen)
			return false;
		std::atomic_thread_fence(std::memory_order_acquire);
		m_ends_seen = ends;
		return true;
	}

	// Most EE/GS polling points have no new VU-thread messages. Avoid an acquire
	// barrier on the common empty read; Apply_MTVUChanges runs acquire/acq_rel
	// barriers when any interrupt bit is actually set.
	// Process monotonic E-bit completions before mtvuInterrupts so E-bit always precedes T-bit.
	__fi void Get_MTVUChanges()
	{
		if (ConsumeVUEnds() && INSTANT_VU1)
			VU0.VI[REG_VPU_STAT].UL &= ~0xFF00;
		const u32 interrupts = mtvuInterrupts.load(std::memory_order_relaxed);
		if (interrupts)
			Apply_MTVUChanges(interrupts);
	}

	struct ScopedBatch
	{
		VU_Thread& thread;
		bool active;
		explicit ScopedBatch(VU_Thread& t, bool enable = true)
			: thread(t)
			, active(enable)
		{
			if (active)
				++thread.m_batch_depth;
		}
		~ScopedBatch()
		{
			if (active && --thread.m_batch_depth == 0)
				thread.FlushPendingWrites();
		}
		ScopedBatch(const ScopedBatch&) = delete;
		ScopedBatch& operator=(const ScopedBatch&) = delete;
	};

	void ExecuteVU(u32 vu_addr, u32 vif_top, u32 vif_itop, u32 fbrst);

	void VifUnpack(vifStruct& _vif, VIFregisters& _vifRegs, const u8* data, u32 size);

	/// NOP, STCYCL and UNPACK without an interrupt at the start of `words` words of a transfer, with nothing left over from another
	/// one and no program that waits to be started: does at once what their handlers do one by one. Stops at any other code, and at an
	/// UNPACK whose data is not all there. Returns where it stopped, with the words that are left.
	const u32* VifCodes(vifStruct& _vif, VIFregisters& _vifRegs, const u32* data, u32& words);

	/// The end of the words that can be written from `write_pos` on, if `used` of the ring may not have been read yet.
	static constexpr s32 SafeEnd(s32 write_pos, u64 used)
	{
		const s64 room = static_cast<s64>(buffer_size) - static_cast<s64>(SAFETY_WORDS) - static_cast<s64>(used) - 1;
		return static_cast<s32>(std::min<s64>(buffer_size - 1, write_pos + room));
	}

#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
	// The ring without its thread: what has been written since Reset()
	const u32* OracleRing(s32& end) const { end = m_write_pos; return buffer; }
	void OracleClearRing(s32 words) { std::memset(buffer, 0, words * sizeof(u32)); }
	static constexpr s32 OracleSize() { return buffer_size; }
	static constexpr u64 OracleSafetyWords() { return SAFETY_WORDS; }
#endif

	// Writes to VU's Micro Memory (size in bytes)
	void WriteMicroMem(u32 vu_micro_addr, const void* data, u32 size);

	// Writes to VU's Data Memory (size in bytes)
	void WriteDataMem(u32 vu_data_addr, const void* data, u32 size);

	void WriteVIRegs(REG_VI* viRegs);

	void WriteVFRegs(VECTOR* vfRegs);

	void WriteCol(vifStruct& _vif);

	void WriteRow(vifStruct& _vif);

private:
	void Apply_MTVUChanges(u32 interrupts);
	void ExecuteRingBuffer();

	void WaitOnSize(s32 size);
	void ReserveSpaceSlow(s32 size);
	__fi void ReserveSpace(s32 size)
	{
		if (m_write_pos + size > m_safe_end) [[unlikely]]
			ReserveSpaceSlow(size);
	}

	s32 GetWritePos();

	u32* GetWritePtr();

	u64 UncommittedWords() const;
	void CommitWritePos();
	void CommitOrDefer();
	void FlushPendingWrites();
	void CommitReadPos();

	void Write(u32 val);
	void Write(const void* src, u32 size);

	u64 AllocPacketOrder();
	void WriteOrder(u64 order);
	u64 ReadOrder();
	u32 Get_vuCycles();

	u64 m_next_packet_order = 1;
};

extern VU_Thread& vu1Thread;

// Restores private MTVU unpack masks after all shared state has been loaded.
void MTVU_ResyncAfterStateLoad();
