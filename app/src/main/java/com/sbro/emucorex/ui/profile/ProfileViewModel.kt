// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.profile

import android.app.Activity
import android.app.Application
import android.util.Log
import com.google.firebase.firestore.DocumentSnapshot
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.sbro.emucorex.R
import com.sbro.emucorex.core.ProPurchaseManager
import com.sbro.emucorex.data.PlayerAccount
import com.sbro.emucorex.data.PlayerActivityDay
import com.sbro.emucorex.data.PlayerGamePlayStat
import com.sbro.emucorex.data.PlayerLeaderboardEntry
import com.sbro.emucorex.data.PlayerProfile
import com.sbro.emucorex.data.PlayerProfileRepository
import com.sbro.emucorex.data.PlayerRankInsights
import com.sbro.emucorex.data.PlayerDevice
import com.sbro.emucorex.data.ProfileDeviceRepository
import com.sbro.emucorex.data.CloudEmulatorProfile
import com.sbro.emucorex.data.CloudEmulatorSettingsRepository
import com.sbro.emucorex.data.EmuAchievementRepository
import com.sbro.emucorex.data.EmuAchievementState
import com.sbro.emucorex.data.GameDeviceStat
import com.sbro.emucorex.data.GameStatsRepository
import com.sbro.emucorex.data.GameTopPeriod
import com.sbro.emucorex.data.ProfileFeedEvent
import com.sbro.emucorex.data.ProfileFriendship
import com.sbro.emucorex.data.ProfileSocialRepository
import com.sbro.emucorex.data.TopGameStat
import com.sbro.emucorex.data.ps2.Ps2CatalogRepository
import kotlinx.coroutines.Job
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlin.time.Duration.Companion.milliseconds

enum class TopGamesSort {
    PlayTime,
    Players,
    Sessions,
    Recent
}

data class ProfileUiState(
    val account: PlayerAccount? = null,
    val profile: PlayerProfile? = null,
    val viewedProfile: PlayerProfile? = null,
    val games: List<PlayerGamePlayStat> = emptyList(),
    val topGames: List<TopGameStat> = emptyList(),
    val topGamesPeriod: GameTopPeriod = GameTopPeriod.AllTime,
    val topGamesSort: TopGamesSort = TopGamesSort.PlayTime,
    val topGamesQuery: String = "",
    val isTopGamesLoading: Boolean = false,
    val hasLoadedTopGames: Boolean = false,
    val topGamesUpdatedAtMs: Long = 0L,
    val topGamesTotalGames: Int = 0,
    val topGamesTotalPlayTimeMs: Long = 0L,
    val topGamesTotalPlayers: Int = 0,
    val deviceStatsGame: TopGameStat? = null,
    val deviceStats: List<GameDeviceStat> = emptyList(),
    val isDeviceStatsLoading: Boolean = false,
    val leaderboard: List<PlayerLeaderboardEntry> = emptyList(),
    val searchResults: List<PlayerLeaderboardEntry> = emptyList(),
    val leaderboardSearchQuery: String = "",
    val rankInsights: PlayerRankInsights? = null,
    val activity: List<PlayerActivityDay> = emptyList(),
    val devices: List<PlayerDevice> = emptyList(),
    val achievements: List<EmuAchievementState> = emptyList(),
    val cloudProfiles: List<CloudEmulatorProfile> = emptyList(),
    val friendships: List<ProfileFriendship> = emptyList(),
    val feed: List<ProfileFeedEvent> = emptyList(),
    val blockedUids: List<String> = emptyList(),
    val socialProfiles: Map<String, PlayerProfile> = emptyMap(),
    val isProUnlocked: Boolean = false,
    val isAuthLoading: Boolean = false,
    val isProfileLoading: Boolean = true,
    val isViewedProfileLoading: Boolean = false,
    val isViewedGamesLoadingMore: Boolean = false,
    val hasMoreViewedGames: Boolean = false,
    val isLeaderboardLoading: Boolean = false,
    val isLeaderboardLoadingMore: Boolean = false,
    val hasMoreLeaderboard: Boolean = true,
    val hasLoadedLeaderboard: Boolean = false,
    val isPlayerSearchLoading: Boolean = false,
    val isActivityLoading: Boolean = false,
    val hasLoadedActivity: Boolean = false,
    val hasAttemptedActivityLoad: Boolean = false,
    val isFeatureActionLoading: Boolean = false,
    val hasLoadedAchievements: Boolean = false,
    val messageKey: String? = null,
    val errorMessage: String? = null
)

