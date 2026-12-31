// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-License-Identifier: GPL-3.0

#include "arm64/vu/Vif_UnpackNEON-arm64.h"
#include "MTVU.h"

#include "common/Assertions.h"
#include "common/Perf.h"
#include "common/StringUtil.h"

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static thread_local bool s_vifPairCopyEnabled = true;
int g_vifRecentRule = 0; // 1: a reset leaves the recent routines, 2: they are told apart without the mask, 3: they are not used,
                         // 4: expanded rows always go to the same registers, 5: an UNPACK round the end of the memory
                         // begins at its start, 6: the data of a packet is taken right after its words,
                         // 7: what is left at the end of the ring is not counted as read, 8: the mask is always sent as unused
#endif

static void vifStoreLane32(oak::QReg reg, int lane, OakMemOperand addr)
{
	oakAsm->UMOV(OAK_WSCRATCH2, reg.Selem()[lane]);
	oakStore32(OAK_WSCRATCH2, addr);
}

static void vifStoreLow32(oak::QReg reg, OakMemOperand addr)
{
	oakStoreScalar32(reg.toS(), addr);
}

static void vifStoreLow64(oak::QReg reg, OakMemOperand addr)
{
	oakStoreVector64(reg.toD(), addr);
}

static void vifStoreHigh64(oak::QReg reg, OakMemOperand addr)
{
	oakAsm->UMOV(OAK_XSCRATCH2, reg.Delem()[1]);
	oakStore64(OAK_XSCRATCH2, addr);
}

static void vifLoadQFromAddress(oak::QReg dst, const void* addr)
{
	oakMoveAddressToReg(OAK_XSCRATCH2, addr);
	oakAsm->LDR(dst, OAK_XSCRATCH2);
}

// The routine's third argument.
static OakMemOperand vifField(size_t offset)
{
	return {OAK_XARG3, static_cast<s64>(offset)};
}

static void mVUmergeRegs(oak::QReg dest, oak::QReg src, int xyzw, bool modXYZW = false, bool canModifySrc = false)
{
	xyzw &= 0xf;
	if ((dest.index() != src.index()) && (xyzw != 0))
	{
		if (xyzw == 0x8)
			oakAsm->MOV(dest.Selem()[0], src.Selem()[0]);
		else if (xyzw == 0xf)
			oakAsm->MOV(dest.B16(), src.B16());
		else
		{
			if (modXYZW)
			{
				if (xyzw == 1)
				{
					oakAsm->MOV(dest.Selem()[3], src.Selem()[0]);
					return;
				}
				else if (xyzw == 2)
				{
					oakAsm->MOV(dest.Selem()[2], src.Selem()[0]);
					return;
				}
				else if (xyzw == 4)
				{
					oakAsm->MOV(dest.Selem()[1], src.Selem()[0]);
					return;
				}
			}

			if (xyzw == 0)
				return;
			if (xyzw == 15)
			{
				oakAsm->MOV(dest.B16(), src.B16());
				return;
			}
			if (xyzw == 14 && canModifySrc)
			{
				// xyz - we can get rid of the mov if we swap the RA around
				oakAsm->MOV(src.Selem()[3], dest.Selem()[3]);
				oakAsm->MOV(dest.B16(), src.B16());
				return;
			}

			// reverse
			xyzw = ((xyzw & 1) << 3) | ((xyzw & 2) << 1) | ((xyzw & 4) >> 1) | ((xyzw & 8) >> 3);

			if ((xyzw & 3) == 3)
			{
				// xy
				oakAsm->MOV(dest.Delem()[0], src.Delem()[0]);
				xyzw &= ~3;
			}
			else if ((xyzw & 12) == 12)
			{
				// zw
				oakAsm->MOV(dest.Delem()[1], src.Delem()[1]);
				xyzw &= ~12;
			}

			// xyzw
			for (u32 i = 0; i < 4; i++)
			{
				if (xyzw & (1u << i))
					oakAsm->MOV(dest.Selem()[i], src.Selem()[i]);
			}
		}
	}
}

