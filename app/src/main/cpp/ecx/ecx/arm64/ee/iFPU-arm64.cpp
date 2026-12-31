// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "R5900OpcodeTables.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "arm64/ee/iR5900-arm64.h"
#include "iFPU-arm64.h"

//alignas(16) const u32 g_minvals[4] = {0xff7fffff, 0xff7fffff, 0xff7fffff, 0xff7fffff};
//alignas(16) const u32 g_maxvals[4] = {0x7f7fffff, 0x7f7fffff, 0x7f7fffff, 0x7f7fffff};

//------------------------------------------------------------------
namespace R5900 {
namespace Dynarec {
namespace OpcodeImpl {
namespace COP1 {

namespace DOUBLE
{

	void recABS_S_xmm(int info);
	void recADD_S_xmm(int info);
	void recADDA_S_xmm(int info);
	void recC_EQ_xmm(int info);
	void recC_LE_xmm(int info);
	void recC_LT_xmm(int info);
	void recDIV_S_xmm(int info);
	void recMADD_S_xmm(int info);
	void recMADDA_S_xmm(int info);
	void recMAX_S_xmm(int info);
	void recMIN_S_xmm(int info);
	void recMOV_S_xmm(int info);
	void recMSUB_S_xmm(int info);
	void recMSUBA_S_xmm(int info);
	void recMUL_S_xmm(int info);
	void recMULA_S_xmm(int info);
	void recNEG_S_xmm(int info);
	void recSUB_S_xmm(int info);
	void recSUBA_S_xmm(int info);
	void recSQRT_S_xmm(int info);
	void recRSQRT_S_xmm(int info);

}; // namespace DOUBLE

//------------------------------------------------------------------
// Helper Macros
//------------------------------------------------------------------
#define _Ft_ _Rt_
#define _Fs_ _Rd_
#define _Fd_ _Sa_

// FCR31 Flags
#define FPUflagC  0x00800000
#define FPUflagI  0x00020000
#define FPUflagD  0x00010000
#define FPUflagO  0x00008000
#define FPUflagU  0x00004000
#define FPUflagSI 0x00000040
#define FPUflagSD 0x00000020
#define FPUflagSO 0x00000010
#define FPUflagSU 0x00000008

// Add/Sub opcodes produce the same results as the ps2
#define FPU_CORRECT_ADD_SUB (CHECK_FPU_OVERFLOW && CHECK_FPU_CORRECT_ADD_SUB)

//alignas(16) static const u32 s_neg[4] = {0x80000000, 0xffffffff, 0xffffffff, 0xffffffff};
//alignas(16) static const u32 s_pos[4] = {0x7fffffff, 0xffffffff, 0xffffffff, 0xffffffff};

//------------------------------------------------------------------

//------------------------------------------------------------------
// *FPU Opcodes!*
//------------------------------------------------------------------

// Those opcode are marked as special ! But I don't understand why we can't run them in the interpreter

//------------------------------------------------------------------
// CFC1 / CTC1
//------------------------------------------------------------------
static void recMoveGPRtoOakWForCOP1(oak::WReg to, int fromgpr)
{
	if (fromgpr == 0)
	{
		oakAsm->MOV(to, 0);
		return;
	}

	if (GPR_IS_CONST1(fromgpr))
	{
		oakAsm->MOV(to, g_cpuConstRegs[fromgpr].UL[0]);
		return;
	}

	const int gprreg = _checkX86reg(X86TYPE_GPR, fromgpr, MODE_READ | MODE_LOW32);
	if (gprreg >= 0)
	{
		oakAsm->MOV(to, oakWRegister(gprreg));
		return;
	}

	const int xmmreg = _checkXMMreg(XMMTYPE_GPRREG, fromgpr, MODE_READ);
	if (xmmreg >= 0)
	{
		oakAsm->FMOV(to, oakSRegister(xmmreg));
		return;
	}

	oakLoad32(to, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[fromgpr].UL[0]))});
}

static void recCFC1_emit_oaknut()
{
	if (!_Rt_)
		return;
	EE::Profiler.EmitOp(eeOpcode::CFC1);

	const int regt = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE);
	recBeginOaknutEmit();

	const oak::WReg regt_w = oakWRegister(regt);
	if (_Fs_ >= 16)
	{
		// x86 recCFC1: mask off the always-zero bits, set the always-one bits.
		oakLoad32(regt_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
		oakAsm->MOV(OAK_WSCRATCH, 0x0083c078u);
		oakAsm->AND(regt_w, regt_w, OAK_WSCRATCH);
		oakAsm->MOV(OAK_WSCRATCH, 0x01000001u);
		oakAsm->ORR(regt_w, regt_w, OAK_WSCRATCH);
	}
	else
	{
		oakLoad32(regt_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[0]))});
	}
	oakAsm->SXTW(oakXRegister(regt), regt_w);

	recEndOaknutEmit();
}

void recCFC1(void)
{
	recCFC1_emit_oaknut();
}

void recFpuForgetCompare();

static void recCTC1_emit_oaknut()
{
	if (_Fs_ != 31)
		return;
	EE::Profiler.EmitOp(eeOpcode::CTC1);
	recFpuForgetCompare();

	recBeginOaknutEmit();
	recMoveGPRtoOakWForCOP1(OAK_WSCRATCH2, _Rt_);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	recEndOaknutEmit();
}

void recCTC1()
{
	recCTC1_emit_oaknut();
}
//------------------------------------------------------------------


//------------------------------------------------------------------
// MFC1
//------------------------------------------------------------------
static void recMFC1_emit_oaknut()
{
	if (!_Rt_)
		return;

	EE::Profiler.EmitOp(eeOpcode::MFC1);

	const int xmmregt = _allocIfUsedGPRtoXmmReg(_Rt_, MODE_READ | MODE_WRITE);
	const int regs = _allocIfUsedFPUtoXmmReg(_Fs_, MODE_READ);
	if (regs >= 0 && xmmregt >= 0)
	{
		pxAssert(!GPR_IS_CONST1(_Rt_));

		recBeginOaknutEmit();
		oakAsm->SSHR(OAK_QSCRATCH.S4(), oakQRegister(regs).S4(), 31);
		oakAsm->MOV(oakQRegister(xmmregt).Selem()[0], oakQRegister(regs).Selem()[0]);
		oakAsm->MOV(oakQRegister(xmmregt).Selem()[1], OAK_QSCRATCH.Selem()[0]);
		recEndOaknutEmit();
		return;
	}

	const int regt = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE);
	pxAssert(!GPR_IS_CONST1(_Rt_));

	recBeginOaknutEmit();
	if (regs >= 0)
	{
		oakAsm->FMOV(oakWRegister(regt), oakSRegister(regs));
	}
	else
	{
		oakLoad32(oakWRegister(regt), {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
	}
	oakAsm->SXTW(oakXRegister(regt), oakWRegister(regt));
	recEndOaknutEmit();
}

void recMFC1()
{
	recMFC1_emit_oaknut();
}

//------------------------------------------------------------------


//------------------------------------------------------------------
// MTC1
//------------------------------------------------------------------
static void recMTC1_emit_oaknut()
{
	EE::Profiler.EmitOp(eeOpcode::MTC1);
	if (GPR_IS_CONST1(_Rt_))
	{
		const int xmmreg = _allocIfUsedFPUtoXmmReg(_Fs_, MODE_WRITE);
		if (xmmreg >= 0)
		{
			const int x86reg = (g_cpuConstRegs[_Rt_].UL[0] == 0) ? -1 : _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ);
			recBeginOaknutEmit();
			if (g_cpuConstRegs[_Rt_].UL[0] == 0)
			{
				oakAsm->EOR(oakQRegister(xmmreg).B16(), oakQRegister(xmmreg).B16(), oakQRegister(xmmreg).B16());
			}
			else
			{
				oakAsm->FMOV(oakSRegister(xmmreg), oakWRegister(x86reg));
			}
			recEndOaknutEmit();
		}
		else
		{
			pxAssert(!_hasXMMreg(XMMTYPE_FPREG, _Fs_));
			recBeginOaknutEmit();
			oakAsm->MOV(OAK_WSCRATCH2, g_cpuConstRegs[_Rt_].UL[0]);
			oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
			recEndOaknutEmit();
		}
	}
	else
	{
		const int xmmgpr = _checkXMMreg(XMMTYPE_GPRREG, _Rt_, MODE_READ);
		if (xmmgpr >= 0)
		{
			if (g_pCurInstInfo->regs[_Rt_] & EEINST_LASTUSE)
			{
				_deleteFPtoXMMreg(_Fs_, DELETE_REG_FREE_NO_WRITEBACK);
				_reallocateXMMreg(xmmgpr, XMMTYPE_FPREG, _Fs_, MODE_WRITE);
			}
			else
			{
				const int xmmreg2 = _allocIfUsedFPUtoXmmReg(_Fs_, MODE_WRITE);
				recBeginOaknutEmit();
				if (xmmreg2 >= 0)
				{
					oakAsm->MOV(oakQRegister(xmmreg2).Selem()[0], oakQRegister(xmmgpr).Selem()[0]);
				}
				else
				{
					oakAsm->FMOV(OAK_WSCRATCH2, oakSRegister(xmmgpr));
					oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
				}
				recEndOaknutEmit();
			}
		}
		else
		{
			const int regt = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | MODE_LOW32);
			const int xmmreg2 = _allocIfUsedFPUtoXmmReg(_Fs_, MODE_WRITE);

			recBeginOaknutEmit();
			if (xmmreg2 >= 0)
			{
				oakAsm->FMOV(oakSRegister(xmmreg2), oakWRegister(regt));
			}
			else
			{
				oakStore32(oakWRegister(regt), {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
			}
			recEndOaknutEmit();
		}
	}
}

void recMTC1()
{
	recMTC1_emit_oaknut();
}
//------------------------------------------------------------------


static void recFpuLoadScalarOperand_emit_oaknut(int dst, int fpu_reg, int cached_reg, bool cached)
{
	if (cached)
	{
		if (dst != cached_reg)
			oakAsm->FMOV(oakSRegister(dst), oakSRegister(cached_reg));
	}
	else
	{
		oakLoadScalar32(oakSRegister(dst), {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[fpu_reg].UL))});
	}
}

