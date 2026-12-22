package com.sbro.emucorex.data

import com.sbro.emucorex.ui.settings.resolveAgainst
import org.junit.Assert.*
import org.junit.Test

class PerGameSettingsOverridesTest {
    private val defaults = PerGameSettings(gameKey = "A.iso", gameTitle = "A")

    @Test fun savingUnchangedManagerDraftDoesNotFreezeDefaults() {
        assertEquals(emptySet<String>(), defaults.withOnlyOverridesComparedWith(defaults).providedKeys)
    }

    @Test fun managerKeepsOnlyChangedRuntimeAndInterfaceSettings() {
        val draft = defaults.copy(renderer = 2,
            interfaceSettings = PerGameInterfaceSettings(overlayScale = 125))
        val saved = draft.withOnlyOverridesComparedWith(defaults)
        assertEquals(setOf("renderer", "interfaceSettings"), saved.providedKeys)
        assertEquals(setOf("overlayScale"), saved.interfaceSettings?.providedKeys)
        val reverted = draft.copy(renderer = defaults.renderer,
            interfaceSettings = PerGameInterfaceSettings()).withOnlyOverridesComparedWith(defaults)
        assertEquals(emptySet<String>(), reverted.providedKeys)
        assertNull(reverted.interfaceSettings)
    }

    @Test fun existingExplicitGsChoicesCanBeRetainedWithoutPinningOtherDefaults() {
        val saved = defaults.withOnlyOverridesComparedWith(defaults, retainedKeys = setOf("hwDownloadMode"))
        assertEquals(setOf("hwDownloadMode"), saved.providedKeys)
    }

    @Test fun touchControlsLayoutAndCustomLibrarySurviveSparseSaving() {
        val saved = defaults.copy(
            touchControlsLayout = TouchControlsLayoutProfile(stickScale = 130),
            customTouchControls = CustomTouchControlLibrary.Empty
        ).withOnlyOverridesComparedWith(defaults)
        assertEquals(
            setOf("touchControlsLayout", "customTouchControls"),
            saved.providedKeys
        )
        assertEquals(130, saved.touchControlsLayout?.stickScale)
        assertEquals(CustomTouchControlLibrary.Empty, saved.customTouchControls)
    }

    @Test fun gamepadButtonsAndThreadPinningSurviveReopeningTheManager() {
        val bindings = mapOf(0 to mapOf("r2" to 105))
        val pinning = !defaults.enableThreadPinning
        val stored = defaults.copy(gamepadBindingsByPad = bindings, enableThreadPinning = pinning)
            .withOnlyOverridesComparedWith(defaults)
        val reopened = stored.resolveAgainst(defaults)
        assertEquals(bindings, reopened.gamepadBindingsByPad)
        assertEquals(pinning, reopened.enableThreadPinning)
        val savedAgain = reopened.copy(renderer = defaults.renderer + 1).withOnlyOverridesComparedWith(defaults)
        assertEquals(setOf("gamepadBindingsByPad", "enableThreadPinning", "renderer"), savedAgain.providedKeys)
    }

    @Test fun metadataDoesNotCreateOverridesOrChangeAnotherGame() {
        val other = defaults.copy(gameKey = "B.iso", gameTitle = "B", updatedAt = 42)
        assertEquals(emptySet<String>(), other.withOnlyOverridesComparedWith(defaults).providedKeys)
        assertEquals("A.iso", defaults.gameKey)
    }
}
