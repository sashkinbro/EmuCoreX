// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "R5900OpcodeTables.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "arm64/ee/iR5900-arm64.h"

#if !defined(__ANDROID__)
using namespace x86Emitter;
#endif

namespace R5900::Dynarec::OpcodeImpl
{
/*********************************************************
* Register arithmetic                                    *
* Format:  OP rd, rs, rt                                 *
*********************************************************/

#ifndef ARITHMETIC_RECOMPILE

namespace Interp = R5900::Interpreter::OpcodeImpl;

REC_FUNC_DEL(ADD, _Rd_);
REC_FUNC_DEL(ADDU, _Rd_);
REC_FUNC_DEL(DADD, _Rd_);
REC_FUNC_DEL(DADDU, _Rd_);
REC_FUNC_DEL(SUB, _Rd_);
REC_FUNC_DEL(SUBU, _Rd_);
REC_FUNC_DEL(DSUB, _Rd_);
REC_FUNC_DEL(DSUBU, _Rd_);
REC_FUNC_DEL(AND, _Rd_);
REC_FUNC_DEL(OR, _Rd_);
REC_FUNC_DEL(XOR, _Rd_);
REC_FUNC_DEL(NOR, _Rd_);
REC_FUNC_DEL(SLT, _Rd_);
REC_FUNC_DEL(SLTU, _Rd_);

#else

static void recArithmeticMoveGPRtoOakW(oak::WReg to, int fromgpr)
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
	if (const int reg = _checkX86reg(X86TYPE_GPR, fromgpr, MODE_READ); reg >= 0)
	{
		oakAsm->MOV(to, oakWRegister(reg));
		return;
	}
	if (const int reg = _checkXMMreg(XMMTYPE_GPRREG, fromgpr, MODE_READ); reg >= 0)
	{
		oakAsm->FMOV(to, oakSRegister(reg));
		return;
	}
	oakLoad32(to,
		{oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[fromgpr].UL[0]))});
}

static void recArithmeticMoveGPRtoOakX(oak::XReg to, int fromgpr)
{
	if (fromgpr == 0)
	{
		oakAsm->MOV(to, 0);
		return;
	}
	if (GPR_IS_CONST1(fromgpr))
	{
		oakAsm->MOV(to, g_cpuConstRegs[fromgpr].UD[0]);
		return;
	}
	if (const int reg = _checkX86reg(X86TYPE_GPR, fromgpr, MODE_READ); reg >= 0)
	{
		oakAsm->MOV(to, oakXRegister(reg));
		return;
	}
	if (const int reg = _checkXMMreg(XMMTYPE_GPRREG, fromgpr, MODE_READ); reg >= 0)
	{
		oakAsm->FMOV(to, oakDRegister(reg));
		return;
	}
	oakLoad64(to,
		{oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[fromgpr].UD[0]))});
}

//// ADD
static void recADD_const()
{
	g_cpuConstRegs[_Rd_].SD[0] = s64(s32(g_cpuConstRegs[_Rs_].UL[0] + g_cpuConstRegs[_Rt_].UL[0]));
}

// s is constant
static void recADD_constv_emit_oaknut(int info, s32 cval, u32 vreg, int regv)
{
	recBeginOaknutEmit();

	const oak::WReg regd_w = oakWRegister(EEREC_D);
	const oak::XReg regd_x = oakXRegister(EEREC_D);
	if (regv >= 0)
	{
		if (cval == 0)
		{
			oakAsm->SXTW(regd_x, oakWRegister(regv));
			recEndOaknutEmit();
			return;
		}
		oakAddSignedImm(regd_w, oakWRegister(regv), cval, OAK_WSCRATCH);
	}
	else
	{
		oakLoad32(regd_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + vreg * sizeof(GPR_reg))});
		if (cval != 0)
			oakAddSignedImm(regd_w, regd_w, cval, OAK_WSCRATCH);
	}
	oakAsm->SXTW(regd_x, regd_w);

	recEndOaknutEmit();
}

// s is constant
static void recADD_consts(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));
	recADD_constv_emit_oaknut(info, g_cpuConstRegs[_Rs_].SL[0], _Rt_, (info & PROCESS_EE_T) ? EEREC_T : -1);
}

// t is constant
static void recADD_constt(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));
	recADD_constv_emit_oaknut(info, g_cpuConstRegs[_Rt_].SL[0], _Rs_, (info & PROCESS_EE_S) ? EEREC_S : -1);
}

