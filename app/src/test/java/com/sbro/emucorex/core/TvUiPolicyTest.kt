package com.sbro.emucorex.core

import org.junit.Assert.assertFalse
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class TvUiPolicyTest {
    @Test
    fun autoUsesTvInterfaceOnlyForTvSignals() {
        assertTrue(TvUiPolicy.shouldUseTvInterface(TvInterfaceMode.AUTO, true, false))
        assertTrue(TvUiPolicy.shouldUseTvInterface(TvInterfaceMode.AUTO, false, true))
        assertFalse(TvUiPolicy.shouldUseTvInterface(TvInterfaceMode.AUTO, false, false))
    }

    @Test
    fun manualStandardOverridesTvDetection() {
        assertFalse(TvUiPolicy.shouldUseTvInterface(TvInterfaceMode.STANDARD, true, true))
    }

    @Test
    fun manualTvWorksOnRegularAndroidDevices() {
        assertTrue(TvUiPolicy.shouldUseTvInterface(TvInterfaceMode.TV, false, false))
    }

    @Test
    fun tvPagesStayClearOfTheEdgesSomeTvsCut() {
        assertEquals(29, TvUiMetrics.safeHorizontalDp(960))
        assertEquals(16, TvUiMetrics.safeVerticalDp(540))
        for (width in listOf(1, 640, 960, 1280, 1920, 3840)) assertTrue(TvUiMetrics.safeHorizontalDp(width) in 16..48)
        for (height in listOf(1, 360, 540, 720, 1080, 2160)) assertTrue(TvUiMetrics.safeVerticalDp(height) in 10..27)
    }

    @Test
    fun tvMenuIsAStripThatOpensOverThePage() {
        for (width in listOf(640, 960, 1280, 1920)) {
            val strip = TvUiMetrics.navigationWidthDp(width)
            assertEquals(76, strip)
            assertTrue(TvUiMetrics.navigationExpandedWidthDp(width) in 260..380)
            assertEquals(TvUiMetrics.safeHorizontalDp(width) + strip, TvUiMetrics.contentReservedWidthDp(width))
        }
    }
}
