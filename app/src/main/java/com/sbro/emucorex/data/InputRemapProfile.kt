// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import com.sbro.emucorex.core.EmulatorStorage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import java.io.File

/**
 * What the game sees for each pad input, on top of every input device (touch overlay, gamepad,
 * keyboard). Keys are the emulator's pad key codes (see [PadKeys]); the same model works for any
 * console by changing the key list, which is what lets the other apps share it.
 */
@Serializable
data class InputRemapProfile(
    /** Swap Cross and Circle (Japanese confirm/cancel layout). */
    val swapConfirm: Boolean = false,
    /** L1 <-> L2 and R1 <-> R2. */
    val swapShoulders: Boolean = false,
    /** Left stick <-> right stick, including L3 <-> R3. */
    val swapSticks: Boolean = false,
    /** D-pad drives the left stick (full tilt) instead of the D-pad. */
    val dpadAsLeftStick: Boolean = false,
    /** Left stick drives the D-pad (8 directions) instead of the stick. */
    val leftStickAsDpad: Boolean = false,
    /** Explicit per-button remaps, applied after the swaps: source key -> target key, [PadKeys.NONE] disables. */
    val buttonRemap: Map<Int, Int> = emptyMap(),
    /** Game buttons that auto-fire while held. */
    val turboKeys: Set<Int> = emptySet(),
    val turboRateHz: Int = DEFAULT_TURBO_RATE_HZ,
    /** Game buttons that latch: one press holds, the next releases. */
    val toggleKeys: Set<Int> = emptySet(),
    /** Left stick tilt while the walk modifier is held, in percent. */
    val walkPercent: Int = DEFAULT_WALK_PERCENT,
    /** Analog L2/R2 below this travel count as released. */
    val triggerDeadzonePercent: Int = 0,
    /** Analog L2/R2 past the dead zone report full press. */
    val digitalTriggers: Boolean = false
) {
    val isDefault: Boolean get() = this == InputRemapProfile()

    fun sanitized(): InputRemapProfile = copy(
        buttonRemap = buttonRemap.filter { (from, to) -> from in PadKeys.REMAPPABLE && (to in PadKeys.REMAPPABLE || to == PadKeys.NONE) && from != to },
        turboKeys = turboKeys.filterTo(LinkedHashSet()) { it in PadKeys.TURBO_CAPABLE },
        toggleKeys = toggleKeys.filterTo(LinkedHashSet()) { it in PadKeys.TURBO_CAPABLE },
        turboRateHz = turboRateHz.coerceIn(MIN_TURBO_RATE_HZ, MAX_TURBO_RATE_HZ),
        walkPercent = walkPercent.coerceIn(MIN_WALK_PERCENT, 100),
        triggerDeadzonePercent = triggerDeadzonePercent.coerceIn(0, MAX_TRIGGER_DEADZONE_PERCENT)
    )

    companion object {
        const val DEFAULT_TURBO_RATE_HZ = 12
        const val MIN_TURBO_RATE_HZ = 4
        const val MAX_TURBO_RATE_HZ = 30
        const val DEFAULT_WALK_PERCENT = 50
        const val MIN_WALK_PERCENT = 10
        const val MAX_TRIGGER_DEADZONE_PERCENT = 80
    }
}

/** PS2 pad key codes as the native core understands them, plus app-side virtual keys. */
object PadKeys {
    const val NONE = -1
    const val UP = 19
    const val DOWN = 20
    const val LEFT = 21
    const val RIGHT = 22
    const val CROSS = 96
    const val CIRCLE = 97
    const val SQUARE = 99
    const val TRIANGLE = 100
    const val L1 = 102
    const val R1 = 103
    const val L2 = 104
    const val R2 = 105
    const val L3 = 106
    const val R3 = 107
    const val START = 108
    const val SELECT = 109
    const val LEFT_STICK_UP = 110
    const val LEFT_STICK_RIGHT = 111
    const val LEFT_STICK_DOWN = 112
    const val LEFT_STICK_LEFT = 113
    const val RIGHT_STICK_UP = 120
    const val RIGHT_STICK_RIGHT = 121
    const val RIGHT_STICK_DOWN = 122
    const val RIGHT_STICK_LEFT = 123

