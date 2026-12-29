// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.app.Activity
import android.content.Context
import android.util.Log
import com.google.android.gms.tasks.Task
import androidx.credentials.CredentialManager
import androidx.credentials.CustomCredential
import androidx.credentials.GetCredentialRequest
import androidx.credentials.exceptions.GetCredentialCancellationException
import com.google.android.libraries.identity.googleid.GetSignInWithGoogleOption
import com.google.android.libraries.identity.googleid.GoogleIdTokenCredential
import com.google.firebase.Timestamp
import com.google.firebase.auth.FirebaseAuth
import com.google.firebase.auth.GoogleAuthProvider
import com.google.firebase.auth.OAuthProvider
import com.google.firebase.auth.UserProfileChangeRequest
import com.google.firebase.firestore.AggregateSource
import com.google.firebase.firestore.DocumentSnapshot
import com.google.firebase.firestore.FieldPath
import com.google.firebase.firestore.FieldValue
import com.google.firebase.firestore.FirebaseFirestore
import com.google.firebase.firestore.Query
import com.google.firebase.firestore.SetOptions
import com.sbro.emucorex.R
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.suspendCancellableCoroutine
import java.io.File
import java.security.MessageDigest
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException

private const val DEFAULT_PROFILE_ACCENT = "gold"

data class PlayerAccount(
    val uid: String,
    val email: String?,
    val displayName: String,
    val photoURL: String?
)

data class PlayerProfile(
    val uid: String,
    val email: String?,
    val displayName: String,
    val photoURL: String?,
    val totalPlayTimeMs: Long,
    val gamesPlayed: Int,
    val lastPlayedTitle: String?,
    val lastPlayedAtMs: Long?,
    val games: List<PlayerGamePlayStat>,
    val playerTag: String = "",
    val profileAccent: String = DEFAULT_PROFILE_ACCENT,
    val favoriteGameKeys: List<String> = emptyList(),
    val isProMember: Boolean = false,
    val publicDevice: PublicPlayerDevice? = null,
    val achievementCount: Int = 0,
    val achievementPoints: Int = 0,
    /** The account's last finished sessions from every device, oldest first; private to the owner. */
    val recentSessions: List<PlayTimeSession> = emptyList()
)

data class PlayerGamePlayStat(
    val gameKey: String,
    val title: String,
    val serial: String?,
    val coverArtPath: String?,
    val totalPlayTimeMs: Long,
    val sessions: Int,
    val lastPlayedAtMs: Long?
)

data class PlayerLeaderboardEntry(
    val rank: Int?,
    val uid: String,
    val displayName: String,
    val photoURL: String?,
    val totalPlayTimeMs: Long,
    val gamesPlayed: Int,
    val lastPlayedTitle: String?,
    val playerTag: String,
    val profileAccent: String,
    val isProMember: Boolean
)

data class PlayerLeaderboardPage(
    val entries: List<PlayerLeaderboardEntry>,
    val cursor: DocumentSnapshot?,
    val hasMore: Boolean
)

data class PublicPlayerProfilePage(
    val profile: PlayerProfile?,
    val cursor: DocumentSnapshot?,
    val hasMoreGames: Boolean
)

data class PublicGamesPage(
    val games: List<PlayerGamePlayStat>,
    val cursor: DocumentSnapshot?,
    val hasMore: Boolean
)

data class PlayerActivityDay(
    val day: String,
    val playTimeMs: Long,
    val sessions: Int,
    val gameKeys: List<String>
)

data class PlayerRankInsights(
    val rank: Int,
    val totalPlayers: Int,
    val percentile: Int
)

data class PlayerPlayTimeDelta(
    val gamePath: String?,
    val title: String,
    val serial: String?,
    val coverArtPath: String?,
    val durationMs: Long,
    val sessionCount: Long = 0L,
    val lastPlayedAtMs: Long = System.currentTimeMillis()
)

class PlayerProfileRepository(context: Context) {

    private val appContext = context.applicationContext
    /** Accounts whose name was typed in by the player on this device. */
    private val chosenNames = appContext.getSharedPreferences("player_chosen_names", Context.MODE_PRIVATE)
    private val auth = FirebaseAuth.getInstance()
    private val firestore = FirebaseFirestore.getInstance()
    private val coverArtRepository = CoverArtRepository(appContext)
    private val gameStatsRepository = GameStatsRepository(appContext)
    private val profileSyncPrefs = appContext.getSharedPreferences("player_profile_sync", Context.MODE_PRIVATE)

    fun observeAuthState(): Flow<PlayerAccount?> = callbackFlow {
        val listener = FirebaseAuth.AuthStateListener { firebaseAuth ->
            trySend(firebaseAuth.currentUser?.toPlayerAccount())
        }
        auth.addAuthStateListener(listener)
        trySend(auth.currentUser?.toPlayerAccount())
        awaitClose { auth.removeAuthStateListener(listener) }
    }

    fun hasSignedInUser(): Boolean = auth.currentUser != null

    suspend fun ensureCurrentUserProfile() {
        auth.currentUser?.let { user ->
            // Once per app process per uid: the profile screen is opened many times per session.
            if (user.uid in ensuredProfileUids) return
            runCatching { removeLegacyAutotestProfileEntries(user.uid) }
                .onFailure { error -> Log.e(TAG, "Legacy autotest profile cleanup failed", error) }
            ensureUserProfile(
                uid = user.uid,
                email = user.email,
                displayName = user.playerName(),
                photoURL = user.bestPhotoUrl()
            )
            ensuredProfileUids += user.uid
        }
    }

    fun observeProfile(uid: String): Flow<PlayerProfile?> = callbackFlow {
        val registration = firestore.collection(USERS_COLLECTION)
            .document(uid)
            .addSnapshotListener { snapshot, error ->
                if (error != null) {
                    close(error)
                    return@addSnapshotListener
                }
                trySend(snapshot?.toPlayerProfile())
            }
        awaitClose { registration.remove() }
    }

    suspend fun loadLeaderboardPage(
        cursor: DocumentSnapshot? = null,
        rankOffset: Int = 0
    ): PlayerLeaderboardPage {
        if (rankOffset >= LEADERBOARD_MAX_ENTRIES) {
            return PlayerLeaderboardPage(emptyList(), cursor, hasMore = false)
        }
        var query: Query = firestore.collection(LEADERBOARD_COLLECTION)
            .orderBy(FIELD_TOTAL_PLAY_TIME_MS, Query.Direction.DESCENDING)
            .limit(LEADERBOARD_PAGE_SIZE)
        cursor?.let { query = query.startAfter(it) }

        val snapshot = query.get().await()
        val remaining = LEADERBOARD_MAX_ENTRIES - rankOffset
        val documents = snapshot.documents.take(remaining)
        val entries = documents.mapIndexedNotNull { index, document ->
            document.toPlayerLeaderboardEntry(rankOffset + index + 1)
        }
        return PlayerLeaderboardPage(
            entries = entries,
            cursor = documents.lastOrNull(),
            hasMore = snapshot.size().toLong() == LEADERBOARD_PAGE_SIZE &&
                rankOffset + entries.size < LEADERBOARD_MAX_ENTRIES
        )
    }

