package com.sbro.emucorex.ui.emulation

import com.sbro.emucorex.data.PadKeys
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * A very short tap on an on-screen button reaches the game for at least 40 ms (two frames), and
 * nothing else changes: long presses, stick directions, coin/service and other buttons keep
 * their exact timing.
 */
class MinimumPressFilterTest {

    private data class Sent(val at: Long, val pad: Int, val key: Int, val range: Int, val pressed: Boolean)

    private class Rig {
        var now = 1_000L
        val sent = mutableListOf<Sent>()
        private val queue = mutableListOf<Pair<Long, Runnable>>()
        val filter = MinimumPressFilter(
            clock = { now },
            postDelayed = { delay, r -> queue += (now + delay) to r },
            removeCallbacks = { r -> queue.removeAll { it.second === r } },
            send = { pad, key, range, pressed -> sent += Sent(now, pad, key, range, pressed) }
        )

        fun advance(ms: Long) {
            val end = now + ms
            while (true) {
                val next = queue.filter { it.first <= end }.minByOrNull { it.first } ?: break
                queue.remove(next)
                now = next.first
                next.second.run()
            }
            now = end
        }

        val pending: Int get() = queue.size
    }

    @Test
    fun aQuickTapIsHeldForTheMinimum() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.CROSS, 0, true)
        rig.advance(5)
        rig.filter.input(0, PadKeys.CROSS, 0, false)
        assertEquals("release not sent yet", 1, rig.sent.size)
        rig.advance(34)
        assertEquals(1, rig.sent.size)
        rig.advance(1)
        assertEquals(Sent(1_040, 0, PadKeys.CROSS, 0, false), rig.sent.last())
    }

    @Test
    fun aLongPressIsReleasedAtOnce() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.CIRCLE, 0, true)
        rig.advance(120)
        rig.filter.input(0, PadKeys.CIRCLE, 0, false)
        assertEquals(Sent(1_120, 0, PadKeys.CIRCLE, 0, false), rig.sent.last())
        assertEquals(0, rig.pending)
    }

    @Test
    fun aPressOfExactlyTheMinimumIsNotDelayed() {
        val rig = Rig()
        rig.filter.input(1, PadKeys.L1, 0, true)
        rig.advance(MinimumPressFilter.DEFAULT_MINIMUM_MILLIS)
        rig.filter.input(1, PadKeys.L1, 0, false)
        assertEquals(2, rig.sent.size)
        assertEquals(0, rig.pending)
    }

    @Test
    fun stickDirectionsCoinAndServiceAndVirtualKeysPassStraightThrough() {
        val rig = Rig()
        for (key in PadKeys.STICK_DIRECTIONS + listOf(129, 130, PadKeys.WALK)) {
            rig.filter.input(0, key, 255, true)
            rig.advance(1)
            rig.filter.input(0, key, 0, false)
            assertFalse("$key release sent at once", rig.sent.last().let { it.key != key || it.pressed })
        }
        assertEquals(0, rig.pending)
    }

    @Test
    fun everyDigitalButtonAndTheGunButtonsGetTheMinimum() {
        val digital = PadKeys.DPAD + listOf(
            PadKeys.CROSS, PadKeys.CIRCLE, PadKeys.SQUARE, PadKeys.TRIANGLE, PadKeys.L1, PadKeys.R1,
            PadKeys.L2, PadKeys.R2, PadKeys.L3, PadKeys.R3, PadKeys.START, PadKeys.SELECT, 125, 126, 127, 128
        )
        for (key in digital) assertTrue("$key", MinimumPressFilter.holdsMinimum(key))
        for (key in PadKeys.STICK_DIRECTIONS + listOf(129, 130, PadKeys.WALK)) {
            assertFalse("$key", MinimumPressFilter.holdsMinimum(key))
        }
    }

    @Test
    fun otherButtonsAndPadsAreNotHeldBack() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.CROSS, 0, true)
        rig.advance(2)
        rig.filter.input(0, PadKeys.CROSS, 0, false) // delayed
        rig.filter.input(0, PadKeys.SQUARE, 0, true)
        rig.filter.input(1, PadKeys.CROSS, 0, true)
        rig.advance(60)
        rig.filter.input(0, PadKeys.SQUARE, 0, false)
        rig.filter.input(1, PadKeys.CROSS, 0, false)
        assertEquals(
            listOf(
                Sent(1_000, 0, PadKeys.CROSS, 0, true),
                Sent(1_002, 0, PadKeys.SQUARE, 0, true),
                Sent(1_002, 1, PadKeys.CROSS, 0, true),
                Sent(1_040, 0, PadKeys.CROSS, 0, false),
                Sent(1_062, 0, PadKeys.SQUARE, 0, false),
                Sent(1_062, 1, PadKeys.CROSS, 0, false)
            ),
            rig.sent
        )
    }

    @Test
    fun aStickMovingWhileAButtonTapIsHeldIsNeverDelayed() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.CROSS, 0, true)
        rig.advance(1)
        rig.filter.input(0, PadKeys.CROSS, 0, false)
        repeat(10) { i ->
            rig.filter.input(0, PadKeys.LEFT_STICK_RIGHT, 100 + i, true)
            assertEquals(Sent(rig.now, 0, PadKeys.LEFT_STICK_RIGHT, 100 + i, true), rig.sent.last())
            rig.advance(3)
        }
    }

    @Test
    fun pressingAgainBeforeTheDelayedReleaseKeepsTheButtonDown() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.CROSS, 0, true)
        rig.advance(5)
        rig.filter.input(0, PadKeys.CROSS, 0, false)
        rig.advance(10)
        rig.filter.input(0, PadKeys.CROSS, 0, true)
        rig.advance(100)
        assertTrue("no release while pressed again", rig.sent.none { !it.pressed })
        rig.filter.input(0, PadKeys.CROSS, 0, false)
        assertEquals(Sent(1_115, 0, PadKeys.CROSS, 0, false), rig.sent.last())
        assertEquals(0, rig.pending)
    }

    @Test
    fun flushSendsDelayedReleasesNow() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.CROSS, 0, true)
        rig.filter.input(2, PadKeys.UP, 0, true)
        rig.advance(3)
        rig.filter.input(0, PadKeys.CROSS, 0, false)
        rig.filter.input(2, PadKeys.UP, 0, false)
        rig.filter.flush()
        assertEquals(4, rig.sent.size)
        assertTrue(rig.sent.drop(2).all { !it.pressed && it.at == 1_003L })
        assertEquals(0, rig.pending)
        rig.advance(100)
        assertEquals("nothing sent twice", 4, rig.sent.size)
    }

    @Test
    fun aReleaseWithoutAPressGoesOutAtOnce() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.START, 0, false)
        assertEquals(1, rig.sent.size)
        assertEquals(0, rig.pending)
    }

    @Test
    fun theRangeOfTheReleaseIsKept() {
        val rig = Rig()
        rig.filter.input(0, PadKeys.R2, 200, true)
        rig.filter.input(0, PadKeys.R2, 0, false)
        rig.advance(40)
        assertEquals(Sent(1_040, 0, PadKeys.R2, 0, false), rig.sent.last())
    }
}
