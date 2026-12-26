// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common

import android.graphics.Rect
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import androidx.compose.runtime.Composable
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.InputModeManager
import androidx.compose.ui.platform.LocalInputModeManager
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.input.pointer.pointerInteropFilter
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.LocalView
import kotlin.math.abs
import kotlin.math.hypot

enum class GamepadUiDirection {
    Up,
    Down,
    Left,
    Right
}

private data class GamepadNavigationRegistration(
    val token: Any,
    val onMove: (GamepadUiDirection) -> Boolean,
    val onBack: (() -> Boolean)?
)

private data class GamepadMenuRegistration(
    val token: Any,
    val onMenu: () -> Unit
)

private data class GamepadShoulderRegistration(
    val token: Any,
    val onPrevious: () -> Unit,
    val onNext: () -> Unit
)

private data class GamepadFirstFocusRegistration(
    val token: Any,
    val requester: FocusRequester
)

object GamepadUiInputRouter {
    private const val AXIS_PRESS_THRESHOLD = 0.62f
    private const val AXIS_RELEASE_THRESHOLD = 0.34f
    private const val AXIS_REPEAT_MS = 170L

    private val lock = Any()
    private val navigationRegistrations = mutableListOf<GamepadNavigationRegistration>()
    private val menuRegistrations = mutableListOf<GamepadMenuRegistration>()
    private val shoulderRegistrations = mutableListOf<GamepadShoulderRegistration>()
    private var focusedSlider: Pair<Any, (Boolean) -> Unit>? = null
    private val firstFocusRegistrations = mutableListOf<GamepadFirstFocusRegistration>()
    private var lastAxisDirection: GamepadUiDirection? = null
    private var lastAxisEventTimeMs: Long = 0L

    fun registerNavigation(
        token: Any,
        onMove: (GamepadUiDirection) -> Boolean,
        onBack: (() -> Boolean)? = null
    ) {
        synchronized(lock) {
            navigationRegistrations.removeAll { it.token === token }
            navigationRegistrations += GamepadNavigationRegistration(token, onMove, onBack)
        }
    }

    fun unregisterNavigation(token: Any) {
        synchronized(lock) {
            navigationRegistrations.removeAll { it.token === token }
            resetAxisStateLocked()
        }
    }

    fun registerMenuAction(token: Any, onMenu: () -> Unit) {
        synchronized(lock) {
            menuRegistrations.removeAll { it.token === token }
            menuRegistrations += GamepadMenuRegistration(token, onMenu)
        }
    }

    fun unregisterMenuAction(token: Any) {
        synchronized(lock) {
            menuRegistrations.removeAll { it.token === token }
        }
    }

    fun registerShoulderActions(
        token: Any,
        onPrevious: () -> Unit,
        onNext: () -> Unit
    ) {
        synchronized(lock) {
            shoulderRegistrations.removeAll { it.token === token }
            shoulderRegistrations += GamepadShoulderRegistration(token, onPrevious, onNext)
        }
    }

    fun unregisterShoulderActions(token: Any) {
        synchronized(lock) {
            shoulderRegistrations.removeAll { it.token === token }
        }
    }

    fun registerFirstFocus(token: Any, requester: FocusRequester) {
        synchronized(lock) {
            firstFocusRegistrations.removeAll { it.token === token }
            firstFocusRegistrations += GamepadFirstFocusRegistration(token, requester)
        }
    }

    fun unregisterFirstFocus(token: Any) {
        synchronized(lock) {
            firstFocusRegistrations.removeAll { it.token === token }
        }
    }

    /** While a slider has the focus, left and right change its value instead of moving the focus. */
    fun registerSlider(token: Any, onStep: (forward: Boolean) -> Unit) {
        synchronized(lock) { focusedSlider = token to onStep }
    }

    fun unregisterSlider(token: Any) {
        synchronized(lock) { if (focusedSlider?.first === token) focusedSlider = null }
    }

    private fun move(direction: GamepadUiDirection): Boolean {
        val slider = synchronized(lock) { focusedSlider?.second }
        if (slider != null && (direction == GamepadUiDirection.Left || direction == GamepadUiDirection.Right)) {
            slider(direction == GamepadUiDirection.Right)
            return true
        }
        return activeNavigation()?.onMove?.invoke(direction) == true
    }

