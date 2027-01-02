// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "common/AndroidLatencyTrace.h"
#include "GS.h"
#include "Gif_Unit.h"
#include "MTGS.h"
#include "MTVU.h"
#include "Host.h"
#include "IconsFontAwesome.h"
#include "VMManager.h"
#include "common/FPControl.h"
#include "common/ScopedGuard.h"
#include "common/StringUtil.h"
#include "common/WrappedMemCopy.h"

#include <list>
#include <mutex>
#include <thread>
#include <vector>

#ifdef __linux__
#include <unistd.h>
#endif

// Uncomment this to enable profiling of the GS RingBufferCopy function.
//#define ECX_GSRING_SAMPLING_STATS

namespace MTGS
{
	struct BufferedData
	{
		u128 m_Ring[RingBufferSize];
		u8 Regs[Ps2MemSize::GSregs];

		u128& operator[](uint idx)
		{
			pxAssert(idx < RingBufferSize);
			return m_Ring[idx];
		}
	};

	static void ThreadEntryPoint();
	static void MainLoop();

	static void GenericStall(uint size);

	static void PrepDataPacket(Command cmd, u32 size);
	static void PrepDataPacket(GIF_PATH pathidx, u32 size);
	static void SendDataPacket();

	static void SendSimplePacket(Command type, int data0, int data1, int data2);
	static void SendSimpleGSPacket(Command type, u32 offset, u32 size, GIF_PATH path);
	static void SendPointerPacket(Command type, u32 data0, void* data1);
	static void _FinishSimplePacket();
	static u8* GetDataPacketPtr();

	static void SetEvent();

	alignas(__cachelinesize) BufferedData RingBuffer;

	// note: when m_ReadPos == m_WritePos, the fifo is empty
	// Threading info: m_ReadPos is updated by the MTGS thread. m_WritePos is updated by the EE thread
	alignas(__cachelinesize) static std::atomic<unsigned int> s_ReadPos; // cur pos gs is reading from
	alignas(__cachelinesize) static std::atomic<unsigned int> s_WritePos; // cur pos ee thread is writing to

	// These vars maintain instance data for sending Data Packets.
	// Only one data packet can be constructed and uploaded at a time.
	static u32 s_packet_startpos; // size of the packet (data only, ie. not including the 16 byte command!)
	static u32 s_packet_size; // size of the packet (data only, ie. not including the 16 byte command!)
	static u32 s_packet_writepos; // index of the data location in the ringbuffer.
	// EE-only copy of the last observed s_ReadPos. The GS only advances the read
	// position toward s_WritePos, so free room computed from a stale copy is a
	// lower bound; the GS-owned cache line is reloaded only when that is too small.
	static u32 s_CachedReadPos;

	// GS-polled flags live apart from the EE-written packet state above.
	alignas(__cachelinesize) static std::atomic<bool> s_SignalRingEnable;
	static std::atomic<int> s_SignalRingPosition;

	alignas(__cachelinesize) static std::atomic<int> s_QueuedFrameCount;
	static std::atomic<bool> s_VsyncSignalListener;

	// XGKICKs that MTVU has announced and this thread has taken from semaXGkick, but not come to yet.
	static int s_XGkicksTaken;
	static std::mutex s_mtx_RingBufferBusy2; // Gets released on semaXGkick waiting...
	static Threading::WorkSema s_sem_event;
	static Threading::UserspaceSemaphore s_sem_OnRingReset;
	static Threading::UserspaceSemaphore s_sem_Vsync;

	// Used to delay the sending of events.  Performance is better if the ringbuffer
	// has more than one command in it when the thread is kicked.
	static int s_CopyDataTally;

#ifdef RINGBUF_DEBUG_STACK
	static std::mutex s_lock_Stack;
	static std::list<uint> ringposStack;
#endif

	static Threading::Thread s_thread;
	static std::atomic_bool s_open_flag{false};
	static std::atomic_bool s_shutdown_flag{false};
	static std::atomic_bool s_run_idle_flag{false};
	static Threading::UserspaceSemaphore s_open_or_close_done;
} // namespace MTGS

// =====================================================================================================
//  MTGS Threaded Class Implementation
// =====================================================================================================

const Threading::ThreadHandle& MTGS::GetThreadHandle()
{
	return s_thread;
}

bool MTGS::IsOpen()
{
	return s_open_flag.load(std::memory_order_acquire);
}

void MTGS::StartThread()
{
	if (s_thread.Joinable())
		return;

	pxAssertRel(!s_open_flag.load(), "GS thread should not be opened when starting");
	s_sem_event.Reset();
	SYNCPROF_SET_TAG(s_sem_event, Mtgs);
	s_shutdown_flag.store(false, std::memory_order_release);
	s_thread.Start(&MTGS::ThreadEntryPoint);
}

void MTGS::ShutdownThread()
{
	if (!s_thread.Joinable())
		return;

	// just go straight to shutdown, don't wait-for-open again
	s_shutdown_flag.store(true, std::memory_order_release);
	if (IsOpen())
		WaitForClose();

	// make sure the thread actually exits
	s_sem_event.NotifyOfWork();
	s_thread.Join();
}