    suspend fun searchPlayers(rawQuery: String): List<PlayerLeaderboardEntry> {
        val trimmed = rawQuery.trim()
        if (trimmed.length < MIN_PLAYER_SEARCH_LENGTH) return emptyList()
        val collection = firestore.collection(LEADERBOARD_COLLECTION)
        if (trimmed.startsWith(PLAYER_TAG_PREFIX, ignoreCase = true)) {
            return collection
                .whereEqualTo(FIELD_PLAYER_TAG, trimmed.uppercase(Locale.ROOT))
                .limit(PLAYER_SEARCH_LIMIT)
                .get()
                .await()
                .documents
                .mapNotNull { it.toPlayerLeaderboardEntry(rank = null) }
        }

        val normalized = normalizeSearchName(trimmed)
        return collection
            .orderBy(FIELD_SEARCH_NAME, Query.Direction.ASCENDING)
            .startAt(normalized)
            .endAt(normalized + "\uf8ff")
            .limit(PLAYER_SEARCH_LIMIT)
            .get()
            .await()
            .documents
            .mapNotNull { it.toPlayerLeaderboardEntry(rank = null) }
    }

    suspend fun loadRankInsights(totalPlayTimeMs: Long): PlayerRankInsights {
        val collection = firestore.collection(LEADERBOARD_COLLECTION)
        val ahead = collection
            .whereGreaterThan(FIELD_TOTAL_PLAY_TIME_MS, totalPlayTimeMs)
            .count()
            .get(AggregateSource.SERVER)
            .await()
            .count
        val total = collection.count().get(AggregateSource.SERVER).await().count.coerceAtLeast(1L)
        val rank = (ahead + 1L).coerceAtMost(Int.MAX_VALUE.toLong()).toInt()
        val percentile = (((total - rank + 1L).coerceAtLeast(1L) * 100L) / total)
            .coerceIn(1L, 100L)
            .toInt()
        return PlayerRankInsights(rank = rank, totalPlayers = total.toInt(), percentile = percentile)
    }

    suspend fun loadPublicProfile(uid: String): PublicPlayerProfilePage {
        val profileDocument = firestore.collection(PUBLIC_PROFILES_COLLECTION).document(uid).get().await()
        if (!profileDocument.exists()) return PublicPlayerProfilePage(null, null, false)
        val gamesPage = loadPublicGamesPage(uid = uid, cursor = null)
        val gamesByKey = gamesPage.games.associateByTo(LinkedHashMap()) { it.gameKey }
        profileDocument.stringList(FIELD_FAVORITE_GAME_KEYS).forEach { gameKey ->
            if (gameKey !in gamesByKey) {
                firestore.collection(PUBLIC_PROFILES_COLLECTION)
                    .document(uid)
                    .collection(PUBLIC_GAMES_COLLECTION)
                    .document(gameKey)
                    .get()
                    .await()
                    .data
                    .toPlayerGamePlayStat(gameKey)
                    ?.let { gamesByKey[gameKey] = it }
            }
        }
        return PublicPlayerProfilePage(
            profile = profileDocument.toPublicPlayerProfile(gamesByKey.values.toList()),
            cursor = gamesPage.cursor,
            hasMoreGames = gamesPage.hasMore
        )
    }

    suspend fun loadPublicProfileSummaries(uids: List<String>): Map<String, PlayerProfile> {
        val uniqueUids = uids.filter { it.isNotBlank() }.distinct().take(50)
        if (uniqueUids.isEmpty()) return emptyMap()
        return buildMap {
            uniqueUids.chunked(10).forEach { chunk ->
                firestore.collection(PUBLIC_PROFILES_COLLECTION)
                    .whereIn(FieldPath.documentId(), chunk)
                    .get().await().documents
                    .forEach { document -> document.toPublicPlayerProfile(emptyList())?.let { put(it.uid, it) } }
            }
        }
    }

    suspend fun loadPublicGamesPage(
        uid: String,
        cursor: DocumentSnapshot?
    ): PublicGamesPage {
        var query: Query = firestore.collection(PUBLIC_PROFILES_COLLECTION)
            .document(uid)
            .collection(PUBLIC_GAMES_COLLECTION)
            .orderBy(GAME_TOTAL_MS, Query.Direction.DESCENDING)
            .limit(PUBLIC_GAMES_PAGE_SIZE)
        cursor?.let { query = query.startAfter(it) }
        val snapshot = query.get().await()
        return PublicGamesPage(
            games = snapshot.documents.mapNotNull { it.data.toPlayerGamePlayStat(it.id) },
            cursor = snapshot.documents.lastOrNull(),
            hasMore = snapshot.size().toLong() == PUBLIC_GAMES_PAGE_SIZE
        )
    }

    suspend fun loadPlayerActivity(limit: Long = ACTIVITY_HISTORY_DAYS): List<PlayerActivityDay> {
        val uid = auth.currentUser?.uid ?: return emptyList()
        return firestore.collection(USERS_COLLECTION)
            .document(uid)
            .collection(ACTIVITY_COLLECTION)
            .orderBy(FieldPath.documentId(), Query.Direction.DESCENDING)
            .limit(limit)
            .get()
            .await()
            .documents
            .map { document ->
                PlayerActivityDay(
                    day = document.id,
                    playTimeMs = document.getLong(ACTIVITY_PLAY_TIME_MS) ?: 0L,
                    sessions = (document.getLong(ACTIVITY_SESSIONS) ?: 0L).toInt(),
                    gameKeys = document.stringList(ACTIVITY_GAME_KEYS)
                )
            }
            .sortedBy { it.day }
    }

    suspend fun updateProProfile(profileAccent: String, favoriteGameKeys: List<String>) {
        val user = auth.currentUser ?: return
        val accent = profileAccent.takeIf { it in PROFILE_ACCENTS } ?: DEFAULT_PROFILE_ACCENT
        val favorites = favoriteGameKeys.distinct().take(MAX_FAVORITE_GAMES)
        val profilePatch = mapOf(
            FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
            FIELD_PROFILE_ACCENT to accent,
            FIELD_FAVORITE_GAME_KEYS to favorites,
            FIELD_UPDATED_AT to FieldValue.serverTimestamp()
        )
        val leaderboardPatch = mapOf(
            FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
            FIELD_PROFILE_ACCENT to accent,
            FIELD_UPDATED_AT to FieldValue.serverTimestamp()
        )
        firestore.runBatch { batch ->
            batch.set(firestore.collection(USERS_COLLECTION).document(user.uid), profilePatch, SetOptions.merge())
            batch.set(firestore.collection(PUBLIC_PROFILES_COLLECTION).document(user.uid), profilePatch, SetOptions.merge())
            batch.set(firestore.collection(LEADERBOARD_COLLECTION).document(user.uid), leaderboardPatch, SetOptions.merge())
        }.await()
    }

    suspend fun updateProMembership(enabled: Boolean) {
        val uid = auth.currentUser?.uid ?: return
        if (proMembershipSynced[uid] == enabled) return
        val patch = mapOf(
            FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
            FIELD_PRO_MEMBER to enabled,
            FIELD_UPDATED_AT to FieldValue.serverTimestamp()
        )
        firestore.runBatch { batch ->
            batch.set(firestore.collection(PUBLIC_PROFILES_COLLECTION).document(uid), patch, SetOptions.merge())
            batch.set(firestore.collection(LEADERBOARD_COLLECTION).document(uid), patch, SetOptions.merge())
        }.await()
        proMembershipSynced[uid] = enabled
    }

