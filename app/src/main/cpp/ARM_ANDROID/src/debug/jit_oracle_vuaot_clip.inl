// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite vu-aot-clip: CLIP of the background VU1 compiler against a model of its own, with every pair of the numbers where the answer
// changes (zeros, denormals, the first normal number, the numbers beside w, infinities and NaNs, both signs), alone and several in
// a block, where the weights stay in a register. And FTOI0/4/12/15 of the same numbers and of those around the ends of an integer.

namespace vuaotclip
{
u32 Outside(const u32* fs, u32 w, bool denormals)
{
    // A number with a zero exponent is a zero; the others are compared by magnitude, also those which the host calls infinities.
    const u32 size = w & 0x7fffffffu;
    u32 out = 0;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const u32 value = fs[axis] & 0x7fffffffu;
        if ((denormals || value >= 0x00800000u) && value > size)
            out |= 1u << (axis * 2 + (fs[axis] >> 31));
    }
    return out;
}

u32 Integer(u32 value, int fraction)
{
    const int exponent = (value >> 23) & 255;
    const bool negative = value >> 31;
    if (exponent == 0) return 0;
    const int shift = exponent - 127 - 23 + fraction; // of the whole mantissa
    const u64 mantissa = (value & 0x7fffffu) | 0x800000u;
    const u64 size = exponent == 255 || shift > 20 ? 1ull << 40 : shift >= 0 ? mantissa << shift : shift > -40 ? mantissa >> -shift : 0;
    if (negative) return size >= 0x80000000ull ? 0x80000000u : 0u - static_cast<u32>(size);
    return size > 0x7fffffffull ? 0x7fffffffu : static_cast<u32>(size);
}

void Conversions(std::vector<u32> numbers)
{
    static constexpr int kFractions[] = {0, 4, 12, 15};
    for (const int fraction : kFractions)
        for (const u32 size : {0x4f000000u, 0x4effffffu, 0x4f000001u, 0x3f800000u, 0x3f7fffffu, 0x49742410u}) // 2^31 and beside it, 1, 1000001
            for (const u32 sign : {0u, 0x80000000u})
                numbers.push_back((size - (static_cast<u32>(fraction) << 23)) | sign);
    while (numbers.size() % 4) numbers.push_back(0x3fc00000);
    std::vector<u32> code;
    for (u32 k = 0; k < 4; ++k) // FTOIk.xyzw VF(2+k), VF1 ; FTOIk.y VF(6+k), VF1
        for (const u32 field : {(15u << 21) | ((2 + k) << 16), (4u << 21) | ((6 + k) << 16)})
        {
            code.push_back(NOP_L);
            code.push_back(field | (1u << 11) | (5u << 6) | 0x3cu | k);
        }
    for (u32 i = 0; i < 4; ++i) { code.push_back(NOP_L); code.push_back(NOP_U); }
    code.push_back(NOP_L); code.push_back(NOP_U | (1u << 30));
    code.push_back(NOP_L); code.push_back(NOP_U);
    u32 cases = 0, wrong = 0, entered = 0, runs = 0;
    for (u32 at = 0; at < numbers.size(); at += 4)
        for (const bool region : {true, false})
        {
            std::array<u32, 128> vf{};
            vf[3] = 0x3f800000;
            std::copy_n(&numbers[at], 4, &vf[4]);
            const u64 before = mvu_aot::EntryCount();
            EmuConfig.Cpu.Recompiler.EnableVUAot = region;
            const Snapshot out = RunVU(1, true, code, 0x80, 0, 4096, false, nullptr, vf.data());
            if (region) { ++runs; entered += mvu_aot::EntryCount() > before; }
            for (u32 k = 0; k < 4; ++k)
                for (u32 l = 0; l < 5; ++l)
                {
                    const u32 lane = l < 4 ? l : 1, got = out.regs.VF[l < 4 ? 2 + k : 6 + k].UL[lane], want = Integer(vf[4 + lane], kFractions[k]);
                    ++cases;
                    if (got != want && wrong++ < 8)
                        std::printf("FTOI%d of %08x %s: %08x expected %08x\n", kFractions[k], vf[4 + lane], region ? "region" : "microVU", got, want);
                }
        }
    std::printf("FTOI cases=%u wrong=%u in a region=%u of %u\n", cases, wrong, entered, runs);
    Check(wrong == 0, "FTOI of the region and of microVU is the model's");
    Check(entered == runs, "every FTOI program runs in a region");
}
} // namespace vuaotclip

