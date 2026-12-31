// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

//------------------------------------------------------------------
// Micro VU - Pass 2 Functions
//------------------------------------------------------------------

//------------------------------------------------------------------
// Flag Allocators
//------------------------------------------------------------------

__fi static int getFlagRegId(uint fInst)
{
	static constexpr int gprFlags[4] = {VU_HOST_F0, VU_HOST_F1, VU_HOST_F2, VU_HOST_F3};
	pxAssert(fInst < 4);
	return gprFlags[fInst];
}

__fi static OakMemOperand mVUAllocOakCpuMem(s64 offset)
{
	return {oak::util::X27, offset};
}

__fi static OakMemOperand mVUAllocOakMvuMem(s64 offset)
{
	return {oak::util::X28, offset};
}

__fi static void mVUSetBitSFLAG_emit_oaknut(oak::WReg dst, oak::WReg src, u32 bitTest, u32 bitSet)
{
	oak::Label skip;
	oakAsm->TST(src, bitTest);
	oakAsm->B(oak::Cond::EQ, skip);
	oakAsm->ORR(dst, dst, bitSet);
	oakAsm->l(skip);
}

// Whether anything is set in each of the four groups of four lanes: ZS, SS in bits 0, 1 and Z, S in bits 8, 9.
__fi static void mVUFoldSFLAGGroups_emit_oaknut(oak::WReg dst, oak::WReg src)
{
	oakAsm->ORR(dst, src, src, oak::LogShift::LSR, 1);
	oakAsm->ORR(dst, dst, dst, oak::LogShift::LSR, 2); // bit 0 of a group: any of its four
	oakAsm->AND(dst, dst, 0x11111111); // (what is above does not get down to them)
	oakAsm->ORR(dst, dst, dst, oak::LogShift::LSR, 3); // (the groups' bits go in pairs)
}

// Convert the four denormalized lane groups into the four aggregate bits in
// the architectural status flag. This code is emitted into hot VU blocks, so
// keep it branchless: the old TST/B/ORR sequence added four runtime branches
// every time a status flag was normalized.
__fi static void mVUNormalizeSFLAGGroups_emit_oaknut(oak::WReg dst, oak::WReg src)
{
	pxAssert(dst.index() != src.index());
	pxAssert(dst.index() != OAK_WSCRATCH.index());
	pxAssert(src.index() != OAK_WSCRATCH.index());

	mVUFoldSFLAGGroups_emit_oaknut(OAK_WSCRATCH, src);
	oakAsm->UBFX(dst, OAK_WSCRATCH, 8, 2);
	oakAsm->BFI(dst, OAK_WSCRATCH, 6, 2);
}

// The whole architectural word: the groups, and the O/U/I/D bits with their sticky ones from bit 16 on.
// Bits 20 and 21 of the denormalized word, which would come where ZS and SS go, are never set.
__fi static void mVUNormalizeSFLAG_emit_oaknut(oak::WReg dst, oak::WReg src)
{
	pxAssert(dst.index() != src.index());
	pxAssert(dst.index() != OAK_WSCRATCH.index());
	pxAssert(src.index() != OAK_WSCRATCH.index());

	mVUFoldSFLAGGroups_emit_oaknut(OAK_WSCRATCH, src);
	oakAsm->LSR(dst, src, 14);
	oakAsm->BFXIL(dst, OAK_WSCRATCH, 8, 2);
	oakAsm->BFI(dst, OAK_WSCRATCH, 6, 2);
}

__fi void setBitSFLAG(int reg, int regT, int bitTest, int bitSet)
{
	recBeginOaknutEmit();
	const oak::WReg dst = oakWRegister(reg);
	const oak::WReg src = oakWRegister(regT);
//	skip.SetTarget();
	mVUSetBitSFLAG_emit_oaknut(dst, src, static_cast<u32>(bitTest), static_cast<u32>(bitSet));
	recEndOaknutEmit();
}

__fi void setBitFSEQ(int reg, int bitX)
{
	recBeginOaknutEmit();
	const oak::WReg dst = oakWRegister(reg);
	oak::Label skip;
	oakAsm->TST(dst, static_cast<u32>(bitX));
	oakAsm->B(oak::Cond::EQ, skip);
	oakAsm->ORR(dst, dst, static_cast<u32>(bitX));
	oakAsm->l(skip);
	recEndOaknutEmit();
}