class ProfileViewModel(application: Application) : AndroidViewModel(application) {

    private val repository = PlayerProfileRepository(application)
    private val proPurchaseManager = ProPurchaseManager.getInstance(application)
    private val catalogRepository = Ps2CatalogRepository(application)
    private val gameStatsRepository = GameStatsRepository(application)
    private val deviceRepository = ProfileDeviceRepository(application)
    private val cloudSettingsRepository = CloudEmulatorSettingsRepository(application)
    private val achievementRepository = EmuAchievementRepository(application)
    private val socialRepository = ProfileSocialRepository()
    private val _uiState = MutableStateFlow(ProfileUiState())
    val uiState: StateFlow<ProfileUiState> = _uiState.asStateFlow()

    private var profileJob: Job? = null
    private var lastDerivedRefreshAtMs = 0L
    private var viewedProfileJob: Job? = null
    private var topGamesJob: Job? = null
    private var searchJob: Job? = null
    private var rankJob: Job? = null
    private var devicesJob: Job? = null
    private var friendshipsJob: Job? = null
    private var feedJob: Job? = null
    private var achievementsJob: Job? = null
    private var blocksJob: Job? = null
    private var leaderboardCursor: DocumentSnapshot? = null
    private var viewedGamesCursor: DocumentSnapshot? = null

    init {
        viewModelScope.launch {
            repository.observeAuthState().collect { account ->
                profileJob?.cancel()
                viewedProfileJob?.cancel()
                topGamesJob?.cancel()
                searchJob?.cancel()
                rankJob?.cancel()
                devicesJob?.cancel()
                friendshipsJob?.cancel()
                feedJob?.cancel()
                achievementsJob?.cancel()
                blocksJob?.cancel()
                leaderboardCursor = null
                viewedGamesCursor = null
                _uiState.update {
                    it.copy(
                        account = account,
                        profile = null,
                        viewedProfile = null,
                        games = emptyList(),
                        topGames = emptyList(),
                        topGamesPeriod = GameTopPeriod.AllTime,
                        topGamesSort = TopGamesSort.PlayTime,
                        topGamesQuery = "",
                        isTopGamesLoading = false,
                        hasLoadedTopGames = false,
                        topGamesUpdatedAtMs = 0L,
                        topGamesTotalGames = 0,
                        topGamesTotalPlayTimeMs = 0L,
                        topGamesTotalPlayers = 0,
                        deviceStatsGame = null,
                        deviceStats = emptyList(),
                        isDeviceStatsLoading = false,
                        leaderboard = emptyList(),
                        searchResults = emptyList(),
                        leaderboardSearchQuery = "",
                        rankInsights = null,
                        activity = emptyList(),
                        devices = emptyList(),
                        achievements = emptyList(),
                        cloudProfiles = emptyList(),
                        friendships = emptyList(),
                        feed = emptyList(),
                        blockedUids = emptyList(),
                        socialProfiles = emptyMap(),
                        isProfileLoading = account != null,
                        isViewedProfileLoading = false,
                        hasLoadedLeaderboard = false,
                        hasMoreLeaderboard = true,
                        hasLoadedActivity = false,
                        hasAttemptedActivityLoad = false,
                        hasLoadedAchievements = false,
                        errorMessage = null
                    )
                }
                if (account != null) {
                    viewModelScope.launch {
                        // Profile bootstrap and device registration run at most once per app process per uid;
                        // each step is independent so one failure does not block the others.
                        if (bootstrappedUids.add(account.uid)) {
                            val profileOk = runCatching { repository.ensureCurrentUserProfile() }.isSuccess
                            val deviceOk = runCatching { deviceRepository.registerCurrentDevice() }.isSuccess
                            if (!profileOk || !deviceOk) bootstrappedUids.remove(account.uid)
                        }
                        val _ = runCatching {
                            val proState = proPurchaseManager.state.value
                            if (proState.isProUnlocked || proState.isPurchaseStatusVerified) {
                                repository.updateProMembership(proState.isProUnlocked)
                            }
                        }
                    }
                    observeProfile(account.uid)
                    observeProfileFeatures(account.uid)
                    refreshCloudProfiles()
                }
            }
        }
        viewModelScope.launch {
            proPurchaseManager.state.collect { proState ->
                _uiState.update { it.copy(isProUnlocked = proState.isProUnlocked) }
                if (proState.isPurchaseStatusVerified && _uiState.value.account != null) {
                    viewModelScope.launch {
                        val _ = runCatching { repository.updateProMembership(proState.isProUnlocked) }
                    }
                }
            }
        }
    }

