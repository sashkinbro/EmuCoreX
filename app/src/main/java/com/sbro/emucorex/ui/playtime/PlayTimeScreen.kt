// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.playtime

import kotlinx.coroutines.flow.collectLatest
import com.sbro.emucorex.ui.common.turn
import com.sbro.emucorex.ui.common.SwipedPages
import com.sbro.emucorex.ui.common.SwipedPageList
import com.sbro.emucorex.ui.common.ProvideGamepadShoulderActions
import com.sbro.emucorex.ui.common.PagedTabsState
import com.sbro.emucorex.ui.common.CollapsingHeaderState
import com.sbro.emucorex.ui.common.CollapsingHeaderLayout
import com.sbro.emucorex.core.LocalTvUiEnvironment
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.Stable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.derivedStateOf
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import com.sbro.emucorex.tv.TvPageStart
import com.sbro.emucorex.ui.common.tvChosen
import com.sbro.emucorex.ui.common.tvFocusGroup
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.wrapContentWidth
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxHeight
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
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CloudOff
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.QueryStats
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.SportsEsports
import androidx.compose.material.icons.rounded.Timer
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.data.PlayTimeDays
import com.sbro.emucorex.data.PlayTimeSession
import com.sbro.emucorex.data.PlayTimeSource
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.common.GameCoverArt
import com.sbro.emucorex.ui.common.ScreenTopBar
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.common.gameCoverContentScale
import com.sbro.emucorex.ui.common.gameCoverShape
import com.sbro.emucorex.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucorex.ui.common.shimmer
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.neon.neonChipShape
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonShapeCorners
import com.sbro.emucorex.ui.theme.style.FilterChip
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.Surface
import java.text.DateFormat
import java.util.Date
import com.sbro.emucorex.ui.common.FadingLazyColumn
import com.sbro.emucorex.ui.theme.style.CircularProgressIndicator

private val WideContentWidth = 720.dp

@Composable
fun PlayTimeScreen(
    focus: PlayTimeFocus?,
    onBackClick: () -> Unit,
    viewModel: PlayTimeViewModel = viewModel()
) {
    val uiState by viewModel.uiState.collectAsState()
    LaunchedEffect(focus) { viewModel.open(focus) }
    PlayTimeContent(uiState, onBackClick, viewModel::refresh, viewModel::selectGame)
}

@Composable
internal fun PlayTimeContent(
    uiState: PlayTimeUiState,
    onBackClick: () -> Unit,
    onRefresh: () -> Unit,
    onSelect: (String?) -> Unit
) {
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(navigationBarsHorizontalPaddingValues())
    ) {
        val wide = maxWidth >= WideContentWidth
        val padding = PaddingValues(bottom = 28.dp + bottomInset)
        val topBar = @Composable {
            PlayTimeTopBar(
                source = uiState.source.takeUnless { uiState.isLoading },
                refreshing = uiState.isRefreshing,
                onBackClick = onBackClick,
                onRefresh = onRefresh
            )
        }
        if (!uiState.isLoading && uiState.games.isNotEmpty() && !LocalTvUiEnvironment.current.enabled) {
            PlayTimePages(uiState, wide, padding, onSelect, topBar)
            return@BoxWithConstraints
        }
        FadingLazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = padding,
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            item(key = "top_bar") { topBar() }
            if (uiState.isLoading) {
                item(key = "skeleton") { PlayTimeSkeleton(wide = wide) }
                return@FadingLazyColumn
            }
            if (uiState.games.isNotEmpty()) {
                item(key = "selector") {
                    GameSelector(games = uiState.games, selectedGameKey = uiState.selectedGameKey, onSelect = onSelect)
                }
            }
            playTimeItems(uiState, wide)
        }
    }
}

