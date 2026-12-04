package com.sbro.emucorex.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.IOException

class AtomicFileReplacementTest {
    @get:Rule val directory = TemporaryFolder()

    @Test
    fun partialWriteDoesNotReplaceExistingFile() {
        val file = directory.newFile("memory-card.ps2").apply { writeText("previous card") }
        assertThrows(IOException::class.java) {
            file.replaceAtomically {
                it.write("partial replacement".toByteArray())
                throw IOException("source stopped responding")
            }
        }
        assertEquals("previous card", file.readText())
        assertEquals(listOf(file.name), directory.root.list()?.toList())
    }

    @Test
    fun completedWriteReplacesExistingFile() {
        val file = directory.newFile("profiles.json").apply { writeText("previous profiles") }
        file.replaceAtomically { output ->
            output.write("updated profiles".toByteArray())
            assertEquals("previous profiles", file.readText())
        }
        assertEquals("updated profiles", file.readText())
        assertFalse(directory.root.listFiles().orEmpty().any { it.extension == "tmp" })
    }
}
