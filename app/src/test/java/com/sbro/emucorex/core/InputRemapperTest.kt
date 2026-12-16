package com.sbro.emucorex.core

import com.sbro.emucorex.data.InputRemapProfile
import com.sbro.emucorex.data.PadKeys
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.util.Collections

class InputRemapperTest {
    private data class Ev(val pad: Int, val key: Int, val range: Int, val pressed: Boolean, val source: Int)

    private val events: MutableList<Ev> = Collections.synchronizedList(ArrayList())

    @Before fun setUp() {
        InputRemapper.sink = null
        InputRemapper.setProfile(InputRemapProfile())
        InputRemapper.reset()
        InputRemapper.sink = InputRemapper.Sink { pad, key, range, pressed, source ->
            events += Ev(pad, key, range, pressed, source)
        }
    }

    @After fun tearDown() {
        InputRemapper.sink = null
        InputRemapper.setProfile(InputRemapProfile())
        InputRemapper.reset()
    }

    private fun profile(p: InputRemapProfile) {
        InputRemapper.setProfile(p)
        events.clear()
    }

    private fun press(key: Int, range: Int = 0, source: Int = TOUCH, pad: Int = 0) =
        InputRemapper.process(pad, key, range, true, source)

    private fun release(key: Int, source: Int = TOUCH, pad: Int = 0) =
        InputRemapper.process(pad, key, 0, false, source)

    private fun stick(key: Int, range: Int, source: Int = TOUCH) =
        InputRemapper.process(0, key, range, range > 0, source)

    private fun take(): List<Ev> = synchronized(events) { events.toList().also { events.clear() } }

    @Test fun defaultProfilePassesEverythingThrough() {
        assertFalse(press(PadKeys.CROSS))
        assertFalse(stick(PadKeys.LEFT_STICK_UP, 200))
        assertTrue(take().isEmpty())
    }

    @Test fun swapConfirmSendsCircleForCross() {
        profile(InputRemapProfile(swapConfirm = true))
        assertTrue(press(PadKeys.CROSS))
        assertEquals(listOf(Ev(0, PadKeys.CIRCLE, 0, true, TOUCH)), take())
        release(PadKeys.CROSS)
        assertEquals(listOf(Ev(0, PadKeys.CIRCLE, 0, false, TOUCH)), take())
        press(PadKeys.CIRCLE)
        assertEquals(PadKeys.CROSS, take().single().key)
    }

    @Test fun swapShouldersExchangesBumpersAndTriggers() {
        profile(InputRemapProfile(swapShoulders = true))
        press(PadKeys.L1); press(PadKeys.R2)
        assertEquals(listOf(PadKeys.L2, PadKeys.R1), take().map { it.key })
    }

    @Test fun swapSticksMovesDirectionsAndClicks() {
        profile(InputRemapProfile(swapSticks = true))
        stick(PadKeys.LEFT_STICK_UP, 200)
        press(PadKeys.L3)
        assertEquals(
            listOf(Ev(0, PadKeys.RIGHT_STICK_UP, 200, true, TOUCH), Ev(0, PadKeys.R3, 0, true, TOUCH)),
            take()
        )
    }

    @Test fun dpadDrivesLeftStickAtFullTilt() {
        profile(InputRemapProfile(dpadAsLeftStick = true))
        press(PadKeys.UP)
        assertEquals(listOf(Ev(0, PadKeys.LEFT_STICK_UP, 255, true, TOUCH)), take())
        release(PadKeys.UP)
        assertEquals(listOf(Ev(0, PadKeys.LEFT_STICK_UP, 0, false, TOUCH)), take())
    }

    @Test fun leftStickDrivesDpadPastHalfTilt() {
        profile(InputRemapProfile(leftStickAsDpad = true))
        stick(PadKeys.LEFT_STICK_RIGHT, 60)
        assertTrue("below threshold must not press", take().isEmpty())
        stick(PadKeys.LEFT_STICK_RIGHT, 200)
        assertEquals(listOf(Ev(0, PadKeys.RIGHT, 0, true, TOUCH)), take())
        stick(PadKeys.LEFT_STICK_RIGHT, 0)
        assertEquals(listOf(Ev(0, PadKeys.RIGHT, 0, false, TOUCH)), take())
    }