/** All the games together and every game are pages side by side, swiped as the tabs of the settings are. */
@Composable
private fun PlayTimePages(
    uiState: PlayTimeUiState,
    wide: Boolean,
    padding: PaddingValues,
    onSelect: (String?) -> Unit,
    topBar: @Composable () -> Unit
) {
    val keys = remember(uiState.games) { listOf(ALL_GAMES) + uiState.games.map { it.gameKey } }
    val pages = rememberSaveable(saver = playTimePagesSaver(keys)) { PlayTimePagesState(keys, uiState.selectedGameKey ?: ALL_GAMES) }
    val tabs = pages.tabs
    val scope = rememberCoroutineScope()
    val select = rememberUpdatedState(onSelect)
    val chosenCard = remember { FocusRequester() }
    LaunchedEffect(keys) { tabs.update(keys) }
    LaunchedEffect(pages) {
        var open = tabs.settled
        snapshotFlow { tabs.settled }.collectLatest { key ->
            select.value(key.takeUnless { it == ALL_GAMES })
            if (key == open) return@collectLatest
            open = key
            tabs.rewindOthers(key)
            // The new page is at its top, and above it is the row that says which game it is.
            pages.bar.comeBack()
        }
    }
    ProvideGamepadShoulderActions(
        onPrevious = { tabs.turn(-1, scope, chosenCard) },
        onNext = { tabs.turn(1, scope, chosenCard) }
    )
    CollapsingHeaderLayout(
        state = pages.bar,
        list = { tabs.list(tabs.current) },
        modifier = Modifier.fillMaxSize(),
        bar = {
            Column(Modifier.padding(bottom = 14.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                topBar()
                GameSelector(
                    games = uiState.games,
                    selectedGameKey = tabs.current.takeUnless { it == ALL_GAMES },
                    onSelect = { tabs.goTo(it ?: ALL_GAMES, scope) },
                    selectedFocus = chosenCard
                )
            }
        },
        strip = {},
        pages = {
            SwipedPages(tabs) { key, modifier ->
                val state = remember(uiState, key) { uiState.copy(selectedGameKey = key.takeUnless { it == ALL_GAMES }) }
                // A game that is gone after a refresh: its page is taken away in the next moment.
                if (key == ALL_GAMES || state.selectedGame != null) {
                    SwipedPageList(
                        list = tabs.list(key),
                        modifier = modifier,
                        contentPadding = padding,
                        verticalArrangement = Arrangement.spacedBy(14.dp)
                    ) { playTimeItems(state, wide) }
                }
            }
        }
    )
}

/** The page of all the games; a game's key is never empty. */
private const val ALL_GAMES = ""

/** The page that is open, where it stands and how much of the bar is away; outlives a turn of the screen. */
@Stable
internal class PlayTimePagesState(keys: List<String>, open: String, scroll: IntArray? = null, barGone: Float = 0f) {
    val tabs = PagedTabsState(keys, open.takeIf { it in keys } ?: keys.first(), scroll)
    val bar = CollapsingHeaderState(barGone)
}

private fun playTimePagesSaver(keys: List<String>) = Saver<PlayTimePagesState, ArrayList<Any>>(
    save = { state ->
        val open = state.tabs.aimedAt
        val list = state.tabs.list(open)
        arrayListOf(open, list.firstVisibleItemIndex, list.firstVisibleItemScrollOffset, state.bar.gone)
    },
    restore = { saved ->
        val open = saved[0] as String
        if (open in keys) PlayTimePagesState(keys, open, intArrayOf(saved[1] as Int, saved[2] as Int), saved[3] as Float) else null
    }
)

/** What is under the row of games: the whole of [state], or its chosen game. */
private fun LazyListScope.playTimeItems(state: PlayTimeUiState, wide: Boolean) {
    item(key = "summary") {
        SummaryRow(uiState = state, modifier = Modifier.padding(horizontal = ScreenHorizontalPadding))
    }
    if (state.source == PlayTimeSource.DeviceFallback) {
        item(key = "fallback") {
            NoticeRow(
                icon = Icons.Rounded.CloudOff,
                text = stringResource(R.string.play_time_source_fallback),
                modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
            )
        }
    }

    val selected = state.selectedGame
    val selectedHasTime = selected == null || selected.totalMs > 0L
    if (!state.hasAnyPlayTime || !selectedHasTime) {
        item(key = "empty") {
            EmptyPlayTimeCard(
                body = stringResource(
                    if (selected == null) R.string.play_time_no_sessions_body else R.string.play_time_no_game_sessions_body
                ),
                modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
            )
        }
        return
    }

    if (selected == null) {
        item(key = "charts") {
            ChartsBlock(
                days = state.days,
                games = state.games.filter { it.totalMs > 0L }.take(6),
                wide = wide,
                modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
            )
        }
    }

    val sessions = state.visibleSessions.take(MAX_SESSIONS)
    item(key = "sessions_header") {
        SectionHeader(
            title = stringResource(R.string.play_time_recent_sessions),
            // Only a device-only log needs the hint; profile sessions cover every device.
            note = if (state.source == PlayTimeSource.Profile && !state.hasProfileSessions) {
                stringResource(R.string.play_time_device_sessions_note)
            } else {
                null
            },
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
        )
    }
    if (sessions.isEmpty()) {
        item(key = "sessions_empty") {
            NoticeRow(
                icon = Icons.Rounded.PhoneAndroid,
                text = stringResource(R.string.play_time_no_device_sessions),
                modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
            )
        }
    } else {
        val columns = if (wide) 2 else 1
        items(sessions.chunked(columns), key = { row -> row.first().id }) { row ->
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = ScreenHorizontalPadding),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                row.forEach { session ->
                    SessionRow(session = session, modifier = Modifier.weight(1f))
                }
                repeat(columns - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}

private const val MAX_SESSIONS = 40

@Composable
private fun PlayTimeTopBar(
    source: PlayTimeSource?,
    refreshing: Boolean,
    onBackClick: () -> Unit,
    onRefresh: () -> Unit
) {
    val subtitle = when (source) {
        PlayTimeSource.Profile -> stringResource(R.string.play_time_source_profile)
        PlayTimeSource.Device, PlayTimeSource.DeviceFallback -> stringResource(R.string.play_time_source_device)
        null -> null
    }
    ScreenTopBar(
        title = stringResource(R.string.play_time_title),
        subtitle = subtitle,
        onBackClick = onBackClick,
        backContentColor = MaterialTheme.colorScheme.onSurface,
        modifier = Modifier.padding(
            start = ScreenHorizontalPadding,
            end = ScreenHorizontalPadding,
            top = appScreenTopPadding(),
            bottom = 4.dp
        ),
        actions = {
            Box(modifier = Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                if (refreshing) {
                    CircularProgressIndicator(modifier = Modifier.size(22.dp), strokeWidth = 2.dp)
                } else {
                    IconButton(onClick = onRefresh) {
                        Icon(
                            imageVector = Icons.Rounded.Refresh,
                            contentDescription = stringResource(R.string.home_refresh),
                            tint = MaterialTheme.colorScheme.primary
                        )
                    }
                }
            }
        }
    )
}

@Composable
private fun GameSelector(
    games: List<PlayTimeGameEntry>,
    selectedGameKey: String?,
    onSelect: (String?) -> Unit,
    selectedFocus: FocusRequester = remember { FocusRequester() }
) {
    val listState = rememberLazyListState()
    var focused by remember { mutableStateOf(false) }
    // A TV starts at the game the page was opened for.
    val selectedShown by remember(selectedGameKey) {
        derivedStateOf { selectedGameKey == null || listState.layoutInfo.visibleItemsInfo.any { it.key == selectedGameKey } }
    }
    TvPageStart(loading = !selectedShown && games.any { it.gameKey == selectedGameKey }) { selectedFocus.requestFocus() }
    fun Modifier.chosen(chosen: Boolean) = if (chosen) tvChosen(true).focusRequester(selectedFocus) else this
    LaunchedEffect(selectedGameKey, games.size) {
        val index = games.indexOfFirst { it.gameKey == selectedGameKey }
        if (index >= 0) listState.animateScrollToItem(index + 1) else listState.animateScrollToItem(0)
        // With keys the frame goes along with the choice.
        if (focused) runCatching { selectedFocus.requestFocus() }
    }
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        SectionHeader(
            title = stringResource(R.string.play_time_filter_game),
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
        )
        FadingLazyRow(
            modifier = Modifier.onFocusChanged { focused = it.hasFocus }.tvFocusGroup(),
            state = listState,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalAlignment = Alignment.CenterVertically,
            contentPadding = PaddingValues(horizontal = ScreenHorizontalPadding)
        ) {
            item(key = "all") {
                FilterChip(
                    modifier = Modifier.chosen(selectedGameKey == null),
                    shape = neonChipShape(),
                    selected = selectedGameKey == null,
                    onClick = { onSelect(null) },
                    colors = FilterChipDefaults.filterChipColors(
                        selectedContainerColor = MaterialTheme.colorScheme.primaryContainer,
                        selectedLabelColor = MaterialTheme.colorScheme.onPrimaryContainer,
                        selectedLeadingIconColor = MaterialTheme.colorScheme.onPrimaryContainer
                    ),
                    label = { Text(stringResource(R.string.play_time_all_games)) },
                    leadingIcon = { Icon(Icons.Rounded.QueryStats, contentDescription = null, modifier = Modifier.size(18.dp)) }
                )
            }
            items(games, key = { it.gameKey }) { game ->
                GameSelectorCard(
                    game = game,
                    selected = game.gameKey == selectedGameKey,
                    onClick = { onSelect(game.gameKey) },
                    modifier = Modifier.chosen(game.gameKey == selectedGameKey)
                )
            }
        }
    }
}

@Composable
private fun GameSelectorCard(
    game: PlayTimeGameEntry,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val shape = neonShape(18.dp)
    Surface(
        modifier = modifier,
        onClick = onClick,
        shape = shape,
        color = if (selected) MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.55f) else MaterialTheme.colorScheme.surface,
        border = BorderStroke(
            if (selected) 2.dp else 1.dp,
            if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f)
        )
    ) {
        Row(
            modifier = Modifier.padding(10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            CoverThumb(game = game, width = 44.dp, height = 62.dp)
            Column(
                modifier = Modifier.widthIn(min = 120.dp, max = 180.dp),
                verticalArrangement = Arrangement.spacedBy(3.dp)
            ) {
                Text(
                    text = game.title,
                    style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = formatPlayDuration(game.totalMs),
                    style = MaterialTheme.typography.labelMedium,
                    color = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
    }
}

@Composable
private fun CoverThumb(game: PlayTimeGameEntry, width: androidx.compose.ui.unit.Dp, height: androidx.compose.ui.unit.Dp) {
    GameCoverArt(
        coverPath = game.coverArtPath,
        fallbackTitle = game.title,
        showTitleWhileLoading = false,
        shimmerWhileLoading = false,
        decodeWidth = 200,
        decodeHeight = 300,
        modifier = Modifier
            .size(width = width, height = height)
            .clip(gameCoverShape(game.coverArtPath, neonShape(6.dp))),
        contentScale = gameCoverContentScale(game.coverArtPath, ContentScale.Crop)
    )
}

@Composable
private fun SummaryRow(uiState: PlayTimeUiState, modifier: Modifier = Modifier) {
    Row(
        modifier = modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        SummaryTile(
            icon = Icons.Rounded.Timer,
            label = stringResource(R.string.play_time_total_time),
            value = formatPlayDuration(uiState.totalMs),
            modifier = Modifier.weight(1f)
        )
        SummaryTile(
            icon = Icons.Rounded.Schedule,
            label = stringResource(R.string.play_time_sessions),
            value = uiState.sessionCount.toString(),
            modifier = Modifier.weight(1f)
        )
        if (uiState.selectedGameKey == null) {
            SummaryTile(
                icon = Icons.Rounded.SportsEsports,
                label = stringResource(R.string.play_time_games_played),
                value = uiState.gamesPlayed.toString(),
                modifier = Modifier.weight(1f)
            )
        }
    }
}

@Composable
private fun SummaryTile(
    icon: ImageVector,
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.heightIn(min = 96.dp),
        shape = neonShape(20.dp),
        color = MaterialTheme.colorScheme.surface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.08f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(20.dp))
            Text(
                text = value,
                style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Black),
                color = MaterialTheme.colorScheme.onSurface,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
            Text(
                text = label,
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun ChartsBlock(
    days: List<PlayTimeDayEntry>,
    games: List<PlayTimeGameEntry>,
    wide: Boolean,
    modifier: Modifier = Modifier
) {
    if (wide) {
        Row(modifier = modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            ChartCard(stringResource(R.string.play_time_daily_chart), Modifier.weight(1f)) { DayChart(days) }
            ChartCard(stringResource(R.string.play_time_games_chart), Modifier.weight(1f)) { GameTotalsChart(games) }
        }
    } else {
        Column(modifier = modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            ChartCard(stringResource(R.string.play_time_daily_chart)) { DayChart(days) }
            ChartCard(stringResource(R.string.play_time_games_chart)) { GameTotalsChart(games) }
        }
    }
}

@Composable
private fun ChartCard(
    title: String,
    modifier: Modifier = Modifier,
    content: @Composable () -> Unit
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface
            )
            content()
        }
    }
}

@Composable
private fun DayChart(days: List<PlayTimeDayEntry>) {
    val maxValue = days.maxOfOrNull { it.totalMs }?.coerceAtLeast(1L) ?: 1L
    val today = remember(days) { PlayTimeDays.startOfDay(System.currentTimeMillis()) }
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(150.dp),
        horizontalArrangement = Arrangement.spacedBy(5.dp),
        verticalAlignment = Alignment.Bottom
    ) {
        days.forEachIndexed { index, day ->
            val fraction = (day.totalMs.toFloat() / maxValue.toFloat()).coerceIn(0f, 1f)
            val isToday = day.dayStartMs == today
            Column(
                modifier = Modifier.weight(1f).fillMaxHeight(),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Box(
                    modifier = Modifier.weight(1f).fillMaxWidth(),
                    contentAlignment = Alignment.BottomCenter
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth(0.72f)
                            .fillMaxHeight(if (day.totalMs > 0L) fraction.coerceAtLeast(0.06f) else 0.03f)
                            .clip(neonShapeCorners(topStart = 6.dp, topEnd = 6.dp))
                            .background(
                                when {
                                    day.totalMs <= 0L -> MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.35f)
                                    isToday -> MaterialTheme.colorScheme.primary
                                    else -> MaterialTheme.colorScheme.primary.copy(alpha = 0.7f)
                                }
                            )
                    )
                }
                // Every other label keeps 14 dates readable on a phone; today always shows, and the date
                // next to it is left out so the wider "today" label never runs into it.
                val showLabel = isToday || ((days.lastIndex - index) % 2 == 0 && index < days.lastIndex - 2)
                Text(
                    text = if (showLabel) dayLabel(day.dayStartMs, today) else "",
                    // The last label (today) is wider than its column: grow it leftwards so it isn't cut
                    // off at the card's edge.
                    modifier = if (index == days.lastIndex) {
                        Modifier.wrapContentWidth(Alignment.End, unbounded = true)
                    } else {
                        Modifier
                    },
                    style = MaterialTheme.typography.labelSmall,
                    color = if (isToday) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    softWrap = false,
                    overflow = TextOverflow.Visible
                )
            }
        }
    }
}