// nothing is constant
static void recADD_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	u32 rs = _Rs_, rt = _Rt_;
	int regs = (info & PROCESS_EE_S) ? EEREC_S : -1;
	int regt = (info & PROCESS_EE_T) ? EEREC_T : -1;
	if (regs < 0 && regt >= 0)
	{
		std::swap(rs, rt);
		std::swap(regs, regt);
	}

	recBeginOaknutEmit();

	const oak::WReg regd_w = oakWRegister(EEREC_D);
	if (regs >= 0 && regt >= 0)
	{
		oakAsm->ADD(regd_w, oakWRegister(regs), oakWRegister(regt));
	}
	else if (regs >= 0)
	{
		oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + rt * sizeof(GPR_reg))});
		oakAsm->ADD(regd_w, oakWRegister(regs), OAK_WSCRATCH2);
	}
	else if (rs == rt)
	{
		oakLoad32(regd_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + rs * sizeof(GPR_reg))});
		oakAsm->ADD(regd_w, regd_w, regd_w);
	}
	else
	{
		oakLoad32(regd_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + rs * sizeof(GPR_reg))});
		oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + rt * sizeof(GPR_reg))});
		oakAsm->ADD(regd_w, regd_w, OAK_WSCRATCH2);
	}
	oakAsm->SXTW(oakXRegister(EEREC_D), regd_w);

	recEndOaknutEmit();
}

static void recADD_(int info)
{
	recADD_emit_oaknut(info);
}

void recADD(void)
{
	EE::Profiler.EmitOp(eeOpcode::ADD);
	eeRecompileCodeRC0(recADD_const, recADD_consts, recADD_constt, recADD_, (XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT));
}

//// ADDU
void recADDU(void)
{
	EE::Profiler.EmitOp(eeOpcode::ADDU);
	eeRecompileCodeRC0(recADD_const, recADD_consts, recADD_constt, recADD_, (XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT));
}

//// DADD
void recDADD_const(void)
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].UD[0] + g_cpuConstRegs[_Rt_].UD[0];
}

static void recDADD_constv_emit_oaknut(int info, s64 cval, u32 vreg, int regv)
{
	recBeginOaknutEmit();

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	if (regv >= 0)
	{
		if (cval == 0)
		{
			if (EEREC_D != regv)
				oakAsm->MOV(regd_x, oakXRegister(regv));
		}
		else
		{
			oakAddSignedImm(regd_x, oakXRegister(regv), cval, OAK_XSCRATCH);
		}
	}
	else
	{
		oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + vreg * sizeof(GPR_reg))});
		if (cval != 0)
			oakAddSignedImm(regd_x, regd_x, cval, OAK_XSCRATCH);
	}

	recEndOaknutEmit();
}

// s is constant
static void recDADD_consts(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));
	recDADD_constv_emit_oaknut(info, g_cpuConstRegs[_Rs_].SD[0], _Rt_, (info & PROCESS_EE_T) ? EEREC_T : -1);
}

// t is constant
static void recDADD_constt(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));
	recDADD_constv_emit_oaknut(info, g_cpuConstRegs[_Rt_].SD[0], _Rs_, (info & PROCESS_EE_S) ? EEREC_S : -1);
}

// nothing is constant
static void recDADD_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	u32 rs = _Rs_, rt = _Rt_;
	int regs = (info & PROCESS_EE_S) ? EEREC_S : -1;
	int regt = (info & PROCESS_EE_T) ? EEREC_T : -1;
	if (regs < 0 && regt >= 0)
	{
		std::swap(rs, rt);
		std::swap(regs, regt);
	}

	recBeginOaknutEmit();

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	if (regs >= 0 && regt >= 0)
	{
		oakAsm->ADD(regd_x, oakXRegister(regs), oakXRegister(regt));
	}
	else if (regs >= 0)
	{
		oakLoad64(OAK_XSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rt * sizeof(GPR_reg))});
		oakAsm->ADD(regd_x, oakXRegister(regs), OAK_XSCRATCH2);
	}
	else if (rs == rt)
	{
		oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rs * sizeof(GPR_reg))});
		oakAsm->ADD(regd_x, regd_x, regd_x);
	}
	else
	{
		oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rs * sizeof(GPR_reg))});
		oakLoad64(OAK_XSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rt * sizeof(GPR_reg))});
		oakAsm->ADD(regd_x, regd_x, OAK_XSCRATCH2);
	}

	recEndOaknutEmit();
}

