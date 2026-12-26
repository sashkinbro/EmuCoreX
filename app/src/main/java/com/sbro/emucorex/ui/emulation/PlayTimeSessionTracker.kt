// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import android.util.Log
import com.sbro.emucorex.data.PlayTimeRepository
import com.sbro.emucorex.data.PlayTimeSession
import com.sbro.emucorex.data.PlayTimeWrites
import com.sbro.emucorex.data.profilePlayTimeGameKey
import kotlinx.coroutines.launch
import java.util.UUID

/**
 * Feeds the local play-time log from the emulation lifecycle. The caller passes the active play time
 * it already counts (paused, menu and background time excluded); every write is queued on the
 * ordered [PlayTimeWrites] scope, so nothing here touches the disk on the calling thread.
 */
internal class PlayTimeSessionTracker(
    private val repository: PlayTimeRepository,
    /** Runs on the write scope after a session is closed, with the session as stored. */
    private val onFinished: (suspend (PlayTimeSession) -> Unit)? = null
) {
    private var sessionId: String? = null
    private var lastWrittenActiveMs = 0L

    @Synchronized
    fun begin(
        gamePath: String,
        serial: String?,
        title: String,
        coverArtPath: String?,
        startedAt: Long = System.currentTimeMillis()
    ) {
        val gameKey = profilePlayTimeGameKey(serial?.takeIf { it.isNotBlank() }, gamePath)
        val session = PlayTimeSession(
            id = "${gameKey}_${startedAt}_${UUID.randomUUID()}",
            gameKey = gameKey,
            title = title.ifBlank { gamePath.substringAfterLast('/').substringBeforeLast('.') },
            serial = serial?.takeIf { it.isNotBlank() },
            gamePath = gamePath,
            coverArtPath = coverArtPath,
            startedAt = startedAt
        )
        sessionId = session.id
        lastWrittenActiveMs = 0L
        write { startSession(session) }
    }

    /** Called every active second; persists at most once per [HEARTBEAT_INTERVAL_MS] of play. */
    @Synchronized
    fun onActiveTick(activeMs: Long) {
        if (sessionId == null || activeMs - lastWrittenActiveMs < HEARTBEAT_INTERVAL_MS) return
        persistLocked(activeMs)
    }

    /** Persists the current active time now, e.g. before the app goes to the background. */
    @Synchronized
    fun flush(activeMs: Long) {
        if (sessionId == null || activeMs <= lastWrittenActiveMs) return
        persistLocked(activeMs)
    }

    @Synchronized
    fun finish(activeMs: Long) {
        val id = sessionId ?: return
        sessionId = null
        lastWrittenActiveMs = 0L
        val endedAt = System.currentTimeMillis()
        val callback = onFinished
        PlayTimeWrites.scope.launch {
            val finished = runCatching {
                repository.finishSession(id, activeMs, endedAt)
                repository.loadSessions().firstOrNull { it.id == id && !it.isOpen }
            }.onFailure { error -> Log.w(TAG, "Play-time log write failed", error) }.getOrNull()
            if (finished != null && callback != null) {
                runCatching { callback(finished) }
                    .onFailure { error -> Log.w(TAG, "Play-time session sync failed", error) }
            }
        }
    }

    private fun persistLocked(activeMs: Long) {
        val id = sessionId ?: return
        lastWrittenActiveMs = activeMs
        val seenAt = System.currentTimeMillis()
        write { heartbeat(id, activeMs, seenAt) }
    }

    private fun write(action: PlayTimeRepository.() -> Unit) {
        PlayTimeWrites.scope.launch {
            runCatching { repository.action() }
                .onFailure { error -> Log.w(TAG, "Play-time log write failed", error) }
        }
    }

    companion object {
        private const val TAG = "PlayTimeSession"
        const val HEARTBEAT_INTERVAL_MS = 60_000L
    }
}
