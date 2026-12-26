// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import androidx.compose.runtime.staticCompositionLocalOf
import com.sbro.emucorex.data.AppPreferences
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sin

/** How the on-screen sticks respond: where they appear, their dead zone, curve and 8-way snapping. */
data class TouchStickFeel(
    val floatingLeft: Boolean = false,
    val floatingRight: Boolean = false,
    val deadzonePercent: Int = AppPreferences.DEFAULT_TOUCH_STICK_DEADZONE,
    val response: Int = AppPreferences.TOUCH_STICK_RESPONSE_LINEAR,
    val snap8: Boolean = false
) {
    val deadzone: Float get() = deadzonePercent.coerceIn(0, AppPreferences.MAX_TOUCH_STICK_DEADZONE) / 100f

    /** Applies the response curve and 8-way snapping to a stick vector in [-1, 1]. */
    fun shape(x: Float, y: Float): Pair<Float, Float> {
        val magnitude = hypot(x, y).coerceAtMost(1f)
        if (magnitude <= 0f) return 0f to 0f
        val curved = when (response) {
            AppPreferences.TOUCH_STICK_RESPONSE_PRECISE -> magnitude.pow(2f)
            AppPreferences.TOUCH_STICK_RESPONSE_FAST -> magnitude.pow(0.6f)
            else -> magnitude
        }
        var angle = atan2(y, x)
        if (snap8) {
            val step = (Math.PI / 4).toFloat()
            angle = (angle / step).roundToInt() * step
        }
        return (cos(angle) * curved) to (sin(angle) * curved)
    }

    val isIdentity: Boolean get() = response == AppPreferences.TOUCH_STICK_RESPONSE_LINEAR && !snap8

    companion object {
        /** Read by the non-composable stick dispatch; the overlay keeps it in step with settings. */
        @Volatile
        var current: TouchStickFeel = TouchStickFeel()
    }
}

val LocalTouchStickFeel = staticCompositionLocalOf { TouchStickFeel() }