static void recDADD_(int info)
{
	recDADD_emit_oaknut(info);
}

void recDADD(void)
{
	EE::Profiler.EmitOp(eeOpcode::DADD);
	eeRecompileCodeRC0(recDADD_const, recDADD_consts, recDADD_constt, recDADD_, (XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT | XMMINFO_64BITOP));
}

//// DADDU
void recDADDU(void)
{
	EE::Profiler.EmitOp(eeOpcode::DADDU);
	eeRecompileCodeRC0(recDADD_const, recDADD_consts, recDADD_constt, recDADD_, (XMMINFO_WRITED | XMMINFO_READS | XMMINFO_READT | XMMINFO_64BITOP));
}

//// SUB

static void recSUB_const()
{
	g_cpuConstRegs[_Rd_].SD[0] = s64(s32(g_cpuConstRegs[_Rs_].UL[0] - g_cpuConstRegs[_Rt_].UL[0]));
}

static void recSUB_consts_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	const s32 sval = g_cpuConstRegs[_Rs_].SL[0];
	recBeginOaknutEmit();

	const oak::WReg regd_w = oakWRegister(EEREC_D);
	const oak::XReg regd_x = oakXRegister(EEREC_D);
	oak::WReg regt_w = OAK_WSCRATCH2;
	if (info & PROCESS_EE_T)
	{
		regt_w = oakWRegister(EEREC_T);
	}
	else
	{
		oakLoad32(regt_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rt_].SL[0]))});
	}

	if (sval == 0)
	{
		oakAsm->NEG(regd_w, regt_w);
	}
	else
	{
		oakAsm->MOV(OAK_WSCRATCH, static_cast<u32>(sval));
		oakAsm->SUB(regd_w, OAK_WSCRATCH, regt_w);
	}
	oakAsm->SXTW(regd_x, regd_w);

	recEndOaknutEmit();
}

static void recSUB_consts(int info)
{
	recSUB_consts_emit_oaknut(info);
}

static void recSUB_constt_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	const s32 tval = g_cpuConstRegs[_Rt_].SL[0];
	recBeginOaknutEmit();

	const oak::WReg regd_w = oakWRegister(EEREC_D);
	const oak::XReg regd_x = oakXRegister(EEREC_D);
	oak::WReg regs_w = regd_w;
	if (info & PROCESS_EE_S)
	{
		if (tval == 0)
		{
			oakAsm->SXTW(regd_x, oakWRegister(EEREC_S));
			recEndOaknutEmit();
			return;
		}
		regs_w = oakWRegister(EEREC_S);
	}
	else
	{
		oakLoad32(regd_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UL[0]))});
	}

	if (tval > 0 && tval <= 4095)
	{
		oakAsm->SUB(regd_w, regs_w, static_cast<u32>(tval));
	}
	else if (tval < 0 && tval >= -4095)
	{
		oakAsm->ADD(regd_w, regs_w, static_cast<u32>(-static_cast<s64>(tval)));
	}
	else if (tval != 0)
	{
		oakAsm->MOV(OAK_WSCRATCH, static_cast<u32>(tval));
		oakAsm->SUB(regd_w, regs_w, OAK_WSCRATCH);
	}
	oakAsm->SXTW(regd_x, regd_w);

	recEndOaknutEmit();
}

static void recSUB_constt(int info)
{
	recSUB_constt_emit_oaknut(info);
}

static void recSUB_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	recBeginOaknutEmit();

	if (_Rs_ == _Rt_)
	{
		oakAsm->MOV(oakXRegister(EEREC_D), oak::util::XZR);
		recEndOaknutEmit();
		return;
	}

	const oak::WReg regd_w = oakWRegister(EEREC_D);
	oak::WReg regs_w = OAK_WSCRATCH;
	if (info & PROCESS_EE_S)
		regs_w = oakWRegister(EEREC_S);
	else
		oakLoad32(regs_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UL[0]))});

	oak::WReg regt_w = OAK_WSCRATCH2;
	if (info & PROCESS_EE_T)
		regt_w = oakWRegister(EEREC_T);
	else
		oakLoad32(regt_w, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rt_].UL[0]))});

	oakAsm->SUB(regd_w, regs_w, regt_w);
	oakAsm->SXTW(oakXRegister(EEREC_D), regd_w);

	recEndOaknutEmit();
}