static void maskedVecWrite(oak::QReg reg, OakMemOperand addr, int xyzw)
{
	switch (xyzw)
	{
		case 5: // YW
			vifStoreLane32(reg, 1, {addr.base, addr.offset + 4}); // Y
			vifStoreLane32(reg, 3, {addr.base, addr.offset + 12}); // W
			break;

		case 9: // XW
			vifStoreLow32(reg, addr); // X
			vifStoreLane32(reg, 3, {addr.base, addr.offset + 12}); // W
			break;

		case 10: //XZ
			vifStoreLow32(reg, addr); // X
			vifStoreLane32(reg, 2, {addr.base, addr.offset + 8}); // Z
			break;

		case 3: // ZW
			vifStoreHigh64(reg, {addr.base, addr.offset + 8});
			break;

		case 11: //XZW
			vifStoreLow32(reg, addr); // X
			vifStoreHigh64(reg, {addr.base, addr.offset + 8}); // ZW
			break;

		case 13: // XYW
			vifStoreLow64(reg, addr);
			vifStoreLane32(reg, 3, {addr.base, addr.offset + 12});
			break;

		case 6: // YZ
			vifStoreLane32(reg, 1, {addr.base, addr.offset + 4});
			vifStoreLane32(reg, 2, {addr.base, addr.offset + 8});
			break;

		case 7: // YZW
			vifStoreLane32(reg, 1, {addr.base, addr.offset + 4});
			vifStoreHigh64(reg, {addr.base, addr.offset + 8});
			break;

		case 12: // XY
			vifStoreLow64(reg, addr);
			break;

		case 14: // XYZ
			vifStoreLow64(reg, addr);
			vifStoreLane32(reg, 2, {addr.base, addr.offset + 8}); // Z
			break;

		case 4:
			vifStoreLane32(reg, 1, {addr.base, addr.offset + 4});
			break; // Y
		case 2:
			vifStoreLane32(reg, 2, {addr.base, addr.offset + 8});
			break; // Z
		case 1:
			vifStoreLane32(reg, 3, {addr.base, addr.offset + 12});
			break; // W
		case 8:
			vifStoreLow32(reg, addr);
			break; // X

		case 0:
			Console.Error("maskedVecWrite case 0!");
			break;

		default:
			oakStore128(reg, addr);
			break; // XYZW
	}
}

void dVifReset(int idx)
{
	u8* const old_high_water = nVif[idx].recWritePtr;
	nVif[idx].vifBlocks.reset();
	if (VIF_RULE(1))
		nVif[idx].recent.Reset();

	const size_t offset = idx ? HostMemoryMap::VIF1recOffset : HostMemoryMap::VIF0recOffset;
	const size_t size = idx ? HostMemoryMap::VIF1recSize : HostMemoryMap::VIF0recSize;
	nVif[idx].recWritePtr = SysMemory::GetCodePtr(offset);
	nVif[idx].recEndPtr = nVif[idx].recWritePtr + (size - _256kb);
	SysMemory::DiscardCodeCachePages(nVif[idx].recWritePtr, old_high_water);
}

void dVifRelease(int idx)
{
	nVif[idx].vifBlocks.clear();
	nVif[idx].recent.Reset();
}

VifUnpackNEON_Dynarec::VifUnpackNEON_Dynarec(const nVifStruct& vif_, const nVifBlock& vifBlock_)
	: v(vif_)
	, vB(vifBlock_)
{
	const int wl = vB.wl ? vB.wl : 256; //0 is taken as 256 (KH2)
	isFill = (vB.cl < wl);
	usn = (vB.upkType >> 5) & 1;
	doMask = (vB.upkType >> 4) & 1;
	doMode = vB.mode & 3;
	IsAligned = vB.aligned;
	vCL = 0;
}

__fi void makeMergeMask(u32& x)
{
	x = ((x & 0x40) >> 6) | ((x & 0x10) >> 3) | (x & 4) | ((x & 1) << 3);
}

