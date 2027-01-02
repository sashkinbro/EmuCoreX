// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0

#include "OaknutHelpers-arm64.h"
#include "vu/microVU_Persist-arm64.h"

#include "common/Assertions.h"
#include "common/HostSys.h"

#include <bit>
#include <cstring>
#include <new>

static bool oakIsSigned9(s64 value)
{
	return value >= -256 && value <= 255;
}

static bool oakIsUnsignedScaled(s64 value, u32 scale, u32 bits)
{
	if (value < 0 || (value & (static_cast<s64>(scale) - 1)) != 0)
		return false;

	const u64 encoded = static_cast<u64>(value) >> std::countr_zero(scale);
	return encoded < (1ull << bits);
}

static bool oakIsAddLsl12Scaled(s64 value, u32 scale)
{
	return value > 0 && (value >> 12) <= 4095 && oakIsUnsignedScaled(value & 0xfff, scale, 12);
}

static oak::XReg oakScratchAvoiding(oak::XReg reg)
{
	return (reg.index() == OAK_XSCRATCH.index()) ? OAK_XSCRATCH2 : OAK_XSCRATCH;
}

static oak::XReg oakScratchAvoiding(oak::XReg first, oak::XReg second)
{
	if (first.index() != OAK_XSCRATCH.index() && second.index() != OAK_XSCRATCH.index())
		return OAK_XSCRATCH;

	if (first.index() != OAK_XSCRATCH2.index() && second.index() != OAK_XSCRATCH2.index())
		return OAK_XSCRATCH2;

	pxFailRel("No free oak scratch register for memory helper");
	return OAK_XSCRATCH;
}

oak::WReg oakWRegister(int n)
{
	pxAssert(static_cast<unsigned>(n) < 32);
	return oak::WReg(n);
}

oak::XReg oakXRegister(int n)
{
	pxAssert(static_cast<unsigned>(n) < 32);
	return oak::XReg(n);
}

oak::SReg oakSRegister(int n)
{
	pxAssert(static_cast<unsigned>(n) < 32);
	return oak::SReg(n);
}

oak::DReg oakDRegister(int n)
{
	pxAssert(static_cast<unsigned>(n) < 32);
	return oak::DReg(n);
}

oak::QReg oakQRegister(int n)
{
	pxAssert(static_cast<unsigned>(n) < 32);
	return oak::QReg(n);
}

bool oakIsCalleeSavedRegister(int reg)
{
	return reg >= 19;
}

bool oakIsCallerSaved(int id)
{
	return id <= 15;
}

bool oakIsCallerSavedXmm(int id)
{
	return true;
}

thread_local oak::CodeGenerator* oakAsm;
thread_local u8* oakAsmPtr;
thread_local size_t oakAsmCapacity;
alignas(oak::CodeGenerator) static thread_local unsigned char oakAsmStorage[sizeof(oak::CodeGenerator)];

void oakSetAsmPtr(void* ptr, size_t capacity)
{
	pxAssert(!oakAsm);
	oakAsmPtr = static_cast<u8*>(ptr);
	oakAsmCapacity = capacity;
}

void oakAlignAsmPtr()
{
	static constexpr uintptr_t ALIGNMENT = 16;
	u8* new_ptr = reinterpret_cast<u8*>((reinterpret_cast<uintptr_t>(oakAsmPtr) + (ALIGNMENT - 1)) & ~(ALIGNMENT - 1));
	pxAssert(static_cast<size_t>(new_ptr - oakAsmPtr) <= oakAsmCapacity);
	oakAsmCapacity -= new_ptr - oakAsmPtr;
	oakAsmPtr = new_ptr;
}

u8* oakStartBlock()
{
	oakAlignAsmPtr();
	return oakStartBlockHere();
}

u8* oakStartBlockHere()
{
	HostSys::BeginCodeWrite();

	pxAssert(!oakAsm);
	oakAsm = new (static_cast<void*>(oakAsmStorage)) oak::CodeGenerator(reinterpret_cast<u32*>(oakAsmPtr));
	return oakAsmPtr;
}