@Composable
private fun dayLabel(dayStartMs: Long, today: Long): String {
    val configuration = LocalConfiguration.current
    val locale = configuration.locales.get(0)
    return when (dayStartMs) {
        today -> stringResource(R.string.play_time_today)
        else -> remember(dayStartMs, locale) {
            val pattern = android.text.format.DateFormat.getBestDateTimePattern(locale, "dM")
            java.text.SimpleDateFormat(pattern, locale).format(Date(dayStartMs))
        }
    }
}

@Composable
private fun GameTotalsChart(games: List<PlayTimeGameEntry>) {
    val maxValue = games.maxOfOrNull { it.totalMs }?.coerceAtLeast(1L) ?: 1L
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        games.forEach { game ->
            val fraction = (game.totalMs.toFloat() / maxValue.toFloat()).coerceIn(0.04f, 1f)
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                CoverThumb(game = game, width = 30.dp, height = 42.dp)
                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            text = game.title,
                            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                            color = MaterialTheme.colorScheme.onSurface,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            text = formatPlayDuration(game.totalMs),
                            style = MaterialTheme.typography.labelMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(8.dp)
                            .clip(neonShape(4.dp))
                            .background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.6f))
                    ) {
                        Box(
                            modifier = Modifier
                                .fillMaxWidth(fraction)
                                .fillMaxHeight()
                                .clip(neonShape(4.dp))
                                .background(MaterialTheme.colorScheme.primary)
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun SectionHeader(title: String, modifier: Modifier = Modifier, note: String? = null) {
    Row(
        modifier = modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Bottom,
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Text(
            text = title,
            style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
            color = MaterialTheme.colorScheme.onBackground,
            modifier = Modifier.weight(1f, fill = false)
        )
        if (note != null) {
            Text(
                text = note,
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(bottom = 3.dp)
            )
        }
    }
}

@Composable
private fun SessionRow(session: PlayTimeSession, modifier: Modifier = Modifier) {
    val locale = LocalConfiguration.current.locales.get(0)
    val dateFormat = remember(locale) { DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT, locale) }
    Surface(
        modifier = modifier,
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.42f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(36.dp)
                    .clip(neonShape(11.dp))
                    .background(MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.6f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.SportsEsports,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.onPrimaryContainer,
                    modifier = Modifier.size(20.dp)
                )
            }
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = session.title,
                    style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = dateFormat.format(Date(session.startedAt)),
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            Text(
                text = formatPlayDuration(session.durationMs),
                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.primary
            )
        }
    }
}

