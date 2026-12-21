// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Patch undo journal oracle: turning a patch off (widescreen, no-interlacing, any game patch)
// puts back the bytes it overwrote, without a game restart. Covers Patch::UndoJournal,
// Patch::JournalingMemory and the real Patch::ApplyPatches path, on a fake guest memory.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

#include "Patch.h"

namespace
{
// Guest memory as a plain array: [0, size) valid, anything else invalid (like unmapped pages).
class PatchUndoFakeMemory final : public MemoryInterface
{
public:
    explicit PatchUndoFakeMemory(u32 size) : bytes(size, 0) {}

    std::vector<u8> bytes;
    u32 writes = 0;

    bool Valid(u32 address, u32 size) const { return u64(address) + size <= bytes.size(); }

    template <typename T>
    T ReadT(u32 address, bool* valid)
    {
        T value{};
        const bool ok = Valid(address, sizeof(T));
        if (ok)
            std::memcpy(&value, &bytes[address], sizeof(T));
        if (valid)
            *valid = ok;
        return value;
    }

    template <typename T>
    bool WriteT(u32 address, T value)
    {
        if (!Valid(address, sizeof(T)))
            return false;
        std::memcpy(&bytes[address], &value, sizeof(T));
        writes++;
        return true;
    }

    u8 Read8(u32 a, bool* v = nullptr) override { return ReadT<u8>(a, v); }
    u16 Read16(u32 a, bool* v = nullptr) override { return ReadT<u16>(a, v); }
    u32 Read32(u32 a, bool* v = nullptr) override { return ReadT<u32>(a, v); }
    u64 Read64(u32 a, bool* v = nullptr) override { return ReadT<u64>(a, v); }
    u128 Read128(u32 a, bool* v = nullptr) override { return ReadT<u128>(a, v); }
    bool ReadBytes(u32 a, void* dest, u32 size) override
    {
        if (!Valid(a, size))
            return false;
        std::memcpy(dest, &bytes[a], size);
        return true;
    }
    bool Write8(u32 a, u8 v) override { return WriteT(a, v); }
    bool Write16(u32 a, u16 v) override { return WriteT(a, v); }
    bool Write32(u32 a, u32 v) override { return WriteT(a, v); }
    bool Write64(u32 a, u64 v) override { return WriteT(a, v); }
    bool Write128(u32 a, u128 v) override { return WriteT(a, v); }
    bool WriteBytes(u32 a, const void* src, u32 size) override
    {
        if (!Valid(a, size))
            return false;
        std::memcpy(&bytes[a], src, size);
        writes++;
        return true;
    }
    bool CompareBytes(u32 a, const void* src, u32 size) override
    {
        return Valid(a, size) && std::memcmp(&bytes[a], src, size) == 0;
    }
};

static bool PatchUndoNothingTargeted(Patch::patch_cpu_type, u32, u32, u64) { return false; }

static Patch::PatchCommand PatchUndoCommand(Patch::patch_place_type place, Patch::patch_cpu_type cpu, u32 address,
    Patch::patch_data_type type, u64 data)
{
    Patch::PatchCommand command;
    command.placetopatch = place;
    command.cpu = cpu;
    command.addr = address;
    command.type = type;
    command.data = data;
    return command;
}

static void RunPatchUndoTests()
{
    using namespace Patch;

    // 1. A word patch is undone: the game's own word comes back.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        ee.Write32(0x100, 0x11111111);
        JournalingMemory j(ee, journal, CPU_EE);
        j.IdempotentWrite32(0x100, 0x22222222);
        Check(ee.Read32(0x100) == 0x22222222 && journal.Size() == 1, "patch-undo word write is journalled");
        const u32 n = journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(n == 1 && ee.Read32(0x100) == 0x11111111 && journal.Size() == 0,
            "patch-undo turning the patch off puts the game's word back");
    }