static oak::SReg recFpuGetScalarReg_emit_oaknut(int scratch_idx, int fpu_reg, int cached_reg, bool cached)
{
	if (cached)
		return oakSRegister(cached_reg);
	const oak::SReg dst = oakSRegister(scratch_idx);
	oakLoadScalar32(dst, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[fpu_reg].UL))});
	return dst;
}

static oak::SReg recFpuGetAccReg_emit_oaknut(int scratch_idx, int cached_reg, bool cached)
{
	if (cached)
		return oakSRegister(cached_reg);
	const oak::SReg dst = oakSRegister(scratch_idx);
	oakLoadScalar32(dst, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.ACC.UL))});
	return dst;
}

// Which numbers cannot be Inf or NaN (exponent 255) is known from what made them: every result is clamped, so a chain of
// operations needs no more clamps than its first loads bring in. With the EE's rounding towards zero a sum or a product of
// two finite numbers is finite too: past the largest one it stays the largest one.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static int s_oracleFpuRule = 0; // 1 nothing is known, as before; the others are wrong on purpose, see the header of ee-fpu-rand
static u64 s_oracleFpuCounts[4] = {}; // clamps left out, clamps written, branches on the compare's own flags, on the FCR31
extern "C" void EmuCoreXOracleSetFpuRule(int rule) { s_oracleFpuRule = rule; }
extern "C" void EmuCoreXOracleGetFpuCounts(u64* out) { std::copy(std::begin(s_oracleFpuCounts), std::end(s_oracleFpuCounts), out); }
#define FPU_ORACLE_RULE(n) (s_oracleFpuRule == (n))
#define FPU_ORACLE_COUNT(n) (s_oracleFpuCounts[n]++)
#else
#define FPU_ORACLE_RULE(n) false
#define FPU_ORACLE_COUNT(n) ((void)0)
#endif

static bool recFpuFinite(u32 sources)
{
	const bool finite = ((g_eeFpuFiniteSources & sources) == sources && !FPU_ORACLE_RULE(1)) || FPU_ORACLE_RULE(2);
	FPU_ORACLE_COUNT(finite ? 0 : 1);
	return finite;
}

static bool recFpuFiniteStaysFinite()
{
	return EmuConfig.Cpu.FPUFPCR.GetRoundMode() == FPRoundMode::ChopZero || FPU_ORACLE_RULE(3);
}

static void recFpuMarkFinite(int regd)
{
	if (regd < static_cast<int>(EE_XMM_COUNT))
		xmmregs[regd].finite = 1;
}

static void recFpuClampFloatResult_emit_oaknut(int regd, bool finite = false)
{
	if (finite || CHECK_FPU_OVERFLOW)
		recFpuMarkFinite(regd);
	if (finite)
		return;

	// Single-step FMINNM/FMAXNM against pinned s8/s9 (+FLT_MAX / -FLT_MAX): safe after IEEE arithmetic
	// ops because they always quiet SNaNs, so FMINNM maps any NaN to +max directly.
	if (CHECK_FPU_OVERFLOW)
	{
		oakAsm->FMINNM(oakSRegister(regd), oakSRegister(regd), oak::SReg(8));
		oakAsm->FMAXNM(oakSRegister(regd), oakSRegister(regd), oak::SReg(9));
	}
}

//------------------------------------------------------------------
// ABS XMM
//------------------------------------------------------------------
static void recABS_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::ABS_F);

	recBeginOaknutEmit();
	const oak::SReg s_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
	const bool finite = recFpuFinite(EE_FPU_FINITE_S);
	oakAsm->FABS(oakSRegister(EEREC_D), s_op);
	if (CHECK_FPU_OVERFLOW && !finite)
		oakAsm->SMIN(oakQRegister(EEREC_D).S4(), oakQRegister(EEREC_D).S4(), oakQRegister(8).S4());
	if (CHECK_FPU_OVERFLOW || finite)
		recFpuMarkFinite(EEREC_D);
	recEndOaknutEmit();
}

void recABS_S_xmm(int info)
{
	recABS_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(ABS_S, XMMINFO_WRITED | XMMINFO_READS);
//------------------------------------------------------------------

// x86 fpuFloat (ClampValues): MINSS(max) then MAXSS(-max), so any NaN -> +max and
// +-Inf -> +-max. FMAX keeps a NaN and makes a signaling one quiet, FMINNM takes the
// number instead of a quiet NaN: the order matters. Same as mVUClamp1 of the VUs. Gated on CHECK_FPU_OVERFLOW like the x86 helper.
static void recFpuClampFloat3Operand_emit_oaknut(int reg)
{
	if (!CHECK_FPU_OVERFLOW)
		return;

	oakAsm->FMAX(oakSRegister(reg), oakSRegister(reg), oak::SReg(9));
	oakAsm->FMINNM(oakSRegister(reg), oakSRegister(reg), oak::SReg(8));
}

// x86 fpuFloat3 body (PMINSD maxvals, PMINUD minvals): ungated, sign-preserving,
// +-Inf/NaN -> +-max by sign bit.
static void recFpuClampSign_emit_oaknut(int reg, int from = -1)
{
	oakAsm->SMIN(oakQRegister(reg).S4(), oakQRegister(from < 0 ? reg : from).S4(), oakQRegister(8).S4());
	oakAsm->UMIN(oakQRegister(reg).S4(), oakQRegister(reg).S4(), oakQRegister(9).S4());
}

// A source with that clamp, or as it is when it cannot be Inf or NaN. `scratch` holds the clamped one.
static oak::SReg recFpuGetClampedReg_emit_oaknut(int scratch, int fpu_reg, int cached_reg, bool cached, bool finite)
{
	if (!cached)
		oakLoadScalar32(oakSRegister(scratch), {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[fpu_reg].UL))});
	else if (finite)
		return oakSRegister(cached_reg);
	recFpuClampSign_emit_oaknut(scratch, cached ? cached_reg : scratch);
	return oakSRegister(scratch);
}