u8* oakEndBlock()
{
	pxAssert(oakAsm);

	const u32 size = static_cast<u32>(oakAsm->offset());
	pxAssert(size < oakAsmCapacity);

	oakAsm->~CodeGenerator();
	oakAsm = nullptr;

	HostSys::EndCodeWrite();
	HostSys::FlushInstructionCache(oakAsmPtr, size);

	oakAsmPtr += size;
	oakAsmCapacity -= size;
	return oakAsmPtr;
}

void oakMovImm64(oak::XReg reg, u64 imm)
{
	pxAssert(oakAsm);
	int zero_hw = 0;
	int ones_hw = 0;
	for (int i = 0; i < 4; ++i)
	{
		const u16 hw = static_cast<u16>(imm >> (i * 16));
		if (hw == 0)
			++zero_hw;
		else if (hw == 0xFFFFu)
			++ones_hw;
	}
	if (ones_hw > zero_hw)
	{
		int first = -1;
		for (int i = 0; i < 4; ++i)
		{
			const u16 hw = static_cast<u16>(imm >> (i * 16));
			if (hw != 0xFFFFu)
			{
				first = i;
				break;
			}
		}
		if (first < 0)
		{
			oakAsm->MOVN(reg, 0);
			return;
		}
		const u16 inv = static_cast<u16>(~static_cast<u16>(imm >> (first * 16)));
		switch (first)
		{
			case 0: oakAsm->MOVN(reg, inv); break;
			case 1: oakAsm->MOVN(reg, {inv, oak::MovImm16Shift::SHL_16}); break;
			case 2: oakAsm->MOVN(reg, {inv, oak::MovImm16Shift::SHL_32}); break;
			case 3: oakAsm->MOVN(reg, {inv, oak::MovImm16Shift::SHL_48}); break;
		}
		for (int i = 0; i < 4; ++i)
		{
			if (i == first)
				continue;
			const u16 hw = static_cast<u16>(imm >> (i * 16));
			if (hw == 0xFFFFu)
				continue;
			switch (i)
			{
				case 0: oakAsm->MOVK(reg, hw); break;
				case 1: oakAsm->MOVK(reg, {hw, oak::MovImm16Shift::SHL_16}); break;
				case 2: oakAsm->MOVK(reg, {hw, oak::MovImm16Shift::SHL_32}); break;
				case 3: oakAsm->MOVK(reg, {hw, oak::MovImm16Shift::SHL_48}); break;
			}
		}
		return;
	}
	oakAsm->MOV(reg, imm);
}

void oakMoveAddressToReg(oak::XReg reg, const void* addr)
{
	pxAssert(oakAsm);
	if (oakAddressRecorder)
	{
		// Record a fixed-width run so every relocated address is representable,
		// including tagged pointers and a differently placed module or arena.
		oakAddressRecorder->ClassifyAddress(addr);
		u8* const at = oakGetCurrentCodePointer();
		const u64 value = reinterpret_cast<uintptr_t>(addr);
		oakAsm->MOVZ(reg, static_cast<u16>(value));
		oakAsm->MOVK(reg, {static_cast<u16>(value >> 16), oak::MovImm16Shift::SHL_16});
		oakAsm->MOVK(reg, {static_cast<u16>(value >> 32), oak::MovImm16Shift::SHL_32});
		oakAsm->MOVK(reg, {static_cast<u16>(value >> 48), oak::MovImm16Shift::SHL_48});
		oakAddressRecorder->OnMovRun(at, 4, addr);
		return;
	}
	oakAsm->MOVP2R(reg, addr);
}

template<unsigned Bits>
static bool oakBranchTargetInRange(const void* ptr)
{
	// Unsigned subtraction also handles backwards targets without subtracting
	// unrelated pointers or overflowing signed address arithmetic.
	const uintptr_t offset = reinterpret_cast<uintptr_t>(ptr) -
		reinterpret_cast<uintptr_t>(oakGetCurrentCodePointer());
	constexpr uintptr_t reach = uintptr_t{1} << (Bits - 1);
	return (offset & 3) == 0 && offset + reach < reach * 2;
}

void oakEmitJmp(const void* ptr)
{
	pxAssert(oakAsm);
	if (oakBranchTargetInRange<28>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel26);
		oakAsm->B(ptr);
		return;
	}
	oakMoveAddressToReg(OAK_XSCRATCH, ptr);
	oakAsm->BR(OAK_XSCRATCH);
}