    /** Virtual: while held, the left stick tilt is scaled to [InputRemapProfile.walkPercent]. Never reaches the core. */
    const val WALK = 131

    val DPAD = listOf(UP, RIGHT, DOWN, LEFT)
    val LEFT_STICK = listOf(LEFT_STICK_UP, LEFT_STICK_RIGHT, LEFT_STICK_DOWN, LEFT_STICK_LEFT)
    val RIGHT_STICK = listOf(RIGHT_STICK_UP, RIGHT_STICK_RIGHT, RIGHT_STICK_DOWN, RIGHT_STICK_LEFT)
    val STICK_DIRECTIONS: Set<Int> = (LEFT_STICK + RIGHT_STICK).toSet()

    /** Buttons offered in the remap table, in pad order. */
    val BUTTONS = listOf(CROSS, CIRCLE, SQUARE, TRIANGLE, L1, R1, L2, R2, L3, R3, START, SELECT, UP, DOWN, LEFT, RIGHT)
    val REMAPPABLE: Set<Int> = (BUTTONS + LEFT_STICK + RIGHT_STICK).toSet()
    val TURBO_CAPABLE: Set<Int> = setOf(CROSS, CIRCLE, SQUARE, TRIANGLE, L1, R1, L2, R2, L3, R3, UP, DOWN, LEFT, RIGHT)

    fun label(key: Int): String = when (key) {
        CROSS -> "✕"
        CIRCLE -> "○"
        SQUARE -> "□"
        TRIANGLE -> "△"
        L1 -> "L1"
        R1 -> "R1"
        L2 -> "L2"
        R2 -> "R2"
        L3 -> "L3"
        R3 -> "R3"
        START -> "Start"
        SELECT -> "Select"
        UP -> "↑"
        DOWN -> "↓"
        LEFT -> "←"
        RIGHT -> "→"
        LEFT_STICK_UP -> "L↑"
        LEFT_STICK_DOWN -> "L↓"
        LEFT_STICK_LEFT -> "L←"
        LEFT_STICK_RIGHT -> "L→"
        RIGHT_STICK_UP -> "R↑"
        RIGHT_STICK_DOWN -> "R↓"
        RIGHT_STICK_LEFT -> "R←"
        RIGHT_STICK_RIGHT -> "R→"
        else -> "—"
    }
}

/** A game's own on-screen stick feel and idle dimming (Game manager → Controls). */
@Serializable
data class ControlFeelOverride(
    val floatingLeft: Boolean = false,
    val floatingRight: Boolean = false,
    val deadzonePercent: Int = AppPreferences.DEFAULT_TOUCH_STICK_DEADZONE,
    val response: Int = AppPreferences.TOUCH_STICK_RESPONSE_LINEAR,
    val snap8: Boolean = false,
    val autoDimSeconds: Int = AppPreferences.DEFAULT_OVERLAY_AUTO_DIM_SECONDS,
    val dimOpacity: Int = AppPreferences.DEFAULT_OVERLAY_DIM_OPACITY
) {
    fun sanitized() = copy(
        deadzonePercent = deadzonePercent.coerceIn(0, AppPreferences.MAX_TOUCH_STICK_DEADZONE),
        response = response.coerceIn(AppPreferences.TOUCH_STICK_RESPONSE_LINEAR, AppPreferences.TOUCH_STICK_RESPONSE_FAST),
        autoDimSeconds = autoDimSeconds.coerceIn(0, AppPreferences.MAX_OVERLAY_AUTO_DIM_SECONDS),
        dimOpacity = dimOpacity.coerceIn(AppPreferences.MIN_OVERLAY_DIM_OPACITY, 90)
    )
}

