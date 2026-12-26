// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale
import kotlin.math.max
import kotlin.math.min

/** Play time of one game, from the local log or from the player profile. */
data class PlayTimeGameTotals(
    val gameKey: String,
    val title: String,
    val serial: String?,
    val gamePath: String?,
    val coverArtPath: String?,
    val totalMs: Long,
    val sessionCount: Int,
    val lastPlayedAtMs: Long?
)

/** Calendar math in the device time zone, matching the profile's yyyy-MM-dd activity documents. */
internal object PlayTimeDays {
    fun startOfDay(timeMs: Long): Long = Calendar.getInstance().apply {
        timeInMillis = timeMs
        set(Calendar.HOUR_OF_DAY, 0)
        set(Calendar.MINUTE, 0)
        set(Calendar.SECOND, 0)
        set(Calendar.MILLISECOND, 0)
    }.timeInMillis

    /** Calendar arithmetic: a day is 23 or 25 hours long where the clocks change. */
    fun addDays(dayStartMs: Long, days: Int): Long = Calendar.getInstance().apply {
        timeInMillis = dayStartMs
        add(Calendar.DAY_OF_MONTH, days)
    }.timeInMillis

    /** The [count] day starts ending with the day of [nowMs], oldest first. */
    fun lastDays(nowMs: Long, count: Int): List<Long> {
        val today = startOfDay(nowMs)
        return (count - 1 downTo 0).map { addDays(today, -it) }
    }

    fun dayKey(timeMs: Long): String = SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date(timeMs))
}

internal object PlayTimeStatsCalculator {
    private const val BIOS_TITLE = "PlayStation 2 BIOS"

    /** Per-game totals of the local session log, most played first. */
    fun localGameTotals(sessions: List<PlayTimeSession>): List<PlayTimeGameTotals> =
        sessions
            .filter { it.durationMs > 0L }
            .groupBy { it.gameKey }
            .map { (gameKey, gameSessions) ->
                val latest = gameSessions.maxBy { it.startedAt }
                PlayTimeGameTotals(
                    gameKey = gameKey,
                    title = latest.title,
                    serial = gameSessions.firstNotNullOfOrNull { it.serial },
                    gamePath = latest.gamePath ?: gameSessions.firstNotNullOfOrNull { it.gamePath },
                    coverArtPath = gameSessions.sortedByDescending { it.startedAt }.firstNotNullOfOrNull { it.coverArtPath },
                    totalMs = gameSessions.sumOf { it.durationMs },
                    sessionCount = gameSessions.size,
                    lastPlayedAtMs = gameSessions.maxOf { it.spanEndMs }
                )
            }
            .sortedWith(compareByDescending<PlayTimeGameTotals> { it.totalMs }.thenBy { it.title.lowercase() })

    /**
     * Active time per day for [dayStarts]. A session's active time is spread over the days its
     * wall-clock span touches, in proportion to the overlap.
     */
    fun localDayTotals(sessions: List<PlayTimeSession>, dayStarts: List<Long>): List<Long> {
        if (dayStarts.isEmpty()) return emptyList()
        val totals = LongArray(dayStarts.size)
        val dayEnds = dayStarts.map { PlayTimeDays.addDays(it, 1) }
        sessions.filter { it.durationMs > 0L }.forEach { session ->
            val start = session.startedAt
            val end = session.spanEndMs
            val span = end - start
            if (span <= 0L) {
                val index = dayStarts.indices.firstOrNull { start >= dayStarts[it] && start < dayEnds[it] }
                if (index != null) totals[index] += session.durationMs
                return@forEach
            }
            dayStarts.indices.forEach { index ->
                val overlap = min(end, dayEnds[index]) - max(start, dayStarts[index])
                if (overlap > 0L) {
                    totals[index] += (session.durationMs.toDouble() * overlap / span).toLong()
                }
            }
        }
        return totals.toList()
    }

    /** Entries the profile write would accept; the same filter recordPlayTimeBatch applies. */
    fun uploadableEntries(entries: List<PlayerPlayTimeDelta>): List<PlayerPlayTimeDelta> =
        entries.filter { entry ->
            !entry.gamePath.isNullOrBlank() &&
                entry.durationMs > 0L &&
                !entry.title.equals(BIOS_TITLE, ignoreCase = true) &&
                !isAutotestPlayTimeEntry(entry)
        }

