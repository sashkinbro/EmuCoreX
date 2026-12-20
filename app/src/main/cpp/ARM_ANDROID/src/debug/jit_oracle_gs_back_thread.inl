// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 3D GS-5 oracle: GSDecideBackThread policy matrix, GSPlaceBackThread core selection,
// GSBackThreadReasonText coverage, and Pcsx2Config::GSOptions GSBackThreadMode int round-trip.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace
{
static void RunGsBackThreadTests()
{
    const GSHardwareDownloadMode all_modes[] = {
        GSHardwareDownloadMode::Enabled,
        GSHardwareDownloadMode::EnabledForceFull,
        GSHardwareDownloadMode::NoReadbacks,
        GSHardwareDownloadMode::Unsynchronized,
        GSHardwareDownloadMode::Disabled,
        GSHardwareDownloadMode::Asynchronous,
    };

    // 1. requested=false -> always off / Requested
    {
        bool ok = true;
        for (bool hw : {false, true})
            for (bool vk : {false, true})
                for (auto mode : all_modes)
                {
                    const auto d = GSDecideBackThread({false, hw, vk, mode});
                    if (d.on || d.reason != GSBackThreadReason::Requested)
                        ok = false;
                }
        Check(ok, "gs-back-thread requested=false always off");
    }

    // 2. requested=true, HW + Vulkan: on for all modes except Unsynchronized
    {
        bool ok = true;
        for (auto mode : all_modes)
        {
            const auto d = GSDecideBackThread({true, true, true, mode});
            if (mode == GSHardwareDownloadMode::Unsynchronized)
            {
                if (d.on || d.reason != GSBackThreadReason::LiveMemoryDownloads)
                    ok = false;
            }
            else
            {
                if (!d.on || d.reason != GSBackThreadReason::Requested)
                    ok = false;
            }
        }
        Check(ok, "gs-back-thread HW+Vulkan download mode policy");
    }

    // 3. requested=true, HW + OpenGL (vulkan=false): always off / BackendCannotQueue
    {
        bool ok = true;
        for (auto mode : all_modes)
        {
            const auto d = GSDecideBackThread({true, true, false, mode});
            if (d.on || d.reason != GSBackThreadReason::BackendCannotQueue)
                ok = false;
        }
        Check(ok, "gs-back-thread HW+OpenGL rejected with BackendCannotQueue");
    }

    // 4. requested=true, SW (hardware_renderer=false): always on even without Vulkan / Unsynchronized
    {
        bool ok = true;
        for (bool vk : {false, true})
            for (auto mode : all_modes)
            {
                const auto d = GSDecideBackThread({true, false, vk, mode});
                if (!d.on || d.reason != GSBackThreadReason::Requested)
                    ok = false;
            }
        Check(ok, "gs-back-thread SW always allowed");
    }

    // 5. GSPlaceBackThread core selection
    {
        const auto p1 = GSPlaceBackThread(0b1110ull, 0b11110000ull, 0b11111111ull, 0b0010ull);
        Check(p1.mask == 0b1100ull && !p1.shares_busy_core,
            "gs-back-thread placement prefers free core in fast_cluster");

        const auto p2 = GSPlaceBackThread(0b0011ull, 0b1100ull, 0b111111ull, 0b0111ull);
        Check(p2.mask == 0b1000ull && !p2.shares_busy_core,
            "gs-back-thread placement falls back to free core in fast_rest");

        // 4-big-core SoC (all fast cores occupied by EE+MTVU+MTGS+IOP)
        const auto p3 = GSPlaceBackThread(0b0011ull, 0b1100ull, 0b11110000ull, 0b1111ull);
        Check(p3.mask == 0b0011ull && p3.shares_busy_core,
            "gs-back-thread placement flags shares_busy_core when tier full");

        const auto p4 = GSPlaceBackThread(0, 0, 0, 0);
        Check(p4.mask == 0 && !p4.shares_busy_core,
            "gs-back-thread placement returns 0 on empty masks");
    }

    // 6. GSBackThreadReasonText non-empty for all enum values
    {
        bool ok = true;
        for (auto r : {GSBackThreadReason::Requested,
                       GSBackThreadReason::BackendCannotQueue,
                       GSBackThreadReason::LiveMemoryDownloads})
        {
            const char* txt = GSBackThreadReasonText(r);
            if (!txt || txt[0] == '\0')
                ok = false;
        }
        Check(ok, "gs-back-thread reason text non-empty");
    }

    // 7. Pcsx2Config::GSOptions INI GSBackThreadMode integer round-trip (default false)
    {
        Pcsx2Config::GSOptions def;
        Check(!def.BackThread && !def.BackThreadResolved,
            "gs-back-thread default BackThread is false");

        MemorySettingsInterface si;
        si.SetIntValue("EmuCore/GS", "GSBackThreadMode", 0);
        Pcsx2Config::GSOptions loaded0;
        loaded0.BackThread = true;
        SettingsLoadWrapper load0(si);
        loaded0.LoadSave(load0);
        Check(!loaded0.BackThread, "gs-back-thread INI int 0 -> BackThread=false");

        si.SetIntValue("EmuCore/GS", "GSBackThreadMode", 1);
        Pcsx2Config::GSOptions loaded1;
        loaded1.BackThread = false;
        SettingsLoadWrapper load1(si);
        loaded1.LoadSave(load1);
        Check(loaded1.BackThread, "gs-back-thread INI int 1 -> BackThread=true");

        MemorySettingsInterface saved_si;
        Pcsx2Config::GSOptions src;
        src.BackThread = true;
        SettingsSaveWrapper saver(saved_si);
        src.LoadSave(saver);
        s32 out_val = -1;
        Check(saved_si.GetIntValue("EmuCore/GS", "GSBackThreadMode", &out_val) && out_val == 1,
            "gs-back-thread save writes int 1");
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