    suspend fun signIn(email: String, password: String) {
        auth.signInWithEmailAndPassword(email.trim(), password).await()
        auth.currentUser?.let { user ->
            ensureUserProfile(user.uid, user.email, user.playerName(), user.bestPhotoUrl())
        }
    }

    suspend fun signInWithGoogle(activity: Activity) {
        try {
            val option = GetSignInWithGoogleOption.Builder(activity.getString(R.string.default_web_client_id)).build()
            val request = GetCredentialRequest.Builder().addCredentialOption(option).build()
            val response = CredentialManager.create(activity).getCredential(activity, request)
            val credential = response.credential
            if (credential is CustomCredential &&
                credential.type == GoogleIdTokenCredential.TYPE_GOOGLE_ID_TOKEN_CREDENTIAL
            ) {
                val idToken = GoogleIdTokenCredential.createFrom(credential.data).idToken
                val result = auth.signInWithCredential(GoogleAuthProvider.getCredential(idToken, null)).await()
                result.user?.let { user ->
                    ensureUserProfile(user.uid, user.email, user.playerName(), user.bestPhotoUrl())
                }
                return
            }
        } catch (_: GetCredentialCancellationException) {
            return
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Log.w("PlayerProfileRepository", "Credential Manager sign-in failed, falling back to browser", e)
        }
        signInWithGoogleBrowser(activity)
    }

    private suspend fun signInWithGoogleBrowser(activity: Activity) {
        val provider = OAuthProvider.newBuilder(GoogleAuthProvider.PROVIDER_ID)
            .addCustomParameter("prompt", "select_account")
            .build()
        val result = (auth.pendingAuthResult ?: auth.startActivityForSignInWithProvider(activity, provider)).await()
        result.user?.let { user ->
            ensureUserProfile(user.uid, user.email, user.playerName(), user.bestPhotoUrl())
        }
    }

    suspend fun createAccount(email: String, password: String, displayName: String) {
        val result = auth.createUserWithEmailAndPassword(email.trim(), password).await()
        val user = result.user ?: return
        val cleanName = displayName.cleanDisplayName(user.email)
        if (displayName.isNotBlank()) chosenNames.edit().putBoolean(user.uid, true).apply()
        user.updateProfile(
            UserProfileChangeRequest.Builder()
                .setDisplayName(cleanName)
                .build()
        ).await()
        ensureUserProfile(user.uid, user.email, cleanName, user.bestPhotoUrl())
    }

    suspend fun sendPasswordReset(email: String) {
        auth.sendPasswordResetEmail(email.trim()).await()
    }

    suspend fun updateDisplayName(displayName: String) {
        val user = auth.currentUser ?: return
        val cleanName = displayName.cleanDisplayName(user.email)
        if (displayName.isNotBlank()) chosenNames.edit().putBoolean(user.uid, true).apply()
        user.updateProfile(
            UserProfileChangeRequest.Builder()
                .setDisplayName(cleanName)
                .build()
        ).await()
        val userPatch = mapOf(
            FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
            FIELD_DISPLAY_NAME to cleanName,
            FIELD_SEARCH_NAME to normalizeSearchName(cleanName),
            FIELD_UPDATED_AT to FieldValue.serverTimestamp()
        )
        firestore.runBatch { batch ->
            batch.set(firestore.collection(USERS_COLLECTION).document(user.uid), userPatch, SetOptions.merge())
            batch.set(firestore.collection(PUBLIC_PROFILES_COLLECTION).document(user.uid), userPatch, SetOptions.merge())
            batch.set(firestore.collection(LEADERBOARD_COLLECTION).document(user.uid), userPatch, SetOptions.merge())
        }.await()
    }

    fun signOut() {
        auth.signOut()
    }

