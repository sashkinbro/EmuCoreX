// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch

/**
 * The slow half of a game-menu setting: the core and the disk.
 *
 * The fast half, publishing the new value to the UI, has already happened on the caller's
 * thread by the time work arrives here. Work runs one item at a time in the order it was
 * posted, so an older change can never land after a newer one, and an item that throws is
 * reported and skipped instead of stopping every later change.
 */
internal class SettingsWorkQueue(
    scope: CoroutineScope,
    private val onError: (Throwable) -> Unit = {}
) {
    private val work = Channel<suspend () -> Unit>(Channel.UNLIMITED)

    init {
        scope.launch {
            for (item in work) {
                // An item already waiting in the channel is taken without suspending, so the
                // loop would not notice its scope was cancelled: check before running each one.
                currentCoroutineContext().ensureActive()
                try {
                    item()
                } catch (cancelled: CancellationException) {
                    // Only the queue's own scope stops the queue; a cancellation that belongs
                    // to the item (a cancelled inner job, a timeout) is that item's failure.
                    currentCoroutineContext().ensureActive()
                    onError(cancelled)
                } catch (error: Throwable) {
                    onError(error)
                }
            }
        }
    }

    fun post(item: suspend () -> Unit) {
        val _ = work.trySend(item)
    }

    /** Suspends until everything posted before this call has run. */
    suspend fun awaitIdle() {
        val done = CompletableDeferred<Unit>()
        post { done.complete(Unit) }
        done.await()
    }
}
