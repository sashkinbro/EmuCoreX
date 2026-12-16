package com.sbro.emucorex.core

import com.sbro.emucorex.data.InputRemapProfile
import com.sbro.emucorex.data.PadKeys
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import kotlin.random.Random

/**
 * Every combination of the remap options must work together: random input sequences across pads
 * and sources are checked after every event against an independent model of what the game should
 * see. Catches stuck buttons, lost releases, leaked virtual keys and options that cancel each other.
 */
class InputRemapperCompatibilityTest {
    private data class Channel(val pad: Int, val source: Int)
    private data class Out(val range: Int, val pressed: Boolean)

    /** Game keys whose current core value was last written by the remapper (not passed straight through). */
    private val remapperOwned = HashSet<Pair<Channel, Int>>()

    /** What the core currently holds, per channel and game key, as the bridge would have sent it. */
    private val core = HashMap<Channel, HashMap<Int, Out>>()
    private var failure: String? = null
    /** Recent events, appended to every failure so a broken combination can be replayed by eye. */
    private val trace = ArrayDeque<String>()

    private fun note(line: String) {
        trace.addLast(line)
        if (trace.size > 24) trace.removeFirst()
    }

    private fun fail(message: String): Nothing = org.junit.Assert.fail(message + "\n  trace:\n    " + trace.joinToString("\n    ")) as Nothing

    private fun record(pad: Int, key: Int, range: Int, pressed: Boolean, source: Int) = record(pad, key, range, pressed, source, true)

    private fun record(pad: Int, key: Int, range: Int, pressed: Boolean, source: Int, fromRemapper: Boolean) {
        note("    core <- ${if (fromRemapper) "remap" else "direct"} pad$pad src$source ${PadKeys.label(key)} r=$range p=$pressed")
        if (failure != null) return
        if (key == PadKeys.WALK) failure = "WALK leaked to the core"
        else if (key !in GAME_KEYS) failure = "invalid key $key sent to the core"
        val keys = core.getOrPut(Channel(pad, source)) { HashMap() }
        val next = Out(range, pressed)
        val owner = Channel(pad, source) to key
        // With no profile the remapper only sees sticks while walk is held and forgets them after, so
        // re-sending an unchanged value there is expected; with a profile it must never repeat itself.
        if (fromRemapper && !InputRemapper.activeProfile.isDefault && owner in remapperOwned && keys[key] == next && next.pressed) failure = "duplicate event for $key ($next)"
        if (fromRemapper) remapperOwned += owner else remapperOwned -= owner
        if (next.pressed || next.range > 0) keys[key] = next else keys.remove(key)
    }

    @Before fun setUp() {
        InputRemapper.sink = null
        InputRemapper.setProfile(InputRemapProfile())
        InputRemapper.reset()
        InputRemapper.sink = InputRemapper.Sink { pad, key, range, pressed, source -> record(pad, key, range, pressed, source) }
    }

    @After fun tearDown() {
        InputRemapper.sink = null
        InputRemapper.setProfile(InputRemapProfile())
        InputRemapper.reset()
    }

    /** Sends one event the way EmulatorBridge does: untouched when the remapper declines it. */
    private fun send(pad: Int, key: Int, range: Int, pressed: Boolean, source: Int) {
        note("in pad$pad src$source ${if (key == PadKeys.WALK) "WALK" else PadKeys.label(key)} r=$range p=$pressed")
        if (!InputRemapper.process(pad, key, range, pressed, source)) record(pad, key, range, pressed, source, fromRemapper = false)
    }

    // ---- Independent model -------------------------------------------------------------------

    private class Model(val profile: InputRemapProfile) {
        val map = InputRemapper.buildKeyMap(profile)
        /** channel -> input key -> raw (range, pressed) currently held */
        val held = HashMap<Channel, HashMap<Int, Out>>()
        val latched = HashMap<Channel, HashSet<Int>>()
        /** channel -> input key -> whether it last counted as pressing its target */
        val effective = HashMap<Channel, HashMap<Int, Boolean>>()

        fun target(key: Int) = map[key] ?: key

