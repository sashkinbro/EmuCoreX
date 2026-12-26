// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common

import android.view.InputDevice
import android.view.KeyEvent
import android.view.KeyboardShortcutGroup
import android.view.Menu
import android.view.MotionEvent
import android.view.Window
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.window.DialogWindowProvider
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.KeyboardMouseManager

/**
 * A dialog is a window of its own, so the activity never sees what is pressed while it is open. Put inside a dialog, this
 * hands buttons, triggers, sticks and mouse buttons to a binding that waits for one.
 */
@Composable
internal fun BindingCaptureInput() {
    val window = (LocalView.current.parent as? DialogWindowProvider)?.window ?: return
    DisposableEffect(window) {
        val original = window.callback
        val capturing = original?.let(::BindingCaptureCallback)
        if (capturing != null) window.callback = capturing
        onDispose {
            if (capturing != null && window.callback === capturing) window.callback = original
        }
    }
}

private class BindingCaptureCallback(private val original: Window.Callback) : Window.Callback by original {
    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        KeyboardMouseManager.handleKeyBindingCapture(event) ||
            GamepadManager.handleBindingCapture(event) ||
            original.dispatchKeyEvent(event)

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean =
        KeyboardMouseManager.handleMouseBindingCapture(event) ||
            GamepadManager.handleMotionBindingCapture(event) ||
            original.dispatchGenericMotionEvent(event)

    // A finger must still reach the dialog's own buttons.
    override fun dispatchTouchEvent(event: MotionEvent): Boolean =
        event.isFromSource(InputDevice.SOURCE_MOUSE) && KeyboardMouseManager.handleMouseBindingCapture(event) ||
            original.dispatchTouchEvent(event)

    // Delegation leaves out the methods that have a body in the interface.
    override fun onProvideKeyboardShortcuts(data: MutableList<KeyboardShortcutGroup>?, menu: Menu?, deviceId: Int) =
        original.onProvideKeyboardShortcuts(data, menu, deviceId)

    override fun onPointerCaptureChanged(hasCapture: Boolean) = original.onPointerCaptureChanged(hasCapture)
}
