package com.sbro.emucorex.ui.emulation

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.UnconfinedTestDispatcher
import kotlinx.coroutines.test.runCurrent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.coroutines.CoroutineContext

/**
 * Plan B5: the upscale ceiling is asked off the main thread, once per renderer, again when the game
 * starts running and after a driver reload, and never because something else in the state changed.
 */
@OptIn(ExperimentalCoroutinesApi::class)
class MaxUpscaleCapabilityTest {
    /** Runs work at once but remembers it went through it, standing in for Dispatchers.Default. */
    private class Worker : CoroutineDispatcher() {
        var inside = false
        override fun dispatch(context: CoroutineContext, block: Runnable) {
            inside = true
            try { block.run() } finally { inside = false }
        }
    }

    private val worker = Worker()
    private val asked = mutableListOf<Int>()
    private val askedOnWorker = mutableListOf<Boolean>()
    private val scope = TestScope(UnconfinedTestDispatcher())
    /** Like the view model's state: every change of anything emits, the renderer included or not. */
    private data class State(val renderer: Int = 12, val running: Boolean = false, val other: Int = 0)
    private val state = MutableStateFlow(State())
    private val capability = MaxUpscaleCapability(
        scope.backgroundScope,
        state.map { it.renderer },
        state.map { it.running },
        worker
    ) { r ->
        asked += r
        askedOnWorker += worker.inside
        if (r == 14) 6 else 8
    }

    @Test
    fun asksOnceAtStartOnTheWorker() {
        scope.runCurrent()
        assertEquals(listOf(12), asked)
        assertEquals(8, capability.value.value)
        assertTrue("the driver query must not run on the caller's thread", askedOnWorker.all { it })
    }

    @Test
    fun otherStateChangesDoNotAskAgain() {
        scope.runCurrent()
        repeat(5) { state.value = state.value.copy(other = it + 1) }
        scope.runCurrent()
        assertEquals(listOf(12), asked)
    }

    @Test
    fun aRendererChangeAsksForThatRenderer() {
        scope.runCurrent()
        state.value = state.value.copy(renderer = 14)
        scope.runCurrent()
        assertEquals(listOf(12, 14), asked)
        assertEquals(6, capability.value.value)
    }

    @Test
    fun theGameStartingAsksAgainForTheCachedDeviceValue() {
        scope.runCurrent()
        state.value = state.value.copy(running = true)
        scope.runCurrent()
        assertEquals(listOf(12, 12), asked)
    }

    @Test
    fun aDriverReloadAsksAgain() {
        scope.runCurrent()
        capability.driverReloaded()
        scope.runCurrent()
        assertEquals(listOf(12, 12), asked)
    }
}
