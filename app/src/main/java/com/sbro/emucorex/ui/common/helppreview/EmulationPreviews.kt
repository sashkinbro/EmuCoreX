// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common.helppreview

import com.sbro.emucorex.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on

/** Rounding: the pictures show chop (toward zero) before and round-to-nearest after. */
private val CHOP_NEAREST = R.string.settings_float_round_chop to R.string.settings_float_round_nearest

/** Clamping: the pictures show values overflowing with no clamping, then clamped. */
private val NONE_NORMAL = R.string.settings_clamping_none to R.string.settings_clamping_normal

/**
 * Help previews for: Emulation core: recompilers, rounding and clamping, timing, speed hacks, threads and speed.
 * The drawers live in the EmulationPreviews*.kt files next to this one (Kit, Cpu, Timeline, Diagrams, Scene).
 */
internal val emulationPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // Recompilers: interpreter crawl vs full speed.
    R.string.settings_help_enable_ee_recompiler to recompilerPreview(RecUnit.EE),
    R.string.settings_help_enable_iop_recompiler to recompilerPreview(RecUnit.IOP),
    R.string.settings_help_enable_vu0_recompiler to recompilerPreview(RecUnit.VU0),
    R.string.settings_help_enable_vu1_recompiler to recompilerPreview(RecUnit.VU1),
    R.string.settings_help_enable_fastmem to fastmemPreview.labeled(OFF_ON),

    // Floating point rounding and clamping, and the GameDB fixes that set them per game.
    R.string.settings_help_ee_fpu_round_mode to eeRoundPreview.labeled(CHOP_NEAREST),
    R.string.settings_help_vu0_round_mode to vu0RoundPreview.labeled(CHOP_NEAREST),
    R.string.settings_help_vu1_round_mode to vu1RoundPreview.labeled(CHOP_NEAREST),
    R.string.settings_help_ee_fpu_clamping to eeClampPreview.labeled(NONE_NORMAL),
    R.string.settings_help_vu0_clamping to vu0ClampPreview.labeled(NONE_NORMAL),
    R.string.settings_help_vu1_clamping to vu1ClampPreview.labeled(NONE_NORMAL),
    R.string.settings_help_game_fixes to gameFixesPreview.labeled(OFF_ON),

    // Timing and speed hacks.
    R.string.settings_help_ee_timing_hack to eeTimingHackPreview.labeled(OFF_ON),
    R.string.settings_help_ee_cycle_rate to eeCycleRatePreview.labeled(labelText = previewTexts("100%", "60%")),
    R.string.settings_help_ee_cycle_skip to eeCycleSkipPreview.labeled(R.string.settings_ee_cycle_disabled to R.string.settings_ee_cycle_mild),
    R.string.settings_help_wait_loop_speedhack to waitLoopPreview.labeled(OFF_ON),
    R.string.settings_help_intc_stat_speedhack to intcPreview.labeled(OFF_ON),
    R.string.settings_help_vu_flag_hack to vuFlagPreview.labeled(OFF_ON),
    R.string.settings_help_instant_vu1 to instantVu1Preview.labeled(OFF_ON),
    R.string.settings_help_vu_aot to vuAotPreview.labeled(OFF_ON),
    R.string.settings_help_ee_precompile to eePrecompilePreview.labeled(OFF_ON),

    // Threads.
    R.string.settings_help_mtvu to mtvuPreview.labeled(OFF_ON),
    R.string.settings_help_iop_thread to iopThreadPreview.labeled(OFF_ON),
    R.string.settings_help_thread_pinning to threadPinningPreview.labeled(OFF_ON),

    // Boot and loading.
    R.string.settings_help_fast_boot to fastBootPreview.labeled(OFF_ON),
    R.string.settings_help_fast_cdvd to fastCdvdPreview.labeled(OFF_ON),
    R.string.settings_help_auto_progressive_scan to autoProgressivePreview,

    // Speed and frame rate.
    R.string.settings_help_performance_preset to performancePresetPreview.labeled(R.string.settings_performance_preset_custom to R.string.settings_performance_preset),
    R.string.settings_help_ntsc_framerate to frameRatePreview(59.94f, 75f, "59.94", "75"),
    R.string.settings_help_pal_framerate to frameRatePreview(50f, 60f, "50", "60"),
    R.string.settings_help_fast_forward_speed to fastForwardPreview,
    R.string.settings_help_low_latency_mode to lowLatencyPreview.labeled(OFF_ON)
)