// Sign-preserving operand clamp, the x86 fpuFloat2 equivalent. It is gated on
// Extra (GameDB clampMode >= 2) exactly like the x86 fast path: exponent-255
// operands must reach the op raw in modes 0 and 1 so an infinity/NaN input can
// produce the IEEE result x86 produces (Inf*0 -> NaN -> result clamp), instead
// of being folded to +/-max before the op.
static void recFpuDoubleClampOperand_emit_oaknut(int reg)
{
	if (!CHECK_FPU_EXTRA_OVERFLOW)
		return;

	oakAsm->SMIN(oakQRegister(reg).S4(), oakQRegister(reg).S4(), oakQRegister(8).S4());
	oakAsm->UMIN(oakQRegister(reg).S4(), oakQRegister(reg).S4(), oakQRegister(9).S4());
}

// The sum or the difference of any two registers. The EE adder has no guard bits: with d = expA - expB (raw 8-bit fields),
// the smaller operand loses its low (|d| - 1) bits (|d| >= 25: everything but its sign), |d| <= 1 masks nothing. The masks
// come from fpuGuardMasks by d, without a branch: the exponents of two numbers in a game are hard to predict. Both operands
// go through one register, so that one move, one load and one AND do for the two. Uses S30, S31, X0, X1 and X17 only: X3,
// X5-X15 and X20-X23 may hold guest registers.
static void recFpuGuardedAddSub_emit_oaknut(int regd, oak::SReg sreg, oak::SReg treg, bool is_sub)
{
	if (!CHECK_FPU_GUARDED || sreg.index() == treg.index()) // the same number twice: the same exponent
	{
		if (is_sub)
			oakAsm->FSUB(oakSRegister(regd), sreg, treg);
		else
			oakAsm->FADD(oakSRegister(regd), sreg, treg);
		return;
	}

	const int pair = OAK_SSCRATCH.index(), masks = OAK_SSCRATCH2.index();
	oakAsm->ZIP1(oakDRegister(pair).S2(), oakDRegister(sreg.index()).S2(), oakDRegister(treg.index()).S2());
	oakAsm->FMOV(oak::util::X0, oakDRegister(pair));
	oakAsm->UBFX(oak::util::X1, oak::util::X0, 55, 8);
	oakAsm->UBFX(oak::util::W0, oak::util::W0, 23, 8);
	oakAsm->SUB(oak::util::W0, oak::util::W0, oak::util::W1);
	oakAsm->ADD(OAK_XSCRATCH2, oak::util::X27,
		static_cast<u32>(offsetof(cpuRegistersPack, fpuGuardMasks.mask) + FpuGuardMasks::kZero * sizeof(u32[2])));
	oakAsm->LDR(oakDRegister(masks), OAK_XSCRATCH2, oak::util::W0, oak::IndexExt::SXTW, 3);
	oakAsm->AND(oakDRegister(pair).B8(), oakDRegister(pair).B8(), oakDRegister(masks).B8());
	if (is_sub)
	{
		oakAsm->DUP(oakDRegister(masks).S2(), oakQRegister(pair).Selem()[1]);
		oakAsm->FSUB(oakSRegister(regd), oakSRegister(pair), oakSRegister(masks));
	}
	else
		oakAsm->FADDP(oakSRegister(regd), oakDRegister(pair).S2());
}

static void recFpuAddSub_emit_oaknut(int info, int regd, bool is_sub)
{
	recBeginOaknutEmit();
	oak::SReg s_op = OAK_SSCRATCH, t_op = OAK_SSCRATCH2;
	const bool s_finite = recFpuFinite(EE_FPU_FINITE_S), t_finite = recFpuFinite(EE_FPU_FINITE_T);
	if (!CHECK_FPU_EXTRA_OVERFLOW)
	{
		s_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
		t_op = _Ft_ == _Fs_ ? s_op : recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T);
	}
	else
	{
		s_op = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S, s_finite);
		t_op = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T, t_finite);
	}
	recFpuGuardedAddSub_emit_oaknut(regd, s_op, t_op, is_sub);
	recFpuClampFloatResult_emit_oaknut(regd, ((s_finite && t_finite) || CHECK_FPU_EXTRA_OVERFLOW) && recFpuFiniteStaysFinite());
	recEndOaknutEmit();
}

static void recADD_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::ADD_F);
	recFpuAddSub_emit_oaknut(info, EEREC_D, false);
}

//------------------------------------------------------------------
// ADD XMM
//------------------------------------------------------------------
void recADD_S_xmm(int info)
{
	recADD_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(ADD_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);

static void recADDA_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::ADDA_F);
	recFpuAddSub_emit_oaknut(info, EEREC_ACC, false);
}

