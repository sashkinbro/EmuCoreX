package com.sbro.emucorex.core

import org.junit.After
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class DisplayResolutionTest {
    @After fun resetScale() = GameSurfaceScale.update(0, 0, 0, 0)

    @Test
    fun screenFollowsTheView() {
        assertNull(DisplayResolution.surfaceSize(DisplayResolution.SCREEN, 2400, 1080))
    }

    @Test
    fun landscapeGetsTheChosenNumberOfLines() {
        assertEquals(996 to 448, DisplayResolution.surfaceSize(1, 2400, 1080))
        assertEquals(1992 to 896, DisplayResolution.surfaceSize(2, 2400, 1080))
    }

    @Test
    fun aScreenThatIsAlreadySmallerIsNeverEnlarged() {
        assertNull(DisplayResolution.surfaceSize(3, 2400, 1080))
        assertNull(DisplayResolution.surfaceSize(1, 640, 448))
    }

    @Test
    fun uprightThePictureStillHasItsLines() {
        val (width, height) = DisplayResolution.surfaceSize(1, 1080, 2400)!!
        assertTrue("$width", width * 3 / 4 >= 446)
        assertEquals(1080f / 2400f, width.toFloat() / height, 0.005f)
    }

    @Test
    fun damagedValuesFallBackIntoRange() {
        assertEquals(DisplayResolution.SCREEN, DisplayResolution.coerce(-5))
        assertEquals(3, DisplayResolution.coerce(99))
        assertNull(DisplayResolution.surfaceSize(1, 0, 1080))
    }

    @Test
    fun everyOptionIsAStoredValue() {
        assertEquals(listOf(0 to "Screen", 1 to "1x PS2", 2 to "2x PS2", 3 to "3x PS2"), DisplayResolution.options("Screen"))
    }

    @Test
    fun coordinatesConvertBetweenTheViewAndASmallerSurface() {
        GameSurfaceScale.update(1200, 540, 2400, 1080)
        assertArrayEquals(floatArrayOf(480f, 0f, 1920f, 1080f), GameSurfaceScale.rectToView(floatArrayOf(240f, 0f, 960f, 540f)), 0.01f)
        assertEquals(600f, GameSurfaceScale.toSurfaceX(1200f), 0.01f)
        assertEquals(270f, GameSurfaceScale.toSurfaceY(540f), 0.01f)
    }

    @Test
    fun aFullSizeSurfaceLeavesCoordinatesAlone() {
        GameSurfaceScale.update(2400, 1080, 2400, 1080)
        val rect = floatArrayOf(480f, 0f, 1920f, 1080f)
        assertArrayEquals(rect, GameSurfaceScale.rectToView(rect), 0f)
        assertEquals(33f, GameSurfaceScale.toSurfaceX(33f), 0f)
    }
}
