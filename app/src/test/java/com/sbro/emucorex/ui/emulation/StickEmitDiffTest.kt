package com.sbro.emucorex.ui.emulation

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Plan C4: a stick sends the core only the directions that changed. The old code sent all four
 * directions on every finger move.
 */
class StickEmitDiffTest {
    private val leftUp = 110; private val leftRight = 111; private val leftDown = 112; private val leftLeft = 113
    private val rightUp = 120; private val rightRight = 121; private val rightDown = 122; private val rightLeft = 123
    private val dpadUp = 19; private val dpadDown = 20; private val dpadLeft = 21; private val dpadRight = 22

    private data class Sent(val key: Int, val value: Int, val pressed: Boolean)

    private val sent = mutableListOf<Sent>()
    private val sink: (Int, Int, Boolean) -> Unit = { key, value, pressed -> sent += Sent(key, value, pressed) }

    /** What the core holds per key after everything sent so far. */
    private fun coreState(): Map<Int, Int> = sent.associate { it.key to it.value }

    @Test fun firstMoveSendsAllFourDirections() {
        val cache = PadKeyEmitCache()
        updateRightAnalogStick(x = 0.5f, y = -0.5f, sent = cache, onPadInput = sink)
        assertEquals(listOf(rightUp, rightRight, rightDown, rightLeft), sent.map { it.key })
        assertEquals(mapOf(rightUp to 128, rightRight to 128, rightDown to 0, rightLeft to 0), coreState())
    }

    @Test fun moveAlongOneAxisSendsOnlyThatDirection() {
        val cache = PadKeyEmitCache()
        updateRightAnalogStick(x = 0.5f, y = 0f, sent = cache, onPadInput = sink)
        sent.clear()
        updateRightAnalogStick(x = 0.8f, y = 0f, sent = cache, onPadInput = sink)
        assertEquals(listOf(Sent(rightRight, 204, true)), sent)
    }

    @Test fun holdingStillSendsNothing() {
        val cache = PadKeyEmitCache()
        updateLeftAnalogStick(x = -0.3f, y = 0.7f, sent = cache, onPadInput = sink)
        sent.clear()
        repeat(20) { updateLeftAnalogStick(x = -0.3f, y = 0.7f, sent = cache, onPadInput = sink) }
        assertTrue(sent.isEmpty())
    }

    @Test fun releaseAlwaysPutsTheStickBackToCentre() {
        val cache = PadKeyEmitCache()
        updateLeftAnalogStick(x = 1f, y = -1f, sent = cache, onPadInput = sink)
        updateLeftAnalogStick(x = 0f, y = 0f, sent = cache, onPadInput = sink)
        assertEquals(mapOf(leftUp to 0, leftRight to 0, leftDown to 0, leftLeft to 0), coreState())
        assertEquals(Sent(leftRight, 0, false), sent.last { it.key == leftRight })
    }

    @Test fun returningToCentreSendsTheWholeNeutralState() {
        // Another source may have moved the same keys meanwhile, so the neutral state is sent in
        // full, as before the cache (the device test disposingOwnedGestureReleasesOnlyThatStick).
        val cache = PadKeyEmitCache()
        updateRightAnalogStick(x = 1f, y = 0f, sent = cache, onPadInput = sink)
        sent.clear()
        updateRightAnalogStick(x = 0f, y = 0f, sent = cache, onPadInput = sink)
        assertEquals(listOf(Sent(rightUp, 0, false), Sent(rightRight, 0, false), Sent(rightDown, 0, false), Sent(rightLeft, 0, false)), sent)
    }

    @Test fun restingAtCentreSendsNothingMore() {
        // A gyroscope at rest reports the centre on every sensor sample.
        val cache = PadKeyEmitCache()
        updateRightAnalogStick(x = 0f, y = 0f, sent = cache, onPadInput = sink)
        sent.clear()
        repeat(50) { updateRightAnalogStick(x = 0f, y = 0f, sent = cache, onPadInput = sink) }
        assertTrue("sent $sent", sent.isEmpty())
        updateRightAnalogStick(x = 0.4f, y = 0f, sent = cache, onPadInput = sink)
        updateRightAnalogStick(x = 0f, y = 0f, sent = cache, onPadInput = sink)
        assertEquals(1 + 4, sent.size)
    }