void MTGS::ThreadEntryPoint()
{
	Threading::SetNameOfCurrentThread("GS");

	// Set GS thread to normal priority (slightly lower than VU1)
#ifdef __linux__
	Threading::ThreadHandle::GetForCallingThread().SetNicePriority(-4);
#endif

	// GS can hit SMC write traps when executing InitAndReadFIFO
	// As racey as it sounds, it should be safe, since InitAndReadFIFO is requested and immediately waited for,
	// so the EE thread shouldn't be touching any of its codegen structures while it happens.
	PageFaultHandler::InstallSecondaryThread();

	// Explicitly set rounding mode to default (nearest, FTZ off).
	// Otherwise it appears to get inherited from the EE thread on Linux.
	FPControlRegister::SetCurrent(FPControlRegister::GetDefault());

	for (;;)
	{
		// wait until we're actually asked to initialize (and config has been loaded, etc)
		while (!s_open_flag.load(std::memory_order_acquire))
		{
			if (s_shutdown_flag.load(std::memory_order_acquire))
			{
				s_sem_event.Kill();
				return;
			}

			s_sem_event.WaitForWork();
		}

		// try initializing.. this could fail
		std::memcpy(RingBuffer.Regs, PS2MEM_GS, sizeof(PS2MEM_GS));
		const bool opened = GSopen(EmuConfig.GS, EmuConfig.GS.Renderer, RingBuffer.Regs,
			VMManager::GetEffectiveVSyncMode(), VMManager::ShouldAllowPresentThrottle());
		s_open_flag.store(opened, std::memory_order_release);

		// notify emu thread that we finished opening (or failed)
		s_open_or_close_done.Post();

		// are we open?
		if (!opened)
		{
			// wait until we're asked to try again...
			continue;
		}

		// we're ready to go
		MainLoop();

		// when we come back here, it's because we closed (or shutdown)
		// that means the emu thread should be blocked, waiting for us to be done
		pxAssertRel(!s_open_flag.load(std::memory_order_relaxed), "Open flag is clear on close");
		GSclose();
		s_open_or_close_done.Post();

		// we need to reset sem_event here, because MainLoop() kills it.
		s_sem_event.Reset();
	}
}

static MTGS::ReadSpinLearner s_read_spin_learner;

void MTGS::ResetGS(bool hardware_reset)
{
	// MTGS Reset process:
	//  * clear the ringbuffer.
	//  * Signal a reset.
	//  * clear the path and byRegs structs (used by GIFtagDummy)

	if (hardware_reset)
	{
		s_ReadPos = s_WritePos.load();
		s_QueuedFrameCount = 0;
		s_VsyncSignalListener = 0;
		s_read_spin_learner.Reset();
	}

	SendSimplePacket(Command::Reset, static_cast<int>(hardware_reset), 0, 0);

	if (hardware_reset)
		SetEvent();
}

int MTGS::GetCurrentVsyncQueueSize()
{
	return s_QueuedFrameCount.load(std::memory_order_acquire);
}

struct RingCmdPacket_Vsync
{
	u8 regset1[0x0f0];
	u32 csr;
	u32 imr;
	GSRegSIGBLID siglblid;

	// must be 16 byte aligned
	u32 registers_written;
	u32 pad[3];
};

void MTGS::PostVsyncStart(bool registers_written)
{
#ifdef EMUCOREX_SYNC_PROF
	SyncProf::OnVsync();
#endif
	// Optimization note: Typically regset1 isn't needed.  The regs in that area are typically
	// changed infrequently, usually during video mode changes.  However, on modern systems the
	// 256-byte copy is only a few dozen cycles -- executed 60 times a second -- so probably
	// not worth the effort or overhead of trying to selectively avoid it.

	uint packsize = sizeof(RingCmdPacket_Vsync) / 16;
	PrepDataPacket(Command::VSync, packsize);
	MemCopy_WrappedDest((u128*)PS2MEM_GS, RingBuffer.m_Ring, s_packet_writepos, RingBufferSize, 0xf);

	u32* remainder = (u32*)GetDataPacketPtr();
	remainder[0] = GSCSRr;
	remainder[1] = GSIMR._u32;
	(GSRegSIGBLID&)remainder[2] = GSSIGLBLID;
	// The second quadword can lie on the other side of the ring's end.
	*(u32*)&RingBuffer[(s_packet_writepos + 1) & RingBufferMask] = static_cast<u32>(registers_written);
	s_packet_writepos = (s_packet_writepos + 2) & RingBufferMask;

	SendDataPacket();

	// Vsyncs should always start the GS thread, regardless of how little has actually be queued.
	if (s_CopyDataTally != 0)
		SetEvent();

	// If the MTGS is allowed to queue a lot of frames in advance, it creates input lag.
	// Use the Queued FrameCount to stall the EE if another vsync (or two) are already queued
	// in the ringbuffer.  The queue limit is disabled when both FrameLimiting and Vsync are
	// disabled, since the queue can have perverse effects on framerate benchmarking.

	// Edit: It's possible that MTGS is that much faster than GS that it creates so much lag,
	// a game becomes uncontrollable (software rendering for example).
	// For that reason it's better to have the limit always in place, at the cost of a few max FPS in benchmarks.
	// If those are needed back, it's better to increase the VsyncQueueSize via PCSX_vm.ini.
	// (The Xenosaga engine is known to run into this, due to it throwing bulks of data in one frame followed by 2 empty frames.)

	if ((s_QueuedFrameCount.fetch_add(1) < EmuConfig.GS.VsyncQueueSize) /*|| (!EmuConfig.GS.VsyncEnable && !EmuConfig.GS.FrameLimitEnable)*/)
	{
		return;
	}

	s_VsyncSignalListener.store(true, std::memory_order_release);
	//Console.WriteLn( Color_Blue, "(EEcore Sleep) Vsync\t\tringpos=0x%06x, writepos=0x%06x", m_ReadPos.load(), m_WritePos.load() );

#ifdef EMUCOREX_SYNC_PROF
	SyncProf::BlockTimer prof_vsync(SyncProf::SiteMtgsVsync);
#endif
	s_sem_Vsync.WaitWithSpin();
}

void MTGS::InitAndReadFIFO(u8* mem, u32 qwc)
{
	if (EmuConfig.GS.HWDownloadMode == GSHardwareDownloadMode::Asynchronous && GSIsHardwareRenderer())
	{
		// Return the latest CPU-side GS memory immediately. The ordered GS-thread command below
		// schedules a real GPU download which refreshes that shadow without stalling the EE thread.
		GSReadLocalMemoryUnsync(mem, qwc, vif1.BITBLTBUF._u64, vif1.TRXPOS._u64, vif1.TRXREG._u64);
		SendSimplePacket(Command::AsyncReadFIFO, qwc, 0, 0);
		SetEvent();
		return;
	}

	if (EmuConfig.GS.HWDownloadMode >= GSHardwareDownloadMode::Unsynchronized && GSIsHardwareRenderer())
	{
		if (EmuConfig.GS.HWDownloadMode == GSHardwareDownloadMode::Unsynchronized)
			GSReadLocalMemoryUnsync(mem, qwc, vif1.BITBLTBUF._u64, vif1.TRXPOS._u64, vif1.TRXREG._u64);
		else
			std::memset(mem, 0, qwc * 16);

		return;
	}

	SendPointerPacket(Command::InitAndReadFIFO, qwc, mem);
	WaitGS(false, false, false, true);
}

