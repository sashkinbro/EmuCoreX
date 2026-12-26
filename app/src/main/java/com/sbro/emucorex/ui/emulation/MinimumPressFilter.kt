// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import com.sbro.emucorex.data.PadKeys

/**
 * Keeps a very short on-screen button tap pressed for at least [minimumMillis], so the game sees it.
 *
 * The core polls the pad once per emulated frame and shows a press that began and ended between
 * two polls for exactly one poll. Many games act on input less often than that: on a tablet, God
 * of War II took 3 of 12 quick taps on the touch d-pad and 8 of 8 presses of 100 ms. 40 ms is two
 * frames at 50 and at 60 Hz; any real tap is still a tap.
 *
 * Only digital buttons of the touch controls go through here, before the input remapper: stick
 * directions stay immediate, the coin and service keys are counted per press by the core, and a
 * gamepad's turbo (generated later, from a held key) keeps its exact timing.
 *
 * Main thread only. A tap allocates one callback; a move or a long press allocates nothing.
 */
internal class MinimumPressFilter(
    private val minimumMillis: Long = DEFAULT_MINIMUM_MILLIS,
    private val clock: () -> Long,
    private val postDelayed: (delayMillis: Long, Runnable) -> Unit,
    private val removeCallbacks: (Runnable) -> Unit,
    private val send: (padIndex: Int, keyCode: Int, range: Int, pressed: Boolean) -> Unit
) {
    private val pressedAt = LongArray(PADS * KEYS) { NOT_PRESSED }
    private val pendingRelease = arrayOfNulls<Runnable>(PADS * KEYS)

    fun input(padIndex: Int, keyCode: Int, range: Int, pressed: Boolean) {
        if (!holdsMinimum(keyCode) || padIndex !in 0 until PADS) {
            send(padIndex, keyCode, range, pressed)
            return
        }
        val slot = padIndex * KEYS + keyCode
        if (pressed) {
            // Pressed again before a delayed release went out: the button simply stays down.
            pendingRelease[slot]?.let { removeCallbacks(it) }
            pendingRelease[slot] = null
            pressedAt[slot] = clock()
            send(padIndex, keyCode, range, true)
            return
        }
        val since = pressedAt[slot]
        val held = if (since == NOT_PRESSED) minimumMillis else clock() - since
        if (held >= minimumMillis) {
            pressedAt[slot] = NOT_PRESSED
            send(padIndex, keyCode, range, false)
            return
        }
        if (pendingRelease[slot] != null) return
        val release = Runnable {
            pendingRelease[slot] = null
            pressedAt[slot] = NOT_PRESSED
            send(padIndex, keyCode, range, false)
        }
        pendingRelease[slot] = release
        postDelayed(minimumMillis - held, release)
    }

    /** Sends every delayed release now (menu opened, game paused or stopped). */
    fun flush() {
        for (slot in pendingRelease.indices) {
            val release = pendingRelease[slot] ?: continue
            removeCallbacks(release)
            release.run()
        }
    }

    internal companion object {
        const val DEFAULT_MINIMUM_MILLIS = 40L
        private const val NOT_PRESSED = Long.MIN_VALUE
        private const val PADS = 8
        // Key codes are small (PadKeys, at most 131): one slot per code and pad.
        private const val KEYS = 132

        private const val GUN_TRIGGER = 125
        private const val GUN_RECALIBRATE = 128

        /** Digital buttons and the light gun's held buttons; never stick directions, coin or service. */
        fun holdsMinimum(keyCode: Int): Boolean = when (keyCode) {
            PadKeys.UP, PadKeys.DOWN, PadKeys.LEFT, PadKeys.RIGHT -> true
            in PadKeys.CROSS..PadKeys.SELECT -> true
            in GUN_TRIGGER..GUN_RECALIBRATE -> true
            else -> false
        }
    }
}
