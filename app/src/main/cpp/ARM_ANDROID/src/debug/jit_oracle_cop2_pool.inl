// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite cop2-pool: long COP2 macro blocks that keep most of the 32 VF registers live, mixed with FPU, MMI, GPR transfers and
// memory, JIT against interpreter, with vuFlagHack off and on. Covers the VF registers sharing the EE's whole vector pool.
// Included from jit_oracle.cpp's anonymous namespace after jit_oracle_x86_parity.inl.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace cop2pool
{
using x86p::Rng;

// Magnitudes are tracked as log2 bounds so that no program reaches infinity or NaN, where the interpreter and microVU clamp differently.
struct Bounds
{
    int vf[32];
    int acc = -200;
    int q = 1;
    int slot[16];
    int gpr[8];
};
constexpr int kReload = 40;

static u32 seedFloat(Rng& r)
{
    return (r.below(2) << 31) | ((126u + r.below(3)) << 23) | (r.next() & 0x7fffffu);
}
static u32 macro(u32 word) { return (0x12u << 26) | (1u << 25) | (word & 0x1ffffffu); }
static u32 transfer(u32 rs, u32 rt, u32 rd) { return (0x12u << 26) | (rs << 21) | (rt << 16) | (rd << 11); }
static u32 fpu(u32 fs, u32 ft, u32 fd, u32 fn) { return (0x11u << 26) | (0x10u << 21) | (ft << 16) | (fs << 11) | (fd << 6) | fn; }

// VF1 holds non-zero divisors and is never written. GPR 4 is the scratch base, 8-15 carry vectors, 16-23 integers.
// Every flag read inside a block is folded into GPR 28 (status) and 29 (MAC, clip), because later reads reuse the target.
static void readFlag(std::vector<u32>& p, u32 flag, u32 status_mask)
{
    p.push_back(transfer(2, 25 + flag, 16 + flag)); // CFC2
    if (flag == 0)
        p.push_back(MipsI(0x0c, 25, 25, status_mask)); // ANDI
    p.push_back(MipsR(0, flag ? 29 : 28, flag ? 29 : 28, 1, 0x00));       // SLL accumulator, 1
    p.push_back(MipsR(flag ? 29 : 28, 25 + flag, flag ? 29 : 28, 0, 0x26)); // XOR
}

static std::vector<u32> makeProgram(Rng& r, u32 length, bool read_flags, u32 status_mask, bool flag_hack)
{
    Bounds b;
    std::fill(std::begin(b.vf), std::end(b.vf), 2);
    std::fill(std::begin(b.slot), std::end(b.slot), 999);
    std::fill(std::begin(b.gpr), std::end(b.gpr), 2);
    std::vector<const x86p::UOp*> ops;
    for (const x86p::UOp& op : x86p::upperOps())
        // OPMULA/OPMSUB: the interpreter derives a MAC W bit from the unwritten lane, the x86 recompiler does not.
        if (op.kind != x86p::K_FTOI && op.kind != x86p::K_ITOF && op.kind != x86p::K_OPMULA && op.kind != x86p::K_OPMSUB)
            ops.push_back(&op);

    std::vector<u32> p;
    p.push_back(transfer(6, 24, 21)); // CTC2 I <- 1.5f
    for (u32 v = 0; v < 4; ++v)       // known contents for the first loads
    {
        p.push_back(MipsI(0x3e, 4, 2 + v, v * 16));
        b.slot[v] = 2;
    }
    // With vuFlagHack only the last status writer before a read is evaluated, so after a divide the Z/S bits of the FMAC
    // before it are gone, as in the x86 recompiler. An FMAC goes in between to keep the comparison exact.
    bool after_divide = false;
    const auto read_flag = [&](u32 flag) {
        if (flag == 0 && flag_hack && after_divide)
        {
            p.push_back(macro((0xfu << 21) | (1u << 16) | (2u << 11) | (2u << 6) | 0x28u)); // VADD VF2, VF2, VF1
            b.vf[2] = std::max(b.vf[2], 2) + 1;
            after_divide = false;
        }
        readFlag(p, flag, status_mask);
    };
    u32 next_live = 2;
    while (p.size() < length)
    {
        const u32 what = r.below(100);
        // Destinations walk over all registers so that many stay live, with a random one now and then.
        const u32 fd = r.below(4) ? 2 + (next_live++ % 30) : 2 + r.below(30);
        const u32 fs = r.below(32), ft = r.below(32);
        if (what < 58)
        {
            const x86p::UOp& op = *ops[r.below(static_cast<u32>(ops.size()))];
            const u32 mask = op.kind == x86p::K_CLIP ? 0xe :
                             r.below(2) ? 0xf : 1 + r.below(15);
            const int second = op.form == x86p::F_Q ? b.q : op.form == x86p::F_I ? 1 : b.vf[ft];
            int out;
            switch (op.fam)
            {
                case x86p::FAM_MUL: out = b.vf[fs] + second; break;
                case x86p::FAM_MADD:
                case x86p::FAM_MSUB: out = std::max(b.acc, b.vf[fs] + second) + 1; break;
                default: out = std::max(b.vf[fs], second) + 1; break;
            }
            if (op.kind == x86p::K_CLIP || op.kind == x86p::K_ABS)
                out = std::max(b.vf[fs], b.vf[ft]);
            if (out > kReload)
            {
                p.push_back(transfer(5, 8, fd)); // QMTC2 of a vector that is never written
                b.vf[fd] = 2;
                continue;
            }
            // ABS and CLIP have their operands in FT and FS and no FD field.
            const u32 abs_ft = op.kind == x86p::K_ABS ? fd : ft;
            p.push_back(macro(x86p::encodeUpper(op, mask, fs, op.form == x86p::F_Q || op.form == x86p::F_I ? 0 : abs_ft, fd)));
            if (op.fam != x86p::FAM_MAX && op.fam != x86p::FAM_MINI && op.kind != x86p::K_CLIP && op.kind != x86p::K_ABS)
                after_divide = false;
            if (op.acc)
                b.acc = std::max(b.acc, out);
            else if (op.kind != x86p::K_CLIP)
                b.vf[fd] = std::max(b.vf[fd], out);
        }
        else if (what < 64)
        {
            // VDIV Q = VFfs.fsf / VF1.ftf, or VSQRT of VF1
            const u32 lane = r.below(4), from = r.below(4);
            after_divide = true;
            if (r.below(3))
            {
                if (b.vf[fs] + 2 > kReload)
                    continue;
                p.push_back(macro((lane << 23) | (from << 21) | (1u << 16) | (fs << 11) | (0x0eu << 6) | 0x3cu));
                b.q = b.vf[fs] + 2;
            }
            else
            {
                p.push_back(macro((lane << 23) | (1u << 16) | (0x0eu << 6) | 0x3du));
                b.q = 2;
            }
        }
        else if (what < 68)
        {
            // VMOVE / VMR32 VFft, VFfs
            p.push_back(macro((0xfu << 21) | (fd << 16) | (fs << 11) | (0x0cu << 6) | (r.below(2) ? 0x3cu : 0x3du)));
            b.vf[fd] = b.vf[fs];
        }
        else if (what < 78)
        {
            const u32 slot = r.below(16);
            if (b.slot[slot] == 999 || r.below(2))
            {
                p.push_back(MipsI(0x3e, 4, fs, slot * 16)); // SQC2
                b.slot[slot] = b.vf[fs];
            }
            else
            {
                p.push_back(MipsI(0x36, 4, fd, slot * 16)); // LQC2
                b.vf[fd] = b.slot[slot];
            }
        }
        else if (what < 84)
        {
            const u32 g = 1 + r.below(7);
            if (r.below(2))
            {
                p.push_back(transfer(5, 8 + g, fd)); // QMTC2
                b.vf[fd] = b.gpr[g];
            }
            else
            {
                p.push_back(transfer(1, 8 + g, fs)); // QMFC2
                b.gpr[g] = b.vf[fs];
            }
        }
        else if (what < 91)
            p.push_back(fpu(r.below(16), r.below(16), 16 + r.below(16), r.below(2) ? 0x00 : 0x02)); // ADD.S / MUL.S
        else if (what < 97)
            p.push_back(Mmi(0x08, 0, 16 + r.below(8), 16 + r.below(8), 16 + r.below(8))); // PADDW
        else if (read_flags)
            read_flag(r.below(3));
    }
    for (u32 f = 0; f < 3; ++f)
        read_flag(f);
    return p;
}
} // namespace cop2pool

