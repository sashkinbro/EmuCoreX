//
// Created by k2154 on 2025-07-30.
//

#ifndef ECX_CPUREGISTERSPACK_H
#define ECX_CPUREGISTERSPACK_H

#include "Config.h"
#include "R5900Def.h"
#include "R3000ADef.h"
#include "VUDef.h"
#include "vtlbDef.h"
#include "arm64/vu/ShuffleLanes-arm64.h"
#include <cstddef>

// What an EE add or subtract drops from its smaller operand, which has no guard bits: two masks for the difference of the
// exponents, for the first operand and for the second. Difference 0 lies on a page, so that one ADD finds it from X27.
struct alignas(4096) FpuGuardMasks
{
    static constexpr int kZero = 256;
    u8 gap[2048]{};
    u32 mask[512][2]{};
    static constexpr u32 For(int difference) // of the smaller operand, by how much the exponent of the other one is higher
    {
        return difference >= 25 ? 0x80000000u : difference >= 2 ? 0xffffffffu << (difference - 1) : 0xffffffffu;
    }
    constexpr FpuGuardMasks()
    {
        for (int d = -255; d <= 255; ++d)
        {
            mask[kZero + d][0] = For(-d);
            mask[kZero + d][1] = For(d);
        }
    }
};

// Byte numbers for a TBL that takes 16 bytes out of a pair of registers, from byte SA on (QFSRV). Reading at `pair + SA`
// picks from {low, high}. When one of the two is zero, one register is enough, because a number out of range gives zero:
// `pair + SA` still when the high one is, `high + SA` when the low one is. `same + SA` turns one register round.
struct alignas(16) FunnelLanes
{
    u8 high[16]{};
    u8 pair[32]{};
    u8 same[32]{};
    constexpr FunnelLanes()
    {
        for (int i = 0; i < 32; ++i)
        {
            pair[i] = static_cast<u8>(i);
            same[i] = static_cast<u8>(i & 15);
        }
        for (int i = 0; i < 16; ++i)
            high[i] = static_cast<u8>(0xf0 + i);
    }
};

struct cpuRegistersPack
{
    alignas(16) cpuRegisters cpuRegs{};
    alignas(16) fpuRegisters fpuRegs{};
    alignas(16) psxRegisters psxRegs{};
    alignas(16) VIFregisters vifRegs[2]{};
    alignas(16) VURegs vuRegs[2];
    alignas(16) ShuffleLanes shuffle;
    alignas(16) EcxConfig::CpuOptions Cpu;
    alignas(16) mVU_SSE4 mVUss4;
    alignas(32) mVU_Globals mVUglob;
    // Host SP of the recompiled code with no return frames on it, and where there is no room for another one.
    alignas(8) uptr eeHostStackBase = 0;
    uptr eeHostStackLimit = 0;
    FunnelLanes funnel;
    alignas(64) vtlb_private::MapData vtlbdata;
    FpuGuardMasks fpuGuardMasks;
};
static_assert(offsetof(cpuRegistersPack, eeHostStackLimit) <= 32760,
              "eeHostStackBase and eeHostStackLimit must remain directly addressable via X27 + scaled imm12");
static_assert(offsetof(cpuRegistersPack, funnel) + sizeof(FunnelLanes) <= 4095 * 4096 && offsetof(FunnelLanes, pair) == 16);
static_assert((offsetof(cpuRegistersPack, fpuGuardMasks.mask) + FpuGuardMasks::kZero * 8) % 4096 == 0 &&
              offsetof(cpuRegistersPack, fpuGuardMasks) < (1u << 24) - 4096,
              "The middle of fpuGuardMasks must be one ADD away from X27");
static_assert(offsetof(cpuRegistersPack, vtlbdata.vmap) <= 32760 &&
              offsetof(cpuRegistersPack, vtlbdata.ppmap) <= 32760 &&
              offsetof(cpuRegistersPack, vtlbdata.fastmem_base) <= 32760,
              "Hot VTLB pointers must remain directly addressable via X27 + scaled imm12");
extern cpuRegistersPack g_cpuRegistersPack;
////
extern cpuRegisters& cpuRegs;
extern fpuRegisters& fpuRegs;
extern psxRegisters& psxRegs;
extern VURegs& VU0;
extern VURegs& VU1;
extern cpuRegisters& _cpuRegistersPack;

#endif //ECX_CPUREGISTERSPACK_H
