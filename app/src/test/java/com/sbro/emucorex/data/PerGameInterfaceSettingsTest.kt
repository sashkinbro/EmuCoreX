package com.sbro.emucorex.data

import com.sbro.emucorex.ui.emulation.EmulationUiState
import com.sbro.emucorex.ui.emulation.toInterfaceSettings
import com.sbro.emucorex.ui.emulation.withInterfaceSettings
import kotlinx.serialization.json.Json
import org.junit.Assert.*
import org.junit.Test

class PerGameInterfaceSettingsTest {
    private val defaults = PerGameInterfaceSettings()

    @Test fun unchangedSettingsRemainInherited() {
        assertNull(defaults.overridesComparedWith(defaults))
    }

    @Test fun everyInterfaceSettingRoundTripsAsAnIndependentOverride() {
        val changes: Map<String, PerGameInterfaceSettings> = linkedMapOf(
            "overlayShow" to defaults.copy(overlayShow = false),
            "overlayScale" to defaults.copy(overlayScale = 125),
            "overlayOpacity" to defaults.copy(overlayOpacity = 25),
            "hideOverlayOnGamepad" to defaults.copy(hideOverlayOnGamepad = false),
            "fastControlResponse" to defaults.copy(fastControlResponse = true),
            "compactControls" to defaults.copy(compactControls = false),
            "keepScreenOn" to defaults.copy(keepScreenOn = false),
            "leftStickSensitivity" to defaults.copy(leftStickSensitivity = 150),
            "rightStickSensitivity" to defaults.copy(rightStickSensitivity = 125),
            "invertLeftStick" to defaults.copy(invertLeftStick = true),
            "invertRightStick" to defaults.copy(invertRightStick = true),
            "invertLeftStickHorizontal" to defaults.copy(invertLeftStickHorizontal = true),
            "invertRightStickHorizontal" to defaults.copy(invertRightStickHorizontal = true),
            "fpsOverlayCorner" to defaults.copy(fpsOverlayCorner = 2),
            "fpsOverlayScale" to defaults.copy(fpsOverlayScale = 175),
            "fpsOverlayMetrics" to defaults.copy(fpsOverlayMetrics = 0),
            "autoSaveEnabled" to defaults.copy(autoSaveEnabled = true),
            "autoSaveIntervalMinutes" to defaults.copy(autoSaveIntervalMinutes = 5)
        )
        for ((key, changed) in changes) {
            val override = requireNotNull(changed.overridesComparedWith(defaults))
            assertEquals(key, setOf(key), override.providedKeys)
            val reloaded = Json.decodeFromString<PerGameInterfaceSettings>(Json.encodeToString(override))
            assertEquals(key, changed, reloaded.resolveAgainst(defaults).copy(providedKeys = emptySet()))
            assertNull(key, reloaded.resolveAgainst(changed).overridesComparedWith(changed))
        }
    }

    @Test fun fastControlResponseIsOffByDefaultAndAPerGameValueOverridesTheGlobalOne() {
        assertFalse(defaults.fastControlResponse)
        assertFalse(SettingsSnapshot().fastControlResponse)
        assertFalse(OverlayLayoutSnapshot().fastControlResponse)
        val global = defaults.copy(fastControlResponse = true)
        val own = requireNotNull(defaults.copy(fastControlResponse = true).overridesComparedWith(defaults))
        assertEquals(setOf("fastControlResponse"), own.providedKeys)
        // The game turned it on over a global "off", and a game without an override follows the global value.
        assertTrue(own.resolveAgainst(defaults).fastControlResponse)
        assertTrue(PerGameInterfaceSettings().resolveAgainst(global).fastControlResponse)
        assertFalse(PerGameInterfaceSettings().resolveAgainst(defaults).fastControlResponse)
        // The game turned it off over a global "on".
        val off = requireNotNull(defaults.copy(fastControlResponse = false).overridesComparedWith(global))
        assertFalse(off.resolveAgainst(global).fastControlResponse)
        // The value survives the stored (JSON) form of the override.
        assertTrue(PerGameInterfaceSettings.decode(own.encode()).resolveAgainst(defaults).fastControlResponse)
        assertFalse(PerGameInterfaceSettings.decode(off.encode()).resolveAgainst(global).fastControlResponse)
        // And the game screen state mapping carries it both ways.
        val state = EmulationUiState().withInterfaceSettings(own)
        assertTrue(state.fastControlResponse)
        assertTrue(state.toInterfaceSettings().fastControlResponse)
    }

    @Test fun unownedSettingsTrackNewDefaultsWithoutAffectingAnotherGame() {
        val gameA = requireNotNull(defaults.copy(overlayScale = 125).overridesComparedWith(defaults))
        val newDefaults = defaults.copy(overlayOpacity = 30, keepScreenOn = false)
        val expectedA = newDefaults.copy(overlayScale = 125, providedKeys = setOf("overlayScale"))
        assertEquals(expectedA, gameA.resolveAgainst(newDefaults))
        assertEquals(newDefaults, PerGameInterfaceSettings().resolveAgainst(newDefaults))
        assertEquals(100, defaults.overlayScale)
    }

    @Test fun encodedOverridesRoundTripIncludingOwnership() {
        val override = requireNotNull(
            defaults.copy(overlayScale = 125, autoSaveEnabled = true, autoSaveIntervalMinutes = 5)
                .overridesComparedWith(defaults)
        )
        assertEquals(override, PerGameInterfaceSettings.decode(override.encode()))
        assertEquals(
            setOf("overlayScale", "autoSaveEnabled", "autoSaveIntervalMinutes"),
            PerGameInterfaceSettings.decode(override.encode()).providedKeys
        )
    }

    @Test fun importedValuesAreClampedBeforeUse() {
        val invalid = defaults.copy(overlayScale = -1, overlayOpacity = 999,
            leftStickSensitivity = 0, fpsOverlayCorner = 99, fpsOverlayScale = 999,
            autoSaveIntervalMinutes = -10).sanitized()
        assertEquals(50, invalid.overlayScale)
        assertEquals(AppPreferences.OVERLAY_OPACITY_MAX, invalid.overlayOpacity)
        assertEquals(50, invalid.leftStickSensitivity)
        assertEquals(AppPreferences.FPS_OVERLAY_CORNER_TOP_RIGHT, invalid.fpsOverlayCorner)
        assertEquals(AppPreferences.MAX_FPS_OVERLAY_SCALE, invalid.fpsOverlayScale)
        assertEquals(1, invalid.autoSaveIntervalMinutes)
    }

    @Test fun iopOverlayMetricSurvivesPreferenceSanitizingAndImport() {
        val imported = defaults.copy(fpsOverlayMetrics = PerformanceOverlayMetrics.IOP or Int.MIN_VALUE).sanitized()
        assertEquals(PerformanceOverlayMetrics.IOP, imported.fpsOverlayMetrics)
        assertEquals(PerformanceOverlayMetrics.IOP, PerGameInterfaceSettings.decode(imported.encode()).fpsOverlayMetrics)
    }
}