    fun signIn(email: String, password: String) {
        runAuthAction {
            repository.signIn(email, password)
            "profile_signed_in"
        }
    }

    fun createAccount(email: String, password: String, displayName: String) {
        runAuthAction {
            repository.createAccount(email, password, displayName)
            "profile_account_created"
        }
    }

    fun signInWithGoogle(activity: Activity) {
        runAuthAction {
            repository.signInWithGoogle(activity)
            "profile_signed_in"
        }
    }

    fun sendPasswordReset(email: String) {
        runAuthAction {
            repository.sendPasswordReset(email)
            "profile_password_reset_sent"
        }
    }

    fun updateDisplayName(displayName: String) {
        runAuthAction {
            repository.updateDisplayName(displayName)
            "profile_name_updated"
        }
    }

    fun signOut() {
        viewedProfileJob?.cancel()
        repository.signOut()
        _uiState.update { it.copy(viewedProfile = null, isViewedProfileLoading = false, messageKey = "profile_signed_out", errorMessage = null) }
    }

    fun clearTransientMessages() {
        _uiState.update { it.copy(messageKey = null, errorMessage = null) }
    }

    fun onProfileTabSelected(tabName: String) {
        when (tabName) {
            "Achievements" -> if (!_uiState.value.hasLoadedAchievements) refreshAchievements()
            "Leaderboard" -> if (!_uiState.value.hasLoadedLeaderboard) refreshLeaderboard()
            "TopGames" -> if (!_uiState.value.hasLoadedTopGames) refreshTopGames()
            "Stats" -> if (!_uiState.value.hasLoadedActivity) loadActivity()
        }
    }

    fun refreshTopGames(forceRefresh: Boolean = false) {
        topGamesJob?.cancel()
        val period = _uiState.value.topGamesPeriod
        _uiState.update { it.copy(isTopGamesLoading = true, errorMessage = null) }
        topGamesJob = viewModelScope.launch {
            runCatching { gameStatsRepository.loadTopGames(period, forceRefresh = forceRefresh) }
                .onSuccess { snapshot ->
                    if (_uiState.value.topGamesPeriod == snapshot.period) {
                        _uiState.update {
                            it.copy(
                                topGames = snapshot.entries,
                                topGamesUpdatedAtMs = snapshot.updatedAtMs,
                                topGamesTotalGames = snapshot.totalGames,
                                topGamesTotalPlayTimeMs = snapshot.totalPlayTimeMs,
                                topGamesTotalPlayers = snapshot.totalPlayers,
                                isTopGamesLoading = false,
                                hasLoadedTopGames = true
                            )
                        }
                    }
                }
                .onFailure { error ->
                    Log.w("ProfileViewModel", "Top games load failed", error)
                    _uiState.update {
                        it.copy(
                            isTopGamesLoading = false,
                            hasLoadedTopGames = true,
                            errorMessage = getApplication<Application>().getString(R.string.profile_top_games_load_failed)
                        )
                    }
                }
        }
    }

    fun selectTopGamesPeriod(period: GameTopPeriod) {
        if (_uiState.value.topGamesPeriod == period) return
        _uiState.update {
            it.copy(
                topGamesPeriod = period,
                topGames = emptyList(),
                topGamesUpdatedAtMs = 0L,
                topGamesTotalGames = 0,
                topGamesTotalPlayTimeMs = 0L,
                topGamesTotalPlayers = 0,
                isTopGamesLoading = false,
                hasLoadedTopGames = false
            )
        }
        refreshTopGames()
    }

    fun updateTopGamesSort(sort: TopGamesSort) {
        _uiState.update { it.copy(topGamesSort = sort) }
    }

    fun updateTopGamesQuery(query: String) {
        _uiState.update { it.copy(topGamesQuery = query.take(48)) }
    }