    @Test fun dpadModeReturningToCentreSendsAllEightKeys() {
        val cache = PadKeyEmitCache()
        updateLeftAnalogStick(x = 1f, y = 0f, asDpad = true, sent = cache, onPadInput = sink)
        sent.clear()
        updateLeftAnalogStick(x = 0f, y = 0f, asDpad = true, sent = cache, onPadInput = sink)
        assertEquals(8, sent.size)
        assertTrue(sent.all { it.value == 0 && !it.pressed })
        sent.clear()
        updateLeftAnalogStick(x = 0f, y = 0f, asDpad = true, sent = cache, onPadInput = sink)
        assertTrue(sent.isEmpty())
    }

    @Test fun circleGestureSendsFarFewerCallsThanBefore() {
        val cache = PadKeyEmitCache()
        val moves = 240
        for (i in 0 until moves) {
            val a = i * Math.PI * 2 / moves
            updateRightAnalogStick(x = kotlin.math.cos(a).toFloat(), y = kotlin.math.sin(a).toFloat(), sent = cache, onPadInput = sink)
        }
        // Old code: 4 calls per move = 960. Around a circle two directions sit at 0 most of the time.
        assertTrue("sent ${sent.size}", sent.size <= moves * 2 + 4)
        // And the core still ends where the finger is.
        assertEquals(255, coreState()[rightRight])
    }

    @Test fun dpadModeSendsOnlyChangedDirections() {
        val cache = PadKeyEmitCache()
        updateLeftAnalogStick(x = 0f, y = -1f, asDpad = true, sent = cache, onPadInput = sink)
        assertEquals(255, coreState()[dpadUp])
        assertEquals(0, coreState()[leftUp])
        sent.clear()
        updateLeftAnalogStick(x = 0f, y = -0.95f, asDpad = true, sent = cache, onPadInput = sink)
        assertTrue(sent.isEmpty())
        updateLeftAnalogStick(x = 1f, y = 0f, asDpad = true, sent = cache, onPadInput = sink)
        assertEquals(listOf(Sent(dpadUp, 0, false), Sent(dpadRight, 255, true)), sent)
        updateLeftAnalogStick(x = 0f, y = 0f, asDpad = true, sent = cache, onPadInput = sink)
        assertEquals(0, coreState()[dpadRight])
        assertEquals(setOf(0), listOf(dpadUp, dpadDown, dpadLeft, dpadRight).map { coreState()[it] ?: 0 }.toSet())
    }

    @Test fun switchingFromDpadModeToAnalogStillReachesTheStickKeys() {
        val cache = PadKeyEmitCache()
        updateLeftAnalogStick(x = 0f, y = -1f, asDpad = true, sent = cache, onPadInput = sink)
        updateLeftAnalogStick(x = 0f, y = -1f, asDpad = false, sent = cache, onPadInput = sink)
        assertEquals(255, coreState()[leftUp])
    }

    @Test fun eachSourceKeepsItsOwnRecord() {
        val gyro = PadKeyEmitCache()
        val stick = PadKeyEmitCache()
        updateRightAnalogStick(x = 0.5f, y = 0f, sent = gyro, onPadInput = sink)
        sent.clear()
        updateRightAnalogStick(x = 0.5f, y = 0f, sent = stick, onPadInput = sink)
        assertEquals(4, sent.size)
    }

    @Test fun resetLetsTheSameValueThroughAgain() {
        val cache = PadKeyEmitCache()
        cache.emit(leftUp, 90, sink)
        cache.emit(leftUp, 90, sink)
        cache.reset()
        cache.emit(leftUp, 90, sink)
        assertEquals(2, sent.size)
    }

    @Test fun keysOutsideTheTableAreNeverDropped() {
        val cache = PadKeyEmitCache()
        cache.emit(4096, 1, sink)
        cache.emit(4096, 1, sink)
        assertEquals(2, sent.size)
    }
}
