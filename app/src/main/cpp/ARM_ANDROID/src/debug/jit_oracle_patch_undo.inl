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

static bool PatchUndoNothingTargeted(Patch::patch_cpu_type, u32, u32) { return false; }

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
        const auto keep_600 = [](patch_cpu_type cpu, u32 a, u32 size) { return cpu == CPU_EE && a <= 0x600 && 0x600 < a + size; };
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