    fun openTopGameDetails(game: TopGameStat, onOpen: (Long) -> Unit) {
        val knownCatalogId = game.igdbId
        if (knownCatalogId != null) {
            onOpen(knownCatalogId)
            return
        }
        viewModelScope.launch {
            val catalogId = withContext(Dispatchers.IO) {
                runCatching {
                    catalogRepository.findBestMatchId(serial = game.serial, title = game.title)
                }.getOrNull()
            }
            if (catalogId != null) {
                onOpen(catalogId)
            } else {
                _uiState.update {
                    it.copy(errorMessage = getApplication<Application>().getString(R.string.profile_catalog_game_not_found, game.title))
                }
            }
        }
    }

    fun openDeviceStats(game: TopGameStat) {
        _uiState.update {
            it.copy(
                deviceStatsGame = game,
                deviceStats = emptyList(),
                isDeviceStatsLoading = true,
                errorMessage = null
            )
        }
        viewModelScope.launch {
            runCatching {
                gameStatsRepository.loadDeviceStats(game.groupKeys.ifEmpty { listOf(game.key) })
            }
                .onSuccess { stats ->
                    _uiState.update { state ->
                        if (state.deviceStatsGame?.key == game.key) {
                            state.copy(deviceStats = stats, isDeviceStatsLoading = false)
                        } else {
                            state
                        }
                    }
                }
                .onFailure { error ->
                    Log.w("ProfileViewModel", "Device stats load failed", error)
                    _uiState.update { state ->
                        if (state.deviceStatsGame?.key == game.key) {
                            state.copy(
                                isDeviceStatsLoading = false,
                                errorMessage = getApplication<Application>()
                                    .getString(R.string.profile_game_devices_load_failed)
                            )
                        } else {
                            state
                        }
                    }
                }
        }
    }

    fun dismissDeviceStats() {
        _uiState.update {
            it.copy(
                deviceStatsGame = null,
                deviceStats = emptyList(),
                isDeviceStatsLoading = false
            )
        }
    }

    fun setDevicePublic(deviceId: String, visible: Boolean) = runFeatureAction(
        successKey = if (visible) "profile_device_public" else "profile_device_private"
    ) {
        deviceRepository.setPublic(deviceId, visible)
    }

    fun deleteDevice(deviceId: String) = runFeatureAction("profile_device_deleted") {
        deviceRepository.deleteDevice(deviceId)
    }

    fun refreshCloudProfiles() {
        if (_uiState.value.account == null) return
        viewModelScope.launch {
            runCatching { cloudSettingsRepository.loadProfiles() }
                .onSuccess { profiles -> _uiState.update { it.copy(cloudProfiles = profiles) } }
        }
    }

    fun saveCloudProfile(name: String, replaceProfileId: String? = null) = runFeatureAction("profile_cloud_saved") {
        cloudSettingsRepository.saveCurrent(name, replaceProfileId)
        _uiState.update { it.copy(cloudProfiles = cloudSettingsRepository.loadProfiles()) }
    }

    fun restoreCloudProfile(profileId: String) = runFeatureAction("profile_cloud_restored") {
        cloudSettingsRepository.restore(profileId)
    }

    fun deleteCloudProfile(profileId: String) = runFeatureAction("profile_cloud_deleted") {
        cloudSettingsRepository.delete(profileId)
        _uiState.update { it.copy(cloudProfiles = cloudSettingsRepository.loadProfiles()) }
    }

    fun sendFriendRequest(uid: String) = runFeatureAction("profile_friend_request_sent") {
        socialRepository.sendFriendRequest(uid)
    }

    fun acceptFriendRequest(friendshipId: String) = runFeatureAction("profile_friend_added") {
        socialRepository.acceptFriendRequest(friendshipId)
    }

    fun removeFriendship(friendshipId: String) = runFeatureAction("profile_friend_removed") {
        socialRepository.removeFriendship(friendshipId)
    }

    fun blockPlayer(uid: String) = runFeatureAction("profile_player_blocked") {
        socialRepository.block(uid)
        closeViewedProfile()
    }

    fun unblockPlayer(uid: String) = runFeatureAction("profile_player_unblocked") {
        socialRepository.unblock(uid)
    }

    fun refreshAchievements() {
        val profile = _uiState.value.profile ?: return
        achievementsJob?.cancel()
        achievementsJob = viewModelScope.launch {
            runCatching { achievementRepository.evaluate(profile) }
                .onSuccess { achievements ->
                    _uiState.update { it.copy(achievements = achievements, hasLoadedAchievements = true) }
                }
                .onFailure { error ->
                    _uiState.update { it.copy(errorMessage = error.localizedMessage ?: "Unable to load achievements.") }
                }
        }
    }