    /**
     * [flushId] makes the commit idempotent across a lost acknowledgement: the id is stored in the
     * user document (recentFlushIds, last [MAX_RECENT_FLUSH_IDS]) and a retry carrying an id that is
     * already stored is skipped. Limitation: global game stats for such a skipped retry are not
     * re-sent (they were queued by the original attempt or lost with it).
     */
    suspend fun recordPlayTimeBatch(entries: List<PlayerPlayTimeDelta>, flushId: String? = null) {
        val user = auth.currentUser ?: return
        val validEntries = entries
            .filter { entry ->
                !entry.gamePath.isNullOrBlank() &&
                    entry.durationMs > 0L &&
                    !entry.title.equals(BIOS_TITLE, ignoreCase = true) &&
                    !isAutotestPlayTimeEntry(entry)
            }
            .groupBy { entry -> buildGameKey(entry.serial, entry.gamePath.orEmpty()) }
            .map { (gameKey, gameEntries) ->
                val latestEntry = gameEntries.maxBy { it.lastPlayedAtMs }
                gameKey to latestEntry.copy(
                    durationMs = gameEntries.sumOf { it.durationMs },
                    sessionCount = gameEntries.sumOf { it.sessionCount }
                )
            }
        if (validEntries.isEmpty()) return

        val latestEntry = validEntries.maxBy { it.second.lastPlayedAtMs }.second
        val latestTitle = latestEntry.title.ifBlank { latestEntry.gamePath.orEmpty().substringAfterLast('/').substringBeforeLast('.') }
        val cleanName = user.playerName()
        val photoURL = user.bestPhotoUrl().orEmpty().take(MAX_PHOTO_URL_LENGTH)
        val searchName = normalizeSearchName(cleanName)
        val playerTag = buildPlayerTag(user.uid)
        val userRef = firestore.collection(USERS_COLLECTION).document(user.uid)
        val publicProfileRef = firestore.collection(PUBLIC_PROFILES_COLLECTION).document(user.uid)
        val leaderboardRef = firestore.collection(LEADERBOARD_COLLECTION).document(user.uid)
        val activityGroups = validEntries.groupBy { (_, entry) -> activityDayKey(entry.lastPlayedAtMs) }
        val activityRefs = activityGroups.mapValues { (day, _) ->
            userRef.collection(ACTIVITY_COLLECTION).document(day)
        }
        val pendingStats = ArrayList<GameStatsDelta>(validEntries.size)

        firestore.runTransaction { transaction ->
            pendingStats.clear()
            val snapshot = transaction.get(userRef)
            val previousFlushIds = snapshot.stringList(FIELD_RECENT_FLUSH_IDS)
            if (flushId != null && flushId in previousFlushIds) {
                Log.i(TAG, "Play-time flush $flushId already applied; skipping duplicate")
                return@runTransaction
            }
            val activitySnapshots = activityRefs.mapValues { (_, reference) -> transaction.get(reference) }
            val existingGames = snapshot.getGamesMap().toMutableMap()
            val changedGames = LinkedHashMap<String, Map<String, Any>>()
            validEntries.forEach { (gameKey, entry) ->
                val cleanTitle = entry.title.ifBlank { entry.gamePath.orEmpty().substringAfterLast('/').substringBeforeLast('.') }
                val existingGame = existingGames[gameKey].toGameMap()
                val nextGame = buildMap<String, Any> {
                    put(GAME_TITLE, cleanTitle.take(MAX_GAME_TITLE_LENGTH))
                    put(GAME_TOTAL_MS, existingGame.longValue(GAME_TOTAL_MS) + entry.durationMs)
                    put(GAME_SESSIONS, existingGame.longValue(GAME_SESSIONS) + entry.sessionCount)
                    put(GAME_LAST_PLAYED_AT_MS, entry.lastPlayedAtMs)
                    entry.serial?.takeIf { it.isNotBlank() }?.let { put(GAME_SERIAL, it.take(MAX_SERIAL_LENGTH)) }
                    buildShareableCoverPath(entry.coverArtPath, entry.serial)?.let { put(GAME_COVER_ART_PATH, it.take(MAX_COVER_PATH_LENGTH)) }
                }
                existingGames[gameKey] = nextGame
                changedGames[gameKey] = nextGame
                if (entry.serial?.isNotBlank() == true && isValidGameStatKey(gameKey)) {
                    pendingStats += GameStatsDelta(
                        key = gameKey,
                        serial = entry.serial,
                        title = cleanTitle,
                        durationMs = entry.durationMs,
                        sessions = entry.sessionCount,
                        lastPlayedAtMs = entry.lastPlayedAtMs,
                        firstPlay = existingGame.longValue(GAME_TOTAL_MS) == 0L
                    )
                }
            }

            val totalPlayTimeMs = (snapshot.getLong(FIELD_TOTAL_PLAY_TIME_MS) ?: 0L) + validEntries.sumOf { it.second.durationMs }
            val gamesPlayed = existingGames.size.toLong()
            val profileAccent = snapshot.getString(FIELD_PROFILE_ACCENT)
                ?.takeIf { it in PROFILE_ACCENTS }
                ?: DEFAULT_PROFILE_ACCENT
            val favoriteGameKeys = snapshot.stringList(FIELD_FAVORITE_GAME_KEYS)
                .distinct()
                .take(MAX_FAVORITE_GAMES)
            val userData = mapOf(
                FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
                FIELD_UID to user.uid,
                FIELD_EMAIL to (user.email ?: ""),
                FIELD_DISPLAY_NAME to cleanName,
                FIELD_SEARCH_NAME to searchName,
                FIELD_PLAYER_TAG to playerTag,
                FIELD_PHOTO_URL to photoURL,
                FIELD_TOTAL_PLAY_TIME_MS to totalPlayTimeMs,
                FIELD_GAMES_PLAYED to gamesPlayed,
                FIELD_LAST_PLAYED_TITLE to latestTitle.take(MAX_GAME_TITLE_LENGTH),
                FIELD_LAST_PLAYED_AT_MS to latestEntry.lastPlayedAtMs,
                FIELD_GAMES to existingGames,
                FIELD_PROFILE_ACCENT to profileAccent,
                FIELD_FAVORITE_GAME_KEYS to favoriteGameKeys,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp(),
                FIELD_CREATED_AT to (snapshot.getTimestamp(FIELD_CREATED_AT) ?: FieldValue.serverTimestamp())
            ) + if (flushId != null) {
                mapOf(FIELD_RECENT_FLUSH_IDS to (previousFlushIds + flushId).takeLast(MAX_RECENT_FLUSH_IDS))
            } else {
                emptyMap()
            } + snapshot.recentSessionList().let { sessions ->
                // recordRecentSession only appends; keep the newest sessions here.
                if (sessions.size > MAX_RECENT_SESSIONS) {
                    mapOf(FIELD_RECENT_SESSIONS to sessions
                        .sortedBy { (it[SESSION_ENDED_AT] as? Number)?.toLong() ?: 0L }
                        .takeLast(MAX_RECENT_SESSIONS))
                } else {
                    emptyMap()
                }
            }
            val leaderboardData = mapOf(
                FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
                FIELD_UID to user.uid,
                FIELD_DISPLAY_NAME to cleanName,
                FIELD_SEARCH_NAME to searchName,
                FIELD_PLAYER_TAG to playerTag,
                FIELD_PHOTO_URL to photoURL,
                FIELD_TOTAL_PLAY_TIME_MS to totalPlayTimeMs,
                FIELD_GAMES_PLAYED to gamesPlayed,
                FIELD_LAST_PLAYED_TITLE to latestTitle.take(MAX_GAME_TITLE_LENGTH),
                FIELD_PROFILE_ACCENT to profileAccent,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )
            val publicProfileData = mapOf(
                FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
                FIELD_UID to user.uid,
                FIELD_DISPLAY_NAME to cleanName,
                FIELD_SEARCH_NAME to searchName,
                FIELD_PLAYER_TAG to playerTag,
                FIELD_PHOTO_URL to photoURL,
                FIELD_TOTAL_PLAY_TIME_MS to totalPlayTimeMs,
                FIELD_GAMES_PLAYED to gamesPlayed,
                FIELD_LAST_PLAYED_TITLE to latestTitle.take(MAX_GAME_TITLE_LENGTH),
                FIELD_LAST_PLAYED_AT_MS to latestEntry.lastPlayedAtMs,
                FIELD_PROFILE_ACCENT to profileAccent,
                FIELD_FAVORITE_GAME_KEYS to favoriteGameKeys,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )

            transaction.set(userRef, userData, SetOptions.merge())
            transaction.set(publicProfileRef, publicProfileData, SetOptions.merge())
            transaction.set(leaderboardRef, leaderboardData, SetOptions.merge())
            changedGames.forEach { (gameKey, gameData) ->
                transaction.set(
                    publicProfileRef.collection(PUBLIC_GAMES_COLLECTION).document(gameKey),
                    gameData,
                    SetOptions.merge()
                )
            }
            activityGroups.forEach { (day, entriesForDay) ->
                val activitySnapshot = activitySnapshots.getValue(day)
                val existingGameKeys = activitySnapshot.stringList(ACTIVITY_GAME_KEYS)
                val newGameKeys = entriesForDay.map { it.first }
                transaction.set(
                    activityRefs.getValue(day),
                    mapOf(
                        ACTIVITY_PLAY_TIME_MS to ((activitySnapshot.getLong(ACTIVITY_PLAY_TIME_MS) ?: 0L) +
                            entriesForDay.sumOf { it.second.durationMs }),
                        ACTIVITY_SESSIONS to ((activitySnapshot.getLong(ACTIVITY_SESSIONS) ?: 0L) +
                            entriesForDay.sumOf { it.second.sessionCount }),
                        ACTIVITY_GAME_KEYS to (existingGameKeys + newGameKeys).distinct().take(MAX_DAILY_GAMES),
                        FIELD_UPDATED_AT to FieldValue.serverTimestamp()
                    ),
                    SetOptions.merge()
                )
            }
        }.await()
        // Global game stats are additive and must never make play-time persistence fail.
        if (pendingStats.isNotEmpty()) {
            runCatching { gameStatsRepository.recordDeltas(pendingStats) }
                .onFailure { error -> Log.w(TAG, "Global game stats sync failed", error) }
        }
        // Achievement sync is additive and must never make play-time persistence fail.
        val _ = runCatching { EmuAchievementRepository(appContext).evaluateCurrentProfile() }
    }

