package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.core.GsHackDefaults
import org.junit.Assert.assertEquals
import org.junit.Test

/**
 * The per-game screen once kept its own copy of the readback modes and missed the asynchronous
 * one when it was added. Both screens share one list now; it must offer every accepted mode.
 */
class HwDownloadModeLabelsTest {
    @Test
    fun everyAcceptedModeIsOffered() {
        assertEquals(
            (GsHackDefaults.HW_DOWNLOAD_MODE_MIN..GsHackDefaults.HW_DOWNLOAD_MODE_MAX).toList(),
            HW_DOWNLOAD_MODE_LABELS.map { it.first }
        )
        assertEquals("each mode has its own name", HW_DOWNLOAD_MODE_LABELS.size, HW_DOWNLOAD_MODE_LABELS.map { it.second }.toSet().size)
    }
}