    fun refreshLeaderboard() {
        leaderboardCursor = null
        _uiState.update {
            it.copy(
                leaderboard = emptyList(),
                isLeaderboardLoading = true,
                isLeaderboardLoadingMore = false,
                hasMoreLeaderboard = true,
                hasLoadedLeaderboard = false,
                errorMessage = null
            )
        }
        loadLeaderboardPage(reset = true)
    }

    fun loadMoreLeaderboard() {
        val state = _uiState.value
        if (!state.hasMoreLeaderboard || state.isLeaderboardLoading || state.isLeaderboardLoadingMore) return
        _uiState.update { it.copy(isLeaderboardLoadingMore = true) }
        loadLeaderboardPage(reset = false)
    }

    private fun loadLeaderboardPage(reset: Boolean) {
        viewModelScope.launch {
            runCatching {
                repository.loadLeaderboardPage(
                    cursor = if (reset) null else leaderboardCursor,
                    rankOffset = if (reset) 0 else _uiState.value.leaderboard.size
                )
            }.onSuccess { page ->
                leaderboardCursor = page.cursor
                _uiState.update { state ->
                    state.copy(
                        leaderboard = if (reset) page.entries else (state.leaderboard + page.entries).distinctBy { it.uid },
                        isLeaderboardLoading = false,
                        isLeaderboardLoadingMore = false,
                        hasMoreLeaderboard = page.hasMore,
                        hasLoadedLeaderboard = true
                    )
                }
            }.onFailure { error ->
                _uiState.update {
                    it.copy(
                        isLeaderboardLoading = false,
                        isLeaderboardLoadingMore = false,
                        hasLoadedLeaderboard = true,
                        errorMessage = error.localizedMessage ?: "Unable to load leaderboard."
                    )
                }
            }
        }
    }

    fun updatePlayerSearch(query: String) {
        searchJob?.cancel()
        val trimmed = query.take(32)
        _uiState.update {
            it.copy(
                leaderboardSearchQuery = trimmed,
                searchResults = if (trimmed.length < 2) emptyList() else it.searchResults,
                isPlayerSearchLoading = trimmed.length >= 2
            )
        }
        if (trimmed.length < 2) return
        searchJob = viewModelScope.launch {
            delay(400.milliseconds)
            runCatching { repository.searchPlayers(trimmed) }
                .onSuccess { results ->
                    if (_uiState.value.leaderboardSearchQuery == trimmed) {
                        _uiState.update { it.copy(searchResults = results, isPlayerSearchLoading = false) }
                    }
                }
                .onFailure { error ->
                    if (_uiState.value.leaderboardSearchQuery == trimmed) {
                        _uiState.update {
                            it.copy(
                                searchResults = emptyList(),
                                isPlayerSearchLoading = false,
                                errorMessage = error.localizedMessage ?: "Unable to search players."
                            )
                        }
                    }
                }
        }
    }

    fun loadActivity() {
        if (_uiState.value.isActivityLoading) return
        _uiState.update { it.copy(isActivityLoading = true, hasAttemptedActivityLoad = true) }
        viewModelScope.launch {
            runCatching { repository.loadPlayerActivity() }
                .onSuccess { activity ->
                    _uiState.update {
                        it.copy(
                            activity = activity,
                            isActivityLoading = false,
                            hasLoadedActivity = true,
                            errorMessage = null
                        )
                    }
                }
                .onFailure {
                    _uiState.update {
                        it.copy(
                            isActivityLoading = false,
                            hasLoadedActivity = false,
                            errorMessage = getApplication<Application>().getString(R.string.profile_stats_load_failed)
                        )
                    }
                }
        }
    }

    fun updateProProfile(accent: String, favoriteGameKeys: List<String>) {
        if (!_uiState.value.isProUnlocked) return
        runAuthAction {
            repository.updateProProfile(accent, favoriteGameKeys)
            "profile_pro_updated"
        }
    }