        fun effectivePressed(key: Int, raw: Out): Boolean {
            var r = raw
            if ((key == PadKeys.L2 || key == PadKeys.R2) && r.range > 0) {
                val threshold = profile.triggerDeadzonePercent * 255 / 100
                r = if (r.range <= threshold) Out(0, false) else Out(r.range, true)
            }
            val t = target(key)
            val fromStick = key in PadKeys.STICK_DIRECTIONS
            val toStick = t in PadKeys.STICK_DIRECTIONS
            return when {
                fromStick && !toStick -> r.range >= 128
                toStick -> r.pressed || r.range > 0
                else -> r.pressed
            }
        }

        fun onEvent(ch: Channel, key: Int, raw: Out) {
            if (key == PadKeys.WALK) return
            val t = target(key)
            val now = t != PadKeys.NONE && effectivePressed(key, raw)
            val before = effective.getOrPut(ch) { HashMap() }[key] == true
            if (t in profile.toggleKeys && t !in PadKeys.STICK_DIRECTIONS && now && !before) {
                val set = latched.getOrPut(ch) { HashSet() }
                if (!set.add(t)) set.remove(t)
            }
            effective.getValue(ch)[key] = now
            val inputs = held.getOrPut(ch) { HashMap() }
            if (raw.pressed || raw.range > 0) inputs[key] = raw else inputs.remove(key)
        }

        fun expectedPressed(ch: Channel, gameKey: Int): Boolean {
            if (gameKey in profile.toggleKeys && gameKey !in PadKeys.STICK_DIRECTIONS) {
                return gameKey in latched[ch].orEmpty()
            }
            return held[ch].orEmpty().any { (key, raw) -> target(key) == gameKey && effectivePressed(key, raw) }
        }

        fun clear() { held.clear(); latched.clear(); effective.clear() }
    }

    private fun assertMatches(model: Model, step: String) {
        failure?.let { fail("$step: $it") }
        val channels = core.keys + model.held.keys + model.latched.keys
        for (ch in channels) for (key in GAME_KEYS) {
            val actual = core[ch]?.get(key)?.let { it.pressed || it.range > 0 } == true
            val expected = model.expectedPressed(ch, key)
            if (actual != expected) {
                fail("$step: ${PadKeys.label(key)} on $ch is ${if (actual) "held" else "released"}, expected ${if (expected) "held" else "released"} — ${model.profile}")
            }
        }
    }

    private fun runSequence(profile: InputRemapProfile, seed: Int, steps: Int, switchTo: InputRemapProfile? = null) {
        InputRemapper.setProfile(InputRemapProfile())
        InputRemapper.reset()
        core.clear()
        trace.clear()
        remapperOwned.clear()
        failure = null
        InputRemapper.setProfile(profile)
        var model = Model(profile.sanitized())
        val rnd = Random(seed)
        val physical = HashMap<Channel, HashMap<Int, Out>>()
        val walk = HashMap<Channel, Boolean>()

        fun event(ch: Channel, key: Int, raw: Out, label: String) {
            physical.getOrPut(ch) { HashMap() }.let { if (raw.pressed || raw.range > 0) it[key] = raw else it.remove(key) }
            model.onEvent(ch, key, raw)
            send(ch.pad, key, raw.range, raw.pressed, ch.source)
            assertMatches(model, label)
        }

        for (i in 0 until steps) {
            if (switchTo != null && switchTo.sanitized() != model.profile && i == steps / 2) {
                // Switch while buttons, sticks and walk are still held: everything must come out released,
                // and the later physical releases must not resurrect or strand anything.
                val oldProfile = model.profile
                InputRemapper.setProfile(switchTo)
                model = Model(switchTo.sanitized())
                walk.clear()
                // Keys that went straight to the core (old profile empty) stay held until their physical
                // release, which is checked just below; everything the remapper held must be released now.
                if (!oldProfile.isDefault && oldProfile != model.profile) {
                    for ((ch, keys) in core) for ((key, value) in keys) {
                        fail("held ${PadKeys.label(key)}=$value on $ch survived the profile switch")
                    }
                }
                // Inputs still physically held become "unknown" to the new profile; let them go now.
                physical.forEach { (ch, keys) -> keys.keys.toList().forEach { key -> send(ch.pad, key, 0, false, ch.source) } }
                physical.clear()
                for ((ch, keys) in core) assertTrue("stuck after switch+release on $ch: $keys", keys.isEmpty())
                assertMatches(model, "after profile switch")
            }
            val ch = Channel(rnd.nextInt(2), if (rnd.nextBoolean()) InputRemapper.SOURCE_DIRECT else 1)
            val key = INPUT_KEYS[rnd.nextInt(INPUT_KEYS.size)]
            when {
                key == PadKeys.WALK -> {
                    val next = !(walk[ch] ?: false)
                    walk[ch] = next
                    send(ch.pad, key, 0, next, ch.source)
                    assertMatches(model, "#$i walk=$next")
                }
                key in PadKeys.STICK_DIRECTIONS -> {
                    val range = STICK_RANGES[rnd.nextInt(STICK_RANGES.size)]
                    event(ch, key, Out(range, range > 0), "#$i stick ${PadKeys.label(key)}=$range")
                }
                (key == PadKeys.L2 || key == PadKeys.R2) && rnd.nextBoolean() -> {
                    val range = rnd.nextInt(256)
                    event(ch, key, Out(range, range > 0), "#$i analog ${PadKeys.label(key)}=$range")
                }
                else -> {
                    val down = physical[ch]?.containsKey(key) != true
                    event(ch, key, Out(0, down), "#$i ${PadKeys.label(key)} ${if (down) "down" else "up"}")
                }
            }
        }
        // Let go of everything: nothing may stay held except latched toggles.
        walk.filterValues { it }.keys.forEach { send(it.pad, PadKeys.WALK, 0, false, it.source) }
        physical.forEach { (ch, keys) -> keys.keys.toList().forEach { key -> event(ch, key, Out(0, false), "release ${PadKeys.label(key)}") } }
        for ((ch, keys) in core) for ((key, value) in keys) {
            val latchedToggle = key in model.profile.toggleKeys && key in model.latched[ch].orEmpty()
            assertTrue("stuck ${PadKeys.label(key)}=$value on $ch after releasing all — ${model.profile}", latchedToggle)
        }
    }

