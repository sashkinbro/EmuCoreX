package com.sbro.emucorex.ui.emulation

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class EmulationLaunchPlayTimeTest {
    @Test
    fun returnsNullWhenTrackingDisabledOrDurationNonPositive() {
        assertNull(
            buildPendingPlayTimeDelta(
                shouldTrack = false,
                durationMs = 5_000L,
                gamePath = "/games/demo.iso",
                title = "Demo",
                serial = "SLUS-00001",
                coverArtPath = null,
                countSession = true
            )
        )
        assertNull(
            buildPendingPlayTimeDelta(
                shouldTrack = true,
                durationMs = 0L,
                gamePath = "/games/demo.iso",
                title = "Demo",
                serial = "SLUS-00001",
                coverArtPath = null,
                countSession = true
            )
        )
    }

    @Test
    fun capturesPreviousSessionFieldsAndNormalizesBlankSerial() {
        val delta = buildPendingPlayTimeDelta(
            shouldTrack = true,
            durationMs = 12_345L,
            gamePath = "/games/hitman.iso",
            title = "Hitman",
            serial = "   ",
            coverArtPath = "/covers/hitman.png",
            countSession = true
        )

        assertEquals("/games/hitman.iso", delta?.gamePath)
        assertEquals("Hitman", delta?.title)
        assertNull(delta?.serial)
        assertEquals("/covers/hitman.png", delta?.coverArtPath)
        assertEquals(12_345L, delta?.durationMs)
        assertEquals(1L, delta?.sessionCount)
    }
}
