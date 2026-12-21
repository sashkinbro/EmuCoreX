package com.sbro.emucorex.data

import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.emptyPreferences
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.mutablePreferencesOf
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import java.io.IOException

/**
 * A change is visible to readers before the file is written; the caller still returns only once
 * it is on disk; each transform runs once; writes queued while the file is busy are merged; and
 * a failed write does not leave its value on screen.
 */
class ImmediatePreferencesStoreTest {

    private val flag = booleanPreferencesKey("flag")
    private val count = intPreferencesKey("count")

    /** A settings file whose writes can be held back or made to fail. */
    private class FakeFile(initial: Preferences = emptyPreferences()) : DataStore<Preferences> {
        val disk = MutableStateFlow(initial)
        var writes = 0
        var gate: CompletableDeferred<Unit>? = null
        val gates = ArrayDeque<CompletableDeferred<Unit>>()
        var failNext = false
        override val data: Flow<Preferences> = disk
        override suspend fun updateData(transform: suspend (t: Preferences) -> Preferences): Preferences {
            gate?.await()
            gates.removeFirstOrNull()?.await()
            if (failNext) {
                failNext = false
                throw IOException("disk full")
            }
            writes++
            return transform(disk.value).also { disk.value = it }
        }
    }

    @Test
    fun aChangeIsVisibleBeforeTheFileIsWritten() = runTest {
        val file = FakeFile().apply { gate = CompletableDeferred() }
        val store = ImmediatePreferencesStore(file, backgroundScope)
        val edit = async { store.edit { it[flag] = true } }
        runCurrent()
        assertEquals(true, store.data.first()[flag])
        assertNull("file not written yet", file.disk.value[flag])
        assertFalse("edit waits for the file", edit.isCompleted)
        file.gate!!.complete(Unit)
        edit.await()
        assertEquals(true, file.disk.value[flag])
    }

    @Test
    fun eachTransformRunsOnce() = runTest {
        val file = FakeFile()
        val store = ImmediatePreferencesStore(file, backgroundScope)
        var runs = 0
        store.edit {
            runs++
            it[count] = (it[count] ?: 0) + 1
        }
        assertEquals(1, runs)
        assertEquals(1, file.disk.value[count])
        assertEquals(1, store.data.first()[count])
    }

    @Test
    fun writesQueuedWhileTheFileIsBusyAreMergedAndAllCallersReturn() = runTest {
        val file = FakeFile().apply { gate = CompletableDeferred() }
        val store = ImmediatePreferencesStore(file, backgroundScope)
        val edits = (1..5).map { i -> async { store.edit { it[count] = i } } }
        runCurrent()
        assertEquals("the newest value is visible at once", 5, store.data.first()[count])
        file.gate!!.complete(Unit)
        edits.forEach { it.await() }
        assertEquals(5, file.disk.value[count])
        assertTrue("merged: ${file.writes} writes", file.writes <= 2)
    }

    @Test
    fun rapidOppositeChangesEndWhereTheLastOneLeft() = runTest {
        val file = FakeFile(mutablePreferencesOf(flag to false))
        val store = ImmediatePreferencesStore(file, backgroundScope)
        val seen = mutableListOf<Boolean?>()
        val reader = launch { store.data.collect { seen += it[flag] } }
        runCurrent()
        repeat(4) { i -> launch { store.edit { it[flag] = i % 2 == 0 } } }
        runCurrent()
        assertEquals(false, store.data.first()[flag])
        assertEquals(false, file.disk.value[flag])
        assertEquals("no value bounces back after the writes", false, seen.last())
        reader.cancel()
    }

    @Test
    fun aLaterChangeIsNotUndoneWhenAnEarlierWriteFinishes() = runTest {
        val first = CompletableDeferred<Unit>()
        val second = CompletableDeferred<Unit>()
        val file = FakeFile(mutablePreferencesOf(count to 0)).apply { gates += first; gates += second }
        val store = ImmediatePreferencesStore(file, backgroundScope)
        val seen = mutableListOf<Int?>()
        val reader = launch { store.data.collect { seen += it[count] } }
        runCurrent()
        val a = async { store.edit { it[count] = 1 } }
        runCurrent() // the writer now holds value 1 at the file
        val b = async { store.edit { it[count] = 2 } }
        runCurrent()
        first.complete(Unit)
        a.await()
        runCurrent() // value 1 is on disk, value 2 is still being written
        assertEquals(2, store.data.first()[count])
        second.complete(Unit)
        b.await()
        runCurrent()
        assertEquals(listOf(0, 1, 2), seen)
        assertEquals(2, file.disk.value[count])
        reader.cancel()
    }

    @Test
    fun aFailedWriteThrowsAndTheMemoryReturnsToTheFile() = runTest {
        val file = FakeFile(mutablePreferencesOf(flag to false)).apply { failNext = true }
        val store = ImmediatePreferencesStore(file, backgroundScope)
        try {
            store.edit { it[flag] = true }
            fail("the write failure must reach the caller")
        } catch (e: IOException) {
            assertEquals("disk full", e.message)
        }
        runCurrent()
        assertEquals(false, store.data.first()[flag])
        store.edit { it[count] = 3 }
        assertEquals(3, file.disk.value[count])
        assertEquals(false, file.disk.value[flag])
    }

    @Test
    fun readsStartFromTheFile() = runTest {
        val file = FakeFile(mutablePreferencesOf(count to 7))
        val store = ImmediatePreferencesStore(file, backgroundScope)
        assertEquals(7, store.data.first()[count])
        store.edit { it[count] = (it[count] ?: 0) + 1 }
        assertEquals(8, file.disk.value[count])
    }

    @Test
    fun aChangeThatChangesNothingIsNotPublished() = runTest {
        val file = FakeFile(mutablePreferencesOf(flag to true))
        val store = ImmediatePreferencesStore(file, backgroundScope)
        var emissions = 0
        val reader = launch { store.data.collect { emissions++ } }
        runCurrent()
        store.edit { it[flag] = true }
        runCurrent()
        assertEquals(1, emissions)
        reader.cancel()
    }
}