    /** Gives the focus to what the newest screen or panel starts from; false if there is nothing. */
    internal fun requestFirstFocus(): Boolean {
        val requester = synchronized(lock) { firstFocusRegistrations.lastOrNull()?.requester } ?: return false
        return runCatching { requester.requestFocus() }.getOrDefault(false)
    }

    fun handleKeyEvent(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN) return false

        keyDirection(event.keyCode)?.let { direction ->
            return move(direction)
        }

        if (event.repeatCount > 0) return false

        return when (event.keyCode) {
            KeyEvent.KEYCODE_BUTTON_B,
            KeyEvent.KEYCODE_BUTTON_2,
            KeyEvent.KEYCODE_ESCAPE,
            KeyEvent.KEYCODE_BACK -> activeNavigation()?.onBack?.invoke() == true
            KeyEvent.KEYCODE_MENU,
            KeyEvent.KEYCODE_BUTTON_MODE,
            KeyEvent.KEYCODE_BUTTON_START,
            KeyEvent.KEYCODE_BUTTON_10 -> invokeMenuAction()
            KeyEvent.KEYCODE_BUTTON_L1,
            KeyEvent.KEYCODE_BUTTON_5 -> invokeShoulderAction(previous = true)
            KeyEvent.KEYCODE_BUTTON_R1,
            KeyEvent.KEYCODE_BUTTON_6 -> invokeShoulderAction(previous = false)
            else -> false
        }
    }

    fun handleEmulationOverlayKeyEvent(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN || event.repeatCount > 0) return false
        return when (event.keyCode) {
            KeyEvent.KEYCODE_MENU -> invokeMenuAction()
            // A bound Mode button belongs to the game mapping, not to the overlay menu.
            KeyEvent.KEYCODE_BUTTON_MODE -> if (GamepadManager.isKeyBound(event)) false else invokeMenuAction()
            else -> false
        }
    }

    fun handleMotionEvent(event: MotionEvent): Boolean {
        if (event.actionMasked != MotionEvent.ACTION_MOVE) return false
        val direction = resolveAxisDirection(event)
        if (direction == null) {
            synchronized(lock) {
                resetAxisStateLocked()
            }
            return false
        }

        val now = SystemClock.elapsedRealtime()
        val shouldTrigger = synchronized(lock) {
            val trigger = direction != lastAxisDirection ||
                (now - lastAxisEventTimeMs) >= AXIS_REPEAT_MS
            if (trigger) {
                lastAxisDirection = direction
                lastAxisEventTimeMs = now
            }
            trigger
        }
        if (!shouldTrigger) return true

        return move(direction)
    }

    fun shouldMapToPrimaryClick(event: KeyEvent): Boolean {
        return event.keyCode == KeyEvent.KEYCODE_BUTTON_A ||
            event.keyCode == KeyEvent.KEYCODE_BUTTON_1
    }

    private fun keyDirection(keyCode: Int): GamepadUiDirection? {
        return when (keyCode) {
            KeyEvent.KEYCODE_DPAD_UP -> GamepadUiDirection.Up
            KeyEvent.KEYCODE_DPAD_DOWN -> GamepadUiDirection.Down
            KeyEvent.KEYCODE_DPAD_LEFT -> GamepadUiDirection.Left
            KeyEvent.KEYCODE_DPAD_RIGHT -> GamepadUiDirection.Right
            else -> null
        }
    }

    private fun resolveAxisDirection(event: MotionEvent): GamepadUiDirection? {
        val vectors = listOf(
            AxisVector(event.getAxisValue(MotionEvent.AXIS_HAT_X), event.getAxisValue(MotionEvent.AXIS_HAT_Y)),
            AxisVector(event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y))
        )
        val strongest = vectors.maxByOrNull { hypot(it.x.toDouble(), it.y.toDouble()) } ?: return null
        if (abs(strongest.x) < AXIS_RELEASE_THRESHOLD && abs(strongest.y) < AXIS_RELEASE_THRESHOLD) {
            return null
        }
        if (abs(strongest.x) < AXIS_PRESS_THRESHOLD && abs(strongest.y) < AXIS_PRESS_THRESHOLD) {
            return lastAxisDirection
        }
        return if (abs(strongest.x) >= abs(strongest.y)) {
            if (strongest.x < 0f) GamepadUiDirection.Left else GamepadUiDirection.Right
        } else {
            if (strongest.y < 0f) GamepadUiDirection.Up else GamepadUiDirection.Down
        }
    }

    private fun activeNavigation(): GamepadNavigationRegistration? {
        return synchronized(lock) { navigationRegistrations.lastOrNull() }
    }

    private fun invokeMenuAction(): Boolean {
        val action = synchronized(lock) { menuRegistrations.lastOrNull()?.onMenu } ?: return false
        action()
        return true
    }

    private fun invokeShoulderAction(previous: Boolean): Boolean {
        val registration = synchronized(lock) { shoulderRegistrations.lastOrNull() } ?: return false
        if (previous) {
            registration.onPrevious()
        } else {
            registration.onNext()
        }
        return true
    }

    private fun resetAxisStateLocked() {
        lastAxisDirection = null
        lastAxisEventTimeMs = 0L
    }

    private data class AxisVector(val x: Float, val y: Float)
}