void recADDA_S_xmm(int info)
{
	recADDA_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(ADDA_S, XMMINFO_WRITEACC | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------

//------------------------------------------------------------------
// BC1x XMM
//------------------------------------------------------------------

// A branch right after its compare uses the flags the compare left in the host, when nothing between the two can change them:
// only state stores, moves and arithmetic. A load or store of guest memory is not among them: it may be sent to C++.
static const u8* s_fpuCompareEnd = nullptr;
static oak::Cond s_fpuCompareCond = oak::Cond::AL;

void recFpuForgetCompare()
{
	s_fpuCompareEnd = nullptr;
}

static bool recKeepsHostFlags(u32 op)
{
	return op == 0xd503201fu || // NOP
		   ((op & 0x0a000000u) == 0x08000000u && ((op >> 5) & 31) == 27) || // a load or store based on the EE state
		   ((op & 0x1f800000u) == 0x12000000u && ((op >> 29) & 3) != 3) || // AND, ORR, EOR with an immediate
		   (op & 0x1f800000u) == 0x12800000u || // MOVZ, MOVN, MOVK
		   (op & 0x7f800000u) == 0x13000000u || (op & 0x7f800000u) == 0x33000000u || (op & 0x7f800000u) == 0x53000000u || // bitfields
		   ((op & 0x1f000000u) == 0x0a000000u && ((op >> 29) & 3) != 3) || // AND, ORR, EOR with a register
		   (op & 0x3f000000u) == 0x0b000000u || (op & 0x3f800000u) == 0x11000000u || // ADD, SUB
		   (op & 0x9e000000u) == 0x0e000000u || // vectors
		   (op & 0xff200c00u) == 0x1e200800u || (op & 0xff207c00u) == 0x1e204000u || // FADD to FNMUL; FMOV, FABS, FNEG, FSQRT
		   (op & 0xff20fc00u) == 0x1e200000u; // between a W register and a number
}

static bool recCompareFlagsStillThere()
{
	const u8* const now = oakGetCurrentCodePointer();
	const u8* at = s_fpuCompareEnd;
	if (!at || now < at || now - at > 64 * 4 || FPU_ORACLE_RULE(1))
		return false;
	for (; at < now; at += 4)
	{
		u32 op;
		std::memcpy(&op, at, sizeof(op));
		if (!recKeepsHostFlags(op) && !FPU_ORACLE_RULE(4))
			return false;
	}
	return true;
}

// Returns the host condition under which the C flag is set.
static oak::Cond recBC1BranchTest_emit_oaknut()
{
	// Do not remove this as a simple performance cleanup. On ARM64 this currently
	// acts as a required EE state barrier; removing it caused startup black screens.
	_eeFlushAllDirty();

	if (recCompareFlagsStillThere())
	{
		FPU_ORACLE_COUNT(2);
		return s_fpuCompareCond;
	}
	FPU_ORACLE_COUNT(3);

	// COP1 branch conditionals are based on the following equation:
	// (fpuRegs.fprc[31] & 0x00800000)
	// BC2F checks if the statement is false, BC2T checks if the statement is true.

	recBeginOaknutEmit();
	oakLoad32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->TST(OAK_WSCRATCH, FPUflagC);
	recEndOaknutEmit();
	return oak::Cond::NE;
}

static oak::Cond recNot(oak::Cond cond)
{
	return static_cast<oak::Cond>(static_cast<u32>(cond) ^ 1);
}

static bool recBC1IsBranch(u32 code, u32 rt)
{
	return ((code >> 26) == 0x11) && (((code >> 21) & 0x1f) == 8) && (((code >> 16) & 0x1f) == rt);
}

static u32 recBC1BranchTarget(u32 code, u32 branch_pc)
{
	return branch_pc + 4 + (static_cast<s32>(static_cast<s16>(code & 0xffff)) * 4);
}

static bool recBC1TDelayChainTarget(u32* branch_to)
{
	constexpr int SCAN_LIMIT = 8;
	u32 scan_pc = pc;
	u32 candidate_branch_to = *branch_to;
	bool found = false;

	for (int depth = 0; depth < SCAN_LIMIT; depth++)
	{
		const u32 code = *reinterpret_cast<u32*>(recGuestCode(scan_pc));
		if (!recBC1IsBranch(code, 1))
			break;

		candidate_branch_to = recBC1BranchTarget(code, scan_pc);
		scan_pc += 4;
		found = true;
	}

	if (recBC1IsBranch(*reinterpret_cast<u32*>(recGuestCode(scan_pc)), 1))
		return false;

	if (found)
		*branch_to = candidate_branch_to;

	return found;
}

static bool recBC1TLDelayChainTarget(u32* branch_to)
{
	constexpr int SCAN_LIMIT = 8;
	u32 scan_pc = pc;
	u32 candidate_branch_to = *branch_to;
	bool found = false;

	for (int depth = 0; depth < SCAN_LIMIT; depth++)
	{
		const u32 code = *reinterpret_cast<u32*>(recGuestCode(scan_pc));
		if (!recBC1IsBranch(code, 3))
			break;

		candidate_branch_to = recBC1BranchTarget(code, scan_pc);
		scan_pc += 4;
		found = true;
	}

	if (recBC1IsBranch(*reinterpret_cast<u32*>(recGuestCode(scan_pc)), 3))
		return false;

	if (found)
		*branch_to = candidate_branch_to;

	return found;
}

// The block goes on behind the branch, see recIsSuperblockGuardBranch.
static bool recBC1Guard(bool on_true, bool likely)
{
	if (!recIsSuperblockGuardBranch(pc - 4))
		return false;
	const u32 branch_to = ((s32)_Imm_ * 4) + pc;
	const bool swap = !likely && TrySwapDelaySlot(0, 0, 0, true);
	const oak::Cond is_true = recBC1BranchTest_emit_oaknut();
	recBeginOaknutEmit();
	u8* const branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	recRecordSuperblockSideExit(SuperblockPatchKind::Cond, branch, on_true ? is_true : recNot(is_true), -1, branch_to, !swap);
	if (likely)
		recSkipLikelySlot();
	else if (swap)
		g_pCurInstInfo++; // pc is behind the slot already
	else
		recompileNextInstruction(true, false);
	return true;
}

void recBC1F()
{
	EE::Profiler.EmitOp(eeOpcode::BC1F);
	if (recBC1Guard(false, false))
		return;
	const u32 branchTo = ((s32)_Imm_ * 4) + pc;
	const bool swap = TrySwapDelaySlot(0, 0, 0, true);
	recDoBranchImmOaknut(branchTo, recBC1BranchTest_emit_oaknut(), false, swap);
}

void recBC1T()
{
	EE::Profiler.EmitOp(eeOpcode::BC1T);
	if (recBC1Guard(true, false))
		return;
	u32 branchTo = ((s32)_Imm_ * 4) + pc;
	const bool swap = recBC1TDelayChainTarget(&branchTo) || TrySwapDelaySlot(0, 0, 0, true);
	recDoBranchImmOaknut(branchTo, recNot(recBC1BranchTest_emit_oaknut()), false, swap);
}

void recBC1FL()
{
	EE::Profiler.EmitOp(eeOpcode::BC1FL);
	if (recBC1Guard(false, true))
		return;
	const u32 branchTo = ((s32)_Imm_ * 4) + pc;
	recDoBranchImmOaknut(branchTo, recBC1BranchTest_emit_oaknut(), true, false);
}

void recBC1TL()
{
	EE::Profiler.EmitOp(eeOpcode::BC1TL);
	if (recBC1Guard(true, true))
		return;
	u32 branchTo = ((s32)_Imm_ * 4) + pc;
	const bool swap = recBC1TLDelayChainTarget(&branchTo);
	recDoBranchImmOaknut(branchTo, recNot(recBC1BranchTest_emit_oaknut()), true, swap);
}
//------------------------------------------------------------------


//------------------------------------------------------------------
// C.x.S XMM
//------------------------------------------------------------------
static void recFpuCompareNormalizeKey_emit_oaknut(int reg)
{
	oak::Label not_exp255;

	oakAsm->FMOV(OAK_WSCRATCH, oakSRegister(reg));
	oakAsm->MOV(OAK_WSCRATCH2, 0x7f800000);
	oakAsm->AND(OAK_WSCRATCH2, OAK_WSCRATCH, OAK_WSCRATCH2);
	oakAsm->CMP(OAK_WSCRATCH2, 0);
	oakAsm->CSEL(OAK_WSCRATCH, oak::util::WZR, OAK_WSCRATCH, oak::util::EQ);
	oakAsm->MOV(oak::util::W4, 0x7f800000);
	oakAsm->CMP(OAK_WSCRATCH2, oak::util::W4);
	oakAsm->B(oak::util::NE, not_exp255);
	oakAsm->AND(OAK_WSCRATCH, OAK_WSCRATCH, 0x80000000);
	oakAsm->MOV(oak::util::W4, 0x7f7fffff);
	oakAsm->ORR(OAK_WSCRATCH, OAK_WSCRATCH, oak::util::W4);
	oakAsm->l(not_exp255);
	// -0.0 compares equal to +0.0 (UCOMISS on x86, float compare in the interpreter).
	oakAsm->MOV(oak::util::W4, 0x80000000);
	oakAsm->CMP(OAK_WSCRATCH, oak::util::W4);
	oakAsm->CSEL(OAK_WSCRATCH, oak::util::WZR, OAK_WSCRATCH, oak::util::EQ);
	oakAsm->TST(OAK_WSCRATCH, 0x80000000);
	oakAsm->MVN(OAK_WSCRATCH2, OAK_WSCRATCH);
	oakAsm->ORR(OAK_WSCRATCH, OAK_WSCRATCH, 0x80000000);
	oakAsm->CSEL(OAK_WSCRATCH, OAK_WSCRATCH2, OAK_WSCRATCH, oak::util::NE);
	oakAsm->FMOV(oakSRegister(reg), OAK_WSCRATCH);
}

static void recFpuCompareWriteFlag_emit_oaknut(oak::Cond condition)
{
	oakAsm->CSET(OAK_WSCRATCH, condition);
	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->BFI(OAK_WSCRATCH2, OAK_WSCRATCH, 23, 1);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	s_fpuCompareEnd = oakGetCurrentCodePointer();
	s_fpuCompareCond = condition;
}

static void recFpuCompare_emit_oaknut(int info, oak::Cond fcmp_cond, oak::Cond int_cond)
{
	recBeginOaknutEmit();
	if (EmuConfig.Cpu.FPUFPCR.GetFlushToZero())
	{
		// SMIN/UMIN clamps +-Inf/NaN to +-max so FCMP never sees unordered NaN (V == 0 always),
		// while host FPCR.FZ flushes denormals to 0 and compares -0.0 == +0.0.
		const oak::SReg s_op = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S, recFpuFinite(EE_FPU_FINITE_S));
		const oak::SReg t_op = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T, recFpuFinite(EE_FPU_FINITE_T));
		oakAsm->FCMP(s_op, t_op);
		recFpuCompareWriteFlag_emit_oaknut(fcmp_cond);
	}
	else
	{
		recFpuLoadScalarOperand_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
		recFpuLoadScalarOperand_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T);
		recFpuCompareNormalizeKey_emit_oaknut(OAK_SSCRATCH.index());
		recFpuCompareNormalizeKey_emit_oaknut(OAK_SSCRATCH2.index());
		oakAsm->FMOV(OAK_WSCRATCH, OAK_SSCRATCH);
		oakAsm->FMOV(OAK_WSCRATCH2, OAK_SSCRATCH2);
		oakAsm->CMP(OAK_WSCRATCH, OAK_WSCRATCH2);
		recFpuCompareWriteFlag_emit_oaknut(int_cond);
	}
	recEndOaknutEmit();
}

static void recC_EQ_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::CEQ_F);
	recFpuCompare_emit_oaknut(info, oak::util::EQ, oak::util::EQ);
}

