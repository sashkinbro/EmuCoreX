// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.SupervisorJob
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import kotlin.math.max

/**
 * One play session of the local play-time log (play_time.json).
 *
 * [durationMs] is active play time: it does not grow while the game is paused, the in-game menu is
 * open or the app is in the background, the same time the in-game play-time badge and the profile
 * count. An open session ([endedAt] == null) holds the value of its last heartbeat, so a session cut
 * short by process death is recovered with the time that was confirmed alive.
 */
data class PlayTimeSession(
    val id: String,
    val gameKey: String,
    val title: String,
    val serial: String? = null,
    val gamePath: String? = null,
    val coverArtPath: String? = null,
    val startedAt: Long,
    val endedAt: Long? = null,
    val durationMs: Long = 0L,
    val lastSeenAt: Long = startedAt
) {
    val isOpen: Boolean get() = endedAt == null

    /** Wall-clock end of the session, used to spread its time over calendar days. */
    val spanEndMs: Long get() = max(startedAt, endedAt ?: lastSeenAt)
}

/** Pure transitions of the session log; every function returns null when nothing changed. */
internal object PlayTimeSessionLog {

    /** Opens [session]. A session still open from an earlier run is closed at its last heartbeat. */
    fun start(sessions: List<PlayTimeSession>, session: PlayTimeSession): List<PlayTimeSession>? {
        if (session.gameKey.isBlank() || sessions.any { it.id == session.id }) return null
        return closeOpen(sessions) { true } + session.copy(endedAt = null, lastSeenAt = max(session.lastSeenAt, session.startedAt))
    }

    /** Records that [id] is alive with [activeMs] of play. Time never moves backwards. */
    fun heartbeat(sessions: List<PlayTimeSession>, id: String, activeMs: Long, seenAt: Long): List<PlayTimeSession>? {
        var changed = false
        val updated = sessions.map { session ->
            if (session.id == id && session.isOpen) {
                val nextDuration = max(session.durationMs, activeMs.coerceAtLeast(0L))
                val nextSeen = max(session.lastSeenAt, seenAt)
                if (nextDuration != session.durationMs || nextSeen != session.lastSeenAt) {
                    changed = true
                    session.copy(durationMs = nextDuration, lastSeenAt = nextSeen)
                } else {
                    session
                }
            } else {
                session
            }
        }
        return if (changed) updated else null
    }

    /** Closes [id] with its final active time. A session without any active play is dropped. */
    fun finish(sessions: List<PlayTimeSession>, id: String, activeMs: Long, endedAt: Long): List<PlayTimeSession>? {
        val target = sessions.firstOrNull { it.id == id && it.isOpen } ?: return null
        val duration = max(target.durationMs, activeMs.coerceAtLeast(0L))
        if (duration <= 0L) return sessions.filterNot { it.id == id }
        val end = max(endedAt, target.startedAt)
        return sessions.map { session ->
            if (session.id == id) session.copy(endedAt = end, durationMs = duration, lastSeenAt = max(session.lastSeenAt, end)) else session
        }
    }

    /** Closes sessions a dead process left open, if they started before [startedBefore]. */
    fun recoverOpen(sessions: List<PlayTimeSession>, startedBefore: Long): List<PlayTimeSession>? {
        if (sessions.none { it.isOpen && it.startedAt < startedBefore }) return null
        return closeOpen(sessions) { it.startedAt < startedBefore }
    }

    private fun closeOpen(
        sessions: List<PlayTimeSession>,
        predicate: (PlayTimeSession) -> Boolean
    ): List<PlayTimeSession> = sessions.mapNotNull { session ->
        when {
            !session.isOpen || !predicate(session) -> session
            session.durationMs <= 0L -> null
            else -> session.copy(endedAt = session.spanEndMs)
        }
    }

