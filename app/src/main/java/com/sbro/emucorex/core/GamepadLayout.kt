// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent

/**
 * What the axes and keys of one controller mean. Android knows the usual models and hands their
 * triggers over as triggers. In the other modes of a pad (XInput, DirectInput, PS4) it often passes
 * on what the pad sends, and the same axis is a stick on one pad and a trigger on the next:
 *
 *  - pads the kernel has a driver for (XInput): sticks X/Y and RX/RY, triggers Z and RZ;
 *  - plain HID pads that copy a PS4 one: sticks X/Y and Z/RZ, triggers RX and RY.
 *
 * Such a trigger rests at -1, so taken for a stick it holds that stick in a corner.
 *
 * [lowest] is the smallest value of each axis the controller has; [keys] are those of [PROBED_KEYS]
 * it has. Kept for as long as the controller is connected: [read] also learns from what it sends.
 */
internal class GamepadLayout(private val lowest: Map<Int, Float>, private val keys: Set<Int>) {
    var rightX = 0f
        private set
    var rightY = 0f
        private set
    var leftTrigger = 0f
        private set
    var rightTrigger = 0f
        private set

    private var leftMoved = false
    private var rightMoved = false

    private val hasOwnTriggerAxes = TRIGGER_AXES.any { it in lowest }
    private val hasZ = Z_PAIR.all { it in lowest }
    private val hasRx = RX_PAIR.all { it in lowest }
    private val keyOrder = keyOrder()

    /** The right stick is on RX/RY rather than on Z/RZ. */
    private var stickOnRx = when {
        !hasZ || !hasRx -> !hasZ && hasRx
        isOneSided(Z_PAIR) != isOneSided(RX_PAIR) -> isOneSided(Z_PAIR)
        hasOwnTriggerAxes -> false
        else -> keyOrder == KeyOrder.XBOX_HID || isNamedByADriver()
    }

    /** Z/RZ or RX/RY, whichever the stick is not on, are the triggers. */
    private val hasTriggerPair = !hasOwnTriggerAxes && ((hasZ && hasRx) || (hasZ && isOneSided(Z_PAIR)))

    /** The first value of Z, RZ, RX and RY that was not 0; Android reports 0 until an axis moves. */
    private val first = FloatArray(4)

    fun read(event: MotionEvent) {
        if (hasOwnTriggerAxes) {
            // Handhelds may advertise both trigger families while only one carries input.
            leftTrigger = maxOf(value(event, MotionEvent.AXIS_LTRIGGER), value(event, MotionEvent.AXIS_BRAKE))
            rightTrigger = maxOf(value(event, MotionEvent.AXIS_RTRIGGER), value(event, MotionEvent.AXIS_GAS))
        } else if (hasTriggerPair) {
            learn(event)
            val pair = if (stickOnRx || !hasRx) 0 else 2
            leftTrigger = pull(event, pair)
            rightTrigger = pull(event, pair + 1)
        }
        leftMoved = leftMoved || leftTrigger != 0f
        rightMoved = rightMoved || rightTrigger != 0f
        if (hasTriggerPair && !hasRx) return
        rightX = stick(event, MotionEvent.AXIS_Z, MotionEvent.AXIS_RX)
        rightY = stick(event, MotionEvent.AXIS_RZ, MotionEvent.AXIS_RY)
        // Some handhelds have both pairs beside their triggers and use only the second one.
        if (hasOwnTriggerAxes && hasZ && hasRx && !stickOnRx && rightX == 0f && rightY == 0f && !isOneSided(RX_PAIR)) {
            rightX = event.getAxisValue(MotionEvent.AXIS_RX)
            rightY = event.getAxisValue(MotionEvent.AXIS_RY)
        }
    }

    private fun stick(event: MotionEvent, onZ: Int, onRx: Int): Float = when {
        hasZ || hasRx -> event.getAxisValue(if (stickOnRx) onRx else onZ)
        onZ in lowest -> event.getAxisValue(onZ)
        else -> value(event, onRx)
    }

    private fun value(event: MotionEvent, axis: Int): Float = if (axis in lowest) event.getAxisValue(axis) else 0f

    /** How far the trigger on [SHARED_AXES] number [index] is pulled, 0 to 1. */
    private fun pull(event: MotionEvent, index: Int): Float {
        val axis = SHARED_AXES[index]
        val value = event.getAxisValue(axis)
        if ((lowest[axis] ?: 0f) >= 0f) return value
        if (first[index] == 0f) return 0f
        return ((value + 1f) / 2f).let { if (it < TRIGGER_NOISE) 0f else it }
    }

    /**
     * A trigger wakes up near its end, a stick near its middle. When both pairs show the opposite
     * of what was assumed from the keys, they trade places.
     */
    private fun learn(event: MotionEvent) {
        for (i in first.indices) if (first[i] == 0f) first[i] = event.getAxisValue(SHARED_AXES[i])
        if (!hasZ || !hasRx || isOneSided(Z_PAIR) || isOneSided(RX_PAIR)) return
        val stick = if (stickOnRx) 2 else 0
        val trigger = 2 - stick
        if (startsAtAnEnd(stick) && startsInTheMiddle(trigger)) stickOnRx = !stickOnRx
    }

    private fun startsAtAnEnd(pair: Int) = first[pair] <= -AT_THE_END || first[pair + 1] <= -AT_THE_END

    private fun startsInTheMiddle(pair: Int) =
        (first[pair] != 0f && kotlin.math.abs(first[pair]) < NEAR_THE_MIDDLE) ||
            (first[pair + 1] != 0f && kotlin.math.abs(first[pair + 1]) < NEAR_THE_MIDDLE)