__fi void VifUnpackNEON_Dynarec::SetMasks(int cS) const
{
	//This could have ended up copying the row when there was no row to write.1810080
	u32 m0 = vB.mask; //The actual mask example 0x03020100
	u32 m3 = ((m0 & 0xaaaaaaaa) >> 1) & ~m0; //all the upper bits, so our example 0x01010000 & 0xFCFDFEFF = 0x00010000 just the cols (shifted right for maskmerge)
	u32 m2 = (m0 & 0x55555555) & (~m0 >> 1); // 0x1000100 & 0xFE7EFF7F = 0x00000100 Just the row

	if ((doMask && m2) || doMode)
	{
		oakLoad128(VIF_Q_ROW, vifField(offsetof(vifStruct, MaskRow)));
	}
	if (doMask && m3)
	{
		oakLoad128(VIF_Q_COL0, vifField(offsetof(vifStruct, MaskCol)));
		if ((cS >= 2) && (m3 & 0x0000ff00))
			oakAsm->DUP(VIF_Q_COL1.S4(), VIF_Q_COL0.Selem()[1]);
		if ((cS >= 3) && (m3 & 0x00ff0000))
			oakAsm->DUP(VIF_Q_COL2.S4(), VIF_Q_COL0.Selem()[2]);
		if ((cS >= 4) && (m3 & 0xff000000))
			oakAsm->DUP(VIF_Q_COL3.S4(), VIF_Q_COL0.Selem()[3]);
		if ((cS >= 1) && (m3 & 0x000000ff))
			oakAsm->DUP(VIF_Q_COL0.S4(), VIF_Q_COL0.Selem()[0]);
	}
	//if (doMask||doMode) loadRowCol((nVifStruct&)v);
}

void VifUnpackNEON_Dynarec::doMaskWrite(oak::QReg regX) const
{
	pxAssertMsg(regX.index() <= 1 || regX.index() >= VIF_BATCH, "Reg Overflow! Q2 to Q7 are reserved for masking.");

	const int cc = std::min(vCL, 3);
	u32 m0 = (vB.mask >> (cc * 8)) & 0xff; //The actual mask example 0xE4 (protect, col, row, clear)
	u32 m3 = ((m0 & 0xaa) >> 1) & ~m0; //all the upper bits (cols shifted right) cancelling out any write protects 0x10
	u32 m2 = (m0 & 0x55) & (~m0 >> 1); // all the lower bits (rows)cancelling out any write protects 0x04
	u32 m4 = (m0 & ~((m3 << 1) | m2)) & 0x55; //  = 0xC0 & 0x55 = 0x40 (for merge mask)

	makeMergeMask(m2);
	makeMergeMask(m3);
	makeMergeMask(m4);

	// The row is added to every channel first: those that it is not meant for are replaced below or not written.
	const u32 added = doMask ? ~(m2 | m3 | m4) & 0xf : 0xf;
	bool addsFirst = (doMode == 1 || doMode == 2) && doMask && added != 0 && added != 0xf;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	addsFirst &= s_vifPairCopyEnabled;
#endif
	if (addsFirst)
	{
		oakAsm->ADD(regX.S4(), regX.S4(), VIF_Q_ROW.S4());
		if (doMode == 2)
			mVUmergeRegs(VIF_Q_ROW, regX, added, false, false);
	}

	if (doMask && m2) // Merge MaskRow
	{
		mVUmergeRegs(regX, VIF_Q_ROW, m2);
	}

	if (doMask && m3) // Merge MaskCol
	{
		mVUmergeRegs(regX, oakQRegister(VIF_Q_COL0.index() + cc), m3);
	}

	if (doMode && !addsFirst)
	{
		u32 m5 = ~(m2 | m3 | m4) & 0xf;

		if (!doMask)
			m5 = 0xf;

		if (m5 < 0xf)
		{
			if (doMode == 3)
			{
				mVUmergeRegs(VIF_Q_ROW, regX, m5, false, false);
			}
			else
			{
				oakAsm->MOVI(VIF_Q_TEMP.S4(), 0);
				mVUmergeRegs(VIF_Q_TEMP, VIF_Q_ROW, m5, false, false);
				oakAsm->ADD(regX.S4(), regX.S4(), VIF_Q_TEMP.S4());
				if (doMode == 2)
					mVUmergeRegs(VIF_Q_ROW, regX, m5, false, false);
			}
		}
		else
		{
			if (doMode == 3)
			{
				oakAsm->MOV(VIF_Q_ROW.B16(), regX.B16());
			}
			else
			{
				oakAsm->ADD(regX.S4(), regX.S4(), VIF_Q_ROW.S4());
				if (doMode == 2)
				{
					oakAsm->MOV(VIF_Q_ROW.B16(), regX.B16());
				}
			}
		}
	}

	if (doMask && m4)
		maskedVecWrite(regX, dstIndirect, m4 ^ 0xf);
	else if (pairStores)
		StoreRow(regX);
	else
		oakStore128(regX, dstIndirect);
}

void VifUnpackNEON_Dynarec::writeBackRow() const
{
	oakStore128(VIF_Q_ROW, vifField(offsetof(vifStruct, MaskRow)));
}