    @Test fun leftStickAsDpadFollowsThePhysicalLeftStickWhenSticksAreSwapped() {
        profile(InputRemapProfile(swapSticks = true, leftStickAsDpad = true))
        stick(PadKeys.LEFT_STICK_RIGHT, 200)
        assertEquals(PadKeys.RIGHT, take().single().key)
        stick(PadKeys.RIGHT_STICK_RIGHT, 200)
        assertEquals(PadKeys.LEFT_STICK_RIGHT, take().single().key)
    }

    @Test fun explicitRemapWinsOverSwapAndNoneDisables() {
        profile(InputRemapProfile(swapConfirm = true, buttonRemap = mapOf(PadKeys.CROSS to PadKeys.SQUARE, PadKeys.START to PadKeys.NONE)))
        press(PadKeys.CROSS)
        assertEquals(PadKeys.SQUARE, take().single().key)
        assertTrue("a disabled button is consumed", press(PadKeys.START))
        assertTrue(take().isEmpty())
    }

    @Test fun buttonCanDriveAStickDirection() {
        profile(InputRemapProfile(buttonRemap = mapOf(PadKeys.L1 to PadKeys.RIGHT_STICK_UP)))
        press(PadKeys.L1)
        assertEquals(listOf(Ev(0, PadKeys.RIGHT_STICK_UP, 255, true, TOUCH)), take())
    }

    @Test fun twoInputsOnOneTargetHoldItUntilBothRelease() {
        profile(InputRemapProfile(buttonRemap = mapOf(PadKeys.R1 to PadKeys.L1)))
        press(PadKeys.L1)
        press(PadKeys.R1)
        assertEquals(1, take().size)
        release(PadKeys.L1)
        assertTrue("still held by R1", take().isEmpty())
        release(PadKeys.R1)
        assertEquals(listOf(Ev(0, PadKeys.L1, 0, false, TOUCH)), take())
    }

    @Test fun sourcesDoNotReleaseEachOther() {
        profile(InputRemapProfile(swapConfirm = true))
        press(PadKeys.CROSS, source = TOUCH)
        press(PadKeys.CROSS, source = GAMEPAD)
        take()
        release(PadKeys.CROSS, source = TOUCH)
        assertEquals(listOf(Ev(0, PadKeys.CIRCLE, 0, false, TOUCH)), take())
        release(PadKeys.CROSS, source = GAMEPAD)
        assertEquals(listOf(Ev(0, PadKeys.CIRCLE, 0, false, GAMEPAD)), take())
    }

    @Test fun padsAreIndependent() {
        profile(InputRemapProfile(swapConfirm = true))
        press(PadKeys.CROSS, pad = 0)
        press(PadKeys.CROSS, pad = 1)
        assertEquals(listOf(0, 1), take().map { it.pad })
    }

    @Test fun toggleLatchesOnPressAndUnlatchesOnNextPress() {
        profile(InputRemapProfile(toggleKeys = setOf(PadKeys.CROSS)))
        press(PadKeys.CROSS)
        assertEquals(listOf(true), take().map { it.pressed })
        release(PadKeys.CROSS)
        assertTrue("release keeps it held", take().isEmpty())
        press(PadKeys.CROSS)
        assertEquals(listOf(false), take().map { it.pressed })
        release(PadKeys.CROSS)
        assertTrue(take().isEmpty())
    }

    @Test fun walkScalesLeftStickAndRestoresOnRelease() {
        // No profile at all: walk must still work.
        press(PadKeys.WALK)
        assertTrue(stick(PadKeys.LEFT_STICK_UP, 200))
        assertEquals(listOf(Ev(0, PadKeys.LEFT_STICK_UP, 100, true, TOUCH)), take())
        assertFalse("right stick goes straight to the core, unscaled", stick(PadKeys.RIGHT_STICK_UP, 200))
        assertTrue(take().isEmpty())
        release(PadKeys.WALK)
        assertEquals(listOf(Ev(0, PadKeys.LEFT_STICK_UP, 200, true, TOUCH)), take())
        assertFalse("bypass again once walk is released", stick(PadKeys.LEFT_STICK_UP, 180))
    }

    @Test fun walkUsesProfilePercent() {
        profile(InputRemapProfile(walkPercent = 30))
        press(PadKeys.WALK)
        stick(PadKeys.LEFT_STICK_LEFT, 255)
        assertEquals(76, take().single().range)
    }

