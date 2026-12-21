package com.sbro.emucorex.ui.common

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.input.pointer.PointerEvent
import androidx.compose.ui.input.pointer.PointerId
import androidx.compose.ui.input.pointer.PointerInputChange
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** Plan C3: when the stick lets go of its finger. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class StickLetGoTest {
    private fun finger(id: Long, pressed: Boolean, wasPressed: Boolean = true) = PointerInputChange(
        id = PointerId(id),
        uptimeMillis = 20L,
        position = Offset(10f, 10f),
        pressed = pressed,
        previousUptimeMillis = 10L,
        previousPosition = Offset(5f, 5f),
        previousPressed = wasPressed,
        isInitiallyConsumed = false
    )

    private fun event(vararg changes: PointerInputChange) = PointerEvent(changes.toList())

    @Test fun holdsWhileItsFingerIsDown() {
        assertFalse(stickLetsGo(event(finger(7, pressed = true)), 7))
    }

    @Test fun letsGoWhenItsFingerLifts() {
        assertTrue(stickLetsGo(event(finger(7, pressed = false)), 7))
    }

    @Test fun otherFingersDoNotMatter() {
        assertFalse(stickLetsGo(event(finger(3, pressed = false), finger(7, pressed = true)), 7))
        assertTrue(stickLetsGo(event(finger(3, pressed = true), finger(7, pressed = false)), 7))
    }

    @Test fun lostFingerWithNothingPressedLetsGo() {
        // The system dropped the stick's finger without an up: the old loop kept the stick tilted.
        assertTrue(stickLetsGo(event(finger(9, pressed = false, wasPressed = false)), 7))
        assertTrue(stickLetsGo(event(), 7))
    }

    @Test fun lostFingerWhileAnotherIsPressedHolds() {
        assertFalse(stickLetsGo(event(finger(9, pressed = true)), 7))
    }
}