    // ---- Tests ---------------------------------------------------------------------------------

    @Test fun everyOptionCombinationKeepsTheGameStateConsistent() {
        var count = 0
        for (mask in 0 until 64) for (remap in REMAP_VARIANTS) for (toggles in TOGGLE_VARIANTS) for (deadzone in intArrayOf(0, 30)) {
            val profile = InputRemapProfile(
                swapConfirm = mask and 1 != 0,
                swapShoulders = mask and 2 != 0,
                swapSticks = mask and 4 != 0,
                dpadAsLeftStick = mask and 8 != 0,
                leftStickAsDpad = mask and 16 != 0,
                digitalTriggers = mask and 32 != 0,
                buttonRemap = remap,
                toggleKeys = toggles,
                triggerDeadzonePercent = deadzone,
                walkPercent = 40
            )
            runSequence(profile, seed = count, steps = 120)
            count++
        }
        assertEquals(64 * REMAP_VARIANTS.size * TOGGLE_VARIANTS.size * 2, count)
    }

    @Test fun switchingProfilesMidPlayNeverStrandsAButton() {
        val profiles = listOf(
            InputRemapProfile(),
            InputRemapProfile(swapConfirm = true, swapSticks = true),
            InputRemapProfile(leftStickAsDpad = true, toggleKeys = setOf(PadKeys.RIGHT)),
            InputRemapProfile(dpadAsLeftStick = true, buttonRemap = mapOf(PadKeys.CROSS to PadKeys.RIGHT_STICK_UP)),
            InputRemapProfile(swapShoulders = true, triggerDeadzonePercent = 40, digitalTriggers = true)
        )
        var seed = 1000
        for (a in profiles) for (b in profiles) runSequence(a, seed++, steps = 160, switchTo = b)
    }

    @Test fun keyHeldBeforeWalkIsStillReleased() {
        // No profile: △ goes straight to the core, then walk starts routing input through the remapper.
        send(0, PadKeys.TRIANGLE, 0, true, 1)
        send(0, PadKeys.LEFT_STICK_UP, 200, true, 1)
        send(0, PadKeys.WALK, 0, true, 1)
        send(0, PadKeys.TRIANGLE, 0, false, 1)
        send(0, PadKeys.LEFT_STICK_UP, 0, false, 1)
        send(0, PadKeys.WALK, 0, false, 1)
        assertTrue("nothing may stay held: $core", core.values.all { it.isEmpty() })
        failure?.let(::fail)
    }