    @Test fun triggerDeadZoneRescalesAndDigitalTriggersSaturate() {
        profile(InputRemapProfile(triggerDeadzonePercent = 20))
        assertTrue(InputRemapper.process(0, PadKeys.L2, 40, true, GAMEPAD))
        assertTrue("inside the dead zone", take().isEmpty())
        InputRemapper.process(0, PadKeys.L2, 153, true, GAMEPAD)
        assertEquals(127, take().single().range)
        InputRemapper.process(0, PadKeys.L2, 255, true, GAMEPAD)
        assertEquals(255, take().single().range)

        profile(InputRemapProfile(triggerDeadzonePercent = 10, digitalTriggers = true))
        InputRemapper.process(0, PadKeys.R2, 60, true, GAMEPAD)
        assertEquals(255, take().single().range)
        InputRemapper.process(0, PadKeys.R2, 10, true, GAMEPAD)
        assertEquals(listOf(false), take().map { it.pressed })
    }

    @Test fun digitalTriggerPressIsNotSwallowedByDeadZone() {
        profile(InputRemapProfile(triggerDeadzonePercent = 50))
        press(PadKeys.R2, range = 0)
        assertEquals(listOf(true), take().map { it.pressed })
    }

    @Test fun changingProfileReleasesHeldTargets() {
        profile(InputRemapProfile(swapConfirm = true))
        press(PadKeys.CROSS)
        take()
        InputRemapper.setProfile(InputRemapProfile(swapShoulders = true))
        assertEquals(listOf(Ev(0, PadKeys.CIRCLE, 0, false, TOUCH)), take())
    }

    @Test fun turboPulsesWhileHeldAndStopsReleased() {
        profile(InputRemapProfile(turboKeys = setOf(PadKeys.CROSS), turboRateHz = 30))
        press(PadKeys.CROSS)
        Thread.sleep(400)
        val pulses = take().filter { it.key == PadKeys.CROSS }
        assertTrue("expected repeated presses, got ${pulses.size}", pulses.count { it.pressed } >= 3)
        assertTrue(pulses.any { !it.pressed })
        release(PadKeys.CROSS)
        Thread.sleep(100)
        val tail = take()
        assertTrue("turbo must end released", tail.isEmpty() || !tail.last().pressed)
        Thread.sleep(150)
        assertTrue("no pulses after release", take().isEmpty())
    }

    @Test fun keyMapComposesSwapsInOrder() {
        val map = InputRemapper.buildKeyMap(InputRemapProfile(swapShoulders = true, buttonRemap = mapOf(PadKeys.L2 to PadKeys.CROSS)))
        assertEquals(PadKeys.L2, map[PadKeys.L1])
        assertEquals(PadKeys.CROSS, map[PadKeys.L2])
        assertEquals(PadKeys.R2, map[PadKeys.R1])
    }

    @Test fun sanitizedDropsInvalidEntriesAndClamps() {
        val p = InputRemapProfile(
            buttonRemap = mapOf(PadKeys.CROSS to PadKeys.CROSS, 9999 to PadKeys.CROSS, PadKeys.CIRCLE to 9999, PadKeys.SQUARE to PadKeys.NONE),
            turboKeys = setOf(PadKeys.START, PadKeys.CROSS),
            toggleKeys = setOf(PadKeys.SELECT, PadKeys.L2),
            turboRateHz = 500,
            walkPercent = 0,
            triggerDeadzonePercent = 99
        ).sanitized()
        assertEquals(mapOf(PadKeys.SQUARE to PadKeys.NONE), p.buttonRemap)
        assertEquals(setOf(PadKeys.CROSS), p.turboKeys)
        assertEquals(setOf(PadKeys.L2), p.toggleKeys)
        assertEquals(InputRemapProfile.MAX_TURBO_RATE_HZ, p.turboRateHz)
        assertEquals(InputRemapProfile.MIN_WALK_PERCENT, p.walkPercent)
        assertEquals(InputRemapProfile.MAX_TRIGGER_DEADZONE_PERCENT, p.triggerDeadzonePercent)
        assertTrue(InputRemapProfile().isDefault)
        assertFalse(p.isDefault)
    }

    private companion object {
        const val TOUCH = InputRemapper.SOURCE_DIRECT
        const val GAMEPAD = 1
    }
}
