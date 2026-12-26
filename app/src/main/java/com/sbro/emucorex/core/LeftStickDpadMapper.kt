// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

/**
 * Maps normalized left-stick `(x, y)` coordinates into 8-way D-Pad directions.
 * A per-axis threshold makes cardinal and diagonal inputs (such as quarter-circle
 * and 360-degree motions) responsive while filtering small stick drift.
 */
object LeftStickDpadMapper {
    const val DEFAULT_DEADZONE = 0.35f

    data class DpadDirections(
        val up: Boolean = false,
        val right: Boolean = false,
        val down: Boolean = false,
        val left: Boolean = false
    ) {
        companion object {
            val NONE = DpadDirections()
        }
    }

    fun map(
        x: Float,
        y: Float,
        deadzone: Float = DEFAULT_DEADZONE
    ): DpadDirections {
        val threshold = deadzone.coerceIn(0.05f, 0.95f)
        val clampedX = x.coerceIn(-1f, 1f)
        val clampedY = y.coerceIn(-1f, 1f)
        return DpadDirections(
            up = clampedY <= -threshold,
            right = clampedX >= threshold,
            down = clampedY >= threshold,
            left = clampedX <= -threshold
        )
    }
}
