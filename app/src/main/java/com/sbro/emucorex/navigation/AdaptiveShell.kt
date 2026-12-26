// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.navigation

import android.annotation.SuppressLint
import android.view.KeyEvent as AndroidKeyEvent
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.foundation.gestures.LocalBringIntoViewSpec
import androidx.compose.foundation.gestures.BringIntoViewSpec
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.Apps
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.DeveloperBoard
import androidx.compose.material.icons.rounded.FolderZip
import androidx.compose.material.icons.rounded.Forum
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.RateReview
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Menu
import androidx.compose.material.icons.rounded.Newspaper
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.Timer
import androidx.compose.material.icons.rounded.ViewCarousel
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material3.DrawerState
import androidx.compose.material3.DrawerValue
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalDrawerSheet
import androidx.compose.material3.ModalNavigationDrawer
import com.sbro.emucorex.ui.common.ProvideGamepadFirstFocus
import com.sbro.emucorex.ui.common.cardOutline
import com.sbro.emucorex.ui.common.focusFrame
import com.sbro.emucorex.ui.theme.style.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.movableContentOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.foundation.focusGroup
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.coerceIn
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.DrawerItemId
import com.sbro.emucorex.data.DrawerVisualStyle
import com.sbro.emucorex.tv.TvMenuItem
import com.sbro.emucorex.tv.TvMenuSection
import com.sbro.emucorex.tv.TvShell
import com.sbro.emucorex.tv.rememberTvFilesMenuItem
import com.sbro.emucorex.ui.common.ProvideGamepadMenuAction
import com.sbro.emucorex.ui.common.rememberDebouncedClick
import com.sbro.emucorex.ui.common.appStatusBarTopPadding
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.time.Duration.Companion.milliseconds
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonShapeCorners
import com.sbro.emucorex.ui.common.fadingVerticalScroll

enum class PrimaryDestination {
    Home, Search, Hub, Formats, Achievements, Profile, PlayTime, Discord, Settings, Projects, Feedback
}

private enum class MobileLeadingAction {
    Drawer,
    Back
}

internal fun shouldUseCompactModalDrawer(
    drawerEnabled: Boolean,
    selected: PrimaryDestination,
    hasBackClick: Boolean
): Boolean = drawerEnabled && (selected == PrimaryDestination.Home || !hasBackClick)

internal fun shouldEnableDrawerInteraction(
    useModalDrawer: Boolean,
    destinationSettled: Boolean
): Boolean = useModalDrawer && destinationSettled

private const val DRAWER_DESTINATION_SETTLE_MS = 220L

private val LocalDrawerVisualStyle = staticCompositionLocalOf { DrawerVisualStyle.CLASSIC }