void VifUnpackNEON_Dynarec::ModUnpack(int upknum, bool PostOp)
{
	switch (upknum)
	{
		case 0:
		case 1:
		case 2:
			if (PostOp)
			{
				UnpkLoopIteration++;
				UnpkLoopIteration = UnpkLoopIteration & 0x3;
			}
			break;

		case 4:
		case 5:
		case 6:
			if (PostOp)
			{
				UnpkLoopIteration++;
				UnpkLoopIteration = UnpkLoopIteration & 0x1;
			}
			break;

		case 8:
			if (PostOp)
			{
				UnpkLoopIteration++;
				UnpkLoopIteration = UnpkLoopIteration & 0x1;
			}
			break;
		case 9:
			if (!PostOp)
			{
				UnpkLoopIteration++;
			}
			break;
		case 10:
			if (!PostOp)
			{
				UnpkLoopIteration++;
			}
			break;

		case 12:
			break;
		case 13:
			break;
		case 14:
			break;
		case 15:
			break;

		case 3:
		case 7:
		case 11:
			// TODO: Needs hardware testing.
			// Dynasty Warriors 5: Empire  - Player 2 chose a character menu.
			Console.Warning("Vpu/Vif: Invalid Unpack %d", upknum);
			break;
	}
}

void VifUnpackNEON_Dynarec::ProcessMasks()
{
	skipProcessing = false;
	inputMasked = false;

	if (!doMask)
		return;

	const int cc = std::min(vCL, 3);
	const u32 full_mask = (vB.mask >> (cc * 8)) & 0xff;
	const u32 rowcol_mask = ((full_mask >> 1) | full_mask) & 0x55; // Rows or Cols being written instead of data, or protected.

	// Every channel is write protected for this cycle, no need to process anything.
	skipProcessing = full_mask == 0xff;

	// All channels are masked, no reason to process anything here.
	inputMasked = rowcol_mask == 0x55;
}

// Adapted from c8f32ece8b21a3e2ff027b77d60b4952b08083ce: adjacent V4-32 rows
// copy a pair at a time. Packet storage (EE DMA, partial buffer or MTVU ring)
// does not alias VU memory. Both argument bases are dead after this routine.
void VifUnpackNEON_Dynarec::EmitCopyRows(const std::vector<CopyRow>& rows) const
{
	constexpr s64 pairReach = 1008;
	const oak::XReg dstBase = dstIndirect.base;
	const oak::XReg srcBase = srcIndirect.base;
	s64 dstBias = 0, srcBias = 0;
	for (size_t i = 0; i < rows.size();)
	{
		const auto [dst, src] = rows[i];
		const bool paired = i + 1 < rows.size() &&
			rows[i + 1].first == dst + 16 && rows[i + 1].second == src + 16;
		if (paired)
		{
			if (dst - dstBias > pairReach)
			{
				oakAddSignedImm(dstBase, dstBase, dst - dstBias, OAK_XSCRATCH);
				dstBias = dst;
			}
			if (src - srcBias > pairReach)
			{
				oakAddSignedImm(srcBase, srcBase, src - srcBias, OAK_XSCRATCH);
				srcBias = src;
			}
			oakAsm->LDP(destReg, workReg, srcBase, oak::SOffset<11, 4>(src - srcBias));
			oakAsm->STP(destReg, workReg, dstBase, oak::SOffset<11, 4>(dst - dstBias));
			i += 2;
		}
		else
		{
			oakLoad128(destReg, {srcBase, src - srcBias});
			oakStore128(destReg, {dstBase, dst - dstBias});
			++i;
		}
	}
}

// Makes 12 bytes of V3-8 into four rows of V4-8 with a W of zero.
alignas(16) static constexpr u8 s_vifSpreadV3_8[16] = {0, 1, 2, 0xff, 3, 4, 5, 0xff, 6, 7, 8, 0xff, 9, 10, 11, 0xff};

