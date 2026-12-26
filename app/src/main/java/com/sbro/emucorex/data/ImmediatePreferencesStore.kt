// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/** The one store of the app's settings file; every [AppPreferences] reads and writes through it. */
internal object SettingsStore {
    @Volatile private var store: ImmediatePreferencesStore? = null

    fun of(file: () -> DataStore<Preferences>): DataStore<Preferences> =
        store ?: synchronized(this) { store ?: ImmediatePreferencesStore(file()).also { store = it } }
}

/**
 * The settings store as the app sees it: a change is visible to every reader at once, and goes
 * to disk right after, in order (plan step 10).
 *
 * [DataStore.updateData] on the file publishes a change only once the file is written and
 * synced: 4-9 ms on a phone, so a switch flipped in the settings changed on screen one frame
 * late. Here [updateData] runs the transform once, on the preferences in memory, publishes the
 * result, then hands that result to the file and returns once it is written, as before. Writes
 * queued while the file is busy are merged: only the newest preferences are written, once.
 *
 * All the app's changes come through here, so memory and file hold the same preferences. A
 * failed write is thrown to every caller it covered; once nothing is queued, the memory takes
 * the file's contents again, so a value that never reached the disk does not stay on screen.
 */
internal class ImmediatePreferencesStore(
    private val file: DataStore<Preferences>,
    private val writer: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
) : DataStore<Preferences> {

    private class Write(val preferences: Preferences, val done: CompletableDeferred<Preferences>)

    private val memory = MutableStateFlow<Preferences?>(null)
    private val memoryLock = Mutex()
    private val queue = Channel<Write>(Channel.UNLIMITED)

    // Writes queued and not yet on disk; changed only under [memoryLock].
    private var pending = 0

    init {
        writer.launch {
            val batch = ArrayList<Write>()
            while (true) {
                batch += queue.receive()
                while (true) batch += queue.tryReceive().getOrNull() ?: break
                val newest = batch.last().preferences
                val result = runCatching { file.updateData { newest } }
                memoryLock.withLock {
                    pending -= batch.size
                    if (pending == 0) {
                        // Normally equal to the memory already; after a failed write it is
                        // what the file really holds.
                        memory.value = result.getOrNull()
                            ?: runCatching { file.data.first() }.getOrNull()
                            ?: memory.value
                    }
                }
                batch.forEach { write -> val _ = result.fold(write.done::complete, write.done::completeExceptionally) }
                batch.clear()
            }
        }
    }

    override val data: Flow<Preferences> = flow {
        if (memory.value == null) load()
        emitAll(memory.filterNotNull())
    }

    override suspend fun updateData(transform: suspend (t: Preferences) -> Preferences): Preferences {
        val done = CompletableDeferred<Preferences>()
        memoryLock.withLock {
            val current = memory.value ?: file.data.first().also { memory.value = it }
            // A read-only copy: the transform may hand back a mutable instance.
            val updated = transform(current).toPreferences()
            memory.value = updated
            pending++
            queue.trySend(Write(updated, done))
        }
        return done.await()
    }

    private suspend fun load() {
        val fromFile = file.data.first()
        memoryLock.withLock {
            if (memory.value == null) memory.value = fromFile
        }
    }
}
