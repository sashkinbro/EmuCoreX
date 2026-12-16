package com.sbro.emucorex.ui.emulation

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
}