// The next row of V4-16, V4-8 or V3-8, from a register that a load for two or four rows has filled: the packet has them side by
// side whatever the cycle does with the memory. False if this row has to be loaded alone. destReg is the row's register then.
bool VifUnpackNEON_Dynarec::NextBatchRow(int upknum, uint rowsLeft, int cycleSize)
{
	if (batchRow == batchRows)
	{
		batchRow = batchRows = 0;
		int rows = (upknum == 14 && rowsLeft >= 4) ? 4 : (rowsLeft >= 2 ? 2 : 0);
		if (upknum == 10)
		{
			// The load is for 16 bytes, all of them of this packet. W is not zero in the row IsAligned says; UnpkLoopIteration
			// has been moved on to this row's number already.
			const bool whole = IsAligned >= UnpkLoopIteration && IsAligned < UnpkLoopIteration + 4;
			rows = (spreadsV3 && rowsLeft >= 6 && !whole) ? 4 : 0;
		}
		if (!rows)
			return false;

		// Rows whose every channel comes from elsewhere need no data.
		bool needed[4] = {}, any = false;
		for (int i = 0, cl = vCL; i < rows; i++)
		{
			const u32 mask = (vB.mask >> (std::min(cl, 3) * 8)) & 0xff;
			needed[i] = !doMask || (((mask >> 1) | mask) & 0x55) != 0x55;
			any |= needed[i];
			if (++cl == cycleSize)
				cl = 0;
		}
		batchRows = rows;
		// The last row of the batch before may still wait to be stored.
		if (VIF_RULE(4))
			batchBank ^= VIF_BATCH ^ VIF_BATCH2;
		const auto row = [this](int i) { return oakQRegister(batchBank + i); };
		const auto widen = [this](oak::QReg low, oak::QReg high, oak::QReg src, bool want_low, bool want_high) {
			// `src` may be one of the two, the first use of it leaves it alone.
			if (want_high && high.index() != src.index())
			{
				if (usn)
					oakAsm->USHLL2(high.S4(), src.H8(), 0);
				else
					oakAsm->SSHLL2(high.S4(), src.H8(), 0);
			}
			if (want_low)
			{
				if (usn)
					oakAsm->USHLL(low.S4(), src.toD().H4(), 0);
				else
					oakAsm->SSHLL(low.S4(), src.toD().H4(), 0);
			}
		};
		if (any && upknum == 13)
		{
			oakLoad128(row(0), srcIndirect);
			widen(row(0), row(1), row(0), needed[0], needed[1]);
		}
		else if (any)
		{
			if (rows == 4)
			{
				oakLoad128(row(0), srcIndirect);
				if (upknum == 10)
					oakAsm->TBL(row(0).B16(), oak::List{row(0).B16()}, VIF_Q_SPREAD.B16());
				if (needed[2] || needed[3])
				{
					if (usn)
						oakAsm->USHLL2(row(2).H8(), row(0).B16(), 0);
					else
						oakAsm->SSHLL2(row(2).H8(), row(0).B16(), 0);
					widen(row(2), row(3), row(2), needed[2], needed[3]);
				}
			}
			else
			{
				oakLoadVector64(row(0).toD(), srcIndirect);
			}
			if (needed[0] || needed[1])
			{
				if (usn)
					oakAsm->USHLL(row(0).H8(), row(0).toD().B8(), 0);
				else
					oakAsm->SSHLL(row(0).H8(), row(0).toD().B8(), 0);
				widen(row(0), row(1), row(0), needed[0], needed[1]);
			}
		}
	}
	destReg = oakQRegister(batchBank + batchRow++);
	return true;
}

// V4-5: the shift and the mask that bring each field of the 16 bits to its lane.
alignas(16) static constexpr s32 s_vifShiftV4_5[4] = {3, -2, -7, -8};
alignas(16) static constexpr u32 s_vifMaskV4_5[4] = {0xf8, 0xf8, 0xf8, 0x80};

