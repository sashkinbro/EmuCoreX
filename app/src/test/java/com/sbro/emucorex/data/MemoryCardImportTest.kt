package com.sbro.emucorex.data

import android.net.Uri
import com.sbro.emucorex.core.EmulatorStorage
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [29])
class MemoryCardImportTest {
    @Test
    fun failedImportKeepsExistingCardAndCompleteImportReplacesIt() {
        val context = RuntimeEnvironment.getApplication()
        val preferences = AppPreferences(context)
        val repository = MemoryCardRepository(context, preferences)
        val cards = EmulatorStorage.memoryCardsDir(context, preferences.getEmulatorDataPathSync())
        val destination = File(cards, "Existing.ps2").apply { writeText("previous") }
        val source = File(context.cacheDir, "incoming-card.ps2")

        assertFalse(repository.importCard(Uri.fromFile(source), destination.name))
        assertEquals("previous", destination.readText())

        source.writeText("")
        assertFalse(repository.importCard(Uri.fromFile(source), destination.name))
        assertEquals("previous", destination.readText())

        source.writeText("replacement")
        assertTrue(repository.importCard(Uri.fromFile(source), destination.name))
        assertEquals("replacement", destination.readText())
    }

    @Test
    fun fileImportPreservesAFolderCardWithTheSameName() {
        val context = RuntimeEnvironment.getApplication()
        val preferences = AppPreferences(context)
        val repository = MemoryCardRepository(context, preferences)
        val cards = EmulatorStorage.memoryCardsDir(context, preferences.getEmulatorDataPathSync())
        val cardFolder = File(cards, "Folder.ps2").apply { mkdirs() }
        val oldSave = File(cardFolder, "save").apply { writeText("folder save") }
        val source = File(context.cacheDir, "incoming-card.ps2").apply { writeText("file card") }

        assertFalse(repository.importCard(Uri.fromFile(source), cardFolder.name))
        assertEquals("folder save", oldSave.readText())
    }
}