union PacketTagType
{
	struct
	{
		u32 command;
		u32 data[3];
	};
	struct
	{
		u32 _command;
		u32 _data[1];
		uptr pointer;
	};
};

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
// The queue alone, without a GS: the packets go to this function.
static void (*s_oraclePacket)(const u128* data, u32 size) = nullptr;
#endif

static void TransferGIFPacketFromRing(MTGS::Command command, u32 datapos, u32 qsize)
{
	if (qsize == 0)
		return;

	auto dispatch = [command](const u128* data, u32 size) {
		switch (command)
		{
			case MTGS::Command::GIFPath1:
				GSgifTransfer(reinterpret_cast<const u8*>(data), size);
				break;
			case MTGS::Command::GIFPath2:
				GSgifTransfer2(reinterpret_cast<u8*>(const_cast<u128*>(data)), size);
				break;
			case MTGS::Command::GIFPath3:
				GSgifTransfer3(reinterpret_cast<u8*>(const_cast<u128*>(data)), size);
				break;
			default:
				pxFailRel("Unexpected GIF packet command.");
				break;
		}
	};

	static thread_local std::vector<u128> wrapped_packet;

	if ((datapos + qsize) <= MTGS::RingBufferSize)
	{
		dispatch(&MTGS::RingBuffer[datapos], qsize);
		return;
	}

	wrapped_packet.resize(qsize);
	MemCopy_WrappedSrc(MTGS::RingBuffer.m_Ring, datapos, MTGS::RingBufferSize, wrapped_packet.data(), qsize);
	dispatch(wrapped_packet.data(), qsize);
}

