// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.playtime

import android.app.Application
import android.util.Log
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.GameItem
import com.sbro.emucorex.data.GameLibraryCacheRepository
import com.sbro.emucorex.data.PlayTimeDays
import com.sbro.emucorex.data.PlayTimeGameTotals
import com.sbro.emucorex.data.PlayTimeRepository
import com.sbro.emucorex.data.PlayTimeSession
import com.sbro.emucorex.data.PlayTimeCloudData
import com.sbro.emucorex.data.PlayTimeSource
import com.sbro.emucorex.data.resolvePlayTime
import com.sbro.emucorex.data.mergeSessionLogs
import com.sbro.emucorex.data.PlayTimeSyncCacheRepository
import com.sbro.emucorex.data.PlayerProfileRepository
import com.sbro.emucorex.data.profilePlayTimeGameKey
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

data class PlayTimeGameEntry(
    val gameKey: String,
    val title: String,
    val serial: String?,
    val coverArtPath: String?,
    val totalMs: Long,
    val sessionCount: Int,
    val lastPlayedAtMs: Long?
)

data class PlayTimeDayEntry(val dayStartMs: Long, val totalMs: Long)

data class PlayTimeUiState(
    val isLoading: Boolean = true,
    val isRefreshing: Boolean = false,
    val source: PlayTimeSource = PlayTimeSource.Device,
    val games: List<PlayTimeGameEntry> = emptyList(),
    val days: List<PlayTimeDayEntry> = emptyList(),
    val sessions: List<PlayTimeSession> = emptyList(),
    /** True when the log includes sessions kept in the profile, not only this device's. */
    val hasProfileSessions: Boolean = false,
    val selectedGameKey: String? = null
) {
    val selectedGame: PlayTimeGameEntry?
        get() = selectedGameKey?.let { key -> games.firstOrNull { it.gameKey == key } }

    val visibleSessions: List<PlayTimeSession>
        get() = selectedGameKey?.let { key -> sessions.filter { it.gameKey == key } } ?: sessions

    val totalMs: Long
        get() = selectedGame?.totalMs ?: games.sumOf { it.totalMs }

    val sessionCount: Int
        get() = selectedGame?.sessionCount ?: games.sumOf { it.sessionCount }

    val gamesPlayed: Int
        get() = games.count { it.totalMs > 0L }

    val hasAnyPlayTime: Boolean
        get() = games.any { it.totalMs > 0L }
}

/** Library identity the screen was opened for (the per-game entry of the library menu). */
data class PlayTimeFocus(val gamePath: String, val serial: String?, val title: String?)

class PlayTimeViewModel(application: Application) : AndroidViewModel(application) {
    private val sessionRepository = PlayTimeRepository(application)
    private val profileRepository = PlayerProfileRepository(application)
    private val syncCacheRepository = PlayTimeSyncCacheRepository(application)
    private val libraryCacheRepository = GameLibraryCacheRepository(application)
    private val preferences = AppPreferences(application)

    private val _uiState = MutableStateFlow(PlayTimeUiState())
    val uiState: StateFlow<PlayTimeUiState> = _uiState.asStateFlow()

    private var focus: PlayTimeFocus? = null
    private var opened = false
    private var loadJob: Job? = null

    /** Loads once per focus; recomposition and rotation keep the current selection. */
    fun open(focus: PlayTimeFocus?) {
        if (opened && this.focus == focus) return
        opened = true
        this.focus = focus
        load(initial = true)
    }

    fun refresh() = load(initial = false)

    fun selectGame(gameKey: String?) {
        _uiState.update { it.copy(selectedGameKey = gameKey) }
    }

    private fun load(initial: Boolean) {
        loadJob?.cancel()
        _uiState.update { if (initial && it.games.isEmpty()) it.copy(isLoading = true) else it.copy(isRefreshing = true) }
        loadJob = viewModelScope.launch(Dispatchers.IO) {
            val now = System.currentTimeMillis()
            val dayStarts = PlayTimeDays.lastDays(now, CHART_DAYS)
            val deviceSessions = runCatching { sessionRepository.loadSessions() }.getOrDefault(emptyList())
            val library = loadLibrary()
            val cloud = if (profileRepository.hasSignedInUser()) loadCloud() else null
            val sessions = mergeSessionLogs(deviceSessions, cloud?.sessions.orEmpty())

            val resolved = resolvePlayTime(sessions, cloud, dayStarts)
            val source = resolved.source
            val totals = resolved.games
            val dayTotals = resolved.dayTotals

            val focusKey = focus?.let { profilePlayTimeGameKey(it.serial?.takeIf(String::isNotBlank), it.gamePath) }
            val games = buildGameEntries(totals, library, focusKey)
            val previous = _uiState.value
            val selected = when {
                initial -> focusKey
                previous.selectedGameKey != null && games.any { it.gameKey == previous.selectedGameKey } -> previous.selectedGameKey
                else -> focusKey
            }
            _uiState.value = PlayTimeUiState(
                isLoading = false,
                isRefreshing = false,
                source = source,
                games = games,
                days = dayStarts.mapIndexed { index, start -> PlayTimeDayEntry(start, dayTotals.getOrElse(index) { 0L }) },
                sessions = sessions,
                hasProfileSessions = cloud?.sessions?.isNotEmpty() == true,
                selectedGameKey = selected
            )
        }
    }

