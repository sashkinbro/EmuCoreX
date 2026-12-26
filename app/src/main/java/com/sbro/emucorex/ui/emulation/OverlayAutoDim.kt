// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.AnimationVector1D
import androidx.compose.animation.core.tween
import androidx.compose.runtime.snapshotFlow
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/**
 * Dims the on-screen controls after [run]'s idle time and wakes them on the next touch.
 *
 * A touch while the controls are awake only stores a time: no state write, no coroutine, no
 * animation frame. The timer checks that time when it runs out and sleeps again for what is left.
 * Only a touch on dimmed controls sends a wake signal. The earlier version restarted coroutines
 * and a wake animation on every pointer move, about half a millisecond of main-thread work per
 * frame while a finger was on the stick.
 *
 * Timing is unchanged: dimming starts [run]'s idle seconds after the last touch and takes 600 ms;
 * waking takes 120 ms; a new dim level applies while dimmed.
 */
internal class OverlayAutoDim(private val nanoTime: () -> Long = System::nanoTime) {
    @Volatile
    private var lastTouchNanos = nanoTime()

    @Volatile
    private var dimmed = false

    private val wake = Channel<Unit>(Channel.CONFLATED)

    /** Wake signals sent so far: one per touch on dimmed controls, none while they are awake. */
    @Volatile
    internal var wakeSignals = 0
        private set

    /** Called from pointer handlers on every event: keep it to a field write. */
    fun touch() {
        lastTouchNanos = nanoTime()
        if (dimmed) {
            dimmed = false
            wakeSignals++
            wake.trySend(Unit)
        }
    }

    /**
     * Runs until cancelled. [factor] goes to 1 while awake and to [dimLevelPercent] / 100 while
     * idle; [dimLevelPercent] is read in a snapshot flow, so a state read there is followed.
     * With [idleSeconds] <= 0 the controls stay awake.
     */
    suspend fun run(
        idleSeconds: Int,
        factor: Animatable<Float, AnimationVector1D>,
        dimLevelPercent: () -> Int
    ) {
        dimmed = false
        wake.tryReceive()
        if (idleSeconds <= 0) {
            factor.animateTo(1f, tween(durationMillis = WAKE_MS))
            return
        }
        val idleNanos = idleSeconds * 1_000_000_000L
        lastTouchNanos = nanoTime()
        coroutineScope {
            while (isActive) {
                val wakeAnimation = if (factor.value != 1f) {
                    launch { factor.animateTo(1f, tween(durationMillis = WAKE_MS)) }
                } else {
                    null
                }
                // Awake: sleep until the last touch is idleSeconds old.
                while (true) {
                    val left = idleNanos - (nanoTime() - lastTouchNanos)
                    if (left <= 0L) break
                    delay((left + 999_999L) / 1_000_000L)
                }
                wakeAnimation?.join()
                // Idle: dim, follow the level, until a touch wakes the controls.
                dimmed = true
                if (nanoTime() - lastTouchNanos < idleNanos) {
                    // A touch landed between the check and the flag: stay awake.
                    dimmed = false
                    wake.tryReceive()
                    continue
                }
                val dimming = launch {
                    snapshotFlow(dimLevelPercent).collect { level ->
                        factor.animateTo(level / 100f, tween(durationMillis = DIM_MS))
                    }
                }
                wake.receive()
                dimming.cancel()
            }
        }
    }

    private companion object {
        const val WAKE_MS = 120
        const val DIM_MS = 600
    }
}