    fun viewLeaderboardProfile(entry: PlayerLeaderboardEntry) {
        if (entry.uid == _uiState.value.account?.uid) {
            closeViewedProfile()
            return
        }
        val fallbackProfile = PlayerProfile(
            uid = entry.uid,
            email = null,
            displayName = entry.displayName,
            photoURL = entry.photoURL,
            totalPlayTimeMs = entry.totalPlayTimeMs,
            gamesPlayed = entry.gamesPlayed,
            lastPlayedTitle = entry.lastPlayedTitle,
            lastPlayedAtMs = null,
            games = emptyList(),
            playerTag = entry.playerTag,
            profileAccent = entry.profileAccent,
            isProMember = entry.isProMember
        )
        loadViewedProfile(entry.uid, fallbackProfile)
    }

    fun viewSocialProfile(uid: String) {
        val profile = _uiState.value.socialProfiles[uid] ?: return
        if (uid == _uiState.value.account?.uid) {
            closeViewedProfile()
            return
        }
        loadViewedProfile(uid, profile)
    }

    private fun loadViewedProfile(uid: String, fallbackProfile: PlayerProfile) {
        viewedProfileJob?.cancel()
        viewedGamesCursor = null
        _uiState.update { it.copy(viewedProfile = null, isViewedProfileLoading = true, errorMessage = null) }
        viewedProfileJob = viewModelScope.launch {
            runCatching { repository.loadPublicProfile(uid) }
                .onSuccess { page ->
                    viewedGamesCursor = page.cursor
                    _uiState.update {
                        it.copy(
                            viewedProfile = page.profile ?: fallbackProfile,
                            isViewedProfileLoading = false,
                            hasMoreViewedGames = page.profile != null && page.hasMoreGames
                        )
                    }
                }
                .onFailure {
                    _uiState.update {
                        it.copy(
                            viewedProfile = fallbackProfile,
                            isViewedProfileLoading = false,
                            hasMoreViewedGames = false
                        )
                    }
                }
        }
    }

    fun loadMoreViewedGames() {
        val profile = _uiState.value.viewedProfile ?: return
        if (!_uiState.value.hasMoreViewedGames || _uiState.value.isViewedGamesLoadingMore) return
        _uiState.update { it.copy(isViewedGamesLoadingMore = true) }
        viewedProfileJob = viewModelScope.launch {
            runCatching { repository.loadPublicGamesPage(profile.uid, viewedGamesCursor) }
                .onSuccess { page ->
                    viewedGamesCursor = page.cursor
                    _uiState.update { state ->
                        state.copy(
                            viewedProfile = state.viewedProfile?.copy(
                                games = (state.viewedProfile.games + page.games).distinctBy { it.gameKey }
                            ),
                            isViewedGamesLoadingMore = false,
                            hasMoreViewedGames = page.hasMore
                        )
                    }
                }
                .onFailure { error ->
                    _uiState.update {
                        it.copy(
                            isViewedGamesLoadingMore = false,
                            errorMessage = error.localizedMessage ?: "Unable to load more games."
                        )
                    }
                }
        }
    }

    fun closeViewedProfile() {
        viewedProfileJob?.cancel()
        viewedProfileJob = null
        viewedGamesCursor = null
        _uiState.update {
            it.copy(
                viewedProfile = null,
                isViewedProfileLoading = false,
                isViewedGamesLoadingMore = false,
                hasMoreViewedGames = false
            )
        }
    }

    fun openGameDetails(game: PlayerGamePlayStat, onOpen: (Long) -> Unit) {
        viewModelScope.launch {
            val catalogId = withContext(Dispatchers.IO) {
                runCatching {
                    catalogRepository.findBestMatchId(
                        serial = game.serial,
                        title = game.title
                    )
                }.getOrNull()
            }
            if (catalogId != null) {
                onOpen(catalogId)
            } else {
                _uiState.update {
                    it.copy(errorMessage = getApplication<Application>().getString(R.string.profile_catalog_game_not_found, game.title))
                }
            }
        }
    }

    private fun observeProfile(uid: String) {
        profileJob = viewModelScope.launch {
            repository.observeProfile(uid).collect { profile ->
                val previousTotal = _uiState.value.profile?.totalPlayTimeMs
                _uiState.update {
                    it.copy(
                        profile = profile,
                        games = profile?.games.orEmpty(),
                        isProfileLoading = false
                    )
                }
                val now = System.currentTimeMillis()
                if (profile != null && shouldRefreshProfileDerived(previousTotal, profile.totalPlayTimeMs, lastDerivedRefreshAtMs, now)) {
                    lastDerivedRefreshAtMs = now
                    loadRankInsights(profile.totalPlayTimeMs)
                    refreshAchievements()
                }
            }
        }
    }

