package com.sbro.emucorex.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [29])
class PlayTimeLogTest {

    private fun session(id: String, key: String = "SLUS-20946", startedAt: Long = 1_000_000L) =
        PlayTimeSession(id = id, gameKey = key, title = "Game $key", startedAt = startedAt)

    @Test
    fun `start opens a session and closes one left open by a dead run at its last heartbeat`() {
        val stale = session("old", startedAt = 1_000L).copy(durationMs = 90_000L, lastSeenAt = 95_000L)
        val result = requireNotNull(PlayTimeSessionLog.start(listOf(stale), session("new", startedAt = 500_000L)))

        val recovered = result.first { it.id == "old" }
        assertEquals(95_000L, recovered.endedAt)
        assertEquals(90_000L, recovered.durationMs)
        assertTrue(result.first { it.id == "new" }.isOpen)
    }

    @Test
    fun `stale session without active play is dropped on start`() {
        val result = requireNotNull(PlayTimeSessionLog.start(listOf(session("empty")), session("new", startedAt = 2_000_000L)))
        assertEquals(listOf("new"), result.map { it.id })
    }

    @Test
    fun `start rejects a blank key and a duplicate id`() {
        assertNull(PlayTimeSessionLog.start(emptyList(), session("a", key = " ").copy(gameKey = "")))
        assertNull(PlayTimeSessionLog.start(listOf(session("a")), session("a")))
    }

    @Test
    fun `heartbeat stores active time and never moves it backwards`() {
        val open = listOf(session("s"))
        val first = requireNotNull(PlayTimeSessionLog.heartbeat(open, "s", 60_000L, 1_070_000L))
        assertEquals(60_000L, first.single().durationMs)
        assertEquals(1_070_000L, first.single().lastSeenAt)

        val older = PlayTimeSessionLog.heartbeat(first, "s", 30_000L, 1_050_000L)
        assertNull(older)
    }

    @Test
    fun `heartbeat ignores finished sessions`() {
        val closed = listOf(session("s").copy(endedAt = 1_100_000L, durationMs = 10_000L))
        assertNull(PlayTimeSessionLog.heartbeat(closed, "s", 99_000L, 2_000_000L))
    }

    @Test
    fun `finish closes with the final active time, not the wall clock`() {
        val open = listOf(session("s", startedAt = 1_000_000L).copy(durationMs = 60_000L))
        val result = requireNotNull(PlayTimeSessionLog.finish(open, "s", activeMs = 125_000L, endedAt = 1_900_000L))
        val closed = result.single()
        assertEquals(1_900_000L, closed.endedAt)
        assertEquals(125_000L, closed.durationMs)
    }

    @Test
    fun `finish without active play drops the session`() {
        val result = requireNotNull(PlayTimeSessionLog.finish(listOf(session("s")), "s", 0L, 1_500_000L))
        assertTrue(result.isEmpty())
    }

    @Test
    fun `finish of an unknown or closed session changes nothing`() {
        assertNull(PlayTimeSessionLog.finish(listOf(session("s")), "other", 5_000L, 2_000_000L))
    }

    @Test
    fun `startup recovery only closes sessions of an earlier process`() {
        val earlier = session("earlier", startedAt = 1_000L).copy(durationMs = 40_000L, lastSeenAt = 41_000L)
        val current = session("current", startedAt = 9_000_000L).copy(durationMs = 5_000L)
        val result = requireNotNull(PlayTimeSessionLog.recoverOpen(listOf(earlier, current), startedBefore = 5_000_000L))

        assertEquals(41_000L, result.first { it.id == "earlier" }.endedAt)
        assertTrue(result.first { it.id == "current" }.isOpen)
        assertNull(PlayTimeSessionLog.recoverOpen(result, startedBefore = 5_000_000L))
    }

    @Test
    fun `encode and decode round trip`() {
        val sessions = listOf(
            session("a").copy(serial = "SLUS-20946", gamePath = "/games/a.iso", coverArtPath = "/c/a.png", endedAt = 1_200_000L, durationMs = 150_000L, lastSeenAt = 1_200_000L),
            session("b", key = "P_abc", startedAt = 2_000_000L).copy(durationMs = 60_000L, lastSeenAt = 2_060_000L)
        )
        assertEquals(sessions, PlayTimeSessionLog.decode(PlayTimeSessionLog.encode(sessions)))
    }

    @Test
    fun `decode skips broken entries and survives garbage`() {
        assertTrue(PlayTimeSessionLog.decode("not json").isEmpty())
        val raw = """{"sessions":[{"gameKey":"","startedAt":5},{"gameKey":"K","startedAt":0},{"gameKey":"K","startedAt":7,"durationMs":-4}]}"""
        val decoded = PlayTimeSessionLog.decode(raw)
        assertEquals(1, decoded.size)
        assertEquals(0L, decoded.single().durationMs)
        assertTrue(decoded.single().isOpen)
    }

    @Test
    fun `repository persists a full session lifecycle`() {
        val context = RuntimeEnvironment.getApplication()
        File(context.filesDir, PlayTimeRepository.FILE_NAME).delete()
        val repository = PlayTimeRepository(context)

        repository.startSession(session("live", startedAt = 1_000_000L))
        repository.heartbeat("live", 60_000L, 1_065_000L)
        assertEquals(60_000L, PlayTimeRepository(context).loadSessions().single().durationMs)

        // A new process recovers the session at its last heartbeat.
        repository.recoverOpenSessions(startedBefore = 2_000_000L)
        val recovered = repository.loadSessions().single()
        assertEquals(1_065_000L, recovered.endedAt)
        assertEquals(60_000L, recovered.durationMs)

        // A late finish for the recovered session no longer applies.
        repository.finishSession("live", 999_000L, 3_000_000L)
        assertEquals(60_000L, repository.loadSessions().single().durationMs)
    }

    @Test
    fun `game key matches the profile key format`() {
        assertEquals("SLUS-20946", profilePlayTimeGameKey(" slus-20946 ", "/x.iso"))
        assertEquals("SCES_50000", profilePlayTimeGameKey("SCES 50000", "/x.iso"))
        val pathKey = profilePlayTimeGameKey(null, "/games/homebrew.elf")
        assertTrue(pathKey.startsWith("P_"))
        assertEquals(34, pathKey.length)
        assertEquals(pathKey, profilePlayTimeGameKey("  ", "/games/homebrew.elf"))
        assertNotEquals(pathKey, profilePlayTimeGameKey(null, "/games/other.elf"))
    }
}