static void recSUB_(int info)
{
	recSUB_emit_oaknut(info);
}

void recSUB(void)
{
	EE::Profiler.EmitOp(eeOpcode::SUB);
	eeRecompileCodeRC0(recSUB_const, recSUB_consts, recSUB_constt, recSUB_, (XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED));
}

//// SUBU
void recSUBU(void)
{
	EE::Profiler.EmitOp(eeOpcode::SUBU);
	eeRecompileCodeRC0(recSUB_const, recSUB_consts, recSUB_constt, recSUB_, (XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED));
}

//// DSUB
static void recDSUB_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].UD[0] - g_cpuConstRegs[_Rt_].UD[0];
}

static void recDSUB_consts_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	const s64 sval = g_cpuConstRegs[_Rs_].SD[0];
	recBeginOaknutEmit();

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	oak::XReg regt_x = OAK_XSCRATCH2;
	if (info & PROCESS_EE_T)
		regt_x = oakXRegister(EEREC_T);
	else
		oakLoad64(regt_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rt_].SD[0]))});

	if (sval == 0)
	{
		oakAsm->NEG(regd_x, regt_x);
	}
	else
	{
		oakAsm->MOV(OAK_XSCRATCH, static_cast<u64>(sval));
		oakAsm->SUB(regd_x, OAK_XSCRATCH, regt_x);
	}

	recEndOaknutEmit();
}

static void recDSUB_consts(int info)
{
	recDSUB_consts_emit_oaknut(info);
}

static void recDSUB_constt_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	const s64 tval = g_cpuConstRegs[_Rt_].SD[0];
	recBeginOaknutEmit();

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	oak::XReg regs_x = regd_x;
	if (info & PROCESS_EE_S)
	{
		if (tval == 0)
		{
			if (EEREC_D != EEREC_S)
				oakAsm->MOV(regd_x, oakXRegister(EEREC_S));
			recEndOaknutEmit();
			return;
		}
		regs_x = oakXRegister(EEREC_S);
	}
	else
	{
		oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UD[0]))});
	}

	if (tval > 0 && tval <= 4095)
	{
		oakAsm->SUB(regd_x, regs_x, static_cast<u32>(tval));
	}
	else if (tval < 0 && tval >= -4095)
	{
		oakAsm->ADD(regd_x, regs_x, static_cast<u32>(-tval));
	}
	else if (tval != 0)
	{
		oakAsm->MOV(OAK_XSCRATCH, static_cast<u64>(tval));
		oakAsm->SUB(regd_x, regs_x, OAK_XSCRATCH);
	}

	recEndOaknutEmit();
}

static void recDSUB_constt(int info)
{
	recDSUB_constt_emit_oaknut(info);
}

static void recDSUB_emit_oaknut(int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	recBeginOaknutEmit();

	if (_Rs_ == _Rt_)
	{
		oakAsm->MOV(oakXRegister(EEREC_D), oak::util::XZR);
		recEndOaknutEmit();
		return;
	}

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	oak::XReg regs_x = OAK_XSCRATCH;
	if (info & PROCESS_EE_S)
		regs_x = oakXRegister(EEREC_S);
	else
		oakLoad64(regs_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UD[0]))});

	oak::XReg regt_x = OAK_XSCRATCH2;
	if (info & PROCESS_EE_T)
		regt_x = oakXRegister(EEREC_T);
	else
		oakLoad64(regt_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rt_].UD[0]))});

	oakAsm->SUB(regd_x, regs_x, regt_x);

	recEndOaknutEmit();
}

static void recDSUB_(int info)
{
	recDSUB_emit_oaknut(info);
}

void recDSUB(void)
{
	EE::Profiler.EmitOp(eeOpcode::DSUB);
	eeRecompileCodeRC0(recDSUB_const, recDSUB_consts, recDSUB_constt, recDSUB_, (XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED | XMMINFO_64BITOP));
}

//// DSUBU
void recDSUBU(void)
{
	EE::Profiler.EmitOp(eeOpcode::DSUBU);
	eeRecompileCodeRC0(recDSUB_const, recDSUB_consts, recDSUB_constt, recDSUB_, (XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED | XMMINFO_64BITOP));
}

