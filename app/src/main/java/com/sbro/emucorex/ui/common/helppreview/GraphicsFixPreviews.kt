package com.sbro.emucorex.ui.common.helppreview

import com.sbro.emucorex.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on
private val LESS_MORE = R.string.help_preview_less to R.string.help_preview_more

private fun onScene(drawer: PreviewDrawer, labels: Pair<Int, Int>? = null) =
    CustomPreview(drawer, usesScene = true, labels = labels)

private fun onSceneSideBySide(drawer: PreviewDrawer, labels: Pair<Int, Int>? = null) =
    CustomPreview(drawer, usesScene = true, layout = PreviewLayout.SideBySide, labels = labels)

private fun diagram(drawer: PreviewDrawer, labels: Pair<Int, Int>? = null) =
    CustomPreview(drawer, usesScene = false, layout = PreviewLayout.SideBySide, labels = labels)

/** Help previews for: Renderer fixes and extra graphics options: hardware fixes, sprites, upscaling fixes, shaders, overlays, frame rate. */
internal val graphicsFixPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // Renderer and presentation.
    R.string.settings_help_renderer to onScene(gfxRenderer),
    R.string.settings_help_sgsr to onScene(gfxSgsr, OFF_ON),
    R.string.settings_help_tv_shader to onScene(gfxTvShader, OFF_ON),
    R.string.settings_help_retroarch_shaders to onScene(gfxRetroArch, OFF_ON),
    R.string.emulation_shaders_help_enable to onScene(gfxShaderEnable, OFF_ON),
    R.string.settings_help_shader_preset to onScene(gfxShaderPreset),
    R.string.settings_help_no_interlacing_patches to onScene(gfxNoInterlacing, OFF_ON),
    R.string.settings_help_anti_blur to onScene(gfxAntiBlur, OFF_ON),
    R.string.settings_help_hw_mipmapping to onScene(gfxMipmapping, OFF_ON),
    R.string.settings_help_texture_preloading to onScene(gfxTexturePreloading, LESS_MORE),
    R.string.settings_help_blending_accuracy to onScene(gfxBlendingAccuracy, LESS_MORE),
    R.string.settings_help_hw_rov to onScene(gfxRov, OFF_ON),
    R.string.settings_help_shadeboost to onScene(gfxShadeBoost, OFF_ON),
    R.string.settings_help_display_crop to onScene(gfxDisplayCrop),
    R.string.settings_help_target_fps to onScene(gfxTargetFps, LESS_MORE),
    R.string.settings_help_skip_duplicate_frames to onScene(gfxSkipDuplicates, OFF_ON),

    // Performance overlay.
    R.string.settings_help_show_fps to onScene(gfxShowFps, OFF_ON),
    R.string.settings_help_fps_overlay_mode to onSceneSideBySide(gfxFpsMode),
    R.string.settings_help_fps_overlay_position to onSceneSideBySide(gfxFpsPosition),
    R.string.settings_help_fps_overlay_scale to onSceneSideBySide(gfxFpsScale, LESS_MORE),
    R.string.settings_help_fps_overlay_metrics to onSceneSideBySide(gfxFpsMetrics, LESS_MORE),

    // Hardware fixes.
    R.string.settings_help_auto_gs_hw_fixes to onScene(gfxAutoHwFixes, OFF_ON),
    R.string.settings_help_disable_render_fixes to onScene(gfxDisableRenderFixes, OFF_ON),
    R.string.settings_help_hw_download_mode to onScene(gfxDownloadMode),
    R.string.settings_help_cpu_sprite_render_size to onScene(gfxCpuSpriteSize, LESS_MORE),
    R.string.settings_help_cpu_sprite_render_level to onScene(gfxCpuSpriteLevel, LESS_MORE),
    R.string.settings_help_software_clut_render to onScene(gfxSoftwareClut, OFF_ON),
    R.string.settings_help_gpu_target_clut to onScene(gfxGpuTargetClut, OFF_ON),
    R.string.settings_help_gpu_palette_conversion to onScene(gfxGpuPaletteConversion, OFF_ON),
    R.string.settings_help_native_palette_draw to onScene(gfxNativePaletteDraw, OFF_ON),
    R.string.settings_help_cpu_framebuffer_conversion to onScene(gfxCpuFramebufferConversion, OFF_ON),
    R.string.settings_help_auto_flush_hardware to onScene(gfxAutoFlush, OFF_ON),
    R.string.settings_help_skip_draw_start to onScene(gfxSkipDrawStart, OFF_ON),
    R.string.settings_help_skip_draw_end to onScene(gfxSkipDrawEnd, OFF_ON),
    R.string.settings_help_texture_inside_rt to onScene(gfxTextureInsideRt, OFF_ON),
    R.string.settings_help_half_pixel_offset to onScene(gfxHalfPixelOffset, OFF_ON),
    R.string.settings_help_native_scaling to onScene(gfxNativeScaling, OFF_ON),
    R.string.settings_help_round_sprite to onScene(gfxRoundSprite, OFF_ON),
    R.string.settings_help_align_sprite to onScene(gfxAlignSprite, OFF_ON),
    R.string.settings_help_force_even_sprite_position to onScene(gfxForceEvenSprite, OFF_ON),
    R.string.settings_help_merge_sprite to onScene(gfxMergeSprite, OFF_ON),
    R.string.settings_help_bilinear_upscale to onScene(gfxBilinearUpscale, OFF_ON),
    R.string.settings_help_texture_offset_x to onScene(gfxTextureOffsetX),
    R.string.settings_help_texture_offset_y to onScene(gfxTextureOffsetY),
    R.string.settings_help_disable_depth_conversion to onScene(gfxDisableDepthConversion, OFF_ON),
    R.string.settings_help_disable_safe_features to onScene(gfxDisableSafeFeatures, OFF_ON),
    R.string.settings_help_preload_frame_data to onScene(gfxPreloadFrameData, OFF_ON),
    R.string.settings_help_disable_partial_invalidation to onScene(gfxDisablePartialInvalidation, OFF_ON),
    R.string.settings_help_read_targets_on_close to onScene(gfxReadTargetsOnClose, OFF_ON),
    R.string.settings_help_estimate_texture_region to onScene(gfxEstimateTextureRegion, OFF_ON),

    // Drivers, GPU paths and per-game scope.
    R.string.settings_help_gpu_driver to diagram(gfxGpuDriverAdreno),
    R.string.settings_help_gpu_driver_generic to diagram(gfxGpuDriverGeneric),
    R.string.settings_help_gpu_hardware_profile to diagram(gfxGpuHardwareProfile),
    R.string.settings_help_mediatek_angle_opengl to diagram(gfxMediatekAngle, OFF_ON),
    R.string.emulation_shaders_help_scope to diagram(gfxShaderScope),
    R.string.emulation_drivers_help_scope to diagram(gfxDriverScope, LESS_MORE)
)
