package com.sbro.emucorex.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Calendar

class PlayTimeStatsTest {

    private val now: Long = Calendar.getInstance().apply {
        set(2026, Calendar.DECEMBER, 17, 15, 0, 0)
        set(Calendar.MILLISECOND, 0)
    }.timeInMillis
    private val days = PlayTimeDays.lastDays(now, 14)
    private val today = days.last()
    private val yesterday = days[days.size - 2]

    private fun closed(id: String, key: String, start: Long, end: Long, activeMs: Long, title: String = key) =
        PlayTimeSession(id = id, gameKey = key, title = title, startedAt = start, endedAt = end, durationMs = activeMs, lastSeenAt = end)

    private fun cloudGame(key: String, totalMs: Long, sessions: Int, serial: String? = key) = PlayerGamePlayStat(
        gameKey = key, title = "Cloud $key", serial = serial, coverArtPath = "https://covers/$key.jpg",
        totalPlayTimeMs = totalMs, sessions = sessions, lastPlayedAtMs = now - 86_400_000L
    )

    private fun delta(serial: String?, path: String, ms: Long, sessions: Long = 1L, at: Long = now, title: String = "Pending") =
        PlayerPlayTimeDelta(gamePath = path, title = title, serial = serial, coverArtPath = null, durationMs = ms, sessionCount = sessions, lastPlayedAtMs = at)

    @Test
    fun `chart covers 14 calendar days ending today`() {
        assertEquals(14, days.size)
        assertEquals(PlayTimeDays.startOfDay(now), today)
        assertTrue(days.zipWithNext().all { (a, b) -> b > a })
    }

    @Test
    fun `local totals group by game and sum active time`() {
        val sessions = listOf(
            closed("1", "A", today + 1_000, today + 4_000_000, 3_000_000, title = "Old title"),
            closed("2", "A", today + 5_000_000, today + 6_000_000, 600_000, title = "New title"),
            closed("3", "B", today + 7_000_000, today + 8_000_000, 900_000),
            PlayTimeSession(id = "4", gameKey = "C", title = "C", startedAt = today + 100) // no active play
        )
        val totals = PlayTimeStatsCalculator.localGameTotals(sessions)
        assertEquals(listOf("A", "B"), totals.map { it.gameKey })
        assertEquals(3_600_000L, totals[0].totalMs)
        assertEquals(2, totals[0].sessionCount)
        assertEquals("New title", totals[0].title)
        assertEquals(today + 6_000_000, totals[0].lastPlayedAtMs)
    }

    @Test
    fun `day buckets split a session over midnight in proportion`() {
        // 22:00 yesterday to 02:00 today, 2 h active: half of the span on each day.
        val start = today - 2 * 3_600_000L
        val end = today + 2 * 3_600_000L
        val totals = PlayTimeStatsCalculator.localDayTotals(listOf(closed("x", "A", start, end, 7_200_000L)), days)
        assertEquals(3_600_000L, totals.last())
        assertEquals(3_600_000L, totals[totals.size - 2])
        assertEquals(7_200_000L, totals.sum())
    }

    @Test
    fun `day buckets ignore sessions outside the chart`() {
        val old = PlayTimeDays.addDays(days.first(), -3)
        val totals = PlayTimeStatsCalculator.localDayTotals(
            listOf(closed("old", "A", old, old + 1_000_000L, 1_000_000L), closed("y", "B", yesterday + 10, yesterday + 600_010, 600_000L)),
            days
        )
        assertEquals(600_000L, totals.sum())
        assertEquals(600_000L, totals[totals.size - 2])
    }

    @Test
    fun `cloud totals add only unflushed time`() {
        val cloud = listOf(cloudGame("SLUS-20946", 3_600_000L, 4), cloudGame("SLES-50000", 1_000_000L, 1))
        // Pending: another 30 min of SLUS-20946 (one new session), plus a game the cloud has not seen.
        val unflushed = listOf(
            delta("SLUS-20946", "/g/a.iso", 1_800_000L),
            delta(null, "/g/homebrew.elf", 120_000L, title = "Homebrew")
        )
        val merged = PlayTimeStatsCalculator.mergeCloudGameTotals(cloud, unflushed)

        val a = merged.first { it.gameKey == "SLUS-20946" }
        assertEquals(5_400_000L, a.totalMs)
        assertEquals(5, a.sessionCount)
        assertEquals("Cloud SLUS-20946", a.title)
        assertEquals(1_000_000L, merged.first { it.gameKey == "SLES-50000" }.totalMs)
        val homebrew = merged.first { it.gameKey == profilePlayTimeGameKey(null, "/g/homebrew.elf") }
        assertEquals(120_000L, homebrew.totalMs)
        assertEquals("Homebrew", homebrew.title)
        assertEquals(3_600_000L + 1_000_000L + 1_800_000L + 120_000L, merged.sumOf { it.totalMs })
    }