@OptIn(ExperimentalLayoutApi::class)
@SuppressLint("ConfigurationScreenWidthHeight")
@Composable
fun AdaptiveShell(
    selected: PrimaryDestination,
    isProUnlocked: Boolean = false,
    drawerEnabled: Boolean = true,
    onNavigateHome: () -> Unit,
    onNavigateSearch: () -> Unit,
    onNavigateHub: () -> Unit = {},
    onNavigateFormats: () -> Unit,
    onNavigateSettings: () -> Unit,
    onNavigateAchievements: () -> Unit,
    onNavigateProfile: (() -> Unit)? = null,
    onNavigatePlayTime: (() -> Unit)? = null,
    onNavigateDiscord: (() -> Unit)? = null,
    onNavigateFeedback: (() -> Unit)? = null,
    onNavigateProjects: (() -> Unit)? = null,
    onNavigateGameSettingsManager: (() -> Unit)? = null,
    onNavigateDataTransfer: (() -> Unit)? = null,
    onResetAllSettings: (() -> Unit)? = null,
    onNavigateSaveManager: (() -> Unit)? = null,
    onNavigateMemoryCardManager: (() -> Unit)? = null,
    onNavigateTextureManager: (() -> Unit)? = null,
    onNavigateCheatManager: (() -> Unit)? = null,
    onBackClick: (() -> Unit)? = null,
    onLaunchGame: (() -> Unit)? = null,
    onLaunchBios: (() -> Unit)? = null,
    onOpenPs2Mode: (() -> Unit)? = null,
    content: @Composable ((() -> Unit)?) -> Unit
) {
    val context = LocalContext.current
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val preferences = remember(context) { AppPreferences(context) }
    val hiddenDrawerItems by preferences.hiddenDrawerItems.collectAsState(initial = emptySet())
    val drawerVisualStyle by preferences.drawerVisualStyle.collectAsState(initial = DrawerVisualStyle.CLASSIC)
    val navContent: @Composable () -> Unit = {
        SideNavigation(
            selected = selected,
            isProUnlocked = isProUnlocked,
            hiddenDrawerItems = hiddenDrawerItems,
            drawerVisualStyle = drawerVisualStyle,
            onNavigateHome = onNavigateHome,
            onNavigateSearch = onNavigateSearch,
            onNavigateHub = onNavigateHub,
            onNavigateFormats = onNavigateFormats,
            onNavigateSettings = onNavigateSettings,
            onNavigateAchievements = onNavigateAchievements,
            onNavigateProfile = onNavigateProfile,
            onNavigatePlayTime = onNavigatePlayTime,
            onNavigateDiscord = onNavigateDiscord,
            onNavigateFeedback = onNavigateFeedback,
            onNavigateProjects = onNavigateProjects,
            onNavigateGameSettingsManager = onNavigateGameSettingsManager,
            onNavigateDataTransfer = onNavigateDataTransfer,
            onResetAllSettings = onResetAllSettings,
            onNavigateSaveManager = onNavigateSaveManager,
            onNavigateMemoryCardManager = onNavigateMemoryCardManager,
            onNavigateTextureManager = onNavigateTextureManager,
            onNavigateCheatManager = onNavigateCheatManager,
            onLaunchGame = onLaunchGame,
            onLaunchBios = onLaunchBios,
            onOpenPs2Mode = onOpenPs2Mode,
            onCloseDrawer = { }
        )
    }
    val latestContent = rememberUpdatedState(content)
    val movableContent = remember {
        movableContentOf<(() -> Unit)?> { openDrawer ->
            latestContent.value(openDrawer)
        }
    }
    if (tvUiEnabled) {
        var showResetDialog by remember { mutableStateOf(false) }
        fun item(id: DrawerItemId, icon: ImageVector, label: String, onClick: (() -> Unit)?, destination: PrimaryDestination? = null, destructive: Boolean = false) =
            onClick?.takeIf { id.required || id !in hiddenDrawerItems }?.let {
                TvMenuItem(icon, label, selected = destination == selected, destructive = destructive, onClick = it)
            }
        TvShell(
            sections = listOf(
                TvMenuSection(
                    stringResource(R.string.shell_quick_actions),
                    listOfNotNull(
                        item(DrawerItemId.LIBRARY, Icons.Rounded.Home, stringResource(R.string.shell_library), onNavigateHome, PrimaryDestination.Home),
                        item(DrawerItemId.CATALOG_SEARCH, Icons.Rounded.Search, stringResource(R.string.shell_catalog_search), onNavigateSearch, PrimaryDestination.Search),
                        item(DrawerItemId.HUB, Icons.Rounded.Newspaper, stringResource(R.string.hub_title), onNavigateHub, PrimaryDestination.Hub),
                        item(DrawerItemId.ACHIEVEMENTS, Icons.Rounded.Star, stringResource(R.string.settings_achievements_tab), onNavigateAchievements, PrimaryDestination.Achievements),
                        item(DrawerItemId.PROFILE, Icons.Rounded.Person, stringResource(R.string.profile_title), onNavigateProfile, PrimaryDestination.Profile),
                        item(DrawerItemId.PLAY_TIME, Icons.Rounded.Timer, stringResource(R.string.nav_play_time), onNavigatePlayTime, PrimaryDestination.PlayTime),
                        item(DrawerItemId.DISCORD, Icons.Rounded.Forum, stringResource(R.string.discord_title), onNavigateDiscord, PrimaryDestination.Discord)
                    )
                ),
                TvMenuSection(
                    stringResource(R.string.shell_executables_section),
                    listOfNotNull(
                        item(DrawerItemId.LAUNCH_GAME, Icons.Rounded.PlayArrow, stringResource(R.string.shell_launch_game), onLaunchGame),
                        item(DrawerItemId.LAUNCH_BIOS, Icons.Rounded.DeveloperBoard, stringResource(R.string.shell_launch_bios), onLaunchBios),
                        item(DrawerItemId.PS2_MODE, Icons.Rounded.ViewCarousel, stringResource(R.string.shell_ps2_mode), onOpenPs2Mode)
                    )
                ),
                TvMenuSection(
                    stringResource(R.string.shell_tools_section),
                    listOfNotNull(
                        item(DrawerItemId.MEMORY_CARDS, Icons.Rounded.Memory, stringResource(R.string.shell_memory_cards), onNavigateMemoryCardManager),
                        item(DrawerItemId.GAME_SETTINGS, Icons.Rounded.Tune, stringResource(R.string.shell_game_settings_manager), onNavigateGameSettingsManager),
                        item(DrawerItemId.TEXTURE_MANAGER, Icons.Rounded.FolderZip, stringResource(R.string.shell_texture_manager), onNavigateTextureManager),
                        item(DrawerItemId.CHEAT_MANAGER, Icons.Rounded.Gamepad, stringResource(R.string.shell_cheat_manager), onNavigateCheatManager),
                        item(DrawerItemId.SAVE_STATES, Icons.Rounded.Save, stringResource(R.string.shell_save_states), onNavigateSaveManager),
                        rememberTvFilesMenuItem()
                    )
                ),
                TvMenuSection(
                    stringResource(R.string.shell_app_section),
                    listOfNotNull(
                        item(DrawerItemId.APP_SETTINGS, Icons.Rounded.Settings, stringResource(R.string.shell_app_settings), onNavigateSettings, PrimaryDestination.Settings),
                        item(DrawerItemId.SUPPORTED_FORMATS, Icons.Rounded.Description, stringResource(R.string.shell_supported_formats), onNavigateFormats, PrimaryDestination.Formats),
                        item(DrawerItemId.DATA_TRANSFER, Icons.Rounded.SwapVert, stringResource(R.string.shell_data_transfer), onNavigateDataTransfer),
                        onNavigateProjects?.let { TvMenuItem(Icons.Rounded.Apps, stringResource(R.string.projects_title), selected == PrimaryDestination.Projects, onClick = it) },
                        item(DrawerItemId.FEEDBACK, Icons.Rounded.RateReview, stringResource(R.string.feedback_title), onNavigateFeedback, PrimaryDestination.Feedback),
                        onResetAllSettings?.let {
                            item(DrawerItemId.RESET_SETTINGS, Icons.Rounded.Restore, stringResource(R.string.settings_reset_all_action), { showResetDialog = true }, destructive = true)
                        }
                    )
                )
            ).filter { it.items.isNotEmpty() },
            menuEnabled = drawerEnabled,
            logo = if (isProUnlocked) R.drawable.ic_drawer_app_pro else R.drawable.ic_drawer_app,
            itemShape = drawerItemShape(drawerVisualStyle),
            content = { movableContent(null) }
        )
        if (showResetDialog && onResetAllSettings != null) {
            ResetSettingsDialog(onResetAllSettings) { showResetDialog = false }
        }
        return
    }
    val configuration = LocalConfiguration.current
    val isTabletClass = configuration.smallestScreenWidthDp >= 600
    val isWide = isTabletClass && configuration.screenWidthDp >= 900
    val showPermanentRail = isWide && drawerEnabled

    if (isWide) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .background(MaterialTheme.colorScheme.background)
        ) {
            if (showPermanentRail) {
                Box(
                    modifier = Modifier
                        .fillMaxHeight()
                        .width(
                            when (drawerVisualStyle) {
                                DrawerVisualStyle.COMPACT -> 272.dp
                                DrawerVisualStyle.CONSOLE -> 348.dp
                                else -> 320.dp
                            }
                        )
                        .padding(
                            start = 12.dp,
                            top = 12.dp,
                            bottom = 12.dp
                        )
                ) {
                    navContent()
                }
            }
            Box(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
            ) {
                movableContent(null)
            }
        }
    } else {
        CompactAdaptiveShell(
            selected = selected,
            isProUnlocked = isProUnlocked,
            hiddenDrawerItems = hiddenDrawerItems,
            drawerVisualStyle = drawerVisualStyle,
            drawerEnabled = drawerEnabled,
            onNavigateHome = onNavigateHome,
            onNavigateSearch = onNavigateSearch,
            onNavigateHub = onNavigateHub,
            onNavigateFormats = onNavigateFormats,
            onNavigateSettings = onNavigateSettings,
            onNavigateAchievements = onNavigateAchievements,
            onNavigateProfile = onNavigateProfile,
            onNavigatePlayTime = onNavigatePlayTime,
            onNavigateDiscord = onNavigateDiscord,
            onNavigateFeedback = onNavigateFeedback,
            onNavigateProjects = onNavigateProjects,
            onNavigateGameSettingsManager = onNavigateGameSettingsManager,
            onNavigateDataTransfer = onNavigateDataTransfer,
            onResetAllSettings = onResetAllSettings,
            onNavigateSaveManager = onNavigateSaveManager,
            onNavigateMemoryCardManager = onNavigateMemoryCardManager,
            onNavigateTextureManager = onNavigateTextureManager,
            onNavigateCheatManager = onNavigateCheatManager,
            onBackClick = onBackClick,
            onLaunchGame = onLaunchGame,
            onLaunchBios = onLaunchBios,
            onOpenPs2Mode = onOpenPs2Mode,
            content = movableContent
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@SuppressLint("ConfigurationScreenWidthHeight")
@Composable
private fun CompactAdaptiveShell(
    selected: PrimaryDestination,
    isProUnlocked: Boolean,
    hiddenDrawerItems: Set<DrawerItemId>,
    drawerVisualStyle: DrawerVisualStyle,
    drawerEnabled: Boolean,
    onNavigateHome: () -> Unit,
    onNavigateSearch: () -> Unit,
    onNavigateHub: () -> Unit,
    onNavigateFormats: () -> Unit,
    onNavigateSettings: () -> Unit,
    onNavigateAchievements: () -> Unit,
    onNavigateProfile: (() -> Unit)?,
    onNavigatePlayTime: (() -> Unit)?,
    onNavigateDiscord: (() -> Unit)?,
    onNavigateFeedback: (() -> Unit)?,
    onNavigateProjects: (() -> Unit)?,
    onNavigateGameSettingsManager: (() -> Unit)?,
    onNavigateDataTransfer: (() -> Unit)?,
    onResetAllSettings: (() -> Unit)?,
    onNavigateSaveManager: (() -> Unit)?,
    onNavigateMemoryCardManager: (() -> Unit)?,
    onNavigateTextureManager: (() -> Unit)?,
    onNavigateCheatManager: (() -> Unit)?,
    onBackClick: (() -> Unit)?,
    onLaunchGame: (() -> Unit)?,
    onLaunchBios: (() -> Unit)?,
    onOpenPs2Mode: (() -> Unit)?,
    content: @Composable ((() -> Unit)?) -> Unit
) {
    val configuration = LocalConfiguration.current
    val statusPadding = appStatusBarTopPadding()
    val isTabletClass = configuration.smallestScreenWidthDp >= 600
    val isLandscapeCompact = configuration.screenWidthDp > configuration.screenHeightDp
    val drawerWidthFraction = when {
        drawerVisualStyle == DrawerVisualStyle.COMPACT && isLandscapeCompact -> 0.40f
        drawerVisualStyle == DrawerVisualStyle.COMPACT -> 0.66f
        drawerVisualStyle == DrawerVisualStyle.CONSOLE && isLandscapeCompact -> 0.58f
        drawerVisualStyle == DrawerVisualStyle.CONSOLE -> 0.82f
        isLandscapeCompact && isTabletClass -> 0.54f
        isLandscapeCompact -> 0.46f
        else -> 0.74f
    }
    // Explicit, clamped sheet width. `fillMaxWidth(f).widthIn(..)` never clamped (fillMaxWidth
    // fixes the constraints first), so the sheet was ~313dp in portrait but ~680dp in landscape.
    // On rotation Material3 re-anchors the drawer to the anchor nearest its old offset, and once
    // the new width exceeded twice the old one the old closed offset was nearer to "open": the
    // drawer opened by itself. Keeping width within [292, 360]dp keeps the ratio well below 2.
    val drawerSheetWidth = (configuration.screenWidthDp.dp * drawerWidthFraction)
        .coerceIn(292.dp, if (isTabletClass) 360.dp else 320.dp)
    val selectedDrawerItemFocusRequester = remember { FocusRequester() }
    // Keep ONE DrawerState for the lifetime of the shell. Re-creating it on rotation (or when the
    // PS2 shell rotates the screen back on exit) handed ModalNavigationDrawer a state with no
    // anchors yet, so the sheet rendered open for a frame before the snapTo(Closed) below ran.
    // Configuration/destination changes still close it via the LaunchedEffect further down.
    val drawerState = remember { DrawerState(initialValue = DrawerValue.Closed) }

    var destinationSettled by remember(
        selected,
        configuration.screenWidthDp,
        configuration.screenHeightDp
    ) {
        mutableStateOf(false)
    }
    val scope = rememberCoroutineScope()
    val inputModeManager = LocalInputModeManager.current
    val drawerScrollState = rememberScrollState()

    val useModalDrawer = shouldUseCompactModalDrawer(
        drawerEnabled = drawerEnabled,
        selected = selected,
        hasBackClick = onBackClick != null
    )
    val mobileLeadingAction = if (useModalDrawer) {
        MobileLeadingAction.Drawer
    } else {
        MobileLeadingAction.Back
    }
    val drawerInteractionEnabled = shouldEnableDrawerInteraction(
        useModalDrawer = useModalDrawer,
        destinationSettled = destinationSettled
    )
    val leadingActionClick = when (mobileLeadingAction) {
        MobileLeadingAction.Drawer -> rememberDebouncedClick {
            if (!drawerInteractionEnabled) return@rememberDebouncedClick
            scope.launch {
                if (drawerState.isClosed) drawerState.open() else drawerState.close()
            }
        }
        MobileLeadingAction.Back -> {
            { onBackClick?.invoke(); Unit }
        }
    }

    LaunchedEffect(
        selected,
        mobileLeadingAction,
        configuration.screenWidthDp,
        configuration.screenHeightDp
    ) {
        destinationSettled = false
        drawerState.snapTo(DrawerValue.Closed)
        // Consume pointer/controller events that belonged to the disappearing game surface.
        withFrameNanos { }
        withFrameNanos { }
        delay(DRAWER_DESTINATION_SETTLE_MS.milliseconds)
        if (drawerState.currentValue != DrawerValue.Closed || drawerState.targetValue != DrawerValue.Closed) {
            drawerState.snapTo(DrawerValue.Closed)
        }
        destinationSettled = true
    }
    LaunchedEffect(drawerEnabled) {
        if (!drawerEnabled) {
            drawerState.snapTo(DrawerValue.Closed)
        }
    }
    LaunchedEffect(drawerState.isOpen, mobileLeadingAction, selected) {
        if (drawerState.isOpen && mobileLeadingAction == MobileLeadingAction.Drawer) {
            if (GamepadManager.isGamepadConnected() || inputModeManager.inputMode == InputMode.Keyboard) {
                delay(40.milliseconds)
                selectedDrawerItemFocusRequester.requestFocus()
            }
        }
    }
    ProvideGamepadFirstFocus(
        requester = selectedDrawerItemFocusRequester,
        enabled = drawerState.isOpen && mobileLeadingAction == MobileLeadingAction.Drawer
    )
    ProvideGamepadMenuAction(
        enabled = mobileLeadingAction == MobileLeadingAction.Drawer && drawerInteractionEnabled,
        onMenu = {
            scope.launch {
                if (drawerState.isClosed) drawerState.open() else drawerState.close()
            }
        }
    )
    BackHandler(enabled = drawerState.isOpen) {
        scope.launch { drawerState.close() }
    }

    val screenContent: @Composable () -> Unit = {
        Box(modifier = Modifier.fillMaxSize()) {
            content(if (useModalDrawer) leadingActionClick else null)
            if (useModalDrawer && selected != PrimaryDestination.Home) {
                Surface(
                    modifier = Modifier
                        .padding(top = statusPadding + 12.dp, start = 12.dp),
                    shape = neonShape(14.dp),
                    color = MaterialTheme.colorScheme.surface.copy(alpha = 0.85f),
                    tonalElevation = 4.dp,
                    shadowElevation = 6.dp,
                    onClick = leadingActionClick
                ) {
                    Box(
                        modifier = Modifier.padding(horizontal = 11.dp, vertical = 10.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Menu,
                            contentDescription = null,
                            tint = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.size(18.dp)
                        )
                    }
                }
            }
        }
    }

    if (!useModalDrawer) {
        screenContent()
        return
    }

    // Material3 draws the first frame of a freshly created drawer before it has measured the
    // sheet, which shows it open for a frame (seen when leaving the PS2 shell, which also
    // rotates the screen). Keep the sheet and scrim invisible for the first two frames.
    var drawerReady by remember(useModalDrawer, configuration.screenWidthDp, configuration.screenHeightDp) {
        mutableStateOf(false)
    }
    LaunchedEffect(drawerReady) {
        if (!drawerReady) {
            withFrameNanos { }
            withFrameNanos { }
            drawerReady = true
        }
    }

    ModalNavigationDrawer(
        modifier = Modifier.testTag("adaptive_shell_modal_drawer"),
        drawerState = drawerState,
        gesturesEnabled = drawerInteractionEnabled,
        scrimColor = if (drawerReady) MaterialTheme.colorScheme.scrim.copy(alpha = 0.42f) else Color.Transparent,
        drawerContent = {
            ModalDrawerSheet(
                modifier = Modifier
                    .testTag("adaptive_shell_drawer_sheet")
                    .alpha(if (drawerReady) 1f else 0f)
                    .fillMaxHeight()
                    .width(drawerSheetWidth),
                drawerShape = when (drawerVisualStyle) {
                    DrawerVisualStyle.COMPACT -> neonShapeCorners(topEnd = 12.dp, bottomEnd = 12.dp)
                    DrawerVisualStyle.GLASS -> neonShapeCorners(topEnd = 38.dp, bottomEnd = 38.dp)
                    DrawerVisualStyle.CONSOLE -> neonShape(0.dp)
                    DrawerVisualStyle.CLASSIC -> neonShapeCorners(topEnd = 30.dp, bottomEnd = 30.dp)
                },
                drawerContainerColor = when (drawerVisualStyle) {
                    DrawerVisualStyle.GLASS -> MaterialTheme.colorScheme.surface.copy(alpha = 0.88f)
                    DrawerVisualStyle.CONSOLE -> MaterialTheme.colorScheme.surfaceContainerLowest
                    else -> MaterialTheme.colorScheme.surface
                },
                drawerContentColor = MaterialTheme.colorScheme.onSurface,
                drawerTonalElevation = 6.dp,
                windowInsets = WindowInsets(0, 0, 0, 0)
            ) {
                SideNavigation(
                    selected = selected,
                    isProUnlocked = isProUnlocked,
                    hiddenDrawerItems = hiddenDrawerItems,
                    drawerVisualStyle = drawerVisualStyle,
                    onNavigateHome = onNavigateHome,
                    onNavigateSearch = onNavigateSearch,
                    onNavigateHub = onNavigateHub,
                    onNavigateFormats = onNavigateFormats,
                    onNavigateSettings = onNavigateSettings,
                    onNavigateAchievements = onNavigateAchievements,
                    onNavigateProfile = onNavigateProfile,
                    onNavigatePlayTime = onNavigatePlayTime,
                    onNavigateDiscord = onNavigateDiscord,
                    onNavigateFeedback = onNavigateFeedback,
                    onNavigateProjects = onNavigateProjects,
                    onNavigateGameSettingsManager = onNavigateGameSettingsManager,
                    onNavigateDataTransfer = onNavigateDataTransfer,
                    onResetAllSettings = onResetAllSettings,
                    onNavigateSaveManager = onNavigateSaveManager,
                    onNavigateMemoryCardManager = onNavigateMemoryCardManager,
                    onNavigateTextureManager = onNavigateTextureManager,
                    onNavigateCheatManager = onNavigateCheatManager,
                    onLaunchGame = onLaunchGame,
                    onLaunchBios = onLaunchBios,
                    onOpenPs2Mode = onOpenPs2Mode,
                    selectedItemFocusRequester = selectedDrawerItemFocusRequester,
                    wrapInSurface = false,
                    topInset = statusPadding,
                    scrollState = drawerScrollState,
                    onCloseDrawer = { drawerState.close() }
                )
            }
        }
    ) { screenContent() }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun SideNavigation(
    selected: PrimaryDestination,
    isProUnlocked: Boolean,
    hiddenDrawerItems: Set<DrawerItemId>,
    drawerVisualStyle: DrawerVisualStyle,
    onNavigateHome: () -> Unit,
    onNavigateSearch: () -> Unit,
    onNavigateHub: () -> Unit,
    onNavigateFormats: () -> Unit,
    onNavigateSettings: () -> Unit,
    onNavigateAchievements: () -> Unit,
    onNavigateProfile: (() -> Unit)?,
    onNavigatePlayTime: (() -> Unit)?,
    onNavigateDiscord: (() -> Unit)?,
    onNavigateFeedback: (() -> Unit)?,
    onNavigateProjects: (() -> Unit)?,
    onNavigateGameSettingsManager: (() -> Unit)?,
    onNavigateDataTransfer: (() -> Unit)?,
    onResetAllSettings: (() -> Unit)?,
    onNavigateSaveManager: (() -> Unit)?,
    onNavigateMemoryCardManager: (() -> Unit)?,
    onNavigateTextureManager: (() -> Unit)?,
    onNavigateCheatManager: (() -> Unit)?,
    onLaunchGame: (() -> Unit)?,
    onLaunchBios: (() -> Unit)?,
    onOpenPs2Mode: (() -> Unit)?,
    selectedItemFocusRequester: FocusRequester? = null,
    wrapInSurface: Boolean = true,
    topInset: androidx.compose.ui.unit.Dp = appStatusBarTopPadding(),
    scrollState: ScrollState = rememberScrollState(),
    onCloseDrawer: suspend () -> Unit
) {
    val drawerInset = when (drawerVisualStyle) {
        DrawerVisualStyle.COMPACT -> 12.dp
        DrawerVisualStyle.CONSOLE -> 22.dp
        else -> 18.dp
    }
    val drawerSectionSpacing = when (drawerVisualStyle) {
        DrawerVisualStyle.COMPACT -> 8.dp
        DrawerVisualStyle.CONSOLE -> 18.dp
        else -> 14.dp
    }
    val drawerBottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val scope = rememberCoroutineScope()
    var showResetDialog by remember { mutableStateOf(false) }
    val closeDrawerThen: (() -> Unit) -> Unit = { action ->
        scope.launch {
            onCloseDrawer()
            action()
        }
    }

    val navigateHome = rememberDebouncedClick {
        closeDrawerThen(onNavigateHome)
    }
    val navigateSettings = rememberDebouncedClick {
        closeDrawerThen(onNavigateSettings)
    }
    val navigateAchievements = rememberDebouncedClick {
        closeDrawerThen(onNavigateAchievements)
    }
    val navigateProfile = onNavigateProfile?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigatePlayTime = onNavigatePlayTime?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateFeedback = onNavigateFeedback?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateProjects = onNavigateProjects?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateGameSettingsManager = onNavigateGameSettingsManager?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateDataTransfer = onNavigateDataTransfer?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val resetAllSettings = onResetAllSettings?.let {
        rememberDebouncedClick {
            closeDrawerThen { showResetDialog = true }
        }
    }
    val navigateSaveManager = onNavigateSaveManager?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateMemoryCardManager = onNavigateMemoryCardManager?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateTextureManager = onNavigateTextureManager?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateCheatManager = onNavigateCheatManager?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateFormats = rememberDebouncedClick {
        closeDrawerThen(onNavigateFormats)
    }
    val navigateSearch = rememberDebouncedClick {
        closeDrawerThen(onNavigateSearch)
    }
    val navigateHub = rememberDebouncedClick {
        closeDrawerThen(onNavigateHub)
    }
    val launchGame = onLaunchGame?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val launchBios = onLaunchBios?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val openPs2Mode = onOpenPs2Mode?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val navigateDiscord = onNavigateDiscord?.let {
        rememberDebouncedClick {
            closeDrawerThen(it)
        }
    }
    val showExecutables =
        (launchGame != null && DrawerItemId.LAUNCH_GAME !in hiddenDrawerItems) ||
            (launchBios != null && DrawerItemId.LAUNCH_BIOS !in hiddenDrawerItems) ||
            (openPs2Mode != null && DrawerItemId.PS2_MODE !in hiddenDrawerItems)
    val showTools =
        (navigateMemoryCardManager != null && DrawerItemId.MEMORY_CARDS !in hiddenDrawerItems) ||
            (navigateGameSettingsManager != null && DrawerItemId.GAME_SETTINGS !in hiddenDrawerItems) ||
            (navigateTextureManager != null && DrawerItemId.TEXTURE_MANAGER !in hiddenDrawerItems) ||
            (navigateCheatManager != null && DrawerItemId.CHEAT_MANAGER !in hiddenDrawerItems) ||
            (navigateSaveManager != null && DrawerItemId.SAVE_STATES !in hiddenDrawerItems)

    // With a remote or a gamepad, focus scrolls the drawer only until the focused row touches the edge, so the
    // last row sat flush against the bottom with its padding out of view. Rows come into view with a margin
    // instead, which also reveals the padding at either end.
    val focusMargin = with(LocalDensity.current) { (drawerInset + drawerBottomInset + 16.dp).toPx() }
    val drawerBringIntoView = remember(focusMargin) { MarginBringIntoViewSpec(focusMargin) }
    val content: @Composable () -> Unit = {
        CompositionLocalProvider(LocalBringIntoViewSpec provides drawerBringIntoView) {
        Column(
            modifier = Modifier
                .fillMaxHeight()
                .fadingVerticalScroll(scrollState)
                .padding(
                    start = drawerInset,
                    end = drawerInset,
                    top = drawerInset,
                    bottom = drawerInset + drawerBottomInset
                ),
            verticalArrangement = Arrangement.spacedBy(drawerSectionSpacing)
        ) {
            Row(
                modifier = Modifier.padding(top = topInset + 4.dp, start = 6.dp, end = 6.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Image(
                    painter = painterResource(
                        if (isProUnlocked) R.drawable.ic_drawer_app_pro else R.drawable.ic_drawer_app
                    ),
                    contentDescription = null,
                    modifier = Modifier
                        .size(52.dp)
                        .clip(CircleShape)
                )
                Text(
                    text = stringResource(R.string.app_name),
                    style = MaterialTheme.typography.headlineSmall,
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier
                        .weight(1f)
                        .padding(start = 14.dp)
                )
            }
            DrawerSectionTitle(stringResource(R.string.shell_quick_actions))
            ShellItem(
                icon = Icons.Rounded.Home,
                label = stringResource(R.string.shell_library),
                selected = selected == PrimaryDestination.Home,
                modifier = if (selected == PrimaryDestination.Home && selectedItemFocusRequester != null) {
                    Modifier.focusRequester(selectedItemFocusRequester)
                } else Modifier,
                onClick = navigateHome
            )
            if (DrawerItemId.CATALOG_SEARCH !in hiddenDrawerItems) {
                ShellItem(
                    icon = Icons.Rounded.Search,
                    label = stringResource(R.string.shell_catalog_search),
                    selected = selected == PrimaryDestination.Search,
                    modifier = if (selected == PrimaryDestination.Search && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigateSearch
                )
            }
            if (DrawerItemId.HUB !in hiddenDrawerItems) {
                ShellItem(
                    icon = Icons.Rounded.Newspaper,
                    label = stringResource(R.string.hub_title),
                    selected = selected == PrimaryDestination.Hub,
                    modifier = if (selected == PrimaryDestination.Hub && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigateHub
                )
            }
            if (DrawerItemId.ACHIEVEMENTS !in hiddenDrawerItems) {
                ShellItem(
                    icon = Icons.Rounded.Star,
                    label = stringResource(R.string.settings_achievements_tab),
                    selected = selected == PrimaryDestination.Achievements,
                    modifier = if (selected == PrimaryDestination.Achievements && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigateAchievements
                )
            }
            if (navigateProfile != null && DrawerItemId.PROFILE !in hiddenDrawerItems) {
                ShellItem(
                    icon = Icons.Rounded.Person,
                    label = stringResource(R.string.profile_title),
                    selected = selected == PrimaryDestination.Profile,
                    modifier = if (selected == PrimaryDestination.Profile && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigateProfile
                )
            }
            if (navigatePlayTime != null && DrawerItemId.PLAY_TIME !in hiddenDrawerItems) {
                ShellItem(
                    icon = Icons.Rounded.Timer,
                    label = stringResource(R.string.nav_play_time),
                    selected = selected == PrimaryDestination.PlayTime,
                    modifier = if (selected == PrimaryDestination.PlayTime && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigatePlayTime
                )
            }
            if (navigateDiscord != null && DrawerItemId.DISCORD !in hiddenDrawerItems) {
                ShellItem(
                    icon = Icons.Rounded.Forum,
                    label = stringResource(R.string.discord_title),
                    selected = selected == PrimaryDestination.Discord,
                    modifier = if (selected == PrimaryDestination.Discord && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigateDiscord
                )
            }

            if (showExecutables) {
            HorizontalDivider(
                thickness = 1.dp,
                color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f)
            )
            Column(
                verticalArrangement = Arrangement.spacedBy(drawerSectionSpacing)
            ) {
                DrawerSectionTitle(stringResource(R.string.shell_executables_section))
                if (launchGame != null && DrawerItemId.LAUNCH_GAME !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.PlayArrow,
                        label = stringResource(R.string.shell_launch_game),
                        onClick = launchGame
                    )
                }
                if (launchBios != null && DrawerItemId.LAUNCH_BIOS !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.DeveloperBoard,
                        label = stringResource(R.string.shell_launch_bios),
                        onClick = launchBios
                    )
                }
                if (openPs2Mode != null && DrawerItemId.PS2_MODE !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.ViewCarousel,
                        label = stringResource(R.string.shell_ps2_mode),
                        onClick = openPs2Mode
                    )
                }
            }
            }
            if (showTools) {
            HorizontalDivider(
                thickness = 1.dp,
                color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f)
            )
            Column(
                verticalArrangement = Arrangement.spacedBy(drawerSectionSpacing)
            ) {
                DrawerSectionTitle(stringResource(R.string.shell_tools_section))
                if (navigateMemoryCardManager != null && DrawerItemId.MEMORY_CARDS !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.Memory,
                        label = stringResource(R.string.shell_memory_cards),
                        onClick = navigateMemoryCardManager
                    )
                }
                // Per-game settings sit with the other library tools, right under the memory cards.
                if (navigateGameSettingsManager != null && DrawerItemId.GAME_SETTINGS !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.Tune,
                        label = stringResource(R.string.shell_game_settings_manager),
                        onClick = navigateGameSettingsManager
                    )
                }
                if (navigateTextureManager != null && DrawerItemId.TEXTURE_MANAGER !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.FolderZip,
                        label = stringResource(R.string.shell_texture_manager),
                        onClick = navigateTextureManager
                    )
                }
                if (navigateCheatManager != null && DrawerItemId.CHEAT_MANAGER !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.Gamepad,
                        label = stringResource(R.string.shell_cheat_manager),
                        onClick = navigateCheatManager
                    )
                }
                if (navigateSaveManager != null && DrawerItemId.SAVE_STATES !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.Save,
                        label = stringResource(R.string.shell_save_states),
                        onClick = navigateSaveManager
                    )
                }
            }
            }
            HorizontalDivider(
                thickness = 1.dp,
                color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.45f)
            )
            Column(
                verticalArrangement = Arrangement.spacedBy(drawerSectionSpacing)
            ) {
                DrawerSectionTitle(stringResource(R.string.shell_app_section))
                ShellItem(
                    icon = Icons.Rounded.Settings,
                    label = stringResource(R.string.shell_app_settings),
                    selected = selected == PrimaryDestination.Settings,
                    modifier = if (selected == PrimaryDestination.Settings && selectedItemFocusRequester != null) {
                        Modifier.focusRequester(selectedItemFocusRequester)
                    } else Modifier,
                    onClick = navigateSettings
                )
                if (DrawerItemId.SUPPORTED_FORMATS !in hiddenDrawerItems) {
                    ShellItem(
                        icon = Icons.Rounded.Description,
                        label = stringResource(R.string.shell_supported_formats),
                        selected = selected == PrimaryDestination.Formats,
                        modifier = if (selected == PrimaryDestination.Formats && selectedItemFocusRequester != null) {
                            Modifier.focusRequester(selectedItemFocusRequester)
                        } else Modifier,
                        onClick = navigateFormats
                    )
                }
                if (navigateDataTransfer != null && DrawerItemId.DATA_TRANSFER !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.SwapVert,
                        label = stringResource(R.string.shell_data_transfer),
                        onClick = navigateDataTransfer
                    )
                }
                if (navigateProjects != null) {
                    ShellItem(
                        icon = Icons.Rounded.Apps,
                        label = stringResource(R.string.projects_title),
                        selected = selected == PrimaryDestination.Projects,
                        modifier = if (selected == PrimaryDestination.Projects && selectedItemFocusRequester != null) {
                            Modifier.focusRequester(selectedItemFocusRequester)
                        } else Modifier,
                        onClick = navigateProjects
                    )
                }
                if (navigateFeedback != null && DrawerItemId.FEEDBACK !in hiddenDrawerItems) {
                    ShellItem(
                        icon = Icons.Rounded.RateReview,
                        label = stringResource(R.string.feedback_title),
                        selected = selected == PrimaryDestination.Feedback,
                        modifier = if (selected == PrimaryDestination.Feedback && selectedItemFocusRequester != null) {
                            Modifier.focusRequester(selectedItemFocusRequester)
                        } else Modifier,
                        onClick = navigateFeedback
                    )
                }
                if (resetAllSettings != null && DrawerItemId.RESET_SETTINGS !in hiddenDrawerItems) {
                    ShellAction(
                        icon = Icons.Rounded.Restore,
                        label = stringResource(R.string.settings_reset_all_action),
                        destructive = true,
                        onClick = resetAllSettings
                    )
                }
            }
        }
        }

        if (showResetDialog && onResetAllSettings != null) {
            ResetSettingsDialog(onResetAllSettings) { showResetDialog = false }
        }
    }

    CompositionLocalProvider(LocalDrawerVisualStyle provides drawerVisualStyle) {
        if (wrapInSurface) {
            Surface(
                // Beside the page, so only sideways: up and down from the page must not end up here.
                modifier = Modifier
                    .fillMaxHeight()
                    .focusProperties {
                        onEnter = {
                            if (requestedFocusDirection == FocusDirection.Up || requestedFocusDirection == FocusDirection.Down) {
                                cancelFocusChange()
                            }
                        }
                    }
                    .focusGroup(),
                shape = when (drawerVisualStyle) {
                    DrawerVisualStyle.COMPACT -> neonShape(14.dp)
                    DrawerVisualStyle.GLASS -> neonShape(36.dp)
                    DrawerVisualStyle.CONSOLE -> neonShape(8.dp)
                    DrawerVisualStyle.CLASSIC -> neonShape(30.dp)
                },
                color = when (drawerVisualStyle) {
                    DrawerVisualStyle.GLASS -> MaterialTheme.colorScheme.surface.copy(alpha = 0.86f)
                    DrawerVisualStyle.CONSOLE -> MaterialTheme.colorScheme.surfaceContainerLowest
                    else -> MaterialTheme.colorScheme.surface
                },
                tonalElevation = if (drawerVisualStyle == DrawerVisualStyle.COMPACT) 0.dp else 2.dp
            ) {
                content()
            }
        } else {
            content()
        }
    }
}