    fun encode(sessions: List<PlayTimeSession>): String {
        val array = JSONArray()
        sessions.sortedBy { it.startedAt }.forEach { session ->
            array.put(
                JSONObject()
                    .put("id", session.id)
                    .put("gameKey", session.gameKey)
                    .put("title", session.title)
                    .put("serial", session.serial.orEmpty())
                    .put("path", session.gamePath.orEmpty())
                    .put("cover", session.coverArtPath.orEmpty())
                    .put("startedAt", session.startedAt)
                    .put("endedAt", session.endedAt ?: JSONObject.NULL)
                    .put("durationMs", session.durationMs)
                    .put("lastSeenAt", session.lastSeenAt)
            )
        }
        return JSONObject().put("version", 1).put("sessions", array).toString()
    }

    fun decode(raw: String): List<PlayTimeSession> {
        if (raw.isBlank()) return emptyList()
        return runCatching {
            val array = JSONObject(raw).optJSONArray("sessions") ?: JSONArray()
            buildList {
                for (index in 0 until array.length()) {
                    val item = array.optJSONObject(index) ?: continue
                    val gameKey = item.optString("gameKey").trim()
                    val startedAt = item.optLong("startedAt", 0L)
                    if (gameKey.isBlank() || startedAt <= 0L) continue
                    val endedAt = if (item.has("endedAt") && !item.isNull("endedAt")) item.optLong("endedAt") else null
                    add(
                        PlayTimeSession(
                            id = item.optString("id").ifBlank { "${gameKey}_$startedAt" },
                            gameKey = gameKey,
                            title = item.optString("title").ifBlank { gameKey },
                            serial = item.optString("serial").takeIf { it.isNotBlank() },
                            gamePath = item.optString("path").takeIf { it.isNotBlank() },
                            coverArtPath = item.optString("cover").takeIf { it.isNotBlank() },
                            startedAt = startedAt,
                            endedAt = endedAt?.coerceAtLeast(startedAt),
                            durationMs = item.optLong("durationMs", 0L).coerceAtLeast(0L),
                            lastSeenAt = item.optLong("lastSeenAt", startedAt).coerceAtLeast(startedAt)
                        )
                    )
                }
            }
        }.getOrDefault(emptyList())
    }
}

/** File-backed session log. Calls block on disk I/O: use them off the main thread. */
class PlayTimeRepository(context: Context) {

    private val file = File(context.applicationContext.filesDir, FILE_NAME)

    fun loadSessions(): List<PlayTimeSession> = synchronized(LOCK) { readLocked() }

    fun startSession(session: PlayTimeSession) = mutate { PlayTimeSessionLog.start(it, session) }

    fun heartbeat(id: String, activeMs: Long, seenAt: Long = System.currentTimeMillis()) =
        mutate { PlayTimeSessionLog.heartbeat(it, id, activeMs, seenAt) }

    fun finishSession(id: String, activeMs: Long, endedAt: Long = System.currentTimeMillis()) =
        mutate { PlayTimeSessionLog.finish(it, id, activeMs, endedAt) }

    fun recoverOpenSessions(startedBefore: Long) = mutate { PlayTimeSessionLog.recoverOpen(it, startedBefore) }

    private inline fun mutate(transition: (List<PlayTimeSession>) -> List<PlayTimeSession>?) {
        synchronized(LOCK) {
            val next = transition(readLocked()) ?: return
            file.parentFile?.mkdirs()
            file.replaceAtomically { output -> output.write(PlayTimeSessionLog.encode(next).toByteArray()) }
        }
    }

    private fun readLocked(): List<PlayTimeSession> {
        if (!file.isFile) return emptyList()
        return PlayTimeSessionLog.decode(runCatching { file.readText() }.getOrDefault(""))
    }

    companion object {
        const val FILE_NAME = "play_time.json"
        private val LOCK = Any()
    }
}

/**
 * Process-wide, strictly ordered writer for the session log: start, heartbeats and finish of one
 * session are applied in the order they were issued, never on the main thread, and outlive the
 * emulation ViewModel.
 */
internal object PlayTimeWrites {
    @OptIn(ExperimentalCoroutinesApi::class)
    val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO.limitedParallelism(1))
}
