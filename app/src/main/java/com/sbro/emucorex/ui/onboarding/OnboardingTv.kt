// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.onboarding

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.ArrowForward
import androidx.compose.material.icons.rounded.Block
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Cloud
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Leaderboard
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.RadioButtonChecked
import androidx.compose.material.icons.rounded.RadioButtonUnchecked
import androidx.compose.material.icons.rounded.SaveAlt
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.core.PerformanceProfiles
import com.sbro.emucorex.ui.common.tvChosen
import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Button
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.TextButton
import kotlinx.coroutines.delay
import kotlin.time.Duration.Companion.milliseconds

internal class TvOnboardingActions(
    val onPage: (Int) -> Unit,
    val onFinish: () -> Unit,
    val onProfile: (Int) -> Unit,
    val onBuyPro: () -> Unit,
    val onSupport: (() -> Unit)?,
    val onBios: () -> Unit,
    val onGames: () -> Unit,
    val onRemoveGames: (String) -> Unit,
    val onDataLocation: () -> Unit
)

/**
 * The first steps on a TV: everything of a page is on the screen at once, large enough to read from a sofa, and
 * one bar at the bottom leads through the pages. Only what there is to choose takes the focus before that bar.
 */
@Composable
internal fun TvOnboarding(uiState: OnboardingUiState, actions: TvOnboardingActions, modifier: Modifier = Modifier) {
    val page = uiState.currentPage
    val last = uiState.totalPages - 1
    val content = remember(uiState.totalPages) { List(uiState.totalPages) { FocusRequester() } }
    val primary = remember { FocusRequester() }
    BackHandler(enabled = page > 0) { actions.onPage(page - 1) }

    // Where a page starts: at its choice if there is one to make, else at the button that goes on.
    val latest by rememberUpdatedState(uiState)
    val windowFocused = LocalWindowInfo.current.isWindowFocused
    // At the very first start the page is there before its window has the focus.
    var placed by remember { mutableIntStateOf(-1) }
    LaunchedEffect(page, windowFocused) {
        if (!windowFocused || placed == page) return@LaunchedEffect
        val choice = page == PAGE_PROFILE || page == PAGE_SETUP && !latest.canContinue
        repeat(12) {
            delay(40.milliseconds)
            val focused = runCatching { (if (choice) content[page] else primary).requestFocus() }.getOrDefault(false)
            if (focused) {
                placed = page
                return@LaunchedEffect
            }
        }
    }

    Column(modifier.padding(horizontal = 24.dp).padding(top = 12.dp, bottom = 8.dp)) {
        AnimatedContent(
            targetState = page,
            transitionSpec = {
                val forward = if (targetState > initialState) 1 else -1
                (fadeIn(tween(260)) + slideInHorizontally(tween(320)) { forward * it / 10 }) togetherWith fadeOut(tween(120))
            },
            modifier = Modifier.fillMaxWidth().weight(1f),
            label = "tv-onboarding-page"
        ) { shown ->
            Box(
                Modifier
                    .fillMaxSize()
                    .focusRequester(content[shown])
                    .focusProperties { onExit = { if (requestedFocusDirection == androidx.compose.ui.focus.FocusDirection.Down) primary.requestFocus() } }
                    .tvFocusGroup()
            ) {
                when (shown) {
                    PAGE_PROFILE -> ProfilePage(uiState, actions)
                    PAGE_SETUP -> SetupPage(uiState, actions)
                    PAGE_PRO -> ProPage(uiState, actions)
                    else -> PicturePage(shown)
                }
            }
        }
        Spacer(Modifier.height(12.dp))
        Row(
            Modifier
                .fillMaxWidth()
                .height(52.dp)
                .focusProperties { onExit = { if (requestedFocusDirection == androidx.compose.ui.focus.FocusDirection.Up) { val _ = content[page].requestFocus() } } }
                .focusGroup(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                repeat(uiState.totalPages) { PageDot(selected = it == page) }
            }
            if (page > 0) {
                OutlinedButton(
                    onClick = { actions.onPage(page - 1) },
                    modifier = Modifier.height(48.dp).widthIn(min = 132.dp),
                    shape = neonShape(16.dp),
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline.copy(alpha = 0.35f)),
                    contentPadding = PaddingValues(horizontal = 20.dp)
                ) {
                    Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = null, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.width(8.dp))
                    Text(stringResource(R.string.onboarding_back), style = MaterialTheme.typography.titleMedium)
                }
                Spacer(Modifier.width(16.dp))
            }
            Button(
                onClick = { if (page < last) actions.onPage(page + 1) else actions.onFinish() },
                enabled = page < last || uiState.canContinue,
                modifier = Modifier.height(48.dp).widthIn(min = 156.dp).focusRequester(primary),
                shape = neonShape(16.dp),
                contentPadding = PaddingValues(horizontal = 24.dp)
            ) {
                Text(
                    stringResource(if (page < last) R.string.onboarding_next else R.string.onboarding_get_started),
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold)
                )
                Spacer(Modifier.width(8.dp))
                Icon(Icons.AutoMirrored.Rounded.ArrowForward, contentDescription = null, modifier = Modifier.size(20.dp))
            }
        }
    }
}