void recC_EQ_xmm(int info)
{
	recC_EQ_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(C_EQ, XMMINFO_READS | XMMINFO_READT);
//REC_FPUFUNC(C_EQ);

static void recC_F_emit_oaknut()
{
	recFpuForgetCompare();
	EE::Profiler.EmitOp(eeOpcode::CF_F);

	recBeginOaknutEmit();
	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->MOV(OAK_WSCRATCH, ~static_cast<u32>(FPUflagC));
	oakAsm->AND(OAK_WSCRATCH2, OAK_WSCRATCH2, OAK_WSCRATCH);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	recEndOaknutEmit();
}

void recC_F()
{
	recC_F_emit_oaknut();
}
//REC_FPUFUNC(C_F);

static void recC_LE_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::CLE_F);
	recFpuCompare_emit_oaknut(info, oak::util::LS, oak::util::LS);
}

void recC_LE_xmm(int info)
{
	recC_LE_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(C_LE, XMMINFO_READS | XMMINFO_READT);
//REC_FPUFUNC(C_LE);

static void recC_LT_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::CLT_F);
	recFpuCompare_emit_oaknut(info, oak::Cond::MI, oak::util::CC);
}

void recC_LT_xmm(int info)
{
	recC_LT_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(C_LT, XMMINFO_READS | XMMINFO_READT);
//REC_FPUFUNC(C_LT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// CVT.x XMM
//------------------------------------------------------------------
static void recCVT_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::CVTS_F);

	if (info & PROCESS_EE_D)
	{
		recBeginOaknutEmit();
		if (info & PROCESS_EE_S)
		{
			oakAsm->SCVTF(oakSRegister(EEREC_D), oakSRegister(EEREC_S));
		}
		else
		{
			oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
			oakAsm->SCVTF(oakSRegister(EEREC_D), OAK_WSCRATCH2);
		}
		recFpuMarkFinite(EEREC_D);
		recEndOaknutEmit();
	}
	else
	{
		recBeginOaknutEmit();
		if (info & PROCESS_EE_S)
		{
			oakAsm->SCVTF(OAK_SSCRATCH, oakSRegister(EEREC_S));
		}
		else
		{
			oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
			oakAsm->SCVTF(OAK_SSCRATCH, OAK_WSCRATCH2);
		}
		oakStoreScalar32(OAK_SSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fd_].UL))});
		recEndOaknutEmit();
	}
}

void recCVT_S_xmm(int info)
{
	recCVT_S_emit_oaknut(info);
}

void recCVT_S()
{
	// Float version is fully accurate, no double version
	eeFPURecompileCode(recCVT_S_xmm, R5900::Interpreter::OpcodeImpl::COP1::CVT_S, XMMINFO_WRITED | XMMINFO_READS);
}

static void recCVT_W_emit_oaknut(int info)
{
	// FCVTZS saturates like the EE's CVT.W; only what is a NaN to the host has to become the largest number first.
	recBeginOaknutEmit();
	const oak::SReg s_op = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S, recFpuFinite(EE_FPU_FINITE_S));
	oakAsm->FCVTZS(oakSRegister(EEREC_D), s_op);
	recEndOaknutEmit();
}

void recCVT_W_xmm(int info)
{
	recCVT_W_emit_oaknut(info);
}

void recCVT_W()
{
	// Float version is fully accurate, no double version
	EE::Profiler.EmitOp(eeOpcode::CVTW);
	eeFPURecompileCode(recCVT_W_xmm, R5900::Interpreter::OpcodeImpl::COP1::CVT_W, XMMINFO_WRITED | XMMINFO_READS);
}
//------------------------------------------------------------------


//------------------------------------------------------------------
// DIV XMM
//------------------------------------------------------------------
static void recFpuSetFpcr_emit_oaknut(u64 fpcr)
{
	oakAsm->MOV(OAK_XSCRATCH, fpcr);
	oakAsm->MSR(oak::SystemReg::FPCR, OAK_XSCRATCH);
}

static void recFpuLoadConfiguredFpcr_emit_oaknut(s64 offset)
{
	oakLoad64(OAK_XSCRATCH, {oak::util::X27, offset});
	oakAsm->MSR(oak::SystemReg::FPCR, OAK_XSCRATCH);
}

// x86 recDIVhelper1 parity: a zero divisor gives the largest number with the sign of the quotient, and is the only thing that
// raises I or D. Denormals are zero on the EE.
static void recDivByZero_emit_oaknut(int regd, int sreg, int treg)
{
	oakAsm->FMOV(OAK_WSCRATCH2, oakSRegister(sreg));
	oakAsm->FMOV(OAK_WSCRATCH, oakSRegister(treg));
	oakAsm->EOR(OAK_WSCRATCH, OAK_WSCRATCH, OAK_WSCRATCH2);
	oakAsm->ORR(OAK_WSCRATCH, OAK_WSCRATCH, 0x7fffffffu);
	oakAsm->AND(OAK_WSCRATCH, OAK_WSCRATCH, 0xff7fffffu);
	oakAsm->FMOV(oakSRegister(regd), OAK_WSCRATCH);
	oakAsm->TST(OAK_WSCRATCH2, 0x7f800000u);
	oakAsm->MOV(OAK_WSCRATCH, FPUflagI | FPUflagSI); // 0 / 0
	oakAsm->MOV(oak::util::W4, FPUflagD | FPUflagSD);
	oakAsm->CSEL(OAK_WSCRATCH, OAK_WSCRATCH, oak::util::W4, oak::util::EQ);
	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->ORR(OAK_WSCRATCH2, OAK_WSCRATCH2, OAK_WSCRATCH);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
}

// DIV and SQRT round to nearest, everything else of the EE towards zero, and switching the rounding costs more than the
// division itself: 13 ns there and back on an Oryon core. So the quotient or the root is made as a double towards zero,
// half of a float's last bit is added to it as to an integer, and the way back to float cuts the rest off. The result is that
// of rounding to nearest: neither a quotient nor a root of floats can be a tie, a double's 53 bits lie on the same side of
// one as the exact number, and none is close enough below the smallest normal number to be rounded up to it. Past the largest
// float it becomes that one, which is what the clamp makes of an infinity.
static bool recFpuNearestByDouble(const FPControlRegister& nearest)
{
	FPControlRegister wanted = EmuConfig.Cpu.FPUFPCR;
	wanted.SetRoundMode(FPRoundMode::Nearest);
	return CHECK_FPU_OVERFLOW && EmuConfig.Cpu.FPUFPCR.GetRoundMode() == FPRoundMode::ChopZero &&
		   EmuConfig.Cpu.FPUFPCR.GetFlushToZero() && nearest.bitmask == wanted.bitmask && !FPU_ORACLE_RULE(1);
}

// The double in `wide` to the float `to`, rounded to nearest. `spare` is any other vector register. An infinity must not get
// the half: it would be a NaN. The shifts drop it there and are otherwise the same.
static void recFpuNarrowToNearest_emit_oaknut(int to, int wide, int spare, bool finite)
{
	const auto d = oakDRegister(wide);
	if (FPU_ORACLE_RULE(6))
	{
	}
	else if (finite || FPU_ORACLE_RULE(7))
	{
		oakAsm->MOVI(oakDRegister(spare).S2(), 0x10, oak::util::LSL, 24);
		oakAsm->UADDW(oakQRegister(wide).D2(), oakQRegister(wide).D2(), oakDRegister(spare).S2());
	}
	else
	{
		oakAsm->URSHR(d, d, 29);
		oakAsm->SHL(d, d, 29);
	}
	oakAsm->FCVT(oakSRegister(to), d);
}

