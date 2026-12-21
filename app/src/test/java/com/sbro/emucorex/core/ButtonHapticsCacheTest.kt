package com.sbro.emucorex.core

import android.os.VibrationEffect
import android.os.Vibrator
import com.sbro.emucorex.core.AndroidTouchHaptics.ButtonPhase
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** Plan C7: a button press costs no vibrator lookup and no new effect, only the vibrate call. */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class ButtonHapticsCacheTest {
    private val vibrator = org.robolectric.RuntimeEnvironment.getApplication()
        .getSystemService(Vibrator::class.java)

    private class Recorder(private val vibrator: Vibrator?, var amplitude: Boolean = true) {
        var lookups = 0
        var amplitudeChecks = 0
        var builds = 0
        val played = mutableListOf<VibrationEffect>()
        val built = mutableListOf<Triple<Boolean, Int, Pair<Int, ButtonPhase>>>()
        var now = 1_000_000_000L
        var refuse = false

        fun haptics() = AndroidTouchHaptics.ButtonHaptics(
            findVibrator = { lookups++; vibrator },
            hasAmplitudeControl = { amplitudeChecks++; amplitude },
            buildEffect = { control, strength, preset, phase ->
                builds++
                built += Triple(control, strength, preset to phase)
                VibrationEffect.createOneShot(10L + builds, 100)
            },
            vibrate = { _, effect ->
                if (refuse) throw IllegalStateException("refused")
                played += effect
            },
            nanoTime = { now }
        )
    }

    @Test fun vibratorIsLookedUpOnceForManyPresses() {
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        repeat(50) {
            r.now += 100_000_000L
            assertTrue(haptics.play(60, 1, if (it % 2 == 0) ButtonPhase.PRESS else ButtonPhase.RELEASE))
        }
        assertEquals(1, r.lookups)
        assertEquals(1, r.amplitudeChecks)
        assertEquals(50, r.played.size)
    }

    @Test fun eachEffectIsBuiltOnceAndReused() {
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        repeat(10) {
            r.now += 100_000_000L
            haptics.play(60, 1, ButtonPhase.PRESS)
            r.now += 100_000_000L
            haptics.play(60, 1, ButtonPhase.RELEASE)
        }
        assertEquals(2, r.builds)
        assertSame(r.played[0], r.played[2])
        assertSame(r.played[1], r.played[3])
    }

    @Test fun strengthPresetAndPhaseEachGetTheirOwnEffect() {
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        val keys = listOf(
            Triple(60, 1, ButtonPhase.PRESS), Triple(61, 1, ButtonPhase.PRESS),
            Triple(60, 2, ButtonPhase.PRESS), Triple(60, 1, ButtonPhase.RELEASE),
            Triple(10, 0, ButtonPhase.PRESS), Triple(100, 3, ButtonPhase.RELEASE)
        )
        for ((strength, preset, phase) in keys) {
            r.now += 100_000_000L
            haptics.play(strength, preset, phase)
        }
        assertEquals(keys.size, r.builds)
        assertEquals(keys.size, r.played.toSet().size)
        assertEquals(keys.map { Triple(true, it.first, it.second to it.third) }, r.built)
    }

    @Test fun outOfRangeValuesAreClampedLikeBefore() {
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        haptics.play(500, 9, ButtonPhase.PRESS)
        r.now += 100_000_000L
        haptics.play(100, 3, ButtonPhase.PRESS)
        r.now += 100_000_000L
        haptics.play(-5, -1, ButtonPhase.RELEASE)
        assertEquals(listOf(Triple(true, 100, 3 to ButtonPhase.PRESS), Triple(true, 10, 0 to ButtonPhase.RELEASE)), r.built)
    }

    @Test fun motorWithoutAmplitudeControlGetsTheFixedAmplitudeEffects() {
        val r = Recorder(vibrator, amplitude = false)
        r.haptics().play(60, 1, ButtonPhase.PRESS)
        assertFalse(r.built.single().first)
    }

    @Test fun samePulseTwiceWithin24MsPlaysOnce() {
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        assertTrue(haptics.play(60, 1, ButtonPhase.PRESS))
        r.now += 10_000_000L
        assertTrue(haptics.play(60, 1, ButtonPhase.PRESS))
        assertEquals(1, r.played.size)
        r.now += 30_000_000L
        haptics.play(60, 1, ButtonPhase.PRESS)
        assertEquals(2, r.played.size)
    }

    @Test fun differentPulseWithin24MsStillPlays() {
        // A finger sliding from one button to the next releases and presses at once:
        // both pulses play, as before.
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        haptics.play(60, 1, ButtonPhase.RELEASE)
        r.now += 5_000_000L
        haptics.play(60, 1, ButtonPhase.PRESS)
        assertEquals(2, r.played.size)
    }

    @Test fun noVibratorFallsBackEveryTimeWithoutLookingAgain() {
        val r = Recorder(null)
        val haptics = r.haptics()
        repeat(5) { assertFalse(haptics.play(60, 1, ButtonPhase.PRESS)) }
        assertEquals(1, r.lookups)
        assertEquals(0, r.builds)
    }

    @Test fun refusedVibrationReportsFallbackAndIsNotCoalesced() {
        val r = Recorder(vibrator)
        val haptics = r.haptics()
        r.refuse = true
        assertFalse(haptics.play(60, 1, ButtonPhase.PRESS))
        r.refuse = false
        r.now += 1_000_000L
        assertTrue(haptics.play(60, 1, ButtonPhase.PRESS))
        assertEquals(1, r.played.size)
    }
}