// The formats whose rows have a shorter way than the general one, written as well where that is part of it.
bool VifUnpackNEON_Dynarec::UnpackShort(int upknum, uint rowsLeft)
{
	if (upknum == 15)
	{
		if (!IsInputMasked())
		{
			oakLoad16(workGprW, srcIndirect);
			oakAsm->DUP(destReg.S4(), workGprW);
			oakAsm->USHL(destReg.S4(), destReg.S4(), VIF_Q_SPREAD.S4());
			oakAsm->AND(destReg.B16(), destReg.B16(), VIF_Q_SPREAD2.B16());
		}
		return false;
	}
	if (upknum == 4)
	{
		// v0 v1 v0 v1, or v0 v1 v0 0.
		oakLoadVector64(destReg.toD(), srcIndirect);
		if (IsAligned)
			oakAsm->FMOV(workReg.toS(), destReg.toS());
		oakAsm->STP(destReg.toD(), (IsAligned ? workReg : destReg).toD(), dstIndirect.base, oak::SOffset<10, 3>(dstIndirect.offset));
		return true;
	}

	// V2-16 and V2-8: the even row of a pair is the low half twice.
	if (UnpkLoopIteration == 0)
	{
		if (batchRows == 0 && rowsLeft >= 4)
		{
			if (upknum == 5)
			{
				oakLoad128(workReg, srcIndirect);
				if (usn)
					oakAsm->USHLL2(oakQRegister(VIF_BATCH).S4(), workReg.H8(), 0);
				else
					oakAsm->SSHLL2(oakQRegister(VIF_BATCH).S4(), workReg.H8(), 0);
			}
			else
			{
				oakLoadVector64(workReg.toD(), srcIndirect);
				if (usn)
				{
					oakAsm->USHLL(workReg.H8(), workReg.toD().B8(), 0);
					oakAsm->USHLL2(oakQRegister(VIF_BATCH).S4(), workReg.H8(), 0);
				}
				else
				{
					oakAsm->SSHLL(workReg.H8(), workReg.toD().B8(), 0);
					oakAsm->SSHLL2(oakQRegister(VIF_BATCH).S4(), workReg.H8(), 0);
				}
			}
			if (usn)
				oakAsm->USHLL(workReg.S4(), workReg.toD().H4(), 0);
			else
				oakAsm->SSHLL(workReg.S4(), workReg.toD().H4(), 0);
			batchRows = 1;
		}
		else if (batchRows)
		{
			workReg = oakQRegister(VIF_BATCH);
			batchRows = 0;
		}
		else if (upknum == 5)
			xPMOVXX16(workReg);
		else
			xPMOVXX8(workReg);
		oakAsm->STP(workReg.toD(), workReg.toD(), dstIndirect.base, oak::SOffset<10, 3>(dstIndirect.offset));
	}
	else
	{
		oakAsm->DUP(destReg.D2(), workReg.Delem()[1]);
		oakStore128(destReg, dstIndirect);
		workReg = VIF_Q_WORK;
	}
	return true;
}

void VifUnpackNEON_Dynarec::StoreWaiting()
{
	if (rowWaits)
		oakStore128(waitingReg, {dstIndirect.base, dstIndirect.offset - 16});
	rowWaits = false;
}

// For rows of which every channel is written.
void VifUnpackNEON_Dynarec::StoreRow(oak::QReg reg) const
{
	if (rowWaits)
	{
		oakAsm->STP(waitingReg, reg, dstIndirect.base, oak::SOffset<11, 4>(dstIndirect.offset - 16));
		rowWaits = false;
	}
	else
	{
		waitingReg = reg;
		rowWaits = true;
	}
}