//// AND
static void recAND_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].UD[0] & g_cpuConstRegs[_Rt_].UD[0];
}

namespace
{
enum class LogicalOp
{
	AND,
	OR,
	XOR,
	NOR
};
} // namespace

static void emitLogicalRegImm_oaknut(LogicalOp op, oak::XReg dst, oak::XReg src, u64 imm)
{
	const LogicalOp emit_op = (op == LogicalOp::NOR) ? LogicalOp::OR : op;
	if (oak::detail::encode_bit_imm(imm))
	{
		switch (emit_op)
		{
			case LogicalOp::AND:
				oakAsm->AND(dst, src, oak::BitImm64(imm));
				break;
			case LogicalOp::OR:
				oakAsm->ORR(dst, src, oak::BitImm64(imm));
				break;
			case LogicalOp::XOR:
				oakAsm->EOR(dst, src, oak::BitImm64(imm));
				break;
			case LogicalOp::NOR:
				break;
		}
	}
	else
	{
		oakAsm->MOV(OAK_XSCRATCH, imm);
		switch (emit_op)
		{
			case LogicalOp::AND:
				oakAsm->AND(dst, src, OAK_XSCRATCH);
				break;
			case LogicalOp::OR:
				oakAsm->ORR(dst, src, OAK_XSCRATCH);
				break;
			case LogicalOp::XOR:
				oakAsm->EOR(dst, src, OAK_XSCRATCH);
				break;
			case LogicalOp::NOR:
				break;
		}
	}
}

static void emitLogicalRegReg_oaknut(LogicalOp op, oak::XReg dst, oak::XReg lhs, oak::XReg rhs)
{
	switch (op)
	{
		case LogicalOp::AND:
			oakAsm->AND(dst, lhs, rhs);
			break;
		case LogicalOp::OR:
		case LogicalOp::NOR:
			oakAsm->ORR(dst, lhs, rhs);
			break;
		case LogicalOp::XOR:
			oakAsm->EOR(dst, lhs, rhs);
			break;
	}
}

static void recLogicalOp_constv_emit_oaknut(LogicalOp op, int info, int creg, u32 vreg, int regv)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	s64 fixed_input = 0;
	s64 fixed_output = 0;
	s64 identity_input = 0;
	bool has_fixed = true;
	switch (op)
	{
		case LogicalOp::AND:
			fixed_input = 0;
			fixed_output = 0;
			identity_input = -1;
			break;
		case LogicalOp::OR:
			fixed_input = -1;
			fixed_output = -1;
			identity_input = 0;
			break;
		case LogicalOp::XOR:
			has_fixed = false;
			identity_input = 0;
			break;
		case LogicalOp::NOR:
			fixed_input = -1;
			fixed_output = 0;
			identity_input = 0;
			break;
	}

	const GPR_reg64 cval = g_cpuConstRegs[creg];
	recBeginOaknutEmit();

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	if (has_fixed && cval.SD[0] == fixed_input)
	{
		if (fixed_output == 0)
			oakAsm->MOV(regd_x, oak::util::XZR);
		else
			oakAsm->MOV(regd_x, static_cast<u64>(fixed_output));
		recEndOaknutEmit();
		return;
	}

	oak::XReg src = regd_x;
	if (regv >= 0)
		src = oakXRegister(regv);
	else
		oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + vreg * sizeof(GPR_reg))});

	if (cval.SD[0] != identity_input)
	{
		emitLogicalRegImm_oaknut(op, regd_x, src, cval.UD[0]);
		if (op == LogicalOp::NOR)
			oakAsm->MVN(regd_x, regd_x);
	}
	else if (op == LogicalOp::NOR)
	{
		oakAsm->MVN(regd_x, src);
	}
	else if (regv >= 0 && EEREC_D != regv)
	{
		oakAsm->MOV(regd_x, src);
	}

	recEndOaknutEmit();
}

