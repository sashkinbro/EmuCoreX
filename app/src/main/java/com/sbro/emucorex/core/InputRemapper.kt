// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import com.sbro.emucorex.data.InputRemapProfile
import com.sbro.emucorex.data.PadKeys
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/**
 * Sits between every local input source and the core: rewrites which pad key a press reaches
 * (swaps, remap table, D-pad <-> stick), then applies toggle, turbo, the walk modifier and the
 * trigger dead zone. Each (pad, source) keeps its own state so a touch press and a gamepad press
 * of the same button never release each other.
 *
 * Inputs are reduced to one value per output key: several inputs mapped onto the same game button
 * (for example L1 and a remapped R1) hold it until the last of them is released.
 */
object InputRemapper {

    /** Emits one already-remapped event to the core. */
    fun interface Sink {
        fun emit(padIndex: Int, key: Int, range: Int, pressed: Boolean, source: Int)
    }

    const val SOURCE_DIRECT = -1

    private data class Value(val range: Int, val pressed: Boolean) {
        companion object {
            val RELEASED = Value(0, false)
        }
    }

    private data class Channel(val pad: Int, val source: Int)

    private class ChannelState {
        /** input key -> (target key, raw value) */
        val inputs = HashMap<Int, Pair<Int, Value>>()
        /** target key -> last value sent to the core */
        val emitted = HashMap<Int, Value>()
        val latched = HashSet<Int>()
        var walkHeld = false
    }

    private val lock = Any()
    private val channels = HashMap<Channel, ChannelState>()
    private val turboScope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private var turboJob: Job? = null
    private var turboPhase = true

    @Volatile
    private var profile = InputRemapProfile()
    @Volatile
    private var keyMap: Map<Int, Int> = emptyMap()
    @Volatile
    var sink: Sink? = null
    @Volatile
    private var walkActive = false

    val activeProfile: InputRemapProfile get() = profile

    fun setProfile(next: InputRemapProfile) {
        val sanitized = next.sanitized()
        if (sanitized == profile) return
        val toRelease = synchronized(lock) {
            // Release everything first: a changed mapping must not strand a held target.
            val pending = releaseAllLocked()
            profile = sanitized
            keyMap = buildKeyMap(sanitized)
            pending
        }
        toRelease.forEach { (channel, key) -> sink?.emit(channel.pad, key, 0, false, channel.source) }
    }

    /** Clears state for one pad (and one source, or every source when [source] is null). */
    fun reset(padIndex: Int? = null, source: Int? = null) {
        synchronized(lock) {
            channels.keys.filter { (padIndex == null || it.pad == padIndex) && (source == null || it.source == source) }
                .forEach(channels::remove)
            walkActive = channels.values.any { it.walkHeld }
            updateTurboLocked()
        }
    }

    /** Returns false when the profile is empty, so callers can forward the event untouched. */
    fun process(padIndex: Int, key: Int, range: Int, pressed: Boolean, source: Int): Boolean {
        val current = profile
        // With no profile only the walk modifier needs the remapper, and it only touches the left stick.
        if (current.isDefault && key != PadKeys.WALK && (!walkActive || key !in PadKeys.LEFT_STICK)) return false
        val out = ArrayList<Triple<Int, Value, Int>>(4)
        synchronized(lock) {
            val channel = Channel(padIndex, source)
            val state = channels.getOrPut(channel) { ChannelState() }
            if (key == PadKeys.WALK) {
                if (state.walkHeld != pressed) {
                    state.walkHeld = pressed
                    PadKeys.LEFT_STICK.forEach { target -> recomputeLocked(state, target, current)?.let { out += Triple(target, it, source) } }
                    walkActive = channels.values.any { it.walkHeld }
                    // With no profile and no walk left anywhere, sticks go straight to the core again: drop
                    // every channel's bookkeeping (other sources were routed here only because of walk).
                    if (!walkActive && current.isDefault) channels.clear()
                }
            } else {
                var value = Value(range, pressed)
                if (key == PadKeys.L2 || key == PadKeys.R2) value = shapeTrigger(value, current)
                val target = keyMap[key] ?: key
                val previous = state.inputs[key]
                if (previous == null && !pressed && range <= 0 && key !in state.emitted) {
                    // A release for an input this channel never saw pressed: it was held while it still
                    // went straight to the core (no profile yet, or before a profile change). Release
                    // the raw key too so the core cannot keep it held.
                    out += Triple(key, Value.RELEASED, source)
                }
                if (previous != null && previous.first != target) {
                    state.inputs.remove(key)
                    recomputeLocked(state, previous.first, current)?.let { out += Triple(previous.first, it, source) }
                }
                if (target != PadKeys.NONE) {
                    val wasPressed = previous?.takeIf { it.first == target }?.second?.pressed == true
                    // Edges are taken after conversion: a stick only "presses" a button past half tilt,
                    // so small stick movements must not flip a toggled button.
                    val converted = convert(key, target, value)
                    if (target in current.toggleKeys && target !in PadKeys.STICK_DIRECTIONS) {
                        if (converted.pressed && !wasPressed) {
                            if (!state.latched.add(target)) state.latched.remove(target)
                        }
                    }
                    // Keyed by the raw value so a stick resting below half tilt is still known here.
                    if (value.pressed || value.range > 0) state.inputs[key] = target to converted
                    else state.inputs.remove(key)
                    recomputeLocked(state, target, current)?.let { out += Triple(target, it, source) }
                } else {
                    // Disabled button: remember it is held so its release is consumed as well.
                    if (value.pressed || value.range > 0) state.inputs[key] = target to value else state.inputs.remove(key)
                }
            }
            updateTurboLocked()
        }
        val target = sink ?: return true
        out.forEach { (key2, value, src) -> target.emit(padIndex, key2, value.range, value.pressed, src) }
        return true
    }