static void Cop2PoolTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const bool saved_flag_hack = EmuConfig.Speedhacks.vuFlagHack;
    ScopedGuard restore([&]() {
        EmuConfig.Speedhacks.vuFlagHack = saved_flag_hack;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });
    x86p::configure(1, 0);

    const u32 programs = x86p::envKnob("COP2_POOL_N", 150);
    for (const bool flag_hack : {false, true})
        for (const bool read_flags : {false, true})
        {
            EmuConfig.Speedhacks.vuFlagHack = flag_hack;
            g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
            // Like the x86 recompiler, the JIT keeps the current I and D bits until the next divide, and with vuFlagHack it
            // drops sticky Z/S/U/O bits nobody has cleared yet. The interpreter does neither, so those bits are left out here;
            // the state hash below still covers them when two builds are compared.
            const u32 status_mask = flag_hack ? 0xc0fu : 0xfcfu;
            u32 bad = 0;
            u64 hash = 0xcbf29ce484222325ull;
            const auto mix = [&hash](const void* data, size_t size) {
                for (size_t i = 0; i < size; ++i)
                    hash = (hash ^ static_cast<const u8*>(data)[i]) * 0x100000001b3ull;
            };
            for (u32 n = 0; n < programs; ++n)
            {
                x86p::Rng rng(0xc0b20000ull + n * 7919ull + (read_flags ? 1 : 0));
                GPR_reg gpr[32]{};
                u32 fpr[32]{}, vf[128]{};
                gpr[4].UD[0] = EE_TEST_SCRATCH;
                for (u32 g = 8; g < 16; ++g)
                    for (u32 l = 0; l < 4; ++l)
                        gpr[g].UL[l] = cop2pool::seedFloat(rng);
                for (u32 g = 16; g < 24; ++g)
                    for (u32 l = 0; l < 4; ++l)
                        gpr[g].UL[l] = rng.next();
                gpr[24].UL[0] = 0x3fc00000u;
                for (u32& f : fpr)
                    f = cop2pool::seedFloat(rng);
                for (u32 v = 4; v < 128; ++v)
                    vf[v] = cop2pool::seedFloat(rng);
                vf[3] = 0x3f800000u;

                const std::vector<u32> code = cop2pool::makeProgram(rng, 40 + rng.below(70), read_flags, status_mask, flag_hack);
                const EESnapshot ref = RunEEProgram(false, code, false, nullptr, nullptr, gpr, fpr, nullptr, vf);
                const EESnapshot jit = RunEEProgram(true, code, false, nullptr, nullptr, gpr, fpr, nullptr, vf);
                std::vector<x86p::EeDiffD> diffs;
                x86p::eeStateDiff(ref, jit, diffs, true, 0);
                std::erase_if(diffs, [status_mask](const x86p::EeDiffD& d) {
                    // CFC2 leaves the upper half of its target different in the two engines; see cfc2TargetMask.
                    if (d.f == "GPR25" || d.f == "GPR26" || d.f == "GPR27" || d.f == "GPR28" || d.f == "GPR29")
                        return static_cast<u32>(d.a) == static_cast<u32>(d.b);
                    return d.f == "VI16" && ((d.a ^ d.b) & status_mask) == 0;
                });
                mix(jit.gpr, sizeof(jit.gpr));
                mix(jit.fpr, sizeof(jit.fpr));
                mix(jit.scratch, sizeof(jit.scratch));
                mix(&VU0.VF, sizeof(VU0.VF));
                mix(&VU0.ACC, sizeof(VU0.ACC));
                mix(&VU0.VI, sizeof(VU0.VI));
                for (u32 f = 0; f < 32; ++f)
                    if (ref.fpr[f] != jit.fpr[f])
                        diffs.push_back({"FPR" + std::to_string(f), ref.fpr[f], jit.fpr[f]});
                if (diffs.empty())
                    continue;
                if (++bad <= 3)
                {
                    for (const x86p::EeDiffD& d : diffs)
                        std::printf("DIFF cop2-pool n=%u hack=%d %s interp=%llx jit=%llx\n", n, flag_hack ? 1 : 0, d.f.c_str(),
                            static_cast<unsigned long long>(d.a), static_cast<unsigned long long>(d.b));
                    std::printf("  code %s\n", x86p::eeProgHex(code).c_str());
                }
            }
            char label[128];
            std::snprintf(label, sizeof(label), "cop2-pool %u programs, vuFlagHack=%d, flags read inside=%d (%u differ)", programs,
                flag_hack ? 1 : 0, read_flags ? 1 : 0, bad);
            Check(bad == 0, label);
            std::printf("HASH cop2-pool hack=%d reads=%d %016llx\n", flag_hack ? 1 : 0, read_flags ? 1 : 0, static_cast<unsigned long long>(hash));
        }
    std::fflush(stdout);

    // The allocator hands COP2 every register but the pinned constants and Q, each once.
    {
        _initXMMregs();
        u32 seen = 0;
        bool ok = true;
        for (int vf = 1; vf <= 26; ++vf)
        {
            const int reg = _allocVFtoXMMreg(vf, MODE_WRITE); // emits no code
            ok &= reg >= 0 && reg < static_cast<int>(EE_XMM_COUNT) && reg != 8 && reg != 9 && reg != 15 && !(seen & (1u << reg));
            if (reg >= 0)
                seen |= 1u << reg;
        }
        Check(ok, "cop2-pool 26 VF registers live at once, none in Q8, Q9 or Q15");
        _initXMMregs();
    }
}
#endif
