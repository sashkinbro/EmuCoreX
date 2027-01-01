// SPDX-FileCopyrightText: 2027 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import androidx.annotation.StringRes
import com.sbro.emucorex.R

/** The four color sliders, 1 to 100 each. At 50 a slider leaves the game's picture as it is. */
data class PictureColors(
    val brightness: Int = NEUTRAL,
    val contrast: Int = NEUTRAL,
    val saturation: Int = NEUTRAL,
    val gamma: Int = NEUTRAL
) {
    val isActive: Boolean
        get() = brightness != NEUTRAL || contrast != NEUTRAL || saturation != NEUTRAL || gamma != NEUTRAL

    fun coerced() = PictureColors(
        brightness.coerceIn(1, 100), contrast.coerceIn(1, 100), saturation.coerceIn(1, 100), gamma.coerceIn(1, 100)
    )

    companion object {
        const val NEUTRAL = 50
    }
}

/** Ready-made looks: each one only sets the four sliders. */
enum class ColorPreset(val id: Int, @param:StringRes val title: Int, val colors: PictureColors) {
    /** Games were drawn for a TV tube, which shows the dark and middle tones deeper and the colors richer than a phone. */
    PS2(0, R.string.color_preset_ps2, PictureColors(brightness = 52, contrast = 51, saturation = 57, gamma = 46)),
    ORIGINAL(1, R.string.color_preset_original, PictureColors()),
    VIVID(2, R.string.color_preset_vivid, PictureColors(brightness = 52, contrast = 53, saturation = 65, gamma = 47)),
    SOFT(3, R.string.color_preset_soft, PictureColors(brightness = 50, contrast = 47, saturation = 47, gamma = 53)),
    CINEMA(4, R.string.color_preset_cinema, PictureColors(brightness = 51, contrast = 52, saturation = 44, gamma = 44)),
    BRIGHT(5, R.string.color_preset_bright, PictureColors(brightness = 54, contrast = 50, saturation = 54, gamma = 57));

    companion object {
        val DEFAULT = PS2

        /** What a row of presets marks when the sliders stand somewhere of their own. */
        const val CUSTOM_ID = -1

        fun idOf(brightness: Int, contrast: Int, saturation: Int, gamma: Int): Int =
            entries.firstOrNull { it.colors == PictureColors(brightness, contrast, saturation, gamma) }?.id ?: CUSTOM_ID

        fun byId(id: Int): ColorPreset? = entries.firstOrNull { it.id == id }
    }
}
