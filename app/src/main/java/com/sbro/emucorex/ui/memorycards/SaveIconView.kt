// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.memorycards

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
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
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.util.VelocityTracker
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import com.sbro.emucorex.core.AppMotion
import com.sbro.emucorex.core.MotionKind
import com.sbro.emucorex.data.memcard.SaveIcon
import com.sbro.emucorex.data.memcard.SaveTitle
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.sin
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext

/** A screen full of icons is drawn by no more than two threads, whatever the device. */
private val iconPainters = Dispatchers.Default.limitedParallelism(2)
private const val FRAME_MS = 33L

/** In seconds: after a break the icon goes on, it does not jump. */
private const val LONGEST_STEP = 0.25f
private const val MOST_PIXELS = 512

/**
 * How a single icon stands. It turns by itself, as the chosen save on the console does. A finger turns and tips it
 * and can throw it round; left alone, it slows down to its own pace and straightens up.
 */
@Stable
internal class IconSpin {
    var turn = 0f
        private set
    var tilt = 0f
        private set
    private var turnSpeed = OWN_SPEED
    private var tiltSpeed = 0f
    private var held = false
    private var last = 0L

    fun hold() {
        held = true
        turnSpeed = 0f
        tiltSpeed = 0f
    }

    /** By radians: to the right and down. What is in front goes where the finger goes. */
    fun drag(right: Float, down: Float) {
        turn -= right
        tilt = (tilt + down).coerceIn(-MOST_TILT, MOST_TILT)
    }

    /** With the speed the finger had, in radians a second. */
    fun release(right: Float, down: Float) {
        held = false
        turnSpeed = (-right).coerceIn(-MOST_SPEED, MOST_SPEED)
        tiltSpeed = down.coerceIn(-MOST_SPEED, MOST_SPEED)
    }

    /** Moves on to [now], in nanoseconds; [still] leaves only what the finger does. */
    fun step(now: Long, still: Boolean) {
        val seconds = if (last == 0L) 0f else ((now - last) / 1e9f).coerceIn(0f, 0.1f)
        last = now
        if (held) return
        val own = if (still) 0f else OWN_SPEED
        turnSpeed = own + (turnSpeed - own) * exp(-seconds * 2.2f)
        tiltSpeed *= exp(-seconds * 5f)
        turn = (turn + turnSpeed * seconds) % (2 * PI.toFloat())
        tilt = ((tilt + tiltSpeed * seconds) * exp(-seconds * 0.7f)).coerceIn(-MOST_TILT, MOST_TILT)
    }

    private companion object {
        const val OWN_SPEED = 0.8f
        const val MOST_SPEED = 14f
        const val MOST_TILT = 1.4f
    }
}

/** Lets a finger turn the icon: its whole width is a bit more than half a turn. */
internal fun Modifier.turnsIcon(spin: IconSpin): Modifier = pointerInput(spin) {
    val pace = 3.5f / size.width.coerceAtLeast(1)
    val speed = VelocityTracker()
    detectDragGestures(
        onDragStart = {
            speed.resetTracking()
            spin.hold()
        },
        onDragEnd = { speed.calculateVelocity().let { spin.release(it.x * pace, it.y * pace) } },
        onDragCancel = { spin.release(0f, 0f) }
    ) { change, amount ->
        speed.addPosition(change.uptimeMillis, change.position)
        change.consume()
        spin.drag(amount.x * pace, amount.y * pace)
    }
}

/**
 * The icon of a save, moving as on the console. It sways where it stands; with [spin] it stands as that says instead.
 * [seed] keeps neighbours from moving in step.
 */
@Composable
internal fun SaveIconView(
    icon: SaveIcon,
    light: SaveTitle?,
    modifier: Modifier = Modifier,
    seed: Int = 0,
    spin: IconSpin? = null
) {
    val pace by rememberUpdatedState(AppMotion.total(MotionKind.DECORATIONS))
    val still = pace == 0f
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    var size by remember { mutableIntStateOf(0) }
    var picture by remember(icon) { mutableStateOf<ImageBitmap?>(null) }

    LaunchedEffect(icon, light, size, still, spin) {
        if (size == 0) return@LaunchedEffect
        val painter = icon.Painter(size)
        // One is on the screen while the other is drawn.
        val bitmaps = List(2) { Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888) }
        val pictures = bitmaps.map { it.asImageBitmap() }
        var next = 0
        var moved = (seed and 0xFF) * 0.05f
        var last = System.nanoTime()
        lifecycle.repeatOnLifecycle(Lifecycle.State.RESUMED) {
            while (true) {
                val began = System.nanoTime()
                // Counted by steps, so that another speed goes on from where the icon stands.
                if (pace > 0f) moved += ((began - last) / 1e9f).coerceAtMost(LONGEST_STEP) / pace
                last = began
                val seconds = if (still) 0f else moved
                spin?.step(began, still)
                val angle = spin?.turn ?: if (still) 0.35f else sin(seconds * 0.9f) * 0.6f
                val tilt = spin?.tilt ?: 0f
                withContext(iconPainters) {
                    painter.draw(seconds, angle, light, tilt)
                    currentCoroutineContext().ensureActive()
                    bitmaps[next].setPixels(painter.pixels, 0, size, 0, 0, size, size)
                }
                picture = pictures[next]
                next = 1 - next
                if (still && spin == null) break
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
