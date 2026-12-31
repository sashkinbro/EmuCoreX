// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "Vif_Dma.h"
#include "Vif_Dynarec.h"
#include "MTVU.h"

//------------------------------------------------------------------
// VifCode Transfer Interpreter (Vif0/Vif1)
//------------------------------------------------------------------

#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
// 1: every code by its handler, 2: a NOP does not look for MSKPATH3 behind it, 3: a queued program waits for the next other code,
// 4: the data of an UNPACK also behind a stall, 5: the last code is not kept, 6: an UNPACK for the VU thread in two steps,
// 7: UNPACKs for the VU thread not counted, 8: TOPS not added,
// 9: an UNPACK in a tag of the DMA taken for one at the end of a quadword
int g_vifLoopRule = 0;
#endif

// NOPs and STCYCLs without an interrupt, while no program waits to be started: a third of all codes.
_vifT static __fi void vifSkipPlainCodes(vifStruct& vifX, const u32*& data)
{
	u32 left = vifX.vifpacketsize, code = 0;
	const u32* at = data;
	for (; left; ++at, --left)
	{
		const u32 next = *at;
		if (!(next >> 24))
		{
			// (MSKPATH3 stalls the NOP in front of it)
			if (left > 1 && (at[1] & 0x7f000001) == 0x06000001 && g_vifLoopRule != 2)
				break;
		}
		else if ((next >> 24) == 1)
		{
			vifXRegs.cycle.cl = static_cast<u8>(next);
			vifXRegs.cycle.wl = static_cast<u8>(next >> 8);
		}
		else
			break;
		code = next;
	}
	if (at == data)
		return;
	if (g_vifLoopRule != 5)
		vifXRegs.code = code;
	vifX.vifpacketsize = left;
	data = at;
}

// A code that waits for a VU or the GIF while the CPU writes into the FIFO: there is no DMA that could go on later, and trying again
// would never end. The VU runs to its end, which is what the CPU would wait for. False if the wait stays; the rest of the data is lost then.
_vifT static __ri bool vifFinishWaitWithoutDma(vifStruct& vifX)
{
	if (vifX.IsWaitingForVu())
	{
		if (idx)
			vu1Finish(false);
		else
			vu0Finish();
		vifX.EndVuWait();
		vifXRegs.stat.VEW = false;
		if (!(VU0.VI[REG_VPU_STAT].UL & (idx ? 0x500 : 0x5)) && !(idx && vif1HasGifWait()))
			return true;
	}
	DevCon.Warning("VIF%d: code %x from the FIFO cannot wait", idx, vifX.cmd);
	if (!vifX.pass)
		vifX.cmd = 0;
	vifX.vifpacketsize = 0;
	return false;
}

// Interprets packet
_vifT void vifTransferLoop(const u32* &data) {
	vifStruct& vifX = GetVifX;

	u32& pSize = vifX.vifpacketsize;

	int ret = 0;

	vifXRegs.stat.VPS |= VPS_TRANSFERRING;
	vifXRegs.stat.ER1  = false;
	//VIF_LOG("Starting VIF%d loop, pSize = %x, stalled = %x", idx, pSize, vifX.vifstalled.enabled );
	VU_Thread::ScopedBatch mtvu_batch(vu1Thread, (idx == 1) && THREAD_VU1);
	while (pSize > 0 && !vifX.IsWaitingForStallState()) {

		if(!vifX.cmd) { // Get new VifCode

			if (!vifX.irq && !vifX.pass && (!vifX.HasQueuedProgram() || g_vifLoopRule == 3) && g_vifLoopRule != 1 && !(IsDevBuild && TraceLogging.EE.VIFcode.IsActive()))
			{
				if (idx && THREAD_VU1 && g_vifLoopRule != 6)
					data = vu1Thread.VifCodes(vifX, vifXRegs, data, pSize);
				else
					vifSkipPlainCodes<idx>(vifX, data);
				if (!pSize)
					break;
			}

			if(!vifXRegs.err.MII)
			{
				if(vifX.irq && !CHECK_VIF1STALLHACK)
					break;

				vifX.irq      |= data[0] >> 31;
			}

			vifXRegs.code = data[0];
			vifX.cmd	  = data[0] >> 24;


			VIF_LOG("New VifCMD %x tagsize %x irq %d", vifX.cmd, vifX.tag.size, vifX.irq);
			if (IsDevBuild && TraceLogging.EE.VIFcode.IsActive()) {
				// Pass 2 means "log it"
				vifCmdHandler[idx][vifX.cmd & 0x7f](2, data);
			}

			// UNPACK (and not one of the formats there are none of): its data is right behind it
			if ((vifX.cmd & 0x60) == 0x60 && (vifX.cmd & 3) != 3 && !vifX.pass && g_vifLoopRule != 1)
			{
				vifUnpackSetup<idx>(data);
				++data;
				--pSize;
				if (pSize > 0 && (!vifX.IsWaitingForStallState() || g_vifLoopRule == 4))
				{
					ret = nVifUnpack<idx>(reinterpret_cast<const u8*>(data));
					data += ret;
					pSize -= ret;
				}
				continue;
			}
		}

		ret = vifCmdHandler[idx][vifX.cmd & 0x7f](vifX.pass, data);
		data   += ret;
		pSize  -= ret;
		if (!ret && vifX.cmd && !vifX.IsWaitingForStallState() && !vifFinishWaitWithoutDma<idx>(vifX)) [[unlikely]]
			break;
		if (vifX.IsWaitingForStallState())
		{
			int current_STR = idx ? vif1ch.chcr.STR : vif0ch.chcr.STR;
			if (!current_STR)
				DevCon.Warning("Warning! VIF%d stalled during FIFO transfer!", idx);
		}
	}
}

