// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.drive

import android.app.Application
import androidx.test.core.app.ApplicationProvider
import com.sbro.emucorex.data.gamedb.GameDbUserOverrides
import com.sbro.emucorex.data.TouchLayoutDocument
import com.sbro.emucorex.data.TouchLayoutPresetRepository
import java.io.File
import java.util.zip.ZipFile
import kotlinx.coroutines.runBlocking
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** A copy made on the device can be put back, and one that is damaged changes nothing. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = Application::class)
class DriveBackupRoundTripTest {
    private val context = ApplicationProvider.getApplicationContext<Application>()
    private val archive = DriveBackupArchive(context)
    private val font = File(context.filesDir, "customization/app_font").apply { parentFile!!.mkdirs() }

    @Test fun aCopyIsPutBack() = runBlocking {
        font.writeText("saved")
        // Settings never touched are written out with their defaults the first time.
        archive.restore(archive.extract(archive.create().file), DriveBackupArchive.ALL_CATEGORIES)
        val copy = archive.create()
        val saved = parts(copy)
        font.writeText("changed later")
        archive.restore(archive.extract(copy.file), DriveBackupArchive.ALL_CATEGORIES)
        assertEquals("saved", font.readText())
        assertFalse(DriveBackupArchive.hasPendingRecovery(context))
        // Settings, games' own settings and files: all of it is as it was.
        assertEquals(saved, parts(archive.create()))
    }

    private fun parts(copy: DriveSnapshot): Map<String, String> = ZipFile(copy.file).use { zip ->
        zip.entries().asSequence().filter { it.name != "manifest.json" }.associate { entry ->
            val text = zip.getInputStream(entry).bufferedReader().use { it.readText() }
            entry.name to if (entry.name.endsWith(".json")) JSONObject(text).run { keys().asSequence().sorted().joinToString("\n") { "$it=${get(it)}" } } else text
        }
    }

    @Test fun theUsersChangesOfTheGameDatabaseArePutBack() = runBlocking {
        fun changes() = GameDbUserOverrides(context)
        changes().setEnabled("SLUS-20001", "fix", false)
        val saved = changes().games.value
        val manifest = archive.extract(archive.create().file)
        changes().resetAll()
        archive.restore(manifest, setOf("customization"))
        assertEquals(emptyMap<String, Any>(), changes().games.value)
        archive.restore(archive.extract(File(archive.workDir, "snapshot-new.zip")), setOf("settings"))
        assertEquals(1, saved.size)
        assertEquals(saved, changes().games.value)
    }

    @Test fun savedTouchLayoutsArePutBack() = runBlocking {
        val presets = TouchLayoutPresetRepository(context)
        suspend fun save(name: String) = presets.add(TouchLayoutDocument.decodeOrNull(
            """{"name":"$name","layout":{"overlay":{"cross":{"x":10,"y":20,"scale":100}}}}""")!!)
        save("saved")
        val manifest = archive.extract(archive.create().file)
        presets.remove(presets.list().single().id)
        save("made later")
        archive.restore(manifest, setOf("settings"))
        assertEquals(listOf("saved", "made later"), presets.list().map { it.document.name })
    }

    @Test fun aDamagedCopyIsRefused() = runBlocking {
        font.writeText("saved")
        val copy = archive.create()
        val bytes = copy.file.readBytes()
        copy.file.writeBytes(bytes.copyOf(bytes.size / 2))
        font.writeText("changed later")
        val error = assertThrows(DriveBackupException::class.java) { runBlocking { archive.extract(copy.file) } }
        assertEquals("invalid", error.reason)
        assertEquals("changed later", font.readText())
    }
}
