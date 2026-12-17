package com.sbro.emucorex.ui.common.helppreview

import com.sbro.emucorex.R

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
    R.string.settings_help_enable_fastmem to fastmemPreview,

    // Floating point rounding and clamping, and the GameDB fixes that set them per game.
    R.string.settings_help_ee_fpu_round_mode to eeRoundPreview,
    R.string.settings_help_vu0_round_mode to vu0RoundPreview,
    R.string.settings_help_vu1_round_mode to vu1RoundPreview,
    R.string.settings_help_ee_fpu_clamping to eeClampPreview,
    R.string.settings_help_vu0_clamping to vu0ClampPreview,
    R.string.settings_help_vu1_clamping to vu1ClampPreview,
    R.string.settings_help_game_fixes to gameFixesPreview,

    // Timing and speed hacks.
    R.string.settings_help_ee_timing_hack to eeTimingHackPreview,
    R.string.settings_help_ee_cycle_rate to eeCycleRatePreview,
    R.string.settings_help_ee_cycle_skip to eeCycleSkipPreview,
    R.string.settings_help_wait_loop_speedhack to waitLoopPreview,
    R.string.settings_help_intc_stat_speedhack to intcPreview,
    R.string.settings_help_vu_flag_hack to vuFlagPreview,
    R.string.settings_help_instant_vu1 to instantVu1Preview,
    R.string.settings_help_vu_aot to vuAotPreview,

    // Threads.
    R.string.settings_help_mtvu to mtvuPreview,
    R.string.settings_help_iop_thread to iopThreadPreview,
    R.string.settings_help_thread_pinning to threadPinningPreview,

    // Boot and loading.
    R.string.settings_help_fast_boot to fastBootPreview,
    R.string.settings_help_fast_cdvd to fastCdvdPreview,
    R.string.settings_help_auto_progressive_scan to autoProgressivePreview,
    R.string.settings_help_cheats to cheatsPreview,

    // Speed and frame rate.
    R.string.settings_help_performance_preset to performancePresetPreview,
    R.string.settings_help_ntsc_framerate to frameRatePreview(59.94f, 75f, "59.94", "75"),
    R.string.settings_help_pal_framerate to frameRatePreview(50f, 60f, "50", "60"),
    R.string.settings_help_fast_forward_speed to fastForwardPreview,
    R.string.settings_help_low_latency_mode to lowLatencyPreview
)
