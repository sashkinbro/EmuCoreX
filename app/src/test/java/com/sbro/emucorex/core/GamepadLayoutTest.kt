package com.sbro.emucorex.core

import android.view.InputDevice
import android.view.KeyEvent.*
import android.view.MotionEvent
import android.view.MotionEvent.*
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The modes one and the same pad can be switched to, as Android passes them on. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class GamepadLayoutTest {
    private val sticks = mapOf(AXIS_X to -1f, AXIS_Y to -1f, AXIS_HAT_X to -1f, AXIS_HAT_Y to -1f)
    private val zPair = mapOf(AXIS_Z to -1f, AXIS_RZ to -1f)
    private val rxPair = mapOf(AXIS_RX to -1f, AXIS_RY to -1f)

    /** The kernel's names in the order plain HID pads get them. */
    private val row = listOf(
        KEYCODE_BUTTON_A, KEYCODE_BUTTON_B, KEYCODE_BUTTON_C, KEYCODE_BUTTON_X, KEYCODE_BUTTON_Y, KEYCODE_BUTTON_Z,
        KEYCODE_BUTTON_L1, KEYCODE_BUTTON_R1, KEYCODE_BUTTON_L2, KEYCODE_BUTTON_R2, KEYCODE_BUTTON_SELECT, KEYCODE_BUTTON_START,
        KEYCODE_BUTTON_MODE, KEYCODE_BUTTON_THUMBL, KEYCODE_BUTTON_THUMBR
    )
    private val driverKeys = row.toSet() - setOf(KEYCODE_BUTTON_C, KEYCODE_BUTTON_Z, KEYCODE_BUTTON_L2, KEYCODE_BUTTON_R2)

    private fun xinput() = GamepadLayout(sticks + zPair + rxPair, driverKeys)
    private fun ps4() = GamepadLayout(sticks + zPair + rxPair, row.take(14).toSet())
    private fun directInput() = GamepadLayout(sticks + zPair, row.take(12).toSet())
    private fun xboxHid() = GamepadLayout(sticks + zPair + rxPair, row.take(10).toSet())
    private fun android() = GamepadLayout(sticks + zPair + mapOf(AXIS_GAS to 0f, AXIS_BRAKE to 0f), row.toSet())

    private fun GamepadLayout.send(vararg axes: Pair<Int, Float>): List<Float> {
        val coords = PointerCoords().apply { axes.forEach { (axis, value) -> setAxisValue(axis, value) } }
        val event = MotionEvent.obtain(
            0L, 0L, ACTION_MOVE, 1, arrayOf(PointerProperties()), arrayOf(coords), 0, 0, 1f, 1f, 1, 0, InputDevice.SOURCE_JOYSTICK, 0
        )
        read(event)
        event.recycle()
        return listOf(rightX, rightY, leftTrigger, rightTrigger)
    }

    private fun assertRead(right: Pair<Float, Float>, triggers: Pair<Float, Float>, actual: List<Float>) {
        listOf(right.first, right.second, triggers.first, triggers.second).zip(actual).forEach { (e, a) -> assertEquals("$actual", e, a, 0.011f) }
    }

    @Test
    fun xinputTriggersAreNotTheRightStick() {
        val pad = xinput()
        assertRead(0f to 0f, 0f to 0f, pad.send(AXIS_X to 0.5f))
        assertRead(0f to 0f, 1f to 0f, pad.send(AXIS_Z to 1f))
        assertRead(0.4f to -0.6f, 0.5f to 1f, pad.send(AXIS_Z to 0.0039f, AXIS_RZ to 1f, AXIS_RX to 0.4f, AXIS_RY to -0.6f))
        assertRead(0f to 0f, 0f to 0f, pad.send(AXIS_Z to -1f, AXIS_RZ to -1f))
    }

    @Test
    fun ps4TriggersAreNotTheRightStick() {
        val pad = ps4()
        assertRead(-0.5f to 0.7f, 0f to 0f, pad.send(AXIS_Z to -0.5f, AXIS_RZ to 0.7f))
        assertRead(0f to 0f, 1f to 0.25f, pad.send(AXIS_RX to 1f, AXIS_RY to -0.5f))
        assertRead(0f to 0f, 0f to 0f, pad.send(AXIS_RX to -1f, AXIS_RY to -1f))
    }

    @Test
    fun ps4ButtonsAreWhatIsPrintedOnThem() {
        val printed = listOf(
            KEYCODE_BUTTON_X, KEYCODE_BUTTON_A, KEYCODE_BUTTON_B, KEYCODE_BUTTON_Y, KEYCODE_BUTTON_L1, KEYCODE_BUTTON_R1,
            KEYCODE_BUTTON_L2, KEYCODE_BUTTON_R2, KEYCODE_BUTTON_SELECT, KEYCODE_BUTTON_START, KEYCODE_BUTTON_THUMBL, KEYCODE_BUTTON_THUMBR
        )
        for (pad in listOf(ps4(), directInput())) assertEquals(printed, row.take(12).map(pad::standardKeyCode))
        assertEquals("an axis or a scan code stays itself", -0x10123, ps4().standardKeyCode(-0x10123))
    }

    @Test
    fun xboxPadOverPlainHid() {
        val printed = listOf(
            KEYCODE_BUTTON_A, KEYCODE_BUTTON_B, KEYCODE_BUTTON_X, KEYCODE_BUTTON_Y, KEYCODE_BUTTON_L1, KEYCODE_BUTTON_R1,
            KEYCODE_BUTTON_SELECT, KEYCODE_BUTTON_START, KEYCODE_BUTTON_THUMBL, KEYCODE_BUTTON_THUMBR
        )
        assertEquals(printed, row.take(10).map(xboxHid()::standardKeyCode))
        assertRead(0.3f to 0f, 1f to 0f, xboxHid().send(AXIS_RX to 0.3f, AXIS_Z to 1f))
    }

    @Test
    fun padsAndroidKnowsStayAsTheyAre() {
        val known = GamepadLayout(sticks + zPair + mapOf(AXIS_LTRIGGER to 0f, AXIS_RTRIGGER to 0f), driverKeys)
        assertRead(0.5f to -0.5f, 0.2f to 1f, known.send(AXIS_Z to 0.5f, AXIS_RZ to -0.5f, AXIS_LTRIGGER to 0.2f, AXIS_RTRIGGER to 1f))
        assertRead(0.5f to -0.5f, 0.2f to 1f, android().send(AXIS_Z to 0.5f, AXIS_RZ to -0.5f, AXIS_BRAKE to 0.2f, AXIS_GAS to 1f))
        for (pad in listOf(known, android(), xinput())) assertEquals(row, row.map(pad::standardKeyCode))
    }

    @Test
    fun handheldWithTriggersOnZAndTheStickOnRx() {
        val pad = GamepadLayout(
            sticks + rxPair + mapOf(AXIS_Z to 0f, AXIS_RZ to 0f, AXIS_GAS to 0f, AXIS_BRAKE to 0f), driverKeys
        )
        assertRead(-0.5f to 0.5f, 1f to 0f, pad.send(AXIS_RX to -0.5f, AXIS_RY to 0.5f, AXIS_Z to 1f, AXIS_BRAKE to 1f))
        val bothPairs = GamepadLayout(sticks + zPair + rxPair + mapOf(AXIS_GAS to 0f, AXIS_BRAKE to 0f), driverKeys)
        assertRead(-0.5f to 0.5f, 0f to 0f, bothPairs.send(AXIS_RX to -0.5f, AXIS_RY to 0.5f))
        assertRead(0.7f to 0f, 0f to 0f, bothPairs.send(AXIS_Z to 0.7f, AXIS_RX to -0.5f))
    }

    @Test
    fun padWithoutAnalogTriggers() {
        val pad = GamepadLayout(sticks + rxPair, driverKeys + KEYCODE_BUTTON_L2 + KEYCODE_BUTTON_R2)
        assertRead(-1f to 1f, 0f to 0f, pad.send(AXIS_RX to -1f, AXIS_RY to 1f))
        assertEquals(false, pad.hasTriggerAxes)
        assertRead(0.5f to 0f, 0f to 0f, directInput().send(AXIS_Z to 0.5f))
        assertTrue(xinput().hasTriggerAxes && ps4().hasTriggerAxes && android().hasTriggerAxes)
    }

    @Test
    fun aPairThatRestsAtTheEndTurnsOutToBeTheTriggers() {
        // Keys of a driver's pad, but wired like a PS4 one.
        val pad = xinput()
        pad.send(AXIS_Z to 0.1f)
        pad.send(AXIS_Z to 0.8f, AXIS_RX to -0.95f)
        assertRead(0.8f to 0f, 0.5f to 0f, pad.send(AXIS_Z to 0.8f, AXIS_RX to 0f))
        // Pushing a stick to its corner proves nothing, however quickly.
        val honest = xinput()
        honest.send(AXIS_RX to -1f, AXIS_RY to -1f)
        honest.send(AXIS_RX to -1f, AXIS_RY to -1f, AXIS_Z to -0.95f)
        assertRead(-1f to -1f, 1f to 0f, honest.send(AXIS_RX to -1f, AXIS_RY to -1f, AXIS_Z to 1f))
    }

    @Test
    fun aBoundTriggerIsFoundAgain() {
        for (pad in listOf(xinput(), ps4(), xboxHid(), android(), directInput())) {
            for ((left, action) in listOf(true to "l2", false to "r2")) {
                val code = pad.triggerKeyCode(left)
                assertEquals("cross", GamepadManager.resolveMappedActionIdForTriggerAxis(action, mapOf("cross" to code), pad::standardKeyCode))
            }
        }
        // Select of a PS4 pad arrives as L2: bound to something, it must not take the trigger along.
        assertEquals(
            "l2", GamepadManager.resolveMappedActionIdForTriggerAxis("l2", mapOf("cross" to KEYCODE_BUTTON_L2), ps4()::standardKeyCode)
        )
    }

    @Test
    fun defaultsGoByThePrintedButtonAndBindingsByTheSentCode() {
        val pad = ps4()
        fun action(code: Int, bindings: Map<String, Int> = emptyMap()) =
            GamepadManager.resolveMappedActionIdForKeyCode(code, bindings, pad.standardKeyCode(code))
        assertEquals(
            listOf("square", "cross", "circle", "triangle", "l1", "r1", "l2", "r2", "select", "start", "l3", "r3"), row.take(12).map { action(it) }
        )
        assertEquals("r1", action(KEYCODE_BUTTON_A, mapOf("r1" to KEYCODE_BUTTON_A)))
        assertEquals(null, action(KEYCODE_BUTTON_Z, mapOf("r1" to KEYCODE_BUTTON_A)))
        assertEquals("numbered pads", listOf("l3", "r3"), listOf(KEYCODE_BUTTON_11, KEYCODE_BUTTON_12).map { action(it) })
    }

    @Test
    fun itIsKnownWhichPadsSendAKeyForATrigger() {
        assertEquals(listOf(true, true, true), listOf(ps4(), directInput(), android()).map { it.triggersHaveKeys })
        assertEquals(listOf(false, false), listOf(xinput(), xboxHid()).map { it.triggersHaveKeys })
        val pad = ps4()
        pad.send(AXIS_X to 1f)
        assertEquals(listOf(false, false), listOf(pad.hasMoved(left = true), pad.hasMoved(left = false)))
        pad.send(AXIS_RX to 0f, AXIS_RY to -0.4f)
        assertEquals(listOf(false, true), listOf(pad.hasMoved(left = true), pad.hasMoved(left = false)))
    }

    @Test
    fun aPullIsAKeyOrAPositionToItsEnd() {
        val pull = TriggerPull()
        val key = listOf(0.1f, 0.6f, 0.45f, 0.6f, 0.3f, 0.2f, 0.7f, 0f).filter { pull.update(it) { true } }
        assertEquals("one press, though the finger trembles", listOf(0.6f, 0.3f, 0.7f, 0f), key)
        assertTrue(!pull.isDown && !pull.isPulled)
        assertEquals(false, pull.update(0.1f) { false })
        assertEquals("decided at the start", false, pull.update(1f) { true })
        assertEquals(false, pull.actsAsKey)
    }
}