void MTGS::MainLoop()
{
	// Threading info: run in MTGS thread
	// m_ReadPos is only update by the MTGS thread so it is safe to load it with a relaxed atomic

#ifdef RINGBUF_DEBUG_STACK
	PacketTagType prevCmd;
#endif

	std::unique_lock mtvu_lock(s_mtx_RingBufferBusy2);

	while (true)
	{
		if (s_run_idle_flag.load(std::memory_order_acquire) && VMManager::GetState() != VMState::Running && GSHasDisplayWindow())
		{
			if (!s_sem_event.CheckForWork())
			{
				GSPresentCurrentFrame();
				GSThrottlePresentation();
			}
		}
		else
		{
			mtvu_lock.unlock();
			s_sem_event.WaitForWorkWithSpin();
			mtvu_lock.lock();
		}

		if (!s_open_flag.load(std::memory_order_acquire))
			break;

		// note: m_ReadPos is intentionally not volatile, because it should only
		// ever be modified by this thread.
		// A load with acquire right after the store of s_ReadPos would wait for that store to get out of the core, once
		// for each packet. So the position is loaded without it, and a barrier follows only where there is more to read.
		unsigned int seen_WritePos = s_WritePos.load(std::memory_order_acquire);
		while (true)
		{
			const unsigned int local_ReadPos = s_ReadPos.load(std::memory_order_relaxed);
			const unsigned int local_WritePos = s_WritePos.load(std::memory_order_relaxed);
			if (local_WritePos != seen_WritePos)
			{
				std::atomic_thread_fence(std::memory_order_acquire);
				seen_WritePos = local_WritePos;
			}
			if (local_ReadPos == local_WritePos)
				break;

			pxAssert(local_ReadPos < RingBufferSize);

			const PacketTagType& tag = (PacketTagType&)RingBuffer[local_ReadPos];
			u32 ringposinc = 1;

#ifdef RINGBUF_DEBUG_STACK
			// pop a ringpos off the stack.  It should match this one!

			s_lock_Stack.Lock();
			uptr stackpos = ringposStack.back();
			if (stackpos != local_ReadPos)
				pxFailRel("MTGS Ringbuffer Critical Failure.");
			pxAssert(stackpos == local_ReadPos);
			prevCmd = tag;
			ringposStack.pop_back();
			s_lock_Stack.Release();
#endif

			switch (static_cast<Command>(tag.command))
			{
#if COPY_GS_PACKET_TO_MTGS == 1
				case Command::GIFPath1:
				{
					uint datapos = (local_ReadPos + 1) & RingBufferMask;
					const int qsize = tag.data[0];
					TransferGIFPacketFromRing(Command::GIFPath1, datapos, qsize);

					ringposinc += qsize;
				}
				break;

				case Command::GIFPath2:
				{
					uint datapos = (local_ReadPos + 1) & RingBufferMask;
					const int qsize = tag.data[0];
					TransferGIFPacketFromRing(Command::GIFPath2, datapos, qsize);

					ringposinc += qsize;
				}
				break;

				case Command::GIFPath3:
				{
					uint datapos = (local_ReadPos + 1) & RingBufferMask;
					const int qsize = tag.data[0];
					TransferGIFPacketFromRing(Command::GIFPath3, datapos, qsize);
					ringposinc += qsize;
				}
				break;
#endif
				case Command::GSPacket:
				{
					Gif_Path& path = gifUnit.gifPath[tag.data[2]];
					u32 offset = tag.data[0];
					u32 size = tag.data[1];
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
					if (s_oraclePacket)
					{
						if (offset != ~0u)
							s_oraclePacket(reinterpret_cast<const u128*>(&path.mtvu.pathBuffer[offset]), size / 16);
					}
					else
#endif
					if (offset != ~0u)
					{
						GSgifTransfer(&path.mtvu.pathBuffer[offset], size / 16);
					}
					path.readAmount.Take(size);
					break;
				}

		case Command::MTVUGSPacket:
			{
				bool partial = false;
				do
				{
					MTVU_LOG("MTGS - Waiting on semaXGkick!");
					if (s_XGkicksTaken == 0)
						s_XGkicksTaken = static_cast<int>(vu1Thread.semaXGkick.TryTakeAll());
					if (s_XGkicksTaken != 0)
					{
						s_XGkicksTaken--;
					}
					else
					{
						mtvu_lock.unlock();
#ifdef EMUCOREX_SYNC_PROF
						SyncProf::BlockTimer prof_xgkick(SyncProf::SiteMtgsXgkick);
#endif
						// This command is queued before MTVU has completed the VU1 program, so this
						// handoff is commonly not a short wait. Avoid burning the GS thread's full
						// userspace spin budget while MTVU is still executing. The semaphore counter
						// also makes a Post racing this call safe: Wait() consumes it without sleeping.
						vu1Thread.semaXGkick.Wait();
						mtvu_lock.lock();
					}
					Gif_Path& path = gifUnit.gifPath[GIF_PATH_1];
					GS_Packet gsPack = path.GetGSPacketMTVU(); // Get vu1 program's xgkick packet(s)
					partial = (gsPack.cycles & GS_Packet::PARTIAL_FLAG) != 0;
					if (gsPack.size)
					{
						const u64 end = static_cast<u64>(gsPack.offset) + static_cast<u64>(gsPack.size);
						const bool out_of_range = end > path.mtvu.pathBuffSize;
						const bool bad_alignment = (gsPack.size & 0xF) != 0;
						bool tags_ok = true;

						// GSgifTransfer() is strictly bounded by the packet QWC. Walking every GIF tag
						// here duplicates its parsing and cache traffic on the MTGS hot path. Retain the
						// detailed malformed-tag diagnostic in developer builds only; release builds
						// still validate the packet's 64-bit range and QWC alignment before transfer.
#if defined(ECX_DEVBUILD)
						// Quick path: check if first tag has EOP (single-tag packet, very common)
						// Skip full validation for this common case
						if (!out_of_range && !bad_alignment && gsPack.size >= 16)
						{
							const u8* tagp = &path.buffer[gsPack.offset];
							const u64 lo = *(const u64*)(tagp + 0);
							const bool first_has_eop = (lo >> 15) & 1;

							if (first_has_eop && gsPack.size <= 256)
							{
								// Single EOP tag, small packet - skip full validation
								// Transfer<3> handles bounds internally
							}
							else
							{
								// Multi-tag or large packet - validate
								u32 cur = gsPack.offset;
								const u32 stop = gsPack.offset + gsPack.size;
								while (cur + 16 <= stop)
								{
									const u8* tp = &path.buffer[cur];
									const u64 tlo = *(const u64*)(tp + 0);
									const u32 nloop = static_cast<u32>(tlo & 0x7FFF);
									const bool eop = (tlo >> 15) & 1;
									const u32 flg = static_cast<u32>((tlo >> 58) & 3);
									u32 nreg = static_cast<u32>((tlo >> 60) & 0xF);
									if (nreg == 0)
										nreg = 16;
									cur += 16;
									u32 reg_qwc = 0;
									switch (flg)
									{
										case 0: // PACKED
											reg_qwc = nloop * nreg;
											break;
										case 1: // REGLIST
											reg_qwc = (nloop * nreg + 1) / 2;
											break;
										case 2: // IMAGE
										case 3: // disabled / image
											reg_qwc = nloop;
											break;
									}
									const u64 next = static_cast<u64>(cur) + static_cast<u64>(reg_qwc) * 16;
									if (next > stop)
									{
										tags_ok = false;
										Console.Error("MTVU GSPacket malformed tag at offset=0x%x: "
													  "nloop=%u nreg=%u flg=%u eop=%u -> reg_qwc=%u "
													  "(extends to 0x%llx, packet ends at 0x%x)",
													  cur - 16, nloop, nreg, flg, eop ? 1 : 0,
													  reg_qwc, (unsigned long long)next, stop);
										break;
									}
									cur += reg_qwc * 16;
									if (eop)
										break;
								}
							}
						}
#endif
						if (out_of_range || bad_alignment || !tags_ok)
						{
							Console.Error("MTVU GSPacket bad: offset=0x%x size=0x%x buffSize=0x%x "
										  "out_of_range=%d bad_alignment=%d tags_ok=%d",
										  gsPack.offset, gsPack.size, path.buffSize,
										  out_of_range ? 1 : 0, bad_alignment ? 1 : 0,
										  tags_ok ? 1 : 0);
						}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
						else if (s_oraclePacket)
						{
							s_oraclePacket(reinterpret_cast<const u128*>(&path.mtvu.pathBuffer[gsPack.offset]), gsPack.size / 16);
						}
#endif
						else
						{
							GSgifTransfer(&path.mtvu.pathBuffer[gsPack.offset], gsPack.size / 16);
						}
					}
					path.readAmount.Take(gsPack.size + gsPack.readAmount);
					path.PopGSPacketMTVU(); // Should be done last, for proper Gif_MTGS_Wait()
				} while (partial);
				break;
				}

				default:
				{
					switch (static_cast<Command>(tag.command))
					{
						case Command::VSync:
						{
							const int qsize = tag.data[0];
							ringposinc += qsize;

							// Mail in the important GS registers.
							// This seemingly obtuse system is needed in order to handle cases where the vsync data wraps
							// around the edge of the ringbuffer.  If not for that I'd just use a struct. >_<

							uint datapos = (local_ReadPos + 1) & RingBufferMask;
							MemCopy_WrappedSrc(RingBuffer.m_Ring, datapos, RingBufferSize, (u128*)RingBuffer.Regs, 0xf);

							u32* remainder = (u32*)&RingBuffer[datapos];
							((u32&)RingBuffer.Regs[0x1000]) = remainder[0];
							((u32&)RingBuffer.Regs[0x1010]) = remainder[1];
							((GSRegSIGBLID&)RingBuffer.Regs[0x1080]) = (GSRegSIGBLID&)remainder[2];

							// CSR & 0x2000; is the pageflip id.
							GSvsync((((u32&)RingBuffer.Regs[0x1000]) & 0x2000) ? 0 : 1,
								*(u32*)&RingBuffer[(datapos + 1) & RingBufferMask] != 0);

							s_QueuedFrameCount.fetch_sub(1);
							if (s_VsyncSignalListener.exchange(false))
								s_sem_Vsync.Post();

							// Do not StateCheckInThread() here
							// Otherwise we could pause while there's still data in the queue
							// Which could make the MTVU thread wait forever for it to empty
						}
						break;

						case Command::AsyncCall:
							{
								AsyncCallType* const func = (AsyncCallType*)tag.pointer;
								(*func)();
								delete func;
							}
							break;

						case Command::Freeze:
						{
							MTGS::FreezeData* data = (MTGS::FreezeData*)tag.pointer;
							int mode = tag.data[0];
							data->retval = GSfreeze((FreezeAction)mode, (freezeData*)data->fdata);
						}
						break;

						case Command::Reset:
							GSreset(tag.data[0] != 0);
							break;

						case Command::SoftReset:
						{
							int mask = tag.data[0];
							GSgifSoftReset(mask);
						}
						break;

						case Command::InitAndReadFIFO:
							GSInitAndReadFIFO((u8*)tag.pointer, tag.data[0]);
							break;

						case Command::AsyncReadFIFO:
						{
							// Some GS formats can write one quadword past the requested transfer size.
							static thread_local std::vector<u8> async_fifo_buffer;
							async_fifo_buffer.resize((static_cast<size_t>(tag.data[0]) + 1) * 16);
							GSInitAndReadFIFO(async_fifo_buffer.data(), tag.data[0]);
						}
						break;

#ifdef ECX_DEVBUILD
						default:
							pxFail("Bad packet encountered in the MTGS Ringbuffer.");
							s_ReadPos.store(s_WritePos.load(std::memory_order_acquire), std::memory_order_release);
							continue;
#else
							// Optimized performance in non-Dev builds.
							jNO_DEFAULT;
#endif
					}
				}
			}

			uint newringpos = (s_ReadPos.load(std::memory_order_relaxed) + ringposinc) & RingBufferMask;

			if (IsDevBuild && EmuConfig.GS.SynchronousMTGS) [[unlikely]]
			{
				pxAssert(s_WritePos == newringpos);
			}

			s_ReadPos.store(newringpos, std::memory_order_release);

			// Seen late it does no harm: the EE wakes this thread after it has set it, and the end of the ring looks again.
			if (s_SignalRingEnable.load(std::memory_order_relaxed))
			{
				std::atomic_thread_fence(std::memory_order_acquire);
				// The EEcore has requested a signal after some amount of processed data.
				if (s_SignalRingPosition.fetch_sub(ringposinc) <= 0)
				{
					// Make sure to post the signal after the m_ReadPos has been updated...
					s_SignalRingEnable.store(false, std::memory_order_release);
					s_sem_OnRingReset.Post();
					continue;
				}
			}
		}

		// TODO: With the new race-free WorkSema do we still need these?

		// Safety valve in case standard signals fail for some reason -- this ensures the EEcore
		// won't sleep the eternity, even if SignalRingPosition didn't reach 0 for some reason.
		// Important: Need to unlock the MTGS busy signal PRIOR, so that EEcore SetEvent() calls
		// parallel to this handler aren't accidentally blocked.
		if (s_SignalRingEnable.exchange(false))
		{
			//Console.Warning( "(MTGS Thread) Dangling RingSignal on empty buffer!  signalpos=0x%06x", m_SignalRingPosition.exchange(0) ) );
			s_SignalRingPosition.store(0, std::memory_order_release);
			s_sem_OnRingReset.Post();
		}

		if (s_VsyncSignalListener.exchange(false))
			s_sem_Vsync.Post();

		//Console.Warning( "(MTGS Thread) Nothing to do!  ringpos=0x%06x", m_ReadPos );
	}

	// Unblock any threads in WaitGS in case MTGS gets cancelled while still processing work
	s_ReadPos.store(s_WritePos.load(std::memory_order_acquire), std::memory_order_relaxed);
	s_sem_event.Kill();
}