static void recDIV_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::DIV_F);
	recFpuForgetCompare();

	const bool cold = recHasColdRoom() && !FPU_ORACLE_RULE(1);
	const bool s_finite = recFpuFinite(EE_FPU_FINITE_S), t_finite = recFpuFinite(EE_FPU_FINITE_T);
	oak::Label done;

	recBeginOaknutEmit();
	oak::SReg s_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
	oak::SReg t_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T);
	const u8 raw_s = static_cast<u8>(s_op.index()), raw_t = static_cast<u8>(t_op.index());

	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->AND(OAK_WSCRATCH2, OAK_WSCRATCH2, ~static_cast<u32>(FPUflagD | FPUflagI));
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	if (EmuConfig.Cpu.FPUFPCR.GetFlushToZero())
	{
		oakAsm->FCMP(t_op, 0.0); // a denormal is zero here as well; a NaN is not
	}
	else
	{
		oakAsm->FMOV(OAK_WSCRATCH, t_op);
		oakAsm->TST(OAK_WSCRATCH, 0x7f800000u);
	}
	u8* const to_zero = oakGetCurrentCodePointer();
	if (cold)
	{
		oakAsm->NOP();
	}
	else
	{
		oak::Label nonzero_divisor;
		oakAsm->B(oak::util::NE, nonzero_divisor);
		recDivByZero_emit_oaknut(EEREC_D, raw_s, raw_t);
		oakAsm->B(done);
		oakAsm->l(nonzero_divisor);
	}

	if (CHECK_FPU_EXTRA_OVERFLOW && !s_finite)
	{
		recFpuClampSign_emit_oaknut(OAK_SSCRATCH.index(), raw_s);
		s_op = OAK_SSCRATCH;
	}
	if (CHECK_FPU_EXTRA_OVERFLOW && !t_finite)
	{
		recFpuClampSign_emit_oaknut(OAK_SSCRATCH2.index(), raw_t);
		t_op = OAK_SSCRATCH2;
	}
	if (recFpuNearestByDouble(EmuConfig.Cpu.FPUDivFPCR))
	{
		const bool finite = (s_finite && t_finite) || CHECK_FPU_EXTRA_OVERFLOW;
		const oak::DReg s_wide = oakDRegister(OAK_SSCRATCH.index()), t_wide = oakDRegister(OAK_SSCRATCH2.index());
		oakAsm->FCVT(s_wide, s_op);
		oakAsm->FCVT(t_wide, t_op);
		oakAsm->FDIV(s_wide, s_wide, t_wide);
		recFpuNarrowToNearest_emit_oaknut(EEREC_D, s_wide.index(), t_wide.index(), finite);
		recFpuClampFloatResult_emit_oaknut(EEREC_D, finite);
	}
	else
	{
		if (EmuConfig.Cpu.FPUFPCR.bitmask != EmuConfig.Cpu.FPUDivFPCR.bitmask)
			recFpuLoadConfiguredFpcr_emit_oaknut(
				static_cast<s64>(offsetof(cpuRegistersPack, Cpu.FPUDivFPCR.bitmask)));
		oakAsm->FDIV(oakSRegister(EEREC_D), s_op, t_op);
		if (EmuConfig.Cpu.FPUFPCR.bitmask != EmuConfig.Cpu.FPUDivFPCR.bitmask)
			recFpuLoadConfiguredFpcr_emit_oaknut(
				static_cast<s64>(offsetof(cpuRegistersPack, Cpu.FPUFPCR.bitmask)));
		recFpuClampFloatResult_emit_oaknut(EEREC_D);
	}

	oakAsm->l(done);
	if (cold)
	{
		recAddColdCode({[](const EeColdCode& code) {
							recDivByZero_emit_oaknut(code.args[0], code.args[1], code.args[2]);
							oakEmitJmp(code.back);
						},
			to_zero, oakGetCurrentCodePointer(), FPU_ORACLE_RULE(5) ? oak::Cond::MI : oak::Cond::EQ,
			{static_cast<u8>(EEREC_D), raw_s, raw_t, 0}});
	}
	recEndOaknutEmit();
}

void recDIV_S_xmm(int info)
{
	recDIV_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(DIV_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------



//------------------------------------------------------------------
// MADD XMM
//------------------------------------------------------------------
static void recFpuLoadAccOperand_emit_oaknut(int dst, int cached_reg, bool cached)
{
	if (cached)
	{
		if (dst != cached_reg)
			oakAsm->FMOV(oakSRegister(dst), oakSRegister(cached_reg));
	}
	else
	{
		oakLoadScalar32(oakSRegister(dst), {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.ACC.UL))});
	}
}

static void recFpuMaddProduct_emit_oaknut(int productreg, int sreg, int treg, bool clamp_product)
{
	// x86 recMADDtemp parity: sources are pre-clamped only under Extra, the
	// product is clamped with fpuFloat under the same gate, and exponent-255
	// operands otherwise reach the raw multiply.
	recFpuDoubleClampOperand_emit_oaknut(sreg);
	recFpuDoubleClampOperand_emit_oaknut(treg);
	oakAsm->FMUL(oakSRegister(productreg), oakSRegister(sreg), oakSRegister(treg));
	if (clamp_product && CHECK_FPU_EXTRA_OVERFLOW && !recFpuFiniteStaysFinite())
		recFpuClampFloatResult_emit_oaknut(productreg);
}

static void recFpuMaddSub_emit_oaknut(int info, int regd, bool is_sub)
{
	recBeginOaknutEmit();
	oak::SReg product = OAK_SSCRATCH, acc_op = OAK_SSCRATCH2;
	const bool finite = (recFpuFinite(EE_FPU_FINITE_S | EE_FPU_FINITE_T | EE_FPU_FINITE_ACC) || CHECK_FPU_EXTRA_OVERFLOW) && recFpuFiniteStaysFinite();
	if (!CHECK_FPU_EXTRA_OVERFLOW)
	{
		const oak::SReg s_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
		const oak::SReg t_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T);
		oakAsm->FMUL(product, s_op, t_op);
		acc_op = recFpuGetAccReg_emit_oaknut(OAK_SSCRATCH2.index(), EEREC_ACC, info & PROCESS_EE_ACC);
	}
	else
	{
		recFpuLoadScalarOperand_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
		recFpuLoadScalarOperand_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T);
		recFpuMaddProduct_emit_oaknut(OAK_SSCRATCH.index(), OAK_SSCRATCH.index(), OAK_SSCRATCH2.index(), true);
		recFpuLoadAccOperand_emit_oaknut(OAK_SSCRATCH2.index(), EEREC_ACC, info & PROCESS_EE_ACC);
		if (!recFpuFinite(EE_FPU_FINITE_ACC))
			recFpuClampFloat3Operand_emit_oaknut(OAK_SSCRATCH2.index());
	}
	recFpuGuardedAddSub_emit_oaknut(regd, acc_op, product, is_sub);
	recFpuClampFloatResult_emit_oaknut(regd, finite);
	recEndOaknutEmit();
}

static void recMADD_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MADD_F);
	recFpuMaddSub_emit_oaknut(info, EEREC_D, false);
}

void recMADD_S_xmm(int info)
{
	recMADD_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MADD_S, XMMINFO_WRITED | XMMINFO_READACC | XMMINFO_READS | XMMINFO_READT);

static void recMADDA_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MADDA_F);
	recFpuMaddSub_emit_oaknut(info, EEREC_ACC, false);
}

void recMADDA_S_xmm(int info)
{
	recMADDA_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MADDA_S, XMMINFO_WRITEACC | XMMINFO_READACC | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// MAX / MIN XMM
//------------------------------------------------------------------
static void recFpuLoadScalarBitsOperand_emit_oaknut(oak::WReg dst, int fpu_reg, int cached_reg, bool cached)
{
	if (cached)
	{
		oakAsm->FMOV(dst, oakSRegister(cached_reg));
	}
	else
	{
		oakLoad32(dst, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[fpu_reg].UL))});
	}
}