private const val PAGE_PROFILE = 3
private const val PAGE_PRO = 6
private const val PAGE_SETUP = 8

@Composable
private fun PageDot(selected: Boolean) {
    val width by animateDpAsState(if (selected) 28.dp else 10.dp, tween(300), label = "tv-onboarding-dot")
    Box(
        Modifier
            .size(width = width, height = 10.dp)
            .clip(CircleShape)
            .background(
                if (selected) MaterialTheme.colorScheme.primary
                else MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.3f)
            )
    )
}

/** The animated picture on the left, what it is about on the right. */
@Composable
private fun PictureLayout(scene: OnboardingScene, title: String, text: String, below: @Composable ColumnScope.() -> Unit = {}) {
    Row(
        Modifier.fillMaxSize(),
        horizontalArrangement = Arrangement.spacedBy(40.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        BoxWithConstraints(Modifier.weight(1.12f).fillMaxHeight(), contentAlignment = Alignment.Center) {
            OnboardingSceneCard(scene = scene, exactWidth = minOf(maxWidth, maxHeight * 1.6f))
        }
        Column(Modifier.weight(1f)) {
            Heading(title, text)
            below()
        }
    }
}

@Composable
private fun Heading(title: String, text: String) {
    Text(
        title,
        style = MaterialTheme.typography.displaySmall.copy(fontWeight = FontWeight.Bold),
        color = MaterialTheme.colorScheme.onBackground
    )
    Spacer(Modifier.height(10.dp))
    Text(text, style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
}

@Composable
private fun PicturePage(page: Int) {
    when (page) {
        0 -> PictureLayout(OnboardingScene.Welcome, stringResource(R.string.onboarding_page_1_title), stringResource(R.string.onboarding_page_1_short))
        1 -> PictureLayout(OnboardingScene.Emulation, stringResource(R.string.onboarding_page_2_title), stringResource(R.string.onboarding_page_2_short))
        2 -> PictureLayout(OnboardingScene.Library, stringResource(R.string.onboarding_page_3_title), stringResource(R.string.onboarding_page_3_short))
        4 -> PictureLayout(OnboardingScene.Cloud, stringResource(R.string.onboarding_drive_title), stringResource(R.string.onboarding_drive_subtitle)) {
            Fact(Icons.Rounded.CheckCircle, stringResource(R.string.onboarding_drive_included))
            Fact(Icons.Rounded.Block, stringResource(R.string.onboarding_drive_excluded))
            Fact(Icons.Rounded.Schedule, stringResource(R.string.onboarding_drive_schedule))
        }
        5 -> PictureLayout(OnboardingScene.Account, stringResource(R.string.onboarding_account_title), stringResource(R.string.onboarding_account_subtitle)) {
            Fact(Icons.Rounded.Cloud, stringResource(R.string.onboarding_account_cloud))
            Fact(Icons.Rounded.Leaderboard, stringResource(R.string.onboarding_account_community))
            Fact(Icons.Rounded.Lock, stringResource(R.string.onboarding_account_note))
        }
        else -> PictureLayout(OnboardingScene.Arcade, stringResource(R.string.namco_guide_title), stringResource(R.string.namco_guide_subtitle))
    }
}

@Composable
private fun Fact(icon: ImageVector, text: String) {
    Row(Modifier.padding(top = 14.dp), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(24.dp))
        Text(text, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

@Composable
private fun ProPage(uiState: OnboardingUiState, actions: TvOnboardingActions) {
    PictureLayout(OnboardingScene.Pro, stringResource(R.string.onboarding_pro_title), stringResource(R.string.onboarding_pro_subtitle)) {
        Fact(Icons.Rounded.CheckCircle, stringResource(R.string.pro_feature_theme))
        Fact(Icons.Rounded.CheckCircle, stringResource(R.string.pro_feature_support))
        Spacer(Modifier.height(20.dp))
        val price = when {
            uiState.isProUnlocked -> stringResource(R.string.pro_status_active)
            uiState.proPrice != null -> uiState.proPrice
            uiState.isProProductLoading -> stringResource(R.string.pro_price_loading)
            else -> stringResource(R.string.pro_price_unavailable)
        }
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(18.dp)) {
            if (!uiState.isProUnlocked) {
                OutlinedButton(
                    onClick = actions.onBuyPro,
                    enabled = !uiState.isProPurchaseInProgress && !uiState.isProProductLoading,
                    modifier = Modifier.height(48.dp),
                    shape = neonShape(16.dp),
                    contentPadding = PaddingValues(horizontal = 20.dp)
                ) {
                    Icon(Icons.Rounded.Star, contentDescription = null, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.width(8.dp))
                    Text(
                        stringResource(if (uiState.isProPurchaseInProgress) R.string.pro_purchase_busy else R.string.settings_pro_buy),
                        style = MaterialTheme.typography.titleMedium
                    )
                }
            }
            Text(price, style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary)
        }
        actions.onSupport?.let { onSupport ->
            Spacer(Modifier.height(8.dp))
            TextButton(onClick = onSupport, enabled = !uiState.isProPurchaseInProgress && !uiState.isProProductLoading) {
                Text(stringResource(R.string.settings_pro_support_more), style = MaterialTheme.typography.titleSmall)
            }
        }
    }
}

/** A heading over cards that stand side by side and are equally tall. */
@Composable
private fun CardsPage(title: String, text: String, below: @Composable ColumnScope.() -> Unit = {}, cards: @Composable RowScope.() -> Unit) {
    Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.Center) {
        Heading(title, text)
        Spacer(Modifier.height(24.dp))
        Row(Modifier.fillMaxWidth().height(IntrinsicSize.Max), horizontalArrangement = Arrangement.spacedBy(18.dp), content = cards)
        below()
    }
}

@Composable
private fun ProfilePage(uiState: OnboardingUiState, actions: TvOnboardingActions) {
    CardsPage(stringResource(R.string.onboarding_profile_title), stringResource(R.string.onboarding_profile_subtitle)) {
        @Composable
        fun profile(id: Int, title: Int, text: Int) {
            val selected = uiState.performanceProfile == id
            Card(selected = selected, chosen = selected, onClick = { actions.onProfile(id) }) {
                Icon(
                    if (selected) Icons.Rounded.RadioButtonChecked else Icons.Rounded.RadioButtonUnchecked,
                    contentDescription = null,
                    tint = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.size(28.dp)
                )
                CardTexts(stringResource(title), stringResource(text))
            }
        }
        profile(PerformanceProfiles.SAFE, R.string.onboarding_profile_safe_title, R.string.onboarding_profile_safe_desc)
        profile(PerformanceProfiles.FAST, R.string.onboarding_profile_fast_title, R.string.onboarding_profile_fast_desc)
        profile(PerformanceProfiles.ULTRA, R.string.onboarding_profile_ultra_title, R.string.onboarding_profile_ultra_desc)
    }
}

@Composable
private fun SetupPage(uiState: OnboardingUiState, actions: TvOnboardingActions) {
    val ready = Color(0xFF1B8A5A)
    val missing = MaterialTheme.colorScheme.tertiary
    val wrong = MaterialTheme.colorScheme.error
    CardsPage(
        title = stringResource(R.string.onboarding_title),
        text = stringResource(R.string.onboarding_subtitle),
        below = {
            if (uiState.gamePaths.isNotEmpty()) {
                Row(Modifier.padding(top = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    uiState.gamePaths.take(4).forEach { path ->
                        OutlinedButton(
                            onClick = { actions.onRemoveGames(path) },
                            modifier = Modifier.weight(1f, fill = false),
                            shape = neonShape(14.dp),
                            contentPadding = PaddingValues(horizontal = 14.dp)
                        ) {
                            Icon(Icons.Rounded.FolderOpen, contentDescription = null, modifier = Modifier.size(18.dp))
                            Spacer(Modifier.width(8.dp))
                            Text(
                                DocumentPathResolver.getFallbackDisplayName(path),
                                modifier = Modifier.weight(1f, fill = false),
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                            Spacer(Modifier.width(8.dp))
                            Icon(Icons.Rounded.Close, contentDescription = stringResource(R.string.game_folders_remove), modifier = Modifier.size(18.dp))
                        }
                    }
                }
            }
        }
    ) {
        SetupCard(
            icon = Icons.Rounded.Memory,
            title = stringResource(R.string.onboarding_bios_title),
            text = uiState.biosPath?.let(DocumentPathResolver::getFallbackDisplayName) ?: stringResource(R.string.onboarding_bios_desc),
            status = when {
                uiState.biosPath == null -> stringResource(R.string.onboarding_status_required) to missing
                uiState.biosValid -> stringResource(R.string.onboarding_status_ready) to ready
                else -> stringResource(R.string.onboarding_status_invalid_bios) to wrong
            },
            chosen = !uiState.biosValid,
            onClick = actions.onBios
        )
        SetupCard(
            icon = Icons.Rounded.FolderOpen,
            title = stringResource(R.string.onboarding_games_title),
            text = stringResource(R.string.onboarding_games_desc),
            status = when {
                uiState.gamePath == null -> stringResource(R.string.onboarding_status_required) to missing
                uiState.hasGames -> stringResource(R.string.onboarding_status_ready) to ready
                uiState.gameFolderReady -> stringResource(R.string.home_empty_title) to missing
                else -> stringResource(R.string.onboarding_status_invalid_folder) to wrong
            },
            chosen = uiState.biosValid,
            onClick = actions.onGames
        )
        val onCard = uiState.sdCardDataPath != null && uiState.emulatorDataPath == uiState.sdCardDataPath
        SetupCard(
            icon = Icons.Rounded.SaveAlt,
            title = stringResource(R.string.emulator_data_location_title),
            text = when {
                uiState.emulatorDataPath.isNullOrBlank() -> stringResource(R.string.emulator_data_location_internal_description)
                onCard -> stringResource(R.string.emulator_data_location_sd_card_description)
                else -> DocumentPathResolver.getFallbackDisplayName(uiState.emulatorDataPath)
            },
            status = stringResource(
                when {
                    uiState.emulatorDataPath.isNullOrBlank() -> R.string.emulator_data_location_internal
                    onCard -> R.string.emulator_data_location_sd_card
                    else -> R.string.onboarding_status_custom_folder
                }
            ) to ready,
            chosen = false,
            onClick = actions.onDataLocation
        )
    }
}

@Composable
private fun RowScope.SetupCard(icon: ImageVector, title: String, text: String, status: Pair<String, Color>, chosen: Boolean, onClick: () -> Unit) {
    Card(selected = false, chosen = chosen, onClick = onClick) {
        Box(
            Modifier
                .size(48.dp)
                .clip(neonShape(16.dp))
                .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)),
            contentAlignment = Alignment.Center
        ) {
            Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(26.dp))
        }
        CardTexts(title, text)
        Spacer(Modifier.weight(1f))
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Box(Modifier.size(8.dp).clip(CircleShape).background(status.second))
            Text(status.first, style = MaterialTheme.typography.titleSmall, color = status.second)
        }
    }
}

@Composable
private fun RowScope.Card(selected: Boolean, chosen: Boolean, onClick: () -> Unit, content: @Composable ColumnScope.() -> Unit) {
    Surface(
        onClick = onClick,
        modifier = Modifier.weight(1f).fillMaxHeight().tvChosen(chosen),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.92f),
        tonalElevation = if (selected) 6.dp else 2.dp,
        border = BorderStroke(
            1.dp,
            if (selected) MaterialTheme.colorScheme.primary.copy(alpha = 0.7f) else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.4f)
        )
    ) {
        Column(Modifier.fillMaxHeight().padding(20.dp), verticalArrangement = Arrangement.spacedBy(12.dp), content = content)
    }
}

@Composable
private fun CardTexts(title: String, text: String) {
    Text(title, style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold), color = MaterialTheme.colorScheme.onSurface)
    Text(text, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)
}