// Waits for the GS to empty out the entire ring buffer contents.
// If syncRegs, then writes ecx's gs regs to MTGS's internal copy
// If weakWait, then this function is allowed to exit after MTGS finished a path1 packet
// If isMTVU, then this implies this function is being called from the MTVU thread...
void MTGS::WaitGS(bool syncRegs, bool weakWait, bool isMTVU, bool allowSpin)
{
	pxAssertMsg(IsOpen(), "MTGS Warning!  WaitGS issued on a closed thread.");
	if (!IsOpen()) [[unlikely]]
		return;

	Gif_Path& path = gifUnit.gifPath[GIF_PATH_1];

	// Both m_ReadPos and m_WritePos can be relaxed as we only want to test if the queue is empty but
	// we don't want to access the content of the queue

	SetEvent();
	if (weakWait && isMTVU)
	{
		// On weakWait we will stop waiting on the MTGS thread if the
		// MTGS thread has processed a vu1 xgkick packet, or is pending on
		// its final vu1 xgkick packet (!curP1Packs)...
		// Note: m_WritePos doesn't seem to have proper atomic write
		// code, so reading it from the MTVU thread might be dangerous;
		// hence it has been avoided...
		u32 startP1Packs = path.GetPendingGSPackets();
		if (startP1Packs)
		{
			u64 spin_iterations = 0;
#ifdef EMUCOREX_SYNC_PROF
			SyncProf::BlockTimer prof_weak(SyncProf::SiteMtgsWaitGsWeak);
#endif
			while (true)
			{
				// m_mtx_RingBufferBusy2.Wait();
				s_mtx_RingBufferBusy2.lock();
				s_mtx_RingBufferBusy2.unlock();
				spin_iterations++;
				if (path.GetPendingGSPackets() != startP1Packs)
					break;
				// Yield after 8 iterations to reduce CPU waste in spin-wait
				// This reduces MTVU thread CPU usage while still being responsive
				if ((spin_iterations & 7) == 0)
					std::this_thread::yield();
			}
		}
	}
	else
	{
		const bool need_wait = s_ReadPos.load(std::memory_order_relaxed) != s_WritePos.load(std::memory_order_relaxed);
#ifdef EMUCOREX_SYNC_PROF
		SyncProf::BlockTimer prof_strong(SyncProf::SiteMtgsWaitGsStrong, need_wait);
#endif
		if (allowSpin && need_wait && s_read_spin_learner.ShouldSpin())
		{
			const u64 freq = GetTickFrequency();
			const u64 t0 = GetCPUTicks();
			if (!s_sem_event.WaitForEmptyWithSpin())
				pxFailRel("MTGS Thread Died");
			if (freq > 0)
			{
				const u64 elapsed_ns = ((GetCPUTicks() - t0) * 1'000'000'000ULL) / freq;
				s_read_spin_learner.RecordResult(elapsed_ns <= SPIN_TIME_NS);
			}
		}
		else if (!s_sem_event.WaitForEmpty())
		{
			pxFailRel("MTGS Thread Died");
		}
	}

	pxAssert(!(weakWait && syncRegs) && "No synchronization for this!");

	if (syncRegs)
	{
		// Completely synchronize GS and MTGS register states.
		memcpy(RingBuffer.Regs, PS2MEM_GS, sizeof(RingBuffer.Regs));
	}
}

// Sets the gsEvent flag and releases a timeslice.
// For use in loops that wait on the GS thread to do certain things.
void MTGS::SetEvent()
{
	s_sem_event.NotifyOfWork();
	s_CopyDataTally = 0;
}

u8* MTGS::GetDataPacketPtr()
{
	return (u8*)&RingBuffer[s_packet_writepos & RingBufferMask];
}

// Closes the data packet send command, and initiates the gs thread (if needed).
void MTGS::SendDataPacket()
{
	// make sure a previous copy block has been started somewhere.
	pxAssert(s_packet_size != 0);

	uint actualSize = ((s_packet_writepos - s_packet_startpos) & RingBufferMask) - 1;
	pxAssert(actualSize <= s_packet_size);
	pxAssert(s_packet_writepos < RingBufferSize);

	PacketTagType& tag = (PacketTagType&)RingBuffer[s_packet_startpos];
	tag.data[0] = actualSize;

	s_WritePos.store(s_packet_writepos, std::memory_order_release);

	if (IsDevBuild && EmuConfig.GS.SynchronousMTGS) [[unlikely]]
	{
		WaitGS();
	}
	else
	{
		s_CopyDataTally += s_packet_size;
		if (s_CopyDataTally > 0x2000)
			SetEvent();
	}

	s_packet_size = 0;

	//m_PacketLocker.Release();
}

void MTGS::GenericStall(uint size)
{
	// Note on volatiles: m_WritePos is not modified by the GS thread, so there's no need
	// to use volatile reads here.  We do cache it though, since we know it never changes,
	// except for calls to RingbufferRestert() -- handled below.
	const uint writepos = s_WritePos.load(std::memory_order_relaxed);

	// Sanity checks! (within the confines of our ringbuffer please!)
	pxAssert(size < RingBufferSize);
	pxAssert(writepos < RingBufferSize);

	// generic gs wait/stall.
	// if the writepos is past the readpos then we're safe.
	// But if not then we need to make sure the readpos is outside the scope of
	// the block about to be written (writepos + size)

	uint readpos = s_CachedReadPos;
	uint freeroom;

	if (writepos < readpos)
		freeroom = readpos - writepos;
	else
		freeroom = RingBufferSize - (writepos - readpos);

	if (freeroom <= size)
	{
		readpos = s_ReadPos.load(std::memory_order_acquire);
		s_CachedReadPos = readpos;
		if (writepos < readpos)
			freeroom = readpos - writepos;
		else
			freeroom = RingBufferSize - (writepos - readpos);
	}

	if (freeroom <= size)
	{
		// writepos will overlap readpos if we commit the data, so we need to wait until
		// readpos is out past the end of the future write pos, or until it wraps around
		// (in which case writepos will be >= readpos).

		// Ideally though we want to wait longer, because if we just toss in this packet
		// the next packet will likely stall up too.  So lets set a condition for the MTGS
		// thread to wake up the EE once there's a sizable chunk of the ringbuffer emptied.

		uint somedone = (RingBufferSize - freeroom) / 4;
		if (somedone < size + 1)
			somedone = size + 1;

		// FMV Optimization: FMVs typically send *very* little data to the GS, in some cases
		// every other frame is nothing more than a page swap.  Sleeping the EEcore is a
		// waste of time, and we get better results using a spinwait.

		if (somedone > 0x80)
		{
			pxAssertMsg(s_SignalRingEnable == 0, "MTGS Thread Synchronization Error");
			s_SignalRingPosition.store(somedone, std::memory_order_release);

			//Console.WriteLn( Color_Blue, "(EEcore Sleep) PrepDataPacker \tringpos=0x%06x, writepos=0x%06x, signalpos=0x%06x", readpos, writepos, m_SignalRingPosition );

			while (true)
			{
				s_SignalRingEnable.store(true, std::memory_order_release);
				SetEvent();
				{
#ifdef EMUCOREX_SYNC_PROF
					SyncProf::BlockTimer prof_reset(SyncProf::SiteMtgsRingResetSleep);
#endif
					s_sem_OnRingReset.Wait();
				}
				readpos = s_ReadPos.load(std::memory_order_acquire);
				//Console.WriteLn( Color_Blue, "(EEcore Awake) Report!\tringpos=0x%06x", readpos );

				if (writepos < readpos)
					freeroom = readpos - writepos;
				else
					freeroom = RingBufferSize - (writepos - readpos);

				if (freeroom > size)
					break;
			}
			s_CachedReadPos = readpos;

			pxAssertMsg(s_SignalRingPosition <= 0, "MTGS Thread Synchronization Error");
		}
		else
		{
			//Console.WriteLn( Color_StrongGray, "(EEcore Spin) PrepDataPacket!" );
			SetEvent();
			u32 spin_count = 0;
#ifdef EMUCOREX_SYNC_PROF
			SyncProf::BlockTimer prof_ring_spin(SyncProf::SiteMtgsRingSpin);
#endif
			while (true)
			{
				Threading::SpinWait();
				readpos = s_ReadPos.load(std::memory_order_acquire);

				if (writepos < readpos)
					freeroom = readpos - writepos;
				else
					freeroom = RingBufferSize - (writepos - readpos);

				if (freeroom > size)
				{
					s_CachedReadPos = readpos;
					break;
				}
				// Yield after 64 spin iterations to reduce CPU waste
				// This is the FMV optimization path for small transfers
				if ((++spin_count & 63) == 0)
					std::this_thread::yield();
			}
		}
	}
}

void MTGS::PrepDataPacket(Command cmd, u32 size)
{
	s_packet_size = size;
	++size; // takes into account our RingCommand QWC.
	GenericStall(size);

	// Command qword: Low word is the command, and the high word is the packet
	// length in SIMDs (128 bits).
	const unsigned int local_WritePos = s_WritePos.load(std::memory_order_relaxed);

	PacketTagType& tag = (PacketTagType&)RingBuffer[local_WritePos];
	tag.command = static_cast<u32>(cmd);
	tag.data[0] = s_packet_size;
	s_packet_startpos = local_WritePos;
	s_packet_writepos = (local_WritePos + 1) & RingBufferMask;
}

// Returns the amount of giftag data processed (in simd128 values).
// Return value is used by VU1's XGKICK instruction to wrap the data
// around VU memory instead of having buffer overflow...
// Parameters:
//  size - size of the packet data, in smd128's
void MTGS::PrepDataPacket(GIF_PATH pathidx, u32 size)
{
	//m_PacketLocker.Acquire();

	PrepDataPacket(static_cast<Command>(pathidx), size);
}

__fi void MTGS::_FinishSimplePacket()
{
	uint future_writepos = (s_WritePos.load(std::memory_order_relaxed) + 1) & RingBufferMask;
	pxAssert(future_writepos != s_ReadPos.load(std::memory_order_acquire));
	s_WritePos.store(future_writepos, std::memory_order_release);

	if (IsDevBuild && EmuConfig.GS.SynchronousMTGS) [[unlikely]]
		WaitGS();
	else
		++s_CopyDataTally;
}

void MTGS::SendSimplePacket(Command type, int data0, int data1, int data2)
{
	//ScopedLock locker( m_PacketLocker );

	GenericStall(1);
	PacketTagType& tag = (PacketTagType&)RingBuffer[s_WritePos.load(std::memory_order_relaxed)];

	tag.command = static_cast<u32>(type);
	tag.data[0] = data0;
	tag.data[1] = data1;
	tag.data[2] = data2;

	_FinishSimplePacket();
}

void MTGS::SendSimpleGSPacket(Command type, u32 offset, u32 size, GIF_PATH path)
{
	SendSimplePacket(type, (int)offset, (int)size, (int)path);

	if (!IsDevBuild || !EmuConfig.GS.SynchronousMTGS) [[likely]]
	{
		s_CopyDataTally += size / 16;
		if (s_CopyDataTally > 0x2000)
			SetEvent();
	}
}

void MTGS::SendPointerPacket(Command type, u32 data0, void* data1)
{
	//ScopedLock locker( m_PacketLocker );

	GenericStall(1);
	PacketTagType& tag = (PacketTagType&)RingBuffer[s_WritePos.load(std::memory_order_relaxed)];

	tag.command = static_cast<u32>(type);
	tag.data[0] = data0;
	tag.pointer = (uptr)data1;

	_FinishSimplePacket();
}

bool MTGS::WaitForOpen()
{
	if (IsOpen())
		return true;

	StartThread();

	// request open, and kick the thread.
	s_open_flag.store(true, std::memory_order_release);
	s_sem_event.NotifyOfWork();

	// wait for it to finish its stuff
	s_open_or_close_done.Wait();

	// did we succeed?
	const bool result = s_open_flag.load(std::memory_order_acquire);
	return result;
}

void MTGS::WaitForClose()
{
	if (!IsOpen())
		return;

	// ask the thread to stop processing work, by clearing the open flag
	s_open_flag.store(false, std::memory_order_release);

	// and kick the thread if it's sleeping
	s_sem_event.NotifyOfWork();

	// and wait for it to finish up..
	s_open_or_close_done.Wait();
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" void EmuCoreXOracleOpenMtgsQueue(void (*packet)(const u128* data, u32 size), u32 position)
{
	s_oraclePacket = packet;
	MTGS::s_ReadPos = position;
	MTGS::s_WritePos = position;
	MTGS::s_CachedReadPos = position;
	MTGS::s_sem_event.Reset();
	MTGS::s_open_flag = true;
	MTGS::s_thread.Start([] {
		MTGS::MainLoop();
		MTGS::s_open_or_close_done.Post();
	});
}

extern "C" void EmuCoreXOracleCloseMtgsQueue()
{
	MTGS::WaitForClose();
	MTGS::s_thread.Join();
	s_oraclePacket = nullptr;
}
#endif

void MTGS::Freeze(FreezeAction mode, MTGS::FreezeData& data)
{
	pxAssertRel(IsOpen(), "GS thread is open");

	// synchronize regs before loading
	if (mode == FreezeAction::Load)
		WaitGS(true);

	SendPointerPacket(Command::Freeze, (int)mode, &data);
	WaitGS(false);
}

void MTGS::RunOnGSThread(AsyncCallType func)
{
	SendPointerPacket(Command::AsyncCall, 0, new AsyncCallType(std::move(func)));

	// wake the gs thread in case it's sleeping
	SetEvent();
}

void MTGS::GameChanged()
{
	pxAssertRel(IsOpen(), "MTGS is running");
	RunOnGSThread([serial = VMManager::GetDiscSerial(), crc = VMManager::GetDiscCRC()]() { GSGameChanged(serial, crc); });
}

void MTGS::ApplySettings()
{
	pxAssertRel(IsOpen(), "MTGS is running");

	RunOnGSThread([opts = EmuConfig.GS]() {
		const EcxConfig::GSOptions old_config(GSConfig);
		GSUpdateConfig(opts);

		// The colours are given on the way to the screen, so those who choose them in a paused game can see them at once.
		if (VMManager::GetState() == VMState::Paused && !GSConfig.ColoursAreEqual(old_config))
			GSPresentCurrentFrame();
	});

	// Android changes these settings from the in-game UI and may immediately perform another
	// surface/settings operation. Do not report the batch as applied while GS is still reopening.
	WaitGS(false, false, false);
}

void MTGS::ResizeDisplayWindow(u32 width, u32 height, float scale)
{
	pxAssertRel(IsOpen(), "MTGS is running");
	RunOnGSThread([width, height, scale]() {
		GSResizeDisplayWindow(width, height, scale);

		// If we're paused, re-present the current frame at the new window size.
		if (VMManager::GetState() == VMState::Paused)
			GSPresentCurrentFrame();
	});
}

void MTGS::UpdateDisplayWindow()
{
	pxAssertRel(IsOpen(), "MTGS is running");
	RunOnGSThread([]() {
		GSUpdateDisplayWindow();

		// If we're paused, re-present the current frame at the new window size.
		if (VMManager::GetState() == VMState::Paused)
		{
			// Hackity hack, on some systems, presenting a single frame isn't enough to actually get it
			// displayed. Two seems to be good enough. Maybe something to do with direct scanout.
			GSPresentCurrentFrame();
			GSPresentCurrentFrame();
		}
	});
}

void MTGS::SetVSyncMode(GSVSyncMode mode, bool allow_present_throttle)
{
	pxAssertRel(IsOpen(), "MTGS is running");

	RunOnGSThread([mode, allow_present_throttle]() { GSSetVSyncMode(mode, allow_present_throttle); });
}

void MTGS::UpdateVSyncMode()
{
	SetVSyncMode(VMManager::GetEffectiveVSyncMode(), VMManager::ShouldAllowPresentThrottle());
}

void MTGS::SetSoftwareRendering(bool software, GSInterlaceMode interlace, bool display_message /* = true */)
{
	pxAssertRel(IsOpen(), "MTGS is running");

	if (display_message)
	{
		Host::AddIconOSDMessage("SwitchRenderer", ICON_FA_WAND_MAGIC_SPARKLES, software ?
			TRANSLATE_STR("GS", "Switching to Software Renderer...") : TRANSLATE_STR("GS", "Switching to Hardware Renderer..."),
			Host::OSD_QUICK_DURATION);
	}

	RunOnGSThread([software, interlace]() {
		GSSetSoftwareRendering(software, interlace);
	});

	// See note in ApplySettings() for reasoning here.
	// In both modes the EE thread reads the memory of the renderer which is being replaced.
	if (EmuConfig.GS.HWDownloadMode == GSHardwareDownloadMode::Unsynchronized ||
		EmuConfig.GS.HWDownloadMode == GSHardwareDownloadMode::Asynchronous)
	{
		WaitGS(false, false, false);
	}
}

void MTGS::ToggleSoftwareRendering()
{
	// reading from the GS thread.. but should be okay here
	SetSoftwareRendering(GSIsHardwareRenderer(), EmuConfig.GS.InterlaceMode);
}

bool MTGS::SaveMemorySnapshot(u32 window_width, u32 window_height, bool apply_aspect, bool crop_borders,
	u32* width, u32* height, std::vector<u32>* pixels)
{
	bool result = false;
	EmuCoreXLatency::Event(EmuCoreXLatency::Current(), "save.screenshot.gs.enqueue");
	RunOnGSThread(EmuCoreXLatency::Carry([window_width, window_height, apply_aspect, crop_borders, width, height, pixels, &result]() {
		const EmuCoreXLatency::Span gs_span("save.screenshot.gs");
		result = GSSaveSnapshotToMemory(window_width, window_height, apply_aspect, crop_borders, width, height, pixels);
	}));
	WaitGS(false, false, false);
	return result;
}

void MTGS::PresentCurrentFrame()
{
	if (s_run_idle_flag.load(std::memory_order_relaxed))
	{
		// If we're running idle, we're going to re-present anyway.
		return;
	}

	RunOnGSThread([]() {
		GSPresentCurrentFrame();
	});
}

void MTGS::SetRunIdle(bool enabled)
{
	// NOTE: Should only be called on the GS thread.
	s_run_idle_flag.store(enabled, std::memory_order_release);
}

// Used in MTVU mode... MTVU will later complete a real packet
void Gif_AddGSPacketMTVU(GS_Packet& gsPack, GIF_PATH path)
{
#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
	if (g_gif_copy_test_hooks && g_gif_copy_test_hooks->packet)
	{
		g_gif_copy_test_hooks->packet(gsPack, path);
		return;
	}
#endif
	MTGS::SendSimpleGSPacket(MTGS::Command::MTVUGSPacket, 0, 0, path);
}

void Gif_AddCompletedGSPacket(GS_Packet& gsPack, GIF_PATH path)
{
#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
	if (g_gif_copy_test_hooks && g_gif_copy_test_hooks->packet)
	{
		g_gif_copy_test_hooks->packet(gsPack, path);
		return;
	}
#endif
	//DevCon.WriteLn("Adding Completed Gif Packet [size=%x]", gsPack.size);
	if (COPY_GS_PACKET_TO_MTGS)
	{
		MTGS::PrepDataPacket(path, gsPack.size / 16);
		MemCopy_WrappedDest((u128*)&gifUnit.gifPath[path].buffer[gsPack.offset], MTGS::RingBuffer.m_Ring,
							MTGS::s_packet_writepos, MTGS::RingBufferSize, gsPack.size / 16);
		MTGS::SendDataPacket();
	}
	else
	{
		pxAssertMsg(!gsPack.readAmount, "Gif Unit - gsPack.readAmount only valid for MTVU path 1!");
		gifUnit.gifPath[path].addReadAmount(gsPack.size);
		MTGS::SendSimpleGSPacket(MTGS::Command::GSPacket, gsPack.offset, gsPack.size, path);
	}
}

void Gif_AddBlankGSPacket(u32 size, GIF_PATH path)
{
	//DevCon.WriteLn("Adding Blank Gif Packet [size=%x]", size);
	gifUnit.gifPath[path].addReadAmount(size);
	MTGS::SendSimpleGSPacket(MTGS::Command::GSPacket, ~0u, size, path);
}

void Gif_MTGS_Wait(bool isMTVU)
{
	MTGS::WaitGS(false, true, isMTVU);
}
