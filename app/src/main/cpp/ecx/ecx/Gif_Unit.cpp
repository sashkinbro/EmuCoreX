// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"

#include "Gif_Unit.h"
#include "Vif_Dma.h"
#include "MTVU.h"
#include "R5900.h"
#include "DEV9/ACJV.h"

Gif_Unit gifUnit;
#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
thread_local GifCopyTestHooks* g_gif_copy_test_hooks = nullptr;
#endif

void Gif_Path::FlushPartialPacketMTVU()
{
	if (!isMTVU() || gsPack.size == 0)
		return;

	GS_Packet partial_pack = gsPack;
	partial_pack.cycles |= GS_Packet::PARTIAL_FLAG;
	addReadAmount(partial_pack.size + partial_pack.readAmount);
	u32 push_attempts = 0;
	while (!mtvu.gsPackQueue.push(partial_pack))
	{
		if ((++push_attempts & 15) == 0)
			std::this_thread::yield();
	}
#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
	if (!g_gif_copy_test_hooks)
#endif
		vu1Thread.semaXGkick.Post();

	gsPack.Reset();
	gsPack.offset = curOffset;
}

// Returns true on stalling SIGNAL
bool Gif_HandlerAD(u8* pMem)
{
	u32 reg = pMem[8];
	u32* data = (u32*)pMem;
	if (reg >= GIF_A_D_REG_BITBLTBUF && reg <= GIF_A_D_REG_TRXREG)
	{
		vif1.transfer_registers[reg - GIF_A_D_REG_BITBLTBUF] = *(u64*)pMem;
	}
	else if (reg == GIF_A_D_REG_TRXDIR)
	{ // TRXDIR
		if ((pMem[0] & 3) == 1)
		{                // local -> host
			u8 bpp = 32; // Onimusha does TRXDIR without BLTDIVIDE first, assume 32bit
			switch (vif1.BITBLTBUF.SPSM & 7)
			{
				case 0:
					bpp = 32;
					break;
				case 1:
					bpp = 24;
					break;
				case 2:
					bpp = 16;
					break;
				case 3:
					bpp = 8;
					break;
				default: // 4 is 4 bit but this is forbidden
					break;
			}
			// qwords, rounded down; any extra bits are lost
			// games must take care to ensure transfer rectangles are exact multiples of a qword
			vif1.GSLastDownloadSize = vif1.TRXREG.RRW * vif1.TRXREG.RRH * bpp >> 7;
		}
	}
	else if (reg == GIF_A_D_REG_SIGNAL)
	{ // SIGNAL
		if (CSRreg.SIGNAL)
		{ // Time to ignore all subsequent drawing operations.
			if (!gifUnit.gsSIGNAL.queued)
			{
				gifUnit.gsSIGNAL.queued = true;
				gifUnit.gsSIGNAL.data[0] = data[0];
				gifUnit.gsSIGNAL.data[1] = data[1];
				return true; // Stalling SIGNAL
			}
		}
		else
		{
			GSSIGLBLID.SIGID = (GSSIGLBLID.SIGID & ~data[1]) | (data[0] & data[1]);
			if (!GSIMR.SIGMSK)
				gsIrq();
			CSRreg.SIGNAL = true;
		}
	}
	else if (reg == GIF_A_D_REG_FINISH)
	{ // FINISH
		gifUnit.gsFINISH.gsFINISHFired = false;
		gifUnit.gsFINISH.gsFINISHPending = true;
	}
	else if (reg == GIF_A_D_REG_LABEL)
	{ // LABEL
		GSSIGLBLID.LBLID = (GSSIGLBLID.LBLID & ~data[1]) | (data[0] & data[1]);
	}
	else if (reg >= 0x63 && reg != 0x7f)
	{
		//DevCon.Warning("GIF Handler - Write to unknown register! [reg=%x]", reg);
	}
	return false;
}

void Gif_HandlerAD_MTVU(u8* pMem)
{
#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
	if (g_gif_copy_test_hooks && g_gif_copy_test_hooks->ad)
		g_gif_copy_test_hooks->ad(pMem);
#endif
	// Note: Atomic communication is with MTVU.cpp Get_GSChanges
	const u8 reg = pMem[8] & 0x7f;
	const u32* data = (u32*)pMem;

	if (reg == GIF_A_D_REG_SIGNAL)
	{ // SIGNAL
		if (vu1Thread.mtvuInterrupts.load(std::memory_order_acquire) & VU_Thread::InterruptFlagSignal)
			Console.Error("GIF Handler MTVU - Double SIGNAL Not Handled");
		vu1Thread.gsSignal.store(((u64)data[1] << 32) | data[0], std::memory_order_relaxed);
		vu1Thread.mtvuInterrupts.fetch_or(VU_Thread::InterruptFlagSignal, std::memory_order_release);
	}
	else if (reg == GIF_A_D_REG_FINISH)
	{ // FINISH
		vu1Thread.mtvuInterrupts.fetch_or(VU_Thread::InterruptFlagFinish, std::memory_order_release);
	}
	else if (reg == GIF_A_D_REG_LABEL)
	{ // LABEL
		// It's okay to coalesce label updates
		u32 labelData = data[0];
		u32 labelMsk = data[1];
		u64 existing = 0;
		u64 wanted = ((u64)labelMsk << 32) | labelData;
		while (!vu1Thread.gsLabel.compare_exchange_weak(existing, wanted, std::memory_order_release, std::memory_order_relaxed))
		{
			u32 existingData = (u32)existing;
			u32 existingMsk = (u32)(existing >> 32);
			u32 wantedData = (existingData & ~labelMsk) | (labelData & labelMsk);
			u32 wantedMsk = existingMsk | labelMsk;
			wanted = ((u64)wantedMsk << 32) | wantedData;
		}
		vu1Thread.mtvuInterrupts.fetch_or(VU_Thread::InterruptFlagLabel, std::memory_order_release);
	}
	else if (reg >= 0x63 && reg != 0x7f)
	{
	}
}

