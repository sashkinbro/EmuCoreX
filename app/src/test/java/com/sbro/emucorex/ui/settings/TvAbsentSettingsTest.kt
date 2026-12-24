package com.sbro.emucorex.ui.settings

import android.app.Application
import androidx.test.core.app.ApplicationProvider
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The TV interface leaves out only what a TV cannot do, and a phone with it turned on keeps everything. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class TvAbsentSettingsTest {
    private val app: Application = ApplicationProvider.getApplicationContext()
    private val everythingAbsent = tvAbsentRows(television = true, touchscreen = false, gyroscope = false)

    @Test
    fun aPhoneWithTheTvInterfaceKeepsAllSettings() {
        assertEquals(emptySet<String>(), tvAbsentRows(television = false, touchscreen = true, gyroscope = true))
    }

    /** A renamed row would silently come back on TVs. */
    @Test
    fun everyAbsentRowIsARowOfTheSettings() {
        val folder = "src/main/java/com/sbro/emucorex/ui"
        val settings = File("$folder/settings").listFiles().orEmpty().filter { it.name != "TvAbsentSettings.kt" }.joinToString("") { it.readText() }
        assertEquals(emptyList<String>(), everythingAbsent.filter { "row(\"$it\"" !in settings.replace(Regex("""row\(\s+"""), "row(") })
        val menu = File("$folder/emulation/EmulationScreen.kt").readText()
        assertEquals(emptyList<String>(), TOUCH_MENU_ROWS.filter { "row(\"$it\"" !in menu })
    }

    @Test
    fun absentRowsAreNeitherShownNorFound() {
        val viewModel = SettingsViewModel(app)
        val ui = SettingsUiState(isLoaded = true)
        fun found(absent: Set<String>) = SettingsSearchIndex.build(app, settingsTestEnv(app, viewModel, ui, absentRows = absent), SettingsTab.entries).entries
        val all = found(emptySet())
        val tv = found(everythingAbsent)
        assertTrue("${all.size} -> ${tv.size}", tv.size < all.size && tv.size > all.size / 2)
    }
}
