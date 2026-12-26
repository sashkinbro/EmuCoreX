// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import kotlin.math.min
import kotlin.math.roundToInt

/**
 * The "Display resolution" option: how large a picture the GPU has to deliver to the screen. Below the screen's
 * own size the game surface gets fewer pixels and the display hardware stretches it, so every pass that fills
 * the whole surface costs less.
 */
object DisplayResolution {
    /** As many pixels as the screen has. */
    const val SCREEN = 0
    private const val MAX = 3

    /** Lines in a full PS2 picture. */
    private const val PS2_LINES = 448

    /** The choices in the order the lists show them, the screen first and then upwards; [SCREEN] takes a translated name. */
    fun options(screenLabel: String): List<Pair<Int, String>> =
        listOf(SCREEN to screenLabel) + (1..MAX).map { it to "${it}x PS2" }

    fun coerce(value: Int): Int = value.coerceIn(SCREEN, MAX)

    /**
     * The surface size for a view of [viewWidth] x [viewHeight], or null when the surface should simply follow the
     * view. The game picture, not the view, gets the chosen number of lines: held upright, a phone shows it across
     * its width, and counting the view's short side would leave it with fewer lines than the PS2 draws.
     */
    fun surfaceSize(value: Int, viewWidth: Int, viewHeight: Int): Pair<Int, Int>? {
        val multiplier = coerce(value)
        if (multiplier == SCREEN || viewWidth <= 0 || viewHeight <= 0) return null
        val pictureLines = min(viewHeight.toFloat(), viewWidth * 3f / 4f)
        val scale = PS2_LINES * multiplier / pictureLines
        if (scale >= 1f) return null
        return even(viewWidth * scale) to even(viewHeight * scale)
    }

    private fun even(value: Float): Int = ((value / 2f).roundToInt() * 2).coerceAtLeast(2)
}

/** Converts between the pixels of the game surface, which the core works in, and those of its view on the screen. */
object GameSurfaceScale {
    private class Scale(val x: Float, val y: Float)

    @Volatile
    private var surfacePerView = Scale(1f, 1f)

    fun update(surfaceWidth: Int, surfaceHeight: Int, viewWidth: Int, viewHeight: Int) {
        surfacePerView = if (surfaceWidth > 0 && surfaceHeight > 0 && viewWidth > 0 && viewHeight > 0) {
            Scale(surfaceWidth.toFloat() / viewWidth, surfaceHeight.toFloat() / viewHeight)
        } else {
            Scale(1f, 1f)
        }
    }

    /** A left, top, right, bottom rectangle from the core, in view pixels. */
    fun rectToView(rect: FloatArray): FloatArray {
        val scale = surfacePerView
        if (rect.size < 4 || (scale.x == 1f && scale.y == 1f)) return rect
        return floatArrayOf(rect[0] / scale.x, rect[1] / scale.y, rect[2] / scale.x, rect[3] / scale.y)
    }

    fun toSurfaceX(viewX: Float): Float = viewX * surfacePerView.x

    fun toSurfaceY(viewY: Float): Float = viewY * surfacePerView.y
}
