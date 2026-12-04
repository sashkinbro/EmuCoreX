package com.sbro.emucorex.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Collections
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread

class SurfaceLifecycleCoordinatorTest {

    @Test
    fun destroyWaitsForInFlightApplyAndDoesNotOvertakeNativeChanged() {
        val coordinator = SurfaceLifecycleCoordinator<String>()
        val version = coordinator.recordSurfaceChanged("surface-1", 1280, 720, 60f)

        val insideApply = CountDownLatch(1)
        val allowApplyFinish = CountDownLatch(1)
        val events = Collections.synchronizedList(mutableListOf<String>())
        val concurrentOverlap = AtomicBoolean(false)
        val inApply = AtomicBoolean(false)

        val serialThread = thread(name = "test-serial") {
            val result = coordinator.applySurfaceChanged(
                eventVersion = version,
                surface = "surface-1",
                width = 1280,
                height = 720,
                refreshRate = 60f,
                isValid = { true },
                onNativeChanged = { surface, _, _, _, gen ->
                    inApply.set(true)
                    events.add("changed-start:$surface:$gen")
                    insideApply.countDown()
                    assertTrue(allowApplyFinish.await(5, TimeUnit.SECONDS))
                    events.add("changed-end:$surface:$gen")
                    inApply.set(false)
                }
            )
            assertEquals(SurfaceLifecycleCoordinator.ApplyResult.Applied, result)
        }

        assertTrue(insideApply.await(5, TimeUnit.SECONDS))

        val destroyDone = CountDownLatch(1)
        val mainThread = thread(name = "test-main") {
            coordinator.onSurfaceDestroyed("surface-1") { destroyVersion ->
                if (inApply.get()) {
                    concurrentOverlap.set(true)
                }
                events.add("destroyed:$destroyVersion")
            }
            destroyDone.countDown()
        }

        // Destroy must block while native changed is still in flight.
        assertFalse(destroyDone.await(100, TimeUnit.MILLISECONDS))

        allowApplyFinish.countDown()
        serialThread.join(5_000)
        mainThread.join(5_000)

        assertFalse(concurrentOverlap.get())
        assertEquals(
            listOf(
                "changed-start:surface-1:1",
                "changed-end:surface-1:1",
                "destroyed:2"
            ),
            events
        )
    }

    @Test
    fun queuedSurfaceChangedIsSkippedAfterDestroy() {
        val coordinator = SurfaceLifecycleCoordinator<String>()
        val version = coordinator.recordSurfaceChanged("surface-1", 1280, 720, 60f)

        assertEquals(2L, coordinator.onSurfaceDestroyed("surface-1") {})

        var nativeCalled = false
        val result = coordinator.applySurfaceChanged(
            eventVersion = version,
            surface = "surface-1",
            width = 1280,
            height = 720,
            refreshRate = 60f,
            isValid = { true },
            onNativeChanged = { _, _, _, _, _ -> nativeCalled = true }
        )

        assertFalse(nativeCalled)
        assertEquals(SurfaceLifecycleCoordinator.ApplyResult.StaleVersion(2L), result)
    }

    @Test
    fun destroyingOldViewDoesNotInvalidateReplacementSurface() {
        val coordinator = SurfaceLifecycleCoordinator<Any>()
        val first = Any()
        val next = Any()
        val firstVersion = coordinator.recordSurfaceChanged(first, 1280, 720, 60f)
        coordinator.applySurfaceChanged(firstVersion, first, 1280, 720, 60f, { true }) { _, _, _, _, _ -> }
        val nextVersion = coordinator.recordSurfaceChanged(next, 1920, 1080, 60f)

        val destroyed = mutableListOf<Long>()
        coordinator.onSurfaceDestroyed(first, destroyed::add)
        assertEquals(listOf(firstVersion), destroyed)

        val result = coordinator.applySurfaceChanged(nextVersion, next, 1920, 1080, 60f, { true }) { _, _, _, _, _ -> }
        assertEquals(SurfaceLifecycleCoordinator.ApplyResult.Applied, result)
        coordinator.onSurfaceDestroyed(first, destroyed::add)
        assertEquals(listOf(firstVersion), destroyed)
    }

    @Test
    fun applySkipsInvalidSurface() {
        val coordinator = SurfaceLifecycleCoordinator<String>()
        val version = coordinator.recordSurfaceChanged("surface-1", 1280, 720, 60f)

        var nativeCalled = false
        val result = coordinator.applySurfaceChanged(
            eventVersion = version,
            surface = "surface-1",
            width = 1280,
            height = 720,
            refreshRate = 60f,
            isValid = { false },
            onNativeChanged = { _, _, _, _, _ -> nativeCalled = true }
        )

        assertFalse(nativeCalled)
        assertEquals(SurfaceLifecycleCoordinator.ApplyResult.InvalidSurface, result)
    }

    @Test
    fun rebindRunsForValidLastSurfaceAndSkipsAfterDestroyOrInvalid() {
        val coordinator = SurfaceLifecycleCoordinator<String>()
        val version = coordinator.recordSurfaceChanged("surface-1", 1920, 1080, 120f)
        assertEquals(1L, version)

        var reboundArgs: String? = null
        coordinator.rebindSurface(
            isValid = { true },
            onNativeChanged = { surface, w, h, hz, gen ->
                reboundArgs = "$surface:${w}x$h@$hz#$gen"
            }
        )
        assertEquals("surface-1:1920x1080@120.0#1", reboundArgs)

        var invalidRebindCalled = false
        var skippedCalled = false
        coordinator.rebindSurface(
            isValid = { false },
            onSkippedInvalid = { skippedCalled = true },
            onNativeChanged = { _, _, _, _, _ -> invalidRebindCalled = true }
        )
        assertTrue(skippedCalled)
        assertFalse(invalidRebindCalled)

        coordinator.onSurfaceDestroyed("surface-1") {}

        var postDestroyRebindCalled = false
        coordinator.rebindSurface(
            isValid = { true },
            onNativeChanged = { _, _, _, _, _ -> postDestroyRebindCalled = true }
        )
        assertFalse(postDestroyRebindCalled)
    }

    @Test
    fun queuedSurfaceCreatedIsSkippedAfterDestroy() {
        val coordinator = SurfaceLifecycleCoordinator<String>()
        val version = coordinator.currentVersion()

        coordinator.onSurfaceDestroyed("surface-1") {}

        var nativeCreatedCalled = false
        val result = coordinator.applySurfaceCreated(version) {
            nativeCreatedCalled = true
        }

        assertFalse(nativeCreatedCalled)
        assertEquals(SurfaceLifecycleCoordinator.ApplyResult.StaleVersion(1L), result)
    }
}
