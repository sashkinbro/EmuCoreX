// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common.helppreview

import com.sbro.emucorex.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on
private val LESS_MORE = R.string.help_preview_less to R.string.help_preview_more
private val SYSTEM_CUSTOM_DRIVER = R.string.settings_gpu_driver_system to R.string.settings_gpu_driver_custom

private fun onScene(drawer: PreviewDrawer, labels: Pair<Int, Int>? = null) =
    CustomPreview(drawer, usesScene = true, labels = labels)

private fun onSceneSideBySide(drawer: PreviewDrawer, labels: Pair<Int, Int>? = null) =
    CustomPreview(drawer, usesScene = true, layout = PreviewLayout.SideBySide, labels = labels)

private fun diagram(drawer: PreviewDrawer, labels: Pair<Int, Int>? = null) =
    CustomPreview(drawer, usesScene = false, layout = PreviewLayout.SideBySide, labels = labels)

/** Help previews for: Renderer fixes and extra graphics options: hardware fixes, sprites, upscaling fixes, shaders, overlays, frame rate. */
internal val graphicsFixPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // Renderer and presentation.
    R.string.settings_help_renderer to onScene(gfxRenderer, R.string.settings_renderer_software to R.string.settings_renderer_vulkan),
    R.string.settings_help_sgsr to onScene(gfxSgsr, R.string.settings_sgsr_off to R.string.settings_sgsr_quality),
    R.string.settings_help_tv_shader to onScene(gfxTvShader, R.string.settings_tv_shader_none to R.string.settings_tv_shader_triangular),
    R.string.settings_help_retroarch_shaders to onScene(gfxRetroArch, OFF_ON),
    R.string.emulation_shaders_help_enable to onScene(gfxShaderEnable, OFF_ON),
    R.string.settings_help_shader_preset to onScene(gfxShaderPreset),
    R.string.settings_help_no_interlacing_patches to onScene(gfxNoInterlacing, OFF_ON),
    R.string.settings_help_anti_blur to onScene(gfxAntiBlur, OFF_ON),
    R.string.settings_help_hw_mipmapping to onScene(gfxMipmapping, OFF_ON),
    R.string.settings_help_texture_preloading to onScene(gfxTexturePreloading, R.string.settings_texture_preloading_none to R.string.settings_texture_preloading_full),
    R.string.settings_help_blending_accuracy to onScene(gfxBlendingAccuracy, R.string.settings_blending_accuracy_minimum to R.string.settings_blending_accuracy_maximum),
    R.string.settings_help_hw_rov to onScene(gfxRov, OFF_ON),
    R.string.settings_help_shadeboost to onScene(gfxShadeBoost, OFF_ON),
    R.string.settings_help_color_presets to onScene(gfxShadeBoost, R.string.color_preset_original to R.string.color_preset_ps2),
    R.string.settings_help_display_crop to onScene(gfxDisplayCrop, R.string.settings_display_crop_off to R.string.settings_display_crop_thin),
    R.string.settings_help_target_fps to onScene(gfxTargetFps, LESS_MORE),
    R.string.settings_help_skip_duplicate_frames to onScene(gfxSkipDuplicates, OFF_ON),

    // Performance overlay.
    R.string.settings_help_show_fps to onScene(gfxShowFps, OFF_ON),
    R.string.settings_help_fps_overlay_mode to onSceneSideBySide(gfxFpsMode, R.string.settings_fps_overlay_mode_simple to R.string.settings_fps_overlay_mode_detailed),
    R.string.settings_help_fps_overlay_position to onSceneSideBySide(gfxFpsPosition, R.string.settings_fps_overlay_corner_bottom_left to R.string.settings_fps_overlay_corner_top_right),
    R.string.settings_help_fps_overlay_scale to onSceneSideBySide(gfxFpsScale, LESS_MORE),
    R.string.settings_help_fps_overlay_metrics to onSceneSideBySide(gfxFpsMetrics, LESS_MORE),

    // Hardware fixes.
    R.string.settings_help_auto_gs_hw_fixes to onScene(gfxAutoHwFixes, OFF_ON),
    R.string.settings_help_disable_render_fixes to onScene(gfxDisableRenderFixes, OFF_ON),
    R.string.settings_help_hw_download_mode to onScene(gfxDownloadMode, R.string.settings_hw_download_mode_accurate to R.string.settings_hw_download_mode_no_readbacks),
    R.string.settings_help_cpu_sprite_render_size to onScene(gfxCpuSpriteSize, LESS_MORE),
    R.string.settings_help_cpu_sprite_render_level to onScene(gfxCpuSpriteLevel, R.string.settings_cpu_sprite_render_level_sprites to R.string.settings_cpu_sprite_render_level_blended),
    R.string.settings_help_software_clut_render to onScene(gfxSoftwareClut, R.string.settings_disabled_short to R.string.settings_normal_short),
    R.string.settings_help_gpu_target_clut to onScene(gfxGpuTargetClut, R.string.settings_hw_download_mode_disabled to R.string.settings_gpu_target_clut_exact),
    R.string.settings_help_gpu_palette_conversion to onScene(gfxGpuPaletteConversion, OFF_ON),
    R.string.settings_help_native_palette_draw to onScene(gfxNativePaletteDraw, OFF_ON),
    R.string.settings_help_cpu_framebuffer_conversion to onScene(gfxCpuFramebufferConversion, OFF_ON),
    R.string.settings_help_auto_flush_hardware to onScene(gfxAutoFlush, R.string.settings_hw_download_mode_disabled to R.string.settings_auto_flush_sprites),
    R.string.settings_help_skip_draw_start to onScene(gfxSkipDrawStart, OFF_ON),
    R.string.settings_help_skip_draw_end to onScene(gfxSkipDrawEnd, OFF_ON),
    R.string.settings_help_texture_inside_rt to onScene(gfxTextureInsideRt, R.string.settings_hw_download_mode_disabled to R.string.settings_texture_inside_rt_inside),
    R.string.settings_help_half_pixel_offset to onScene(gfxHalfPixelOffset, R.string.settings_half_pixel_off to R.string.settings_half_pixel_normal),
    R.string.settings_help_native_scaling to onScene(gfxNativeScaling, R.string.settings_native_scaling_off to R.string.settings_native_scaling_normal),
    R.string.settings_help_round_sprite to onScene(gfxRoundSprite, R.string.settings_half_pixel_off to R.string.settings_round_sprite_full),
    R.string.settings_help_align_sprite to onScene(gfxAlignSprite, OFF_ON),
    R.string.settings_help_force_even_sprite_position to onScene(gfxForceEvenSprite, OFF_ON),
    R.string.settings_help_merge_sprite to onScene(gfxMergeSprite, OFF_ON),
    R.string.settings_help_bilinear_upscale to onScene(gfxBilinearUpscale, R.string.settings_bilinear_upscale_force_nearest to R.string.settings_bilinear_upscale_force_bilinear),
    R.string.settings_help_texture_offset_x to onScene(gfxTextureOffsetX),
    R.string.settings_help_texture_offset_y to onScene(gfxTextureOffsetY),
    R.string.settings_help_disable_depth_conversion to onScene(gfxDisableDepthConversion, OFF_ON),
    R.string.settings_help_disable_safe_features to onScene(gfxDisableSafeFeatures, OFF_ON),
    R.string.settings_help_preload_frame_data to onScene(gfxPreloadFrameData, OFF_ON),
    R.string.settings_help_disable_partial_invalidation to onScene(gfxDisablePartialInvalidation, OFF_ON),
    R.string.settings_help_read_targets_on_close to onScene(gfxReadTargetsOnClose, OFF_ON),
    R.string.settings_help_estimate_texture_region to onScene(gfxEstimateTextureRegion, OFF_ON),

    // Drivers, GPU paths and per-game scope.
    R.string.settings_help_gpu_driver to diagram(gfxGpuDriverAdreno, SYSTEM_CUSTOM_DRIVER),
    R.string.settings_help_gpu_driver_generic to diagram(gfxGpuDriverGeneric, SYSTEM_CUSTOM_DRIVER),
    R.string.settings_help_gpu_hardware_profile to diagram(gfxGpuHardwareProfile).labeled(labelText = previewTexts("Snapdragon", "MediaTek")),
    R.string.settings_help_mediatek_angle_opengl to diagram(gfxMediatekAngle, OFF_ON),
    R.string.emulation_shaders_help_scope to diagram(gfxShaderScope, R.string.emulation_shaders_source_global to R.string.emulation_shaders_source_game),
    R.string.emulation_drivers_help_scope to diagram(gfxDriverScope, R.string.emulation_shaders_source_game to R.string.emulation_drivers_scope_global)
)