void VifUnpackNEON_Dynarec::CompileRoutine()
{
	const int wl = vB.wl ? vB.wl : 256; //0 is taken as 256 (KH2)
	const int upkNum = vB.upkType & 0xf;
	const u8& vift = nVifT[upkNum];
	const int cycleSize = isFill ? vB.cl : wl;
	const int blockSize = isFill ? wl : vB.cl;
	const int skipSize = blockSize - cycleSize;

	uint vNum = vB.num ? vB.num : 256;
	doMode = (upkNum == 0xf) ? 0 : doMode; // V4_5 has no mode feature.
	UnpkNoOfIterations = 0;

	pxAssume(vCL == 0);

	// Value passed determines # of col regs we need to load
	SetMasks(isFill ? blockSize : cycleSize);

	bool straightCopy = upkNum == 0xc && !doMask && !doMode;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	straightCopy &= s_vifPairCopyEnabled;
#endif
	std::vector<CopyRow> copyRows;
	if (straightCopy)
		copyRows.reserve(vNum);

	bool shorter = !isFill && !straightCopy;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	shorter &= s_vifPairCopyEnabled;
#endif
	spreadsV3 = shorter && upkNum == 10 && vNum >= 8;
	if (spreadsV3)
		vifLoadQFromAddress(VIF_Q_SPREAD, s_vifSpreadV3_8);
	const bool batches = shorter && (upkNum == 13 || upkNum == 14 || spreadsV3);
	bool protects = false;
	for (int cl = 0; doMask && cl < std::min(cycleSize, 4); cl++)
	{
		const u32 mask = (vB.mask >> (cl * 8)) & 0xff;
		protects |= (mask & (mask >> 1) & 0x55) != 0;
	}
	pairStores = shorter && !protects && (cycleSize >= 2 || skipSize == 0);
	halfStores = shorter && IsUnmaskedOp() && !pairStores && (upkNum == 4 || upkNum == 5 || upkNum == 6);
	const bool colours = shorter && upkNum == 15;
	if (colours)
	{
		vifLoadQFromAddress(VIF_Q_SPREAD, s_vifShiftV4_5);
		vifLoadQFromAddress(VIF_Q_SPREAD2, s_vifMaskV4_5);
	}
	const oak::QReg alternate[2] = {destReg, VIF_Q_DEST2};

	while (vNum)
	{
		// Determine if reads/processing can be skipped.
		ProcessMasks();

		if (!straightCopy && srcIndirect.offset >= 240)
		{
			oakAddSignedImm(srcIndirect.base, srcIndirect.base, srcIndirect.offset, OAK_XSCRATCH);
			srcIndirect.offset = 0;
		}

		if (vCL < cycleSize)
		{
			ModUnpack(upkNum, false);
			if (straightCopy)
				copyRows.emplace_back(dstIndirect.offset, srcIndirect.offset);
			else
			{
				// STP reaches 1008 bytes, or 504 with halves.
				if ((pairStores && !rowWaits && dstIndirect.offset > 976) || (halfStores && dstIndirect.offset > 504))
				{
					oakAddSignedImm(dstIndirect.base, dstIndirect.base, dstIndirect.offset, OAK_XSCRATCH);
					dstIndirect.offset = 0;
				}
				bool written = false;
				if (!batches || !NextBatchRow(upkNum, vNum, cycleSize))
				{
					destReg = alternate[rowWaits];
					if (halfStores || colours)
						written = UnpackShort(upkNum, vNum);
					else
						xUnpack(upkNum);
				}
				if (written)
					;
				else if (pairStores && IsUnmaskedOp())
					StoreRow(destReg);
				else
					xMovDest();
			}
			ModUnpack(upkNum, true);

			dstIndirect.offset += 16;
			// The next row is not beside this one, or there is none.
			if (rowWaits && (vNum == 1 || (skipSize && vCL + 1 == cycleSize)))
				StoreWaiting();
			srcIndirect.offset += vift;

			vNum--;
			if (++vCL == blockSize)
				vCL = 0;
		}
		else if (isFill)
		{
			if (straightCopy)
				copyRows.emplace_back(dstIndirect.offset, srcIndirect.offset);
			else
			{
				xUnpack(upkNum);
				xMovDest();
			}

			// dstIndirect += 16;
			dstIndirect.offset += 16;

			vNum--;
			if (++vCL == blockSize)
				vCL = 0;
		}
		else
		{
			// dstIndirect += (16 * skipSize);
			dstIndirect.offset += 16 * skipSize;
			vCL = 0;
		}
	}

	if (straightCopy)
		EmitCopyRows(copyRows);

	if (doMode >= 2)
		writeBackRow();

	oakAsm->RET();
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" u32 EmuCoreXOracleCompileVifPairCopy(u32 index, const nVifBlock* block,
    u8* code, u32 capacity, bool candidate)
{
    pxAssert(index < 2 && !oakHasBlock());
    const u32 savedIndex=nVif[index].idx;
    const bool savedPairCopy=s_vifPairCopyEnabled;
    nVif[index].idx=index;
    s_vifPairCopyEnabled=candidate;
    oakSetAsmPtr(code,capacity);
    u8* const begin=oakStartBlock();
    VifUnpackNEON_Dynarec(nVif[index],*block).CompileRoutine();
    u8* const end=oakEndBlock();
    nVif[index].idx=savedIndex;
    s_vifPairCopyEnabled=savedPairCopy;
    return static_cast<u32>(end-begin);
}
#endif

static u16 dVifComputeLength(uint cl, uint wl, u8 num, bool isFill)
{
	// The VIF NUM field encodes 256 vectors as zero. Use the decoded count for
	// both the vector data and skip-block span; using raw num below made blocks
	// zero and unsigned-wrapped (blocks - 1), which could under-estimate the
	// destination range and incorrectly select the non-wrapping fast path.
	const uint effective_num = num ? num : 256;
	uint length = effective_num * 16;

	if (!isFill)
	{
		const uint skipSize = (cl - wl) * 16;
		const uint blocks = (effective_num + (wl - 1)) / wl;
		length += (blocks - 1) * skipSize;
	}

	return std::min(length, 0xFFFFu);
}

