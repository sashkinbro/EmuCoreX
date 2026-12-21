package com.sbro.emucorex.ui.emulation

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.util.Collections

/** The serial queue behind every game-menu setting: order, isolation of failures, shutdown. */
class SettingsWorkQueueTest {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val errors = Collections.synchronizedList(mutableListOf<Throwable>())
    private val queue = SettingsWorkQueue(scope) { errors += it }

    @After fun tearDown() = scope.cancel()

    @Test fun itemsRunOneAtATimeInPostOrder() = runBlocking {
        val log = Collections.synchronizedList(mutableListOf<String>())
        queue.post { log += "a-start"; delay(30); log += "a-end" }
        queue.post { log += "b" }
        queue.post { delay(5); log += "c" }
        withTimeout(5_000) { queue.awaitIdle() }
        assertEquals(listOf("a-start", "a-end", "b", "c"), log)
    }

    @Test fun aFailingItemIsReportedAndTheNextOneStillRuns() = runBlocking {
        var ran = false
        queue.post { error("disk full") }
        queue.post { ran = true }
        withTimeout(5_000) { queue.awaitIdle() }
        assertEquals(true, ran)
        assertEquals(1, errors.size)
    }

    @Test fun anItemsOwnCancellationDoesNotStopTheQueue() = runBlocking {
        var ran = false
        // A timeout inside an item throws a CancellationException that is not the queue's.
        queue.post { withTimeout(1) { delay(1_000) } }
        queue.post { throw CancellationException("inner job cancelled") }
        queue.post { ran = true }
        withTimeout(5_000) { queue.awaitIdle() }
        assertEquals(true, ran)
        assertEquals(2, errors.size)
    }

    @Test fun itemsWaitingWhenTheScopeIsCancelledNeverRun() = runBlocking {
        // Deterministic form of the race behind a rare failure of aCancelledScopeStopsTheQueue:
        // items already waiting are taken without suspending, so the loop has to check itself.
        val started = kotlinx.coroutines.CompletableDeferred<Unit>()
        val cancelled = java.util.concurrent.atomic.AtomicBoolean(false)
        val ran = Collections.synchronizedList(mutableListOf<Int>())
        // Busy, without suspending, until the scope is gone.
        queue.post { started.complete(Unit); while (!cancelled.get()) Thread.yield() }
        repeat(5) { i -> queue.post { ran += i } }
        withTimeout(5_000) { started.await() }
        scope.cancel()
        cancelled.set(true)
        delay(100)
        assertEquals(emptyList<Int>(), ran)
    }

    @Test fun aCancelledScopeStopsTheQueue() = runBlocking {
        scope.cancel()
        queue.post { error("must not run") }
        assertNull(withTimeoutOrNull(200) { queue.awaitIdle() })
        assertEquals(0, errors.size)
    }
}