static void recLogicalOp_emit_oaknut(LogicalOp op, int info)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	u32 rs = _Rs_, rt = _Rt_;
	int regs = (info & PROCESS_EE_S) ? EEREC_S : -1;
	int regt = (info & PROCESS_EE_T) ? EEREC_T : -1;
	if (regs < 0 && regt >= 0)
	{
		std::swap(rs, rt);
		std::swap(regs, regt);
	}

	recBeginOaknutEmit();

	const oak::XReg regd_x = oakXRegister(EEREC_D);
	if (rs == rt)
	{
		if (op == LogicalOp::XOR)
		{
			oakAsm->MOV(regd_x, oak::util::XZR);
			recEndOaknutEmit();
			return;
		}

		oak::XReg src = regd_x;
		if (regs >= 0)
			src = oakXRegister(regs);
		else
			oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rs * sizeof(GPR_reg))});

		if (op == LogicalOp::NOR)
			oakAsm->MVN(regd_x, src);
		else if (regs >= 0 && EEREC_D != regs)
			oakAsm->MOV(regd_x, src);

		recEndOaknutEmit();
		return;
	}

	if (regs >= 0 && regt >= 0)
	{
		emitLogicalRegReg_oaknut(op, regd_x, oakXRegister(regs), oakXRegister(regt));
	}
	else if (regs >= 0)
	{
		oakLoad64(OAK_XSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rt * sizeof(GPR_reg))});
		emitLogicalRegReg_oaknut(op, regd_x, oakXRegister(regs), OAK_XSCRATCH2);
	}
	else
	{
		oakLoad64(regd_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rs * sizeof(GPR_reg))});
		oakLoad64(OAK_XSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + rt * sizeof(GPR_reg))});
		emitLogicalRegReg_oaknut(op, regd_x, regd_x, OAK_XSCRATCH2);
	}
	if (op == LogicalOp::NOR)
		oakAsm->MVN(regd_x, regd_x);

	recEndOaknutEmit();
}

static void recAND_consts(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::AND, info, _Rs_, _Rt_, (info & PROCESS_EE_T) ? EEREC_T : -1);
}

static void recAND_constt(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::AND, info, _Rt_, _Rs_, (info & PROCESS_EE_S) ? EEREC_S : -1);
}

static void recAND_(int info)
{
	recLogicalOp_emit_oaknut(LogicalOp::AND, info);
}

EERECOMPILE_CODERC0(AND, XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED | XMMINFO_64BITOP);

//// OR
static void recOR_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].UD[0] | g_cpuConstRegs[_Rt_].UD[0];
}

static void recOR_consts(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::OR, info, _Rs_, _Rt_, (info & PROCESS_EE_T) ? EEREC_T : -1);
}

static void recOR_constt(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::OR, info, _Rt_, _Rs_, (info & PROCESS_EE_S) ? EEREC_S : -1);
}

static void recOR_(int info)
{
	recLogicalOp_emit_oaknut(LogicalOp::OR, info);
}

EERECOMPILE_CODERC0(OR, XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED | XMMINFO_64BITOP);

//// XOR
static void recXOR_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].UD[0] ^ g_cpuConstRegs[_Rt_].UD[0];
}

static void recXOR_consts(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::XOR, info, _Rs_, _Rt_, (info & PROCESS_EE_T) ? EEREC_T : -1);
}

static void recXOR_constt(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::XOR, info, _Rt_, _Rs_, (info & PROCESS_EE_S) ? EEREC_S : -1);
}

static void recXOR_(int info)
{
	recLogicalOp_emit_oaknut(LogicalOp::XOR, info);
}

EERECOMPILE_CODERC0(XOR, XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED | XMMINFO_64BITOP);

//// NOR
static void recNOR_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = ~(g_cpuConstRegs[_Rs_].UD[0] | g_cpuConstRegs[_Rt_].UD[0]);
}

static void recNOR_consts(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::NOR, info, _Rs_, _Rt_, (info & PROCESS_EE_T) ? EEREC_T : -1);
}

static void recNOR_constt(int info)
{
	recLogicalOp_constv_emit_oaknut(LogicalOp::NOR, info, _Rt_, _Rs_, (info & PROCESS_EE_S) ? EEREC_S : -1);
}

static void recNOR_(int info)
{
	recLogicalOp_emit_oaknut(LogicalOp::NOR, info);
}

EERECOMPILE_CODERC0(NOR, XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED | XMMINFO_64BITOP);

//// SLT - test with silent hill, lemans
static void recSLT_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].SD[0] < g_cpuConstRegs[_Rt_].SD[0];
}

