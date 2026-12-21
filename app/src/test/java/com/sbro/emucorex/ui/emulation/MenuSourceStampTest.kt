package com.sbro.emucorex.ui.emulation

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/**
 * Plan B4 / B7: the menu's lists are re-read only when their files changed, and a download redraws
 * the menu once per whole percent, not once per buffer.
 */
class MenuSourceStampTest {
    @get:Rule val tmp = TemporaryFolder()

    @Test
    fun aStampIsCurrentOnlyAfterItWasRecorded() {
        val stamp = MenuSourceStamp()
        assertFalse(stamp.isCurrent(42L))
        stamp.record(42L)
        assertTrue(stamp.isCurrent(42L))
        assertFalse(stamp.isCurrent(43L))
        stamp.forget()
        assertFalse(stamp.isCurrent(42L))
    }

    @Test
    fun anUnchangedFolderKeepsItsStamp() {
        val dir = tmp.newFolder("drivers")
        File(dir, "a").mkdirs()
        File(dir, "b.zip").writeText("x")
        assertEquals(directoryStamp(dir), directoryStamp(dir))
    }

    @Test
    fun addingRemovingOrRewritingAnEntryChangesTheStamp() {
        val dir = tmp.newFolder("shaders")
        val pack = File(dir, "pack").apply { mkdirs() }
        val before = directoryStamp(dir)

        val extra = File(dir, "other").apply { mkdirs() }
        val added = directoryStamp(dir)
        assertNotEquals(before, added)

        extra.delete()
        pack.setLastModified(pack.lastModified() - 60_000L)
        assertNotEquals(added, directoryStamp(dir))

        val file = File(dir, "preset.slangp").apply { writeText("one") }
        val written = directoryStamp(dir)
        file.writeText("a longer preset")
        assertNotEquals(written, directoryStamp(dir))
    }

    @Test
    fun aMissingFolderHasAStableEmptyStamp() {
        val missing = File(tmp.root, "never-created")
        assertEquals(0L, directoryStamp(missing))
    }

    @Test
    fun aFilesStampFollowsEachFile() {
        val cheats = tmp.newFile("SLUS-21484.pnach").apply { writeText("patch=1") }
        val state = tmp.newFile("cheat-state.json").apply { writeText("{}") }
        val missing = File(tmp.root, "absent.pnach")
        val before = filesStamp(listOf(missing, cheats, state))
        assertEquals(before, filesStamp(listOf(missing, cheats, state)))
        // Some file systems keep whole seconds: a rewrite in the same second still shows in the size.
        val time = state.lastModified()
        state.writeText("{\"enabled\":{}}")
        state.setLastModified(time)
        assertNotEquals(before, filesStamp(listOf(missing, cheats, state)))
    }

    @Test
    fun progressPassesOncePerWholePercent() {
        val step = PercentStep()
        var passed = 0
        val reports = 100_000
        for (i in 0..reports) if (step.advanced(i / reports.toFloat())) passed++
        assertEquals("0..100 percent", 101, passed)
    }

    @Test
    fun aNewStageAlwaysPasses() {
        val step = PercentStep()
        assertTrue(step.advanced(0.5f, stage = 0))
        assertFalse(step.advanced(0.5f, stage = 0))
        assertTrue(step.advanced(0.5f, stage = 1))
        assertTrue(step.advanced(null, stage = 2))
        assertFalse(step.advanced(null, stage = 2))
    }
}
