// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

/**
 * The last value one input source (an on-screen stick, a touchscreen stick gesture, the gyroscope)
 * sent for each pad key. A stick reports every finger move, but most moves leave most of its four
 * directions unchanged; those repeats are dropped instead of crossing into the core (plan C4).
 *
 * Main thread only, like the touch handlers that use it. No allocation per event.
 */
internal class PadKeyEmitCache {
    private val last = IntArray(KEY_SLOTS) { UNSENT }

    private var centred = false

    /**
     * True once each time the stick comes back to the centre ([atCentre] after a call with it
     * false): that call then sends its whole neutral state with force, as before the cache, since
     * another source may have moved the same keys meanwhile. Resting at the centre sends nothing more.
     */
    fun returnsToCentre(atCentre: Boolean): Boolean {
        val returning = atCentre && !centred
        centred = atCentre
        return returning
    }

    /** Sends [value] for [key] unless this source already sent exactly that value, or [force] is set. */
    fun emit(key: Int, value: Int, onPadInput: (Int, Int, Boolean) -> Unit, force: Boolean = false) {
        if (key in 0 until KEY_SLOTS) {
            if (last[key] == value && !force) return
            last[key] = value
        }
        onPadInput(key, value, value > 0)
    }

    /** Forget what was sent: the next value of every key goes through. */
    fun reset() {
        last.fill(UNSENT)
        centred = false
    }

    private companion object {
        const val KEY_SLOTS = 256
        const val UNSENT = -1
    }
}
