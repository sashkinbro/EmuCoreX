package com.sbro.emucorex.ui.emulation

import com.sbro.emucorex.data.AppPreferences
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GameMenuEdgeHandleTest {
    @Test
    fun opensOnlyPastTheThreshold() {
        assertFalse(gameMenuHandleShouldOpen(pulledPx = 99f, openDistancePx = 100f))
        assertTrue(gameMenuHandleShouldOpen(pulledPx = 100f, openDistancePx = 100f))
        assertFalse(gameMenuHandleShouldOpen(pulledPx = 500f, openDistancePx = 0f))
    }

    @Test
    fun dragMovesTheCentreByTheDragDistance() {
        assertEquals(0.6f, gameMenuHandlePositionAfterDrag(0.5f, 100f, 1000f, 200f), 1e-4f)
        assertEquals(0.4f, gameMenuHandlePositionAfterDrag(0.5f, -100f, 1000f, 200f), 1e-4f)
    }

    @Test
    fun dragKeepsTheWholeHandleOnScreen() {
        assertEquals(0.1f, gameMenuHandlePositionAfterDrag(0.2f, -5000f, 1000f, 200f), 1e-4f)
        assertEquals(0.9f, gameMenuHandlePositionAfterDrag(0.8f, 5000f, 1000f, 200f), 1e-4f)
    }

    @Test
    fun tinyContainerCentresTheHandle() {
        assertEquals(0.5f, gameMenuHandlePositionAfterDrag(0.1f, 30f, 100f, 200f), 1e-4f)
    }

    @Test
    fun everyGestureModeMapsTapAndPull() {
        fun targets(mode: Int) = gameMenuHandleTapTarget(mode) to gameMenuHandlePullTarget(mode)
        assertEquals(HandleTarget.DOCK to HandleTarget.MENU, targets(AppPreferences.GAME_MENU_HANDLE_GESTURES_TAP_DOCK))
        assertEquals(HandleTarget.MENU to HandleTarget.DOCK, targets(AppPreferences.GAME_MENU_HANDLE_GESTURES_PULL_DOCK))
        assertEquals(HandleTarget.MENU to HandleTarget.MENU, targets(AppPreferences.GAME_MENU_HANDLE_GESTURES_MENU_ONLY))
        assertEquals(HandleTarget.DOCK to HandleTarget.DOCK, targets(AppPreferences.GAME_MENU_HANDLE_GESTURES_DOCK_ONLY))
    }

    @Test
    fun screenshotNamesAreSafeAndDescriptive() {
        assertEquals("emucorex_shadow_of_the_colossus_42.png", gameScreenshotFileName("Shadow of the Colossus", 42L))
        assertEquals("emucorex_screenshot_7.png", gameScreenshotFileName("ゲーム", 7L))
        assertTrue(gameScreenshotFileName("x".repeat(200), 1L).length < 90)
    }

    @Test
    fun onlyAPlainPictureThatIsNotBlackIsSkippedAfterALoad() {
        val green = 0x80007F00.toInt()
        val black = 0xFF000000.toInt()
        // 48 x 27 like the real copy, the 4:3 picture between black bars with a mixed column on each side.
        val barred = IntArray(48 * 27) { when (it % 48) { in 0..5, in 42..47 -> black; 6, 41 -> 0xFF004000.toInt(); else -> green } }
        assertTrue(isPlainColour(IntArray(48 * 27) { green }))
        assertTrue(isPlainColour(barred))
        assertFalse(isPlainColour(IntArray(48 * 27) { black }))
        assertFalse(isPlainColour(IntArray(48 * 27) { if (it % 48 == 20) green else black }))
        assertFalse(isPlainColour(IntArray(48 * 27) { if (it % 2 == 0) green else 0xFF406080.toInt() }))
        assertFalse(isPlainColour(IntArray(0)))
    }
}