_vifT __fi nVifBlock* dVifCompile(nVifBlock& block, bool isFill)
{
	nVifStruct& v = nVif[idx];

	// Check size before the compilation
	if (v.recWritePtr >= v.recEndPtr)
		dVifReset(idx);

	// recEndPtr is the reset threshold. The reserved 256 KiB remains available
	// to the block already being compiled, but Oaknut must never cross into the
	// neighboring code-cache region.
	const size_t offset = idx ? HostMemoryMap::VIF1recOffset : HostMemoryMap::VIF0recOffset;
	const size_t size = idx ? HostMemoryMap::VIF1recSize : HostMemoryMap::VIF0recSize;
	u8* const physical_end = SysMemory::GetCodePtr(offset + size);
	pxAssert(v.recWritePtr < physical_end);
	oakSetAsmPtr(v.recWritePtr, physical_end - v.recWritePtr);

	block.startPtr = (uptr)oakStartBlock();
	block.length = dVifComputeLength(block.cl, block.wl, block.num, isFill);
	v.vifBlocks.add(block);

	VifUnpackNEON_Dynarec(v, block).CompileRoutine();

	Perf::vif.RegisterPC(v.recWritePtr, oakGetCurrentCodePointer() - v.recWritePtr, block.upkType /* FIXME ideally a key*/);
	v.recWritePtr = oakEndBlock();

	return &block;
}

// The routine of a key that was not among the recent ones, found or made. It is far from the way that nearly every
// UNPACK takes, so that this one keeps no registers and ends with a jump to the routine.
_vifT __noinline static void dVifFind(const nVifUnpackKey& key, nVifRecent::Entry& entry)
{
	nVifBlock block;
	block.hash_key = key.hash_key;
	block.key0 = key.key0;
	block.key1 = key.key1;

	// Seach in cache before trying to compile the block
	const nVifBlock* b = nVif[idx].vifBlocks.find(block);
	if (!b) [[unlikely]]
		b = dVifCompile<idx>(block, key.IsFill());
	entry = {key.hash_key, key.key0, key.key1, b->length, b->startPtr};
}

// What an UNPACK writes would go round the end of the memory.
__noinline static void dVifUnpackWrap(int idx, const nVifUnpackKey& key, const u8* data, vifStruct& vif)
{
	if (idx && THREAD_VU1)
	{
		key.Apply(vif, vu1Thread.vifRegs);
		if (!VIF_RULE(5))
			vif.tag.addr = 0;
	}
	_nVifUnpack(idx, data, key.key1 & 0xFF, key.IsFill());
}

_vifT static __fi void dVifRun(const nVifUnpackKey& key, const u8* data, vifStruct& vif)
{
	const u64 type_and_mask = key.TypeAndMask() & (VIF_RULE(2) ? ~0ull : 0xFFFFFFFFull);
	nVifRecent::Entry& found = nVif[idx].recent.Slot(type_and_mask, key.key1);
	bool known = found.Is(key.TypeAndMask(), key.key1) && VIF_RULE(3);
	if (!VIF_RULE(2))
		known = found.hash_key == key.hash_key && found.key1 == key.key1;
	if (!known) [[unlikely]]
		dVifFind<idx>(key, found);

	constexpr u32 vuMemLimit = idx ? 0x4000 : 0x1000;
	const u32 start = key.addr & (vuMemLimit - 0x10);
	if (start + found.length > vuMemLimit) [[unlikely]]
		return dVifUnpackWrap(idx, key, data, vif);
	((nVifrecCall)found.startPtr)((uptr)g_cpuRegistersPack.vuRegs[idx].Mem + start, (uptr)data, &vif);
}

_vifT __fi void dVifUnpack(const u8* data, bool isFill)
{
	vifStruct& vif = MTVU_VifX;
	dVifRun<idx>(nVifUnpackKey::Make(vif, MTVU_VifXRegs, isFill), data, vif);
}

void dVifUnpackMTVU(const nVifUnpackKey& key, const u8* data, vifStruct& vif)
{
	dVifRun<1>(key, data, vif);
}

template void dVifUnpack<0>(const u8* data, bool isFill);
template void dVifUnpack<1>(const u8* data, bool isFill);