void oakEmitCall(const void* ptr)
{
	pxAssert(oakAsm);
	if (oakBranchTargetInRange<28>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel26);
		oakAsm->BL(ptr);
		return;
	}
	oakMoveAddressToReg(OAK_XSCRATCH, ptr);
	oakAsm->BLR(OAK_XSCRATCH);
}

void oakEmitCondBranch(oak::Cond cond, const void* ptr)
{
	pxAssert(oakAsm);
	if (static_cast<unsigned>(cond) < 14 && oakBranchTargetInRange<21>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel19);
		oakAsm->B(cond, ptr);
		return;
	}
	oak::Label branch_not_taken;
	oakAsm->B(oak::invert(cond), branch_not_taken);
	oakEmitJmp(ptr);
	oakAsm->l(branch_not_taken);
}

void oakEmitCbz(oak::WReg reg, const void* ptr)
{
	pxAssert(oakAsm);
	if (oakBranchTargetInRange<21>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel19);
		oakAsm->CBZ(reg, ptr);
		return;
	}
	oak::Label branch_not_taken;
	oakAsm->CBNZ(reg, branch_not_taken);
	oakEmitJmp(ptr);
	oakAsm->l(branch_not_taken);
}

void oakEmitCbz(oak::XReg reg, const void* ptr)
{
	pxAssert(oakAsm);
	if (oakBranchTargetInRange<21>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel19);
		oakAsm->CBZ(reg, ptr);
		return;
	}
	oak::Label branch_not_taken;
	oakAsm->CBNZ(reg, branch_not_taken);
	oakEmitJmp(ptr);
	oakAsm->l(branch_not_taken);
}

void oakEmitCbnz(oak::WReg reg, const void* ptr)
{
	pxAssert(oakAsm);
	if (oakBranchTargetInRange<21>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel19);
		oakAsm->CBNZ(reg, ptr);
		return;
	}
	oak::Label branch_not_taken;
	oakAsm->CBZ(reg, branch_not_taken);
	oakEmitJmp(ptr);
	oakAsm->l(branch_not_taken);
}

void oakEmitCbnz(oak::XReg reg, const void* ptr)
{
	pxAssert(oakAsm);
	if (oakBranchTargetInRange<21>(ptr))
	{
		if (oakAddressRecorder)
			oakAddressRecorder->OnBranch(oakGetCurrentCodePointer(), ptr, OakAddressRecorder::BranchForm::Rel19);
		oakAsm->CBNZ(reg, ptr);
		return;
	}
	oak::Label branch_not_taken;
	oakAsm->CBZ(reg, branch_not_taken);
	oakEmitJmp(ptr);
	oakAsm->l(branch_not_taken);
}

void oakEmitJmpPtr(void* code, const void* dst, bool flush_icache)
{
	const s64 displacement = static_cast<s64>(reinterpret_cast<intptr_t>(dst) - reinterpret_cast<intptr_t>(code));
	pxAssert((displacement & 3) == 0);
	pxAssert(displacement >= -(1ll << 27) && displacement < (1ll << 27));

	const u32 imm26 = static_cast<u32>((displacement >> 2) & 0x03ffffff);
	const u32 encoded = 0x14000000u | imm26;
	std::memcpy(code, &encoded, sizeof(encoded));
	if (oakAddressRecorder)
		oakAddressRecorder->OnBranch(static_cast<u8*>(code), dst, OakAddressRecorder::BranchForm::Rel26);

	if (flush_icache)
		HostSys::FlushInstructionCache(code, sizeof(encoded));
}

void oakEmitCallPtr(void* code, const void* dst, bool flush_icache)
{
	const s64 displacement = static_cast<s64>(reinterpret_cast<intptr_t>(dst) - reinterpret_cast<intptr_t>(code));
	pxAssert((displacement & 3) == 0);
	pxAssert(displacement >= -(1ll << 27) && displacement < (1ll << 27));

	const u32 imm26 = static_cast<u32>((displacement >> 2) & 0x03ffffff);
	const u32 encoded = 0x94000000u | imm26;
	std::memcpy(code, &encoded, sizeof(encoded));
	if (oakAddressRecorder)
		oakAddressRecorder->OnBranch(static_cast<u8*>(code), dst, OakAddressRecorder::BranchForm::Rel26);

	if (flush_icache)
		HostSys::FlushInstructionCache(code, sizeof(encoded));
}