_vifT static __fi bool vifTransfer(const u32 *data, int size, bool TTE) {
	vifStruct& vifX = GetVifX;

	// irqoffset necessary to add up the right qws, or else will spin (spiderman)
	int transferred = vifX.HasResumeOffset() ? vifX.GetResumeOffset() : 0;

	vifX.vifpacketsize = size;
	vifTransferLoop<idx>(data);

	transferred += size - vifX.vifpacketsize;

	//Make this a minimum of 1 cycle so if it's the end of the packet it doesnt just fall through.
	//Metal Saga can do this, just to be safe :)
	if (!idx) g_vif0Cycles += std::max(1, (int)((transferred * BIAS) >> 2));
	else	  g_vif1Cycles += std::max(1, (int)((transferred * BIAS) >> 2));

	const u32 resume_offset = transferred % 4;
	vifX.SetResumeOffset(resume_offset); // cannot lose the offset

	if (vifX.irq && vifX.cmd == 0) {
		VIF_LOG("Vif%d IRQ Triggering", idx);
		//Always needs to be set to return to the correct offset if there is data left.
		vifX.SetIrqStall(!!vifXch.chcr.STR);
	}

	if (!TTE) // *WARNING* - Tags CAN have interrupts! so lets just ignore the dma modifying stuffs (GT4)
	{
		transferred  = transferred >> 2;
		transferred = std::min((int)vifXch.qwc, transferred);
		vifXch.madr +=(transferred << 4);
		vifXch.qwc  -= transferred;

		hwDmacSrcTadrInc(vifXch);

		if(!vifXch.qwc)
		{
			vifX.SetTransferActive(false);
			vifX.ClearResumeOffset();
		}
		else if (resume_offset != 0)
		{
			vifX.SetResumeOffset(resume_offset);
		}
		else
		{
			vifX.ClearResumeOffset();
		}
	}
	else
	{
		if (resume_offset != 0)
			vifX.SetResumeOffset(resume_offset);
		else
			vifX.ClearResumeOffset();
	}

	vifExecQueue(idx);

	return !vifX.IsWaitingForStallState();
}

// When TTE is set to 1, MADR and QWC are not updated as part of the transfer.
bool VIF0transfer(const u32* data, int size, bool TTE) {
	return vifTransfer<0>(data, size, TTE);
}
bool VIF1transfer(const u32* data, int size, bool TTE) {
	return vifTransfer<1>(data, size, TTE);
}

// Every tag of a chain brings two codes, mostly NOPs and STCYCLs, and an UNPACK at the end whose data is what the tag points at.
bool VIF1transferTag(const u32* words)
{
	const u32 first = words[0], second = words[1], cmd = second >> 24;
	const bool unpack = (cmd & 0xe0) == 0x60 && (cmd & 3) != 3;
	if ((first >> 25) || ((cmd >> 1) && !unpack) || vif1.cmd || vif1.pass || vif1.irq || vif1.HasQueuedProgram() || vif1.IsWaitingForStallState() ||
		g_vifLoopRule == 1 || (IsDevBuild && TraceLogging.EE.VIFcode.IsActive()))
	{
		// Some games (like killzone) do Tags mid unpack, the nops will just write blank data
		// to the VU's, which breaks stuff, this is where the 128bit packet will fail, so we ignore the first 2 words.
		vif1.SetResumeOffset(2);
		return VIF1transfer(words, 2, true);
	}

	const auto cycle = [](u32 code) {
		vif1Regs.cycle.cl = static_cast<u8>(code);
		vif1Regs.cycle.wl = static_cast<u8>(code >> 8);
	};
	vif1Regs.stat.VPS |= VPS_TRANSFERRING;
	vif1Regs.stat.ER1 = false;
	vif1Regs.code = second;
	if (first >> 24)
		cycle(first);
	if (unpack)
	{
		vif1.cmd = cmd;
		vif1.vifpacketsize = g_vifLoopRule != 9 ? 1 : 0; // (it tells where in its quadword the data begins)
		vifUnpackSetup<1>(words + 1);
	}
	else if (cmd)
		cycle(second);
	vif1.vifpacketsize = 0;
	g_vif1Cycles += (4 * BIAS) >> 2;
	vif1.ClearResumeOffset();
	return true;
}