// x86 recCommutativeOp(op 2/3): under CHECK_FPU_OVERFLOW both operands go through
// fpuFloat2 (= fpuFloat3 sign-preserving clamp), then MAXSS/MINSS; FCR31 untouched.
// ARM FMAX/FMIN match MAXSS/MINSS for ordered operands (denormals flushed by FPCR.FZ,
// +-0 ties accepted in either order by the oracle); a NaN operand (only reachable
// with clamping off) must return the second operand like SSE, so mode 0 adds a
// FCMP/FCSEL fix-up.
static void recMaxMin_emit_oaknut(int info, bool is_max)
{
	const bool clamp = CHECK_FPU_OVERFLOW;
	recBeginOaknutEmit();
	int sreg = EEREC_S, treg = EEREC_T;
	if (clamp)
	{
		sreg = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S, recFpuFinite(EE_FPU_FINITE_S)).index();
		treg = recFpuGetClampedReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T, recFpuFinite(EE_FPU_FINITE_T)).index();
		recFpuMarkFinite(EEREC_D);
	}
	else
	{
		sreg = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S).index();
		treg = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T).index();
	}
	if (clamp)
	{
		if (is_max)
			oakAsm->FMAX(oakSRegister(EEREC_D), oakSRegister(sreg), oakSRegister(treg));
		else
			oakAsm->FMIN(oakSRegister(EEREC_D), oakSRegister(sreg), oakSRegister(treg));
	}
	else
	{
		oakAsm->FCMP(oakSRegister(sreg), oakSRegister(treg));
		if (is_max)
			oakAsm->FMAX(OAK_SSCRATCH3, oakSRegister(sreg), oakSRegister(treg));
		else
			oakAsm->FMIN(OAK_SSCRATCH3, oakSRegister(sreg), oakSRegister(treg));
		oakAsm->FCSEL(oakSRegister(EEREC_D), OAK_SSCRATCH3, oakSRegister(treg), oak::Cond::VC); // unordered -> second operand
	}
	recEndOaknutEmit();
}

static void recMAX_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MAX_F);
	recMaxMin_emit_oaknut(info, true);
}

void recMAX_S_xmm(int info)
{
	recMAX_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MAX_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);

static void recMIN_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MIN_F);
	recMaxMin_emit_oaknut(info, false);
}

void recMIN_S_xmm(int info)
{
	recMIN_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MIN_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// MOV XMM
//------------------------------------------------------------------
static void recMOV_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MOV_F);

	recBeginOaknutEmit();
	if (info & PROCESS_EE_S)
	{
		if (EEREC_D != EEREC_S)
			oakAsm->FMOV(oakSRegister(EEREC_D), oakSRegister(EEREC_S));
		if (recFpuFinite(EE_FPU_FINITE_S))
			recFpuMarkFinite(EEREC_D);
	}
	else
	{
		oakLoadScalar32(oakSRegister(EEREC_D), {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fpr[_Fs_].UL))});
	}
	recEndOaknutEmit();
}

void recMOV_S_xmm(int info)
{
	recMOV_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MOV_S, XMMINFO_WRITED | XMMINFO_READS);
//------------------------------------------------------------------


//------------------------------------------------------------------
// MSUB XMM
//------------------------------------------------------------------
static void recMSUB_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MSUB_F);
	recFpuMaddSub_emit_oaknut(info, EEREC_D, true);
}

void recMSUB_S_xmm(int info)
{
	recMSUB_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MSUB_S, XMMINFO_WRITED | XMMINFO_READACC | XMMINFO_READS | XMMINFO_READT);

static void recMSUBA_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MSUBA_F);
	recFpuMaddSub_emit_oaknut(info, EEREC_ACC, true);
}

void recMSUBA_S_xmm(int info)
{
	recMSUBA_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MSUBA_S, XMMINFO_WRITEACC | XMMINFO_READACC | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// MUL XMM
//------------------------------------------------------------------
static void recFpuMulExact_emit_oaknut(int info, int regd)
{
	const bool finite = (recFpuFinite(EE_FPU_FINITE_S | EE_FPU_FINITE_T) || CHECK_FPU_EXTRA_OVERFLOW) && recFpuFiniteStaysFinite();
	recBeginOaknutEmit();
	if (!CHECK_FPUMULHACK && !CHECK_FPU_EXTRA_OVERFLOW)
	{
		const oak::SReg s_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
		const oak::SReg t_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH2.index(), _Ft_, EEREC_T, info & PROCESS_EE_T);
		oakAsm->FMUL(oakSRegister(regd), s_op, t_op);
		recFpuClampFloatResult_emit_oaknut(regd, finite);
		recEndOaknutEmit();
		return;
	}

	const int sreg = OAK_SSCRATCH.index();
	const int treg = OAK_SSCRATCH2.index();
	recFpuLoadScalarOperand_emit_oaknut(sreg, _Fs_, EEREC_S, info & PROCESS_EE_S);
	recFpuLoadScalarOperand_emit_oaknut(treg, _Ft_, EEREC_T, info & PROCESS_EE_T);
	if (CHECK_FPUMULHACK)
	{
		oak::Label no_hack;
		oak::Label done;

		oakAsm->FMOV(OAK_WSCRATCH, oakSRegister(sreg));
		oakAsm->MOV(OAK_WSCRATCH2, 0x3e800000u);
		oakAsm->CMP(OAK_WSCRATCH, OAK_WSCRATCH2);
		oakAsm->B(oak::util::NE, no_hack);
		oakAsm->FMOV(OAK_WSCRATCH, oakSRegister(treg));
		oakAsm->MOV(OAK_WSCRATCH2, 0x40490fdbu);
		oakAsm->CMP(OAK_WSCRATCH, OAK_WSCRATCH2);
		oakAsm->B(oak::util::NE, no_hack);
		oakAsm->MOV(OAK_WSCRATCH, 0x3f490fda);
		oakAsm->FMOV(oakSRegister(regd), OAK_WSCRATCH);
		oakAsm->B(done);

		oakAsm->l(no_hack);
		recFpuMaddProduct_emit_oaknut(regd, sreg, treg, false);
		oakAsm->l(done);
	}
	else
	{
		recFpuMaddProduct_emit_oaknut(regd, sreg, treg, false);
	}
	recFpuClampFloatResult_emit_oaknut(regd, finite);
	recEndOaknutEmit();
}

static void recMUL_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MUL_F);
	recFpuMulExact_emit_oaknut(info, EEREC_D);
}

void recMUL_S_xmm(int info)
{
	recMUL_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MUL_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);

static void recMULA_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::MULA_F);
	recFpuMulExact_emit_oaknut(info, EEREC_ACC);
}

void recMULA_S_xmm(int info)
{
	recMULA_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(MULA_S, XMMINFO_WRITEACC | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// NEG XMM
//------------------------------------------------------------------
static void recNEG_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::NEG_F);

	// FNEG flips the sign bit purely bitwise; clamp +-Inf/NaN to +-max preserving sign.
	recBeginOaknutEmit();
	const oak::SReg s_op = recFpuGetScalarReg_emit_oaknut(OAK_SSCRATCH.index(), _Fs_, EEREC_S, info & PROCESS_EE_S);
	oakAsm->FNEG(oakSRegister(EEREC_D), s_op);
	if (!recFpuFinite(EE_FPU_FINITE_S))
		recFpuClampSign_emit_oaknut(EEREC_D);
	recFpuMarkFinite(EEREC_D);
	recEndOaknutEmit();
}

void recNEG_S_xmm(int info)
{
	recNEG_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(NEG_S, XMMINFO_WRITED | XMMINFO_READS);
//------------------------------------------------------------------


//------------------------------------------------------------------
// SUB XMM
//------------------------------------------------------------------
static void recSUB_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::SUB_F);
	recFpuAddSub_emit_oaknut(info, EEREC_D, true);
}

void recSUB_S_xmm(int info)
{
	recSUB_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(SUB_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);


static void recSUBA_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::SUBA_F);
	recFpuAddSub_emit_oaknut(info, EEREC_ACC, true);
}

