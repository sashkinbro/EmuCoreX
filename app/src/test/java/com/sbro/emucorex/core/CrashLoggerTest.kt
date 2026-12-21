package com.sbro.emucorex.core

import java.io.File
import java.nio.file.Files
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** Plan A6: the game menu's crash context costs no file I/O for values that did not change. */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class CrashLoggerTest {
    private lateinit var file: File

    @Before fun setUp() {
        file = Files.createTempFile("crash", ".log").toFile()
        CrashLogger.resetForTest(file)
    }

    @After fun tearDown() {
        CrashLogger.resetForTest(null)
        file.delete()
    }

    @Test fun unchangedContextIsWrittenOnce() {
        repeat(40) { CrashLogger.logContext("emu_renderer", 14) }
        CrashLogger.flush()
        assertEquals(listOf("emu_renderer = 14"), contextLines())
    }

    @Test fun everyChangeIsWrittenInOrder() {
        CrashLogger.logContext("emu_paused", true)
        CrashLogger.logContext("emu_paused", true)
        CrashLogger.logContext("emu_paused", false)
        CrashLogger.logContext("emu_upscale", "2.0")
        CrashLogger.logContext("emu_paused", true)
        CrashLogger.flush()
        assertEquals(
            listOf("emu_paused = true", "emu_paused = false", "emu_upscale = 2.0", "emu_paused = true"),
            contextLines()
        )
    }

    @Test fun orderSurvivesTheWriterThreadRacingFlush() {
        // The writer thread and flush() both drain the queue; neither may reorder entries.
        val count = 3_000
        val flusher = Thread {
            while (!Thread.currentThread().isInterrupted) CrashLogger.flush()
        }.apply { start() }
        repeat(count) { CrashLogger.logContext("emu_frame", it) }
        flusher.interrupt()
        flusher.join()
        CrashLogger.flush()
        assertEquals((0 until count).map { "emu_frame = $it" }, contextLines())
    }

    @Test fun nullAndEmptyAreDistinctValues() {
        CrashLogger.logContext("emu_game_serial", null)
        CrashLogger.logContext("emu_game_serial", "")
        CrashLogger.logContext("emu_game_serial", null)
        CrashLogger.flush()
        assertEquals(listOf("emu_game_serial = null", "emu_game_serial = ", "emu_game_serial = null"), contextLines())
    }

    @Test fun errorsAreAlwaysWrittenAndReachTheFileWithoutFlush() {
        CrashLogger.logError("Test", "first")
        CrashLogger.logError("Test", "first")
        val deadline = System.currentTimeMillis() + 5_000
        while (file.readLines().size < 2 && System.currentTimeMillis() < deadline) Thread.sleep(10)
        val lines = file.readLines()
        assertEquals(2, lines.size)
        assertTrue(lines.all { it.matches(Regex("""\[\d{4}-\d\d-\d\d \d\d:\d\d:\d\d] ERROR: \[Test] first""")) })
    }

    private fun contextLines() = file.readLines().filter { " CTX: " in it }.map { it.substringAfter(" CTX: ") }
}