    private fun isOneSided(pair: IntArray) = pair.all { axis -> lowest[axis].let { it != null && it >= 0f } }

    /** A driver names only the buttons the pad has, so there are no C and Z among them. */
    private fun isNamedByADriver() = KeyEvent.KEYCODE_BUTTON_A in keys &&
        KeyEvent.KEYCODE_BUTTON_C !in keys && KeyEvent.KEYCODE_BUTTON_Z !in keys

    /** True if the triggers have an axis, so their keys only repeat it. */
    val hasTriggerAxes: Boolean get() = hasOwnTriggerAxes || hasTriggerPair

    /** True once the axis of the trigger has moved, so it is known to work. */
    fun hasMoved(left: Boolean): Boolean = if (left) leftMoved else rightMoved

    /** True if a pulled trigger also presses a key of its own. */
    val triggersHaveKeys: Boolean = (triggerKeyCode(true) in keys && triggerKeyCode(false) in keys) || KeyEvent.KEYCODE_BUTTON_7 in keys

    /** The key code that stands for a pulled trigger, one [standardKeyCode] gives back as L2 or R2. */
    fun triggerKeyCode(left: Boolean): Int {
        val standard = if (left) KeyEvent.KEYCODE_BUTTON_L2 else KeyEvent.KEYCODE_BUTTON_R2
        if (keyOrder == KeyOrder.ANDROID) return standard
        val sent = keyOrder.names.entries.firstOrNull { it.value == standard }?.key
        // These pads have only numbered keys, so the numbered twin of the key is free.
        return sent ?: if (left) KeyEvent.KEYCODE_BUTTON_7 else KeyEvent.KEYCODE_BUTTON_8
    }

    /** The usual key code for what is printed on the button that sends [keyCode]. */
    fun standardKeyCode(keyCode: Int): Int = keyOrder.names[keyCode] ?: keyCode

    /**
     * A plain HID pad has no names for its buttons, only numbers, and the kernel gives them its own
     * names in a row: A, B, C, X, Y, Z, L1... Pads made for Android leave out C and Z to fit that row
     * and go on to R3; a pad with a right stick, C and Z but no R3 has not done so.
     */
    private fun keyOrder(): KeyOrder {
        fun has(vararg codes: Int) = codes.all { it in keys }
        if (hasOwnTriggerAxes || !hasZ) return KeyOrder.ANDROID
        if (!has(KeyEvent.KEYCODE_BUTTON_C, KeyEvent.KEYCODE_BUTTON_Z, KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2)) {
            return KeyOrder.ANDROID
        }
        return when {
            KeyEvent.KEYCODE_BUTTON_THUMBR in keys -> KeyOrder.ANDROID
            has(KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_START) -> KeyOrder.PLAYSTATION_HID
            hasRx && KeyEvent.KEYCODE_BUTTON_START !in keys -> KeyOrder.XBOX_HID
            else -> KeyOrder.ANDROID
        }
    }

    private enum class KeyOrder(val names: Map<Int, Int>) {
        ANDROID(emptyMap()),
        PLAYSTATION_HID(
            names(
                KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_Y,
                KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2,
                KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR
            )
        ),
        XBOX_HID(
            names(
                KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y,
                KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_START,
                KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR
            )
        )
    }

    companion object {
        private val Z_PAIR = intArrayOf(MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ)
        private val RX_PAIR = intArrayOf(MotionEvent.AXIS_RX, MotionEvent.AXIS_RY)
        private val SHARED_AXES = Z_PAIR + RX_PAIR
        private val TRIGGER_AXES =
            intArrayOf(MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_BRAKE, MotionEvent.AXIS_GAS)

        /** The kernel's names for the buttons of a gamepad, in the order it gives them out. */
        private val KERNEL_KEYS = intArrayOf(
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_C,
            KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y, KeyEvent.KEYCODE_BUTTON_Z,
            KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2,
            KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_START
        )

        val PROBED_KEYS = KERNEL_KEYS + intArrayOf(KeyEvent.KEYCODE_BUTTON_THUMBR, KeyEvent.KEYCODE_BUTTON_7)

        private const val TRIGGER_NOISE = 0.02f
        private const val AT_THE_END = 0.7f
        private const val NEAR_THE_MIDDLE = 0.3f

        private fun names(vararg printed: Int): Map<Int, Int> =
            printed.indices.associate { KERNEL_KEYS[it] to printed[it] }

        fun of(device: InputDevice): GamepadLayout {
            val lowest = HashMap<Int, Float>()
            for (range in device.motionRanges) {
                if ((range.source and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) lowest[range.axis] = range.min
            }
            val has = runCatching { device.hasKeys(*PROBED_KEYS) }.getOrDefault(BooleanArray(PROBED_KEYS.size))
            return GamepadLayout(lowest, PROBED_KEYS.filterIndexedTo(HashSet()) { i, _ -> has[i] })
        }
    }
}

/** One pull of a trigger, from rest and back. What it does is decided at its start and kept to its end. */
internal class TriggerPull {
    var isPulled = false
        private set

    /** The pull counts as the press of a key, not as a position. */
    var actsAsKey = false
        private set

    /** The key is down. */
    var isDown = false
        private set

    /** Returns true if [isDown] has changed. */
    inline fun update(value: Float, decide: () -> Boolean): Boolean {
        if (value > 0f && !isPulled) actsAsKey = decide()
        isPulled = value > 0f
        val down = actsAsKey && value > if (isDown) RELEASE else PRESS
        return (down != isDown).also { isDown = down }
    }

    companion object {
        const val PRESS = 0.5f
        const val RELEASE = 0.35f
    }
}
