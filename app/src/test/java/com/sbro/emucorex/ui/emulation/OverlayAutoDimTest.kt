package com.sbro.emucorex.ui.emulation

import androidx.compose.animation.core.Animatable
import androidx.compose.runtime.MonotonicFrameClock
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.snapshots.Snapshot
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Test

/**
 * The on-screen controls' idle dimming: same timing as before, and no work at all for a touch
 * while the controls are awake (the old version restarted coroutines and a wake animation on
 * every pointer move, ~0.5 ms of main-thread work per frame on a finger-held stick).
 */
class OverlayAutoDimTest {

    /** A 60 Hz frame clock on the test scheduler that counts the frames anyone waited for. */
    private class CountingClock(private val scope: TestScope) : MonotonicFrameClock {
        var frames = 0
        override suspend fun <R> withFrameNanos(onFrame: (Long) -> R): R {
            frames++
            delay(16)
            return onFrame(scope.testScheduler.currentTime * 1_000_000L)
        }
    }

    private class Rig(val scope: TestScope, idleSeconds: Int, startFactor: Float = 1f) {
        val clock = CountingClock(scope)
        val level = mutableIntStateOf(40)
        val factor = Animatable(startFactor)
        val dim = OverlayAutoDim { scope.testScheduler.currentTime * 1_000_000L }
        val job: Job = scope.launch(clock) { dim.run(idleSeconds, factor) { level.intValue } }

        fun advance(ms: Long) {
            scope.advanceTimeBy(ms)
            scope.runCurrent()
        }

        fun setLevel(percent: Int) {
            level.intValue = percent
            Snapshot.sendApplyNotifications()
            scope.runCurrent()
        }
    }

    @Test
    fun touchesWhileAwakeCostNoFrameAndNoSignal() = runTest {
        val rig = Rig(this, idleSeconds = 5)
        rig.advance(1_000)
        val framesBefore = rig.clock.frames
        // A finger on the stick for 5 s: one event per frame.
        repeat(300) {
            rig.dim.touch()
            rig.advance(16)
        }
        assertEquals("frames requested by touches", framesBefore, rig.clock.frames)
        assertEquals("wake signals while awake", 0, rig.dim.wakeSignals)
        assertEquals(1f, rig.factor.value, 0f)
        rig.job.cancel()
    }

    @Test
    fun dimsAfterTheIdleTimeAndNotBefore() = runTest {
        val rig = Rig(this, idleSeconds = 5)
        rig.advance(4_900)
        assertEquals(1f, rig.factor.value, 0f)
        rig.advance(800)
        assertEquals(0.4f, rig.factor.value, 0.001f)
        rig.job.cancel()
    }

    @Test
    fun theIdleTimeCountsFromTheLastTouch() = runTest {
        val rig = Rig(this, idleSeconds = 5)
        // Off the whole seconds, so a timer that ignored the touches would be caught mid-dim.
        rig.advance(500)
        repeat(20) { second ->
            rig.advance(1_000)
            assertEquals("touched every second, at ${second + 1}.5 s", 1f, rig.factor.value, 0f)
            rig.dim.touch()
        }
        rig.advance(4_900)
        assertEquals(1f, rig.factor.value, 0f)
        rig.advance(800)
        assertEquals(0.4f, rig.factor.value, 0.001f)
        rig.job.cancel()
    }

    @Test
    fun aTouchOnDimmedControlsWakesThemAndRestartsTheTimer() = runTest {
        val rig = Rig(this, idleSeconds = 5)
        rig.advance(6_000)
        assertEquals(0.4f, rig.factor.value, 0.001f)
        rig.dim.touch()
        assertEquals(1, rig.dim.wakeSignals)
        rig.advance(200)
        assertEquals("awake within the 120 ms wake animation", 1f, rig.factor.value, 0f)
        rig.dim.touch()
        assertEquals("second touch, already awake", 1, rig.dim.wakeSignals)
        rig.advance(4_800)
        assertEquals(1f, rig.factor.value, 0f)
        rig.advance(900)
        assertEquals(0.4f, rig.factor.value, 0.001f)
        rig.job.cancel()
    }

    @Test
    fun aTouchWhileDimmingStopsTheDimming() = runTest {
        val rig = Rig(this, idleSeconds = 2)
        rig.advance(2_300) // 300 ms into the 600 ms dim
        val midway = rig.factor.value
        assert(midway < 1f && midway > 0.4f) { "midway factor $midway" }
        rig.dim.touch()
        rig.advance(200)
        assertEquals(1f, rig.factor.value, 0f)
        rig.advance(1_500)
        assertEquals(1f, rig.factor.value, 0f)
        rig.job.cancel()
    }

    @Test
    fun aNewDimLevelAppliesWhileDimmed() = runTest {
        val rig = Rig(this, idleSeconds = 1)
        rig.advance(2_000)
        assertEquals(0.4f, rig.factor.value, 0.001f)
        rig.setLevel(70)
        rig.advance(700)
        assertEquals(0.7f, rig.factor.value, 0.001f)
        rig.job.cancel()
    }

    @Test
    fun aNewDimLevelWhileAwakeDoesNotDim() = runTest {
        val rig = Rig(this, idleSeconds = 1)
        rig.advance(2_000)
        rig.dim.touch()
        rig.advance(200)
        assertEquals(1f, rig.factor.value, 0f)
        rig.setLevel(70)
        rig.advance(500)
        assertEquals("woken controls stay at full opacity", 1f, rig.factor.value, 0f)
        rig.advance(1_000)
        assertEquals("and dim to the new level once idle", 0.7f, rig.factor.value, 0.001f)
        rig.job.cancel()
    }

    @Test
    fun offKeepsTheControlsAwake() = runTest {
        val rig = Rig(this, idleSeconds = 0, startFactor = 0.4f)
        rig.advance(200)
        assertEquals("restored when the option is turned off", 1f, rig.factor.value, 0f)
        rig.advance(60_000)
        assertEquals(1f, rig.factor.value, 0f)
        rig.dim.touch()
        assertEquals(0, rig.dim.wakeSignals)
        rig.job.cancel()
    }
}
