package com.sbro.emucorex.ui.emulation

import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.async
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Collections
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class EmulationExitTest {
    @Test
    fun hostUiIsRestoredBeforeNavigationReturnsToHome() {
        val events = mutableListOf<String>()

        completeEmulationExit(
            activePlayTimeMs = 42L,
            restoreHostUi = { events += "restore" },
            navigateFromEmulation = { events += "navigate:$it" }
        )

        assertEquals(listOf("restore", "navigate:42"), events)
    }

    @Test
    fun launchTrackedSerializesOverlappingExitJobsAndPreservesInFlightUntilLastCompletes() = runBlocking {
        val events = Collections.synchronizedList(mutableListOf<String>())
        val firstStarted = CountDownLatch(1)
        val allowFirstFinish = CountDownLatch(1)

        val first = EmulationExitCoordinator.launchTracked {
            events += "first-start"
            firstStarted.countDown()
            assertTrue(allowFirstFinish.await(5, TimeUnit.SECONDS))
            events += "first-end"
        }

        assertTrue(firstStarted.await(5, TimeUnit.SECONDS))

        val second = EmulationExitCoordinator.launchTracked {
            events += "second-start"
            events += "second-end"
        }

        // First job is still blocked; second must wait for it and inFlight must stay tracked.
        assertNotNull(EmulationExitCoordinator.inFlight)
        assertEquals(listOf("first-start"), events)

        val launchReady = async(start = CoroutineStart.UNDISPATCHED) { EmulationExitCoordinator.awaitIdle() }
        assertTrue(launchReady.isActive)
        allowFirstFinish.countDown()
        launchReady.await()
        first.join()
        second.join()

        assertEquals(
            listOf("first-start", "first-end", "second-start", "second-end"),
            events
        )
        assertNull(EmulationExitCoordinator.inFlight)
    }
}