    private suspend fun removeLegacyAutotestProfileEntries(uid: String) {
        val userRef = firestore.collection(USERS_COLLECTION).document(uid)
        val initialSnapshot = userRef.get().await()
        if (sanitizeLegacyAutotestGames(initialSnapshot.getGamesMap()).removedGames.isEmpty()) return

        val activityDocuments = userRef.collection(ACTIVITY_COLLECTION).get().await().documents
        val publicProfileRef = firestore.collection(PUBLIC_PROFILES_COLLECTION).document(uid)
        val leaderboardRef = firestore.collection(LEADERBOARD_COLLECTION).document(uid)

        firestore.runTransaction { transaction ->
            val snapshot = transaction.get(userRef)
            val activitySnapshots = activityDocuments.associate { document ->
                document.id to transaction.get(document.reference)
            }
            val cleanup = sanitizeLegacyAutotestGames(snapshot.getGamesMap())
            if (cleanup.removedGames.isEmpty()) return@runTransaction

            val latestRemainingGame = cleanup.remainingGames.entries.maxByOrNull { (_, rawGame) ->
                rawGame.toGameMap().longValue(GAME_LAST_PLAYED_AT_MS)
            }
            val latestGameMap = latestRemainingGame?.value.toGameMap()
            val lastPlayedTitle = latestGameMap.stringValue(GAME_TITLE)
            val lastPlayedAtMs = latestGameMap.longValue(GAME_LAST_PLAYED_AT_MS)
            // Rebuild the total from retained games instead of subtracting from a possibly migrated
            // value. This makes recovery exact and the cleanup safe to retry after an interrupted sync.
            val totalAfterCleanup = cleanup.remainingGames.values
                .sumOf { it.toGameMap().longValue(GAME_TOTAL_MS) }
                .coerceAtLeast(0L)
            val favoriteGameKeys = snapshot.stringList(FIELD_FAVORITE_GAME_KEYS)
                .filter { it in cleanup.remainingGames }
                .distinct()
                .take(MAX_FAVORITE_GAMES)

            val profilePatch = mapOf(
                FIELD_GAMES to cleanup.remainingGames,
                FIELD_TOTAL_PLAY_TIME_MS to totalAfterCleanup,
                FIELD_GAMES_PLAYED to cleanup.remainingGames.size.toLong(),
                FIELD_LAST_PLAYED_TITLE to lastPlayedTitle,
                FIELD_LAST_PLAYED_AT_MS to lastPlayedAtMs,
                FIELD_FAVORITE_GAME_KEYS to favoriteGameKeys,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )
            val publicPatch = mapOf(
                FIELD_TOTAL_PLAY_TIME_MS to totalAfterCleanup,
                FIELD_GAMES_PLAYED to cleanup.remainingGames.size.toLong(),
                FIELD_LAST_PLAYED_TITLE to lastPlayedTitle,
                FIELD_LAST_PLAYED_AT_MS to lastPlayedAtMs,
                FIELD_FAVORITE_GAME_KEYS to favoriteGameKeys,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )
            val leaderboardPatch = mapOf(
                FIELD_TOTAL_PLAY_TIME_MS to totalAfterCleanup,
                FIELD_GAMES_PLAYED to cleanup.remainingGames.size.toLong(),
                FIELD_LAST_PLAYED_TITLE to lastPlayedTitle,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )

            // update() replaces the complete games field. A merge-set recursively preserves omitted
            // nested keys, which is exactly what must not happen while removing legacy test games.
            transaction.update(userRef, profilePatch)
            transaction.set(publicProfileRef, publicPatch, SetOptions.merge())
            transaction.set(leaderboardRef, leaderboardPatch, SetOptions.merge())
            cleanup.removedGames.keys.forEach { gameKey ->
                transaction.delete(publicProfileRef.collection(PUBLIC_GAMES_COLLECTION).document(gameKey))
            }

            val keyOccurrences = mutableMapOf<String, Int>()
            activitySnapshots.values.forEach { activitySnapshot ->
                activitySnapshot.stringList(ACTIVITY_GAME_KEYS)
                    .filter { it in cleanup.removedGames }
                    .forEach { gameKey -> keyOccurrences[gameKey] = keyOccurrences.getOrDefault(gameKey, 0) + 1 }
            }
            activitySnapshots.forEach { (_, activitySnapshot) ->
                val existingKeys = activitySnapshot.stringList(ACTIVITY_GAME_KEYS)
                val removedKeys = existingKeys.filter { it in cleanup.removedGames }
                if (removedKeys.isEmpty()) return@forEach

                // A legacy game total can be subtracted exactly when that key occurs on one activity day.
                // Ambiguous multi-day keys are removed from the list without guessing their daily split.
                val exactRemovedKeys = removedKeys.filter { keyOccurrences[it] == 1 }
                val removedDayMs = exactRemovedKeys.sumOf { cleanup.removedGames.getValue(it).profileLongValue(GAME_TOTAL_MS) }
                val removedDaySessions = exactRemovedKeys.sumOf { cleanup.removedGames.getValue(it).profileLongValue(GAME_SESSIONS) }
                val nextKeys = existingKeys.filterNot { it in cleanup.removedGames }
                val nextPlayTimeMs = ((activitySnapshot.getLong(ACTIVITY_PLAY_TIME_MS) ?: 0L) - removedDayMs)
                    .coerceAtLeast(0L)
                val nextSessions = ((activitySnapshot.getLong(ACTIVITY_SESSIONS) ?: 0L) - removedDaySessions)
                    .coerceAtLeast(0L)
                if (nextKeys.isEmpty() && nextPlayTimeMs == 0L && nextSessions == 0L) {
                    transaction.delete(activitySnapshot.reference)
                } else {
                    transaction.set(
                        activitySnapshot.reference,
                        mapOf(
                            ACTIVITY_PLAY_TIME_MS to nextPlayTimeMs,
                            ACTIVITY_SESSIONS to nextSessions,
                            ACTIVITY_GAME_KEYS to nextKeys,
                            FIELD_UPDATED_AT to FieldValue.serverTimestamp()
                        ),
                        SetOptions.merge()
                    )
                }
            }
        }.await()
    }