static __fi void mVUclearNonStickyStatus_oaknut(oak::WReg dst, oak::WReg src)
{
	if (!mVUlocalRuleEnabled(5))
	{
		oakAsm->MOV(dst, src);
		oakAsm->MOV(OAK_WSCRATCH, 0xfffc00ffu);
		oakAsm->AND(dst, dst, OAK_WSCRATCH);
		return;
	}
	oakAsm->AND(dst, src, 0xfffc00ffu);
}

__fi void mVUallocSFLAGa(int reg, int fInstance)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oakWRegister(reg), oakWRegister(getFlagRegId(fInstance)));
	recEndOaknutEmit();
}

__fi void mVUallocSFLAGb(int reg, int fInstance)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oakWRegister(getFlagRegId(fInstance)), oakWRegister(reg));
	recEndOaknutEmit();
}

// Normalize Status Flag
__ri void mVUallocSFLAGc(int reg, int regT, int fInstance)
{
	recBeginOaknutEmit();
	const oak::WReg dst = oakWRegister(reg);
	oak::WReg src = oakWRegister(getFlagRegId(fInstance));
	if (src.index() == dst.index())
	{
		oakAsm->MOV(oakWRegister(regT), src);
		src = oakWRegister(regT);
	}
	mVUNormalizeSFLAG_emit_oaknut(dst, src);
	recEndOaknutEmit();
}

__fi void mVUallocMFLAGa(mV, int reg, int fInstance)
{
	recBeginOaknutEmit();
	oakLoad16(oakWRegister(reg),
		mVUAllocOakMvuMem(static_cast<s64>(offsetof(vuRegistersPack, microVU[mVU.index].macFlag[fInstance]))));
	recEndOaknutEmit();
}

__fi void mVUallocMFLAGb(mV, int reg, int fInstance)
{
	recBeginOaknutEmit();
    if (fInstance < 4) {
		oakStore32(oakWRegister(reg),
			mVUAllocOakMvuMem(static_cast<s64>(offsetof(vuRegistersPack, microVU[mVU.index].macFlag[fInstance]))));
    }
    else               {
		oakStore32(oakWRegister(reg),
			mVUAllocOakCpuMem(static_cast<s64>(offsetof(cpuRegistersPack, vuRegs[mVU.index].VI[REG_MAC_FLAG].UL))));
    }
	recEndOaknutEmit();
}

__fi void mVUallocCFLAGa(mV, int reg, int fInstance)
{
	recBeginOaknutEmit();
    if (fInstance < 4) {
		oakLoad32(oakWRegister(reg),
			mVUAllocOakMvuMem(static_cast<s64>(offsetof(vuRegistersPack, microVU[mVU.index].clipFlag[fInstance]))));
    }
    else               {
		oakLoad32(oakWRegister(reg),
			mVUAllocOakCpuMem(static_cast<s64>(offsetof(cpuRegistersPack, vuRegs[mVU.index].VI[REG_CLIP_FLAG].UL))));
    }
	recEndOaknutEmit();
}

__fi void mVUallocCFLAGb(mV, int reg, int fInstance)
{
	recBeginOaknutEmit();
    if (fInstance < 4) {
		oakStore32(oakWRegister(reg),
			mVUAllocOakMvuMem(static_cast<s64>(offsetof(vuRegistersPack, microVU[mVU.index].clipFlag[fInstance]))));
    }
    else               {
		oakStore32(oakWRegister(reg),
			mVUAllocOakCpuMem(static_cast<s64>(offsetof(cpuRegistersPack, vuRegs[mVU.index].VI[REG_CLIP_FLAG].UL))));
    }
	recEndOaknutEmit();
}

//------------------------------------------------------------------
// VI Reg Allocators
//------------------------------------------------------------------

void microRegAlloc::writeVIBackup(int reg)
{
	microVU& mVU = index ? microVU1 : microVU0;
	recBeginOaknutEmit();
	oakStore32(oakWRegister(reg), {oak::util::X28, static_cast<s64>(offsetof(vuRegistersPack, microVU[mVU.index].VIbackup))});
	recEndOaknutEmit();
}

//------------------------------------------------------------------
// P/Q Reg Allocators
//------------------------------------------------------------------

__ri void writeQreg(int reg, int qInstance)
{
	recBeginOaknutEmit();
	const oak::QReg dst = oakQRegister(VU_HOST_XMMPQ);
	const oak::QReg src = oakQRegister(reg);
    if (qInstance) {
		oakAsm->MOV(dst.Selem()[1], src.Selem()[0]);
    }
    else {
		oakAsm->MOV(dst.Selem()[0], src.Selem()[0]);
    }
	recEndOaknutEmit();
}
