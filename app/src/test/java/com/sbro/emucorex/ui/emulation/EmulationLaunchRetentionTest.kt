package com.sbro.emucorex.ui.emulation

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EmulationLaunchRetentionTest {
    @Test
    fun routeDisposalPreservesEmulationAcrossConfigurationChanges() {
        assertFalse(EmulationRouteExitPolicy.shouldStopEmulation(isChangingConfigurations = true))
        assertTrue(EmulationRouteExitPolicy.shouldStopEmulation(isChangingConfigurations = false))
    }

    @Test
    fun recreatedSameLaunchIsIgnoredWhileStartingOrRunning() {
        val current = launchRequest("/games/current.iso")
        assertTrue(EmulationLaunchRetention.shouldIgnoreRecreatedLaunch(
            current, current, isStarting = true, isRunning = false
        ))
        assertTrue(EmulationLaunchRetention.shouldIgnoreRecreatedLaunch(
            current, current, isStarting = false, isRunning = true
        ))
    }

    @Test
    fun launchRetentionDoesNotBlockDifferentIntentOrAnInactiveSameIntent() {
        val current = launchRequest("/games/current.iso")
        assertFalse(EmulationLaunchRetention.shouldIgnoreRecreatedLaunch(
            current,
            launchRequest("/games/next.iso"),
            isStarting = false,
            isRunning = true
        ))
        assertFalse(EmulationLaunchRetention.shouldIgnoreRecreatedLaunch(
            current,
            current,
            isStarting = false,
            isRunning = false
        ))
    }

    private fun launchRequest(path: String) = EmulationLaunchRequest(
        path = path,
        slotToLoad = null,
        bootToBios = false,
        bootSmokeProbe = false,
        autotestMode = false,
        enableEeRecompilerOverride = null,
        enableIopRecompilerOverride = null,
        enableVu0RecompilerOverride = null,
        enableVu1RecompilerOverride = null,
        enableFastmemOverride = null,
        enableMtvuOverride = null,
        rendererOverride = null,
        gsDumpFrames = null,
        gsDumpDelayMs = null,
        vu0FamilyMaskOverride = null,
        vu1FamilyMaskOverride = null,
        restoredAfterProcessDeath = false
    )
}