    private fun observeProfileFeatures(uid: String) {
        devicesJob = viewModelScope.launch {
            val _ = runCatching {
                deviceRepository.observeDevices().collect { devices ->
                    _uiState.update { it.copy(devices = devices) }
                }
            }
        }
        friendshipsJob = viewModelScope.launch {
            val _ = runCatching {
                socialRepository.observeFriendships().collect { friendships ->
                    _uiState.update { it.copy(friendships = friendships) }
                    hydrateSocialProfiles(friendships.map { it.otherUid })
                }
            }
        }
        feedJob = viewModelScope.launch {
            val _ = runCatching {
                socialRepository.observeFeed(uid).collect { feed ->
                    _uiState.update { it.copy(feed = feed) }
                }
            }
        }
        blocksJob = viewModelScope.launch {
            val _ = runCatching {
                socialRepository.observeBlockedUids().collect { blocked ->
                    _uiState.update { it.copy(blockedUids = blocked) }
                    hydrateSocialProfiles(blocked)
                }
            }
        }
    }

    private suspend fun hydrateSocialProfiles(uids: List<String>) {
        val missing = uids.distinct().take(50).filterNot { it in _uiState.value.socialProfiles }
        if (missing.isEmpty()) return
        val loaded = runCatching { repository.loadPublicProfileSummaries(missing) }.getOrDefault(emptyMap())
        if (loaded.isNotEmpty()) {
            _uiState.update { it.copy(socialProfiles = it.socialProfiles + loaded) }
        }
    }

    private fun runFeatureAction(successKey: String, action: suspend () -> Unit) {
        viewModelScope.launch {
            _uiState.update { it.copy(isFeatureActionLoading = true, messageKey = null, errorMessage = null) }
            runCatching { action() }
                .onSuccess { _uiState.update { it.copy(isFeatureActionLoading = false, messageKey = successKey) } }
                .onFailure { error ->
                    _uiState.update {
                        it.copy(isFeatureActionLoading = false, errorMessage = error.localizedMessage ?: "Something went wrong.")
                    }
                }
        }
    }

    private fun loadRankInsights(totalPlayTimeMs: Long) {
        rankJob?.cancel()
        rankJob = viewModelScope.launch {
            runCatching { repository.loadRankInsights(totalPlayTimeMs) }
                .onSuccess { insights -> _uiState.update { it.copy(rankInsights = insights) } }
        }
    }

    private fun runAuthAction(action: suspend () -> String) {
        viewModelScope.launch {
            _uiState.update { it.copy(isAuthLoading = true, messageKey = null, errorMessage = null) }
            runCatching { action() }
                .onSuccess { messageKey ->
                    _uiState.update { it.copy(isAuthLoading = false, messageKey = messageKey) }
                }
                .onFailure { error ->
                    _uiState.update {
                        it.copy(
                            isAuthLoading = false,
                            errorMessage = error.localizedMessage ?: "Something went wrong."
                        )
                    }
                }
        }
    }
}

/** Uids whose profile/device bootstrap already ran in this process (ViewModels are recreated often). */
private val bootstrappedUids: MutableSet<String> = java.util.concurrent.ConcurrentHashMap.newKeySet()

/**
 * Rank insights and achievement evaluation are expensive; own-profile snapshots arrive on every
 * play-time flush. Refresh on the first snapshot, otherwise only when playtime grew by at least
 * [MIN_DERIVED_REFRESH_DELTA_MS] and [MIN_DERIVED_REFRESH_INTERVAL_MS] has elapsed.
 */
internal fun shouldRefreshProfileDerived(
    previousTotalMs: Long?,
    newTotalMs: Long,
    lastRefreshAtMs: Long,
    nowMs: Long
): Boolean {
    if (previousTotalMs == null) return true
    if (newTotalMs == previousTotalMs) return false
    if (kotlin.math.abs(newTotalMs - previousTotalMs) < MIN_DERIVED_REFRESH_DELTA_MS) return false
    return nowMs - lastRefreshAtMs >= MIN_DERIVED_REFRESH_INTERVAL_MS
}

internal const val MIN_DERIVED_REFRESH_DELTA_MS = 60_000L
internal const val MIN_DERIVED_REFRESH_INTERVAL_MS = 30_000L