void recSUBA_S_xmm(int info)
{
	recSUBA_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(SUBA_S, XMMINFO_WRITEACC | XMMINFO_READS | XMMINFO_READT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// SQRT XMM
//------------------------------------------------------------------
static void recSQRT_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::SQRT_F);

	// x86 recSQRT_S_xmm: clear I/D, a set sign bit (including -0 and negative
	// denormals) raises I|SI, the sign is dropped (SQRT(-0) = +0), CHECK_FPU_OVERFLOW
	// maps Inf/NaN to +max, SQRT runs in nearest, Extra clamps the result.
	FPControlRegister sqrt_fpcr = EmuConfig.Cpu.FPUFPCR;
	sqrt_fpcr.SetRoundMode(FPRoundMode::Nearest);

	if (recFpuNearestByDouble(sqrt_fpcr) && recHasColdRoom())
	{
		recFpuForgetCompare();
		const bool finite = recFpuFinite(EE_FPU_FINITE_T);
		const int wide = OAK_SSCRATCH.index(), spare = OAK_SSCRATCH2.index();
		recBeginOaknutEmit();
		const oak::SReg t_op = recFpuGetScalarReg_emit_oaknut(wide, _Ft_, EEREC_T, info & PROCESS_EE_T);
		oakAsm->FMOV(OAK_WSCRATCH, t_op);
		oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
		oakAsm->AND(OAK_WSCRATCH2, OAK_WSCRATCH2, ~static_cast<u32>(FPUflagD | FPUflagI));
		oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
		oakAsm->TST(OAK_WSCRATCH, 0x80000000u);
		u8* const to_negative = oakGetCurrentCodePointer();
		oakAsm->NOP();
		const u8* const back = oakGetCurrentCodePointer();
		oakAsm->FABS(oakSRegister(wide), t_op);
		if (!finite)
			oakAsm->SMIN(oakQRegister(wide).S4(), oakQRegister(wide).S4(), oakQRegister(8).S4());
		oakAsm->FCVT(oakDRegister(wide), oakSRegister(wide));
		oakAsm->FSQRT(oakDRegister(wide), oakDRegister(wide));
		recFpuNarrowToNearest_emit_oaknut(EEREC_D, wide, spare, true);
		recFpuMarkFinite(EEREC_D);
		recAddColdCode({[](const EeColdCode& code) {
							oakAsm->MOV(OAK_WSCRATCH, FPUflagI | FPUflagSI);
							oakAsm->ORR(OAK_WSCRATCH2, OAK_WSCRATCH2, OAK_WSCRATCH);
							oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
							oakEmitJmp(code.back);
						},
			to_negative, back, FPU_ORACLE_RULE(5) ? oak::Cond::EQ : oak::Cond::NE, {}});
		recEndOaknutEmit();
		return;
	}

	recBeginOaknutEmit();
	recFpuLoadScalarBitsOperand_emit_oaknut(OAK_WSCRATCH, _Ft_, EEREC_T, info & PROCESS_EE_T);
	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->MOV(oak::util::W4, ~(FPUflagI | FPUflagD));
	oakAsm->AND(OAK_WSCRATCH2, OAK_WSCRATCH2, oak::util::W4);
	oakAsm->MOV(oak::util::W4, FPUflagI | FPUflagSI);
	oakAsm->TST(OAK_WSCRATCH, 0x80000000u);
	oakAsm->CSEL(oak::util::W4, oak::util::W4, oak::util::WZR, oak::util::NE);
	oakAsm->ORR(OAK_WSCRATCH2, OAK_WSCRATCH2, oak::util::W4);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->AND(OAK_WSCRATCH, OAK_WSCRATCH, 0x7fffffffu);
	if (CHECK_FPU_OVERFLOW)
	{
		oakAsm->MOV(OAK_WSCRATCH2, 0x7f7fffffu);
		oakAsm->CMP(OAK_WSCRATCH, OAK_WSCRATCH2);
		oakAsm->CSEL(OAK_WSCRATCH, OAK_WSCRATCH, OAK_WSCRATCH2, oak::Cond::LS);
	}
	oakAsm->FMOV(oakSRegister(EEREC_D), OAK_WSCRATCH);
	if (EmuConfig.Cpu.FPUFPCR.bitmask != sqrt_fpcr.bitmask)
		recFpuSetFpcr_emit_oaknut(sqrt_fpcr.bitmask);
	oakAsm->FSQRT(oakSRegister(EEREC_D), oakSRegister(EEREC_D));
	if (EmuConfig.Cpu.FPUFPCR.bitmask != sqrt_fpcr.bitmask)
		recFpuSetFpcr_emit_oaknut(EmuConfig.Cpu.FPUFPCR.bitmask);
	if (CHECK_FPU_EXTRA_OVERFLOW)
		recFpuClampFloat3Operand_emit_oaknut(EEREC_D);
	if (CHECK_FPU_OVERFLOW) // the operand was at most the largest number, so the root is far below it
		recFpuMarkFinite(EEREC_D);
	recEndOaknutEmit();
}

void recSQRT_S_xmm(int info)
{
	recSQRT_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(SQRT_S, XMMINFO_WRITED | XMMINFO_READT);
//------------------------------------------------------------------


//------------------------------------------------------------------
// RSQRT XMM
//------------------------------------------------------------------
static void recRSQRT_S_emit_oaknut(int info)
{
	EE::Profiler.EmitOp(eeOpcode::RSQRT_F);

	// x86 recRSQRThelper1: Ft is made positive (I|SI if it was negative), Ft == 0
	// (DAZ) gives +-max with the sign of Fs and I|SI for 0/0 else D|SD, otherwise
	// Fs / sqrt(Ft) in the current rounding mode with Extra operand clamps and the
	// fpuFloat result clamp.
	const int treg = OAK_SSCRATCH.index();

	oak::Label nonzero;
	oak::Label done;

	recBeginOaknutEmit();
	recFpuLoadScalarBitsOperand_emit_oaknut(OAK_WSCRATCH, _Ft_, EEREC_T, info & PROCESS_EE_T);
	recFpuLoadScalarOperand_emit_oaknut(EEREC_D, _Fs_, EEREC_S, info & PROCESS_EE_S);
	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->MOV(oak::util::W4, ~(FPUflagI | FPUflagD));
	oakAsm->AND(OAK_WSCRATCH2, OAK_WSCRATCH2, oak::util::W4);
	oakAsm->MOV(oak::util::W4, FPUflagI | FPUflagSI);
	oakAsm->TST(OAK_WSCRATCH, 0x80000000u);
	oakAsm->CSEL(oak::util::W4, oak::util::W4, oak::util::WZR, oak::util::NE);
	oakAsm->ORR(OAK_WSCRATCH2, OAK_WSCRATCH2, oak::util::W4);
	oakAsm->AND(OAK_WSCRATCH, OAK_WSCRATCH, 0x7fffffffu);
	oakAsm->TST(OAK_WSCRATCH, 0x7f800000u);
	oakAsm->B(oak::util::NE, nonzero);

	// Ft is (denormal-as-)zero.
	oakAsm->FMOV(oak::util::W4, oakSRegister(EEREC_D));
	oakAsm->MOV(OAK_WARG1, FPUflagI | FPUflagSI);
	oakAsm->MOV(OAK_WARG2, FPUflagD | FPUflagSD);
	oakAsm->TST(oak::util::W4, 0x7f800000u);
	oakAsm->CSEL(OAK_WARG1, OAK_WARG1, OAK_WARG2, oak::util::EQ);
	oakAsm->ORR(OAK_WSCRATCH2, OAK_WSCRATCH2, OAK_WARG1);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	oakAsm->AND(oak::util::W4, oak::util::W4, 0x80000000u);
	oakAsm->MOV(OAK_WSCRATCH, 0x7f7fffffu);
	oakAsm->ORR(oak::util::W4, oak::util::W4, OAK_WSCRATCH);
	oakAsm->FMOV(oakSRegister(EEREC_D), oak::util::W4);
	oakAsm->B(done);

	oakAsm->l(nonzero);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, fpuRegs.fprc[31]))});
	if (CHECK_FPU_EXTRA_OVERFLOW)
	{
		oakAsm->MOV(OAK_WSCRATCH2, 0x7f7fffffu);
		oakAsm->CMP(OAK_WSCRATCH, OAK_WSCRATCH2);
		oakAsm->CSEL(OAK_WSCRATCH, OAK_WSCRATCH, OAK_WSCRATCH2, oak::Cond::LS);
		recFpuClampSign_emit_oaknut(EEREC_D);
	}
	oakAsm->FMOV(oakSRegister(treg), OAK_WSCRATCH);
	oakAsm->FSQRT(oakSRegister(treg), oakSRegister(treg));
	oakAsm->FDIV(oakSRegister(EEREC_D), oakSRegister(EEREC_D), oakSRegister(treg));
	recFpuClampFloatResult_emit_oaknut(EEREC_D);
	oakAsm->l(done);
	recEndOaknutEmit();
}

void recRSQRT_S_xmm(int info)
{
	recRSQRT_S_emit_oaknut(info);
}

FPURECOMPILE_CONSTCODE(RSQRT_S, XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT);

} // namespace COP1
} // namespace OpcodeImpl
} // namespace Dynarec
} // namespace R5900
