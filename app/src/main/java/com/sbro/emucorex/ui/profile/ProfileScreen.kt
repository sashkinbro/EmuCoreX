// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.profile

import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.absoluteOffset
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.AbsoluteAlignment
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.LayoutDirection
import com.sbro.emucorex.ui.common.CollapsingHeaderLayout
import com.sbro.emucorex.ui.common.PagedTabsState
import com.sbro.emucorex.ui.common.ProvideGamepadShoulderActions
import com.sbro.emucorex.ui.common.SwipedPageList
import com.sbro.emucorex.ui.common.SwipedPages
import com.sbro.emucorex.ui.common.TabBounds
import com.sbro.emucorex.ui.common.rememberTabbedScreen
import com.sbro.emucorex.ui.common.scrollEdgeFade
import com.sbro.emucorex.ui.common.turn
import kotlin.math.abs
import kotlin.math.roundToInt
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.ui.common.tvDialogContent
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.common.dialogCutoutPadding
import android.app.Activity
import android.Manifest
import android.content.Context
import android.content.ContextWrapper
import android.content.pm.PackageManager
import android.os.Build
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateContentSize
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.automirrored.rounded.Login
import androidx.compose.material.icons.automirrored.rounded.Logout
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AccountCircle
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.BarChart
import androidx.compose.material.icons.rounded.CloudSync
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Devices
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.Email
import androidx.compose.material.icons.rounded.EmojiEvents
import androidx.compose.material.icons.rounded.Leaderboard
import androidx.compose.material.icons.rounded.LocalFireDepartment
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Palette
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.PersonAdd
import androidx.compose.material.icons.rounded.Block
import androidx.compose.material.icons.rounded.Notifications
import androidx.compose.material.icons.rounded.LockOpen
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Share
import androidx.compose.material.icons.rounded.SportsEsports
import androidx.compose.material.icons.rounded.WorkspacePremium
import com.sbro.emucorex.ui.theme.style.Button
import com.sbro.emucorex.ui.common.AppMenu
import com.sbro.emucorex.ui.common.AppMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import com.sbro.emucorex.ui.theme.style.FilterChip
import androidx.compose.material3.Icon
import com.sbro.emucorex.ui.theme.style.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import com.sbro.emucorex.ui.theme.style.Surface
import androidx.compose.material3.Text
import com.sbro.emucorex.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.core.content.ContextCompat
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import com.sbro.emucorex.ui.common.SyncedOutlinedSecureTextField
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.ui.common.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.data.PlayerActivityDay
import com.sbro.emucorex.data.PlayerGamePlayStat
import com.sbro.emucorex.data.PlayerLeaderboardEntry
import com.sbro.emucorex.data.PlayerProfile
import com.sbro.emucorex.data.PlayerRankInsights
import com.sbro.emucorex.data.CloudEmulatorProfile
import com.sbro.emucorex.data.EmuAchievementState
import com.sbro.emucorex.data.EmuAchievementDefinition
import com.sbro.emucorex.data.FriendshipStatus
import com.sbro.emucorex.data.PlayerDevice
import com.sbro.emucorex.data.ProfileFriendship
import com.sbro.emucorex.data.ProfileFeedEvent
import com.sbro.emucorex.data.PublicPlayerDevice
import com.sbro.emucorex.ui.common.BitmapPathImage
import com.sbro.emucorex.ui.common.GameCoverArt
import com.sbro.emucorex.ui.common.gameCoverContentScale
import com.sbro.emucorex.ui.common.gameCoverShape
import com.sbro.emucorex.ui.common.ScreenTopBar
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.common.premiumFilterChipColors
import com.sbro.emucorex.ui.common.shimmer
import com.sbro.emucorex.ui.common.ProPromoCard
import com.sbro.emucorex.ui.common.ProPromoVariant
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import java.text.DateFormat
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonShapeCorners
import com.sbro.emucorex.ui.theme.neon.neonChipShape
import com.sbro.emucorex.ui.theme.neon.neonButtonShape
import com.sbro.emucorex.ui.common.FadingLazyColumn
import com.sbro.emucorex.ui.common.fadingVerticalScroll
import com.sbro.emucorex.ui.theme.style.CircularProgressIndicator
import kotlinx.coroutines.flow.drop

private enum class ProfileTab {
    Overview,
    Games,
    Achievements,
    Leaderboard,
    TopGames,
    Stats
}

