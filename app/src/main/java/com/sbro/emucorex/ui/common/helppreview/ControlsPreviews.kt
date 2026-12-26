// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common.helppreview

import com.sbro.emucorex.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on
private val LESS_MORE = R.string.help_preview_less to R.string.help_preview_more
private val SIDE = PreviewLayout.SideBySide

/** Help previews for: On-screen controls, gamepads, sticks, gyro, vibration and haptics. */
internal val controlsPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // On-screen controls drawn over the game.
    R.string.settings_help_overlay_scale to CustomPreview(overlayScaleDrawer, usesScene = true, labels = LESS_MORE),
    R.string.settings_help_overlay_opacity to CustomPreview(overlayOpacityDrawer, usesScene = true, labels = LESS_MORE),
    R.string.settings_help_stick_scale to CustomPreview(stickScaleDrawer, usesScene = true, labels = LESS_MORE),
    R.string.settings_help_compact_controls to CustomPreview(compactDrawer, usesScene = true, labels = OFF_ON),
    R.string.settings_help_hide_overlay_on_gamepad to CustomPreview(hideOnGamepadDrawer, usesScene = true, labels = OFF_ON),
    R.string.settings_help_fast_control_response to CustomPreview(fastControlResponseDrawer, layout = SIDE, labels = OFF_ON),
    R.string.controls_overlay_auto_dim_help to CustomPreview(
        autoDimDrawer, usesScene = true,
        // Never dims vs. dims after 3 s (the drawing's timer), named like the option chips.
        labelText = PreviewLabelText {
            it.getString(R.string.controls_overlay_auto_dim_off) to it.getString(R.string.controls_seconds_value, 3)
        }
    ),
    R.string.settings_customization_touch_controls_help to CustomPreview(
        controlSkinDrawer, usesScene = true,
        labels = R.string.settings_customization_touch_style_classic to R.string.settings_customization_touch_style_arcade
    ),
    R.string.settings_customization_touch_press_effect_help to CustomPreview(
        pressEffectDrawer, usesScene = true,
        labels = R.string.settings_customization_touch_press_effect_glow to R.string.settings_customization_touch_press_effect_spring
    ),
    R.string.settings_help_racing_mode to CustomPreview(racingModeDrawer, usesScene = true, layout = SIDE, labels = OFF_ON),
    R.string.settings_help_sticky_buttons to CustomPreview(stickyButtonsDrawer, usesScene = true, layout = SIDE, labels = OFF_ON),
    R.string.settings_help_stick_toggle_target to CustomPreview(
        stickToggleDrawer, usesScene = true, layout = SIDE,
        labels = R.string.settings_stick_toggle_left to R.string.settings_stick_toggle_right
    ),
    R.string.settings_help_touchscreen_right_stick to
        CustomPreview(ScreenDragDrawer(right = true, gainBefore = 0f, gainAfter = 1f), usesScene = true, layout = SIDE, labels = OFF_ON),
    R.string.settings_help_touchscreen_right_stick_sensitivity to
        CustomPreview(ScreenDragDrawer(right = true, gainBefore = 0.45f, gainAfter = 1.6f), usesScene = true, layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_touchscreen_left_stick to
        CustomPreview(ScreenDragDrawer(right = false, gainBefore = 0f, gainAfter = 1f), usesScene = true, layout = SIDE, labels = OFF_ON),
    R.string.settings_help_touchscreen_left_stick_sensitivity to
        CustomPreview(ScreenDragDrawer(right = false, gainBefore = 0.45f, gainAfter = 1.6f), usesScene = true, layout = SIDE, labels = LESS_MORE),

    // Touch sticks.
    R.string.settings_help_left_stick_sensitivity to
        CustomPreview(SensitivityDrawer(aim = false, physical = false, name = "L"), layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_right_stick_sensitivity to
        CustomPreview(SensitivityDrawer(aim = true, physical = false, name = "R"), layout = SIDE, labels = LESS_MORE),
    R.string.controls_touch_stick_deadzone_help to
        CustomPreview(DeadzoneDrawer(physical = false, dzBefore = 0.04f, dzAfter = 0.25f, tagBefore = "4%", tagAfter = "25%"), layout = SIDE, labels = LESS_MORE),
    R.string.controls_touch_stick_response_help to CustomPreview(
        CurveDrawer(
            CurveDrawer.precise, CurveDrawer.fast, null, null, physical = false,
            iconBefore = Ck.ICON_RETICLE, iconAfter = Ck.ICON_FF
        ),
        layout = SIDE, labels = R.string.controls_touch_stick_response_precise to R.string.controls_touch_stick_response_fast
    ),
    R.string.controls_walk_help to CustomPreview(walkDrawer, layout = SIDE, labels = LESS_MORE),

    // Inverted axes (any stick).
    R.string.settings_left_stick_as_dpad_desc to CustomPreview(DpadStickDrawer(), layout = SIDE, labels = OFF_ON),
    R.string.settings_mouse_aim_mode_desc to CustomPreview(
        MouseAimDrawer(), layout = SIDE,
        labels = R.string.settings_mouse_aim_off to R.string.settings_mouse_aim_right_stick
    ),
    R.string.settings_help_invert_left_stick to CustomPreview(InvertDrawer(vertical = true, aim = false, name = "L"), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_invert_right_stick to CustomPreview(InvertDrawer(vertical = true, aim = true, name = "R"), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_invert_left_stick_horizontal to
        CustomPreview(InvertDrawer(vertical = false, aim = false, name = "L"), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_invert_right_stick_horizontal to
        CustomPreview(InvertDrawer(vertical = false, aim = true, name = "R"), layout = SIDE, labels = OFF_ON),

    // Physical gamepad sticks and triggers.
    R.string.settings_help_gamepad_stick_deadzone to
        CustomPreview(DeadzoneDrawer(physical = true, dzBefore = 0.04f, dzAfter = 0.25f, tagBefore = "4%", tagAfter = "25%"), layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_gamepad_left_stick_sensitivity to
        CustomPreview(SensitivityDrawer(aim = false, physical = true, name = "L"), layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_gamepad_right_stick_sensitivity to
        CustomPreview(SensitivityDrawer(aim = true, physical = true, name = "R"), layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_gamepad_stick_negative_deadzone to CustomPreview(
        CurveDrawer(CurveDrawer.negativeBefore, CurveDrawer.negativeAfter, "0%", "20%", physical = true, deadIn = 0.25f, deadInAfter = 0.2f),
        layout = SIDE, labels = LESS_MORE
    ),
    R.string.settings_help_gamepad_stick_anti_deadzone to CustomPreview(
        CurveDrawer(CurveDrawer.antiBefore, CurveDrawer.antiAfter, "0%", "28%", physical = true, deadIn = 0.1f, gameDead = 0.25f),
        layout = SIDE, labels = LESS_MORE
    ),
    R.string.settings_help_gamepad_stick_curve to CustomPreview(
        CurveDrawer(CurveDrawer.linear, CurveDrawer.curved, "100%", "180%", physical = true),
        layout = SIDE, labels = LESS_MORE
    ),
    R.string.settings_help_gamepad_right_stick_up_to_r2 to CustomPreview(TriggerToStickDrawer(up = true), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_gamepad_right_stick_down_to_l2 to CustomPreview(TriggerToStickDrawer(up = false), layout = SIDE, labels = OFF_ON),
    R.string.controls_trigger_deadzone_help to CustomPreview(triggerDeadzoneDrawer, layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_pressure_modifier_amount to CustomPreview(pressureDrawer, layout = SIDE, labels = LESS_MORE),

    // Players and input routing.
    R.string.settings_help_gamepad_assignment to CustomPreview(
        assignmentDrawer, layout = SIDE,
        labels = R.string.settings_gamepad_assignment_auto to R.string.settings_gamepad_assignment_custom
    ),
    R.string.settings_help_gamepad_external_player_one to CustomPreview(externalPlayerOneDrawer, layout = SIDE, labels = OFF_ON),
    R.string.settings_help_gamepad_mode to CustomPreview(
        gamepadModeDrawer, layout = SIDE,
        labels = R.string.settings_gamepad_mode_replace_touch to R.string.settings_gamepad_mode_touch_plus_gamepad
    ),
    R.string.settings_help_auto_gamepad to CustomPreview(autoGamepadDrawer, layout = SIDE, labels = OFF_ON),
    R.string.controls_hotkeys_help to CustomPreview(hotkeysDrawer, layout = SIDE, labels = OFF_ON),
    R.string.controls_remap_help to CustomPreview(remapDrawer, layout = SIDE),

    // Haptics and rumble.
    R.string.settings_help_touch_haptics to CustomPreview(PhoneTapDrawer(ampBefore = 0f, ampAfter = 1f), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_touch_haptics_strength to
        CustomPreview(PhoneTapDrawer(ampBefore = 0.35f, ampAfter = 1f, tagBefore = "35%", tagAfter = "100%"), layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_touch_haptics_test to
        CustomPreview(HapticScopeDrawer(null, HapticScopeDrawer.balanced, testButton = true), layout = SIDE),
    R.string.settings_help_touch_haptics_preset to
        CustomPreview(
            HapticScopeDrawer(HapticScopeDrawer.soft, HapticScopeDrawer.strong, testButton = false), layout = SIDE,
            labels = R.string.settings_touch_haptics_preset_soft to R.string.settings_touch_haptics_preset_strong
        ),
    R.string.settings_help_gamepad_button_haptics to CustomPreview(PadRumbleDrawer(buttons = true, ampBefore = 0f, ampAfter = 1f), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_pad_vibration to CustomPreview(PadRumbleDrawer(buttons = false, ampBefore = 0f, ampAfter = 1f), layout = SIDE, labels = OFF_ON),
    R.string.settings_help_pad_vibration_strength to CustomPreview(
        PadRumbleDrawer(buttons = false, ampBefore = 0.35f, ampAfter = 1f, tagBefore = "35%", tagAfter = "100%"),
        layout = SIDE, labels = LESS_MORE
    ),
    R.string.settings_help_pad_vibration_test to CustomPreview(padTestDrawer, layout = SIDE),
    R.string.settings_help_pad_vibration_fallback to CustomPreview(fallbackDrawer, layout = SIDE, labels = OFF_ON),

    // Motion and light guns.
    R.string.settings_help_gyro_mode to CustomPreview(
        GyroDrawer(0f, 1f, jitter = false), usesScene = true, layout = SIDE,
        labels = R.string.settings_gyro_off to R.string.settings_gyro_aim
    ),
    R.string.settings_help_gyro_sensitivity to CustomPreview(GyroDrawer(0.45f, 1.4f, jitter = false), usesScene = true, layout = SIDE, labels = LESS_MORE),
    R.string.settings_help_gyro_smoothing to CustomPreview(
        GyroDrawer(1f, 1f, jitter = true, smoothBefore = 0.1f, smoothAfter = 0.9f),
        usesScene = true, layout = SIDE, labels = LESS_MORE
    ),
    R.string.settings_help_light_gun_cursor to CustomPreview(lightGunCursorDrawer, usesScene = true, labels = OFF_ON),
    R.string.settings_help_usb_guncon2 to CustomPreview(
        gunConDrawer, usesScene = true, layout = SIDE,
        labels = R.string.settings_usb_none to R.string.settings_usb_guncon2
    ),

    // Game menu handle.
    R.string.game_menu_edge_handle_help to CustomPreview(edgeHandleDrawer, usesScene = true, labels = OFF_ON),
    R.string.game_menu_handle_gestures_help to CustomPreview(
        handleGesturesDrawer, usesScene = true, layout = SIDE,
        labels = R.string.help_preview_tap to R.string.help_preview_pull
    ),
    R.string.game_menu_motion_help to CustomPreview(
        menuMotionDrawer, usesScene = true, layout = SIDE,
        labels = R.string.game_menu_motion_slide to R.string.game_menu_motion_spring
    )
)