@Composable
fun ProvideGamepadUiNavigation(
    enabled: Boolean = true,
    onBack: (() -> Boolean)? = null
) {
    val focusManager = LocalFocusManager.current
    val keyboardController = LocalSoftwareKeyboardController.current
    val view = LocalView.current
    val inputModeManager = LocalInputModeManager.current
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val token = remember { Any() }

    DisposableEffect(enabled, focusManager, keyboardController, view, inputModeManager, tvUiEnabled, onBack) {
        if (enabled) {
            GamepadUiInputRouter.registerNavigation(
                token = token,
                onMove = { direction ->
                    keyboardController?.hide()
                    // After a touch nothing has the focus: the first press only shows where it starts.
                    if (inputModeManager.leaveTouchMode() && GamepadUiInputRouter.requestFirstFocus()) {
                        return@registerNavigation true
                    }
                    val wasTyping = view.onCheckIsTextEditor()
                    var moved = focusManager.moveFocus(direction.toFocusDirection())
                    // Leaving a text field looks the same for a moment: its session ends later.
                    // A TV has no touch to type with, so there the focus stops at the field.
                    if (!tvUiEnabled && !wasTyping && view.onCheckIsTextEditor()) {
                        // A focused text field keeps the system input session alive, and Android
                        // then forwards every gamepad event to the IME (InputEventSender). Step over
                        // the field so sticks stop flooding logcat and wasting CPU while navigating.
                        moved = focusManager.moveFocus(direction.toFocusDirection())
                        if (!moved && !focusManager.moveFocus(direction.opposite().toFocusDirection())) {
                            focusManager.clearFocus(force = true)
                        }
                        keyboardController?.hide()
                    }
                    moved || view.scrollPage(direction, leaves = tvUiEnabled)
                },
                onBack = onBack
            )
        }
        onDispose {
            GamepadUiInputRouter.unregisterNavigation(token)
        }
    }
}

/**
 * With nothing further to stop at, up and down scroll the page, or what lies past its last button
 * could not be seen. Done as a mouse wheel would, in the middle of the screen. If it [leaves], the mouse
 * goes away again, and what was under it does not stay lit.
 */
internal fun View.scrollPage(direction: GamepadUiDirection, leaves: Boolean): Boolean {
    val ticks = when (direction) {
        GamepadUiDirection.Up -> SCROLL_TICKS
        GamepadUiDirection.Down -> -SCROLL_TICKS
        else -> return false
    }
    val now = SystemClock.uptimeMillis()
    val pointer = MotionEvent.PointerProperties().apply { toolType = MotionEvent.TOOL_TYPE_MOUSE }
    val place = MotionEvent.PointerCoords().apply {
        x = if (leaves) focusedX() ?: (width * 0.6f) else width * 0.6f
        y = height * 0.5f
        setAxisValue(MotionEvent.AXIS_VSCROLL, ticks)
    }
    fun send(action: Int): Boolean {
        val event = MotionEvent.obtain(
            now, now, action, 1, arrayOf(pointer), arrayOf(place),
            0, 0, 1f, 1f, 0, 0, InputDevice.SOURCE_MOUSE, 0
        )
        return dispatchGenericMotionEvent(event).also { event.recycle() }
    }
    val scrolled = send(MotionEvent.ACTION_SCROLL)
    if (leaves) send(MotionEvent.ACTION_HOVER_EXIT)
    return scrolled
}

