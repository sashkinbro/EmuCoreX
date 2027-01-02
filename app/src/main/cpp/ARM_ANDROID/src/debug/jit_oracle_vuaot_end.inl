// SPDX-License-Identifier: GPL-3.0+
// The end of a VU1 program as a region writes it, against microVU's own: every instance of the flags, of Q and P,
// the state of the pipeline kept and cleared, with the thread of VU1 and without. And the status word by itself.
namespace vuend
{
struct Input
{
    u32 status[4], pq[4];
};
struct Output
{
    VURegs regs;
    u32 vpuStat;
    u8 state[96];
    u64 ends;
    bool operator==(const Output& other) const
    {
        return !std::memcmp(&regs, &other.regs, sizeof(regs)) && vpuStat == other.vpuStat && ends == other.ends &&
            !std::memcmp(state, other.state, sizeof(state));
    }
};
using Kernel = void (*)(const Input*);

// The registers of a region: x19 VU1, x24 the MAC words, w20..w23 the status, v28 Q and P.
Kernel Build(const vuaot::ir::EndInfo& end, bool region, int mutation, u32* bytes)
{
    using namespace oak::util;
    oakSetAsmPtr(SysMemory::GetEERec() + 0x2000000, 0x10000);
    oakStartBlock();
    const u8* const leave = oakGetCurrentCodePointer();
    for (int i = 0; i < 6; ++i)
        oakAsm->LDP(oak::XReg(19 + i * 2), oak::XReg(20 + i * 2), SP, oak::SOffset<10, 3>(i * 16));
    for (int i = 0; i < 4; ++i)
        oakAsm->LDP(oak::DReg(8 + i * 2), oak::DReg(9 + i * 2), SP, oak::SOffset<10, 3>(96 + i * 16));
    oakAsm->ADD(SP, SP, 160);
    oakAsm->RET();
    u8* const entry = oakGetCurrentCodePointer();
    oakAsm->SUB(SP, SP, 160);
    for (int i = 0; i < 6; ++i)
        oakAsm->STP(oak::XReg(19 + i * 2), oak::XReg(20 + i * 2), SP, oak::SOffset<10, 3>(i * 16));
    for (int i = 0; i < 4; ++i)
        oakAsm->STP(oak::DReg(8 + i * 2), oak::DReg(9 + i * 2), SP, oak::SOffset<10, 3>(96 + i * 16));
    oakMoveAddressToReg(X19, &VU1);
    oakMoveAddressToReg(X24, mvu_aot::EndWordsForTest().mac);
    oakAsm->LDP(W20, W21, X0, oak::SOffset<9, 2>(0));
    oakAsm->LDP(W22, W23, X0, oak::SOffset<9, 2>(8));
    oakAsm->LDR(Q28, X0, oak::POffset<16, 4>(16));
    *bytes = mvu_aot::EmitEndForTest(end, region, mutation, leave);
    oakEndBlock();
    return reinterpret_cast<Kernel>(entry);
}

Output Play(Kernel kernel, u32 seed, const Input* given = nullptr)
{
    std::mt19937 random(seed);
    const mvu_aot::EndWords words = mvu_aot::EndWordsForTest();
    Input input;
    for (u32& w : input.status)
        w = random() & 0x03cfffffu; // (the bits a denormalized word has)
    for (u32& w : input.pq)
        w = random();
    if (given)
        input = *given;
    std::memset(&VU1, 0, sizeof(VU1));
    VU1.VI[REG_TPC].UL = VU1.pending_q = VU1.pending_p = random();
    VU0.VI[REG_VPU_STAT].UL = random();
    for (int i = 0; i < 4; ++i)
    {
        words.mac[i] = random() & 0xffff; // (microVU keeps nothing above)
        words.clip[i] = random() & 0xffffff;
    }
    std::memset(words.state, 0xa5, words.stateSize);
    *words.cleared = random() & 1;
    vu1Thread.m_ato_ends.store(seed, std::memory_order_relaxed);
    kernel(&input);
    Output out;
    std::memcpy(&out.regs, &VU1, sizeof(VU1));
    out.vpuStat = VU0.VI[REG_VPU_STAT].UL;
    std::memcpy(out.state, words.state, sizeof(out.state));
    out.ends = vu1Thread.m_ato_ends.load(std::memory_order_relaxed);
    return out;
}

// How many of the ends differ. A broken one stops at the first.
u32 Run(bool thread, int mutation, u32* most, u32* mostOld)
{
    EmuConfig.Speedhacks.vuThread = thread;
    u32 wrong = 0;
    for (int which = 0; which < 256 && !(mutation && wrong); ++which)
    {
        vuaot::ir::EndInfo end;
        end.valid = true;
        end.fS = which & 3;
        end.fM = which >> 2 & 3;
        end.fC = which >> 4 & 3;
        end.qInst = which >> 6 & 1;
        end.pInst = which >> 7;
        end.tpc = (which * 8 * 77) & 0x3ff8;
        Output want[4];
        u32 bytes;
        Kernel kernel = Build(end, false, 0, &bytes);
        *mostOld = std::max(*mostOld, bytes);
        for (u32 i = 0; i < 4; ++i)
            want[i] = Play(kernel, which * 4 + i + 1);
        kernel = Build(end, true, mutation, &bytes);
        *most = std::max(*most, bytes);
        for (u32 i = 0; i < 4; ++i)
        {
            if (Play(kernel, which * 4 + i + 1) == want[i])
                continue;
            if (!wrong++ && !mutation)
                std::printf("WRONG end S%d M%d C%d Q%d P%d of input %u, thread %d\n", end.fS, end.fM, end.fC, end.qInst, end.pInst, i, thread);
        }
    }
    return wrong;
}

// The status word: every value of the four groups, with each of the bits above.
u32 WrongWords()
{
    vuaot::ir::EndInfo end;
    end.valid = true;
    end.fS = 2;
    u32 bytes, wrong = 0;
    const Kernel kernel = Build(end, true, 0, &bytes);
    const mvu_aot::EndWords words = mvu_aot::EndWordsForTest();
    *words.cleared = 1;
    for (u32 high = 0; high <= 10; ++high)
    {
        const u32 above = (high == 10 ? 0x3cfu : (1u << high) & 0x3cf) << 16;
        for (u32 low = 0; low < 0x10000; ++low)
        {
            Input input = {};
            input.status[2] = above | low;
            input.status[0] = input.status[1] = input.status[3] = ~(above | low);
            kernel(&input);
            const u32 want = (low & 0x0f00 ? 1 : 0) | (low & 0xf000 ? 2 : 0) | (low & 0x000f ? 0x40 : 0) | (low & 0x00f0 ? 0x80 : 0) | above >> 14;
            if (VU1.VI[REG_STATUS_FLAG].UL != want && !wrong++)
                std::printf("WRONG status %08x: %08x, should be %08x\n", above | low, VU1.VI[REG_STATUS_FLAG].UL, want);
        }
    }
    return wrong;
}
} // namespace vuend

void RunVuEndTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU end test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    for (const bool thread : {true, false})
    {
        u32 bytes = 0, old = 0;
        const u32 wrong = vuend::Run(thread, 0, &bytes, &old);
        std::printf("VUEND thread=%d wrong=%u of 1024, %u instructions, microVU's %u\n", thread, wrong, bytes / 4, old / 4);
        Check(wrong == 0, thread ? "a region's end of a program leaves what microVU's does, with the thread of VU1"
                                 : "a region's end of a program leaves what microVU's does, without the thread of VU1");
        Check(bytes <= old * 2 / 3, "and is a good deal shorter");
        for (int mutation = 1; mutation <= (thread ? 7 : 6); ++mutation)
        {
            u32 a = 0, b = 0;
            const bool seen = vuend::Run(thread, mutation, &a, &b) != 0;
            if (!seen) std::printf("VUEND broken rule %d not noticed\n", mutation);
            Check(seen, "the comparison notices a broken end");
        }
    }
    const u32 words = vuend::WrongWords();
    std::printf("VUEND status words wrong=%u of %u\n", words, 11 * 0x10000);
    Check(words == 0, "every status word is made the architectural one");
    // N-4: 0xFFFFFFFF must not collide with the empty memo slot key (0).
    {
        const vuaot::UpperInst u1 = vuaot::DecodeUpper(0xFFFFFFFFu);
        const vuaot::UpperInst u2 = vuaot::DecodeUpper(0xFFFFFFFFu);
        const vuaot::LowerInst l1 = vuaot::DecodeLower(0xFFFFFFFFu);
        const vuaot::LowerInst l2 = vuaot::DecodeLower(0xFFFFFFFFu);
        Check(u1.word == 0xFFFFFFFFu && u2.word == 0xFFFFFFFFu && u1.op == u2.op,
            "N-4 VuAotDecode upper 0xFFFFFFFF does not collide with empty slot");
        Check(l1.word == 0xFFFFFFFFu && l2.word == 0xFFFFFFFFu && l1.op == l2.op,
            "N-4 VuAotDecode lower 0xFFFFFFFF does not collide with empty slot");
    }
    EmuConfig.Speedhacks.vuThread = false;
    CpuMicroVU1.Reset();
}
