//
// Created by k2154 on 2025-07-30.
//

#ifndef PCSX2_CPUREGISTERSPACK_H
#define PCSX2_CPUREGISTERSPACK_H

#include "Config.h"
#include "R5900Def.h"
#include "R3000ADef.h"
#include "VUDef.h"
#include "vtlbDef.h"
#include "arm64/vu/ShuffleLanes-arm64.h"
#include <cstddef>

struct cpuRegistersPack
{
    alignas(16) cpuRegisters cpuRegs{};
    alignas(16) fpuRegisters fpuRegs{};
    alignas(16) psxRegisters psxRegs{};
    alignas(16) VIFregisters vifRegs[2]{};
    alignas(16) VURegs vuRegs[2];
    alignas(16) ShuffleLanes shuffle;
    alignas(16) Pcsx2Config::CpuOptions Cpu;
    alignas(16) mVU_SSE4 mVUss4;
    alignas(32) mVU_Globals mVUglob;
    // Host SP of the recompiled code with no return frames on it, and where there is no room for another one.
    alignas(8) uptr eeHostStackBase = 0;
    uptr eeHostStackLimit = 0;
    alignas(64) vtlb_private::MapData vtlbdata;
};
static_assert(offsetof(cpuRegistersPack, eeHostStackLimit) <= 32760,
              "eeHostStackBase and eeHostStackLimit must remain directly addressable via X27 + scaled imm12");
static_assert(offsetof(cpuRegistersPack, vtlbdata.vmap) <= 32760 &&
              offsetof(cpuRegistersPack, vtlbdata.ppmap) <= 32760 &&
              offsetof(cpuRegistersPack, vtlbdata.fastmem_base) <= 32760,
              "Hot VTLB pointers must remain directly addressable via X27 + scaled imm12");
alignas(64) extern cpuRegistersPack g_cpuRegistersPack;
////
extern cpuRegisters& cpuRegs;
extern fpuRegisters& fpuRegs;
extern psxRegisters& psxRegs;
extern VURegs& VU0;
extern VURegs& VU1;
extern cpuRegisters& _cpuRegistersPack;

#endif //PCSX2_CPUREGISTERSPACK_H