    @Test fun keyHeldAcrossAProfileChangeIsReleased() {
        send(0, PadKeys.CROSS, 0, true, 1) // passthrough, no profile
        send(0, PadKeys.LEFT_STICK_RIGHT, 220, true, 1)
        InputRemapper.setProfile(InputRemapProfile(swapConfirm = true, leftStickAsDpad = true))
        send(0, PadKeys.CROSS, 0, false, 1)
        send(0, PadKeys.LEFT_STICK_RIGHT, 0, false, 1)
        assertTrue("nothing may stay held: $core", core.values.all { it.isEmpty() })
        failure?.let(::fail)
    }

    @Test fun disabledButtonStaysSilent() {
        val events = ArrayList<Int>()
        InputRemapper.sink = InputRemapper.Sink { _, k, _, _, _ -> events += k }
        InputRemapper.setProfile(InputRemapProfile(buttonRemap = mapOf(PadKeys.START to PadKeys.NONE)))
        InputRemapper.process(0, PadKeys.START, 0, true, 1)
        InputRemapper.process(0, PadKeys.START, 0, false, 1)
        assertTrue(events.isEmpty())
    }

    @Test fun eachInputLandsExactlyOnItsMappedTarget() {
        for (mask in 0 until 32) for (remap in REMAP_VARIANTS) {
            val profile = InputRemapProfile(
                swapConfirm = mask and 1 != 0, swapShoulders = mask and 2 != 0, swapSticks = mask and 4 != 0,
                dpadAsLeftStick = mask and 8 != 0, leftStickAsDpad = mask and 16 != 0, buttonRemap = remap
            )
            InputRemapper.setProfile(profile)
            val map = InputRemapper.buildKeyMap(profile)
            for (key in INPUT_KEYS - PadKeys.WALK) {
                val events = ArrayList<Pair<Int, Boolean>>()
                InputRemapper.sink = InputRemapper.Sink { _, k, _, p, _ -> events += k to p }
                val range = if (key in PadKeys.STICK_DIRECTIONS) 255 else 0
                if (!InputRemapper.process(0, key, range, true, 7)) events += key to true
                if (!InputRemapper.process(0, key, 0, false, 7)) events += key to false
                val target = map[key] ?: key
                val expected = if (target == PadKeys.NONE) emptyList() else listOf(target to true, target to false)
                assertEquals("${PadKeys.label(key)} with $profile", expected, events)
            }
            InputRemapper.reset()
        }
        InputRemapper.sink = InputRemapper.Sink { pad, key, range, pressed, source -> record(pad, key, range, pressed, source) }
    }

    @Test fun swapsAloneArePermutations() {
        for (mask in 0 until 8) {
            val map = InputRemapper.buildKeyMap(
                InputRemapProfile(swapConfirm = mask and 1 != 0, swapShoulders = mask and 2 != 0, swapSticks = mask and 4 != 0)
            )
            assertEquals("no two inputs may collapse onto one target", map.size, map.values.toSet().size)
            assertEquals(map.keys, map.values.toSet())
        }
    }

    @Test fun walkScalesTheGamesLeftStickWhicheverControlDrivesIt() {
        val events = ArrayList<Triple<Int, Int, Boolean>>()
        InputRemapper.sink = InputRemapper.Sink { _, k, r, p, _ -> events += Triple(k, r, p) }

        InputRemapper.setProfile(InputRemapProfile(swapSticks = true, walkPercent = 50))
        InputRemapper.process(0, PadKeys.WALK, 0, true, 1)
        InputRemapper.process(0, PadKeys.RIGHT_STICK_UP, 200, true, 1)
        InputRemapper.process(0, PadKeys.LEFT_STICK_UP, 200, true, 1)
        assertEquals(listOf(Triple(PadKeys.LEFT_STICK_UP, 100, true), Triple(PadKeys.RIGHT_STICK_UP, 200, true)), events)

        events.clear()
        InputRemapper.setProfile(InputRemapProfile(dpadAsLeftStick = true, walkPercent = 50))
        events.clear()
        InputRemapper.process(0, PadKeys.WALK, 0, true, 1)
        InputRemapper.process(0, PadKeys.UP, 0, true, 1)
        assertEquals(listOf(Triple(PadKeys.LEFT_STICK_UP, 127, true)), events)
        InputRemapper.process(0, PadKeys.WALK, 0, false, 1)
        assertEquals(Triple(PadKeys.LEFT_STICK_UP, 255, true), events.last())
    }

