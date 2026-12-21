package com.sbro.emucorex.data

import android.content.Context
import com.sbro.emucorex.core.EmulatorStorage
import java.io.File
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.json.JSONException
import org.json.JSONObject
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** Plan A4: profiles are parsed once and shared by every repository instance. */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class PerGameSettingsCacheTest {
    private val context: Context = RuntimeEnvironment.getApplication()
    private val file get() = File(EmulatorStorage.appStateDir(context), "per-game-settings.json")

    @Before fun setUp() = PerGameSettingsRepository(context).deleteAll()
    @After fun tearDown() {
        PerGameSettingsRepository.flushPendingWrites()
        PerGameSettingsRepository(context).deleteAll()
    }

    /** What is really on disk, bypassing the cache: game key -> enableFxaa. */
    private fun onDisk(): Map<String, Boolean?> {
        if (!file.exists()) return emptyMap()
        val profiles = JSONObject(file.readText()).getJSONArray("profiles")
        return (0 until profiles.length()).associate { index ->
            val item = profiles.getJSONObject(index)
            item.getString("gameKey") to (if (item.has("enableFxaa")) item.getBoolean("enableFxaa") else null)
        }
    }

    private fun awaitDeferredWrite() {
        val deadline = System.currentTimeMillis() + 5_000
        while (PerGameSettingsRepository.hasPendingWrites && System.currentTimeMillis() < deadline) Thread.sleep(20)
        assertFalse("the deferred write never happened", PerGameSettingsRepository.hasPendingWrites)
    }

    @Test fun aSaveIsVisibleToEveryInstance() {
        PerGameSettingsRepository(context).save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        assertEquals(true, PerGameSettingsRepository(context).get("A")?.enableFxaa)

        PerGameSettingsRepository(context).save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = false))
        assertEquals(false, PerGameSettingsRepository(context).get("A")?.enableFxaa)
    }

    @Test fun readsComeFromTheCacheWhileTheFileIsUnchanged() {
        val repository = PerGameSettingsRepository(context)
        repository.save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        val stamp = file.lastModified()
        // Same length and modification time: only a cache can still answer "true".
        file.writeText(file.readText().replace("\"enableFxaa\": true", "\"enableFxaa\": fals"))
        file.setLastModified(stamp)

        assertEquals(true, repository.get("A")?.enableFxaa)
    }

    @Test fun aFileReplacedBehindTheRepositoryIsReadAgain() {
        val repository = PerGameSettingsRepository(context)
        repository.save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        repository.get("A")
        val other = repository.exportJson().toString().replace("\"enableFxaa\":true", "\"enableFxaa\":false")
        file.writeText(other)
        file.setLastModified(file.lastModified() + 2_000)

        assertEquals(false, PerGameSettingsRepository(context).get("A")?.enableFxaa)
    }

    @Test fun deleteImportAndMissingFileStayConsistent() {
        val repository = PerGameSettingsRepository(context)
        repository.save(PerGameSettings(gameKey = "A", gameTitle = "Alpha"))
        repository.save(PerGameSettings(gameKey = "B", gameTitle = "Beta"))
        val backup = repository.exportJson()

        repository.delete("A")
        assertNull(repository.get("A"))
        assertEquals(listOf("B"), repository.getAll().map { it.gameKey })

        repository.importJson(backup)
        assertEquals(listOf("A", "B"), PerGameSettingsRepository(context).getAll().map { it.gameKey })

        file.delete()
        assertEquals(emptyList<PerGameSettings>(), repository.getAll())
    }

    // ─── Plan A3: write-behind for the game menu ────────────────────────────────

    @Test fun aBurstOfDeferredSavesIsSeenAtOnceAndWrittenOnceAtTheEnd() {
        PerGameSettingsRepository(context).save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = false))
        val modifiedBefore = file.lastModified()
        repeat(10) { click ->
            PerGameSettingsRepository(context).saveDeferred(
                PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = click % 2 == 0)
            )
            // Every reader, through any instance, sees the click at once.
            assertEquals(click % 2 == 0, PerGameSettingsRepository(context).get("A")?.enableFxaa)
        }
        assertTrue(PerGameSettingsRepository.hasPendingWrites)
        assertEquals("nothing is written while clicks keep coming", mapOf("A" to false), onDisk())
        assertEquals(modifiedBefore, file.lastModified())

        awaitDeferredWrite()
        assertEquals(mapOf("A" to false), onDisk()) // the 10th click (index 9) turned it off
        assertEquals(false, PerGameSettingsRepository(context).get("A")?.enableFxaa)
    }

    @Test fun flushWritesAtOnce() {
        PerGameSettingsRepository(context).saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        assertEquals(emptyMap<String, Boolean?>(), onDisk())

        PerGameSettingsRepository.flushPendingWrites()
        assertFalse(PerGameSettingsRepository.hasPendingWrites)
        assertEquals(mapOf("A" to true), onDisk())
    }

    @Test fun anyOtherWriteAlsoWritesThePendingProfiles() {
        val repository = PerGameSettingsRepository(context)
        repository.saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        repository.save(PerGameSettings(gameKey = "B", gameTitle = "Beta", enableFxaa = false))

        assertFalse(PerGameSettingsRepository.hasPendingWrites)
        assertEquals(mapOf("A" to true, "B" to false), onDisk())
    }

    @Test fun aDeletedProfileIsNotBroughtBackByTheTimer() {
        val repository = PerGameSettingsRepository(context)
        repository.saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        repository.delete("A")
        Thread.sleep(PerGameSettingsRepository.DEFERRED_WRITE_DELAY_MS * 3)

        assertNull(PerGameSettingsRepository(context).get("A"))
        assertEquals(emptyMap<String, Boolean?>(), onDisk())
    }

    @Test fun anImportReplacesPendingProfiles() {
        val repository = PerGameSettingsRepository(context)
        repository.save(PerGameSettings(gameKey = "B", gameTitle = "Beta"))
        val backup = repository.exportJson()
        repository.saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha"))

        repository.importJson(backup)
        Thread.sleep(PerGameSettingsRepository.DEFERRED_WRITE_DELAY_MS * 3)

        assertEquals(listOf("B"), PerGameSettingsRepository(context).getAll().map { it.gameKey })
        assertEquals(setOf("B"), onDisk().keys)
    }

    @Test fun pendingProfilesWinOverTheOlderFile() {
        val repository = PerGameSettingsRepository(context)
        repository.save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = false))
        repository.saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))
        // The file is older than the pending change; touching it must not make readers go back.
        file.setLastModified(file.lastModified() + 5_000)

        assertEquals(true, PerGameSettingsRepository(context).get("A")?.enableFxaa)
        PerGameSettingsRepository.flushPendingWrites()
        assertEquals(mapOf("A" to true), onDisk())
    }

    @Test fun concurrentSavesFromManyThreadsLoseNothing() {
        val threads = (0 until 8).map { thread ->
            Thread {
                repeat(40) { step ->
                    val profile = PerGameSettings(gameKey = "G$thread", gameTitle = "Game $thread", enableFxaa = step % 2 == 1)
                    // Mixed like the app: the game menu defers, the manager screen and the
                    // driver/shader paths write at once, other instances read in between.
                    if (step % 3 == 0) PerGameSettingsRepository(context).save(profile)
                    else PerGameSettingsRepository(context).saveDeferred(profile)
                    PerGameSettingsRepository(context).getAll()
                }
            }.apply { start() }
        }
        threads.forEach { it.join() }
        PerGameSettingsRepository.flushPendingWrites()

        val expected = (0 until 8).associate { "G$it" to true } // step 39 is odd
        assertEquals(expected, onDisk())
        assertEquals(expected, PerGameSettingsRepository(context).getAll().associate { it.gameKey to it.enableFxaa })
    }

    @Test fun aGpuDriverOverrideKeepsPendingMenuChanges() {
        val repository = PerGameSettingsRepository(context)
        repository.save(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = false))
        repository.saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha", enableFxaa = true))

        assertTrue(repository.setGpuDriverOverride("A", "/drivers/turnip.zip"))
        Thread.sleep(PerGameSettingsRepository.DEFERRED_WRITE_DELAY_MS * 3)

        val saved = PerGameSettingsRepository(context).get("A")
        assertEquals(true, saved?.enableFxaa)
        assertEquals("/drivers/turnip.zip", saved?.customDriverPath)
        assertEquals(mapOf("A" to true), onDisk())
        assertFalse(repository.setGpuDriverOverride("missing", null))
    }

    @Test fun aDeferredSaveNeverOverwritesAnUnreadableFile() {
        val damaged = """{"profiles":["""
        file.writeText(damaged)

        assertThrows(JSONException::class.java) {
            PerGameSettingsRepository(context).saveDeferred(PerGameSettings(gameKey = "A", gameTitle = "Alpha"))
        }
        PerGameSettingsRepository.flushPendingWrites()
        Thread.sleep(PerGameSettingsRepository.DEFERRED_WRITE_DELAY_MS * 3)
        assertEquals(damaged, file.readText())
    }
}