/** The global remap profile plus per-game overrides, stored in one small JSON file. */
@Serializable
data class InputRemapStore(
    val global: InputRemapProfile = InputRemapProfile(),
    /** Per-game profiles keyed by the per-game settings key; absent = the game follows [global]. */
    val games: Map<String, InputRemapProfile> = emptyMap(),
    /** Per-game on-screen stick feel / idle dimming; absent = the game follows the app settings. */
    val feel: Map<String, ControlFeelOverride> = emptyMap()
) {
    fun forGame(gameKey: String?): InputRemapProfile = gameKey?.let(games::get) ?: global
}

class InputRemapRepository(context: Context) {
    private val file = File(EmulatorStorage.appStateDir(context.applicationContext), FILE_NAME)

    fun read(): InputRemapStore = runCatching {
        if (!file.isFile) return InputRemapStore()
        JSON.decodeFromString(InputRemapStore.serializer(), file.readText()).sanitizedStore()
    }.getOrDefault(InputRemapStore())

    /** The whole store (global and per-game remaps, per-game stick feel) for settings backups. */
    fun exportJson(): JSONObject = JSONObject(JSON.encodeToString(InputRemapStore.serializer(), read()))

    /** Replaces the store with one from a backup; invalid entries are dropped, not trusted. */
    suspend fun importJson(json: JSONObject) {
        val incoming = JSON.decodeFromString(InputRemapStore.serializer(), json.toString()).sanitizedStore()
        update { incoming }
    }

    private fun InputRemapStore.sanitizedStore(): InputRemapStore = copy(
        global = global.sanitized(),
        games = games.mapValues { it.value.sanitized() }.filterKeys { it.isNotBlank() }.entries
            .take(MAX_GAME_PROFILES).associate { it.key to it.value },
        feel = feel.mapValues { it.value.sanitized() }.filterKeys { it.isNotBlank() }.entries
            .take(MAX_GAME_PROFILES).associate { it.key to it.value }
    )

    suspend fun update(transform: (InputRemapStore) -> InputRemapStore): InputRemapStore = withContext(Dispatchers.IO) {
        LOCK.withLock {
            val next = transform(read())
            file.parentFile?.mkdirs()
            file.replaceAtomically { it.write(JSON.encodeToString(InputRemapStore.serializer(), next).toByteArray(Charsets.UTF_8)) }
            com.sbro.emucorex.core.InputRemapper.setProfile(next.forGame(activeGameKey))
            mutableActiveFeel.value = activeGameKey?.let(next.feel::get)
            next
        }
    }

    /** Call when a game starts (its per-game key) or stops (null); applies the matching profile. */
    suspend fun activateGame(gameKey: String?) = withContext(Dispatchers.IO) {
        activeGameKey = gameKey
        val store = read()
        com.sbro.emucorex.core.InputRemapper.setProfile(store.forGame(gameKey))
        mutableActiveFeel.value = gameKey?.let(store.feel::get)
    }

    /** null removes the game's own stick feel so it follows the app settings again. */
    suspend fun setGameFeel(gameKey: String, feel: ControlFeelOverride?) = update { store ->
        store.copy(feel = if (feel == null) store.feel - gameKey else store.feel + (gameKey to feel.sanitized()))
    }

    suspend fun setGlobal(profile: InputRemapProfile) = update { it.copy(global = profile.sanitized()) }

    /** null removes the game's own profile so it follows the global one again. */
    suspend fun setGame(gameKey: String, profile: InputRemapProfile?) = update { store ->
        store.copy(games = if (profile == null) store.games - gameKey else store.games + (gameKey to profile.sanitized()))
    }

    companion object {
        private const val FILE_NAME = "input-remap.json"
        private const val MAX_GAME_PROFILES = 2000
        private val LOCK = Mutex()
        @Volatile
        private var activeGameKey: String? = null
        private val mutableActiveFeel = kotlinx.coroutines.flow.MutableStateFlow<ControlFeelOverride?>(null)
        /** The running game's own stick feel, or null when it follows the app settings. */
        val activeFeel: kotlinx.coroutines.flow.StateFlow<ControlFeelOverride?> = mutableActiveFeel
        private val JSON = Json { ignoreUnknownKeys = true; encodeDefaults = false }
    }
}