void oakPatchBranchPreserveLink(void* code, const void* dst, bool flush_icache)
{
	u32 existing = 0;
	std::memcpy(&existing, code, sizeof(existing));
	pxAssert((existing & 0x7c000000u) == 0x14000000u);
	if ((existing & 0x80000000u) != 0)
		oakEmitCallPtr(code, dst, flush_icache);
	else
		oakEmitJmpPtr(code, dst, flush_icache);
}

void oakPatchCondBranch(void* code, const void* dst, oak::Cond cond, bool flush_icache)
{
	const s64 displacement = static_cast<s64>(reinterpret_cast<intptr_t>(dst) - reinterpret_cast<intptr_t>(code));
	pxAssert((displacement & 3) == 0);
	pxAssert(displacement >= -(1ll << 20) && displacement < (1ll << 20));

	const u32 imm19 = static_cast<u32>((displacement >> 2) & 0x0007ffff);
	const u32 encoded = 0x54000000u | (imm19 << 5) | static_cast<u32>(cond);
	std::memcpy(code, &encoded, sizeof(encoded));
	if (oakAddressRecorder)
		oakAddressRecorder->OnBranch(static_cast<u8*>(code), dst, OakAddressRecorder::BranchForm::Rel19);

	if (flush_icache)
		HostSys::FlushInstructionCache(code, sizeof(encoded));
}

void oakAddSignedImm(oak::WReg dst, oak::WReg src, s32 imm, oak::WReg scratch)
{
	pxAssert(oakAsm);
	if (imm == 0)
	{
		if (dst.index() != src.index())
			oakAsm->MOV(dst, src);
		return;
	}

	if (imm > 0 && imm <= 4095)
	{
		oakAsm->ADD(dst, src, static_cast<u32>(imm));
		return;
	}

	if (imm < 0 && imm >= -4095)
	{
		oakAsm->SUB(dst, src, static_cast<u32>(-imm));
		return;
	}

	oakAsm->MOV(scratch, static_cast<u32>(imm));
	oakAsm->ADD(dst, src, scratch);
}

void oakAddSignedImm(oak::XReg dst, oak::XReg src, s64 imm, oak::XReg scratch)
{
	pxAssert(oakAsm);
	if (imm == 0)
	{
		if (dst.index() != src.index())
			oakAsm->MOV(dst, src);
		return;
	}

	if (imm > 0 && imm <= 4095)
	{
		oakAsm->ADD(dst, src, static_cast<u32>(imm));
		return;
	}

	if (imm < 0 && imm >= -4095)
	{
		oakAsm->SUB(dst, src, static_cast<u32>(-imm));
		return;
	}

	oakAsm->MOV(scratch, static_cast<u64>(imm));
	oakAsm->ADD(dst, src, scratch);
}

void oakLoad32(oak::WReg dst, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 4, 12))
		return oakAsm->LDR(dst, mem.base, oak::POffset<14, 2>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->LDUR(dst, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 4))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->LDR(dst, scratch, oak::POffset<14, 2>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->LDR(dst, scratch);
}

void oakLoadScalar32(oak::SReg dst, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 4, 12))
		return oakAsm->LDR(dst, mem.base, oak::POffset<14, 2>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->LDUR(dst, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 4))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->LDR(dst, scratch, oak::POffset<14, 2>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->LDR(dst, scratch);
}

void oakLoad64(oak::XReg dst, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 8, 12))
		return oakAsm->LDR(dst, mem.base, oak::POffset<15, 3>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->LDUR(dst, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 8))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->LDR(dst, scratch, oak::POffset<15, 3>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->LDR(dst, scratch);
}

void oakLoadVector64(oak::DReg dst, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 8, 12))
		return oakAsm->LDR(dst, mem.base, oak::POffset<15, 3>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->LDUR(dst, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 8))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->LDR(dst, scratch, oak::POffset<15, 3>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->LDR(dst, scratch);
}