    @Test
    fun `cloud totals without unflushed time equal the profile`() {
        val cloud = listOf(cloudGame("SLUS-20946", 3_600_000L, 4))
        val merged = PlayTimeStatsCalculator.mergeCloudGameTotals(cloud, emptyList())
        assertEquals(3_600_000L, merged.single().totalMs)
        assertEquals(4, merged.single().sessionCount)
    }

    @Test
    fun `unflushed entries the profile write would reject are not added`() {
        val rejected = listOf(
            delta("X", "", 60_000L),
            delta("Y", "/g/y.iso", 0L),
            delta(null, "/g/bios", 60_000L, title = "PlayStation 2 BIOS"),
            delta(null, "/data/autotest-elf/test.elf", 60_000L)
        )
        assertTrue(PlayTimeStatsCalculator.mergeCloudGameTotals(emptyList(), rejected).isEmpty())
        assertEquals(0L, PlayTimeStatsCalculator.mergeCloudDayTotals(emptyList(), rejected, days).sum())
    }

    @Test
    fun `cloud day chart adds unflushed time on its last-played day`() {
        val activity = listOf(
            PlayerActivityDay(PlayTimeDays.dayKey(yesterday), 1_200_000L, 2, listOf("A")),
            PlayerActivityDay(PlayTimeDays.dayKey(today), 600_000L, 1, listOf("A")),
            PlayerActivityDay("2001-01-01", 9_999_999L, 9, listOf("A"))
        )
        val totals = PlayTimeStatsCalculator.mergeCloudDayTotals(
            activity,
            listOf(delta("A", "/g/a.iso", 300_000L, at = today + 3_600_000L)),
            days
        )
        assertEquals(900_000L, totals.last())
        assertEquals(1_200_000L, totals[totals.size - 2])
        assertEquals(2_100_000L, totals.sum())
    }

    @Test
    fun `signed out shows the local log`() {
        val sessions = listOf(closed("1", "A", today + 10, today + 600_010, 600_000L))
        val resolved = resolvePlayTime(sessions, cloud = null, dayStarts = days)
        assertEquals(PlayTimeSource.Device, resolved.source)
        assertEquals(600_000L, resolved.games.single().totalMs)
        assertEquals(600_000L, resolved.dayTotals.last())
    }

    @Test
    fun `unreadable profile falls back to the local log`() {
        val sessions = listOf(closed("1", "A", today + 10, today + 600_010, 600_000L))
        val offline = PlayTimeCloudData(games = null, activity = null, unflushed = listOf(delta("A", "/g/a.iso", 600_000L)))
        val resolved = resolvePlayTime(sessions, offline, days)
        assertEquals(PlayTimeSource.DeviceFallback, resolved.source)
        // Local sessions already hold the unflushed time; it is not added again.
        assertEquals(600_000L, resolved.games.single().totalMs)
    }

    @Test
    fun `signed in uses the profile, with a local day chart when activity is unreadable`() {
        val sessions = listOf(closed("1", "A", today + 10, today + 600_010, 600_000L))
        val cloud = PlayTimeCloudData(games = listOf(cloudGame("A", 7_200_000L, 6)), activity = null, unflushed = emptyList())
        val resolved = resolvePlayTime(sessions, cloud, days)
        assertEquals(PlayTimeSource.Profile, resolved.source)
        assertEquals(7_200_000L, resolved.games.single().totalMs)
        assertEquals(600_000L, resolved.dayTotals.last())
    }

    @Test
    fun `fresh install signed in shows cloud totals with no local sessions`() {
        val cloud = PlayTimeCloudData(
            games = listOf(cloudGame("A", 7_200_000L, 6)),
            activity = listOf(PlayerActivityDay(PlayTimeDays.dayKey(yesterday), 3_600_000L, 1, listOf("A"))),
            unflushed = emptyList()
        )
        val resolved = resolvePlayTime(emptyList(), cloud, days)
        assertEquals(PlayTimeSource.Profile, resolved.source)
        assertEquals(7_200_000L, resolved.games.single().totalMs)
        assertEquals(3_600_000L, resolved.dayTotals[resolved.dayTotals.size - 2])
    }
}