    private suspend fun ensureUserProfile(uid: String, email: String?, displayName: String, photoURL: String?) {
        // The publicProfiles/games backfill (up to PUBLIC_MIGRATION_GAME_LIMIT writes) is needed once per uid.
        val migrationPrefKey = "public_games_migrated_$uid"
        val migrateGames = !profileSyncPrefs.getBoolean(migrationPrefKey, false)
        val userRef = firestore.collection(USERS_COLLECTION).document(uid)
        val publicProfileRef = firestore.collection(PUBLIC_PROFILES_COLLECTION).document(uid)
        val leaderboardRef = firestore.collection(LEADERBOARD_COLLECTION).document(uid)
        firestore.runTransaction { transaction ->
            val snapshot = transaction.get(userRef)
            val existingGames = snapshot.getGamesMap()
            val totalPlayTimeMs = snapshot.getLong(FIELD_TOTAL_PLAY_TIME_MS) ?: 0L
            val gamesPlayed = if (snapshot.exists()) {
                snapshot.getLong(FIELD_GAMES_PLAYED) ?: existingGames.size.toLong()
            } else {
                0L
            }
            val playerTag = buildPlayerTag(uid)
            val searchName = normalizeSearchName(displayName)
            val profileAccent = snapshot.getString(FIELD_PROFILE_ACCENT)
                ?.takeIf { it in PROFILE_ACCENTS }
                ?: DEFAULT_PROFILE_ACCENT
            val favoriteGameKeys = snapshot.stringList(FIELD_FAVORITE_GAME_KEYS)
                .distinct()
                .take(MAX_FAVORITE_GAMES)
            val userData = mutableMapOf<String, Any?>(
                FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
                FIELD_UID to uid,
                FIELD_EMAIL to (email ?: ""),
                FIELD_DISPLAY_NAME to displayName,
                FIELD_SEARCH_NAME to searchName,
                FIELD_PLAYER_TAG to playerTag,
                FIELD_PHOTO_URL to photoURL.orEmpty(),
                FIELD_TOTAL_PLAY_TIME_MS to totalPlayTimeMs,
                FIELD_GAMES_PLAYED to gamesPlayed,
                FIELD_GAMES to existingGames,
                FIELD_PROFILE_ACCENT to profileAccent,
                FIELD_FAVORITE_GAME_KEYS to favoriteGameKeys,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )
            if (!snapshot.exists()) {
                userData[FIELD_CREATED_AT] = FieldValue.serverTimestamp()
            }
            val leaderboardData = mapOf(
                FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
                FIELD_UID to uid,
                FIELD_DISPLAY_NAME to displayName,
                FIELD_SEARCH_NAME to searchName,
                FIELD_PLAYER_TAG to playerTag,
                FIELD_PHOTO_URL to photoURL.orEmpty(),
                FIELD_TOTAL_PLAY_TIME_MS to totalPlayTimeMs,
                FIELD_GAMES_PLAYED to gamesPlayed,
                FIELD_LAST_PLAYED_TITLE to snapshot.getString(FIELD_LAST_PLAYED_TITLE).orEmpty(),
                FIELD_PROFILE_ACCENT to profileAccent,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )
            val publicProfileData = mapOf(
                FIELD_PROFILE_SCHEMA_VERSION to PROFILE_SCHEMA_VERSION,
                FIELD_UID to uid,
                FIELD_DISPLAY_NAME to displayName,
                FIELD_SEARCH_NAME to searchName,
                FIELD_PLAYER_TAG to playerTag,
                FIELD_PHOTO_URL to photoURL.orEmpty(),
                FIELD_TOTAL_PLAY_TIME_MS to totalPlayTimeMs,
                FIELD_GAMES_PLAYED to gamesPlayed,
                FIELD_LAST_PLAYED_TITLE to snapshot.getString(FIELD_LAST_PLAYED_TITLE).orEmpty(),
                FIELD_LAST_PLAYED_AT_MS to (snapshot.getLong(FIELD_LAST_PLAYED_AT_MS) ?: 0L),
                FIELD_PROFILE_ACCENT to profileAccent,
                FIELD_FAVORITE_GAME_KEYS to favoriteGameKeys,
                FIELD_UPDATED_AT to FieldValue.serverTimestamp()
            )
            transaction.set(userRef, userData, SetOptions.merge())
            transaction.set(publicProfileRef, publicProfileData, SetOptions.merge())
            transaction.set(leaderboardRef, leaderboardData, SetOptions.merge())
            if (migrateGames) {
                existingGames.entries
                    .sortedByDescending { (_, value) -> value.toGameMap().longValue(GAME_TOTAL_MS) }
                    .take(PUBLIC_MIGRATION_GAME_LIMIT)
                    .forEach { (gameKey, gameData) ->
                        transaction.set(
                            publicProfileRef.collection(PUBLIC_GAMES_COLLECTION).document(gameKey),
                            gameData.toGameMap().toPublicGameData(),
                            SetOptions.merge()
                        )
                    }
            }
        }.await()
        if (migrateGames) profileSyncPrefs.edit().putBoolean(migrationPrefKey, true).apply()
    }

    private fun DocumentSnapshot.toPlayerProfile(): PlayerProfile? {
        if (!exists()) return null
        val uid = getString(FIELD_UID) ?: id
        val games = getGamesMap()
            .mapNotNull { (key, value) -> value.toPlayerGamePlayStat(key) }
            .sortedByDescending { it.totalPlayTimeMs }
        return PlayerProfile(
            uid = uid,
            email = getString(FIELD_EMAIL),
            displayName = getString(FIELD_DISPLAY_NAME).cleanDisplayName(getString(FIELD_EMAIL)),
            photoURL = getString(FIELD_PHOTO_URL),
            totalPlayTimeMs = getLong(FIELD_TOTAL_PLAY_TIME_MS) ?: games.sumOf { it.totalPlayTimeMs },
            gamesPlayed = (getLong(FIELD_GAMES_PLAYED) ?: games.size.toLong()).toInt(),
            lastPlayedTitle = getString(FIELD_LAST_PLAYED_TITLE),
            lastPlayedAtMs = getLong(FIELD_LAST_PLAYED_AT_MS) ?: getTimestamp(FIELD_LAST_PLAYED_AT)?.toMillisCompat(),
            games = games,
            playerTag = getString(FIELD_PLAYER_TAG) ?: buildPlayerTag(uid),
            profileAccent = getString(FIELD_PROFILE_ACCENT) ?: DEFAULT_PROFILE_ACCENT,
            favoriteGameKeys = stringList(FIELD_FAVORITE_GAME_KEYS),
            isProMember = getBoolean(FIELD_PRO_MEMBER) == true,
            publicDevice = publicDevice(),
            achievementCount = (getLong(FIELD_ACHIEVEMENT_COUNT) ?: 0L).toInt(),
            achievementPoints = (getLong(FIELD_ACHIEVEMENT_POINTS) ?: 0L).toInt(),
            recentSessions = recentSessionList().mapNotNull(::recentSessionFromMap)
        )
    }

    private fun DocumentSnapshot.recentSessionList(): List<Map<*, *>> =
        (get(FIELD_RECENT_SESSIONS) as? List<*>).orEmpty().filterIsInstance<Map<*, *>>()

    /**
     * Keeps a finished session in the owner's profile, so the Play Time log comes back after signing in
     * again or on another device. arrayUnion is queued offline and de-duplicates a retried write; the
     * list is trimmed to [MAX_RECENT_SESSIONS] by the next play-time flush.
     */
    suspend fun recordRecentSession(session: PlayTimeSession) {
        val user = auth.currentUser ?: return
        val endedAt = session.endedAt ?: return
        if (session.durationMs <= 0L || session.title.equals(BIOS_TITLE, ignoreCase = true)) return
        val entry = buildMap<String, Any> {
            put(SESSION_ID, session.id.take(MAX_SESSION_ID_LENGTH))
            put(SESSION_GAME_KEY, session.gameKey.take(MAX_SESSION_ID_LENGTH))
            put(SESSION_TITLE, session.title.take(MAX_GAME_TITLE_LENGTH))
            session.serial?.takeIf { it.isNotBlank() }?.let { put(SESSION_SERIAL, it.take(MAX_SERIAL_LENGTH)) }
            put(SESSION_STARTED_AT, session.startedAt)
            put(SESSION_ENDED_AT, endedAt)
            put(SESSION_DURATION_MS, session.durationMs)
        }
        firestore.collection(USERS_COLLECTION).document(user.uid)
            .set(
                mapOf(FIELD_UID to user.uid, FIELD_RECENT_SESSIONS to FieldValue.arrayUnion(entry)),
                SetOptions.merge()
            )
            .await()
    }

    private fun recentSessionFromMap(map: Map<*, *>): PlayTimeSession? {
        val id = map[SESSION_ID] as? String ?: return null
        val gameKey = map[SESSION_GAME_KEY] as? String ?: return null
        val startedAt = (map[SESSION_STARTED_AT] as? Number)?.toLong() ?: return null
        val endedAt = (map[SESSION_ENDED_AT] as? Number)?.toLong() ?: return null
        val durationMs = (map[SESSION_DURATION_MS] as? Number)?.toLong()?.takeIf { it > 0L } ?: return null
        return PlayTimeSession(
            id = id,
            gameKey = gameKey,
            title = (map[SESSION_TITLE] as? String).orEmpty(),
            serial = map[SESSION_SERIAL] as? String,
            startedAt = startedAt,
            endedAt = endedAt,
            durationMs = durationMs,
            lastSeenAt = endedAt
        )
    }