private enum class StatsActivityState {
    Loading,
    Empty,
    Ready
}

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun ProfileScreen(
    onBackClick: () -> Unit,
    onOpenGameDetails: (Long) -> Unit,
    onOpenProSettings: (() -> Unit)? = null,
    viewModel: ProfileViewModel = viewModel()
) {
    val uiState by viewModel.uiState.collectAsState()
    val context = LocalContext.current
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    // Every tab has a list, and with it a place, of its own; all of it outlives a look at another player.
    val pages = rememberTabbedScreen(ProfileTab.entries)
    val scope = rememberCoroutineScope()
    val tabFocus = remember { FocusRequester() }
    val ownGamesByKey = remember(uiState.games) { uiState.games.associateBy { it.gameKey } }
    val notificationPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { }
    var showProCustomization by rememberSaveable { mutableStateOf(false) }
    var showDevices by rememberSaveable { mutableStateOf(false) }
    var showCloudProfiles by rememberSaveable { mutableStateOf(false) }
    var showNotifications by rememberSaveable { mutableStateOf(false) }
    var showFriends by rememberSaveable { mutableStateOf(false) }
    var showBlockedPlayers by rememberSaveable { mutableStateOf(false) }
    var achievementFilter by rememberSaveable { mutableStateOf("all") }
    val isViewingLeaderboardProfile = uiState.viewedProfile != null || uiState.isViewedProfileLoading

    var askedToNotify by rememberSaveable { mutableStateOf(false) }
    LaunchedEffect(pages.tabs.settled, uiState.account?.uid) {
        if (!askedToNotify && uiState.account != null && pages.tabs.settled == ProfileTab.Achievements &&
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            askedToNotify = true
            notificationPermission.launch(Manifest.permission.POST_NOTIFICATIONS)
        }
    }

    if (showProCustomization && uiState.profile != null) {
        ProProfileCustomizationDialog(
            profile = uiState.profile!!,
            games = uiState.games,
            onDismiss = { showProCustomization = false },
            onSave = { accent, favoriteGameKeys ->
                showProCustomization = false
                viewModel.updateProProfile(accent, favoriteGameKeys)
            }
        )
    }

    if (showDevices) {
        ProfileDevicesDialog(
            devices = uiState.devices,
            isLoading = uiState.isFeatureActionLoading,
            onSetPublic = viewModel::setDevicePublic,
            onDelete = viewModel::deleteDevice,
            onDismiss = { showDevices = false }
        )
    }

    if (showCloudProfiles) {
        CloudProfilesDialog(
            profiles = uiState.cloudProfiles,
            isLoading = uiState.isFeatureActionLoading,
            onSave = viewModel::saveCloudProfile,
            onRestore = viewModel::restoreCloudProfile,
            onDelete = viewModel::deleteCloudProfile,
            onDismiss = { showCloudProfiles = false }
        )
    }

    if (showNotifications) {
        ProfileNotificationsDialog(
            friendships = uiState.friendships,
            feed = uiState.feed,
            profiles = uiState.socialProfiles,
            isLoading = uiState.isFeatureActionLoading,
            onAccept = viewModel::acceptFriendRequest,
            onOpenProfile = { uid ->
                showNotifications = false
                viewModel.viewSocialProfile(uid)
            },
            onDismiss = { showNotifications = false }
        )
    }

    if (showFriends) {
        ProfileFriendsDialog(
            friendships = uiState.friendships,
            profiles = uiState.socialProfiles,
            isLoading = uiState.isFeatureActionLoading,
            onRemove = viewModel::removeFriendship,
            onOpenProfile = { uid ->
                showFriends = false
                viewModel.viewSocialProfile(uid)
            },
            onDismiss = { showFriends = false }
        )
    }

    if (showBlockedPlayers) {
        ProfileBlockedPlayersDialog(
            blockedUids = uiState.blockedUids,
            profiles = uiState.socialProfiles,
            isLoading = uiState.isFeatureActionLoading,
            onUnblock = viewModel::unblockPlayer,
            onDismiss = { showBlockedPlayers = false }
        )
    }

    uiState.deviceStatsGame?.let { game ->
        TopGameDevicesDialog(
            game = game,
            stats = uiState.deviceStats,
            isLoading = uiState.isDeviceStatsLoading,
            onDismiss = viewModel::dismissDeviceStats
        )
    }

    BackHandler(enabled = isViewingLeaderboardProfile) {
        viewModel.closeViewedProfile()
    }

    LaunchedEffect(uiState.messageKey, uiState.errorMessage) {
        uiState.messageKey?.let { key ->
            Toast.makeText(context, profileMessageRes(key), Toast.LENGTH_SHORT).show()
            viewModel.clearTransientMessages()
        }
        uiState.errorMessage?.let { message ->
            Toast.makeText(context, message, Toast.LENGTH_LONG).show()
            viewModel.clearTransientMessages()
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
    ) {
        if (uiState.account == null) {
            AuthContent(
                isLoading = uiState.isAuthLoading,
                topInset = topInset,
                onBackClick = onBackClick,
                onSignIn = viewModel::signIn,
                onCreateAccount = viewModel::createAccount,
                onResetPassword = viewModel::sendPasswordReset,
                onGoogleSignIn = {
                    context.findActivity()?.let(viewModel::signInWithGoogle)
                        ?: Toast.makeText(context, R.string.profile_google_failed, Toast.LENGTH_SHORT).show()
                },
                modifier = Modifier.weight(1f)
            )
        } else {
            LaunchedEffect(uiState.account?.uid, pages.tabs.current) {
                viewModel.onProfileTabSelected(pages.tabs.current.name)
            }
            if (isViewingLeaderboardProfile) {
                ViewedPlayerProfile(
                    profile = uiState.viewedProfile,
                    isLoading = uiState.isViewedProfileLoading,
                    isLoadingMoreGames = uiState.isViewedGamesLoadingMore,
                    hasMoreGames = uiState.hasMoreViewedGames,
                    topInset = topInset,
                    onBack = viewModel::closeViewedProfile,
                    onLoadMoreGames = viewModel::loadMoreViewedGames,
                    onGameClick = { game -> viewModel.openGameDetails(game, onOpenGameDetails) },
                    friendship = uiState.friendships.firstOrNull { it.otherUid == uiState.viewedProfile?.uid },
                    isActionLoading = uiState.isFeatureActionLoading,
                    onAddFriend = { uiState.viewedProfile?.uid?.let(viewModel::sendFriendRequest) },
                    onAcceptFriend = viewModel::acceptFriendRequest,
                    onRemoveFriend = viewModel::removeFriendship,
                    onBlock = { uiState.viewedProfile?.uid?.let(viewModel::blockPlayer) },
                    modifier = Modifier.weight(1f)
                )
            } else {
                Box(modifier = Modifier.weight(1f)) {
                    ProvideGamepadShoulderActions(
                        onPrevious = { pages.tabs.turn(-1, scope, tabFocus) },
                        onNext = { pages.tabs.turn(1, scope, tabFocus) }
                    )
                    CollapsingHeaderLayout(
                        state = pages.bar,
                        list = { pages.tabs.list(pages.tabs.current) },
                        modifier = Modifier.fillMaxSize(),
                        bar = {
                            ScreenTopBar(
                                title = stringResource(R.string.profile_title),
                                onBackClick = onBackClick,
                                modifier = Modifier
                                    .padding(horizontal = ScreenHorizontalPadding)
                                    .padding(top = topInset, bottom = 4.dp),
                                actions = {
                                    ProfileNotificationButton(
                                        pendingCount = uiState.friendships.count {
                                            it.status == FriendshipStatus.PendingIncoming
                                        },
                                        onClick = { showNotifications = true }
                                    )
                                }
                            )
                        },
                        strip = {},
                        pages = {
                            SwipedPages(pages.tabs, swipe = !LocalTvUiEnvironment.current.enabled) { tab, pageModifier ->
                                SwipedPageList(
                                    list = pages.tabs.list(tab),
                                    // Ends behind the bar of tabs, so that nothing looks out from under it.
                                    modifier = pageModifier.drawWithContent {
                                        clipRect(bottom = size.height - (bottomInset + NAV_MARGIN + NAV_TAB_HEIGHT / 2).toPx()) {
                                            this@drawWithContent.drawContent()
                                        }
                                    },
                                    contentPadding = PaddingValues(
                                        start = ScreenHorizontalPadding,
                                        end = ScreenHorizontalPadding,
                                        top = 8.dp,
                                        bottom = bottomInset + 110.dp
                                    ),
                                    verticalArrangement = Arrangement.spacedBy(12.dp)
                                ) {
                                    when (tab) {
                                        ProfileTab.Overview -> {
                                            item {
                                                ProPromoCard(
                                                    variant = ProPromoVariant.PROFILE,
                                                    onLearnMore = onOpenProSettings
                                                )
                                            }
                                            item {
                                                RevealOnEnter(revealKey = "overview-${uiState.account?.uid}") {
                                                    ProfileOverview(
                                                        profile = uiState.profile,
                                                        isLoading = uiState.isProfileLoading,
                                                        photoURL = uiState.account?.photoURL,
                                                        email = uiState.account?.email,
                                                        isActionLoading = uiState.isAuthLoading,
                                                        isProUnlocked = uiState.isProUnlocked,
                                                        rankInsights = uiState.rankInsights,
                                                        onCustomizePro = { showProCustomization = true },
                                                        onShareCard = {
                                                            uiState.profile?.let { profile ->
                                                                PlayerCardSharer.share(context, profile, uiState.rankInsights)
                                                            }
                                                        },
                                                        onUpdateName = viewModel::updateDisplayName,
                                                        onSignOut = {
                                                            viewModel.signOut()
                                                        }
                                                    )
                                                }
                                            }
                                            item {
                                                ProfileFeatureHubCard(
                                                    deviceCount = uiState.devices.size,
                                                    cloudProfileCount = uiState.cloudProfiles.size,
                                                    friendCount = uiState.friendships.count { it.status == FriendshipStatus.Accepted },
                                                    blockedCount = uiState.blockedUids.size,
                                                    onDevices = { showDevices = true },
                                                    onCloudProfiles = { showCloudProfiles = true },
                                                    onFriends = { showFriends = true },
                                                    onBlocked = { showBlockedPlayers = true }
                                                )
                                            }
                                            if (uiState.isProfileLoading && uiState.profile == null) {
                                                item { RecentGamesSkeletonCard() }
                                            } else {
                                                uiState.profile?.games
                                                    .orEmpty()
                                                    .filter { (it.lastPlayedAtMs ?: 0L) > 0L }
                                                    .sortedByDescending { it.lastPlayedAtMs ?: 0L }
                                                    .take(8)
                                                    .takeIf { it.isNotEmpty() }
                                                    ?.let { recentGames ->
                                                        item {
                                                            RevealOnEnter(revealKey = "recent-${recentGames.first().gameKey}") {
                                                                RecentGamesCard(
                                                                    games = recentGames,
                                                                    onGameClick = { game -> viewModel.openGameDetails(game, onOpenGameDetails) }
                                                                )
                                                            }
                                                        }
                                                    }
                                            }
                                        }

                                        ProfileTab.Games -> {
                                            val showGamesSkeleton = uiState.isProfileLoading && uiState.games.isEmpty()
                                            if (showGamesSkeleton) {
                                                items(4, key = { "game-skeleton-$it" }) { GamePlayStatSkeletonRow() }
                                            } else if (uiState.games.isEmpty()) {
                                                item { EmptyProfileState(text = stringResource(R.string.profile_games_empty)) }
                                            } else {
                                                items(uiState.games, key = { it.gameKey }) { game ->
                                                    GamePlayStatRow(
                                                        game = game,
                                                        onClick = { viewModel.openGameDetails(game, onOpenGameDetails) }
                                                    )
                                                }
                                            }
                                        }

                                        ProfileTab.Achievements -> {
                                            item {
                                                AchievementSummaryCard(uiState.achievements)
                                            }
                                            item {
                                                AchievementFilterRow(achievementFilter) { achievementFilter = it }
                                            }
                                            if (!uiState.hasLoadedAchievements && uiState.achievements.isEmpty()) {
                                                items(4, key = { "achievement-skeleton-$it" }) { GamePlayStatSkeletonRow() }
                                            } else {
                                                val visibleAchievements = when (achievementFilter) {
                                                    "unlocked" -> uiState.achievements.filter { it.unlocked }
                                                    "hidden" -> uiState.achievements.filter { it.definition.hidden }
                                                    else -> uiState.achievements
                                                }.sortedWith(compareByDescending<EmuAchievementState> { it.unlocked }.thenBy { it.definition.id })
                                                items(visibleAchievements, key = { it.definition.id }) { achievement ->
                                                    AchievementRow(achievement)
                                                }
                                            }
                                        }

                                        ProfileTab.Leaderboard -> {
                                            item {
                                                RevealOnEnter(revealKey = "leaderboard-search") {
                                                    PlayerSearchField(
                                                        query = uiState.leaderboardSearchQuery,
                                                        isLoading = uiState.isPlayerSearchLoading,
                                                        onQueryChange = viewModel::updatePlayerSearch,
                                                        onRefresh = viewModel::refreshLeaderboard
                                                    )
                                                }
                                            }
                                            val isSearching = uiState.leaderboardSearchQuery.trim().length >= 2
                                            val visibleEntries = if (isSearching) uiState.searchResults else uiState.leaderboard
                                            val showLeaderboardSkeleton = visibleEntries.isEmpty() && (
                                                if (isSearching) uiState.isPlayerSearchLoading
                                                else uiState.isLeaderboardLoading || !uiState.hasLoadedLeaderboard
                                            )
                                            if (showLeaderboardSkeleton) {
                                                items(if (isSearching) 3 else 6, key = { "leaderboard-skeleton-$it" }) {
                                                    LeaderboardRowSkeleton()
                                                }
                                            } else if (isSearching && !uiState.isPlayerSearchLoading && visibleEntries.isEmpty()) {
                                                item { EmptyProfileState(text = stringResource(R.string.profile_leaderboard_no_results)) }
                                            } else if (!isSearching && visibleEntries.isEmpty()) {
                                                item { EmptyProfileState(text = stringResource(R.string.profile_leaderboard_empty)) }
                                            } else {
                                                items(visibleEntries, key = { it.uid }) { entry ->
                                                    LeaderboardRow(
                                                        entry = entry,
                                                        currentUid = uiState.account?.uid,
                                                        onClick = {
                                                            if (entry.uid == uiState.account?.uid) {
                                                                pages.tabs.goTo(ProfileTab.Overview, scope)
                                                            } else {
                                                                viewModel.viewLeaderboardProfile(entry)
                                                            }
                                                        }
                                                    )
                                                }
                                            }
                                            if (!isSearching && uiState.hasMoreLeaderboard && uiState.leaderboard.isNotEmpty()) {
                                                item {
                                                    LaunchedEffect(uiState.leaderboard.size) { viewModel.loadMoreLeaderboard() }
                                                    LeaderboardRowSkeleton()
                                                }
                                            }
                                        }

                                        ProfileTab.TopGames -> {
                                            item {
                                                RevealOnEnter(revealKey = "top-games-header-${uiState.account?.uid}") {
                                                    ProfileTopGamesHeader(
                                                        period = uiState.topGamesPeriod,
                                                        totalGames = uiState.topGamesTotalGames,
                                                        totalPlayTimeMs = uiState.topGamesTotalPlayTimeMs,
                                                        totalPlayers = uiState.topGamesTotalPlayers,
                                                        updatedAtMs = uiState.topGamesUpdatedAtMs,
                                                        isLoading = uiState.isTopGamesLoading || !uiState.hasLoadedTopGames,
                                                        query = uiState.topGamesQuery,
                                                        onPeriodChange = viewModel::selectTopGamesPeriod,
                                                        onQueryChange = viewModel::updateTopGamesQuery,
                                                        onRefresh = { viewModel.refreshTopGames(forceRefresh = true) }
                                                    )
                                                }
                                            }
                                            item {
                                                RevealOnEnter(revealKey = "top-games-controls") {
                                                    TopGamesSortRow(
                                                        sort = uiState.topGamesSort,
                                                        onSortChange = viewModel::updateTopGamesSort
                                                    )
                                                }
                                            }
                                            val visibleTopGames = sortedTopGames(
                                                entries = uiState.topGames,
                                                sort = uiState.topGamesSort,
                                                query = uiState.topGamesQuery
                                            )
                                            if (uiState.topGames.isEmpty() && (uiState.isTopGamesLoading || !uiState.hasLoadedTopGames)) {
                                                items(6, key = { "top-games-skeleton-$it" }) { TopGameStatSkeletonRow() }
                                            } else if (visibleTopGames.isEmpty()) {
                                                item { EmptyProfileState(text = stringResource(R.string.profile_top_games_empty)) }
                                            } else {
                                                itemsIndexed(visibleTopGames, key = { _, game -> game.key }) { index, game ->
                                                    TopGameStatRow(
                                                        game = game,
                                                        rank = index + 1,
                                                        ownStat = ownGamesByKey[game.key],
                                                        onDevicesClick = { viewModel.openDeviceStats(game) },
                                                        onClick = { viewModel.openTopGameDetails(game, onOpenGameDetails) }
                                                    )
                                                }
                                            }
                                        }

                                        ProfileTab.Stats -> {
                                            item {
                                                RevealOnEnter(revealKey = "profile-stats-${uiState.account?.uid}") {
                                                    AdvancedStatsContent(
                                                        isProUnlocked = uiState.isProUnlocked,
                                                        isLoading = uiState.isActivityLoading,
                                                        hasAttemptedLoad = uiState.hasAttemptedActivityLoad,
                                                        isProfileLoading = uiState.isProfileLoading,
                                                        activity = uiState.activity,
                                                        rankInsights = uiState.rankInsights,
                                                        profile = uiState.profile,
                                                        onRefresh = viewModel::loadActivity
                                                    )
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    )
                    ProfileBottomNav(
                        state = pages.tabs,
                        focus = tabFocus,
                        onSelect = { pages.tabs.goTo(it, scope) },
                        modifier = Modifier
                            .align(Alignment.BottomCenter)
                            .padding(horizontal = ScreenHorizontalPadding)
                            .padding(bottom = bottomInset + NAV_MARGIN)
                    )
                }
            }
        }
    }
}

/**
 * The tabs over the foot of the pages: a row of icons on a phone, and on a tablet the whole width with the names. One
 * highlight goes along with the pages, as in the strips of the other screens.
 */
@Composable
private fun ProfileBottomNav(
    state: PagedTabsState<ProfileTab>,
    focus: FocusRequester,
    onSelect: (ProfileTab) -> Unit,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(28.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 4.dp,
        border = profileCardBorder()
    ) {
        BoxWithConstraints(contentAlignment = Alignment.Center) {
            val tablet = LocalConfiguration.current.smallestScreenWidthDp >= 600
            val density = LocalDensity.current
            val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
            val tabs = state.tabs
            val tabWidth = if (tablet) {
                ((maxWidth - NAV_PADDING * 2 - NAV_TAB_GAP * tabs.lastIndex) / tabs.size).coerceAtLeast(NAV_TAB_WIDTH)
            } else {
                NAV_TAB_WIDTH
            }
            val scroll = rememberScrollState()
            val bounds = remember(tabs, density, rtl, tabWidth) {
                with(density) {
                    val step = (tabWidth + NAV_TAB_GAP).toPx()
                    TabBounds(
                        FloatArray(tabs.size) { step * if (rtl) tabs.lastIndex - it else it },
                        FloatArray(tabs.size) { tabWidth.toPx() }
                    )
                }
            }
            SideEffect { if (state.bounds != bounds) state.bounds = bounds }
            // A gamepad's focus that stands on the tabs goes on to the one that opens.
            var focused by remember { mutableStateOf(false) }
            LaunchedEffect(state) {
                snapshotFlow { state.current }.drop(1).collect {
                    withFrameNanos { }
                    if (focused) runCatching { focus.requestFocus() }
                }
            }
            LaunchedEffect(state.current, scroll.maxValue, bounds) {
                val at = tabs.indexOf(state.current).coerceAtLeast(0)
                val centre = with(density) { NAV_PADDING.toPx() + (tabWidth + NAV_TAB_GAP).toPx() * at + tabWidth.toPx() / 2 }
                scroll.animateScrollTo((centre - scroll.viewportSize / 2f).roundToInt().coerceIn(0, scroll.maxValue))
            }
            Box(
                modifier = Modifier
                    .scrollEdgeFade(
                        fadeStart = { if (rtl) scroll.canScrollForward else scroll.canScrollBackward },
                        fadeEnd = { if (rtl) scroll.canScrollBackward else scroll.canScrollForward }
                    )
                    .horizontalScroll(scroll)
                    .padding(NAV_PADDING)
            ) {
                Box(
                    Modifier
                        .align(AbsoluteAlignment.TopLeft)
                        .absoluteOffset { IntOffset(state.mark(bounds).left.roundToInt(), 0) }
                        .size(width = tabWidth, height = NAV_TAB_HEIGHT)
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.16f), neonShape(22.dp))
                )
                Row(Modifier.onFocusChanged { focused = it.hasFocus }, horizontalArrangement = Arrangement.spacedBy(NAV_TAB_GAP)) {
                    tabs.forEachIndexed { index, tab ->
                        Surface(
                            selected = tab == state.current,
                            onClick = { onSelect(tab) },
                            modifier = Modifier
                                .size(width = tabWidth, height = NAV_TAB_HEIGHT)
                                .then(if (tab == state.current) Modifier.focusRequester(focus) else Modifier),
                            shape = neonShape(22.dp),
                            color = Color.Transparent
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                NavTabFace(tab, tabWidth, MaterialTheme.colorScheme.onSurfaceVariant)
                                NavTabFace(
                                    tab, tabWidth, MaterialTheme.colorScheme.primary,
                                    Modifier
                                        .clearAndSetSemantics { }
                                        .graphicsLayer {
                                            val away = abs(state.mark(bounds).left - bounds.left[index]) / bounds.width[index]
                                            alpha = (1f - away).coerceIn(0f, 1f)
                                        }
                                )
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun NavTabFace(tab: ProfileTab, width: Dp, color: Color, modifier: Modifier = Modifier) {
    val title = stringResource(tab.titleRes())
    when {
        width >= NAV_TAB_WIDE_WIDTH -> Row(
            modifier = modifier.padding(horizontal = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(tab.icon(), null, tint = color, modifier = Modifier.size(22.dp))
            Text(title, color = color, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        width >= NAV_TAB_NAMED_WIDTH -> Column(
            modifier = modifier.padding(horizontal = 4.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Icon(tab.icon(), null, tint = color, modifier = Modifier.size(22.dp))
            Text(title, color = color, style = MaterialTheme.typography.labelSmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        else -> Icon(tab.icon(), title, tint = color, modifier = modifier.size(26.dp))
    }
}

private val NAV_TAB_WIDTH = 60.dp
/** From here on a tab has its name under the icon, and from the next one beside it. */
private val NAV_TAB_NAMED_WIDTH = 84.dp
private val NAV_TAB_WIDE_WIDTH = 140.dp
private val NAV_TAB_HEIGHT = 56.dp
private val NAV_TAB_GAP = 6.dp
private val NAV_MARGIN = 12.dp
private val NAV_PADDING = 6.dp

@Composable
private fun AuthContent(
    isLoading: Boolean,
    topInset: androidx.compose.ui.unit.Dp,
    onBackClick: () -> Unit,
    onSignIn: (String, String) -> Unit,
    onCreateAccount: (String, String, String) -> Unit,
    onResetPassword: (String) -> Unit,
    onGoogleSignIn: () -> Unit,
    modifier: Modifier = Modifier
) {
    var email by rememberSaveable { mutableStateOf("") }
    var password by rememberSaveable { mutableStateOf("") }
    var displayName by rememberSaveable { mutableStateOf("") }
    var createMode by rememberSaveable { mutableStateOf(false) }
    var withGoogle by rememberSaveable { mutableStateOf(false) }

    FadingLazyColumn(
        modifier = modifier,
        contentPadding = PaddingValues(
            start = ScreenHorizontalPadding,
            end = ScreenHorizontalPadding,
            top = topInset,
            bottom = 28.dp
        ),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        item {
            ScreenTopBar(
                title = stringResource(R.string.profile_title),
                onBackClick = onBackClick
            )
        }
        item {
            Surface(
                modifier = Modifier.fillMaxWidth(),
                shape = neonShape(22.dp),
                color = MaterialTheme.colorScheme.surface,
                tonalElevation = 2.dp,
                border = profileCardBorder()
            ) {
                Column(
                    modifier = Modifier
                        .padding(18.dp)
                        .animateContentSize(
                            animationSpec = tween(
                                durationMillis = 260,
                                easing = FastOutSlowInEasing
                            )
                        ),
                    verticalArrangement = Arrangement.spacedBy(14.dp)
                ) {
                    Text(
                        text = stringResource(R.string.profile_auth_title),
                        style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    AnimatedVisibility(
                        visible = createMode,
                        enter = fadeIn(animationSpec = tween(160)) + expandVertically(
                            animationSpec = tween(260, easing = FastOutSlowInEasing)
                        ),
                        exit = fadeOut(animationSpec = tween(120)) + shrinkVertically(
                            animationSpec = tween(220, easing = FastOutSlowInEasing)
                        )
                    ) {
                        OutlinedTextField(
                            value = displayName,
                            onValueChange = { displayName = it },
                            modifier = Modifier.fillMaxWidth(),
                            singleLine = true,
                            shape = neonShape(20.dp),
                            label = { Text(stringResource(R.string.profile_display_name)) },
                            leadingIcon = { Icon(Icons.Rounded.Person, contentDescription = null) }
                        )
                    }
                    OutlinedTextField(
                        value = email,
                        onValueChange = { email = it },
                        modifier = Modifier.fillMaxWidth(),
                        singleLine = true,
                        shape = neonShape(20.dp),
                        label = { Text(stringResource(R.string.profile_email)) },
                        leadingIcon = { Icon(Icons.Rounded.Email, contentDescription = null) }
                    )
                    SyncedOutlinedSecureTextField(
                        value = password,
                        onValueChange = { password = it },
                        modifier = Modifier.fillMaxWidth(),
                        shape = neonShape(20.dp),
                        label = { Text(stringResource(R.string.profile_password)) },
                        leadingIcon = { Icon(Icons.AutoMirrored.Rounded.Login, contentDescription = null) }
                    )
                    Button(
                        shape = neonButtonShape(),
                        enabled = !isLoading,
                        onClick = {
                            withGoogle = false
                            if (createMode) {
                                onCreateAccount(email, password, displayName)
                            } else {
                                onSignIn(email, password)
                            }
                        },
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        if (isLoading && !withGoogle) {
                            CircularProgressIndicator(modifier = Modifier.size(18.dp), strokeWidth = 2.dp)
                            Spacer(Modifier.width(10.dp))
                        }
                        Text(stringResource(if (createMode) R.string.profile_create_account else R.string.profile_sign_in))
                    }
                    OutlinedButton(
                        shape = neonButtonShape(),
                        enabled = !isLoading,
                        onClick = {
                            withGoogle = true
                            onGoogleSignIn()
                        },
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        if (isLoading && withGoogle) {
                            CircularProgressIndicator(modifier = Modifier.size(24.dp).padding(3.dp), strokeWidth = 2.dp)
                        } else {
                            Icon(Icons.Rounded.AccountCircle, contentDescription = null)
                        }
                        Spacer(Modifier.width(8.dp))
                        Text(stringResource(R.string.profile_google_sign_in))
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        TextButton(onClick = { createMode = !createMode }) {
                            Text(stringResource(if (createMode) R.string.profile_have_account else R.string.profile_need_account))
                        }
                        TextButton(enabled = email.isNotBlank() && !isLoading, onClick = { onResetPassword(email) }) {
                            Text(stringResource(R.string.profile_reset_password))
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ViewedPlayerProfile(
    profile: PlayerProfile?,
    isLoading: Boolean,
    isLoadingMoreGames: Boolean,
    hasMoreGames: Boolean,
    topInset: androidx.compose.ui.unit.Dp,
    onBack: () -> Unit,
    onLoadMoreGames: () -> Unit,
    onGameClick: (PlayerGamePlayStat) -> Unit,
    friendship: ProfileFriendship?,
    isActionLoading: Boolean,
    onAddFriend: () -> Unit,
    onAcceptFriend: (String) -> Unit,
    onRemoveFriend: (String) -> Unit,
    onBlock: () -> Unit,
    modifier: Modifier = Modifier
) {
    FadingLazyColumn(
        modifier = modifier,
        contentPadding = PaddingValues(
            start = ScreenHorizontalPadding,
            end = ScreenHorizontalPadding,
            top = topInset,
            bottom = 18.dp
        ),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        item {
            ScreenTopBar(
                title = stringResource(R.string.profile_title),
                onBackClick = onBack
            )
        }

        if (isLoading) {
            item { ReadOnlyProfileSkeletonCard() }
            items(3) { GamePlayStatSkeletonRow() }
        } else if (profile == null) {
            item { EmptyProfileState(text = stringResource(R.string.profile_player_not_found)) }
        } else {
            item {
                ReadOnlyProfileCard(profile = profile)
            }
            item {
                PlayerSocialActions(
                    friendship = friendship,
                    isLoading = isActionLoading,
                    onAddFriend = onAddFriend,
                    onAcceptFriend = onAcceptFriend,
                    onRemoveFriend = onRemoveFriend,
                    onBlock = onBlock
                )
            }
            if (profile.games.isNotEmpty()) {
                item {
                    Text(
                        text = stringResource(R.string.profile_tab_games),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onBackground,
                        modifier = Modifier.padding(top = 4.dp)
                    )
                }
                items(profile.games, key = { it.gameKey }) { game ->
                    GamePlayStatRow(game = game, onClick = { onGameClick(game) })
                }
                if (hasMoreGames) {
                    item {
                        LaunchedEffect(profile.games.size) { onLoadMoreGames() }
                        GamePlayStatSkeletonRow()
                    }
                } else if (isLoadingMoreGames) {
                    item { GamePlayStatSkeletonRow() }
                }
            }
        }
    }
}

@Composable
private fun ReadOnlyProfileCard(profile: PlayerProfile) {
    val accent = profileAccentColor(profile.profileAccent)
    var showDevice by rememberSaveable(profile.uid) { mutableStateOf(false) }
    if (showDevice && profile.publicDevice != null) {
        PublicDeviceDialog(profile.publicDevice, onDismiss = { showDevice = false })
    }
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(28.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = if (profile.isProMember) BorderStroke(1.dp, accent.copy(alpha = 0.72f)) else profileCardBorder()
    ) {
        Column {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp)
            ) {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (profile.isProMember) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.End
                    ) {
                        ProBadge(accent)
                    }
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                Box(
                    modifier = Modifier
                        .size(72.dp)
                        .clip(CircleShape)
                        .background(if (profile.isProMember) accent.copy(alpha = 0.22f) else MaterialTheme.colorScheme.primary.copy(alpha = 0.12f))
                        .padding(if (profile.isProMember) 3.dp else 0.dp)
                        .clip(CircleShape),
                    contentAlignment = Alignment.Center
                ) {
                    BitmapPathImage(
                        imagePath = profile.photoURL,
                        contentDescription = profile.displayName,
                        modifier = Modifier.fillMaxSize(),
                        contentScale = ContentScale.Crop,
                        fallback = {
                            Icon(
                                imageVector = Icons.Rounded.Person,
                                contentDescription = null,
                                tint = MaterialTheme.colorScheme.primary,
                                modifier = Modifier.size(38.dp)
                            )
                        }
                    )
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = profile.displayName,
                        style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    profile.playerTag.takeIf { it.isNotBlank() }?.let { tag ->
                        Text(
                            text = tag,
                            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
                            color = if (profile.isProMember) accent else MaterialTheme.colorScheme.primary
                        )
                    }
                }
                if (profile.publicDevice != null) {
                    IconButton(onClick = { showDevice = true }) {
                        Icon(
                            imageVector = Icons.Rounded.Devices,
                            contentDescription = stringResource(R.string.profile_device_show),
                            tint = MaterialTheme.colorScheme.primary
                        )
                    }
                }
            }
            }

            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))

            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                StatChip(
                    icon = Icons.Rounded.Schedule,
                    label = stringResource(R.string.profile_total_time),
                    value = formatDuration(profile.totalPlayTimeMs),
                    modifier = Modifier.weight(1f)
                )
                StatChip(
                    icon = Icons.Rounded.SportsEsports,
                    label = stringResource(R.string.profile_games_played),
                    value = profile.gamesPlayed.toString(),
                    modifier = Modifier.weight(1f)
                )
            }
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                StatChip(
                    icon = Icons.Rounded.EmojiEvents,
                    label = stringResource(R.string.profile_tab_achievements),
                    value = profile.achievementCount.toString(),
                    modifier = Modifier.weight(1f)
                )
                StatChip(
                    icon = Icons.Rounded.Leaderboard,
                    label = stringResource(R.string.settings_ra_points_label),
                    value = profile.achievementPoints.toString(),
                    modifier = Modifier.weight(1f)
                )
            }
            }
            FavoriteGamesShowcase(
                profile = profile,
                modifier = Modifier.padding(bottom = 16.dp),
                contentPadding = PaddingValues(horizontal = 16.dp)
            )
        }
    }
}

@Composable
private fun PlayerSocialActions(
    friendship: ProfileFriendship?,
    isLoading: Boolean,
    onAddFriend: () -> Unit,
    onAcceptFriend: (String) -> Unit,
    onRemoveFriend: (String) -> Unit,
    onBlock: () -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(22.dp),
        color = MaterialTheme.colorScheme.surface,
        border = profileCardBorder()
    ) {
        Row(
            modifier = Modifier.padding(12.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Button(
                shape = neonButtonShape(),
                enabled = !isLoading && friendship?.status != FriendshipStatus.PendingOutgoing,
                onClick = {
                    when (friendship?.status) {
                        FriendshipStatus.PendingIncoming -> onAcceptFriend(friendship.id)
                        FriendshipStatus.Accepted -> onRemoveFriend(friendship.id)
                        FriendshipStatus.PendingOutgoing -> Unit
                        null -> onAddFriend()
                    }
                },
                modifier = Modifier.weight(1f)
            ) {
                Icon(
                    imageVector = if (friendship?.status == FriendshipStatus.Accepted) Icons.Rounded.CheckCircle else Icons.Rounded.PersonAdd,
                    contentDescription = null,
                    modifier = Modifier.size(18.dp)
                )
                Spacer(Modifier.width(8.dp))
                Text(
                    text = stringResource(when (friendship?.status) {
                        FriendshipStatus.PendingIncoming -> R.string.profile_friend_accept
                        FriendshipStatus.PendingOutgoing -> R.string.profile_friend_pending
                        FriendshipStatus.Accepted -> R.string.profile_friend_remove
                        null -> R.string.profile_friend_add
                    }),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            IconButton(enabled = !isLoading, onClick = onBlock) {
                Icon(Icons.Rounded.Block, contentDescription = stringResource(R.string.profile_block_player))
            }
        }
    }
}

@Composable
private fun ProfileFeatureHubCard(
    deviceCount: Int,
    cloudProfileCount: Int,
    friendCount: Int,
    blockedCount: Int,
    onDevices: () -> Unit,
    onCloudProfiles: () -> Unit,
    onFriends: () -> Unit,
    onBlocked: () -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 1.dp,
        border = profileCardBorder()
    ) {
        Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(
                text = stringResource(R.string.profile_features_title),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold)
            )
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedButton(
                    shape = neonButtonShape(),onClick = onDevices, modifier = Modifier.weight(1f)) {
                    Icon(Icons.Rounded.Devices, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(7.dp))
                    Text(stringResource(R.string.profile_devices_count, deviceCount), maxLines = 1)
                }
                OutlinedButton(
                    shape = neonButtonShape(),onClick = onCloudProfiles, modifier = Modifier.weight(1f)) {
                    Icon(Icons.Rounded.CloudSync, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(7.dp))
                    Text(stringResource(R.string.profile_cloud_count, cloudProfileCount), maxLines = 1)
                }
            }
            OutlinedButton(
                shape = neonButtonShape(),onClick = onFriends, modifier = Modifier.fillMaxWidth()) {
                Icon(Icons.Rounded.Person, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(8.dp))
                Text(
                    stringResource(R.string.profile_friends_title),
                    modifier = Modifier.weight(1f),
                    textAlign = TextAlign.Start
                )
                Text(friendCount.toString())
            }
            OutlinedButton(
                shape = neonButtonShape(),onClick = onBlocked, modifier = Modifier.fillMaxWidth()) {
                Icon(Icons.Rounded.Block, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(8.dp))
                Text(
                    stringResource(R.string.profile_blocked_title),
                    modifier = Modifier.weight(1f),
                    textAlign = TextAlign.Start
                )
                Text(blockedCount.toString())
            }
        }
    }
}

@Composable
private fun ProfileNotificationButton(pendingCount: Int, onClick: () -> Unit) {
    Box {
        IconButton(onClick = onClick) {
            Icon(
                imageVector = Icons.Rounded.Notifications,
                contentDescription = stringResource(R.string.profile_social_center_title),
                tint = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
        if (pendingCount > 0) {
            Surface(
                modifier = Modifier.align(Alignment.TopEnd),
                shape = CircleShape,
                color = MaterialTheme.colorScheme.error,
                contentColor = MaterialTheme.colorScheme.onError
            ) {
                Text(
                    text = pendingCount.coerceAtMost(99).toString(),
                    style = MaterialTheme.typography.labelSmall.copy(fontWeight = FontWeight.Bold),
                    modifier = Modifier.padding(horizontal = 5.dp, vertical = 1.dp)
                )
            }
        }
    }
}

@Composable
private fun AchievementSummaryCard(achievements: List<EmuAchievementState>) {
    val unlocked = achievements.filter { it.unlocked }
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.5f),
        border = profileCardBorder()
    ) {
        Row(
            modifier = Modifier.padding(18.dp),
            horizontalArrangement = Arrangement.spacedBy(14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(Icons.Rounded.EmojiEvents, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(34.dp))
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(stringResource(R.string.profile_tab_achievements), style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold), color = MaterialTheme.colorScheme.onSurface)
                Text(
                    stringResource(R.string.achievement_summary_format, unlocked.size, achievements.size, unlocked.sumOf { it.definition.points }),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
    }
}

@Composable
private fun AchievementFilterRow(selected: String, onSelect: (String) -> Unit) {
    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        listOf(
            "all" to R.string.achievement_filter_all,
            "unlocked" to R.string.achievement_filter_unlocked,
            "hidden" to R.string.achievement_filter_hidden
        ).forEach { (key, label) ->
            FilterChip(
                shape = neonChipShape(),
                selected = selected == key,
                onClick = { onSelect(key) },
                label = { Text(stringResource(label), maxLines = 1) },
                colors = premiumFilterChipColors(),
                modifier = Modifier.weight(1f)
            )
        }
    }
}

@Composable
private fun AchievementRow(state: EmuAchievementState) {
    val hideDetails = state.definition.hidden && !state.unlocked
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(22.dp),
        color = MaterialTheme.colorScheme.surface,
        border = profileCardBorder(alpha = if (state.unlocked) 0.8f else 0.45f)
    ) {
        Row(
            modifier = Modifier.padding(14.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Surface(
                modifier = Modifier.size(48.dp),
                shape = CircleShape,
                color = if (state.unlocked) MaterialTheme.colorScheme.primary.copy(alpha = 0.16f) else MaterialTheme.colorScheme.surfaceVariant
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(
                        if (hideDetails) Icons.Rounded.Block else Icons.Rounded.EmojiEvents,
                        contentDescription = null,
                        tint = if (state.unlocked) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(5.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        text = if (hideDetails) stringResource(R.string.achievement_hidden_title) else achievementTitle(state.definition),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                        modifier = Modifier.weight(1f)
                    )
                    Text(stringResource(R.string.achievement_points_format, state.definition.points), style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary)
                }
                Text(
                    text = if (hideDetails) stringResource(R.string.achievement_hidden_description) else achievementDescription(state.definition),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                LinearProgressIndicator(
                    progress = { if (hideDetails) 0f else state.progressFraction },
                    modifier = Modifier.fillMaxWidth()
                )
                if (!hideDetails) {
                    Text(
                        stringResource(R.string.achievement_progress_format, state.progress, state.definition.target),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
        }
    }
}

@Composable
private fun achievementTitle(definition: EmuAchievementDefinition): String {
    if (!definition.templatedText) return stringResource(definition.titleRes)
    return if (definition.textArgument != null) {
        stringResource(definition.titleRes, definition.textArgument)
    } else {
        stringResource(definition.titleRes, definition.target)
    }
}

@Composable
private fun achievementDescription(definition: EmuAchievementDefinition): String {
    if (!definition.templatedText) return stringResource(definition.descriptionRes)
    return if (definition.textArgument != null) {
        stringResource(definition.descriptionRes, definition.textArgument, definition.target)
    } else {
        stringResource(definition.descriptionRes, definition.target)
    }
}

@Composable
private fun ProfileNotificationsDialog(
    friendships: List<ProfileFriendship>,
    feed: List<ProfileFeedEvent>,
    profiles: Map<String, PlayerProfile>,
    isLoading: Boolean,
    onAccept: (String) -> Unit,
    onOpenProfile: (String) -> Unit,
    onDismiss: () -> Unit
) {
    val incoming = friendships.filter { it.status == FriendshipStatus.PendingIncoming }
    ProfileFeatureDialog(title = stringResource(R.string.profile_social_center_title), onDismiss = onDismiss) {
        Text(stringResource(R.string.profile_friend_requests), style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold))
        if (incoming.isEmpty()) Text(stringResource(R.string.profile_friend_requests_empty), color = MaterialTheme.colorScheme.onSurfaceVariant)
        incoming.forEach { relation ->
            SocialIdentityRow(
                uid = relation.otherUid,
                profile = profiles[relation.otherUid],
                onOpen = { onOpenProfile(relation.otherUid) },
                action = {
                    Button(
                        shape = neonButtonShape(),enabled = !isLoading, onClick = { onAccept(relation.id) }) {
                        Text(stringResource(R.string.profile_friend_accept))
                    }
                }
            )
        }
        if (feed.isNotEmpty()) {
            HorizontalDivider()
            Text(stringResource(R.string.profile_recent_events), style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold))
            feed.take(5).forEach { event ->
                Text(
                    text = when (event.type) {
                        "achievement_unlocked" -> stringResource(R.string.profile_event_achievement)
                        else -> event.gameTitle ?: event.type
                    },
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
        TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
    }
}

@Composable
private fun ProfileFriendsDialog(
    friendships: List<ProfileFriendship>,
    profiles: Map<String, PlayerProfile>,
    isLoading: Boolean,
    onRemove: (String) -> Unit,
    onOpenProfile: (String) -> Unit,
    onDismiss: () -> Unit
) {
    val accepted = friendships.filter { it.status == FriendshipStatus.Accepted }
    ProfileFeatureDialog(title = stringResource(R.string.profile_friends_title), onDismiss = onDismiss) {
        if (accepted.isEmpty()) Text(stringResource(R.string.profile_friends_empty), color = MaterialTheme.colorScheme.onSurfaceVariant)
        accepted.forEach { relation ->
            var showMenu by remember { mutableStateOf(false) }
            var showConfirm by remember { mutableStateOf(false) }
            if (showConfirm) {
                com.sbro.emucorex.ui.common.AppAlertDialog(
                    onDismissRequest = { showConfirm = false },
                    title = { Text(stringResource(R.string.profile_friend_remove_title)) },
                    text = { Text(stringResource(R.string.profile_friend_remove_confirm, profiles[relation.otherUid]?.displayName ?: relation.otherUid.take(8))) },
                    confirmButton = {
                        TextButton(enabled = !isLoading, onClick = { showConfirm = false; onRemove(relation.id) }) {
                            Text(stringResource(R.string.profile_friend_remove_action), color = MaterialTheme.colorScheme.error)
                        }
                    },
                    dismissButton = { TextButton(onClick = { showConfirm = false }) { Text(stringResource(R.string.cancel)) } }
                )
            }
            SocialIdentityRow(
                uid = relation.otherUid,
                profile = profiles[relation.otherUid],
                onOpen = { onOpenProfile(relation.otherUid) },
                action = {
                    Box {
                        IconButton(enabled = !isLoading, onClick = { showMenu = true }) {
                            Icon(Icons.Rounded.MoreVert, contentDescription = stringResource(R.string.profile_friend_remove_title))
                        }
                        AppMenu(expanded = showMenu, onDismissRequest = { showMenu = false }, minWidth = 200.dp) {
                            AppMenuItem(
                                text = stringResource(R.string.profile_friend_remove_action),
                                icon = Icons.Rounded.Delete,
                                danger = true,
                                onClick = { showMenu = false; showConfirm = true }
                            )
                        }
                    }
                }
            )
        }
        TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
    }
}

@Composable
private fun ProfileBlockedPlayersDialog(
    blockedUids: List<String>,
    profiles: Map<String, PlayerProfile>,
    isLoading: Boolean,
    onUnblock: (String) -> Unit,
    onDismiss: () -> Unit
) {
    ProfileFeatureDialog(title = stringResource(R.string.profile_blocked_title), onDismiss = onDismiss) {
        if (blockedUids.isEmpty()) Text(stringResource(R.string.profile_blocked_empty), color = MaterialTheme.colorScheme.onSurfaceVariant)
        blockedUids.forEach { uid ->
            SocialIdentityRow(
                uid = uid,
                profile = profiles[uid],
                action = {
                    OutlinedButton(
                        shape = neonButtonShape(),enabled = !isLoading, onClick = { onUnblock(uid) }) {
                        Icon(Icons.Rounded.LockOpen, contentDescription = null, modifier = Modifier.size(17.dp))
                        Spacer(Modifier.width(6.dp))
                        Text(stringResource(R.string.profile_unblock_player))
                    }
                }
            )
        }
        TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
    }
}

@Composable
private fun SocialIdentityRow(
    uid: String,
    profile: PlayerProfile?,
    onOpen: (() -> Unit)? = null,
    action: @Composable () -> Unit
) {
    Surface(
        onClick = onOpen ?: {},
        enabled = onOpen != null,
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.5f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))
    ) {
        Row(modifier = Modifier.fillMaxWidth().padding(12.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Icon(Icons.Rounded.Person, contentDescription = null, tint = MaterialTheme.colorScheme.primary)
            Column(modifier = Modifier.weight(1f)) {
                Text(profile?.displayName ?: stringResource(R.string.profile_player), style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold), maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(profile?.playerTag?.takeIf { it.isNotBlank() } ?: uid.take(8).uppercase(Locale.ROOT), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            action()
        }
    }
}

@Composable
private fun ProfileDevicesDialog(
    devices: List<PlayerDevice>,
    isLoading: Boolean,
    onSetPublic: (String, Boolean) -> Unit,
    onDelete: (String) -> Unit,
    onDismiss: () -> Unit
) {
    ProfileFeatureDialog(title = stringResource(R.string.profile_devices_title), onDismiss = onDismiss) {
        Text(stringResource(R.string.profile_devices_description), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        if (devices.isEmpty()) {
            Text(stringResource(R.string.profile_devices_empty), style = MaterialTheme.typography.bodyMedium)
        }
        devices.forEach { device ->
            Surface(shape = neonShape(18.dp), color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f), border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))) {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Rounded.Devices, contentDescription = null, tint = MaterialTheme.colorScheme.primary)
                        Spacer(Modifier.width(9.dp))
                        Text(device.displayName, style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold), modifier = Modifier.weight(1f))
                        if (device.isCurrent) Text(stringResource(R.string.profile_device_current), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.primary)
                    }
                    Text(listOf(device.soc, device.gpuModel.ifBlank { device.gpuFamily }, device.androidVersion).filter { it.isNotBlank() }.joinToString(" · "), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                        OutlinedButton(
                            shape = neonButtonShape(),
                            enabled = !isLoading,
                            onClick = { onSetPublic(device.deviceId, !device.isPublic) },
                            modifier = Modifier.weight(1f)
                        ) {
                            Text(stringResource(if (device.isPublic) R.string.profile_device_make_private else R.string.profile_device_make_public))
                        }
                        if (!device.isCurrent) {
                            IconButton(
                                enabled = !isLoading,
                                onClick = { onDelete(device.deviceId) }
                            ) {
                                Icon(Icons.Rounded.Delete, contentDescription = stringResource(R.string.profile_device_delete), tint = MaterialTheme.colorScheme.error)
                            }
                        }
                    }
                }
            }
        }
        TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
    }
}

@Composable
internal fun CloudProfilesDialog(
    profiles: List<CloudEmulatorProfile> = emptyList(),
    isLoading: Boolean = false,
    onSave: (String, String?) -> Unit = { _, _ -> },
    onRestore: (String) -> Unit = {},
    onDelete: (String) -> Unit = {},
    onDismiss: () -> Unit,
    firebaseAvailable: Boolean = true,
    initialDrive: Boolean = false
) {
    var name by rememberSaveable { mutableStateOf("") }
    var pendingRestore by rememberSaveable { mutableStateOf<String?>(null) }
    var cloudTab by rememberSaveable { mutableIntStateOf(if (initialDrive) 1 else 0) }
    ProfileFeatureDialog(title = stringResource(R.string.profile_cloud_title), onDismiss = onDismiss) {
        if (firebaseAvailable) Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(
                shape = neonChipShape(), selected = cloudTab == 0, onClick = { cloudTab = 0 }, colors = premiumFilterChipColors(), label = { Text(stringResource(R.string.drive_settings_tab)) })
            FilterChip(
                shape = neonChipShape(), selected = cloudTab == 1, onClick = { cloudTab = 1 }, colors = premiumFilterChipColors(), label = { Text(stringResource(R.string.drive_title)) })
        }
        if (cloudTab == 1 || !firebaseAvailable) {
            DriveBackupPanel()
            TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
            return@ProfileFeatureDialog
        }
        Text(stringResource(R.string.profile_cloud_description), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        OutlinedTextField(
            value = name,
            onValueChange = { name = it.take(64) },
            modifier = Modifier.fillMaxWidth(),
            singleLine = true,
            shape = neonShape(18.dp),
            label = { Text(stringResource(R.string.profile_cloud_name)) }
        )
        Button(
            shape = neonButtonShape(),
            enabled = !isLoading && name.trim().isNotEmpty() && profiles.size < 5,
            onClick = { onSave(name, null); name = "" },
            modifier = Modifier.fillMaxWidth()
        ) { Text(stringResource(R.string.profile_cloud_save_current)) }
        profiles.forEach { profile ->
            Surface(shape = neonShape(18.dp), color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f), border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f))) {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(profile.name, style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold))
                    Text(stringResource(R.string.profile_cloud_version, profile.appVersion, profile.coreVersion), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    if (pendingRestore == profile.id) {
                        Text(stringResource(R.string.profile_cloud_restore_warning), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedButton(
                            shape = neonButtonShape(),
                            enabled = !isLoading,
                            onClick = {
                                if (pendingRestore == profile.id) {
                                    onRestore(profile.id)
                                    pendingRestore = null
                                } else pendingRestore = profile.id
                            },
                            modifier = Modifier.weight(1f)
                        ) { Text(stringResource(if (pendingRestore == profile.id) R.string.profile_cloud_confirm_restore else R.string.profile_cloud_restore)) }
                        IconButton(enabled = !isLoading, onClick = { onDelete(profile.id) }) {
                            Icon(Icons.Rounded.Delete, contentDescription = stringResource(R.string.profile_cloud_delete))
                        }
                    }
                }
            }
        }
        TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
    }
}

@Composable
private fun PublicDeviceDialog(device: PublicPlayerDevice, onDismiss: () -> Unit) {
    ProfileFeatureDialog(title = device.displayName, onDismiss = onDismiss) {
        listOf(
            R.string.profile_device_soc to device.soc,
            R.string.profile_device_gpu to device.gpuModel.ifBlank { device.gpuFamily },
            R.string.profile_device_ram to if (device.ramMb > 0) "${device.ramMb / 1024} GB" else "—",
            R.string.profile_device_android to device.androidVersion,
            R.string.profile_device_app_core to "${device.appVersion} · ${device.coreVersion}"
        ).forEach { (label, value) ->
            if (value.isNotBlank()) {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text(stringResource(label), color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Text(value, fontWeight = FontWeight.SemiBold, textAlign = TextAlign.End, modifier = Modifier.weight(1f).padding(start = 12.dp))
                }
            }
        }
        TextButton(onClick = onDismiss, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.action_close)) }
    }
}

@Composable
private fun ProfileFeatureDialog(
    title: String,
    onDismiss: () -> Unit,
    content: @Composable ColumnScope.() -> Unit
) {
    Dialog(onDismissRequest = onDismiss, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        Surface(
            modifier = Modifier.widthIn(max = 620.dp).fillMaxWidth().padding(20.dp).heightIn(max = 720.dp),
            shape = neonShape(28.dp),
            color = MaterialTheme.colorScheme.surface,
            tonalElevation = 6.dp,
            border = profileCardBorder()
        ) {
            Column(
                modifier = Modifier.tvDialogContent().fadingVerticalScroll(rememberScrollState()).padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp),
                content = {
                    Text(title, style = MaterialTheme.typography.headlineSmall.copy(fontWeight = FontWeight.Bold))
                    content()
                }
            )
        }
    }
}

@Composable
private fun ProfileOverview(
    profile: PlayerProfile?,
    isLoading: Boolean,
    photoURL: String?,
    email: String?,
    isActionLoading: Boolean,
    isProUnlocked: Boolean,
    rankInsights: PlayerRankInsights?,
    onCustomizePro: () -> Unit,
    onShareCard: () -> Unit,
    onUpdateName: (String) -> Unit,
    onSignOut: () -> Unit
) {
    var editingName by rememberSaveable(profile?.displayName) { mutableStateOf(profile?.displayName.orEmpty()) }
    var isEditingName by rememberSaveable { mutableStateOf(false) }
    val avatarUrl = photoURL ?: profile?.photoURL
    val accent = profileAccentColor(profile?.profileAccent.orEmpty())

    if (isEditingName) {
        EditProfileNameDialog(
            currentName = profile?.displayName.orEmpty(),
            initialName = editingName,
            isLoading = isActionLoading,
            onNameChange = { editingName = it.take(32) },
            onDismiss = {
                editingName = profile?.displayName.orEmpty()
                isEditingName = false
            },
            onSave = {
                val cleanName = editingName.trim()
                if (cleanName.isNotEmpty() && cleanName != profile?.displayName) {
                    onUpdateName(cleanName)
                    isEditingName = false
                }
            }
        )
    }

    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(28.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = profileCardBorder()
    ) {
        AnimatedContent(
            targetState = isLoading && profile == null,
            modifier = Modifier
                .padding(16.dp)
                .animateContentSize(tween(260, easing = FastOutSlowInEasing)),
            transitionSpec = {
                fadeIn(tween(220, easing = FastOutSlowInEasing)) togetherWith
                    fadeOut(tween(140))
            },
            label = "profile-overview-content"
        ) { showSkeleton ->
            if (showSkeleton) {
                Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
                    ProfileOverviewSkeletonContent(
                        showAccountActions = true,
                        showRank = true,
                        showProActions = isProUnlocked
                    )
                }
            } else {
                Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (isProUnlocked) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.End
                        ) {
                            ProBadge(accent)
                        }
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                    Box(
                        modifier = Modifier
                            .size(72.dp)
                            .clip(CircleShape)
                            .background(if (isProUnlocked) accent.copy(alpha = 0.22f) else MaterialTheme.colorScheme.primary.copy(alpha = 0.12f))
                            .padding(if (isProUnlocked) 3.dp else 0.dp)
                            .clip(CircleShape),
                        contentAlignment = Alignment.Center
                    ) {
                        BitmapPathImage(
                            imagePath = avatarUrl,
                            contentDescription = profile?.displayName,
                            modifier = Modifier.fillMaxSize(),
                            contentScale = ContentScale.Crop,
                            fallback = {
                                Icon(
                                    imageVector = Icons.Rounded.Person,
                                    contentDescription = null,
                                    tint = MaterialTheme.colorScheme.primary,
                                    modifier = Modifier.size(38.dp)
                                )
                            }
                        )
                    }
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = profile?.displayName ?: stringResource(R.string.profile_player),
                            style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                            color = MaterialTheme.colorScheme.onSurface,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                        profile?.playerTag?.takeIf { it.isNotBlank() }?.let { tag ->
                            Text(
                                text = stringResource(R.string.profile_player_id_format, tag),
                                style = MaterialTheme.typography.labelMedium,
                                color = if (isProUnlocked) accent else MaterialTheme.colorScheme.primary
                            )
                        }
                        Text(
                            text = email.orEmpty(),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    OutlinedButton(
                        shape = neonButtonShape(),
                        enabled = !isActionLoading,
                        onClick = {
                            editingName = profile?.displayName.orEmpty()
                            isEditingName = true
                        },
                        modifier = Modifier.weight(1f)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Edit,
                            contentDescription = null,
                            modifier = Modifier.size(18.dp)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(stringResource(R.string.profile_edit_name), maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    OutlinedButton(
                        shape = neonButtonShape(),
                        enabled = !isActionLoading,
                        onClick = onSignOut,
                        modifier = Modifier.weight(1f)
                    ) {
                        Icon(
                            imageVector = Icons.AutoMirrored.Rounded.Logout,
                            contentDescription = null,
                            modifier = Modifier.size(18.dp)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(stringResource(R.string.profile_sign_out), maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                }

                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))

                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    StatChip(
                        icon = Icons.Rounded.Schedule,
                        label = stringResource(R.string.profile_total_time),
                        value = formatDuration(profile?.totalPlayTimeMs ?: 0L),
                        modifier = Modifier.weight(1f)
                    )
                    StatChip(
                        icon = Icons.Rounded.SportsEsports,
                        label = stringResource(R.string.profile_games_played),
                        value = (profile?.gamesPlayed ?: 0).toString(),
                        modifier = Modifier.weight(1f)
                    )
                }

                rankInsights?.let { insights ->
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        StatChip(
                            icon = Icons.Rounded.EmojiEvents,
                            label = stringResource(R.string.profile_rank),
                            value = "#${insights.rank}",
                            modifier = Modifier.weight(1f)
                        )
                        StatChip(
                            icon = Icons.Rounded.Leaderboard,
                            label = stringResource(R.string.profile_total_players),
                            value = insights.totalPlayers.toString(),
                            modifier = Modifier.weight(1f)
                        )
                    }
                }

                if (isProUnlocked) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        OutlinedButton(
                            shape = neonButtonShape(),onClick = onCustomizePro, modifier = Modifier.weight(1f)) {
                            Icon(Icons.Rounded.Palette, contentDescription = null, modifier = Modifier.size(18.dp))
                            Spacer(Modifier.width(7.dp))
                            Text(stringResource(R.string.profile_customize_pro), maxLines = 1)
                        }
                        // A TV has nobody to share with: no messengers, and the list of apps would be empty.
                        if (!LocalTvUiEnvironment.current.enabled) OutlinedButton(
                            shape = neonButtonShape(),onClick = onShareCard, modifier = Modifier.weight(1f)) {
                            Icon(Icons.Rounded.Share, contentDescription = null, modifier = Modifier.size(18.dp))
                            Spacer(Modifier.width(7.dp))
                            Text(stringResource(R.string.profile_player_card_share), maxLines = 1)
                        }
                    }
                    profile?.let { FavoriteGamesShowcase(it) }
                }

                }
            }
        }
    }
}

@Composable
private fun EditProfileNameDialog(
    currentName: String,
    initialName: String,
    isLoading: Boolean,
    onNameChange: (String) -> Unit,
    onDismiss: () -> Unit,
    onSave: () -> Unit
) {
    val focusRequester = remember { FocusRequester() }
    val keyboardController = LocalSoftwareKeyboardController.current
    val cleanName = initialName.trim()
    val canSave = !isLoading && cleanName.isNotEmpty() && cleanName != currentName

    LaunchedEffect(Unit) {
        focusRequester.requestFocus()
        keyboardController?.show()
    }

    Dialog(
        onDismissRequest = { if (!isLoading) onDismiss() },
        properties = DialogProperties(
            usePlatformDefaultWidth = false,
            dismissOnBackPress = !isLoading,
            dismissOnClickOutside = !isLoading
        )
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = 20.dp),
            contentAlignment = Alignment.Center
        ) {
            Surface(
                modifier = Modifier
                    .widthIn(max = 560.dp)
                    .fillMaxWidth(),
                shape = neonShape(28.dp),
                color = MaterialTheme.colorScheme.surface,
                tonalElevation = 6.dp,
                border = profileCardBorder(alpha = 0.82f)
            ) {
                Column(
                    modifier = Modifier.tvDialogContent().padding(20.dp),
                    verticalArrangement = Arrangement.spacedBy(18.dp)
                ) {
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(14.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Surface(
                            modifier = Modifier.size(48.dp),
                            shape = neonShape(16.dp),
                            color = MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    imageVector = Icons.Rounded.Edit,
                                    contentDescription = null,
                                    tint = MaterialTheme.colorScheme.primary,
                                    modifier = Modifier.size(24.dp)
                                )
                            }
                        }
                        Column(
                            modifier = Modifier.weight(1f),
                            verticalArrangement = Arrangement.spacedBy(2.dp)
                        ) {
                            Text(
                                text = stringResource(R.string.profile_edit_name),
                                style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                                color = MaterialTheme.colorScheme.onSurface
                            )
                            Text(
                                text = stringResource(R.string.profile_edit_name_description),
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                    }

                    OutlinedTextField(
                        value = initialName,
                        onValueChange = onNameChange,
                        modifier = Modifier
                            .fillMaxWidth()
                            .focusRequester(focusRequester),
                        enabled = !isLoading,
                        singleLine = true,
                        shape = neonShape(18.dp),
                        label = { Text(stringResource(R.string.profile_display_name)) },
                        leadingIcon = { Icon(Icons.Rounded.Person, contentDescription = null) },
                        supportingText = {
                            Text(stringResource(R.string.profile_name_character_count, initialName.length))
                        },
                        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                        keyboardActions = KeyboardActions(
                            onDone = {
                                if (canSave) {
                                    keyboardController?.hide()
                                    onSave()
                                }
                            }
                        )
                    )

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        OutlinedButton(
                            shape = neonButtonShape(),
                            onClick = onDismiss,
                            enabled = !isLoading,
                            modifier = Modifier.weight(1f)
                        ) {
                            Text(stringResource(R.string.cancel))
                        }
                        Button(
                            shape = neonButtonShape(),
                            onClick = {
                                keyboardController?.hide()
                                onSave()
                            },
                            enabled = canSave,
                            modifier = Modifier.weight(1f)
                        ) {
                            if (isLoading) {
                                CircularProgressIndicator(
                                    modifier = Modifier.size(18.dp),
                                    strokeWidth = 2.dp
                                )
                            } else {
                                Text(stringResource(R.string.save))
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ProBadge(accent: Color, modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier.widthIn(min = 66.dp),
        shape = neonShape(11.dp),
        color = accent.copy(alpha = 0.2f),
        border = BorderStroke(1.dp, accent.copy(alpha = 0.72f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 9.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(5.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                imageVector = Icons.Rounded.WorkspacePremium,
                contentDescription = null,
                tint = accent,
                modifier = Modifier.size(16.dp)
            )
            Text(
                text = stringResource(R.string.profile_pro_badge),
                style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.Black),
                color = accent,
                maxLines = 1,
                softWrap = false
            )
        }
    }
}

@Composable
private fun FavoriteGamesShowcase(
    profile: PlayerProfile,
    modifier: Modifier = Modifier,
    contentPadding: PaddingValues = PaddingValues()
) {
    val gamesByKey = remember(profile.games) { profile.games.associateBy { it.gameKey } }
    val favorites = remember(profile.favoriteGameKeys, profile.games) {
        profile.favoriteGameKeys.mapNotNull(gamesByKey::get).take(3)
    }
    if (favorites.isEmpty()) return

    Column(modifier = modifier, verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text(
            text = stringResource(R.string.profile_showcase_title),
            style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
            color = MaterialTheme.colorScheme.onSurface,
            modifier = Modifier.padding(contentPadding)
        )
        FadingLazyRow(
            contentPadding = contentPadding,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            items(favorites, key = { it.gameKey }) { game ->
                Row(
                    modifier = Modifier.width(180.dp),
                    horizontalArrangement = Arrangement.spacedBy(9.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    GameCoverArt(
                        coverPath = game.coverArtPath,
                        fallbackTitle = game.title,
                        showTitleWhileLoading = false,
                        shimmerWhileLoading = false,
                        decodeWidth = 220,
                        decodeHeight = 320,
                        modifier = Modifier
                            .size(width = 56.dp, height = 82.dp)
                            .clip(gameCoverShape(game.coverArtPath, neonShape(6.dp))),
                        contentScale = gameCoverContentScale(game.coverArtPath, ContentScale.Crop)
                    )
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = game.title,
                            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                        Text(
                            text = formatDuration(game.totalPlayTimeMs),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun PlayerSearchField(
    query: String,
    isLoading: Boolean,
    onQueryChange: (String) -> Unit,
    onRefresh: () -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            OutlinedTextField(
                value = query,
                onValueChange = onQueryChange,
                modifier = Modifier.weight(1f),
                singleLine = true,
                shape = neonShape(20.dp),
                placeholder = { Text(stringResource(R.string.profile_leaderboard_search_hint)) },
                leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null) },
                trailingIcon = if (isLoading) {
                    { CircularProgressIndicator(modifier = Modifier.size(18.dp), strokeWidth = 2.dp) }
                } else null
            )
            Surface(
                onClick = onRefresh,
                modifier = Modifier.size(56.dp),
                shape = CircleShape,
                color = MaterialTheme.colorScheme.primary.copy(alpha = 0.12f),
                border = BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.24f))
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(
                        imageVector = Icons.Rounded.Refresh,
                        contentDescription = stringResource(R.string.profile_leaderboard_refresh),
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(24.dp)
                    )
                }
            }
        }
        Text(
            text = stringResource(R.string.profile_leaderboard_search_help),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(horizontal = 4.dp)
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ProProfileCustomizationDialog(
    profile: PlayerProfile,
    games: List<PlayerGamePlayStat>,
    onDismiss: () -> Unit,
    onSave: (String, List<String>) -> Unit
) {
    var accent by rememberSaveable(profile.profileAccent) { mutableStateOf(profile.profileAccent) }
    var favoriteKeys by rememberSaveable(profile.favoriteGameKeys) {
        mutableStateOf(profile.favoriteGameKeys.take(3))
    }
    val accents = listOf("gold", "crimson", "blue", "violet", "emerald")
    val sortedGames = remember(games) { games.sortedByDescending { it.totalPlayTimeMs }.take(30) }
    val windowSize = LocalWindowInfo.current.containerSize
    val density = LocalDensity.current
    val windowWidth = with(density) { windowSize.width.toDp() }
    val windowHeight = with(density) { windowSize.height.toDp() }
    val isLandscape = windowWidth > windowHeight
    val maxDialogHeight = if (isLandscape) {
        (windowHeight - 40.dp).coerceAtLeast(300.dp)
    } else {
        (windowHeight - 64.dp).coerceAtLeast(520.dp)
    }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(
            usePlatformDefaultWidth = false,
            decorFitsSystemWindows = false
        )
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .dialogCutoutPadding()
                .padding(
                    start = if (isLandscape) 10.dp else 14.dp,
                    top = if (isLandscape) 10.dp else 16.dp,
                    end = if (isLandscape) 10.dp else 14.dp,
                    bottom = if (isLandscape) 4.dp else 8.dp
                ),
            contentAlignment = Alignment.Center
        ) {
            Surface(
                modifier = Modifier
                    .fillMaxWidth(if (isLandscape) 0.98f else 0.94f)
                    .widthIn(max = if (isLandscape) 1600.dp else 720.dp),
                shape = neonShape(30.dp),
                color = MaterialTheme.colorScheme.surface,
                border = profileCardBorder(alpha = 0.6f)
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(max = maxDialogHeight)
                        .tvDialogContent().fadingVerticalScroll(rememberScrollState())
                        .padding(horizontal = 22.dp, vertical = 22.dp),
                    verticalArrangement = Arrangement.spacedBy(16.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(14.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Surface(
                            modifier = Modifier.size(58.dp),
                            shape = neonShape(18.dp),
                            color = profileAccentColor(accent).copy(alpha = 0.18f),
                            border = BorderStroke(1.dp, profileAccentColor(accent).copy(alpha = 0.34f))
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    imageVector = Icons.Rounded.WorkspacePremium,
                                    contentDescription = null,
                                    tint = profileAccentColor(accent),
                                    modifier = Modifier.size(30.dp)
                                )
                            }
                        }
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = stringResource(R.string.profile_pro_customization_eyebrow),
                                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                                color = profileAccentColor(accent)
                            )
                            Text(
                                text = stringResource(R.string.profile_customize_pro_title),
                                style = MaterialTheme.typography.headlineSmall.copy(fontWeight = FontWeight.Bold),
                                color = MaterialTheme.colorScheme.onSurface
                            )
                        }
                    }

                    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f))

                    ProCustomizationSection(
                        title = stringResource(R.string.profile_customize_pro_accent),
                        description = stringResource(R.string.profile_customize_pro_accent_help)
                    ) {
                        FlowRow(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                            verticalArrangement = Arrangement.spacedBy(8.dp),
                            maxItemsInEachRow = 2
                        ) {
                            accents.forEach { option ->
                                ProfileAccentChoice(
                                    accent = option,
                                    selected = accent == option,
                                    onClick = { accent = option }
                                )
                            }
                        }
                    }

                    ProCustomizationSection(
                        title = stringResource(R.string.profile_customize_pro_games),
                        description = stringResource(R.string.profile_customize_pro_games_help),
                        trailing = stringResource(R.string.profile_showcase_count_format, favoriteKeys.size)
                    ) {
                        if (sortedGames.isEmpty()) {
                            Text(
                                text = stringResource(R.string.profile_games_empty),
                                style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        } else {
                            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                sortedGames.forEach { game ->
                                    val selected = game.gameKey in favoriteKeys
                                    ProShowcaseGameChoice(
                                        game = game,
                                        selected = selected,
                                        enabled = selected || favoriteKeys.size < 3,
                                        onClick = {
                                            favoriteKeys = if (selected) {
                                                favoriteKeys - game.gameKey
                                            } else {
                                                favoriteKeys + game.gameKey
                                            }
                                        }
                                    )
                                }
                            }
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        OutlinedButton(
                            shape = neonButtonShape(),onClick = onDismiss, modifier = Modifier.weight(1f)) {
                            Text(stringResource(R.string.cancel))
                        }
                        Button(
                            shape = neonButtonShape(),
                            onClick = { onSave(accent, favoriteKeys) },
                            modifier = Modifier.weight(1f)
                        ) {
                            Text(stringResource(R.string.save))
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ProCustomizationSection(
    title: String,
    description: String,
    trailing: String? = null,
    content: @Composable () -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(22.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f),
        border = profileCardBorder(alpha = 0.38f)
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Text(
                    text = title,
                    modifier = Modifier.weight(1f),
                    style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onSurface
                )
                trailing?.let {
                    Text(
                        text = it,
                        style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.primary
                    )
                }
            }
            Text(
                text = description,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            content()
        }
    }
}

@Composable
private fun ProfileAccentChoice(
    accent: String,
    selected: Boolean,
    onClick: () -> Unit
) {
    val color = profileAccentColor(accent)
    Surface(
        onClick = onClick,
        modifier = Modifier
            .width(132.dp)
            .height(52.dp),
        shape = neonShape(16.dp),
        color = if (selected) color.copy(alpha = 0.16f) else MaterialTheme.colorScheme.surface.copy(alpha = 0.72f),
        border = BorderStroke(1.dp, if (selected) color.copy(alpha = 0.72f) else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.48f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp),
            horizontalArrangement = Arrangement.spacedBy(9.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(Modifier.size(16.dp).clip(CircleShape).background(color))
            Text(
                text = stringResource(accentNameRes(accent)),
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                maxLines = 1
            )
            if (selected) {
                Icon(Icons.Rounded.CheckCircle, contentDescription = null, tint = color, modifier = Modifier.size(18.dp))
            }
        }
    }
}

@Composable
private fun ProShowcaseGameChoice(
    game: PlayerGamePlayStat,
    selected: Boolean,
    enabled: Boolean,
    onClick: () -> Unit
) {
    Surface(
        onClick = onClick,
        enabled = enabled,
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(17.dp),
        color = if (selected) MaterialTheme.colorScheme.primary.copy(alpha = 0.13f) else MaterialTheme.colorScheme.surface.copy(alpha = if (enabled) 0.72f else 0.32f),
        border = BorderStroke(
            1.dp,
            if (selected) MaterialTheme.colorScheme.primary.copy(alpha = 0.42f) else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.38f)
        )
    ) {
        Row(
            modifier = Modifier.padding(9.dp),
            horizontalArrangement = Arrangement.spacedBy(11.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            GameCoverArt(
                coverPath = game.coverArtPath,
                fallbackTitle = game.title,
                showTitleWhileLoading = false,
                shimmerWhileLoading = false,
                decodeWidth = 180,
                decodeHeight = 260,
                modifier = Modifier
                    .size(width = 42.dp, height = 58.dp)
                    .clip(gameCoverShape(game.coverArtPath, neonShape(6.dp))),
                contentScale = gameCoverContentScale(game.coverArtPath, ContentScale.Crop)
            )
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = game.title,
                    style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                    color = if (enabled) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = formatDuration(game.totalPlayTimeMs),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Icon(
                imageVector = Icons.Rounded.CheckCircle,
                contentDescription = null,
                tint = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outlineVariant,
                modifier = Modifier.size(24.dp)
            )
        }
    }
}

@Composable
private fun AdvancedStatsContent(
    isProUnlocked: Boolean,
    isLoading: Boolean,
    hasAttemptedLoad: Boolean,
    isProfileLoading: Boolean,
    activity: List<PlayerActivityDay>,
    rankInsights: PlayerRankInsights?,
    profile: PlayerProfile?,
    onRefresh: () -> Unit
) {
    if (!isProUnlocked) {
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(28.dp),
            color = MaterialTheme.colorScheme.surface,
            border = profileCardBorder()
        ) {
            Column(
                modifier = Modifier.padding(20.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Icon(
                    Icons.Rounded.WorkspacePremium,
                    contentDescription = null,
                    tint = Color(0xFFFFC857),
                    modifier = Modifier.size(42.dp)
                )
                Text(
                    stringResource(R.string.profile_stats_locked_title),
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold)
                )
                Text(
                    stringResource(R.string.profile_stats_locked_body),
                    modifier = Modifier.fillMaxWidth(),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    textAlign = TextAlign.Center
                )
            }
        }
        return
    }
    if (isProfileLoading && profile == null) {
        AdvancedStatsSkeleton()
        return
    }
    val sorted = remember(activity) { activity.sortedBy { it.day } }
    val last7 = remember(sorted) { playTimeWithinDays(sorted, 7) }
    val last30 = remember(sorted) { playTimeWithinDays(sorted, 30) }
    val streaks = remember(sorted) { calculateStreaks(sorted) }
    val totalSessions = remember(profile?.games) { profile?.games.orEmpty().sumOf { it.sessions } }
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(26.dp),
            color = MaterialTheme.colorScheme.surface,
            border = profileCardBorder(alpha = 0.72f)
        ) {
            Row(
                modifier = Modifier.padding(18.dp),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Surface(
                    modifier = Modifier.size(52.dp),
                    shape = neonShape(17.dp),
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f)
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(
                            imageVector = Icons.Rounded.EmojiEvents,
                            contentDescription = null,
                            tint = MaterialTheme.colorScheme.primary,
                            modifier = Modifier.size(28.dp)
                        )
                    }
                }
                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    Text(
                        text = stringResource(R.string.profile_stats_lifetime_title),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Text(
                        text = stringResource(R.string.profile_stats_lifetime_body),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
                Surface(
                    onClick = onRefresh,
                    enabled = !isLoading,
                    modifier = Modifier.size(44.dp),
                    shape = CircleShape,
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f),
                    border = profileCardBorder(alpha = 0.52f)
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(
                            imageVector = Icons.Rounded.Refresh,
                            contentDescription = stringResource(R.string.profile_stats_refresh),
                            tint = MaterialTheme.colorScheme.primary,
                            modifier = Modifier.size(21.dp)
                        )
                    }
                }
            }
        }

        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChip(
                Icons.Rounded.Schedule,
                stringResource(R.string.profile_total_time),
                formatDuration(profile?.totalPlayTimeMs ?: 0L),
                Modifier.weight(1f)
            )
            StatChip(
                Icons.Rounded.SportsEsports,
                stringResource(R.string.profile_games_played),
                (profile?.gamesPlayed ?: 0).toString(),
                Modifier.weight(1f)
            )
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChip(
                Icons.Rounded.Leaderboard,
                stringResource(R.string.profile_rank),
                rankInsights?.let { "#${it.rank}" } ?: "—",
                Modifier.weight(1f)
            )
            StatChip(
                Icons.Rounded.AccountCircle,
                stringResource(R.string.profile_stats_total_sessions),
                totalSessions.toString(),
                Modifier.weight(1f)
            )
        }

        Text(
            text = stringResource(R.string.profile_stats_activity),
            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
            color = MaterialTheme.colorScheme.onBackground,
            modifier = Modifier.padding(start = 4.dp, top = 4.dp)
        )

        val activityState = when {
            isLoading || !hasAttemptedLoad -> StatsActivityState.Loading
            sorted.isEmpty() -> StatsActivityState.Empty
            else -> StatsActivityState.Ready
        }
        AnimatedContent(
            targetState = activityState,
            modifier = Modifier.fillMaxWidth(),
            transitionSpec = {
                fadeIn(tween(220, easing = FastOutSlowInEasing)) togetherWith
                    fadeOut(tween(140))
            },
            label = "profile-stats-activity"
        ) { state ->
            when (state) {
                StatsActivityState.Loading -> StatsActivitySkeleton()
                StatsActivityState.Empty -> EmptyActivityCard()
                StatsActivityState.Ready -> Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        StatChip(Icons.Rounded.Schedule, stringResource(R.string.profile_stats_this_week), formatDuration(last7), Modifier.weight(1f))
                        StatChip(Icons.Rounded.Schedule, stringResource(R.string.profile_stats_this_month), formatDuration(last30), Modifier.weight(1f))
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        StatChip(Icons.Rounded.SportsEsports, stringResource(R.string.profile_stats_current_streak), stringResource(R.string.profile_stats_days_format, streaks.first), Modifier.weight(1f))
                        StatChip(Icons.Rounded.EmojiEvents, stringResource(R.string.profile_stats_best_streak), stringResource(R.string.profile_stats_days_format, streaks.second), Modifier.weight(1f))
                    }
                    ActivityChart(sorted.takeLast(14))
                }
            }
        }
    }
}

@Composable
private fun AdvancedStatsSkeleton() {
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(26.dp),
            color = MaterialTheme.colorScheme.surface,
            border = profileCardBorder(alpha = 0.72f)
        ) {
            Row(
                modifier = Modifier.padding(18.dp),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                SkeletonBlock(Modifier.size(52.dp).clip(neonShape(17.dp)))
                Column(
                    modifier = Modifier.weight(1f),
                    verticalArrangement = Arrangement.spacedBy(7.dp)
                ) {
                    SkeletonBlock(
                        Modifier
                            .fillMaxWidth(0.58f)
                            .height(20.dp)
                            .clip(neonShape(9.dp))
                    )
                    SkeletonBlock(
                        Modifier
                            .fillMaxWidth(0.92f)
                            .height(14.dp)
                            .clip(neonShape(7.dp))
                    )
                    SkeletonBlock(
                        Modifier
                            .fillMaxWidth(0.72f)
                            .height(14.dp)
                            .clip(neonShape(7.dp))
                    )
                }
                SkeletonBlock(Modifier.size(44.dp).clip(CircleShape))
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChipSkeleton(Modifier.weight(1f))
            StatChipSkeleton(Modifier.weight(1f))
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChipSkeleton(Modifier.weight(1f))
            StatChipSkeleton(Modifier.weight(1f))
        }
        SkeletonBlock(
            Modifier
                .padding(start = 4.dp, top = 4.dp)
                .width(90.dp)
                .height(20.dp)
                .clip(neonShape(9.dp))
        )
        StatsActivitySkeleton()
    }
}

@Composable
private fun EmptyActivityCard() {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface,
        border = profileCardBorder()
    ) {
        Row(
            modifier = Modifier.padding(18.dp),
            horizontalArrangement = Arrangement.spacedBy(13.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Surface(
                modifier = Modifier.size(46.dp),
                shape = CircleShape,
                color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f)
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(
                        imageVector = Icons.Rounded.Schedule,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(
                    text = stringResource(R.string.profile_stats_history_empty_title),
                    style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onSurface
                )
                Text(
                    text = stringResource(R.string.profile_stats_empty),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
    }
}

@Composable
private fun ActivityChart(activity: List<PlayerActivityDay>) {
    val maxMs = activity.maxOfOrNull { it.playTimeMs }?.coerceAtLeast(1L) ?: 1L
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface,
        border = profileCardBorder()
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                stringResource(R.string.profile_stats_weekly_chart),
                style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold)
            )
            FadingLazyRow(
                modifier = Modifier.height(150.dp),
                horizontalArrangement = Arrangement.spacedBy(9.dp),
                verticalAlignment = Alignment.Bottom
            ) {
                items(activity, key = { it.day }) { day ->
                    val barHeight = (92f * day.playTimeMs / maxMs).coerceAtLeast(4f).dp
                    Column(
                        modifier = Modifier.width(34.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.Bottom
                    ) {
                        Text(
                            formatDuration(day.playTimeMs),
                            style = MaterialTheme.typography.labelSmall,
                            maxLines = 1
                        )
                        Spacer(Modifier.height(4.dp))
                        Box(
                            Modifier
                                .width(24.dp)
                                .height(barHeight)
                                .clip(neonShapeCorners(topStart = 7.dp, topEnd = 7.dp))
                                .background(MaterialTheme.colorScheme.primary)
                        )
                        Spacer(Modifier.height(5.dp))
                        Text(day.day.takeLast(5), style = MaterialTheme.typography.labelSmall)
                    }
                }
            }
        }
    }
}

@Composable
private fun ProfileOverviewSkeletonContent(
    showAccountActions: Boolean,
    showRank: Boolean,
    showProActions: Boolean
) {
    if (showProActions) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.End
        ) {
            SkeletonBlock(
                modifier = Modifier
                    .width(68.dp)
                    .height(24.dp)
                    .clip(neonShape(10.dp))
            )
        }
    }
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        SkeletonBlock(
            modifier = Modifier
                .size(72.dp)
                .clip(CircleShape)
        )
        Column(
            modifier = Modifier.weight(1f),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            SkeletonBlock(
                modifier = Modifier
                    .fillMaxWidth(0.72f)
                    .height(24.dp)
                    .clip(neonShape(10.dp))
            )
            SkeletonBlock(
                modifier = Modifier
                    .fillMaxWidth(0.9f)
                    .height(16.dp)
                    .clip(neonShape(8.dp))
            )
        }
    }

    if (showAccountActions) {
        SkeletonButtonRow()
    }

    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))

    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        StatChipSkeleton(Modifier.weight(1f))
        StatChipSkeleton(Modifier.weight(1f))
    }
    if (showRank) {
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChipSkeleton(Modifier.weight(1f))
            StatChipSkeleton(Modifier.weight(1f))
        }
    }
    if (showProActions) {
        SkeletonButtonRow()
    }
}

