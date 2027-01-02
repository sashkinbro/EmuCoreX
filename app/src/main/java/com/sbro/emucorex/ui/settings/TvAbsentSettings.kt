// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorManager
import android.view.InputDevice
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalContext
import androidx.core.content.getSystemService
import com.sbro.emucorex.core.LocalTvUiEnvironment

/** An env whose device can never use some rows of the settings. */
internal interface RowsAbsent {
    val absentRows: Set<String>
}

/**
 * The settings that would do nothing in the TV interface: a [television] does not turn, and most have neither
 * a touchscreen nor a gyroscope. A phone or tablet with the TV interface turned on keeps them all.
 */
internal fun tvAbsentRows(television: Boolean, touchscreen: Boolean, gyroscope: Boolean): Set<String> = buildSet {
    if (television) addAll(SCREEN_ROWS)
    if (!touchscreen) addAll(TOUCH_ROWS)
    if (!gyroscope) addAll(GYRO_ROWS)
}

/** Asked of the devices themselves: the system image of a TV may claim a touchscreen that is not there. */
internal fun hasTouchscreen(): Boolean =
    InputDevice.getDeviceIds().any { InputDevice.getDevice(it)?.supportsSource(InputDevice.SOURCE_TOUCHSCREEN) == true }

/** Whether the options of the on-screen controls are of any use here. */
@Composable
internal fun touchSettingsShown(): Boolean {
    val tv = LocalTvUiEnvironment.current.enabled
    return remember(tv) { !tv || hasTouchscreen() }
}

/** Whether the options of the gyroscope are of any use here. */
@Composable
internal fun gyroSettingsShown(): Boolean {
    val tv = LocalTvUiEnvironment.current.enabled
    val context = LocalContext.current
    return remember(tv, context) { !tv || context.hasGyroscope() }
}

internal fun Context.hasGyroscope(): Boolean =
    getSystemService<SensorManager>()?.getDefaultSensor(Sensor.TYPE_GYROSCOPE) != null

private val SCREEN_ROWS = setOf("orientation-lock", "emulation-both-orientations", "respect-display-cutout")

private val TOUCH_ROWS = setOf(
    "home-swipes",
    "home-swipe-left",
    "home-swipe-right",
    "floating-quick-actions",
    "edit-global-controls",
    "overlay-scale",
    "overlay-opacity",
    "stick-toggle-target",
    "touchscreen-left-stick",
    "touchscreen-left-stick-sensitivity",
    "touchscreen-right-stick",
    "touchscreen-right-stick-sensitivity",
    "racing-mode",
    "sticky-buttons",
    "touch-haptics",
    "touch-haptics-preset",
    "touch-haptics-preset-desc",
    "touch-haptics-strength",
    "touch-haptics-test",
    "left-stick-sensitivity",
    "right-stick-sensitivity",
    "gamepad-mode",
    "gamepad-mode-desc",
    "gamepad-hide-overlay",
    "touch-style-preview",
    "touch-style",
    "touch-press-effect",
    "touch-control-creator",
    "game-menu-edge-handle"
)

/** The rows of the game menu's Controls tab that belong to the on-screen controls. */
internal val TOUCH_MENU_ROWS = setOf(
    "settings_touchscreen_left_stick",
    "settings_touchscreen_left_stick_sensitivity",
    "settings_touchscreen_right_stick",
    "settings_touchscreen_right_stick_sensitivity",
    "settings_edit_controls",
    "emulation_hide_controls",
    "settings_gamepad_hide_overlay",
    "settings_compact_controls",
    "settings_touch_controls_section",
    "settings_overlay_scale",
    "settings_overlay_opacity",
    "settings_stick_toggle_target",
    "emulation_stick_scale",
    "settings_left_stick_sensitivity",
    "settings_right_stick_sensitivity"
)

private val GYRO_ROWS = setOf(
    "gyro-mode",
    "gyro-stick",
    "gyro-unavailable",
    "gyro-sensitivity",
    "gyro-smoothing",
    "gyro-invert-x",
    "gyro-invert-y"
)