void RunVuAotClipTests()
{
    using namespace vuaotclip;
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU clip test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    mvu_aot::ForceSynchronous(true);
    mvu_aot::CountEntries(true);
    static constexpr u32 kSizes[] = {0, 1, 0x00400000, 0x007fffff, 0x00800000, 0x00800001, 0x3f7fffff, 0x3f800000, 0x3f800001, 0x42c80000,
        0x7f7fffff, 0x7f800000, 0x7f800001, 0x7fc00000, 0x7fffffff};
    std::vector<u32> numbers;
    for (const u32 size : kSizes)
        for (const u32 sign : {0u, 0x80000000u})
            numbers.push_back(size | sign);
    const u32 n = static_cast<u32>(numbers.size());
    // VF1-VF4 the points, VF5-VF8 the sizes; CLIPw.xyz VF(1+i), VF(5+i)w
    const auto clip = [](u32 fs, u32 ft) { return (14u << 21) | (ft << 16) | (fs << 11) | 0x1ffu; };
    u32 cases = 0, wrong = 0, entered = 0, seesDenormals = 0;
    for (u32 count = 1; count <= 4; count += 3)
    {
        std::vector<u32> code;
        for (u32 i = 0; i < count; ++i) { code.push_back(NOP_L); code.push_back(clip(1 + i, 5 + i)); }
        for (u32 i = 0; i < 4; ++i) { code.push_back(NOP_L); code.push_back(NOP_U); }
        code.push_back((0x1cu << 25) | (1u << 16)); code.push_back(NOP_U | (1u << 30)); // FCGET VI1
        code.push_back(NOP_L); code.push_back(NOP_U);
        for (u32 w = 0; w < n; ++w)
            for (u32 at = 0; at < n; at += 3 * count)
            {
                std::array<u32, 128> vf{};
                vf[3] = 0x3f800000;
                u32 expected = 0, simple = 0;
                for (u32 i = 0; i < count; ++i)
                {
                    u32* const fs = &vf[(1 + i) * 4];
                    u32* const ft = &vf[(5 + i) * 4];
                    for (u32 l = 0; l < 3; ++l) fs[l] = numbers[(at + i * 3 + l) % n];
                    fs[3] = numbers[(at + i) % n];
                    for (u32 l = 0; l < 3; ++l) ft[l] = numbers[(w + 7 * l + 1) % n];
                    ft[3] = numbers[(w + 5 * i) % n];
                    expected = (expected << 6) | Outside(fs, ft[3], false);
                    simple = (simple << 6) | Outside(fs, ft[3], true);
                }
                const u64 before = mvu_aot::EntryCount();
                EmuConfig.Cpu.Recompiler.EnableVUAot = true;
                const Snapshot region = RunVU(1, true, code, 0x80, 0, 4096, false, nullptr, vf.data());
                entered += mvu_aot::EntryCount() > before;
                EmuConfig.Cpu.Recompiler.EnableVUAot = false;
                const Snapshot ordinary = RunVU(1, true, code, 0x80, 0, 4096, false, nullptr, vf.data());
                ++cases;
                seesDenormals += simple != expected;
                const u32 got = region.regs.micro_clipflags[0], old = ordinary.regs.micro_clipflags[0];
                if (got != expected || old != expected || region.regs.VI[1].UL != (expected & 0xfff) || ordinary.regs.VI[1].UL != (expected & 0xfff))
                    if (wrong++ < 8)
                        std::printf("CLIP count %u w %08x point %08x %08x %08x: region %06x microVU %06x expected %06x VI1 %x %x\n", count, vf[5 * 4 + 3],
                            vf[4], vf[5], vf[6], got, old, expected, region.regs.VI[1].UL, ordinary.regs.VI[1].UL);
            }
    }
    std::printf("CLIP cases=%u wrong=%u in a region=%u where a denormal decides=%u\n", cases, wrong, entered, seesDenormals);
    Check(wrong == 0, "CLIP of the region and of microVU is the model's");
    Check(entered == cases, "every CLIP program runs in a region");
    Check(seesDenormals > 10, "the numbers tell a compare without the denormals");
    Conversions(numbers);
    CpuMicroVU1.Reset();
    mvu_aot::CountEntries(false);
    mvu_aot::ForceSynchronous(false);
}
