// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import android.os.Build
import android.view.InputDevice
import android.view.View
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.platform.LocalView

/** The input source classes the fast control response mode delivers unbuffered. */
internal const val UNBUFFERED_INPUT_SOURCES = InputDevice.SOURCE_CLASS_POINTER or InputDevice.SOURCE_CLASS_JOYSTICK

/**
 * Fast control response (plan step 9, C9). Android normally batches touch moves and gamepad
 * stick moves and hands them to the app once per display frame; with [enabled] they reach the
 * game as soon as they arrive. Measured on a phone and a tablet: a move reaches the app about
 * 4 ms sooner (p50 5.0 -> 0.8 ms above the minimum). The cost is one main-thread dispatch per
 * input sample instead of one per frame while a finger or stick moves.
 *
 * Keys are never batched, so buttons are not affected; triggers and a d-pad that are axes are. Applies while this composable
 * is in the composition; leaving the game or turning the option off restores batching.
 */
@Composable
internal fun UnbufferedGameInput(enabled: Boolean) {
    val view = LocalView.current
    DisposableEffect(view, enabled) {
        applyUnbufferedInput(view, if (enabled) UNBUFFERED_INPUT_SOURCES else 0)
        onDispose { applyUnbufferedInput(view, 0) }
    }
}

internal fun applyUnbufferedInput(view: View, sources: Int) {
    // View.requestUnbufferedDispatch(int) exists from API 30; older systems keep batching.
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
        view.requestUnbufferedDispatch(sources)
    }
}