// Returns true if ecx needed to process the packet...
bool Gif_HandlerAD_Debug(u8* pMem)
{
	const u8 reg = pMem[8] & 0x7f;
	if (reg == 0x50)
	{
		return 1;
	}
	else if (reg == 0x52)
	{
		return 1;
	}
	else if (reg == 0x53)
	{
		return 1;
	}
	else if (reg == 0x60)
	{
		return 1;
	}
	else if (reg == 0x61)
	{
		return 1;
	}
	else if (reg == 0x62)
	{
		return 1;
	}
	else if (reg >= 0x63 && reg != 0x7f)
	{
	}
	return 0;
}

static constexpr int GS_FINISH_DRAW_DELAY = 0x10000; // GS draw latency: how long after the GIF drains to assert CSR.FINISH

void Gif_FinishIRQEvent()
{
	if (gifUnit.gsFINISH.gsFINISHPending)
	{
		CSRreg.FINISH = true;
		gifUnit.gsFINISH.gsFINISHPending = false;
	}
	if (CSRreg.FINISH && !GSIMR.FINISHMSK && !gifUnit.gsFINISH.gsFINISHFired)
	{
		gsIrq();
		gifUnit.gsFINISH.gsFINISHFired = true;
	}
}

void Gif_FinishIRQ()
{
	if (gifUnit.gsFINISH.gsFINISHPending)
	{
		if (!ACJV::GetGameId().empty())
		{
			if (!(cpuRegs.interrupt & (1 << DMAC_GIF_UNIT)))
				CPU_INT(DMAC_GIF_UNIT, GS_FINISH_DRAW_DELAY);
			return;
		}

		CSRreg.FINISH = true;
		gifUnit.gsFINISH.gsFINISHPending = false;
	}
	if (CSRreg.FINISH && !GSIMR.FINISHMSK && !gifUnit.gsFINISH.gsFINISHFired)
	{
		gsIrq();
		gifUnit.gsFINISH.gsFINISHFired = true;
	}
}

bool SaveStateBase::gifPathFreeze(u32 path)
{

	Gif_Path& gifPath = gifUnit.gifPath[path];
	pxAssertMsg(!gifPath.readAmount.Load(), "Gif Path readAmount should be 0!");
	pxAssertMsg(!gifPath.gsPack.readAmount, "GS Pack readAmount should be 0!");
	pxAssertMsg(!gifPath.GetPendingGSPackets(), "MTVU GS Pack Queue should be 0!");

	if (!gifPath.isMTVU())
	{ // FixMe: savestate freeze bug (Gust games) with MTVU enabled
		if (IsSaving())
		{                            // Move all the buffered data to the start of buffer
			gifPath.RealignPacket(); // May add readAmount which we need to clear on load
		}
	}
	u8* bufferPtr = gifPath.buffer; // Backup current buffer ptr
	Freeze(gifPath.mtvu.fakePackets);
	FreezeMem(&gifPath, GIF_PATH_SAVED_SIZE);
	FreezeMem(bufferPtr, gifPath.curSize);
	gifPath.buffer = bufferPtr;
	if (!IsSaving())
	{
		gifPath.readAmount.Reset();
		gifPath.gsPack.readAmount = 0;
		gifPath.mtvu.cachedReadAmount = 0;
	}

	return IsOkay();
}

bool SaveStateBase::gifFreeze()
{
	bool mtvuMode = THREAD_VU1;
	pxAssert(vu1Thread.IsDone());
	MTGS::WaitGS();
	if (!FreezeTag("Gif Unit"))
		return false;

	Freeze(mtvuMode);
	Freeze(gifUnit.stat);
	Freeze(gifUnit.gsSIGNAL);
	Freeze(gifUnit.gsFINISH);
	Freeze(gifUnit.lastTranType);
	gifPathFreeze(GIF_PATH_1);
	gifPathFreeze(GIF_PATH_2);
	gifPathFreeze(GIF_PATH_3);
	if (!IsSaving())
	{
		if (mtvuMode != THREAD_VU1)
		{
			// ToDo: gifUnit.SwitchMTVU(mtvuMode);
		}
	}

	return true;
}