static void emitCmpImm64_oaknut(oak::XReg src, s64 imm)
{
	if (imm >= 0 && imm <= 4095)
	{
		oakAsm->CMP(src, static_cast<u32>(imm));
	}
	else if (imm < 0 && imm >= -4095)
	{
		// For non-zero k in [1, 4095], CMN src, #k produces identical NZCV (incl. C) to CMP src, #-k.
		oakAsm->CMN(src, static_cast<u32>(-imm));
	}
	else
	{
		oakAsm->MOV(OAK_XSCRATCH, static_cast<u64>(imm));
		oakAsm->CMP(src, OAK_XSCRATCH);
	}
}

static void recSLT_constv_emit_oaknut(int info, bool is_signed, bool const_is_t)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	const u32 other_gpr = const_is_t ? _Rs_ : _Rt_;
	const int other_host = const_is_t ? ((info & PROCESS_EE_S) ? EEREC_S : -1) : ((info & PROCESS_EE_T) ? EEREC_T : -1);
	const s64 cval = g_cpuConstRegs[const_is_t ? _Rt_ : _Rs_].SD[0];

	recBeginOaknutEmit();
	const oak::XReg regd_x = oakXRegister(EEREC_D);
	const oak::WReg regd_w = oakWRegister(EEREC_D);
	if (const_is_t && cval == 0)
	{
		if (is_signed)
		{
			oak::XReg src = OAK_XSCRATCH2;
			if (other_host >= 0)
				src = oakXRegister(other_host);
			else
				oakLoad64(src, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + other_gpr * sizeof(GPR_reg))});
			oakAsm->LSR(regd_x, src, 63);
		}
		else
		{
			oakAsm->MOV(regd_x, oak::util::XZR);
		}
		recEndOaknutEmit();
		return;
	}

	oak::XReg src = OAK_XSCRATCH2;
	if (other_host >= 0)
		src = oakXRegister(other_host);
	else
		oakLoad64(src, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UD[0]) + other_gpr * sizeof(GPR_reg))});

	const oak::Cond cond = const_is_t ? (is_signed ? oak::Cond::LT : oak::Cond::CC) : (is_signed ? oak::Cond::GT : oak::Cond::HI);
	emitCmpImm64_oaknut(src, cval);
	oakAsm->CSET(regd_w, cond);
	recEndOaknutEmit();
}

static void recSLT_emit_oaknut(int info, bool is_signed)
{
	pxAssert(!(info & PROCESS_EE_XMM));

	recBeginOaknutEmit();
	if (_Rs_ == _Rt_)
	{
		oakAsm->MOV(oakXRegister(EEREC_D), oak::util::XZR);
		recEndOaknutEmit();
		return;
	}

	oak::XReg regs_x = OAK_XSCRATCH;
	if (info & PROCESS_EE_S)
		regs_x = oakXRegister(EEREC_S);
	else
		oakLoad64(regs_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UD[0]))});

	oak::XReg regt_x = OAK_XSCRATCH2;
	if (info & PROCESS_EE_T)
		regt_x = oakXRegister(EEREC_T);
	else
		oakLoad64(regt_x, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rt_].UD[0]))});

	oakAsm->CMP(regs_x, regt_x);
	oakAsm->CSET(oakWRegister(EEREC_D), is_signed ? oak::Cond::LT : oak::Cond::CC);
	recEndOaknutEmit();
}

static void recSLT_consts(int info)
{
	recSLT_constv_emit_oaknut(info, true, false);
}

static void recSLT_constt(int info)
{
	recSLT_constv_emit_oaknut(info, true, true);
}

static void recSLT_(int info)
{
	recSLT_emit_oaknut(info, true);
}

EERECOMPILE_CODERC0(SLT, XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED);

// SLTU - test with silent hill, lemans
static void recSLTU_const()
{
	g_cpuConstRegs[_Rd_].UD[0] = g_cpuConstRegs[_Rs_].UD[0] < g_cpuConstRegs[_Rt_].UD[0];
}

static void recSLTU_consts(int info)
{
	recSLT_constv_emit_oaknut(info, false, false);
}

static void recSLTU_constt(int info)
{
	recSLT_constv_emit_oaknut(info, false, true);
}

static void recSLTU_(int info)
{
	recSLT_emit_oaknut(info, false);
}

EERECOMPILE_CODERC0(SLTU, XMMINFO_READS | XMMINFO_READT | XMMINFO_WRITED);

#endif

} // namespace R5900::Dynarec::OpcodeImpl
