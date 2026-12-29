// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common

import android.os.SystemClock
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import com.sbro.emucorex.core.AppMotion
import com.sbro.emucorex.core.MotionKind
import com.sbro.emucorex.core.UiSoundManager

@Composable
fun rememberDebouncedClick(
    debounceMillis: Long = 550L,
    onClick: () -> Unit
): () -> Unit {
    val gate = remember { ClickGate(debounceMillis) }
    return remember(onClick, debounceMillis) {
        {
            if (gate.tryAcquire()) {
                // Central UI press sound; a no-op unless the user enabled one in Settings.
                UiSoundManager.onUiInteraction()
                onClick()
            }
        }
    }
}

private class ClickGate(
    private val debounceMillis: Long
) {
    private var lastClickTimestamp: Long = 0L

    fun tryAcquire(): Boolean {
        val now = SystemClock.elapsedRealtime()
        // A slow change of screens leaves the old one under the finger for longer.
        val pause = maxOf(debounceMillis, (debounceMillis * AppMotion.total(MotionKind.SCREENS)).toLong())
        if (now - lastClickTimestamp < pause) return false
        lastClickTimestamp = now
        return true
    }
}