/** The middle of the control in focus: a narrow panel at the side is scrolled, not what is beside it. */
private fun View.focusedX(): Float? {
    val control = Rect()
    getFocusedRect(control)
    return control.exactCenterX().takeIf { !control.isEmpty }
}

private const val SCROLL_TICKS = 3f

/**
 * A press the app handles itself is not a key to Android: after a touch it would stay in touch
 * mode, where buttons and rows refuse the focus. True if it was in touch mode.
 */
private fun InputModeManager.leaveTouchMode(): Boolean =
    inputMode == InputMode.Touch && requestInputMode(InputMode.Keyboard)

/** While [enabled], the first gamepad press after a touch puts the focus on [requester]. */
@Composable
fun ProvideGamepadFirstFocus(requester: FocusRequester, enabled: Boolean = true) {
    val token = remember { Any() }
    DisposableEffect(requester, enabled) {
        if (enabled) GamepadUiInputRouter.registerFirstFocus(token, requester)
        onDispose { GamepadUiInputRouter.unregisterFirstFocus(token) }
    }
}

@Composable
fun ProvideGamepadMenuAction(
    enabled: Boolean = true,
    onMenu: () -> Unit
) {
    val token = remember { Any() }
    val inputModeManager = LocalInputModeManager.current
    DisposableEffect(enabled, inputModeManager, onMenu) {
        if (enabled) {
            GamepadUiInputRouter.registerMenuAction(token) {
                inputModeManager.leaveTouchMode()
                onMenu()
            }
        }
        onDispose {
            GamepadUiInputRouter.unregisterMenuAction(token)
        }
    }
}

@Composable
fun ProvideGamepadShoulderActions(
    enabled: Boolean = true,
    onPrevious: () -> Unit,
    onNext: () -> Unit
) {
    val token = remember { Any() }
    val inputModeManager = LocalInputModeManager.current
    DisposableEffect(enabled, inputModeManager, onPrevious, onNext) {
        if (enabled) {
            GamepadUiInputRouter.registerShoulderActions(
                token = token,
                onPrevious = {
                    inputModeManager.leaveTouchMode()
                    onPrevious()
                },
                onNext = {
                    inputModeManager.leaveTouchMode()
                    onNext()
                }
            )
        }
        onDispose {
            GamepadUiInputRouter.unregisterShoulderActions(token)
        }
    }
}

fun Modifier.skipGamepadTextFieldFocus(): Modifier = composed {
    if (LocalTvUiEnvironment.current.enabled) return@composed Modifier
    val focusRequester = remember { FocusRequester() }
    var touchFocusAllowed by remember { mutableStateOf(false) }

    LaunchedEffect(touchFocusAllowed) {
        if (touchFocusAllowed) {
            focusRequester.requestFocus()
        }
    }

    pointerInteropFilter { event ->
        if (
            event.actionMasked == MotionEvent.ACTION_DOWN &&
            (event.source and android.view.InputDevice.SOURCE_TOUCHSCREEN) == android.view.InputDevice.SOURCE_TOUCHSCREEN
        ) {
            touchFocusAllowed = true
        }
        false
    }
        .focusRequester(focusRequester)
        .onFocusChanged { state ->
            if (!state.isFocused) {
                touchFocusAllowed = false
            }
        }
        .focusProperties {
            canFocus = touchFocusAllowed
        }
}

private fun GamepadUiDirection.opposite(): GamepadUiDirection = when (this) {
    GamepadUiDirection.Up -> GamepadUiDirection.Down
    GamepadUiDirection.Down -> GamepadUiDirection.Up
    GamepadUiDirection.Left -> GamepadUiDirection.Right
    GamepadUiDirection.Right -> GamepadUiDirection.Left
}

private fun GamepadUiDirection.toFocusDirection(): FocusDirection {
    return when (this) {
        GamepadUiDirection.Up -> FocusDirection.Up
        GamepadUiDirection.Down -> FocusDirection.Down
        GamepadUiDirection.Left -> FocusDirection.Left
        GamepadUiDirection.Right -> FocusDirection.Right
    }
}