    private fun shapeTrigger(value: Value, p: InputRemapProfile): Value {
        if (value.range <= 0) return value // digital press or release
        val threshold = p.triggerDeadzonePercent * 255 / 100
        if (value.range <= threshold) return Value.RELEASED
        if (p.digitalTriggers) return Value(255, true)
        if (threshold == 0) return value
        val rescaled = ((value.range - threshold) * 255f / (255 - threshold)).toInt().coerceIn(1, 255)
        return Value(rescaled, true)
    }

    /** Converts a value between digital buttons and analog stick directions. */
    private fun convert(from: Int, to: Int, value: Value): Value {
        val fromStick = from in PadKeys.STICK_DIRECTIONS
        val toStick = to in PadKeys.STICK_DIRECTIONS
        return when {
            !fromStick && toStick -> if (value.pressed) Value(if (value.range > 0) value.range else 255, true) else Value.RELEASED
            // Digital buttons travel as range 0, like every touch and gamepad button press.
            fromStick && !toStick -> if (value.range >= STICK_TO_BUTTON_THRESHOLD) Value(0, true) else Value.RELEASED
            else -> value
        }
    }

    /** Merged value of a target; returns it only when it differs from what the core already has. */
    private fun recomputeLocked(state: ChannelState, target: Int, p: InputRemapProfile): Value? {
        var pressed = false
        var range = 0
        for ((t, v) in state.inputs.values) {
            if (t != target) continue
            pressed = pressed || v.pressed
            range = maxOf(range, v.range)
        }
        if (target in p.toggleKeys && target !in PadKeys.STICK_DIRECTIONS) {
            // A latched button is a digital hold: releasing the physical input must not resend it.
            pressed = target in state.latched
            range = 0
        }
        if (state.walkHeld && target in PadKeys.LEFT_STICK && range > 0) {
            range = (range * p.walkPercent / 100).coerceAtLeast(1)
        }
        if (target in p.turboKeys && pressed && !turboPhase) {
            pressed = false
            range = 0
        }
        val next = Value(range, pressed || range > 0 && target in PadKeys.STICK_DIRECTIONS)
        val last = state.emitted[target] ?: Value.RELEASED
        if (next == last) return null
        if (next == Value.RELEASED) state.emitted.remove(target) else state.emitted[target] = next
        return next
    }

    private fun turboHeldLocked(): Boolean {
        val p = profile
        if (p.turboKeys.isEmpty()) return false
        return channels.values.any { state ->
            state.inputs.values.any { (target, v) -> target in p.turboKeys && v.pressed } ||
                state.latched.any { it in p.turboKeys }
        }
    }

    private fun updateTurboLocked() {
        val needed = turboHeldLocked()
        if (needed && turboJob?.isActive != true) {
            turboJob = turboScope.launch { runTurbo() }
        } else if (!needed && turboJob != null) {
            turboJob?.cancel()
            turboJob = null
            turboPhase = true
        }
    }

    private suspend fun runTurbo() {
        while (isActiveCompat()) {
            val halfPeriod = (500L / profile.turboRateHz.coerceAtLeast(1)).coerceAtLeast(8L)
            delay(halfPeriod)
            val out = ArrayList<Pair<Channel, Pair<Int, Value>>>()
            synchronized(lock) {
                turboPhase = !turboPhase
                val p = profile
                channels.forEach { (channel, state) ->
                    p.turboKeys.forEach { target ->
                        recomputeLocked(state, target, p)?.let { out += channel to (target to it) }
                    }
                }
            }
            val target = sink ?: continue
            out.forEach { (channel, event) ->
                target.emit(channel.pad, event.first, event.second.range, event.second.pressed, channel.source)
            }
        }
    }

    private suspend fun isActiveCompat(): Boolean = kotlin.coroutines.coroutineContext.isActive

    private fun releaseAllLocked(): List<Pair<Channel, Int>> {
        val released = channels.flatMap { (channel, state) -> state.emitted.keys.map { channel to it } }
        channels.clear()
        walkActive = false
        turboJob?.cancel()
        turboJob = null
        turboPhase = true
        return released
    }

    internal fun buildKeyMap(p: InputRemapProfile): Map<Int, Int> {
        val map = HashMap<Int, Int>()
        fun swap(a: Int, b: Int) {
            val ta = map[a] ?: a
            val tb = map[b] ?: b
            map[a] = tb
            map[b] = ta
        }
        if (p.swapConfirm) swap(PadKeys.CROSS, PadKeys.CIRCLE)
        if (p.swapShoulders) {
            swap(PadKeys.L1, PadKeys.L2)
            swap(PadKeys.R1, PadKeys.R2)
        }
        if (p.swapSticks) {
            PadKeys.LEFT_STICK.zip(PadKeys.RIGHT_STICK).forEach { (l, r) -> swap(l, r) }
            swap(PadKeys.L3, PadKeys.R3)
        }
        // Both conversions name the physical control: the D-pad drives the game's left stick, and the
        // physical left stick drives the D-pad even when the sticks are swapped (the right stick then
        // still becomes the game's left stick).
        if (p.dpadAsLeftStick) PadKeys.DPAD.zip(PadKeys.LEFT_STICK).forEach { (d, s) -> map[d] = s }
        if (p.leftStickAsDpad) PadKeys.LEFT_STICK.zip(PadKeys.DPAD).forEach { (s, d) -> map[s] = d }
        map.putAll(p.buttonRemap)
        return map.filter { (k, v) -> k != v }
    }

    /** Half tilt is the conventional digital threshold for a stick mapped onto a button. */
    private const val STICK_TO_BUTTON_THRESHOLD = 128
}