@Composable
private fun SkeletonButtonRow() {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        SkeletonBlock(
            modifier = Modifier
                .weight(1f)
                .height(44.dp)
                .clip(neonShape(18.dp))
        )
        SkeletonBlock(
            modifier = Modifier
                .weight(1f)
                .height(44.dp)
                .clip(neonShape(18.dp))
        )
    }
}

@Composable
private fun ReadOnlyProfileSkeletonCard() {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(28.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = profileCardBorder()
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            ProfileOverviewSkeletonContent(
                showAccountActions = false,
                showRank = false,
                showProActions = false
            )
        }
    }
}

@Composable
private fun GamePlayStatRow(
    game: PlayerGamePlayStat,
    onClick: (() -> Unit)? = null
) {
    val content: @Composable () -> Unit = {
        Box {
            Row(
                modifier = Modifier.padding(
                    start = 14.dp,
                    top = 14.dp,
                    end = 14.dp,
                    bottom = 50.dp
                ),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.Top
            ) {
                GameCoverArt(
                    coverPath = game.coverArtPath,
                    fallbackTitle = game.title,
                    showTitleWhileLoading = false,
                    shimmerWhileLoading = false,
                    decodeWidth = 300,
                    decodeHeight = 450,
                    modifier = Modifier
                        .size(width = 84.dp, height = 118.dp)
                        .clip(gameCoverShape(game.coverArtPath, neonShape(6.dp))),
                    contentScale = gameCoverContentScale(game.coverArtPath, ContentScale.Crop)
                )
                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text(
                        text = game.title,
                        style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.SemiBold),
                        color = MaterialTheme.colorScheme.onSurface,
                        maxLines = 3,
                        overflow = TextOverflow.Ellipsis
                    )
                    Text(
                        text = stringResource(R.string.profile_game_sessions_format, game.sessions),
                        style = MaterialTheme.typography.labelMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    game.lastPlayedAtMs?.let { lastPlayed ->
                        Text(
                            text = stringResource(R.string.profile_game_last_played_format, formatDate(lastPlayed)),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }
            TopGameTimeBadge(
                text = formatTopDuration(game.totalPlayTimeMs),
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .padding(end = 14.dp, bottom = 12.dp)
            )
        }
    }
    if (onClick != null) {
        Surface(
            onClick = onClick,
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(20.dp),
            color = MaterialTheme.colorScheme.surface,
            tonalElevation = 1.dp,
            border = profileCardBorder(alpha = 0.48f),
            content = content
        )
    } else {
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(20.dp),
            color = MaterialTheme.colorScheme.surface,
            tonalElevation = 1.dp,
            border = profileCardBorder(alpha = 0.48f),
            content = content
        )
    }
}

@Composable
private fun GamePlayStatSkeletonRow() {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(20.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 1.dp,
        border = profileCardBorder(alpha = 0.48f)
    ) {
        Box {
            Row(
                modifier = Modifier.padding(
                    start = 14.dp,
                    top = 14.dp,
                    end = 14.dp,
                    bottom = 50.dp
                ),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.Top
            ) {
                SkeletonBlock(
                    modifier = Modifier
                        .size(width = 84.dp, height = 118.dp)
                        .clip(neonShape(6.dp))
                )
                Column(
                    modifier = Modifier.weight(1f),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    SkeletonBlock(
                        modifier = Modifier
                            .fillMaxWidth(0.92f)
                            .height(18.dp)
                            .clip(neonShape(8.dp))
                    )
                    SkeletonBlock(
                        modifier = Modifier
                            .fillMaxWidth(0.68f)
                            .height(18.dp)
                            .clip(neonShape(8.dp))
                    )
                    SkeletonBlock(
                        modifier = Modifier
                            .fillMaxWidth(0.5f)
                            .height(14.dp)
                            .clip(neonShape(7.dp))
                    )
                }
            }
            SkeletonBlock(
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .padding(end = 14.dp, bottom = 12.dp)
                    .size(width = 66.dp, height = 28.dp)
                    .clip(neonShape(999.dp))
            )
        }
    }
}

@Composable
private fun LeaderboardRowSkeleton() {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = profileCardBorder(alpha = 0.5f)
    ) {
        Row(
            modifier = Modifier.padding(12.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
            verticalAlignment = Alignment.Top
        ) {
            SkeletonBlock(Modifier.size(88.dp).clip(CircleShape))
            Column(
                modifier = Modifier
                    .weight(1f)
                    .height(112.dp),
                verticalArrangement = Arrangement.SpaceBetween
            ) {
                Column(verticalArrangement = Arrangement.spacedBy(7.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        SkeletonBlock(
                            Modifier
                                .width(28.dp)
                                .height(20.dp)
                                .clip(neonShape(8.dp))
                        )
                        SkeletonBlock(
                            Modifier
                                .fillMaxWidth(0.62f)
                                .height(20.dp)
                                .clip(neonShape(9.dp))
                        )
                    }
                    SkeletonBlock(
                        Modifier
                            .fillMaxWidth(0.58f)
                            .height(14.dp)
                            .clip(neonShape(7.dp))
                    )
                    SkeletonBlock(
                        Modifier
                            .width(88.dp)
                            .height(24.dp)
                            .clip(neonShape(999.dp))
                    )
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.End
                ) {
                    SkeletonBlock(
                        Modifier
                            .width(72.dp)
                            .height(28.dp)
                            .clip(neonShape(999.dp))
                    )
                }
            }
        }
    }
}

@Composable
private fun StatsActivitySkeleton() {
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChipSkeleton(Modifier.weight(1f))
            StatChipSkeleton(Modifier.weight(1f))
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            StatChipSkeleton(Modifier.weight(1f))
            StatChipSkeleton(Modifier.weight(1f))
        }
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(24.dp),
            color = MaterialTheme.colorScheme.surface,
            border = profileCardBorder()
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                SkeletonBlock(
                    Modifier
                        .width(138.dp)
                        .height(18.dp)
                        .clip(neonShape(8.dp))
                )
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(150.dp),
                    horizontalArrangement = Arrangement.SpaceEvenly,
                    verticalAlignment = Alignment.Bottom
                ) {
                    listOf(48, 82, 60, 108, 72, 126, 94).forEach { height ->
                        Column(
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            SkeletonBlock(
                                Modifier
                                    .width(24.dp)
                                    .height(height.dp)
                                    .clip(neonShapeCorners(topStart = 7.dp, topEnd = 7.dp))
                            )
                            SkeletonBlock(
                                Modifier
                                    .width(28.dp)
                                    .height(10.dp)
                                    .clip(neonShape(5.dp))
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun StatChipSkeleton(modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier,
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.36f),
        border = profileCardBorder(alpha = 0.34f)
    ) {
        Column(
            modifier = Modifier.padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            SkeletonBlock(Modifier.size(24.dp).clip(CircleShape))
            SkeletonBlock(
                Modifier
                    .fillMaxWidth(0.54f)
                    .height(22.dp)
                    .clip(neonShape(9.dp))
            )
            SkeletonBlock(
                Modifier
                    .fillMaxWidth(0.76f)
                    .height(15.dp)
                    .clip(neonShape(7.dp))
            )
        }
    }
}

@Composable
private fun RecentGamesCard(
    games: List<PlayerGamePlayStat>,
    onGameClick: (PlayerGamePlayStat) -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(28.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = profileCardBorder()
    ) {
        Column(
            modifier = Modifier.padding(vertical = 16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = stringResource(R.string.profile_recently_played),
                modifier = Modifier.padding(horizontal = 16.dp),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface
            )
            FadingLazyRow(
                contentPadding = PaddingValues(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                items(games, key = { it.gameKey }) { game ->
                    Column(
                        modifier = Modifier.width(96.dp),
                        verticalArrangement = Arrangement.spacedBy(7.dp)
                    ) {
                        Surface(
                            onClick = { onGameClick(game) },
                            shape = neonShape(16.dp),
                            color = Color.Transparent
                        ) {
                            GameCoverArt(
                                coverPath = game.coverArtPath,
                                fallbackTitle = game.title,
                                showTitleWhileLoading = false,
                                shimmerWhileLoading = false,
                                decodeWidth = 320,
                                decodeHeight = 460,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(136.dp)
                                    .clip(gameCoverShape(game.coverArtPath, neonShape(5.dp))),
                                contentScale = gameCoverContentScale(game.coverArtPath, ContentScale.Crop)
                            )
                        }
                        Text(
                            text = game.title,
                            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
                            color = MaterialTheme.colorScheme.onSurface,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun RecentGamesSkeletonCard() {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(28.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = profileCardBorder()
    ) {
        Column(
            modifier = Modifier.padding(vertical = 16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            SkeletonBlock(
                modifier = Modifier
                    .padding(horizontal = 16.dp)
                    .width(148.dp)
                    .height(22.dp)
                    .clip(neonShape(10.dp))
            )
            FadingLazyRow(
                contentPadding = PaddingValues(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                items(4) {
                    Column(
                        modifier = Modifier.width(96.dp),
                        verticalArrangement = Arrangement.spacedBy(7.dp)
                    ) {
                        SkeletonBlock(
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(136.dp)
                                .clip(neonShape(5.dp))
                        )
                        SkeletonBlock(
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(14.dp)
                                .clip(neonShape(7.dp))
                        )
                        SkeletonBlock(
                            modifier = Modifier
                                .fillMaxWidth(0.68f)
                                .height(12.dp)
                                .clip(neonShape(6.dp))
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun LeaderboardRow(
    entry: PlayerLeaderboardEntry,
    currentUid: String?,
    onClick: () -> Unit
) {
    val isCurrentUser = entry.uid == currentUid
    val proAccent = profileAccentColor(entry.profileAccent)
    Surface(
        onClick = onClick,
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = if (isCurrentUser) MaterialTheme.colorScheme.primary.copy(alpha = 0.12f) else MaterialTheme.colorScheme.surface,
        tonalElevation = 2.dp,
        border = if (isCurrentUser) {
            BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.28f))
        } else {
            profileCardBorder(alpha = 0.5f)
        }
    ) {
        Box {
            Row(
                modifier = Modifier.padding(12.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Box(
                    modifier = Modifier
                        .size(88.dp)
                        .clip(CircleShape)
                        .background(
                            if (entry.isProMember) proAccent.copy(alpha = 0.72f)
                            else MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
                        )
                        .padding(if (entry.isProMember) 3.dp else 0.dp)
                        .clip(CircleShape),
                    contentAlignment = Alignment.Center
                ) {
                    BitmapPathImage(
                        imagePath = entry.photoURL,
                        contentDescription = entry.displayName,
                        modifier = Modifier.fillMaxSize(),
                        contentScale = ContentScale.Crop,
                        fallback = {
                            Icon(
                                imageVector = Icons.Rounded.Person,
                                contentDescription = null,
                                tint = MaterialTheme.colorScheme.primary,
                                modifier = Modifier.size(40.dp)
                            )
                        }
                    )
                }
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .height(112.dp),
                    verticalArrangement = Arrangement.SpaceBetween
                ) {
                    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        Row(
                            verticalAlignment = Alignment.Top,
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            Text(
                                text = entry.rank?.let { "#$it" } ?: "—",
                                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                                color = if (entry.rank != null && entry.rank <= 3) {
                                    colorForRank(entry.rank)
                                } else {
                                    MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.7f)
                                }
                            )
                            Text(
                                text = entry.displayName,
                                modifier = Modifier
                                    .weight(1f)
                                    .padding(end = if (entry.isProMember) 74.dp else 0.dp),
                                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                                color = MaterialTheme.colorScheme.onSurface,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                        entry.playerTag.takeIf { it.isNotBlank() }?.let { tag ->
                            Text(
                                text = tag,
                                style = MaterialTheme.typography.labelSmall.copy(fontWeight = FontWeight.SemiBold),
                                color = if (entry.isProMember) proAccent else MaterialTheme.colorScheme.primary,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                        TopGameMetaPill(
                            icon = Icons.Rounded.SportsEsports,
                            text = stringResource(R.string.profile_leaderboard_games_format, entry.gamesPlayed)
                        )
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.End
                    ) {
                        TopGameTimeBadge(text = formatTopDuration(entry.totalPlayTimeMs))
                    }
                }
            }
            if (entry.isProMember) {
                ProBadge(
                    accent = proAccent,
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .padding(12.dp)
                )
            }
        }
    }
}


@Composable
internal fun SkeletonBlock(modifier: Modifier = Modifier) {
    Box(modifier = modifier.shimmer())
}

/** Fades in once. Its room is taken from the start, so that nothing below it moves. */
@Composable
private fun RevealOnEnter(
    revealKey: Any,
    content: @Composable () -> Unit
) {
    var visible by rememberSaveable(revealKey) { mutableStateOf(false) }
    LaunchedEffect(revealKey) { visible = true }
    val shown by animateFloatAsState(if (visible) 1f else 0f, tween(160, easing = FastOutSlowInEasing), label = "reveal")
    Box(Modifier.graphicsLayer { alpha = shown }) { content() }
}

@Composable
internal fun EmptyProfileState(text: String) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 1.dp,
        border = profileCardBorder(alpha = 0.48f)
    ) {
        Text(
            text = text,
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(18.dp)
        )
    }
}

@Composable
private fun StatChip(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier,
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.36f),
        border = profileCardBorder(alpha = 0.34f)
    ) {
        Column(modifier = Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary)
            Text(
                text = value,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface
            )
            Text(text = label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

private fun ProfileTab.titleRes(): Int = when (this) {
    ProfileTab.Overview -> R.string.profile_tab_overview
    ProfileTab.Games -> R.string.profile_tab_games
    ProfileTab.Achievements -> R.string.profile_tab_achievements
    ProfileTab.Leaderboard -> R.string.profile_tab_leaderboard
    ProfileTab.TopGames -> R.string.profile_tab_top_games
    ProfileTab.Stats -> R.string.profile_tab_stats
}

private fun ProfileTab.icon() = when (this) {
    ProfileTab.Overview -> Icons.Rounded.Person
    ProfileTab.Games -> Icons.Rounded.SportsEsports
    ProfileTab.Achievements -> Icons.Rounded.EmojiEvents
    ProfileTab.Leaderboard -> Icons.Rounded.Leaderboard
    ProfileTab.TopGames -> Icons.Rounded.LocalFireDepartment
    ProfileTab.Stats -> Icons.Rounded.BarChart
}

@Composable
internal fun profileCardBorder(alpha: Float = 0.58f): BorderStroke {
    return BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = alpha))
}

private fun profileMessageRes(key: String): Int = when (key) {
    "profile_signed_in" -> R.string.profile_signed_in
    "profile_account_created" -> R.string.profile_account_created
    "profile_password_reset_sent" -> R.string.profile_password_reset_sent
    "profile_name_updated" -> R.string.profile_name_updated
    "profile_signed_out" -> R.string.profile_signed_out
    "profile_pro_updated" -> R.string.profile_pro_updated
    "profile_device_public" -> R.string.profile_device_public_done
    "profile_device_private" -> R.string.profile_device_private_done
    "profile_device_deleted" -> R.string.profile_device_deleted
    "profile_cloud_saved" -> R.string.profile_cloud_saved
    "profile_cloud_restored" -> R.string.profile_cloud_restored
    "profile_cloud_deleted" -> R.string.profile_cloud_deleted
    "profile_friend_request_sent" -> R.string.profile_friend_request_sent
    "profile_friend_added" -> R.string.profile_friend_added
    "profile_friend_removed" -> R.string.profile_friend_removed
    "profile_player_blocked" -> R.string.profile_player_blocked
    "profile_player_unblocked" -> R.string.profile_player_unblocked
    else -> R.string.profile_done
}

private tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}

private fun colorForRank(rank: Int) = when (rank) {
    1 -> Color(0xFFFFC857)
    2 -> Color(0xFFB6C2D9)
    else -> Color(0xFFD89C64)
}

private fun profileAccentColor(accent: String): Color = when (accent) {
    "crimson" -> Color(0xFFE84A5F)
    "blue" -> Color(0xFF4D9EFF)
    "violet" -> Color(0xFFA979FF)
    "emerald" -> Color(0xFF36C98F)
    else -> Color(0xFFFFC857)
}

private fun accentNameRes(accent: String): Int = when (accent) {
    "crimson" -> R.string.profile_accent_crimson
    "blue" -> R.string.profile_accent_blue
    "violet" -> R.string.profile_accent_violet
    "emerald" -> R.string.profile_accent_emerald
    else -> R.string.profile_accent_gold
}

private fun calculateStreaks(activity: List<PlayerActivityDay>): Pair<Int, Int> {
    val parser = SimpleDateFormat("yyyy-MM-dd", Locale.US).apply { isLenient = false }
    val activeDays = activity
        .filter { it.playTimeMs > 0L }
        .mapNotNull { runCatching { parser.parse(it.day)?.time }.getOrNull() }
        .distinct()
        .sorted()
    if (activeDays.isEmpty()) return 0 to 0

    var best = 1
    var run = 1
    for (index in 1 until activeDays.size) {
        val gapDays = (activeDays[index] - activeDays[index - 1]) / 86_400_000L
        run = if (gapDays == 1L) run + 1 else 1
        best = maxOf(best, run)
    }

    val today = Calendar.getInstance().apply {
        set(Calendar.HOUR_OF_DAY, 0)
        set(Calendar.MINUTE, 0)
        set(Calendar.SECOND, 0)
        set(Calendar.MILLISECOND, 0)
    }.timeInMillis
    val lastGap = (today - activeDays.last()) / 86_400_000L
    if (lastGap > 1L) return 0 to best

    var current = 1
    for (index in activeDays.lastIndex downTo 1) {
        if ((activeDays[index] - activeDays[index - 1]) / 86_400_000L == 1L) current++ else break
    }
    return current to best
}

private fun playTimeWithinDays(activity: List<PlayerActivityDay>, days: Int): Long {
    val parser = SimpleDateFormat("yyyy-MM-dd", Locale.US).apply { isLenient = false }
    val today = Calendar.getInstance().apply {
        set(Calendar.HOUR_OF_DAY, 0)
        set(Calendar.MINUTE, 0)
        set(Calendar.SECOND, 0)
        set(Calendar.MILLISECOND, 0)
    }.timeInMillis
    val earliest = today - (days.coerceAtLeast(1) - 1L) * 86_400_000L
    return activity.sumOf { day ->
        val timestamp = runCatching { parser.parse(day.day)?.time }.getOrNull()
        if (timestamp != null && timestamp in earliest..(today + 86_399_999L)) day.playTimeMs else 0L
    }
}

@Composable
private fun formatDuration(durationMs: Long): String {
    val totalMinutes = (durationMs / 60_000L).coerceAtLeast(0L)
    val hours = totalMinutes / 60L
    val minutes = totalMinutes % 60L
    return when {
        hours > 0L -> stringResource(R.string.profile_duration_hours_minutes_format, hours, minutes)
        else -> stringResource(R.string.profile_duration_minutes_format, minutes)
    }
}

private fun formatDate(timestampMs: Long): String {
    return DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(timestampMs))
}
