package com.sbro.emucorex.data

import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.longPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PlayTimeSessionMergeTest {
    private fun session(id: String, startedAt: Long, duration: Long = 60_000L) = PlayTimeSession(
        id = id,
        gameKey = "SLUS-1",
        title = "Game",
        startedAt = startedAt,
        endedAt = startedAt + duration,
        durationMs = duration
    )

    @Test
    fun profileSessionsJoinTheDeviceLogNewestFirstWithoutDuplicates() {
        val device = listOf(session("a", 100L), session("b", 300L))
        val profile = listOf(session("b", 300L), session("c", 200L), session("d", 400L))

        val merged = mergeSessionLogs(device, profile)

        assertEquals(listOf("d", "b", "c", "a"), merged.map { it.id })
    }

    @Test
    fun settingsResetKeepsSetupAndNoticesButNotSettings() {
        assertTrue(AppPreferences.survivesSettingsReset(booleanPreferencesKey("onboarding_completed")))
        assertTrue(AppPreferences.survivesSettingsReset(stringPreferencesKey("bios_path")))
        assertTrue(AppPreferences.survivesSettingsReset(stringPreferencesKey("game_paths")))
        assertTrue(AppPreferences.survivesSettingsReset(booleanPreferencesKey("mediatek_settings_notice_shown")))
        assertTrue(AppPreferences.survivesSettingsReset(longPreferencesKey("pro_promo_hidden_until_store")))
        assertFalse(AppPreferences.survivesSettingsReset(intPreferencesKey("theme_mode")))
        assertFalse(AppPreferences.survivesSettingsReset(stringPreferencesKey("theme_package_id")))
    }
}