void oakLoad16(oak::WReg dst, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 2, 12))
		return oakAsm->LDRH(dst, mem.base, oak::POffset<13, 1>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->LDURH(dst, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 2))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->LDRH(dst, scratch, oak::POffset<13, 1>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->LDRH(dst, scratch);
}

void oakLoad128(oak::QReg dst, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 16, 12))
		return oakAsm->LDR(dst, mem.base, oak::POffset<16, 4>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->LDUR(dst, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 16))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->LDR(dst, scratch, oak::POffset<16, 4>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->LDR(dst, scratch);
}

void oakStore32(oak::WReg src, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (src.index() == mem.base.index())
	{
		const oak::XReg scratch = oakScratchAvoiding(mem.base);
		oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
		oakAsm->ADD(scratch, mem.base, scratch);
		return oakAsm->STR(src, scratch);
	}
	if (oakIsUnsignedScaled(mem.offset, 4, 12))
		return oakAsm->STR(src, mem.base, oak::POffset<14, 2>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->STUR(src, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(src.toX(), mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 4))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->STR(src, scratch, oak::POffset<14, 2>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->STR(src, scratch);
}

void oakStoreScalar32(oak::SReg src, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 4, 12))
		return oakAsm->STR(src, mem.base, oak::POffset<14, 2>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->STUR(src, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 4))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->STR(src, scratch, oak::POffset<14, 2>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->STR(src, scratch);
}

void oakStore64(oak::XReg src, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (src.index() == mem.base.index())
	{
		const oak::XReg scratch = oakScratchAvoiding(mem.base);
		oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
		oakAsm->ADD(scratch, mem.base, scratch);
		return oakAsm->STR(src, scratch);
	}
	if (oakIsUnsignedScaled(mem.offset, 8, 12))
		return oakAsm->STR(src, mem.base, oak::POffset<15, 3>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->STUR(src, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(src, mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 8))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->STR(src, scratch, oak::POffset<15, 3>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->STR(src, scratch);
}

void oakStoreVector64(oak::DReg src, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 8, 12))
		return oakAsm->STR(src, mem.base, oak::POffset<15, 3>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->STUR(src, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 8))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->STR(src, scratch, oak::POffset<15, 3>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->STR(src, scratch);
}

void oakStore16(oak::WReg src, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (src.index() == mem.base.index())
	{
		const oak::XReg scratch = oakScratchAvoiding(mem.base);
		oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
		oakAsm->ADD(scratch, mem.base, scratch);
		return oakAsm->STRH(src, scratch);
	}
	if (oakIsUnsignedScaled(mem.offset, 2, 12))
		return oakAsm->STRH(src, mem.base, oak::POffset<13, 1>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->STURH(src, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(src.toX(), mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 2))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->STRH(src, scratch, oak::POffset<13, 1>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->STRH(src, scratch);
}

void oakStore128(oak::QReg src, OakMemOperand mem)
{
	pxAssert(oakAsm);
	if (oakIsUnsignedScaled(mem.offset, 16, 12))
		return oakAsm->STR(src, mem.base, oak::POffset<16, 4>(mem.offset));
	if (oakIsSigned9(mem.offset))
		return oakAsm->STUR(src, mem.base, oak::SOffset<9, 0>(mem.offset));

	const oak::XReg scratch = oakScratchAvoiding(mem.base);
	if (oakIsAddLsl12Scaled(mem.offset, 16))
	{
		oakAsm->ADD(scratch, mem.base, static_cast<u32>(mem.offset >> 12), oak::util::LSL, 12);
		return oakAsm->STR(src, scratch, oak::POffset<16, 4>(mem.offset & 0xfff));
	}
	oakAsm->MOV(scratch, static_cast<u64>(mem.offset));
	oakAsm->ADD(scratch, mem.base, scratch);
	oakAsm->STR(src, scratch);
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
void oakEmitSmokeReturn42()
{
	pxAssert(oakAsm);
	using namespace oak::util;
	oakAsm->MOV(W0, 42);
	oakAsm->RET();
}
#endif

void oakEmitSmokeFpAddReturn()
{
	pxAssert(oakAsm);
	using namespace oak::util;
	oakAsm->FADD(S0, S1, S2);
	oakAsm->RET();
}
