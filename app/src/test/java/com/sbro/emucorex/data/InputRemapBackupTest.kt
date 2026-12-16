package com.sbro.emucorex.data

import android.content.Context
import kotlinx.coroutines.runBlocking
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream

@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class InputRemapBackupTest {
    private val context: Context = RuntimeEnvironment.getApplication()
    private val feel = ControlFeelOverride(floatingLeft = true, deadzonePercent = 12, autoDimSeconds = 3)

    @Test fun exportImportRoundTripsAndSanitizes() = runBlocking {
        val repository = InputRemapRepository(context)
        repository.setGameFeel("SLUS-20946", feel)
        val exported = repository.exportJson()
        repository.setGameFeel("SLUS-20946", null)
        assertNull(repository.read().feel["SLUS-20946"])

        repository.importJson(exported)
        assertEquals(feel, repository.read().feel["SLUS-20946"])

        // Out-of-range values from a hand-edited or foreign backup are clamped, never trusted.
        val hostile = JSONObject(exported.toString())
        hostile.getJSONObject("feel").getJSONObject("SLUS-20946").put("deadzonePercent", 9999)
        repository.importJson(hostile)
        assertTrue(repository.read().feel.getValue("SLUS-20946").deadzonePercent <= AppPreferences.MAX_TOUCH_STICK_DEADZONE)
    }

    @Test fun localBackupCarriesRemapAndOldBackupsKeepIt() = runBlocking {
        val preferences = AppPreferences(context)
        val backup = SettingsBackupRepository(
            context, preferences, PerGameSettingsRepository(context), CheatRepository(context)
        )
        val repository = InputRemapRepository(context)
        repository.setGameFeel("SLES-53326", feel)
        val bytes = ByteArrayOutputStream().also { backup.writeBackup(it) }.toByteArray()

        repository.setGameFeel("SLES-53326", null)
        backup.restoreBackup(ByteArrayInputStream(bytes))
        assertEquals(feel, repository.read().feel["SLES-53326"])
    }

    @Test fun newControlOptionsTravelWithCloudProfiles() {
        listOf(
            "touchStickDeadzone", "overlayAutoDimSeconds", "gamepadHotkeys", "gameMenuEdgeHandle",
            "gameMenuHandleStyle", "gameMenuHandleGestures", "quickDockActions"
        ).forEach { assertTrue(it, it in AppPreferences.EMULATOR_CLOUD_KEYS) }
    }
}