    @Test fun walkOnOneSourceDoesNotSlowAnother() {
        val events = ArrayList<Pair<Int, Int>>()
        InputRemapper.sink = InputRemapper.Sink { _, _, r, _, s -> events += s to r }
        InputRemapper.process(0, PadKeys.WALK, 0, true, InputRemapper.SOURCE_DIRECT)
        InputRemapper.process(0, PadKeys.LEFT_STICK_UP, 200, true, 1)
        assertEquals(listOf(1 to 200), events)
    }

    @Test fun smallStickMovesNeverFlipAToggledButton() {
        val events = ArrayList<Pair<Int, Boolean>>()
        InputRemapper.sink = InputRemapper.Sink { _, k, _, p, _ -> events += k to p }
        InputRemapper.setProfile(InputRemapProfile(leftStickAsDpad = true, toggleKeys = setOf(PadKeys.RIGHT)))
        repeat(10) { InputRemapper.process(0, PadKeys.LEFT_STICK_RIGHT, 20 + it * 10, true, 1) }
        assertTrue("below half tilt nothing happens: $events", events.isEmpty())
        InputRemapper.process(0, PadKeys.LEFT_STICK_RIGHT, 220, true, 1)
        InputRemapper.process(0, PadKeys.LEFT_STICK_RIGHT, 250, true, 1)
        InputRemapper.process(0, PadKeys.LEFT_STICK_RIGHT, 0, false, 1)
        assertEquals("one push past half tilt latches once", listOf(PadKeys.RIGHT to true), events)
    }

    @Test fun turboFollowsRemappedTargetAndLatchedToggle() {
        val events = java.util.Collections.synchronizedList(ArrayList<Pair<Int, Boolean>>())
        InputRemapper.sink = InputRemapper.Sink { _, k, _, p, _ -> events += k to p }
        InputRemapper.setProfile(
            InputRemapProfile(buttonRemap = mapOf(PadKeys.L1 to PadKeys.SQUARE), turboKeys = setOf(PadKeys.SQUARE), toggleKeys = setOf(PadKeys.SQUARE), turboRateHz = 30)
        )
        InputRemapper.process(0, PadKeys.L1, 0, true, 1)
        InputRemapper.process(0, PadKeys.L1, 0, false, 1)
        Thread.sleep(300)
        val latchedPulses = synchronized(events) { events.toList() }
        assertTrue("latched turbo keeps pulsing: $latchedPulses", latchedPulses.count { it == PadKeys.SQUARE to true } >= 3)
        InputRemapper.process(0, PadKeys.L1, 0, true, 1) // unlatch
        InputRemapper.process(0, PadKeys.L1, 0, false, 1)
        Thread.sleep(80)
        events.clear()
        Thread.sleep(200)
        assertTrue("turbo stops once unlatched: $events", events.isEmpty())
        assertFalse(events.any { it.first != PadKeys.SQUARE })
    }

    private companion object {
        val GAME_KEYS: Set<Int> = PadKeys.REMAPPABLE
        val INPUT_KEYS: List<Int> = PadKeys.BUTTONS + PadKeys.LEFT_STICK + PadKeys.RIGHT_STICK + PadKeys.WALK
        val STICK_RANGES = intArrayOf(0, 40, 127, 128, 200, 255)
        val REMAP_VARIANTS: List<Map<Int, Int>> = listOf(
            emptyMap(),
            mapOf(PadKeys.CROSS to PadKeys.L1, PadKeys.L1 to PadKeys.CROSS),
            mapOf(PadKeys.L1 to PadKeys.RIGHT_STICK_UP, PadKeys.START to PadKeys.NONE),
            mapOf(PadKeys.SQUARE to PadKeys.CIRCLE, PadKeys.UP to PadKeys.TRIANGLE)
        )
        val TOGGLE_VARIANTS: List<Set<Int>> = listOf(emptySet(), setOf(PadKeys.CROSS, PadKeys.RIGHT, PadKeys.L2))
    }
}