@Composable
private fun ResetSettingsDialog(onReset: () -> Unit, onClose: () -> Unit) {
    com.sbro.emucorex.ui.common.DestructiveConfirmDialog(
        title = stringResource(R.string.settings_reset_all_title),
        message = stringResource(R.string.settings_reset_all_confirm),
        confirmLabel = stringResource(R.string.settings_reset_all_confirm_button),
        onConfirm = {
            onClose()
            onReset()
        },
        onDismissRequest = onClose
    )
}

/** An action row in the drawer: the same row as a destination, so every entry has one look. */
@Composable
private fun ShellAction(
    modifier: Modifier = Modifier,
    icon: ImageVector,
    label: String,
    destructive: Boolean = false,
    onClick: () -> Unit
) {
    ShellItem(modifier = modifier, icon = icon, label = label, selected = false, destructive = destructive, onClick = onClick)
}

/** A section heading in the drawer; one style for every section. */
@Composable
private fun DrawerSectionTitle(text: String) {
    Text(
        text = text,
        style = MaterialTheme.typography.labelLarge,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = Modifier.padding(horizontal = 4.dp)
    )
}

@Composable
private fun drawerItemShape(style: DrawerVisualStyle): Shape = when (style) {
    DrawerVisualStyle.COMPACT -> neonShape(9.dp)
    DrawerVisualStyle.GLASS -> neonShape(22.dp)
    DrawerVisualStyle.CONSOLE -> neonShape(6.dp)
    DrawerVisualStyle.CLASSIC -> neonShape(18.dp)
}

