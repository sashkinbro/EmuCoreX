// SPDX-FileCopyrightText: 2026 ARMSX2 Contributors
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once
#include "GS/Renderers/Common/GSDrawRoad.h"
#include "GS/Renderers/Common/GSFramebufferFetchPolicy.h"
#include "GS/Renderers/Common/GSSelfReadRoadPolicy.h"
#include "GS/Renderers/Common/GSDynamicFeedbackLoopPolicy.h"
#include <cctype>
#include <string>
#include <string_view>
#include <utility>

// Focused adapter for the self-read rules in GSGPUDriverProfile.cpp. It keeps
// this core's existing coarse RuntimeGpuProfile API and does not tune pools.
namespace GSVulkanRoad
{
enum class Driver : u8 { Unknown, Arm, PanVK, Qualcomm, Turnip, Imagination, MesaPowerVR, Honeykrisp, Angle };
struct Identity
{
    u32 vendor = 0;
    Driver driver = Driver::Unknown;
    std::string_view name, driver_name, info, platform;
    bool mediatek = false;
    u32 device_id = 0;
    // Raw VkDriverId (0 when VK_KHR_driver_properties is absent). Driver enum above only names the
    // drivers a road rule reads; V3DV is identified from this.
    u32 raw_driver_id = 0;
};
struct Capabilities
{
    bool roaa = false, layout = false, dynamic_state = false, dynamic_command = false;
    bool push_descriptors = false;
    u32 max_push_descriptors = 0;
    s8 texture_barriers = -1;
    bool disable_fetch = false;
    bool android = true;
    // The legacy broad profile is read only by the behavior-neutral RED seam.
    bool mobile_profile = false;
    // Startup fetch overlap self-test (GSDeviceVK::RunFetchOverlapProbe). NotRun keeps the name-keyed
    // denials; Passed lifts them; Failed turns the in-tile read and every ROAA-ordered road off.
    GSFetchOverlapProbe overlap_probe = GSFetchOverlapProbe::NotRun;
};
struct Facts
{
    bool mali = false, adreno = false, powervr = false, broadcom = false, xclipse = false;
    bool malisx2 = false, avoid_layout = false, broken_roaa = false, copy_self_read = false;
    bool ordered_input = false, measured_layout = false, measured_barrier = false;
    bool driver_orders_loop = false, order_on_request = false, prefer_declared_barrier = false;
    bool avoid_push = false, adreno8xx_proprietary = false;
    // Driver facts (not vendor facts) read by ResolveSelection: Mesa V3DV by raw driver ID, and the
    // Arm proprietary / PanVK pair that the Mali-measured carry rules were taken on.
    bool v3dv = false, arm_driver = false;
    Driver driver = Driver::Unknown;
    u32 model = 0, fix_generation = 0;
};
struct Selection
{
    GSSelfReadRoadDecision road;
    GSFeedbackCarry carry = GSFeedbackCarry::None;
    bool dynamic_loop = false, raster_order_on_overlap = false, push_descriptors = false;
    bool avoid_layout = false;
};
inline std::string Lower(std::string_view value)
{
    std::string out(value);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
inline u32 Number(std::string_view text, size_t& at)
{
    u32 value = 0;
    for (u32 n = 0; at < text.size() && n < 4 && std::isdigit(static_cast<unsigned char>(text[at])); ++n)
        value = value * 10 + static_cast<u32>(text[at++] - '0');
    return value;
}
inline u32 Model(std::string_view name, std::string_view prefix)
{
    const auto at = name.find(prefix);
    if (at == std::string_view::npos) return 0;
    size_t p = at + prefix.size();
    while (p < name.size() && !std::isdigit(static_cast<unsigned char>(name[p]))) ++p;
    return Number(name, p);
}
// Exact model-name/Qualcomm chip-ID precedence from GSGPUProfileAdreno.
// Only listed parts may be inferred from a chip ID; seven-series IDs no
// longer spell a decimal model and must never enable ordering by guessing.
// Lower-cased identity text with the trademark marks ("Adreno(TM)", "Qualcomm(R)") dropped and
// blank runs collapsed, so "Qualcomm(R) Adreno(TM) X1-85 GPU" and "Adreno (TM) X1-85" both read
// "adreno x1-85" and no parser has to know about the marks.
inline std::string AdrenoHints(const Identity& id)
{
    const auto raw = Lower(std::string(id.name) + " " + std::string(id.driver_name) + " " +
        std::string(id.info) + " " + std::string(id.platform));
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size();)
    {
        if (raw.compare(i, 4, "(tm)") == 0) { i += 4; continue; }
        if (raw.compare(i, 3, "(r)") == 0) { i += 3; continue; }
        if (raw[i] == ' ' && !out.empty() && out.back() == ' ') { ++i; continue; }
        out.push_back(raw[i++]);
    }
    return out;
}
inline u32 AdrenoModel(const Identity& id)
{
    const auto hints = AdrenoHints(id);
    static constexpr u16 listed[] = {
        200,203,205,220,225,302,303,304,305,306,308,320,330,405,418,420,430,
        505,506,508,509,510,512,530,540,605,608,610,612,613,615,616,618,619,
        620,630,640,642,643,644,650,660,675,680,685,690,695,702,710,720,722,
        725,730,735,740,750,810,825,829,830,840};
    const auto is_listed = [](u32 value) {
        for (const u16 model : listed) if (value == model) return true;
        return false;
    };
    // The laptop aliases are a separate architecture, never a 6xx/7xx road.
    for (const auto& alias : {std::pair{"adreno x2-85",285u}, {"adreno x2 85",285u},
        {"adreno x2-45",245u}, {"adreno x2 45",245u}, {"adreno x1-85",185u},
        {"adreno x1 85",185u}, {"adreno x1-45",145u}, {"adreno x1 45",145u}})
        if (hints.find(alias.first) != std::string::npos) return alias.second;
    u32 model = 0;
    bool named = false;
    const auto adreno = hints.find("adreno");
    if (adreno != std::string::npos)
    {
        size_t p = adreno + 6;
        while (p < hints.size() && !std::isdigit(static_cast<unsigned char>(hints[p]))) ++p;
        const bool marketing = p >= adreno + 8 && hints[p - 1] == 'a' &&
            !std::isalnum(static_cast<unsigned char>(hints[p - 2]));
        named = p < hints.size();
        while (p < hints.size() && std::isdigit(static_cast<unsigned char>(hints[p])))
        {
            model = model * 10 + static_cast<u32>(hints[p++] - '0');
            if (model > 9999) { named = false; model = 0; break; }
        }
        if (named && marketing && model == 12) model = 613;
        if (named && is_listed(model)) return model;
    }
    const u32 core = id.device_id >> 24, major = (id.device_id >> 16) & 255,
        minor = (id.device_id >> 8) & 255;
    if (id.vendor == 0x5143 && core >= 2 && core <= 6 && major <= 9 && minor <= 9)
    {
        const u32 chip = core * 100 + major * 10 + minor;
        if (is_listed(chip)) return chip;
    }
    return named ? model : 0;
}
// The one Adreno generation parser (7 for 7xx, 8 for 8xx, 9 for the X laptop series, 0 when the
// identity is not a recognisable Adreno part), shared by the Vulkan road facts, the frame-generation
// capability and GpuProfileDetector::ParseAdrenoGeneration so they cannot disagree on a name.
inline u32 AdrenoGeneration(const Identity& id)
{
    const auto hints = AdrenoHints(id);
    const auto adreno = hints.find("adreno");
    if (adreno != std::string::npos)
    {
        size_t p = adreno + 6;
        while (p < hints.size() && !std::isalnum(static_cast<unsigned char>(hints[p]))) ++p;
        if (p + 1 < hints.size() && hints[p] == 'x' && std::isdigit(static_cast<unsigned char>(hints[p + 1])))
            return 9;
    }
    const u32 model = AdrenoModel(id);
    return model >= 200 ? model / 100 : 0;
}
// Exact strict axfl tag grammar from ParseFixGeneration: token boundary,
// nonzero decimal generation (at most four digits), trailing hyphen.
inline u32 FixGeneration(std::string_view info)
{
    const auto lowered = Lower(info);
    constexpr std::string_view prefix = "git-axfl";
    for (size_t at = lowered.find(prefix); at != std::string::npos; at = lowered.find(prefix, at + 1))
    {
        if (at && std::isalnum(static_cast<unsigned char>(lowered[at - 1]))) continue;
        size_t p = at + prefix.size(), start = p;
        const u32 generation = Number(lowered, p);
        if (p != start && generation && p < lowered.size() && lowered[p] == '-') return generation;
    }
    return 0;
}
inline bool Revision44p1(std::string_view info)
{
    for (size_t at = info.find('r'); at != std::string::npos; at = info.find('r', at + 1))
    {
        size_t p = at + 1;
        const auto major = Number(info, p);
        if (p >= info.size() || info[p++] != 'p') continue;
        if (major == 44 && Number(info, p) == 1) return true;
    }
    return false;
}
inline Facts ResolveFacts(const Identity& id, bool roaa, u32 max_push)
{
    Facts f;
    f.mali = id.vendor == 0x13b5; f.adreno = id.vendor == 0x5143;
    f.powervr = id.vendor == 0x1010; f.broadcom = id.vendor == 0x14e4; f.xclipse = id.vendor == 0x144d;
    const auto name = Lower(id.name), info = Lower(id.info), platform = Lower(id.platform);
    const auto hints = Lower(std::string(id.driver_name) + " " + std::string(id.info));
    f.driver = id.driver;
    if (f.driver == Driver::Unknown)
    {
        if (hints.find("turnip") != std::string::npos || hints.find("freedreno") != std::string::npos) f.driver = Driver::Turnip;
        else if (hints.find("panvk") != std::string::npos || hints.find("panfrost") != std::string::npos) f.driver = Driver::PanVK;
        else if (hints.find("pvr mesa") != std::string::npos || hints.find("powervr mesa") != std::string::npos) f.driver = Driver::MesaPowerVR;
        else if (hints.find("angle") != std::string::npos) f.driver = Driver::Angle;
        else if (f.mali) f.driver = Driver::Arm;
        else if (f.adreno) f.driver = Driver::Qualcomm;
        else if (f.powervr) f.driver = Driver::Imagination;
    }
    // V3DV: the raw driver ID when the driver reported one, else the Broadcom vendor ID (a device
    // without VK_KHR_driver_properties reports raw ID 0 and must keep carrying, as before).
    f.v3dv = id.raw_driver_id == 19 || (id.raw_driver_id == 0 && f.broadcom); // VK_DRIVER_ID_MESA_V3DV
    f.arm_driver = f.driver == Driver::Arm || f.driver == Driver::PanVK;
    f.model = f.adreno ? AdrenoModel(id) : Model(name, "mali-g");
    if (f.mali && !f.model) f.model = Model(name, "immortalis-g");
    f.malisx2 = info.find("malisx2") != std::string::npos;
    const bool mt6897 = platform.find("mt6897") != std::string::npos;
    const bool turnip = f.driver == Driver::Turnip, honeykrisp = id.driver == Driver::Honeykrisp;
    // ResolveVulkanDeviceRules uses raw driver IDs for these device guarantees.
    // Fallback classification below is only for profile/workaround/tag rules.
    const bool img = f.powervr && id.driver == Driver::Imagination;
    f.avoid_layout = (f.mali && id.info.find("r44p1") != std::string_view::npos) || img;
    f.ordered_input = img && f.avoid_layout;
    // Mali-G57 on Arm's stock r40p0 driver (Unisoc T820) passed the GS golden gate with ROAA in-tile
    // reads on every game dump and synthetic case: bit-identical output with zero texture barriers.
    // The r44p1 G57 keeps its own copy workaround (copy_self_read); MediaTek Mali stays denied.
    f.broken_roaa = f.mali && (id.mediatek && !mt6897) && !(f.malisx2 && roaa);
    // Qualcomm proprietary keeps the copy road: in-pass reads (barriers on 750, ROAA on 840) were
    // closer to the Software reference and faster in GS dump replay, but slower in game without
    // feedback carry (NFS Underground 2 -10% on Adreno 750), and carry is unsafe there.
    f.copy_self_read = (f.adreno && (turnip || f.driver == Driver::Qualcomm)) ||
        (f.mali && f.driver == Driver::Arm && Revision44p1(info) && !mt6897 && !f.malisx2);
    f.fix_generation = FixGeneration(id.info);
    const bool a6xx = f.model >= 650 && f.model < 700 && f.fix_generation >= 1;
    const bool a7xx = f.model >= 730 && f.model < 800 && f.fix_generation >= 2;
    f.driver_orders_loop = f.adreno && turnip && (a6xx || a7xx);
    f.order_on_request = f.adreno && turnip && a7xx;
    f.prefer_declared_barrier = f.adreno && turnip && f.model >= 700 && f.model < 800 && (f.model >= 730 || f.model == 722);
    f.adreno8xx_proprietary = f.adreno && id.driver == Driver::Qualcomm && f.model >= 800 && f.model < 900;
    f.measured_layout = id.driver == Driver::Turnip || honeykrisp;
    f.measured_barrier = honeykrisp;
    f.avoid_push = (f.mali && !(f.malisx2 && max_push >= 7)) ||
        (f.adreno && id.driver != Driver::Qualcomm && id.driver != Driver::Turnip) ||
        // Every push makes Qualcomm's driver for the small a6xx copy the set before it out of uncached memory: half of
        // the time of all vkCmd calls on the 610 (Harry Potter 6: 15.1 -> 15.9 fps with sets). Not so on the 750.
        (f.adreno && id.driver == Driver::Qualcomm && f.model >= 600 && f.model < 620);
    return f;
}
// The same decision is used before logical-device creation and after PFN load,
// before any descriptor layout, texture, pass or graphics pipeline is built.
inline Selection ResolveSelection(const Facts& f, const Capabilities& c)
{
    Selection out;
    out.avoid_layout = f.avoid_layout;
    const bool layout = c.layout && !out.avoid_layout;
    // A device whose overlap self-test failed does not order ROAA reads: no road may rely on them.
    const bool roaa = c.roaa && c.overlap_probe != GSFetchOverlapProbe::Failed;
    const auto fetch = DecideVulkanFramebufferFetch({
        .roaa_available = roaa, .user_disabled = c.disable_fetch,
        .is_mali = f.mali, .is_adreno = f.adreno, .is_xclipse = f.xclipse,
        .is_adreno8xx_proprietary = f.adreno8xx_proprietary,
        .broken_destination_read = f.broken_roaa,
        .any_vendor_trusted = c.android,
        .ordered_without_roaa = f.ordered_input && !layout, .overlap_probe = c.overlap_probe});
    out.road = DecideSelfReadRoad({.in_tile_read_available = fetch.enabled,
        .layout_road_available = layout, .roaa_available = roaa,
        .rt_self_read_is_broken = f.copy_self_read,
        .driver_orders_declared_loop = f.driver_orders_loop && (!f.order_on_request || roaa),
        .driver_prefers_declared_loop_with_barriers = f.prefer_declared_barrier,
        .override_texture_barriers = c.texture_barriers});
    const bool sampler = out.road.spelling == GSSelfReadSpelling::FeedbackLoopLayout;
    // Carry is decided per driver, not per GPU vendor: V3DV carries unconditionally; the fetch road's
    // carry was measured on the Arm proprietary driver and PanVK (Mali) and on PowerVR's ordered
    // in-tile road; the driver-ordered layout road is Turnip's (Qualcomm proprietary is forced to None
    // below, so only Turnip reaches the layout term on Adreno).
    out.carry = GSFeedbackCarryForDevice({.device_always_carries = f.v3dv,
        .device_is_measured_vendor = f.arm_driver || f.ordered_input,
        .device_is_layout_road_vendor = f.driver == Driver::Turnip,
        .barriers_order_reads = out.road.texture_barrier,
        .device_is_barrier_road_vendor = f.measured_barrier,
        .framebuffer_fetch = out.road.in_tile_read, .feedback_loop_layout = sampler});
    // Arm proprietary / PanVK on the plain barrier road (no in-tile fetch, no feedback-loop layout): a draw that does
    // not read the target keeps the open pass's loop bit instead of ending the pass. Readers still
    // set their own bit and barrier. Measured on Mali-G57 r40p0 GS dumps with bit-identical output:
    // Shadow of the Colossus 2736 -> 289 render passes, 3.3x faster GPU replay.
    if (out.carry == GSFeedbackCarry::None && f.arm_driver && out.road.texture_barrier && !out.road.in_tile_read && !sampler)
        out.carry = GSFeedbackCarry::NonReaders;
    // Qualcomm's proprietary driver never carries: on Adreno 840 carry changed GS dump output and
    // lost the device in NFS Underground 2. Its in-pass reads keep draw-local loop bits. No driver
    // version bound was measured, so the rule covers every Qualcomm proprietary build.
    if (f.driver == Driver::Qualcomm)
        out.carry = GSFeedbackCarry::None;
    out.dynamic_loop = GSDeclaresLoopPerDraw({.layout_road_live = sampler,
        .dynamic_state_available = c.dynamic_state && c.dynamic_command, .device_measured = f.measured_layout});
    out.raster_order_on_overlap = out.road.orders_overlapping_prims && !out.road.in_tile_read && f.order_on_request;
    out.push_descriptors = c.push_descriptors && c.max_push_descriptors >= 7 && !f.avoid_push;
    return out;
}
}