@Composable
private fun NoticeRow(icon: ImageVector, text: String, modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.5f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.08f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 13.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.size(20.dp))
            Text(
                text = text,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

@Composable
private fun EmptyPlayTimeCard(body: String, modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.58f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 24.dp, vertical = 28.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(64.dp)
                    .clip(neonShape(20.dp))
                    .background(MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.55f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.QueryStats,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.onPrimaryContainer,
                    modifier = Modifier.size(34.dp)
                )
            }
            Text(
                text = stringResource(R.string.play_time_no_sessions_title),
                modifier = Modifier.fillMaxWidth(),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface,
                textAlign = TextAlign.Center
            )
            Text(
                text = body,
                modifier = Modifier.fillMaxWidth(),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center
            )
        }
    }
}

@Composable
private fun PlayTimeSkeleton(wide: Boolean) {
    Column(
        modifier = Modifier.padding(horizontal = ScreenHorizontalPadding),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            repeat(4) {
                Surface(shape = neonShape(18.dp), color = MaterialTheme.colorScheme.surface) {
                    Box(Modifier.size(width = 190.dp, height = 82.dp).shimmer())
                }
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            repeat(3) {
                Surface(modifier = Modifier.weight(1f), shape = neonShape(20.dp), color = MaterialTheme.colorScheme.surface) {
                    Box(Modifier.fillMaxWidth().height(96.dp).shimmer())
                }
            }
        }
        Surface(shape = neonShape(24.dp), color = MaterialTheme.colorScheme.surface) {
            Box(Modifier.fillMaxWidth().height(if (wide) 220.dp else 200.dp).shimmer())
        }
    }
}

/** Localized h/m/s units, the same ones EmuCoreV uses for its play-time labels. */
@Composable
private fun formatPlayDuration(durationMs: Long): String {
    val totalSeconds = (durationMs / 1_000L).coerceAtLeast(0L)
    val hours = totalSeconds / 3_600L
    val minutes = (totalSeconds % 3_600L) / 60L
    val seconds = totalSeconds % 60L
    return when {
        hours > 0L -> stringResource(R.string.play_time_duration_hours_minutes, hours, minutes)
        minutes > 0L -> stringResource(R.string.play_time_duration_minutes_seconds, minutes, seconds)
        else -> stringResource(R.string.play_time_duration_seconds, seconds)
    }
}
