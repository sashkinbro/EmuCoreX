package com.sbro.emucorex.data

import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.preferencesOf
import com.sbro.emucorex.data.AppPreferences.Companion.pictureColors
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ColorPresetTest {
    private val brightness = intPreferencesKey("shadeboost_brightness")
    private val saturation = intPreferencesKey("shadeboost_saturation")
    private val enabled = booleanPreferencesKey("shadeboost_enabled")

    @Test fun whoNeverTouchedTheColorsGetsThePs2Look() {
        assertEquals(ColorPreset.PS2, ColorPreset.DEFAULT)
        assertEquals(ColorPreset.PS2.colors, preferencesOf().pictureColors())
        val defaults = SettingsSnapshot()
        assertEquals(
            ColorPreset.PS2.id,
            ColorPreset.idOf(defaults.shadeBoostBrightness, defaults.shadeBoostContrast, defaults.shadeBoostSaturation, defaults.shadeBoostGamma)
        )
        assertTrue(defaults.shadeBoostEnabled)
    }

    @Test fun ownColorsFromEarlierVersionsStay() {
        assertEquals(PictureColors(brightness = 60), preferencesOf(brightness to 60, enabled to true).pictureColors())
        assertEquals(PictureColors(saturation = 70), preferencesOf(saturation to 70).pictureColors())
        // put back to the middle by hand: the picture was wanted as the game makes it
        assertEquals(PictureColors(), preferencesOf(brightness to 50, enabled to false).pictureColors())
    }

    @Test fun originalDoesNothingAndEveryOtherLookDoes() {
        assertFalse(ColorPreset.ORIGINAL.colors.isActive)
        ColorPreset.entries.filter { it != ColorPreset.ORIGINAL }.forEach { assertTrue(it.name, it.colors.isActive) }
    }

    @Test fun everyPresetIsRecognisedByItsSliders() {
        assertEquals(ColorPreset.entries.size, ColorPreset.entries.map { it.id }.toSet().size)
        ColorPreset.entries.forEach {
            val c = it.colors
            assertEquals(c, c.coerced())
            assertEquals(it.id, ColorPreset.idOf(c.brightness, c.contrast, c.saturation, c.gamma))
            assertEquals(it, ColorPreset.byId(it.id))
        }
        assertEquals(ColorPreset.CUSTOM_ID, ColorPreset.idOf(50, 50, 50, 51))
    }
}