    private fun DocumentSnapshot.toPublicPlayerProfile(games: List<PlayerGamePlayStat>): PlayerProfile? {
        if (!exists()) return null
        val uid = getString(FIELD_UID) ?: id
        return PlayerProfile(
            uid = uid,
            email = null,
            displayName = getString(FIELD_DISPLAY_NAME).cleanDisplayName(null),
            photoURL = getString(FIELD_PHOTO_URL),
            totalPlayTimeMs = getLong(FIELD_TOTAL_PLAY_TIME_MS) ?: games.sumOf { it.totalPlayTimeMs },
            gamesPlayed = (getLong(FIELD_GAMES_PLAYED) ?: games.size.toLong()).toInt(),
            lastPlayedTitle = getString(FIELD_LAST_PLAYED_TITLE),
            lastPlayedAtMs = getLong(FIELD_LAST_PLAYED_AT_MS),
            games = games,
            playerTag = getString(FIELD_PLAYER_TAG) ?: buildPlayerTag(uid),
            profileAccent = getString(FIELD_PROFILE_ACCENT) ?: DEFAULT_PROFILE_ACCENT,
            favoriteGameKeys = stringList(FIELD_FAVORITE_GAME_KEYS),
            isProMember = getBoolean(FIELD_PRO_MEMBER) == true,
            publicDevice = publicDevice(),
            achievementCount = (getLong(FIELD_ACHIEVEMENT_COUNT) ?: 0L).toInt(),
            achievementPoints = (getLong(FIELD_ACHIEVEMENT_POINTS) ?: 0L).toInt()
        )
    }

    private fun DocumentSnapshot.publicDevice(): PublicPlayerDevice? {
        if (getBoolean("deviceVisibility") != true) return null
        val device = get("primaryDevice") as? Map<*, *> ?: return null
        return PublicPlayerDevice(
            displayName = DeviceMarketName.corrected(device["displayName"] as? String ?: return null),
            soc = device["soc"] as? String ?: "",
            gpuFamily = device["gpuFamily"] as? String ?: "",
            gpuModel = device["gpuModel"] as? String ?: "",
            ramMb = (device["ramMb"] as? Number)?.toLong() ?: 0L,
            androidVersion = device["androidVersion"] as? String ?: "",
            appVersion = device["appVersion"] as? String ?: "",
            coreVersion = device["coreVersion"] as? String ?: ""
        )
    }

    private fun DocumentSnapshot.toPlayerLeaderboardEntry(rank: Int?): PlayerLeaderboardEntry? {
        if (!exists()) return null
        val uid = getString(FIELD_UID) ?: id
        return PlayerLeaderboardEntry(
            rank = rank,
            uid = uid,
            displayName = getString(FIELD_DISPLAY_NAME).cleanDisplayName(null),
            photoURL = getString(FIELD_PHOTO_URL),
            totalPlayTimeMs = getLong(FIELD_TOTAL_PLAY_TIME_MS) ?: 0L,
            gamesPlayed = (getLong(FIELD_GAMES_PLAYED) ?: 0L).toInt(),
            lastPlayedTitle = getString(FIELD_LAST_PLAYED_TITLE),
            playerTag = getString(FIELD_PLAYER_TAG) ?: buildPlayerTag(uid),
            profileAccent = getString(FIELD_PROFILE_ACCENT) ?: DEFAULT_PROFILE_ACCENT,
            isProMember = getBoolean(FIELD_PRO_MEMBER) == true
        )
    }

    private fun Any?.toPlayerGamePlayStat(gameKey: String): PlayerGamePlayStat? {
        val map = toGameMap()
        val title = map.stringValue(GAME_TITLE).takeIf { it.isNotBlank() } ?: return null
        val serial = map.stringValue(GAME_SERIAL).takeIf { it.isNotBlank() }
        return PlayerGamePlayStat(
            gameKey = gameKey,
            title = title,
            serial = serial,
            coverArtPath = resolveReadableCoverPath(map.stringValue(GAME_COVER_ART_PATH), serial),
            totalPlayTimeMs = map.longValue(GAME_TOTAL_MS),
            sessions = map.longValue(GAME_SESSIONS).toInt(),
            lastPlayedAtMs = map.longValue(GAME_LAST_PLAYED_AT_MS).takeIf { it > 0L }
        )
    }

    private fun DocumentSnapshot.getGamesMap(): Map<String, Any?> {
        @Suppress("UNCHECKED_CAST")
        return (get(FIELD_GAMES) as? Map<String, Any?>).orEmpty()
    }

    private fun DocumentSnapshot.stringList(field: String): List<String> {
        return (get(field) as? List<*>)
            .orEmpty()
            .filterIsInstance<String>()
    }

    private fun Any?.toGameMap(): Map<String, Any?> {
        @Suppress("UNCHECKED_CAST")
        return this as? Map<String, Any?> ?: emptyMap()
    }

    private fun Map<String, Any?>.stringValue(key: String): String {
        return this[key] as? String ?: ""
    }

    private fun Map<String, Any?>.longValue(key: String): Long {
        return when (val value = this[key]) {
            is Long -> value
            is Int -> value.toLong()
            is Double -> value.toLong()
            is Number -> value.toLong()
            else -> 0L
        }
    }

    private fun Map<String, Any?>.toPublicGameData(): Map<String, Any> {
        val source = this
        return buildMap {
            put(GAME_TITLE, source.stringValue(GAME_TITLE).ifBlank { DEFAULT_GAME_TITLE }.take(MAX_GAME_TITLE_LENGTH))
            put(GAME_TOTAL_MS, source.longValue(GAME_TOTAL_MS).coerceAtLeast(0L))
            put(GAME_SESSIONS, source.longValue(GAME_SESSIONS).coerceAtLeast(0L))
            put(GAME_LAST_PLAYED_AT_MS, source.longValue(GAME_LAST_PLAYED_AT_MS).coerceAtLeast(0L))
            source.stringValue(GAME_SERIAL).takeIf { it.isNotBlank() }?.let {
                put(GAME_SERIAL, it.take(MAX_SERIAL_LENGTH))
            }
            source.stringValue(GAME_COVER_ART_PATH)
                .takeIf { it.startsWith("https://") || it.startsWith("http://") }
                ?.let { put(GAME_COVER_ART_PATH, it.take(MAX_COVER_PATH_LENGTH)) }
        }
    }

    private fun com.google.firebase.auth.FirebaseUser.toPlayerAccount(): PlayerAccount {
        return PlayerAccount(
            uid = uid,
            email = email,
            displayName = playerName(),
            photoURL = bestPhotoUrl()
        )
    }

    private fun com.google.firebase.auth.FirebaseUser.bestPhotoUrl(): String? {
        return photoUrl?.toString()
            ?: providerData.firstNotNullOfOrNull { it.photoUrl?.toString() }
    }