    /**
     * Profile per-game totals plus the play time that has not reached the cloud yet. [unflushed]
     * holds only pending and in-flight entries; anything flushed is already inside [cloudGames], so
     * every millisecond is counted once.
     */
    fun mergeCloudGameTotals(
        cloudGames: List<PlayerGamePlayStat>,
        unflushed: List<PlayerPlayTimeDelta>
    ): List<PlayTimeGameTotals> {
        val merged = LinkedHashMap<String, PlayTimeGameTotals>()
        cloudGames.forEach { game ->
            merged[game.gameKey] = PlayTimeGameTotals(
                gameKey = game.gameKey,
                title = game.title,
                serial = game.serial,
                gamePath = null,
                coverArtPath = game.coverArtPath,
                totalMs = game.totalPlayTimeMs.coerceAtLeast(0L),
                sessionCount = game.sessions.coerceAtLeast(0),
                lastPlayedAtMs = game.lastPlayedAtMs
            )
        }
        uploadableEntries(unflushed).forEach { entry ->
            val key = profilePlayTimeGameKey(entry.serial, entry.gamePath.orEmpty())
            val existing = merged[key]
            merged[key] = if (existing == null) {
                PlayTimeGameTotals(
                    gameKey = key,
                    title = entry.title.ifBlank { entry.gamePath.orEmpty().substringAfterLast('/').substringBeforeLast('.') },
                    serial = entry.serial,
                    gamePath = entry.gamePath,
                    coverArtPath = entry.coverArtPath,
                    totalMs = entry.durationMs,
                    sessionCount = entry.sessionCount.toInt(),
                    lastPlayedAtMs = entry.lastPlayedAtMs.takeIf { it > 0L }
                )
            } else {
                existing.copy(
                    serial = existing.serial ?: entry.serial,
                    gamePath = existing.gamePath ?: entry.gamePath,
                    coverArtPath = existing.coverArtPath ?: entry.coverArtPath,
                    totalMs = existing.totalMs + entry.durationMs,
                    sessionCount = existing.sessionCount + entry.sessionCount.toInt(),
                    lastPlayedAtMs = maxOf(existing.lastPlayedAtMs ?: 0L, entry.lastPlayedAtMs).takeIf { it > 0L }
                )
            }
        }
        return merged.values
            .filter { it.totalMs > 0L }
            .sortedWith(compareByDescending<PlayTimeGameTotals> { it.totalMs }.thenBy { it.title.lowercase() })
    }

    /**
     * Profile activity per day plus unflushed entries, which the profile will book on the day of
     * their last play, exactly as recordPlayTimeBatch does.
     */
    fun mergeCloudDayTotals(
        activity: List<PlayerActivityDay>,
        unflushed: List<PlayerPlayTimeDelta>,
        dayStarts: List<Long>
    ): List<Long> {
        val byKey = HashMap<String, Long>()
        activity.forEach { day -> byKey[day.day] = (byKey[day.day] ?: 0L) + day.playTimeMs.coerceAtLeast(0L) }
        uploadableEntries(unflushed).forEach { entry ->
            val key = PlayTimeDays.dayKey(entry.lastPlayedAtMs)
            byKey[key] = (byKey[key] ?: 0L) + entry.durationMs
        }
        return dayStarts.map { byKey[PlayTimeDays.dayKey(it)] ?: 0L }
    }
}

/** Where the play-time totals come from. */
enum class PlayTimeSource {
    /** Signed out: the local session log of this device. */
    Device,
    /** Signed in: the player profile plus play time not uploaded yet. */
    Profile,
    /** Signed in, but the profile could not be read: the local log is shown instead. */
    DeviceFallback
}

/** What could be read for a signed-in player; a null part could not be read (offline, timeout). */
data class PlayTimeCloudData(
    val games: List<PlayerGamePlayStat>?,
    val activity: List<PlayerActivityDay>?,
    val unflushed: List<PlayerPlayTimeDelta>,
    /** Finished sessions kept in the profile, from every device the account played on. */
    val sessions: List<PlayTimeSession> = emptyList()
)

/** This device's log plus the profile's sessions, newest first; the same session is listed once. */
internal fun mergeSessionLogs(device: List<PlayTimeSession>, profile: List<PlayTimeSession>): List<PlayTimeSession> {
    val known = device.mapTo(HashSet()) { it.id }
    return (device + profile.filter { it.id !in known }).sortedByDescending { it.startedAt }
}

data class ResolvedPlayTime(
    val source: PlayTimeSource,
    val games: List<PlayTimeGameTotals>,
    val dayTotals: List<Long>
)

/**
 * Picks the data to show. Signed out ([cloud] == null) or with an unreadable profile, the local log
 * is the source; otherwise the profile plus unflushed play time. When only the activity documents
 * failed, the day chart falls back to the local log.
 */
internal fun resolvePlayTime(
    sessions: List<PlayTimeSession>,
    cloud: PlayTimeCloudData?,
    dayStarts: List<Long>
): ResolvedPlayTime {
    val cloudGames = cloud?.games
    if (cloud == null || cloudGames == null) {
        return ResolvedPlayTime(
            source = if (cloud == null) PlayTimeSource.Device else PlayTimeSource.DeviceFallback,
            games = PlayTimeStatsCalculator.localGameTotals(sessions),
            dayTotals = PlayTimeStatsCalculator.localDayTotals(sessions, dayStarts)
        )
    }
    return ResolvedPlayTime(
        source = PlayTimeSource.Profile,
        games = PlayTimeStatsCalculator.mergeCloudGameTotals(cloudGames, cloud.unflushed),
        dayTotals = cloud.activity
            ?.let { PlayTimeStatsCalculator.mergeCloudDayTotals(it, cloud.unflushed, dayStarts) }
            ?: PlayTimeStatsCalculator.localDayTotals(sessions, dayStarts)
    )
}
