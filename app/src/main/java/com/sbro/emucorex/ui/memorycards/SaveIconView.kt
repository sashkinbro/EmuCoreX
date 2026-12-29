// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.memorycards

import android.graphics.Bitmap
import android.provider.Settings
import androidx.compose.foundation.Canvas
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import com.sbro.emucorex.data.memcard.SaveIcon
import com.sbro.emucorex.data.memcard.SaveTitle
import kotlin.math.sin
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext

/** A screen full of icons is drawn by no more than two threads, whatever the device. */
private val iconPainters = Dispatchers.Default.limitedParallelism(2)
private const val FRAME_MS = 33L
private const val MOST_PIXELS = 512

/**
 * The icon of a save, moving as on the console. It sways where it stands; with [turn] it is turned by that many
 * radians instead, asked for with every picture. [seed] keeps neighbours from moving in step.
 */
@Composable
internal fun SaveIconView(
    icon: SaveIcon,
    light: SaveTitle?,
    modifier: Modifier = Modifier,
    seed: Int = 0,
    turn: (() -> Float)? = null
) {
    val resolver = LocalContext.current.contentResolver
    val still = remember { runCatching { Settings.Global.getFloat(resolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f }.getOrDefault(false) }
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val latestTurn = rememberUpdatedState(turn)
    var size by remember { mutableIntStateOf(0) }
    var picture by remember(icon) { mutableStateOf<ImageBitmap?>(null) }

    LaunchedEffect(icon, light, size, still) {
        if (size == 0) return@LaunchedEffect
        val painter = icon.Painter(size)
        // One is on the screen while the other is drawn.
        val bitmaps = List(2) { Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888) }
        val pictures = bitmaps.map { it.asImageBitmap() }
        var next = 0
        val start = System.nanoTime() - (seed and 0xFF) * 50_000_000L
        lifecycle.repeatOnLifecycle(Lifecycle.State.RESUMED) {
            while (true) {
                val began = System.nanoTime()
                val seconds = if (still) 0f else (began - start) / 1e9f
                val angle = latestTurn.value?.invoke() ?: if (still) 0.35f else sin(seconds * 0.9f) * 0.6f
                withContext(iconPainters) {
                    painter.draw(seconds, angle, light)
                    currentCoroutineContext().ensureActive()
                    bitmaps[next].setPixels(painter.pixels, 0, size, 0, 0, size, size)
                }
                picture = pictures[next]
                next = 1 - next
                if (still && latestTurn.value == null) break
                delay((FRAME_MS - (System.nanoTime() - began) / 1_000_000).coerceAtLeast(4))
            }
        }
    }

    Canvas(modifier.onSizeChanged { size = minOf(it.width, it.height, MOST_PIXELS) }) {
        val shown = picture ?: return@Canvas
        val side = minOf(this.size.width, this.size.height).toInt()
        drawImage(
            image = shown,
            dstOffset = IntOffset(((this.size.width - side) / 2).toInt(), ((this.size.height - side) / 2).toInt()),
            dstSize = IntSize(side, side),
            filterQuality = FilterQuality.Medium
        )
    }
}

/** The four colours a save wants behind its icon, one in every corner. */
internal fun Modifier.saveBackground(title: SaveTitle?, alpha: Float = 1f): Modifier {
    if (title == null) return this
    val side = 16
    val pixels = IntArray(side * side) { i ->
        val x = (i % side) / (side - 1f)
        val y = (i / side) / (side - 1f)
        var colour = 0xFF
        for (part in 0 until 3) {
            fun corner(at: Int) = title.background[at * 3 + part]
            val upper = corner(0) + (corner(1) - corner(0)) * x
            val lower = corner(2) + (corner(3) - corner(2)) * x
            colour = (colour shl 8) or ((upper + (lower - upper) * y) * 255).toInt().coerceIn(0, 255)
        }
        colour
    }
    val image = Bitmap.createBitmap(pixels, side, side, Bitmap.Config.ARGB_8888).asImageBitmap()
    return drawBehind {
        drawImage(image, dstSize = IntSize(size.width.toInt() + 1, size.height.toInt() + 1), alpha = alpha, filterQuality = FilterQuality.Low)
    }
}