    // 2. Re-applying every vsync does not overwrite the remembered original with the patch value.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        ee.Write32(0x200, 0xAAAA0000);
        JournalingMemory j(ee, journal, CPU_EE);
        for (int vsync = 0; vsync < 60; vsync++)
            j.IdempotentWrite32(0x200, 0xBBBB0000);
        Check(ee.writes == 2, "patch-undo idempotent re-apply writes once");
        journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(ee.Read32(0x200) == 0xAAAA0000, "patch-undo 60 vsyncs later the original still comes back");
    }

    // 3. The game wrote something else there since: leave it alone.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        ee.Write32(0x300, 0x01010101);
        JournalingMemory j(ee, journal, CPU_EE);
        j.IdempotentWrite32(0x300, 0x02020202);
        ee.Write32(0x300, 0x03030303); // the game, not the patch
        const u32 n = journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(n == 0 && ee.Read32(0x300) == 0x03030303 && journal.Size() == 0,
            "patch-undo a word the game changed afterwards is not touched");
    }

    // 4. The game reloads its code (overlay) and the patch writes over the new code: the new code
    //    is what comes back, not the code of the first overlay.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        ee.Write32(0x400, 0xC0DE0001);
        JournalingMemory j(ee, journal, CPU_EE);
        j.IdempotentWrite32(0x400, 0x0BAD0000);
        ee.Write32(0x400, 0xC0DE0002); // overlay load
        j.IdempotentWrite32(0x400, 0x0BAD0000); // next vsync
        journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(ee.Read32(0x400) == 0xC0DE0002, "patch-undo after an overlay reload the reloaded code comes back");
    }

    // 5. An address an active patch still writes is kept, and undone once that patch goes too.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        ee.Write32(0x500, 0x5);
        ee.Write32(0x600, 0x6);
        JournalingMemory j(ee, journal, CPU_EE);
        j.IdempotentWrite32(0x500, 0x55);
        j.IdempotentWrite32(0x600, 0x66);
        const auto keep_600 = [](patch_cpu_type cpu, u32 a, u32 size, u64) { return cpu == CPU_EE && a <= 0x600 && 0x600 < a + size; };
        const u32 n = journal.Revert(CPU_EE, keep_600, ee);
        Check(n == 1 && ee.Read32(0x500) == 0x5 && ee.Read32(0x600) == 0x66 && journal.Size() == 1,
            "patch-undo a word another active patch still writes stays patched");
        journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(ee.Read32(0x600) == 0x6 && journal.Size() == 0, "patch-undo it comes back once that patch is off too");
    }

    // 6. Every size, and a long `bytes` patch where some pieces already match.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        for (u32 i = 0; i < 0x100; i++)
            ee.bytes[0x700 + i] = static_cast<u8>(i);
        const std::vector<u8> before(ee.bytes.begin() + 0x700, ee.bytes.begin() + 0x800);
        JournalingMemory j(ee, journal, CPU_EE);
        j.IdempotentWrite8(0x700, 0xF0);
        j.IdempotentWrite16(0x702, 0xF1F1);
        j.IdempotentWrite64(0x708, 0xF2F2F2F2F2F2F2F2ull);
        u8 run[40];
        for (u32 i = 0; i < 40; i++)
            run[i] = (i >= 16 && i < 32) ? static_cast<u8>(0x20 + i) : 0xE0; // the middle piece already matches
        j.IdempotentWriteBytes(0x720, run, sizeof(run));
        Check(std::memcmp(&ee.bytes[0x720], run, sizeof(run)) == 0, "patch-undo bytes patch is written");
        Check(journal.Size() == 5, "patch-undo matching piece of a bytes patch is not journalled");
        journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(std::equal(before.begin(), before.end(), ee.bytes.begin() + 0x700),
            "patch-undo byte, short, double and bytes patches all come back");
    }

    // 7. EE and IOP are undone each on its own pass.
    {
        PatchUndoFakeMemory ee(0x1000), iop(0x1000);
        UndoJournal journal;
        ee.Write32(0x10, 0xE0);
        iop.Write32(0x10, 0x10);
        JournalingMemory jee(ee, journal, CPU_EE), jiop(iop, journal, CPU_IOP);
        jee.IdempotentWrite32(0x10, 0xE1);
        jiop.IdempotentWrite32(0x10, 0x11);
        journal.Revert(CPU_IOP, &PatchUndoNothingTargeted, iop);
        Check(iop.Read32(0x10) == 0x10 && ee.Read32(0x10) == 0xE1 && journal.Size() == 1,
            "patch-undo the IOP pass undoes only IOP writes");
        journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        Check(ee.Read32(0x10) == 0xE0 && journal.Size() == 0, "patch-undo the EE pass undoes the EE write");
    }

    // 8. A write the memory refuses is not remembered.
    {
        PatchUndoFakeMemory ee(0x100);
        UndoJournal journal;
        JournalingMemory j(ee, journal, CPU_EE);
        j.Write32(0x1000, 0x1234);
        Check(journal.Size() == 0, "patch-undo a refused write is not journalled");
    }

    // 9. Through the real ApplyPatches/ApplyPatch: pnach word, beword and bytes lines are
    //    journalled and undone; the extended code path still writes.
    {
        PatchUndoFakeMemory ee(0x2000), iop(0x2000);
        UndoJournal journal;
        ee.Write32(0x800, 0x0C000001);
        ee.Write32(0x804, 0x0C000002);
        iop.Write16(0x40, 0x4444);
        PatchCommand commands[] = {
            PatchUndoCommand(PPT_CONTINUOUSLY, CPU_EE, 0x800, WORD_T, 0x3C013F40),
            PatchUndoCommand(PPT_CONTINUOUSLY, CPU_EE, 0x804, WORD_BE_T, 0x01020304),
            PatchUndoCommand(PPT_CONTINUOUSLY, CPU_IOP, 0x40, SHORT_T, 0x9999),
        };
        std::vector<const PatchCommand*> list{nullptr};
        for (PatchCommand& c : commands)
            list.push_back(&c);
        JournalingMemory jee(ee, journal, CPU_EE), jiop(iop, journal, CPU_IOP);
        for (int vsync = 0; vsync < 3; vsync++)
            ApplyPatches(list, PPT_CONTINUOUSLY, jee, jiop);
        Check(ee.Read32(0x800) == 0x3C013F40 && ee.Read32(0x804) == 0x04030201 && iop.Read16(0x40) == 0x9999,
            "patch-undo ApplyPatches writes the lines");
        Check(journal.Size() == 3, "patch-undo ApplyPatches journals each line once");
        journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
        journal.Revert(CPU_IOP, &PatchUndoNothingTargeted, iop);
        Check(ee.Read32(0x800) == 0x0C000001 && ee.Read32(0x804) == 0x0C000002 && iop.Read16(0x40) == 0x4444,
            "patch-undo turning the lines off restores EE and IOP memory");
    }

    // 9b. Extended codes: while a patch stays on, turning another one off must not undo any of its
    //     writes, however far from the address in its first line they are. Turned off, all come back.
    {
        struct Line
        {
            u32 addr;
            u32 data;
        };
        struct Case
        {
            const char* name;
            std::vector<Line> lines;
            size_t writes; // journal entries the code makes
        };
        const Case cases[] = {
            {"0 byte", {{0x00000401, 0x5A}}, 1},
            {"1 short", {{0x10000402, 0x5A5A}}, 1},
            {"2 word", {{0x20000404, 0x5A5A5A5A}}, 1},
            {"300 byte increment", {{0x30000005, 0x00000501}}, 1},
            {"301 byte decrement", {{0x30100005, 0x00000501}}, 1},
            {"302 short increment", {{0x30200005, 0x00000502}}, 1},
            {"303 short decrement", {{0x30300005, 0x00000502}}, 1},
            {"304 word increment", {{0x30400000, 0x00000504}, {0x00012345, 0}}, 1},
            {"305 word decrement", {{0x30500000, 0x00000504}, {0x00012345, 0}}, 1},
            {"4 word run", {{0x40000400, 0x00100002}, {0x5A000000, 1}}, 16},
            {"4 single word, no step", {{0x40000400, 0x00010000}, {0x5A000000, 0}}, 1},
            {"5 copy", {{0x50000201, 0x00000030}, {0x00000600, 0}}, 0x30},
            {"6 pointer", {{0x60000100, 0x5A}, {0x00020001, 0x20}}, 1},
            {"6 pointer to pointer", {{0x60000100, 0x5A5A}, {0x00010002, 0x40}, {0x00000008, 0}}, 1},
            {"70 or", {{0x70000410, 0x00000041}}, 1},
            {"71 or short", {{0x70000410, 0x00104141}}, 1},
            {"72 and", {{0x70000410, 0x00200001}}, 1},
            {"73 and short", {{0x70000410, 0x00300101}}, 1},
            {"74 xor", {{0x70000410, 0x00400041}}, 1},
            {"75 xor short", {{0x70000410, 0x00504141}}, 1},
            {"D guarding a 4 run", {{0xD0000080, 0x02000007}, {0x40000400, 0x00080004}, {0x5A000000, 0}}, 8},
            {"E guarding a word", {{0xE0010007, 0x00000080}, {0x20000404, 0x5A5A5A5A}}, 1},
        };
        for (const Case& c : cases)
        {
            PatchUndoFakeMemory ee(0x1000), iop(0x100);
            for (u32 i = 0; i < ee.bytes.size(); i++)
                ee.bytes[i] = static_cast<u8>(i * 5 + 2);
            ee.Write32(0x080, 7);     // the D/E condition holds
            ee.Write32(0x100, 0x700); // pointer
            ee.Write32(0x740, 0x800); // second pointer
            const std::vector<u8> original = ee.bytes;

            std::vector<PatchCommand> commands;
            for (const Line& line : c.lines)
                commands.push_back(PatchUndoCommand(PPT_ONCE_ON_LOAD, CPU_EE, line.addr, EXTENDED_T, line.data));
            const PatchCommand other = PatchUndoCommand(PPT_ONCE_ON_LOAD, CPU_EE, 0xF00, WORD_T, 0x12345678);
            std::vector<const PatchCommand*> kept{nullptr};
            for (const PatchCommand& command : commands)
                kept.push_back(&command);
            std::vector<const PatchCommand*> both = kept;
            both.push_back(nullptr);
            both.push_back(&other);

            UndoJournal journal;
            JournalingMemory jee(ee, journal, CPU_EE), jiop(iop, journal, CPU_IOP);
            ApplyPatches(both, PPT_ONCE_ON_LOAD, jee, jiop);
            std::vector<u8> patched = ee.bytes;
            std::string label = std::string("patch-undo extended ") + c.name;
            Check(journal.Size() == c.writes + 1, (label + ": every write is journalled").c_str());

            // The game changes what the condition and the pointers read; the patch is still on.
            ee.Write32(0x080, 0);
            ee.Write32(0x100, 0x900);
            const auto still_on = [&](patch_cpu_type cpu, u32 address, u32 size, u64 origin) {
                return IsTargetedByPatches(kept, cpu, address, size, origin);
            };
            const u32 other_undone = journal.Revert(CPU_EE, still_on, ee);
            std::memcpy(&patched[0x080], &ee.bytes[0x080], 4);
            std::memcpy(&patched[0x100], &ee.bytes[0x100], 4);
            std::memcpy(&patched[0xF00], &original[0xF00], 4);
            Check(other_undone == 1 && ee.bytes == patched && journal.Size() == c.writes,
                (label + ": survives another patch being turned off").c_str());

            journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee);
            ee.Write32(0x080, 7);
            ee.Write32(0x100, 0x700);
            Check(ee.bytes == original, (label + ": is undone completely").c_str());
        }

        // Only what a code writes counts: not the lines that hold values, and not the gaps of a run.
        const PatchCommand run[] = {
            PatchUndoCommand(PPT_CONTINUOUSLY, CPU_EE, 0x40000400, EXTENDED_T, 0x00030004),
            PatchUndoCommand(PPT_CONTINUOUSLY, CPU_EE, 0x00000900, EXTENDED_T, 0),
            PatchUndoCommand(PPT_CONTINUOUSLY, CPU_EE, 0xD0000A00, EXTENDED_T, 0),
        };
        const std::vector<const PatchCommand*> list{nullptr, &run[0], &run[1], &run[2]};
        const auto targets = [&](u32 address, u32 size) { return IsTargetedByPatches(list, CPU_EE, address, size, 0); };
        Check(targets(0x400, 4) && targets(0x410, 1) && targets(0x423, 1) && targets(0x20000420, 4) &&
                targets(0x3FF, 2) && targets(0x404, 13),
            "patch-undo a 4 run targets each of its words");
        Check(!targets(0x404, 12) && !targets(0x424, 16) && !targets(0x430, 4) && !targets(0x900, 4) &&
                !targets(0xA00, 2) && !IsTargetedByPatches(list, CPU_IOP, 0x400, 4, 0),
            "patch-undo a 4 run targets nothing else");
    }

    // 10. Clear forgets everything (game shutdown): nothing is written afterwards.
    {
        PatchUndoFakeMemory ee(0x1000);
        UndoJournal journal;
        JournalingMemory j(ee, journal, CPU_EE);
        j.IdempotentWrite32(0x20, 0x77);
        journal.Clear();
        const u32 writes = ee.writes;
        Check(journal.Revert(CPU_EE, &PatchUndoNothingTargeted, ee) == 0 && ee.writes == writes,
            "patch-undo cleared journal writes nothing");
    }

    // 11. Patches turned off (no patch asks for a ratio any more) with the ratio on Auto: the
    //     16:9 a widescreen patch had set must go, or the picture stays stretched until a restart.
    {
        const AspectRatioType saved_ar = EmuConfig.GS.AspectRatio;
        const GSInterlaceMode saved_interlace = EmuConfig.GS.InterlaceMode;
        const float saved_custom = EmuConfig.CurrentCustomAspectRatio;
        EmuConfig.GS.AspectRatio = AspectRatioType::RAuto4_3_3_2;
        EmuConfig.CurrentCustomAspectRatio = 16.0f / 9.0f;
        const bool changed = ReloadPatchAffectingOptions();
        Check(EmuConfig.CurrentCustomAspectRatio == 0.f, "patch-undo patch ratio dropped once no patch asks for it");
        Check(changed, "patch-undo dropping the patch ratio reports a change (display is updated)");
        EmuConfig.GS.AspectRatio = saved_ar;
        EmuConfig.GS.InterlaceMode = saved_interlace;
        EmuConfig.CurrentCustomAspectRatio = saved_custom;
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
