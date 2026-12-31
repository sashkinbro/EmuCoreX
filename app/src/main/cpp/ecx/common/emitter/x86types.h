// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Threading.h"
#include "common/Assertions.h"
#include "common/EcxDefs.h"

#if defined(__ANDROID__)
#include "oaknut/oaknut.hpp"
namespace oak = oaknut;
#endif

static const uint iREGCNT_XMM = 16;
static constexpr uint EE_XMM_COUNT = 29; // Q0-Q28 (Q29-Q31 are Oaknut scratch; Q8-Q9 pinned +-FLT_MAX)
static const uint iREGCNT_GPR = 29; // X0-X28; which of them may be allocated is up to _isAllocatableX86reg

enum XMMSSEType
{
	XMMT_INT = 0, // integer (sse2 only)
	XMMT_FPS = 1, // floating point
	//XMMT_FPD = 3, // double
};

extern thread_local XMMSSEType g_xmmtypes[EE_XMM_COUNT];

static const int wordsize = sizeof(sptr);
static constexpr int SHADOW_STACK_SIZE = 0;

extern const oak::QReg
    xmm0, xmm1, xmm2, xmm3,
    xmm4, xmm5, xmm6, xmm7,
    xmm8, xmm9, xmm10, xmm11,
    xmm12, xmm13, xmm14, xmm15;

extern const oak::XReg
    arg1reg, arg2reg,
    arg3reg, arg4reg,
    calleeSavedReg1,
    calleeSavedReg2;

extern const oak::WReg
    arg1regd, arg2regd,
    calleeSavedReg1d,
    calleeSavedReg2d;