@Composable
private fun ShellItem(
    modifier: Modifier = Modifier,
    icon: ImageVector,
    label: String,
    selected: Boolean,
    destructive: Boolean = false,
    onClick: () -> Unit
) {
    val style = LocalDrawerVisualStyle.current
    val shape = drawerItemShape(style)
    val interactionSource = remember { MutableInteractionSource() }
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .activateDrawerItemOnGamepad(onClick)
            .focusFrame(shape)
            .clickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = onClick
            ),
        shape = shape,
        color = when {
            selected && style == DrawerVisualStyle.CONSOLE -> MaterialTheme.colorScheme.primaryContainer
            selected -> MaterialTheme.colorScheme.primary.copy(alpha = if (style == DrawerVisualStyle.GLASS) 0.22f else 0.16f)
            style == DrawerVisualStyle.COMPACT -> MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.06f)
            style == DrawerVisualStyle.GLASS -> MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.26f)
            style == DrawerVisualStyle.CONSOLE -> MaterialTheme.colorScheme.surfaceContainerHigh
            else -> MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.18f)
        },
        border = cardOutline()
    ) {
        Row(
            modifier = Modifier
                .clip(shape)
                .padding(
                    horizontal = if (style == DrawerVisualStyle.COMPACT) 12.dp else 16.dp,
                    vertical = when (style) {
                        DrawerVisualStyle.COMPACT -> 10.dp
                        DrawerVisualStyle.CONSOLE -> 16.dp
                        else -> 12.dp
                    }
                ),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = when {
                    destructive -> MaterialTheme.colorScheme.error
                    selected -> MaterialTheme.colorScheme.primary
                    else -> MaterialTheme.colorScheme.onSurfaceVariant
                },
                modifier = Modifier.size(if (style == DrawerVisualStyle.CONSOLE) 22.dp else 20.dp)
            )
            Text(
                text = label,
                style = when (style) {
                    DrawerVisualStyle.COMPACT -> MaterialTheme.typography.labelLarge
                    DrawerVisualStyle.CONSOLE -> MaterialTheme.typography.titleMedium
                    else -> MaterialTheme.typography.titleSmall
                },
                color = when {
                    destructive -> MaterialTheme.colorScheme.error
                    selected -> MaterialTheme.colorScheme.primary
                    else -> MaterialTheme.colorScheme.onSurface
                },
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier
                    .weight(1f)
                    .padding(start = 12.dp)
            )
        }
    }
}