    private fun buildGameEntries(
        totals: List<PlayTimeGameTotals>,
        library: Map<String, GameItem>,
        focusKey: String?
    ): List<PlayTimeGameEntry> {
        val entries = totals.map { total ->
            val installed = library[total.gameKey]
            PlayTimeGameEntry(
                gameKey = total.gameKey,
                title = installed?.title?.takeIf { it.isNotBlank() } ?: total.title,
                serial = total.serial ?: installed?.serial,
                coverArtPath = installed?.coverArtPath ?: total.coverArtPath,
                totalMs = total.totalMs,
                sessionCount = total.sessionCount,
                lastPlayedAtMs = total.lastPlayedAtMs
            )
        }
        if (focusKey == null || entries.any { it.gameKey == focusKey }) return entries
        // A library game that was never played still gets its own (empty) entry when opened from it.
        val installed = library[focusKey]
        val focused = focus ?: return entries
        return entries + PlayTimeGameEntry(
            gameKey = focusKey,
            title = installed?.title ?: focused.title?.takeIf { it.isNotBlank() }
                ?: focused.gamePath.substringAfterLast('/').substringBeforeLast('.'),
            serial = installed?.serial ?: focused.serial,
            coverArtPath = installed?.coverArtPath,
            totalMs = 0L,
            sessionCount = 0,
            lastPlayedAtMs = null
        )
    }

    private suspend fun loadLibrary(): Map<String, GameItem> = runCatching {
        val roots = preferences.gamePaths.first()
        if (roots.isEmpty()) return@runCatching emptyMap()
        val preferEnglish = preferences.preferEnglishGameTitles.first()
        libraryCacheRepository
            .loadSnapshot(GameLibraryCacheRepository.libraryKey(roots), preferEnglish)
            .games
            .associateBy { game -> profilePlayTimeGameKey(game.serial?.takeIf(String::isNotBlank), game.path) }
    }.getOrDefault(emptyMap())

    /**
     * One read of the profile (Firestore serves its local cache when offline) and of the recent
     * activity documents. A null part means it could not be read.
     */
    private suspend fun loadCloud(): PlayTimeCloudData {
        val uid = runCatching { profileRepository.observeAuthState().first()?.uid }.getOrNull()
        var profileSessions = emptyList<PlayTimeSession>()
        val games = uid?.let {
            readOrNull("profile") {
                // A profile document that does not exist yet simply has no games.
                withTimeoutOrNull(CLOUD_TIMEOUT_MS) {
                    val profile = profileRepository.observeProfile(it).first()
                    profileSessions = profile?.recentSessions.orEmpty()
                    profile?.games ?: emptyList()
                }
            }
        }
        val activity = if (games != null) {
            readOrNull("activity") {
                withTimeoutOrNull(CLOUD_TIMEOUT_MS) { profileRepository.loadPlayerActivity(ACTIVITY_DOCS) }
            }
        } else {
            null
        }
        val unflushed = runCatching { syncCacheRepository.snapshotUnflushed() }.getOrDefault(emptyList())
        return PlayTimeCloudData(games, activity, unflushed, profileSessions)
    }

    private suspend fun <T> readOrNull(what: String, block: suspend () -> T?): T? = try {
        block()
    } catch (cancelled: CancellationException) {
        throw cancelled
    } catch (error: Exception) {
        Log.w(TAG, "Play-time $what read failed; showing device data", error)
        null
    }

    companion object {
        private const val TAG = "PlayTimeViewModel"
        const val CHART_DAYS = 14
        private const val ACTIVITY_DOCS = 16L
        private const val CLOUD_TIMEOUT_MS = 8_000L
    }
}
