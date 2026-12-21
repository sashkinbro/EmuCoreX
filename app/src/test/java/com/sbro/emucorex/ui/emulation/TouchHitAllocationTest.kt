package com.sbro.emucorex.ui.emulation

import androidx.collection.MutableLongObjectMap
import androidx.compose.ui.geometry.Rect
import java.lang.management.ManagementFactory
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Plan C5: a finger moving over the pad checks which buttons it is on without allocating. Measured
 * with the JVM's per-thread allocation counter over many moves.
 */
class TouchHitAllocationTest {
    private val threads = ManagementFactory.getThreadMXBean() as com.sun.management.ThreadMXBean

    private fun allocatedBy(block: () -> Unit): Long {
        block() // warm up (class loading, JIT)
        block()
        val before = threads.getThreadAllocatedBytes(Thread.currentThread().id)
        block()
        return threads.getThreadAllocatedBytes(Thread.currentThread().id) - before
    }

    private val index = TouchButtonHitIndex(
        ids = List(24) { "button$it" },
        rects = List(24) { Rect(it * 50f, 0f, it * 50f + 60f, 60f) },
        clickOnly = List(24) { it == 23 }
    )

    @Test fun movingOverButtonsAllocatesNothing() {
        // The finger ids of a long session are large, so a boxed Long key would allocate.
        val pointerId = 1_000_000L
        val held = MutableLongObjectMap<Set<String>>()
        index.hitsAt(55f, 30f)
        held[pointerId] = index.hitList().toSet()
        var changes = 0
        val bytes = allocatedBy {
            for (i in 0 until 20_000) {
                index.hitsAt(55f + (i % 4), 30f + (i % 7))
                if (!index.sameAs(held[pointerId])) changes++
                index.hitsAt(5_000f, 5_000f) // a finger on no button
                if (!index.sameAs(held[1L])) changes++
            }
        }
        assertEquals("moves inside the same buttons were seen as changes", 0, changes)
        assertTrue("allocated $bytes bytes for 40000 checks", bytes < 1_024)
    }
}