private fun Modifier.activateDrawerItemOnGamepad(onClick: () -> Unit): Modifier {
    return onPreviewKeyEvent { keyEvent ->
        val nativeEvent = keyEvent.nativeKeyEvent
        if (nativeEvent.action != AndroidKeyEvent.ACTION_DOWN || nativeEvent.repeatCount != 0) {
            return@onPreviewKeyEvent false
        }
        when (nativeEvent.keyCode) {
            AndroidKeyEvent.KEYCODE_BUTTON_A,
            AndroidKeyEvent.KEYCODE_BUTTON_1,
            AndroidKeyEvent.KEYCODE_DPAD_CENTER,
            AndroidKeyEvent.KEYCODE_ENTER,
            AndroidKeyEvent.KEYCODE_NUMPAD_ENTER -> {
                onClick()
                true
            }
            else -> false
        }
    }
}

/** Brings a focused row into view [margin] px clear of the edge, instead of flush against it. */
@OptIn(ExperimentalFoundationApi::class)
private class MarginBringIntoViewSpec(private val margin: Float) : BringIntoViewSpec {
    override fun calculateScrollDistance(offset: Float, size: Float, containerSize: Float): Float {
        val start = offset - margin
        val end = offset + size + margin
        return when {
            start >= 0f && end <= containerSize -> 0f
            // Taller than the window with its margins: line up its top.
            end - start > containerSize -> start
            start < 0f -> start
            else -> end - containerSize
        }
    }
}