    /** The name to show for the account: see [PlayerName]. */
    private fun com.google.firebase.auth.FirebaseUser.playerName(): String {
        val googleName = providerData.firstOrNull { it.providerId == GoogleAuthProvider.PROVIDER_ID }?.displayName
        return PlayerName.of(displayName, email, googleName, chosenNames.getBoolean(uid, false)).cleanDisplayName(email)
    }

    private fun String?.cleanDisplayName(email: String?): String {
        val fallback = email?.substringBefore('@')?.takeIf { it.isNotBlank() } ?: DEFAULT_DISPLAY_NAME
        return this?.trim()?.takeIf { it.isNotBlank() }?.take(MAX_DISPLAY_NAME_LENGTH) ?: fallback
    }

    private fun buildGameKey(serial: String?, gamePath: String): String =
        profilePlayTimeGameKey(serial, gamePath)

    private fun buildPlayerTag(uid: String): String {
        return PLAYER_TAG_PREFIX + uid.sha256().take(7).uppercase(Locale.ROOT)
    }

    private fun normalizeSearchName(value: String): String {
        return value.trim()
            .lowercase(Locale.ROOT)
            .replace(Regex("\\s+"), " ")
            .take(MAX_DISPLAY_NAME_LENGTH)
    }

    private fun activityDayKey(timestampMs: Long): String {
        return SimpleDateFormat("yyyy-MM-dd", Locale.US).format(Date(timestampMs))
    }

    private fun buildShareableCoverPath(coverArtPath: String?, serial: String?): String? {
        val cover = coverArtPath?.trim().orEmpty()
        return when {
            cover.startsWith("http://") || cover.startsWith("https://") -> cover
            else -> coverArtRepository.buildPublicCoverUrl(serial)
        }
    }

    private fun resolveReadableCoverPath(coverArtPath: String, serial: String?): String? {
        val cover = coverArtPath.trim()
        return when {
            cover.isBlank() -> coverArtRepository.buildPublicCoverUrl(serial)
            cover.startsWith("http://") || cover.startsWith("https://") -> cover
            cover.startsWith("content://") -> cover
            File(cover).exists() -> cover
            else -> coverArtRepository.buildPublicCoverUrl(serial)
        }
    }

    private fun String.sha256(): String {
        val digest = MessageDigest.getInstance("SHA-256")
        return digest.digest(toByteArray()).joinToString("") { "%02x".format(it) }
    }

    private fun Timestamp.toMillisCompat(): Long = seconds * 1000L + nanoseconds / 1_000_000L

    private suspend fun <T> Task<T>.await(): T = suspendCancellableCoroutine { continuation ->
        addOnSuccessListener { result ->
            continuation.resume(result)
        }
        addOnFailureListener { error ->
            continuation.resumeWithException(error)
        }
        addOnCanceledListener {
            continuation.cancel()
        }
    }

    companion object {
        private const val TAG = "PlayerProfileRepository"
        private const val USERS_COLLECTION = "users"
        private const val PUBLIC_PROFILES_COLLECTION = "publicProfiles"
        private const val PUBLIC_GAMES_COLLECTION = "games"
        private const val ACTIVITY_COLLECTION = "activity"
        private const val LEADERBOARD_COLLECTION = "leaderboardPlayTime"
        private const val LEADERBOARD_PAGE_SIZE = 50L
        private const val LEADERBOARD_MAX_ENTRIES = 1000
        private const val PLAYER_SEARCH_LIMIT = 20L
        private const val MIN_PLAYER_SEARCH_LENGTH = 2
        private const val PUBLIC_GAMES_PAGE_SIZE = 20L
        private const val PUBLIC_MIGRATION_GAME_LIMIT = 100
        private const val MAX_PHOTO_URL_LENGTH = 500
        private const val MAX_RECENT_FLUSH_IDS = 8
        private const val FIELD_RECENT_FLUSH_IDS = "recentFlushIds"
        private const val FIELD_RECENT_SESSIONS = "recentSessions"
        private const val MAX_RECENT_SESSIONS = 50
        private const val MAX_SESSION_ID_LENGTH = 160
        private const val SESSION_ID = "id"
        private const val SESSION_GAME_KEY = "k"
        private const val SESSION_TITLE = "t"
        private const val SESSION_SERIAL = "s"
        private const val SESSION_STARTED_AT = "a"
        private const val SESSION_ENDED_AT = "e"
        private const val SESSION_DURATION_MS = "ms"
        // Process-wide: ViewModels are recreated, repositories are not singletons.
        private val ensuredProfileUids: MutableSet<String> = java.util.concurrent.ConcurrentHashMap.newKeySet()
        private val proMembershipSynced = java.util.concurrent.ConcurrentHashMap<String, Boolean>()
        private const val ACTIVITY_HISTORY_DAYS = 120L
        private const val MAX_FAVORITE_GAMES = 3
        private const val MAX_DAILY_GAMES = 100
        private const val PLAYER_TAG_PREFIX = "EX-"
        private const val PROFILE_SCHEMA_VERSION = 2
        private const val MAX_DISPLAY_NAME_LENGTH = 32
        private const val MAX_GAME_TITLE_LENGTH = 120
        private const val MAX_SERIAL_LENGTH = 32
        private const val MAX_COVER_PATH_LENGTH = 500
        private const val DEFAULT_DISPLAY_NAME = "Player"
        private const val DEFAULT_GAME_TITLE = "Unknown game"
        private const val BIOS_TITLE = "PlayStation 2 BIOS"

        private const val FIELD_UID = "uid"
        private const val FIELD_PROFILE_SCHEMA_VERSION = "profileSchemaVersion"
        private const val FIELD_EMAIL = "email"
        private const val FIELD_DISPLAY_NAME = "displayName"
        private const val FIELD_SEARCH_NAME = "searchName"
        private const val FIELD_PLAYER_TAG = "playerTag"
        private const val FIELD_PHOTO_URL = "photoURL"
        private const val FIELD_TOTAL_PLAY_TIME_MS = "totalPlayTimeMs"
        private const val FIELD_GAMES_PLAYED = "gamesPlayed"
        private const val FIELD_LAST_PLAYED_TITLE = "lastPlayedTitle"
        private const val FIELD_LAST_PLAYED_AT = "lastPlayedAt"
        private const val FIELD_LAST_PLAYED_AT_MS = "lastPlayedAtMs"
        private const val FIELD_UPDATED_AT = "updatedAt"
        private const val FIELD_CREATED_AT = "createdAt"
        private const val FIELD_GAMES = "games"
        private const val FIELD_PROFILE_ACCENT = "profileAccent"
        private const val FIELD_FAVORITE_GAME_KEYS = "favoriteGameKeys"
        private const val FIELD_PRO_MEMBER = "proMember"
        private const val FIELD_ACHIEVEMENT_COUNT = "achievementCount"
        private const val FIELD_ACHIEVEMENT_POINTS = "achievementPoints"

        private const val ACTIVITY_PLAY_TIME_MS = "playTimeMs"
        private const val ACTIVITY_SESSIONS = "sessions"
        private const val ACTIVITY_GAME_KEYS = "gameKeys"

        private val PROFILE_ACCENTS = setOf("gold", "crimson", "blue", "violet", "emerald")

        private const val GAME_TITLE = "t"
        private const val GAME_TOTAL_MS = "ms"
        private const val GAME_SESSIONS = "n"
        private const val GAME_LAST_PLAYED_AT_MS = "lp"
        private const val GAME_SERIAL = "s"
        private const val GAME_COVER_ART_PATH = "c"
    }
}
