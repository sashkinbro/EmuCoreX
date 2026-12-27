// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.core.staysWhenScaled
import com.sbro.emucorex.tv.TvPageStart
import com.sbro.emucorex.ui.common.tvChosen
import com.sbro.emucorex.ui.common.sliderHelp
import com.sbro.emucorex.ui.common.SliderFocus
import com.sbro.emucorex.ui.common.tvReadable
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.semantics.Role
import androidx.compose.foundation.selection.toggleable
import com.sbro.emucorex.ui.common.tvDialogContent
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.common.cardOutline
import com.sbro.emucorex.ui.common.dialogCutoutPadding
import com.sbro.emucorex.ui.common.focusFrame
import com.sbro.emucorex.ui.common.focusText
import com.sbro.emucorex.ui.common.NameAndChoices
import com.sbro.emucorex.ui.common.nameFocus
import com.sbro.emucorex.ui.common.sliderCardFocus
import com.sbro.emucorex.ui.emulation.rememberSecondaryDisplay
import androidx.compose.material.icons.rounded.OndemandVideo
import com.sbro.emucorex.ui.theme.style.DropdownMenuItem
import com.sbro.emucorex.ui.theme.style.HeaderSurface
import androidx.compose.ui.platform.LocalConfiguration
import com.sbro.emucorex.data.theme.InstalledThemePackage
import com.sbro.emucorex.ui.theme.LocalThemeExtras
import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.Intent
import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.StringRes
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.focusable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.EmojiEvents
import androidx.compose.material.icons.rounded.AutoFixHigh

import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.FormatSize
import androidx.compose.material.icons.rounded.ZoomOutMap
import androidx.compose.material.icons.rounded.Forum
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Gradient
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.FolderZip
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.DeveloperBoard
import androidx.compose.material.icons.rounded.ViewCarousel
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowUp
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Newspaper
import androidx.compose.material.icons.rounded.Palette
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.Timer
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.RateReview
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.SaveAs
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.SettingsSuggest
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material.icons.rounded.SystemUpdateAlt
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.Wallpaper
import androidx.compose.material.icons.rounded.WarningAmber
import androidx.compose.material3.Checkbox
import com.sbro.emucorex.ui.store.StoreEntryButton
import com.sbro.emucorex.ui.theme.style.Button
import androidx.compose.material3.CircularProgressIndicator
import com.sbro.emucorex.ui.theme.style.DropdownMenu
import androidx.compose.material3.ExperimentalMaterial3Api
import com.sbro.emucorex.ui.theme.style.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import com.sbro.emucorex.ui.common.SyncedSlider
import androidx.compose.material3.SliderDefaults
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.Switch
import androidx.compose.material3.Text
import com.sbro.emucorex.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.produceState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.ui.common.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.core.net.toUri
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.core.AudioDefaults
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.core.UiSoundManager
import com.sbro.emucorex.core.EmulatorStorage
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.core.ProPurchaseTier
import com.sbro.emucorex.core.availableProSupportOffers
import com.sbro.emucorex.data.AppFontChoice
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.UiSoundKind
import com.sbro.emucorex.data.UiSoundPresets
import com.sbro.emucorex.data.UiSoundSettings
import com.sbro.emucorex.data.CheatRepository
import com.sbro.emucorex.data.CoverArtRepository
import com.sbro.emucorex.data.CustomThemeConfig
import com.sbro.emucorex.data.CustomThemeLibrary
import com.sbro.emucorex.data.CustomTouchControlLibrary
import com.sbro.emucorex.data.DrawerItemId
import com.sbro.emucorex.data.DrawerVisualStyle
import com.sbro.emucorex.data.EmulationSideArtwork
import com.sbro.emucorex.data.EmulationSideArtworkRepository
import com.sbro.emucorex.data.GameMenuLayoutStyle
import com.sbro.emucorex.data.GameMenuSectionId
import com.sbro.emucorex.data.GameMenuTabId
import com.sbro.emucorex.data.HomeBackgroundPreset
import com.sbro.emucorex.data.HomeBackgroundRepository
import com.sbro.emucorex.data.HomeBackgroundType
import com.sbro.emucorex.data.PerGameSettingsRepository
import com.sbro.emucorex.data.PerformanceOverlayMetrics
import com.sbro.emucorex.data.RetroArchShaderPreset
import com.sbro.emucorex.data.SettingsBackupRepository
import com.sbro.emucorex.ui.profile.CloudProfilesDialog
import com.sbro.emucorex.data.ShaderPackInstallProgress
import com.sbro.emucorex.data.ShaderPackInstallStage
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.TouchControlVisualStyle
import com.sbro.emucorex.data.formatDownloadBytes
import com.sbro.emucorex.ui.common.EmulationSideArtworkOverlay
import com.sbro.emucorex.ui.common.EmulationSideArtworkThumbnail
import com.sbro.emucorex.ui.common.EmulatorDataLocationDialog
import com.sbro.emucorex.ui.common.NavigationBackButton
import com.sbro.emucorex.ui.common.NamcoArcadeGuideContent
import com.sbro.emucorex.ui.common.ProSupportOptionsDialog
import com.sbro.emucorex.ui.common.ProvideGamepadShoulderActions
import com.sbro.emucorex.ui.common.RequestFocusOnResume
import com.sbro.emucorex.ui.common.ScreenTopBar
import com.sbro.emucorex.ui.common.ScrollableFilterTabRow
import com.sbro.emucorex.ui.common.TitleWithHelp
import com.sbro.emucorex.ui.common.StickyTabHeader
import com.sbro.emucorex.ui.common.rememberStickyTabHeaderPinned
import com.sbro.emucorex.ui.common.stickyTabTopInset
import com.sbro.emucorex.ui.common.SettingsStyledDialog
import com.sbro.emucorex.ui.common.TvStoragePickerHost
import com.sbro.emucorex.ui.common.TvStorageRequest
import com.sbro.emucorex.ui.common.VectorAnalogStick
import com.sbro.emucorex.ui.common.VectorOverlayButton
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.common.calculateSideArtworkPreviewLayout
import com.sbro.emucorex.ui.common.gamepadActionLabel
import com.sbro.emucorex.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucorex.ui.common.premiumFilterChipColors
import com.sbro.emucorex.ui.common.rememberDebouncedClick
import com.sbro.emucorex.ui.common.safeLaunch
import com.sbro.emucorex.ui.common.showNoDocumentPickerMessage
import com.sbro.emucorex.ui.common.skipGamepadTextFieldFocus
import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.customization.HomeBackgroundMedia
import com.sbro.emucorex.ui.home.calculateHomeGridColumnCount
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.ThemeMode
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlin.math.roundToInt
import com.sbro.emucorex.ui.common.AppAlertDialog as AlertDialog
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonShapeCorners
import com.sbro.emucorex.ui.theme.neon.LocalNeonTheme
import com.sbro.emucorex.ui.theme.neon.neonAccentColor
import com.sbro.emucorex.ui.theme.neon.neonChipShape
import com.sbro.emucorex.ui.theme.neon.neonCornerAccent
import androidx.compose.foundation.border
import androidx.compose.ui.unit.sp
import com.sbro.emucorex.ui.common.FadingLazyColumn
import com.sbro.emucorex.ui.common.fadingVerticalScroll
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import coil3.compose.AsyncImage
import com.sbro.emucorex.data.store.StoreKind
import com.sbro.emucorex.data.store.StoreSoundPacks
import com.sbro.emucorex.data.store.StoreWallpapers
import com.sbro.emucorex.ui.common.LocalControlSkin
import com.sbro.emucorex.ui.common.rememberAppliedControlSkin
import androidx.compose.ui.layout.ContentScale

internal enum class SettingsTab {
    General, Graphics, DualScreen, Controls, Emulation, Audio, Fixes, Library, Network, Customization, GameMenu, Updates, Pro, Arcade, About
}

/** The list items above a tab's own: the top bar, the tab row and the gap under it. */
private const val SETTINGS_ITEMS_ABOVE_TAB = 3
private const val SETTINGS_JUMP_TIME_MS = 4000L

@OptIn(ExperimentalLayoutApi::class, ExperimentalMaterial3Api::class)
@Composable
fun SettingsScreen(
    initialTab: String = "general",
    onBackClick: (() -> Unit)? = null,
    onOpenLanguageScreen: (() -> Unit)? = null,
    onOpenMemoryCardManager: (() -> Unit)? = null,
    onOpenFileManager: (() -> Unit)? = null,
    onOpenGpuDriverManager: (() -> Unit)? = null,
    onOpenFrameGeneration: (() -> Unit)? = null,
    onOpenGameDbBrowser: (() -> Unit)? = null,
    onOpenControlsLayoutEditor: (() -> Unit)? = null,
    onOpenThemeManager: (() -> Unit)? = null,
    onOpenTouchControlCreator: (() -> Unit)? = null,
    onOpenEeOpcodeFamilies: (() -> Unit)? = null,
    onOpenIopOpcodeFamilies: (() -> Unit)? = null,
    onOpenVu0OpcodeFamilies: (() -> Unit)? = null,
    onOpenVu1OpcodeFamilies: (() -> Unit)? = null,
    viewModel: SettingsViewModel = viewModel()
) {
    if (com.sbro.emucorex.core.UiTrace.ENABLED) SideEffect { com.sbro.emucorex.core.UiTrace.settingsRootRecomposed() }
    val uiStateHolder = viewModel.uiState.collectAsState()
    val uiState by uiStateHolder
    // The screen itself shows only these; read through derived state, a changed option composes
    // just the rows that show it, not the whole screen (rows read [SettingsTabEnv.uiState]).
    val settingsLoaded by remember(uiStateHolder) { derivedStateOf { uiStateHolder.value.isLoaded } }
    val proPurchaseMessageResId by remember(uiStateHolder) { derivedStateOf { uiStateHolder.value.proPurchaseMessageResId } }
    val customizationMessageResId by remember(uiStateHolder) { derivedStateOf { uiStateHolder.value.customizationMessageResId } }
    val shaderPackMessageResId by remember(uiStateHolder) { derivedStateOf { uiStateHolder.value.shaderPackMessageResId } }
    val showMediatekCompatibilityNotice by remember(uiStateHolder) {
        derivedStateOf { uiStateHolder.value.showMediatekCompatibilityNotice }
    }
    val gamepadDeviceAssignments by GamepadManager.gamepadDeviceAssignmentsState.collectAsState()
    val ignoredGamepadDevices by GamepadManager.ignoredGamepadDevicesState.collectAsState()
    val context = LocalContext.current
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()
    val secondaryDisplay = rememberSecondaryDisplay()
    var selectedTab by rememberSaveable(initialTab) { mutableStateOf(initialTab.toSettingsTab()) }
    val pendingGamepadActionId = remember { mutableStateOf<String?>(null) }
    var pendingGamepadPadIndex by rememberSaveable { mutableIntStateOf(0) }
    var showTopBarMenu by remember { mutableStateOf(false) }
    val showResetAllSettingsDialog = remember { mutableStateOf(false) }
    var showBackupExportDialog by rememberSaveable { mutableStateOf(false) }
    var showDriveBackupDialog by rememberSaveable { mutableStateOf(false) }
    var includeSaveStatesInBackup by rememberSaveable { mutableStateOf(false) }
    val showCoverUrlDialog = remember { mutableStateOf(false) }
    var editingArcadeCoverUrl by remember { mutableStateOf(false) }
    var showClearCoverCacheDialog by rememberSaveable { mutableStateOf(false) }
    var showResetCustomCoversDialog by rememberSaveable { mutableStateOf(false) }
    var showNamcoArcadeGuide by rememberSaveable { mutableStateOf(false) }
    var showGamepadAssignmentDialog by rememberSaveable { mutableStateOf(false) }
    val showBiosDialog = remember { mutableStateOf(false) }
    var showEmulatorDataLocationDialog by remember { mutableStateOf(false) }
    val pendingCoverUrl = remember { mutableStateOf("") }
    var searchEnabled by rememberSaveable { mutableStateOf(false) }
    var searchQuery by rememberSaveable { mutableStateOf("") }
    var searchJump by remember { mutableStateOf<SettingsJump?>(null) }
    val closeSearch = {
        searchEnabled = false
        searchQuery = ""
    }
    val selectedTabFocusRequester = remember { FocusRequester() }
    val shouldRequestGamepadFocus = tvUiEnabled || remember { GamepadManager.isGamepadConnected() }
    val scope = rememberCoroutineScope()
    val backupRepository = remember(context) {
        SettingsBackupRepository(
            context = context,
            preferences = AppPreferences(context),
            perGameSettingsRepository = PerGameSettingsRepository(context),
            cheatRepository = CheatRepository(context)
        )
    }
    val backupExportSuccessMessage = stringResource(R.string.settings_backup_export_success)
    val backupExportFailureMessage = stringResource(R.string.settings_backup_export_failed)
    val backupRestoreSuccessMessage = stringResource(R.string.settings_backup_restore_success)
    val backupRestoreFailureMessage = stringResource(R.string.settings_backup_restore_failed)
    val coverUrlCopiedMessage = stringResource(R.string.settings_cover_download_url_copied)
    val coverUrlInvalidMessage = stringResource(R.string.settings_cover_download_url_invalid)
    val coverCacheClearedMessage = stringResource(R.string.settings_clear_cover_cache_success)
    val coverCachePartiallyClearedMessage = stringResource(R.string.settings_clear_cover_cache_partial)
    val customCoversResetMessage = stringResource(R.string.settings_reset_custom_covers_success)
    val customCoversResetFailedMessage = stringResource(R.string.settings_reset_custom_covers_partial)
    stringResource(R.string.settings_not_set)
    val settingsListState = rememberLazyListState()
    val cardRowHeights = remember { mutableStateMapOf<String, Int>() }
    val stickyTabInset = stickyTabTopInset()
    val settingsTabsPinned = rememberStickyTabHeaderPinned(settingsListState, "settings-tabs")
    val proPurchaseMessage = proPurchaseMessageResId?.let { stringResource(it) }
    LaunchedEffect(proPurchaseMessage) {
        val message = proPurchaseMessage ?: return@LaunchedEffect
        Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
        viewModel.clearProPurchaseMessage()
    }
    val customizationMessage = customizationMessageResId?.let { stringResource(it) }
    LaunchedEffect(customizationMessage) {
        val message = customizationMessage ?: return@LaunchedEffect
        Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
        viewModel.clearCustomizationMessage()
    }
    val shaderPackMessage = shaderPackMessageResId?.let { stringResource(it) }
    LaunchedEffect(shaderPackMessage) {
        val message = shaderPackMessage ?: return@LaunchedEffect
        Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
        viewModel.clearShaderPackMessage()
    }

    LaunchedEffect(settingsLoaded) {
        // Recovery path when the first snapshot was lost to a concurrent state write.
        if (!settingsLoaded) viewModel.ensureSettingsLoaded()
    }
    if (!settingsLoaded) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(MaterialTheme.colorScheme.background),
            contentAlignment = Alignment.Center
        ) {
            CircularProgressIndicator()
        }
        return
    }

    LaunchedEffect(Unit) {
        viewModel.checkMediatekCompatibilityNotice()
    }

    val biosPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocumentTree()
    ) { uri: Uri? -> uri?.let(viewModel::setBiosPath) }

    val gamePicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocumentTree()
    ) { uri: Uri? -> uri?.let(viewModel::setGamePath) }

    val homeBackgroundPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? -> uri?.let(viewModel::installHomeBackground) }

    val sideArtworkPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? -> uri?.let(viewModel::installEmulationSideArtwork) }

    val customFontPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? -> uri?.let(viewModel::installCustomFont) }

    var pendingSoundKindId by rememberSaveable { mutableStateOf<String?>(null) }
    val customSoundPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        val kind = UiSoundKind.fromId(pendingSoundKindId)
        pendingSoundKindId = null
        if (uri != null && kind != null) viewModel.installUiSound(kind, uri)
    }

    val shaderPackPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? -> uri?.let(viewModel::importShaderPack) }

    var tvStorageRequest by remember { mutableStateOf<TvStorageRequest?>(null) }
    TvStoragePickerHost(
        request = tvStorageRequest,
        onDismiss = { tvStorageRequest = null },
        onBiosSelected = viewModel::setBiosPath,
        onGameFolderSelected = viewModel::setGamePath
    )
    val launchBiosPicker = rememberDebouncedClick(
        onClick = {
            if (tvUiEnabled) tvStorageRequest = TvStorageRequest.BIOS_FILE
            else biosPicker.safeLaunch(null) { context.showNoDocumentPickerMessage() }
        }
    )
    val openBiosDialog = rememberDebouncedClick(onClick = { showBiosDialog.value = true })
    val launchGamePicker = rememberDebouncedClick(
        onClick = {
            if (tvUiEnabled) tvStorageRequest = TvStorageRequest.GAME_FOLDER
            else gamePicker.safeLaunch(null) { context.showNoDocumentPickerMessage() }
        }
    )
    val openEmulatorDataLocationDialog = rememberDebouncedClick(
        onClick = {
            viewModel.refreshEmulatorDataLocations()
            showEmulatorDataLocationDialog = true
        }
    )
    val openLanguageSheet = rememberDebouncedClick(onClick = { onOpenLanguageScreen?.invoke() })
    val settingsTabs = remember(secondaryDisplay != null) {
        SettingsTab.entries.filter { it != SettingsTab.DualScreen || secondaryDisplay != null }
    }
    LaunchedEffect(settingsTabs) {
        if (selectedTab !in settingsTabs) selectedTab = SettingsTab.General
    }
    fun selectRelativeTab(offset: Int) {
        val currentIndex = settingsTabs.indexOf(selectedTab).coerceAtLeast(0)
        searchJump = null
        selectedTab = settingsTabs[(currentIndex + offset + settingsTabs.size) % settingsTabs.size]
        closeSearch()
    }

    if (showEmulatorDataLocationDialog) {
        EmulatorDataLocationDialog(
            selectedLocation = EmulatorStorage.selectedStandardLocation(
                uiState.emulatorDataPath,
                uiState.sdCardDataPath
            ),
            sdCardAvailable = uiState.sdCardDataPath != null,
            onSelect = { location ->
                showEmulatorDataLocationDialog = false
                viewModel.setEmulatorDataLocation(location)
            },
            onDismiss = { showEmulatorDataLocationDialog = false }
        )
    }

    LaunchedEffect(selectedTab, shouldRequestGamepadFocus) {
        if (shouldRequestGamepadFocus && !tvUiEnabled) {
            selectedTabFocusRequester.requestFocus()
        }
    }
    RequestFocusOnResume(
        focusRequester = selectedTabFocusRequester,
        enabled = shouldRequestGamepadFocus
    )
    DisposableEffect(pendingGamepadActionId.value) {
        val actionId = pendingGamepadActionId.value
        if (actionId != null) {
            GamepadManager.startBindingCapture(pendingGamepadPadIndex) { keyCode ->
                viewModel.setGamepadBinding(pendingGamepadPadIndex, actionId, keyCode)
                pendingGamepadActionId.value = null
            }
        } else {
            GamepadManager.cancelBindingCapture()
        }
        onDispose {
            GamepadManager.cancelBindingCapture()
        }
    }

    val settingsBackupExporter = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.CreateDocument("application/zip")
    ) { uri: Uri? ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            val success = withContext(Dispatchers.IO) {
                backupRepository.backup(
                    destination = uri,
                    includeSaveStates = includeSaveStatesInBackup
                )
            }
            Toast.makeText(
                context,
                if (success) backupExportSuccessMessage else backupExportFailureMessage,
                Toast.LENGTH_SHORT
            ).show()
        }
    }
    val settingsBackupImporter = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            val success = withContext(Dispatchers.IO) {
                backupRepository.restore(uri)
            }
            Toast.makeText(
                context,
                if (success) backupRestoreSuccessMessage else backupRestoreFailureMessage,
                Toast.LENGTH_SHORT
            ).show()
        }
    }
    ProvideGamepadShoulderActions(
        enabled = !searchEnabled,
        onPrevious = { selectRelativeTab(-1) },
        onNext = { selectRelativeTab(1) }
    )

    val latestTabCallbacks = SettingsTabCallbacks.Latest(
        launchBiosPicker = openBiosDialog,
        launchGamePicker = launchGamePicker,
        openEmulatorDataLocationDialog = openEmulatorDataLocationDialog,
        launchHomeBackgroundPicker = {
            homeBackgroundPicker.launch(arrayOf("image/*", "video/*"))
        },
        launchSideArtworkPicker = {
            sideArtworkPicker.launch(arrayOf("image/*"))
        },
        launchCustomFontPicker = {
            customFontPicker.launch(
                arrayOf(
                    "font/ttf",
                    "font/otf",
                    "application/x-font-ttf",
                    "application/x-font-opentype",
                    "application/vnd.ms-opentype",
                    "application/octet-stream"
                )
            )
        },
        launchCustomSoundPicker = { kind ->
            pendingSoundKindId = kind.id
            customSoundPicker.launch(arrayOf("audio/*", "application/ogg"))
        },
        launchShaderPackPicker = {
            shaderPackPicker.launch(arrayOf("application/zip", "application/octet-stream"))
        },
        onOpenCoverUrlEditor = {
            editingArcadeCoverUrl = false
            pendingCoverUrl.value = viewModel.uiState.value.coverDownloadBaseUrl.orEmpty()
            showCoverUrlDialog.value = true
        },
        onOpenArcadeCoverUrlEditor = {
            editingArcadeCoverUrl = true
            pendingCoverUrl.value = viewModel.uiState.value.arcadeCoverDownloadBaseUrl.orEmpty()
            showCoverUrlDialog.value = true
        },
        onOpenNamcoArcadeGuide = { showNamcoArcadeGuide = true },
        onClearCoverCache = { showClearCoverCacheDialog = true },
        onResetCustomCovers = { showResetCustomCoversDialog = true },
        launchSettingsBackupExport = {
            includeSaveStatesInBackup = false
            showBackupExportDialog = true
        },
        launchSettingsBackupImport = { settingsBackupImporter.launch(arrayOf("application/zip", "*/*")) },
        launchCloudBackup = { showDriveBackupDialog = true },
        openLanguageSheet = openLanguageSheet,
        onRequestGamepadBinding = { padIndex, actionId ->
            pendingGamepadPadIndex = padIndex
            pendingGamepadActionId.value = actionId
        },
        onOpenGamepadAssignment = { showGamepadAssignmentDialog = true },
        onOpenProTab = {
            searchJump = null
            selectedTab = SettingsTab.Pro
        },
        onOpenMemoryCardManager = onOpenMemoryCardManager,
        onOpenFileManager = onOpenFileManager,
        onOpenGpuDriverManager = onOpenGpuDriverManager,
        onOpenFrameGeneration = onOpenFrameGeneration,
        onOpenGameDbBrowser = onOpenGameDbBrowser,
        onOpenControlsLayoutEditor = onOpenControlsLayoutEditor,
        onOpenThemeManager = onOpenThemeManager,
        onOpenTouchControlCreator = onOpenTouchControlCreator,
        onOpenEeOpcodeFamilies = onOpenEeOpcodeFamilies,
        onOpenIopOpcodeFamilies = onOpenIopOpcodeFamilies,
        onOpenVu0OpcodeFamilies = onOpenVu0OpcodeFamilies,
        onOpenVu1OpcodeFamilies = onOpenVu1OpcodeFamilies
    )
    val settingsTabEnv = rememberSettingsTabEnv(viewModel, uiStateHolder, secondaryDisplay, latestTabCallbacks)
    val density = LocalDensity.current

    // Built when the search first opens, off the main thread; again only for another language.
    val searchLocales = LocalConfiguration.current.locales
    val searchIndex by produceState<SettingsSearchIndex?>(null, searchEnabled, searchLocales, settingsTabs) {
        if (searchEnabled) {
            value = withContext(Dispatchers.Default) { SettingsSearchIndex.build(context, settingsTabEnv, settingsTabs) }
        }
    }
    val searchHits = remember(searchIndex, searchQuery) { searchIndex?.find(searchQuery) }
    val openSearchEntry: (SettingsSearchEntry) -> Unit = remember(settingsTabEnv) {
        { entry ->
            val key = entry.key?.let { settingsJumpTarget(outlineSettings(settingsTabEnv, entry.tab), it)?.value }
            searchJump = SettingsJump(entry.tab, key, entry.title)
            selectedTab = entry.tab
            closeSearch()
        }
    }
    BackHandler(enabled = searchEnabled) { closeSearch() }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(horizontalSystemBarPadding)
    ) {
        CompositionLocalProvider(LocalSettingsJump provides searchJump) {
        FadingLazyColumn(
            state = settingsListState,
            modifier = Modifier
                .fillMaxSize()
                .padding(top = stickyTabInset)
        ) {
            item(key = "settings-top-bar") {
            SettingsCompactTopBar(
                title = stringResource(R.string.settings_title),
                subtitle = selectedTab.label(),
                topInset = (topInset - stickyTabInset).coerceAtLeast(0.dp),
                onBackClick = onBackClick,
                menuExpanded = showTopBarMenu,
                onMenuExpandedChange = { showTopBarMenu = it },
                onResetAllSettingsClick = {
                    showTopBarMenu = false
                    showResetAllSettingsDialog.value = true
                },
                searchEnabled = searchEnabled,
                searchQuery = searchQuery,
                onOpenSearch = { searchEnabled = true },
                onCloseSearch = closeSearch,
                onSearchQueryChange = { searchQuery = it }
            )
            }

            stickyHeader(key = "settings-tabs") {
                StickyTabHeader(
                    showDivider = settingsTabsPinned
                ) {
                    SettingsTabRow(
                        tabs = settingsTabs,
                        selectedTab = selectedTab,
                        onSelected = { tab ->
                            // While searching, the open tab's button leads back to the tab.
                            if (searchEnabled) closeSearch() else if (selectedTab == tab) return@SettingsTabRow
                            searchJump = null
                            selectedTab = tab
                        },
                        selectedTabFocusRequester = selectedTabFocusRequester
                    )
                }
            }

            if (searchQuery.isBlank()) {
                // One list item per row: only the rows on screen are composed.
                item(key = "settings-content-top") { Spacer(modifier = Modifier.height(12.dp)) }
                SettingsListBuilder(this, settingsTabEnv, cardRowHeights).tab(selectedTab)
                item(key = "settings-content-bottom") {
                    Spacer(modifier = Modifier.imePadding().height(24.dp + bottomInset))
                }
            } else {
                item(key = "settings-content-top") { Spacer(modifier = Modifier.height(12.dp)) }
                val hits = searchHits
                if (hits != null) {
                    item(key = "settings-search-title") {
                        SettingsSectionTitle(
                            stringResource(R.string.settings_search_results_title) +
                                if (hits.isEmpty()) "" else " · ${hits.size}"
                        )
                    }
                    if (hits.isEmpty()) {
                        item(key = "settings-search-empty") {
                            SettingsCardSlice(CardSlice.Whole) { SettingsSearchEmpty() }
                        }
                    }
                    val hitKeys = hits.map { "settings-search:${it.entry.id}" }
                    itemsIndexed(
                        hits,
                        key = { index, _ -> hitKeys[index] },
                        contentType = { _, _ -> "settings-search-hit" }
                    ) { index, hit ->
                        SettingsCardSlice(CardSlice.of(index, hits.size), place = CardPlace(hitKeys, index, cardRowHeights)) {
                            SettingsSearchResult(hit, onOpen = openSearchEntry)
                        }
                    }
                }
                item(key = "settings-content-bottom") {
                    Spacer(modifier = Modifier.imePadding().height(24.dp + bottomInset))
                }
            }
        }
        }
        LaunchedEffect(searchQuery) {
            if (searchQuery.isNotBlank()) settingsListState.scrollToItem(0)
        }
        // Back from another page a TV shows the tab where it was left, the remote stands there.
        var shownTab by rememberSaveable { mutableStateOf("") }
        LaunchedEffect(selectedTab, searchJump) {
            val jump = searchJump
            val returned = tvUiEnabled && shownTab == selectedTab.name
            shownTab = selectedTab.name
            if (jump?.key == null) {
                if (!returned) settingsListState.scrollToItem(0)
            } else {
                val target = settingsJumpTarget(outlineSettings(settingsTabEnv, jump.tab), jump.key)
                val tabRowHeight = settingsListState.layoutInfo.visibleItemsInfo
                    .firstOrNull { it.key == "settings-tabs" }?.size ?: 0
                settingsListState.scrollToItem(
                    index = SETTINGS_ITEMS_ABOVE_TAB + (target?.index ?: 0),
                    scrollOffset = -(tabRowHeight + with(density) { 12.dp.roundToPx() })
                )
                // An option that is off has no row to point out; do not wait for it to appear.
                delay(SETTINGS_JUMP_TIME_MS)
                jump.done()
            }
        }
        LaunchedEffect(selectedTab) {
            // A shader pack can be downloaded from the in-game Shaders tab;
            // re-read presets when the Graphics tab opens so both stay in sync.
            if (selectedTab == SettingsTab.Graphics) {
                viewModel.refreshShaderPresets()
            }
        }
    }

    if (showNamcoArcadeGuide) {
        SettingsStyledDialog(
            title = stringResource(R.string.namco_guide_title),
            eyebrow = stringResource(R.string.app_name),
            icon = Icons.Rounded.Gamepad,
            onDismissRequest = { showNamcoArcadeGuide = false }
        ) {
            Text(
                text = stringResource(R.string.namco_guide_subtitle),
                style = MaterialTheme.typography.titleMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            NamcoArcadeGuideContent()
            Button(
                onClick = { showNamcoArcadeGuide = false },
                modifier = Modifier.fillMaxWidth(),
                shape = neonShape(18.dp)
            ) {
                Text(
                    text = stringResource(R.string.close),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.padding(vertical = 6.dp)
                )
            }
        }
    }

    if (showGamepadAssignmentDialog) {
        GamepadAssignmentDialog(
            assignments = gamepadDeviceAssignments,
            ignoredDevices = ignoredGamepadDevices,
            onAssign = viewModel::setGamepadDeviceAssignment,
            onIgnore = viewModel::setGamepadDeviceIgnored,
            onReset = viewModel::resetGamepadDeviceAssignments,
            onDismiss = { showGamepadAssignmentDialog = false }
        )
    }

    if (showMediatekCompatibilityNotice) {
        AlertDialog(
            onDismissRequest = viewModel::dismissMediatekCompatibilityNotice,
            icon = {
                Icon(
                    imageVector = Icons.Rounded.WarningAmber,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.tertiary
                )
            },
            title = {
                Text(stringResource(R.string.settings_mediatek_notice_title))
            },
            text = {
                Text(stringResource(R.string.settings_mediatek_notice_message))
            },
            confirmButton = {
                TextButton(onClick = viewModel::dismissMediatekCompatibilityNotice) {
                    Text(stringResource(android.R.string.ok))
                }
            }
        )
    }

    if (pendingGamepadActionId.value != null) {
        val dialogFocusRequester = remember { FocusRequester() }

        LaunchedEffect(Unit) {
            dialogFocusRequester.requestFocus()
        }

        AlertDialog(
            onDismissRequest = { pendingGamepadActionId.value = null },
            modifier = Modifier
                .focusRequester(dialogFocusRequester)
                .focusable()
                .onPreviewKeyEvent { keyEvent ->
                    GamepadManager.handleBindingCapture(keyEvent.nativeKeyEvent)
                },
            title = {
                Text(stringResource(R.string.settings_gamepad_mapping_listening_title))
            },
            text = {
                Text(
                    stringResource(
                        R.string.settings_gamepad_mapping_listening_player_desc,
                        gamepadPlayerLabel(pendingGamepadPadIndex),
                        gamepadActionLabel(pendingGamepadActionId.value.orEmpty())
                    )
                )
            },
            confirmButton = {
                TextButton(onClick = { pendingGamepadActionId.value = null }) {
                    Text(stringResource(android.R.string.cancel))
                }
            }
        )
    }

    if (showResetAllSettingsDialog.value) {
        com.sbro.emucorex.ui.common.DestructiveConfirmDialog(
            title = stringResource(R.string.settings_reset_all_title),
            message = stringResource(R.string.settings_reset_all_confirm),
            confirmLabel = stringResource(R.string.settings_reset_all_confirm_button),
            onConfirm = {
                showResetAllSettingsDialog.value = false
                viewModel.resetAllSettings()
            },
            onDismissRequest = { showResetAllSettingsDialog.value = false }
        )
    }

    if (showClearCoverCacheDialog) {
        AlertDialog(
            onDismissRequest = { showClearCoverCacheDialog = false },
            icon = {
                Icon(
                    imageVector = Icons.Rounded.DeleteOutline,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary
                )
            },
            title = { Text(stringResource(R.string.settings_clear_cover_cache_confirm_title)) },
            text = { Text(stringResource(R.string.settings_clear_cover_cache_confirm_body)) },
            confirmButton = {
                TextButton(
                    onClick = {
                        showClearCoverCacheDialog = false
                        viewModel.clearCoverCache { result ->
                            Toast.makeText(
                                context,
                                if (result.fullyCleared) coverCacheClearedMessage else coverCachePartiallyClearedMessage,
                                Toast.LENGTH_SHORT
                            ).show()
                        }
                    }
                ) {
                    Text(stringResource(R.string.settings_clear_cover_cache_action))
                }
            },
            dismissButton = {
                TextButton(onClick = { showClearCoverCacheDialog = false }) {
                    Text(stringResource(android.R.string.cancel))
                }
            }
        )
    }

    if (showResetCustomCoversDialog) {
        AlertDialog(
            onDismissRequest = { showResetCustomCoversDialog = false },
            icon = {
                Icon(
                    imageVector = Icons.Rounded.DeleteOutline,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary
                )
            },
            title = { Text(stringResource(R.string.settings_reset_custom_covers_confirm_title)) },
            text = { Text(stringResource(R.string.settings_reset_custom_covers_confirm_body)) },
            confirmButton = {
                TextButton(
                    onClick = {
                        showResetCustomCoversDialog = false
                        viewModel.resetCustomCovers { result ->
                            Toast.makeText(
                                context,
                                if (result) customCoversResetMessage else customCoversResetFailedMessage,
                                Toast.LENGTH_SHORT
                            ).show()
                        }
                    }
                ) {
                    Text(stringResource(R.string.settings_reset_custom_covers_action))
                }
            },
            dismissButton = {
                TextButton(onClick = { showResetCustomCoversDialog = false }) {
                    Text(stringResource(android.R.string.cancel))
                }
            }
        )
    }

    if (showDriveBackupDialog) {
        CloudProfilesDialog(onDismiss = { showDriveBackupDialog = false }, firebaseAvailable = false, initialDrive = true)
    }

    if (showBackupExportDialog) {
        SettingsStyledDialog(
            title = stringResource(R.string.settings_backup_export_title),
            eyebrow = stringResource(R.string.settings_backup_section_title),
            icon = Icons.Rounded.Save,
            onDismissRequest = { showBackupExportDialog = false },
        ) {
            Text(
                text = stringResource(R.string.settings_backup_export_desc),
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Surface(
                modifier = Modifier
                    .fillMaxWidth()
                    .focusFrame(neonShape(18.dp))
                    .clickable {
                        includeSaveStatesInBackup = !includeSaveStatesInBackup
                    },
                shape = neonShape(18.dp),
                color = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.26f),
                border = BorderStroke(
                    1.dp,
                    MaterialTheme.colorScheme.primary.copy(alpha = 0.22f)
                )
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 13.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.SaveAs,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(22.dp)
                    )
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = stringResource(R.string.settings_backup_include_save_states),
                            style = MaterialTheme.typography.titleSmall,
                            fontWeight = FontWeight.SemiBold,
                            color = MaterialTheme.colorScheme.onSurface
                        )
                        Text(
                            text = stringResource(R.string.settings_backup_include_save_states_desc),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    Switch(
                        checked = includeSaveStatesInBackup,
                        onCheckedChange = { includeSaveStatesInBackup = it }
                    )
                }
            }

            Button(
                onClick = {
                    showBackupExportDialog = false
                    settingsBackupExporter.launch("emucorex-settings-backup.zip")
                },
                modifier = Modifier.fillMaxWidth(),
                shape = neonShape(18.dp)
            ) {
                Text(
                    text = stringResource(R.string.settings_backup_export_action),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.padding(vertical = 6.dp)
                )
            }
            TextButton(
                onClick = { showBackupExportDialog = false },
                modifier = Modifier.fillMaxWidth()
            ) {
                Text(stringResource(android.R.string.cancel))
            }
        }
    }

    if (showBiosDialog.value) {
        val biosDisplayName = uiState.biosPath?.let { DocumentPathResolver.getFallbackDisplayName(it) }
            ?: stringResource(R.string.settings_not_set)
        AlertDialog(
            onDismissRequest = { showBiosDialog.value = false },
            title = {
                Text(stringResource(R.string.settings_bios_picker_title))
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Text(
                        text = stringResource(R.string.settings_bios_picker_desc),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    Surface(
                        modifier = Modifier.fillMaxWidth(),
                        shape = neonShape(18.dp),
                        color = MaterialTheme.colorScheme.surfaceContainerHighest.copy(alpha = 0.55f)
                    ) {
                        Column(
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
                            verticalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            Text(
                                text = stringResource(R.string.settings_bios_picker_current),
                                style = MaterialTheme.typography.labelLarge,
                                color = MaterialTheme.colorScheme.primary
                            )
                            Text(
                                text = biosDisplayName,
                                style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                        }
                    }
                }
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        showBiosDialog.value = false
                        launchBiosPicker()
                    }
                ) {
                    Text(stringResource(R.string.settings_bios_picker_action))
                }
            },
            dismissButton = {
                TextButton(onClick = { showBiosDialog.value = false }) {
                    Text(stringResource(android.R.string.cancel))
                }
            }
        )
    }

    if (showCoverUrlDialog.value) {
        val coverUrlFocusRequester = remember { FocusRequester() }
        val exampleBundle = remember(editingArcadeCoverUrl) {
            if (editingArcadeCoverUrl) {
                CoverArtRepository.DEFAULT_ARCADE_COVER_BASE_URL
            } else {
                "${CoverArtRepository.DEFAULT_COVER_BASE_URL} ${CoverArtRepository.DEFAULT_COVER_3D_BASE_URL}"
            }
        }
        LaunchedEffect(showCoverUrlDialog.value) {
            if (showCoverUrlDialog.value) {
                coverUrlFocusRequester.requestFocus()
            }
        }
        AlertDialog(
            onDismissRequest = { showCoverUrlDialog.value = false },
            title = {
                Text(stringResource(if (editingArcadeCoverUrl) R.string.settings_arcade_cover_url_dialog_title else R.string.settings_cover_download_url_dialog_title))
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Text(
                        text = stringResource(if (editingArcadeCoverUrl) R.string.settings_arcade_cover_url_dialog_body else R.string.settings_cover_download_url_dialog_body),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    OutlinedTextField(
                        value = pendingCoverUrl.value,
                        onValueChange = { pendingCoverUrl.value = it },
                        modifier = Modifier
                            .fillMaxWidth()
                            .focusRequester(coverUrlFocusRequester),
                        minLines = 2,
                        maxLines = 4,
                        shape = neonShape(18.dp),
                        label = { Text(stringResource(if (editingArcadeCoverUrl) R.string.settings_arcade_cover_download_url else R.string.settings_cover_download_url)) },
                        placeholder = { Text(if (editingArcadeCoverUrl) CoverArtRepository.DEFAULT_ARCADE_COVER_BASE_URL else stringResource(R.string.settings_cover_download_url_placeholder)) }
                    )
                    Surface(
                        modifier = Modifier.fillMaxWidth(),
                        shape = neonShape(18.dp),
                        color = MaterialTheme.colorScheme.surfaceContainerHighest.copy(alpha = 0.55f)
                    ) {
                        Column(
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
                            verticalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            Text(
                                text = stringResource(R.string.settings_cover_download_url_example),
                                style = MaterialTheme.typography.labelLarge,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                            CoverUrlExampleRow(
                                label = stringResource(R.string.settings_cover_download_url_example_hint),
                                onClick = {
                                    pendingCoverUrl.value = exampleBundle
                                    scope.launch { coverUrlFocusRequester.requestFocus() }
                                },
                                onLongClick = {
                                    val clipboardManager = context.getSystemService(android.content.ClipboardManager::class.java)
                                    clipboardManager?.setPrimaryClip(
                                        ClipData.newPlainText("cover_urls", exampleBundle)
                                    )
                                    Toast.makeText(
                                        context,
                                        coverUrlCopiedMessage,
                                        Toast.LENGTH_SHORT
                                    ).show()
                                }
                            )
                        }
                    }
                    TextButton(
                        onClick = {
                            pendingCoverUrl.value = ""
                            if (editingArcadeCoverUrl) viewModel.setArcadeCoverDownloadBaseUrl(null)
                            else viewModel.setCoverDownloadBaseUrl(null)
                            showCoverUrlDialog.value = false
                        },
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text(stringResource(R.string.settings_cover_download_url_use_default))
                    }
                }
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        val parts = pendingCoverUrl.value.trim()
                            .split(Regex("\\s+"))
                            .filter { it.isNotBlank() }
                        val value = parts.joinToString(" ")
                        val hasInvalidPart = parts.any {
                            !it.startsWith("http://") && !it.startsWith("https://")
                        }
                        if (hasInvalidPart || parts.size > if (editingArcadeCoverUrl) 1 else 2) {
                            Toast.makeText(
                                context,
                                coverUrlInvalidMessage,
                                Toast.LENGTH_SHORT
                            ).show()
                            return@TextButton
                        }
                        if (editingArcadeCoverUrl) viewModel.setArcadeCoverDownloadBaseUrl(value.ifBlank { null })
                        else viewModel.setCoverDownloadBaseUrl(value.ifBlank { null })
                        showCoverUrlDialog.value = false
                    }
                ) {
                    Text(stringResource(R.string.save))
                }
            },
            dismissButton = {
                TextButton(onClick = { showCoverUrlDialog.value = false }) {
                    Text(stringResource(android.R.string.cancel))
                }
            }
        )
    }
}

@Composable
private fun SettingsCompactTopBar(
    title: String,
    subtitle: String,
    topInset: androidx.compose.ui.unit.Dp,
    onBackClick: (() -> Unit)?,
    menuExpanded: Boolean,
    onMenuExpandedChange: (Boolean) -> Unit,
    onResetAllSettingsClick: () -> Unit,
    searchEnabled: Boolean,
    searchQuery: String,
    onOpenSearch: () -> Unit,
    onCloseSearch: () -> Unit,
    onSearchQueryChange: (String) -> Unit
) {
    HeaderSurface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(
                start = ScreenHorizontalPadding,
                end = ScreenHorizontalPadding,
                top = topInset,
                bottom = 4.dp
            ),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.78f),
        tonalElevation = 1.dp,
        shadowElevation = 0.dp,
        border = BorderStroke(
            1.dp,
            MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f)
        )
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            if (searchEnabled) {
                NavigationBackButton(onClick = onCloseSearch)
                SettingsSearchField(
                    query = searchQuery,
                    onQueryChange = onSearchQueryChange,
                    modifier = Modifier.weight(1f).padding(start = 10.dp)
                )
                return@Row
            }
            if (onBackClick != null) {
                NavigationBackButton(
                    onClick = onBackClick
                )
            } else {
                Spacer(modifier = Modifier.width(12.dp))
            }
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(start = 14.dp, end = 8.dp)
            ) {
                Text(
                    text = com.sbro.emucorex.ui.theme.style.themedTitleCase(title),
                    style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            IconButton(onClick = onOpenSearch) {
                Icon(
                    imageVector = Icons.Rounded.Search,
                    contentDescription = stringResource(R.string.settings_search),
                    tint = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Box {
                IconButton(onClick = { onMenuExpandedChange(true) }) {
                    Icon(
                        imageVector = Icons.Rounded.MoreVert,
                        contentDescription = stringResource(R.string.settings_more_options),
                        tint = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
                DropdownMenu(
                    expanded = menuExpanded,
                    onDismissRequest = { onMenuExpandedChange(false) },
                    shape = neonShape(20.dp)
                ) {
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.settings_reset_all_action)) },
                        onClick = onResetAllSettingsClick
                    )
                }
            }
        }
    }
}

@Composable
private fun SettingsTabRow(
    tabs: List<SettingsTab>,
    selectedTab: SettingsTab,
    onSelected: (SettingsTab) -> Unit,
    selectedTabFocusRequester: FocusRequester
) {
    ScrollableFilterTabRow(
        tabs = tabs,
        selectedTab = selectedTab,
        onSelected = onSelected,
        key = SettingsTab::name,
        label = SettingsTab::label,
        icon = SettingsTab::icon,
        selectedTabFocusRequester = selectedTabFocusRequester,
        verticalPadding = 0.dp
    )
}

@Composable
private fun homeBackgroundPresetLabel(preset: HomeBackgroundPreset): String = stringResource(
    when (preset) {
        HomeBackgroundPreset.OLYMPUS -> R.string.settings_customization_background_preset_olympus
        HomeBackgroundPreset.NEON_RACING -> R.string.settings_customization_background_preset_neon_racing
        HomeBackgroundPreset.TROPICAL_RUINS -> R.string.settings_customization_background_preset_tropical_ruins
        HomeBackgroundPreset.COLOSSUS_VALLEY -> R.string.settings_customization_background_preset_colossus_valley
        HomeBackgroundPreset.STEALTH_JUNGLE -> R.string.settings_customization_background_preset_stealth_jungle
        HomeBackgroundPreset.GOTHIC_CITY -> R.string.settings_customization_background_preset_gothic_city
        HomeBackgroundPreset.WEST_COAST -> R.string.settings_customization_background_preset_west_coast
        HomeBackgroundPreset.SAMURAI_NIGHT -> R.string.settings_customization_background_preset_samurai_night
        HomeBackgroundPreset.CRYSTAL_PILGRIMAGE -> R.string.settings_customization_background_preset_crystal_pilgrimage
    }
)

@Composable
internal fun CustomizationSettingsTab(
    uiState: SettingsUiState,
    onPickBackground: () -> Unit,
    onPickSideArtwork: () -> Unit,
    onPickCustomFont: () -> Unit,
    onPickCustomSound: (UiSoundKind) -> Unit,
    onOpenTouchControlCreator: (() -> Unit)?,
    viewModel: SettingsViewModel
) {
    val context = LocalContext.current
    val density = LocalDensity.current
    val windowSize = LocalWindowInfo.current.containerSize
    val windowWidthDp = with(density) { windowSize.width.toDp().value.roundToInt() }.coerceAtLeast(1)
    val windowHeightDp = with(density) { windowSize.height.toDp().value.roundToInt() }.coerceAtLeast(1)
    val previewColumns = calculateHomeGridColumnCount(
        screenWidthDp = windowWidthDp,
        screenHeightDp = windowHeightDp,
        smallestScreenWidthDp = minOf(windowWidthDp, windowHeightDp),
        gridScale = uiState.homeGridScale
    )
    val sideArtworkPreviewLayout = calculateSideArtworkPreviewLayout(windowWidthDp, windowHeightDp)
    val backgroundRepository = remember(context) { HomeBackgroundRepository(context) }
    val sideArtworkRepository = remember(context) { EmulationSideArtworkRepository(context) }
    val backgroundFile = backgroundRepository.existingFile(uiState.homeBackgroundType)
    val backgroundLabel = when (uiState.homeBackgroundType) {
        HomeBackgroundType.NONE -> stringResource(R.string.settings_customization_background_none)
        HomeBackgroundType.IMAGE -> stringResource(R.string.settings_customization_background_image)
        HomeBackgroundType.GIF -> stringResource(R.string.settings_customization_background_gif)
        HomeBackgroundType.VIDEO -> stringResource(R.string.settings_customization_background_video)
        HomeBackgroundType.BUILT_IN -> homeBackgroundPresetLabel(uiState.homeBackgroundPreset)
    }
    val hasCustomSideArtwork = sideArtworkRepository.existingCustomFile() != null
    val sideArtworkOptions = listOf(
        EmulationSideArtwork.NONE.preferenceValue to stringResource(R.string.settings_customization_side_artwork_none),
        EmulationSideArtwork.OLYMPUS.preferenceValue to stringResource(R.string.settings_customization_side_artwork_olympus),
        EmulationSideArtwork.NIGHT_RACING.preferenceValue to stringResource(R.string.settings_customization_side_artwork_night_racing),
        EmulationSideArtwork.JUNGLE.preferenceValue to stringResource(R.string.settings_customization_side_artwork_jungle),
        EmulationSideArtwork.COLOSSUS.preferenceValue to stringResource(R.string.settings_customization_side_artwork_colossus),
        EmulationSideArtwork.GOTHIC.preferenceValue to stringResource(R.string.settings_customization_side_artwork_gothic),
        EmulationSideArtwork.STEALTH.preferenceValue to stringResource(R.string.settings_customization_side_artwork_stealth),
        EmulationSideArtwork.SAMURAI.preferenceValue to stringResource(R.string.settings_customization_side_artwork_samurai),
        EmulationSideArtwork.WEST_COAST.preferenceValue to stringResource(R.string.settings_customization_side_artwork_west_coast),
        EmulationSideArtwork.CRYSTAL.preferenceValue to stringResource(R.string.settings_customization_side_artwork_crystal)
    ) + if (hasCustomSideArtwork) {
        listOf(EmulationSideArtwork.CUSTOM.preferenceValue to stringResource(R.string.settings_customization_side_artwork_custom))
    } else {
        emptyList()
    }

    SettingsSection(title = stringResource(R.string.settings_customization_preview)) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp)
                .height(210.dp),
            shape = neonShape(22.dp),
            color = MaterialTheme.colorScheme.background,
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))
        ) {
            Box(modifier = Modifier.fillMaxSize()) {
                HomeBackgroundMedia(
                    type = uiState.homeBackgroundType,
                    file = backgroundFile,
                    preset = uiState.homeBackgroundPreset,
                    revision = uiState.homeBackgroundRevision,
                    modifier = Modifier.fillMaxSize()
                )
                if (uiState.homeBackgroundType != HomeBackgroundType.NONE) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .background(
                                MaterialTheme.colorScheme.background.copy(
                                    alpha = uiState.homeBackgroundDim / 100f
                                )
                            )
                    )
                }
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = stringResource(R.string.app_name),
                            modifier = Modifier.weight(1f),
                            style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                            color = MaterialTheme.colorScheme.onBackground,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                        Surface(
                            shape = neonShape(999.dp),
                            color = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.9f),
                            border = BorderStroke(
                                1.dp,
                                MaterialTheme.colorScheme.primary.copy(alpha = 0.38f)
                            )
                        ) {
                            Text(
                                text = pluralStringResource(
                                    R.plurals.settings_customization_games_per_row,
                                    previewColumns,
                                    previewColumns
                                ),
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                                style = MaterialTheme.typography.labelSmall.copy(fontWeight = FontWeight.Bold),
                                color = MaterialTheme.colorScheme.onPrimaryContainer
                            )
                        }
                    }
                    Text(
                        text = stringResource(R.string.settings_customization_preview_caption),
                        modifier = Modifier.fillMaxWidth(),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onBackground.copy(alpha = 0.78f),
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
                        verticalAlignment = Alignment.Bottom
                    ) {
                        repeat(previewColumns) { index ->
                            Surface(
                                modifier = Modifier
                                    .width(52.dp * uiState.homeGridScale)
                                    .aspectRatio(0.72f),
                                shape = neonShape(10.dp),
                                color = when (index % 3) {
                                    0 -> MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.92f)
                                    1 -> MaterialTheme.colorScheme.secondaryContainer.copy(alpha = 0.92f)
                                    else -> MaterialTheme.colorScheme.tertiaryContainer.copy(alpha = 0.92f)
                                },
                                border = BorderStroke(
                                    1.dp,
                                    MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)
                                )
                            ) {
                                Column(
                                    modifier = Modifier.padding(6.dp),
                                    verticalArrangement = Arrangement.Bottom
                                ) {
                                    Spacer(modifier = Modifier.weight(1f))
                                    Box(
                                        modifier = Modifier
                                            .fillMaxWidth(0.78f)
                                            .height(3.dp)
                                            .clip(RoundedCornerShape(50))
                                            .background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.32f))
                                    )
                                    Spacer(modifier = Modifier.height(3.dp))
                                    Box(
                                        modifier = Modifier
                                            .fillMaxWidth(0.52f)
                                            .height(2.dp)
                                            .clip(RoundedCornerShape(50))
                                            .background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.2f))
                                    )
                                }
                            }
                        }
                    }
                }
                if (uiState.isBackgroundImporting) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .background(MaterialTheme.colorScheme.scrim.copy(alpha = 0.35f)),
                        contentAlignment = Alignment.Center
                    ) {
                        CircularProgressIndicator()
                    }
                }
            }
        }
    }

    SettingsSection(title = stringResource(R.string.settings_customization_library_section)) {
        SliderItem(
            icon = Icons.Rounded.Wallpaper,
            title = stringResource(R.string.settings_customization_grid_size),
            subtitle = "",
            value = uiState.homeGridScale,
            range = AppPreferences.MIN_HOME_GRID_SCALE..AppPreferences.MAX_HOME_GRID_SCALE,
            steps = 19,
            onValueChange = viewModel::setHomeGridScale,
            valueLabel = { "${(it * 100).roundToInt()}%" },
            helpText = stringResource(R.string.settings_customization_grid_size_help),
            onResetToDefault = {
                viewModel.setHomeGridScale(AppPreferences.DEFAULT_HOME_GRID_SCALE)
            }
        )
    }

    val chooseHubItem = rememberHubChooser()
    val wallpapers = rememberHubChoices(StoreKind.WALLPAPER) { app, id -> StoreWallpapers.image(app, id) }
    val appliedWallpaperId by produceState<String?>(null, wallpapers, uiState.homeBackgroundType, uiState.homeBackgroundRevision) {
        value = StoreWallpapers.appliedId(context, uiState.homeBackgroundType)
    }
    SettingsSection(title = stringResource(R.string.settings_customization_background_section)) {
        Text(
            text = stringResource(R.string.settings_customization_background_presets),
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
            style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
            color = MaterialTheme.colorScheme.onSurface
        )
        FadingLazyRow(
            modifier = Modifier.fillMaxWidth().tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            // No keys: with them the row would keep the first built-in picture in place and hide the Hub ones before it.
            items(wallpapers.orEmpty()) { wallpaper ->
                HomeBackgroundCard(
                    label = wallpaper.name,
                    selected = wallpaper.id == appliedWallpaperId,
                    onClick = { chooseHubItem(wallpaper, null) }
                ) {
                    AsyncImage(
                        model = wallpaper.content,
                        contentDescription = null,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize()
                    )
                }
            }
            items(HomeBackgroundPreset.entries) { preset ->
                HomeBackgroundCard(
                    label = homeBackgroundPresetLabel(preset),
                    selected = uiState.homeBackgroundType == HomeBackgroundType.BUILT_IN &&
                        uiState.homeBackgroundPreset == preset,
                    onClick = { viewModel.setHomeBackgroundPreset(preset) }
                ) {
                    HomeBackgroundMedia(
                        type = HomeBackgroundType.BUILT_IN,
                        file = null,
                        preset = preset,
                        modifier = Modifier.fillMaxSize()
                    )
                }
            }
        }
        StoreEntryButton(tab = "wallpapers")
        SettingsItem(
            icon = Icons.Rounded.Wallpaper,
            label = stringResource(R.string.settings_customization_background),
            value = backgroundLabel,
            onClick = onPickBackground,
            helpText = stringResource(R.string.settings_customization_background_help)
        )
        if (uiState.homeBackgroundType != HomeBackgroundType.NONE) {
            SliderItem(
                icon = Icons.Rounded.Visibility,
                title = stringResource(R.string.settings_customization_background_dim),
                subtitle = "",
                value = uiState.homeBackgroundDim.toFloat(),
                range = 0f..85f,
                steps = 16,
                onValueChange = { viewModel.setHomeBackgroundDim(it.roundToInt()) },
                valueLabel = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.help_app_background_dim),
                onResetToDefault = {
                    viewModel.setHomeBackgroundDim(AppPreferences.DEFAULT_HOME_BACKGROUND_DIM)
                }
            )
            SettingsItem(
                icon = Icons.Rounded.DeleteOutline,
                label = stringResource(R.string.settings_customization_remove_background),
                value = stringResource(R.string.settings_customization_remove_background_desc),
                onClick = viewModel::clearHomeBackground
            )
        }
    }

    SettingsSection(title = stringResource(R.string.settings_customization_side_artwork_section)) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp)
                .height(sideArtworkPreviewLayout.heightDp.dp),
            shape = neonShape(18.dp),
            color = Color.Black,
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))
        ) {
            Box(modifier = Modifier.fillMaxSize()) {
                EmulationSideArtworkOverlay(
                    artwork = uiState.emulationSideArtwork,
                    revision = uiState.emulationSideArtworkRevision,
                    aspectRatioMode = 2,
                    modifier = Modifier.fillMaxSize(),
                    preview = true,
                    previewContentFraction = sideArtworkPreviewLayout.contentFraction,
                    dimPercent = uiState.emulationSideArtworkDim
                )
                Box(
                    modifier = Modifier
                        .fillMaxHeight()
                        .fillMaxWidth(sideArtworkPreviewLayout.contentFraction)
                        .align(Alignment.Center)
                        .background(
                            Brush.linearGradient(
                                listOf(Color(0xFF071A33), Color(0xFF142B46), Color(0xFF301B46), Color(0xFF081524))
                            )
                        )
                        .background(
                            Brush.radialGradient(
                                colors = listOf(Color(0xFF4A86E8).copy(alpha = 0.24f), Color.Transparent)
                            )
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    Column(
                        modifier = Modifier.padding(horizontal = 12.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Gamepad,
                            contentDescription = null,
                            modifier = Modifier.size(30.dp),
                            tint = Color.White.copy(alpha = 0.72f)
                        )
                        Text(
                            text = stringResource(R.string.settings_customization_side_artwork_preview),
                            textAlign = TextAlign.Center,
                            color = Color.White.copy(alpha = 0.88f),
                            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.Bold)
                        )
                    }
                }
                if (uiState.isSideArtworkImporting) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .background(MaterialTheme.colorScheme.scrim.copy(alpha = 0.45f)),
                        contentAlignment = Alignment.Center
                    ) {
                        CircularProgressIndicator()
                    }
                }
            }
        }
        SideArtworkPicker(
            title = stringResource(R.string.settings_customization_side_artwork),
            options = sideArtworkOptions,
            selectedValue = uiState.emulationSideArtwork.preferenceValue,
            revision = uiState.emulationSideArtworkRevision,
            onSelect = { value ->
                viewModel.setEmulationSideArtwork(EmulationSideArtwork.fromPreference(value))
            },
            helpText = stringResource(R.string.settings_customization_side_artwork_help)
        )
        if (uiState.emulationSideArtwork != EmulationSideArtwork.NONE) {
            SliderItem(
                icon = Icons.Rounded.Visibility,
                title = stringResource(R.string.settings_customization_background_dim),
                subtitle = "",
                value = uiState.emulationSideArtworkDim.toFloat(),
                range = 0f..85f,
                steps = 16,
                onValueChange = { viewModel.setEmulationSideArtworkDim(it.roundToInt()) },
                valueLabel = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.help_app_side_artwork_dim),
                onResetToDefault = {
                    viewModel.setEmulationSideArtworkDim(AppPreferences.DEFAULT_EMULATION_SIDE_ARTWORK_DIM)
                }
            )
        }
        SettingsItem(
            icon = Icons.Rounded.Wallpaper,
            label = stringResource(R.string.settings_customization_side_artwork_import),
            value = stringResource(R.string.settings_customization_side_artwork_import_desc),
            onClick = onPickSideArtwork
        )
        if (hasCustomSideArtwork) {
            SettingsItem(
                icon = Icons.Rounded.DeleteOutline,
                label = stringResource(R.string.settings_customization_side_artwork_remove),
                value = stringResource(R.string.settings_customization_side_artwork_remove_desc),
                onClick = viewModel::clearCustomEmulationSideArtwork
            )
        }
    }

    SettingsSection(title = stringResource(R.string.settings_customization_drawer_section)) {
        SettingsInlineNote(stringResource(R.string.settings_customization_drawer_summary))
        DrawerVisualStylePicker(
            selected = uiState.drawerVisualStyle,
            onSelect = viewModel::setDrawerVisualStyle
        )
        val groups = listOf(
            stringResource(R.string.shell_quick_actions) to listOf(
                DrawerItemId.LIBRARY,
                DrawerItemId.CATALOG_SEARCH,
                DrawerItemId.HUB,
                DrawerItemId.ACHIEVEMENTS,
                DrawerItemId.PROFILE,
                DrawerItemId.PLAY_TIME
            ),
            stringResource(R.string.shell_executables_section) to listOf(
                DrawerItemId.LAUNCH_GAME,
                DrawerItemId.LAUNCH_BIOS,
                DrawerItemId.PS2_MODE
            ),
            stringResource(R.string.shell_app_section) to listOf(
                DrawerItemId.DATA_TRANSFER,
                DrawerItemId.RESET_SETTINGS
            ),
            stringResource(R.string.shell_tools_section) to listOf(
                DrawerItemId.MEMORY_CARDS,
                DrawerItemId.GAME_SETTINGS,
                DrawerItemId.TEXTURE_MANAGER,
                DrawerItemId.CHEAT_MANAGER,
                DrawerItemId.SAVE_STATES
            ),
            stringResource(R.string.settings_customization_drawer_other) to listOf(
                DrawerItemId.APP_SETTINGS,
                DrawerItemId.SUPPORTED_FORMATS,
                DrawerItemId.FEEDBACK,
                DrawerItemId.DISCORD
            )
        )
        groups.forEach { (title, items) ->
            Text(
                text = title,
                modifier = Modifier.padding(start = 20.dp, end = 20.dp, top = 6.dp),
                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.primary
            )
            items.forEach { item ->
                DrawerItemEditorRow(
                    icon = drawerItemIcon(item),
                    title = drawerItemLabel(item),
                    visible = item !in uiState.hiddenDrawerItems,
                    required = item.required,
                    onVisibleChange = { viewModel.setDrawerItemVisible(item, it) }
                )
            }
        }
        SettingsInlineNote(stringResource(R.string.settings_customization_drawer_required_note))
    }

    if (touchSettingsShown()) SettingsSection(title = stringResource(R.string.settings_customization_touch_controls_section)) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp)
                .height(124.dp),
            shape = neonShape(22.dp),
            color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.34f),
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f))
        ) {
            Row(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(horizontal = 22.dp, vertical = 18.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                val controlSkin = rememberAppliedControlSkin()
                if (controlSkin.loaded) CompositionLocalProvider(LocalControlSkin provides controlSkin.bitmaps) {
                VectorAnalogStick(
                    analogSize = 76.dp,
                    visualStyle = uiState.touchControlVisualStyle,
                    pressEffect = uiState.touchControlPressEffect,
                    pressed = true,
                    interactive = false
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    VectorOverlayButton(
                        drawableRes = R.drawable.ic_controller_square_button,
                        width = 44.dp,
                        height = 44.dp,
                        visualStyle = uiState.touchControlVisualStyle,
                        pressEffect = uiState.touchControlPressEffect,
                    )
                    VectorOverlayButton(
                        drawableRes = R.drawable.ic_controller_cross_button,
                        width = 44.dp,
                        height = 44.dp,
                        visualStyle = uiState.touchControlVisualStyle,
                        pressEffect = uiState.touchControlPressEffect,
                        pressed = true,
                    )
                }
                }
            }
        }
        TouchControlStyleChoice(
            style = uiState.touchControlVisualStyle,
            onSelectStyle = { viewModel.setTouchControlVisualStyle(it) }
        )
        StoreEntryButton(tab = "controls")
        ChoiceSection(
            title = stringResource(R.string.settings_customization_touch_press_effect),
            options = listOf(
                TouchControlPressEffect.GROW.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_grow),
                TouchControlPressEffect.SHRINK.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_shrink),
                TouchControlPressEffect.SPRING.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_spring),
                TouchControlPressEffect.GLOW.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_glow)
            ),
            selectedValue = uiState.touchControlPressEffect.preferenceValue,
            onSelect = { value ->
                viewModel.setTouchControlPressEffect(TouchControlPressEffect.fromPreference(value))
            },
            helpText = stringResource(R.string.settings_customization_touch_press_effect_help),
            onResetToDefault = { viewModel.setTouchControlPressEffect(TouchControlPressEffect.GROW) }
        )
        if (uiState.customTouchControls.controls.isNotEmpty()) {
            CustomControlsQuickSelector(
                library = uiState.customTouchControls,
                onEnabledChange = { controlId, enabled ->
                    viewModel.saveCustomTouchControls(
                        uiState.customTouchControls.copy(
                            controls = uiState.customTouchControls.controls.map { control ->
                                if (control.id == controlId) {
                                    control.copy(enabled = enabled)
                                } else {
                                    control
                                }
                            }
                        )
                    )
                }
            )
        }
        ActionItem(
            icon = Icons.Rounded.Gamepad,
            title = stringResource(R.string.touch_control_creator_settings_entry),
            subtitle = stringResource(R.string.touch_control_creator_settings_desc),
            actionIcon = Icons.Rounded.Tune,
            actionLabel = stringResource(R.string.touch_control_creator_open),
            onClick = { onOpenTouchControlCreator?.invoke() },
            enabled = onOpenTouchControlCreator != null
        )
    }

    SettingsSection(title = stringResource(R.string.settings_customization_text_section)) {
        AppFontChoiceRow(
            font = uiState.appFontChoice,
            customFontName = uiState.customFontName,
            onSelectFont = { viewModel.setAppFontChoice(it) }
        )
        SettingsItem(
            icon = Icons.Rounded.FolderOpen,
            label = stringResource(R.string.settings_customization_import_font),
            value = uiState.customFontName
                ?: stringResource(R.string.settings_customization_import_font_desc),
            onClick = onPickCustomFont,
            helpText = stringResource(R.string.settings_customization_import_font_help)
        )
        StoreEntryButton(tab = "fonts")
        if (uiState.customFontName != null) {
            SettingsItem(
                icon = Icons.Rounded.DeleteOutline,
                label = stringResource(R.string.settings_customization_remove_font),
                value = stringResource(R.string.settings_customization_remove_font_desc),
                onClick = viewModel::clearCustomFont
            )
        }
        SliderItem(
            icon = Icons.Rounded.FormatSize,
            title = stringResource(R.string.settings_customization_font_size),
            subtitle = "",
            value = uiState.appFontScale,
            range = AppPreferences.MIN_APP_FONT_SCALE..AppPreferences.MAX_APP_FONT_SCALE,
            steps = 14,
            onValueChange = viewModel::setAppFontScale,
            valueLabel = { "${(it * 100).roundToInt()}%" },
            helpText = stringResource(R.string.settings_customization_font_size_help),
            onResetToDefault = {
                viewModel.setAppFontScale(AppPreferences.DEFAULT_APP_FONT_SCALE)
            }
        )
        Box(Modifier.staysWhenScaled()) {
            SliderItem(
                icon = Icons.Rounded.ZoomOutMap,
                title = stringResource(R.string.settings_customization_interface_scale),
                subtitle = "",
                value = uiState.interfaceScale,
                range = AppPreferences.MIN_INTERFACE_SCALE..AppPreferences.MAX_INTERFACE_SCALE,
                steps = 19,
                onValueChange = viewModel::setInterfaceScale,
                valueLabel = { "${(it * 100).roundToInt()}%" },
                helpText = stringResource(R.string.settings_customization_interface_scale_help),
                onResetToDefault = {
                    viewModel.setInterfaceScale(AppPreferences.DEFAULT_INTERFACE_SCALE)
                }
            )
        }
    }

    UiSoundSettingsSection(
        kind = UiSoundKind.BACKGROUND_MUSIC,
        icon = Icons.Rounded.GraphicEq,
        sectionTitle = stringResource(R.string.settings_customization_music_section),
        enableSubtitle = stringResource(R.string.settings_customization_music_desc),
        helpText = stringResource(R.string.settings_customization_music_help),
        uiState = uiState,
        viewModel = viewModel,
        onPickSound = onPickCustomSound
    )

    UiSoundSettingsSection(
        kind = UiSoundKind.BUTTON_CLICK,
        icon = Icons.Rounded.TouchApp,
        sectionTitle = stringResource(R.string.settings_customization_click_sound_section),
        enableSubtitle = stringResource(R.string.settings_customization_click_sound_desc),
        helpText = stringResource(R.string.settings_customization_click_sound_help),
        uiState = uiState,
        viewModel = viewModel,
        onPickSound = onPickCustomSound
    )

    UiSoundSettingsSection(
        kind = UiSoundKind.GAME_MENU,
        icon = Icons.Rounded.Gamepad,
        sectionTitle = stringResource(R.string.settings_customization_menu_sound_section),
        enableSubtitle = stringResource(R.string.settings_customization_menu_sound_desc),
        helpText = stringResource(R.string.settings_customization_menu_sound_help),
        uiState = uiState,
        viewModel = viewModel,
        onPickSound = onPickCustomSound
    )
    SettingsSection(title = stringResource(R.string.settings_customization_reset_section)) {
        SettingsItem(
            icon = Icons.Rounded.Restore,
            label = stringResource(R.string.settings_customization_reset),
            value = stringResource(R.string.settings_customization_reset_desc),
            onClick = viewModel::resetCustomization
        )
    }
}

@Composable
private fun UiSoundSettingsSection(
    kind: UiSoundKind,
    icon: ImageVector,
    sectionTitle: String,
    enableSubtitle: String,
    helpText: String,
    uiState: SettingsUiState,
    viewModel: SettingsViewModel,
    onPickSound: (UiSoundKind) -> Unit
) {
    val setting = uiState.uiSounds[kind]
    SettingsSection(title = sectionTitle) {
        ToggleItem(
            icon = icon,
            title = sectionTitle,
            subtitle = enableSubtitle,
            checked = setting.enabled,
            onCheckedChange = { viewModel.setUiSoundEnabled(kind, it) },
            helpText = helpText,
            onResetToDefault = { viewModel.setUiSoundEnabled(kind, false) }
        )
        val presets = UiSoundPresets.forKind(kind)
        val customIndex = presets.size
        val packs = rememberHubChoices(StoreKind.SOUNDS) { app, id ->
            val part = when (kind) {
                UiSoundKind.BACKGROUND_MUSIC -> "music"
                UiSoundKind.BUTTON_CLICK -> "click"
                UiSoundKind.GAME_MENU -> "menu"
            }
            id.takeIf { part in StoreSoundPacks.contents(app, id) }
        }
        val chooseHubItem = rememberHubChooser()
        fun selectPreset(presetId: String) {
            viewModel.selectUiSoundPreset(kind, presetId)
            UiSoundManager.previewPreset(kind, presetId, setting.volume)
        }
        ChoiceSection(
            title = stringResource(R.string.settings_customization_sound_file),
            options = packs.asOptions() +
                presets.mapIndexed { index, preset -> index to stringResource(preset.labelRes) } +
                (customIndex to stringResource(R.string.ui_sound_preset_custom)),
            selectedValue = if (setting.usesCustom) {
                customIndex
            } else {
                packs.selectedValue(
                    id = UiSoundPresets.packIdOf(setting.preset),
                    builtIn = presets.indexOfFirst { it.id == setting.preset }.coerceAtLeast(0)
                )
            },
            onSelect = { index ->
                val pack = packs?.getOrNull(index - HUB_CHOICE_BASE)
                when {
                    pack != null -> chooseHubItem(pack) { selectPreset(UiSoundPresets.packPresetId(pack.id)) }
                    index >= customIndex -> onPickSound(kind)
                    else -> selectPreset(presets[index].id)
                }
            },
            helpText = stringResource(R.string.settings_customization_sound_file_help),
            onResetToDefault = { viewModel.selectUiSoundPreset(kind, UiSoundPresets.DEFAULT_ID) }
        )
        StoreEntryButton(tab = "sounds")
        if (setting.usesCustom) {
            SettingsItem(
                icon = Icons.Rounded.FolderOpen,
                label = stringResource(R.string.ui_sound_preset_custom),
                value = setting.customName ?: stringResource(R.string.settings_customization_sound_custom_unnamed),
                onClick = { onPickSound(kind) }
            )
        }
        SliderItem(
            icon = Icons.AutoMirrored.Rounded.VolumeUp,
            title = stringResource(R.string.settings_customization_sound_volume),
            subtitle = "",
            value = setting.volume.toFloat(),
            range = UiSoundSettings.MIN_VOLUME.toFloat()..UiSoundSettings.MAX_VOLUME.toFloat(),
            steps = 19,
            onValueChange = { viewModel.setUiSoundVolume(kind, it.roundToInt()) },
            onValueChangeFinished = { UiSoundManager.preview(kind, it.roundToInt()) },
            valueLabel = { "${it.roundToInt()}%" },
            helpText = stringResource(R.string.help_app_ui_sound_volume),
            onResetToDefault = {
                viewModel.setUiSoundVolume(kind, UiSoundSettings.DEFAULT_VOLUME)
            }
        )
    }
}
@Composable
internal fun GameMenuSettingsTab(
    uiState: SettingsUiState,
    viewModel: SettingsViewModel
) {
    SettingsSection(title = stringResource(R.string.settings_game_menu_preview_section)) {
        SettingsInlineNote(stringResource(R.string.settings_game_menu_content_summary))
        GameMenuLayoutStylePicker(
            selected = uiState.gameMenuLayoutStyle,
            visibleTabs = uiState.gameMenuTabOrder.filterNot(uiState.hiddenGameMenuTabs::contains),
            onSelect = viewModel::setGameMenuLayoutStyle
        )
        GameMenuMotionPicker()
        if (touchSettingsShown()) GameMenuEdgeHandleToggle()
    }

    SettingsSection(title = stringResource(R.string.settings_game_menu_tabs_section)) {
        uiState.gameMenuTabOrder.forEachIndexed { index, tab ->
            GameMenuEditorRow(
                icon = gameMenuTabIcon(tab),
                title = gameMenuTabLabel(tab),
                visible = tab !in uiState.hiddenGameMenuTabs,
                required = tab == GameMenuTabId.SESSION,
                canMoveUp = index > 0,
                canMoveDown = index < uiState.gameMenuTabOrder.lastIndex,
                onVisibleChange = { viewModel.setGameMenuTabVisible(tab, it) },
                onMoveUp = { viewModel.moveGameMenuTab(tab, -1) },
                onMoveDown = { viewModel.moveGameMenuTab(tab, 1) }
            )
        }
    }

    uiState.gameMenuTabOrder.forEach { tab ->
        val sections = uiState.gameMenuSectionOrder.filter { it.tab == tab }
        SettingsSection(
            title = stringResource(
                R.string.settings_game_menu_tab_content_format,
                gameMenuTabLabel(tab)
            )
        ) {
            sections.forEachIndexed { index, section ->
                GameMenuSectionRow(
                    title = gameMenuSectionLabel(section),
                    visible = section !in uiState.hiddenGameMenuSections,
                    canMoveUp = index > 0,
                    canMoveDown = index < sections.lastIndex,
                    onVisibleChange = { viewModel.setGameMenuSectionVisible(section, it) },
                    onMoveUp = { viewModel.moveGameMenuSection(section, -1) },
                    onMoveDown = { viewModel.moveGameMenuSection(section, 1) }
                )
            }
            if (tab == GameMenuTabId.SESSION) {
                SettingsInlineNote(stringResource(R.string.settings_game_menu_session_safety_note))
            }
        }
    }

    SettingsSection(title = stringResource(R.string.settings_game_menu_reset_section)) {
        SettingsItem(
            icon = Icons.Rounded.Restore,
            label = stringResource(R.string.settings_game_menu_reset),
            value = stringResource(R.string.settings_game_menu_full_reset_desc),
            onClick = viewModel::resetGameMenuCustomization
        )
    }
}

@Composable
private fun GameMenuLayoutStylePicker(
    selected: GameMenuLayoutStyle,
    visibleTabs: List<GameMenuTabId>,
    onSelect: (GameMenuLayoutStyle) -> Unit
) {
    Text(
        text = stringResource(R.string.settings_game_menu_layout_section),
        modifier = Modifier
            .settingsJumpAnchor(stringResource(R.string.settings_game_menu_layout_section))
            .padding(horizontal = 20.dp, vertical = 4.dp),
        style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
        color = MaterialTheme.colorScheme.primary
    )
    FadingLazyRow(
        modifier = Modifier
            .fillMaxWidth()
            .tvFocusGroup(),
        contentPadding = PaddingValues(horizontal = 16.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        items(GameMenuLayoutStyle.entries, key = { it.name }) { style ->
            VisualStylePreviewCard(
                title = gameMenuLayoutStyleLabel(style),
                selected = selected == style,
                onClick = { onSelect(style) }
            ) {
                GameMenuLayoutMiniature(style = style, tabCount = visibleTabs.size.coerceAtLeast(1))
            }
        }
    }
    SettingsInlineNote(stringResource(R.string.settings_game_menu_layout_help))
}

@Composable
private fun DrawerVisualStylePicker(
    selected: DrawerVisualStyle,
    onSelect: (DrawerVisualStyle) -> Unit
) {
    Text(
        text = stringResource(R.string.settings_customization_drawer_style),
        modifier = Modifier
            .settingsJumpAnchor(stringResource(R.string.settings_customization_drawer_style))
            .padding(horizontal = 20.dp, vertical = 4.dp),
        style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
        color = MaterialTheme.colorScheme.primary
    )
    FadingLazyRow(
        modifier = Modifier
            .fillMaxWidth()
            .tvFocusGroup(),
        contentPadding = PaddingValues(horizontal = 16.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        items(DrawerVisualStyle.entries, key = { it.name }) { style ->
            VisualStylePreviewCard(
                title = drawerVisualStyleLabel(style),
                selected = selected == style,
                onClick = { onSelect(style) }
            ) {
                DrawerStyleMiniature(style)
            }
        }
    }
}

@Composable
private fun VisualStylePreviewCard(
    title: String,
    selected: Boolean,
    onClick: () -> Unit,
    preview: @Composable () -> Unit
) {
    val interactionSource = remember { MutableInteractionSource() }
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .width(176.dp)
            .height(132.dp)
            .tvChosen(selected)
            .focusFrame(shape, outlined = selected)
            .clickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = onClick
            ),
        shape = shape,
        color = if (selected) {
            MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.48f)
        } else {
            MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.30f)
        },
        border = BorderStroke(
            if (selected) 2.dp else 1.dp,
            if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f)
        )
    ) {
        Column(
            modifier = Modifier.padding(10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f)
                    .clip(neonShape(12.dp))
                    .background(MaterialTheme.colorScheme.background.copy(alpha = 0.72f))
                    .padding(7.dp)
            ) {
                preview()
            }
            Text(
                text = title,
                modifier = Modifier.fillMaxWidth(),
                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                color = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
                textAlign = TextAlign.Center,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun GameMenuLayoutMiniature(style: GameMenuLayoutStyle, tabCount: Int) {
    val panelColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.88f)
    val navColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.24f)
    when (style) {
        GameMenuLayoutStyle.SIDEBAR -> Row(
            modifier = Modifier.fillMaxSize(),
            horizontalArrangement = Arrangement.End
        ) {
            MiniatureContentPanel(Modifier.fillMaxHeight().weight(1f), panelColor)
            Spacer(Modifier.width(5.dp))
            MiniatureVerticalTabs(Modifier.fillMaxHeight().width(20.dp), tabCount, navColor)
        }

        GameMenuLayoutStyle.DASHBOARD -> Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = 3.dp, vertical = 5.dp)
                .clip(neonShape(7.dp))
                .background(panelColor)
        ) {
            MiniatureVerticalTabs(Modifier.fillMaxHeight().width(38.dp), tabCount, navColor, labelled = true)
            MiniatureContentPanel(Modifier.fillMaxHeight().weight(1f), MaterialTheme.colorScheme.surface.copy(alpha = 0.82f))
        }

        GameMenuLayoutStyle.COMMAND_CENTER -> Box(
            modifier = Modifier.fillMaxSize(),
            contentAlignment = Alignment.BottomCenter
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .fillMaxHeight(0.78f)
                    .clip(neonShapeCorners(topStart = 10.dp, topEnd = 10.dp))
                    .background(panelColor)
                    .padding(5.dp),
                verticalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                MiniatureHorizontalTabs(Modifier.fillMaxWidth().height(16.dp), tabCount, navColor)
                MiniatureContentPanel(Modifier.fillMaxSize(), MaterialTheme.colorScheme.surface.copy(alpha = 0.72f))
            }
        }

        GameMenuLayoutStyle.COMPACT -> Box(
            modifier = Modifier.fillMaxSize(),
            contentAlignment = Alignment.CenterEnd
        ) {
            Column(
                modifier = Modifier
                    .fillMaxHeight()
                    .fillMaxWidth(0.64f)
                    .clip(neonShape(7.dp))
                    .background(panelColor)
                    .padding(5.dp),
                verticalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                MiniatureHorizontalTabs(Modifier.fillMaxWidth().height(14.dp), tabCount, navColor)
                MiniatureContentPanel(Modifier.fillMaxSize(), MaterialTheme.colorScheme.surface.copy(alpha = 0.72f))
            }
        }
    }
}

@Composable
private fun DrawerStyleMiniature(style: DrawerVisualStyle) {
    val shape = when (style) {
        DrawerVisualStyle.CLASSIC -> neonShape(9.dp)
        DrawerVisualStyle.COMPACT -> neonShape(3.dp)
        DrawerVisualStyle.GLASS -> neonShape(13.dp)
        DrawerVisualStyle.CONSOLE -> neonShape(2.dp)
    }
    val panelWidth = when (style) {
        DrawerVisualStyle.COMPACT -> 0.66f
        DrawerVisualStyle.CONSOLE -> 0.90f
        else -> 0.78f
    }
    val rowHeight = when (style) {
        DrawerVisualStyle.COMPACT -> 11.dp
        DrawerVisualStyle.CONSOLE -> 18.dp
        else -> 15.dp
    }
    val rowColor = when (style) {
        DrawerVisualStyle.GLASS -> MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.42f)
        DrawerVisualStyle.CONSOLE -> MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.76f)
        else -> MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.82f)
    }
    Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.CenterStart) {
        Column(
            modifier = Modifier
                .fillMaxHeight()
                .fillMaxWidth(panelWidth)
                .clip(shape)
                .background(
                    if (style == DrawerVisualStyle.GLASS) {
                        MaterialTheme.colorScheme.surface.copy(alpha = 0.62f)
                    } else {
                        MaterialTheme.colorScheme.surface.copy(alpha = 0.92f)
                    }
                )
                .padding(if (style == DrawerVisualStyle.COMPACT) 5.dp else 7.dp),
            verticalArrangement = Arrangement.spacedBy(if (style == DrawerVisualStyle.COMPACT) 4.dp else 6.dp)
        ) {
            repeat(if (style == DrawerVisualStyle.COMPACT) 5 else 4) { index ->
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(rowHeight)
                        .clip(shape)
                        .background(if (index == 0) MaterialTheme.colorScheme.primary.copy(alpha = 0.30f) else rowColor)
                )
            }
        }
    }
}

@Composable
private fun MiniatureContentPanel(modifier: Modifier, color: Color) {
    Column(
        modifier = modifier
            .clip(neonShape(7.dp))
            .background(color)
            .padding(7.dp),
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Box(Modifier.fillMaxWidth(0.62f).height(8.dp).clip(neonShape(4.dp)).background(MaterialTheme.colorScheme.primary.copy(alpha = 0.34f)))
        repeat(3) {
            Box(Modifier.fillMaxWidth().height(7.dp).clip(neonShape(4.dp)).background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.10f)))
        }
    }
}

@Composable
private fun MiniatureVerticalTabs(
    modifier: Modifier,
    tabCount: Int,
    color: Color,
    labelled: Boolean = false
) {
    Column(
        modifier = modifier
            .clip(neonShape(7.dp))
            .background(MaterialTheme.colorScheme.surface.copy(alpha = 0.78f))
            .padding(4.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        repeat(tabCount.coerceAtMost(4)) { index ->
            Box(
                Modifier
                    .fillMaxWidth(if (labelled) 1f else 0.85f)
                    .height(if (labelled) 11.dp else 9.dp)
                    .clip(neonShape(4.dp))
                    .background(if (index == 0) color else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.09f))
            )
        }
    }
}

@Composable
private fun MiniatureHorizontalTabs(modifier: Modifier, tabCount: Int, color: Color) {
    Row(modifier = modifier, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        repeat(tabCount.coerceAtMost(5)) { index ->
            Box(
                Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .clip(neonShape(4.dp))
                    .background(if (index == 0) color else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.09f))
            )
        }
    }
}

@Composable
private fun gameMenuLayoutStyleLabel(style: GameMenuLayoutStyle): String = stringResource(
    when (style) {
        GameMenuLayoutStyle.SIDEBAR -> R.string.settings_game_menu_layout_sidebar
        GameMenuLayoutStyle.DASHBOARD -> R.string.settings_game_menu_layout_dashboard
        GameMenuLayoutStyle.COMMAND_CENTER -> R.string.settings_game_menu_layout_command_center
        GameMenuLayoutStyle.COMPACT -> R.string.settings_game_menu_layout_compact
    }
)

@Composable
private fun drawerVisualStyleLabel(style: DrawerVisualStyle): String = stringResource(
    when (style) {
        DrawerVisualStyle.CLASSIC -> R.string.settings_drawer_style_classic
        DrawerVisualStyle.COMPACT -> R.string.settings_drawer_style_compact
        DrawerVisualStyle.GLASS -> R.string.settings_drawer_style_glass
        DrawerVisualStyle.CONSOLE -> R.string.settings_drawer_style_console
    }
)

@Composable
private fun DrawerItemEditorRow(
    icon: ImageVector,
    title: String,
    visible: Boolean,
    required: Boolean,
    onVisibleChange: (Boolean) -> Unit
) {
    // With a remote the whole row is the switch.
    val rowSwitch = LocalTvUiEnvironment.current.enabled && !required
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .then(
                if (rowSwitch) {
                    Modifier.focusFrame(shape).toggleable(
                        value = visible,
                        interactionSource = null,
                        indication = null,
                        role = Role.Switch,
                        onValueChange = onVisibleChange
                    )
                } else {
                    Modifier
                }
            ),
        shape = shape,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.32f)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = if (rowSwitch) 13.dp else 9.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary,
                modifier = Modifier.size(22.dp)
            )
            Text(
                text = title,
                modifier = Modifier
                    .weight(1f)
                    .padding(start = 12.dp),
                style = MaterialTheme.typography.bodyLarge
            )
            if (required) {
                Icon(
                    imageVector = Icons.Rounded.Lock,
                    contentDescription = stringResource(R.string.settings_game_menu_required),
                    tint = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier
                        .padding(12.dp)
                        .size(20.dp)
                )
            } else {
                Switch(checked = visible, onCheckedChange = onVisibleChange.takeUnless { rowSwitch })
            }
        }
    }
}

private fun drawerItemIcon(item: DrawerItemId): ImageVector = when (item) {
    // The same icons as the drawer itself, so the list to customise it matches what it shows.
    DrawerItemId.LIBRARY -> Icons.Rounded.Home
    DrawerItemId.CATALOG_SEARCH -> Icons.Rounded.Search
    DrawerItemId.HUB -> Icons.Rounded.Newspaper
    DrawerItemId.ACHIEVEMENTS -> Icons.Rounded.Star
    DrawerItemId.PROFILE -> Icons.Rounded.Person
    DrawerItemId.PLAY_TIME -> Icons.Rounded.Timer
    DrawerItemId.LAUNCH_GAME -> Icons.Rounded.PlayArrow
    DrawerItemId.LAUNCH_BIOS -> Icons.Rounded.DeveloperBoard
    DrawerItemId.PS2_MODE -> Icons.Rounded.ViewCarousel
    DrawerItemId.GAME_SETTINGS -> Icons.Rounded.Tune
    DrawerItemId.DATA_TRANSFER -> Icons.Rounded.SwapVert
    DrawerItemId.RESET_SETTINGS -> Icons.Rounded.Restore
    DrawerItemId.MEMORY_CARDS -> Icons.Rounded.Memory
    DrawerItemId.SUPPORTED_FORMATS -> Icons.Rounded.Description
    DrawerItemId.TEXTURE_MANAGER -> Icons.Rounded.FolderZip
    DrawerItemId.CHEAT_MANAGER -> Icons.Rounded.Gamepad
    DrawerItemId.SAVE_STATES -> Icons.Rounded.Save
    DrawerItemId.APP_SETTINGS -> Icons.Rounded.Settings
    DrawerItemId.FEEDBACK -> Icons.Rounded.RateReview
    DrawerItemId.DISCORD -> Icons.Rounded.Forum
}

@Composable
private fun drawerItemLabel(item: DrawerItemId): String = when (item) {
    DrawerItemId.LIBRARY -> stringResource(R.string.shell_library)
    DrawerItemId.CATALOG_SEARCH -> stringResource(R.string.shell_catalog_search)
    DrawerItemId.HUB -> stringResource(R.string.hub_title)
    DrawerItemId.ACHIEVEMENTS -> stringResource(R.string.settings_achievements_tab)
    DrawerItemId.PROFILE -> stringResource(R.string.profile_title)
    DrawerItemId.PLAY_TIME -> stringResource(R.string.nav_play_time)
    DrawerItemId.LAUNCH_GAME -> stringResource(R.string.shell_launch_game)
    DrawerItemId.LAUNCH_BIOS -> stringResource(R.string.shell_launch_bios)
    DrawerItemId.PS2_MODE -> stringResource(R.string.shell_ps2_mode)
    DrawerItemId.GAME_SETTINGS -> stringResource(R.string.shell_game_settings_manager)
    DrawerItemId.DATA_TRANSFER -> stringResource(R.string.shell_data_transfer)
    DrawerItemId.RESET_SETTINGS -> stringResource(R.string.settings_reset_all_action)
    DrawerItemId.MEMORY_CARDS -> stringResource(R.string.shell_memory_cards)
    DrawerItemId.TEXTURE_MANAGER -> stringResource(R.string.shell_texture_manager)
    DrawerItemId.CHEAT_MANAGER -> stringResource(R.string.shell_cheat_manager)
    DrawerItemId.SAVE_STATES -> stringResource(R.string.shell_save_states)
    DrawerItemId.APP_SETTINGS -> stringResource(R.string.shell_app_settings)
    DrawerItemId.SUPPORTED_FORMATS -> stringResource(R.string.shell_supported_formats)
    DrawerItemId.FEEDBACK -> stringResource(R.string.feedback_title)
    DrawerItemId.DISCORD -> stringResource(R.string.discord_title)
}

@Composable
internal fun GameMenuEditorRow(
    icon: ImageVector,
    title: String,
    visible: Boolean,
    required: Boolean,
    canMoveUp: Boolean,
    canMoveDown: Boolean,
    onVisibleChange: (Boolean) -> Unit,
    onMoveUp: () -> Unit,
    onMoveDown: () -> Unit,
    switchEnabled: Boolean = true
) {
    Surface(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.32f)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(icon, null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(22.dp))
            Text(title, modifier = Modifier.weight(1f).padding(start = 12.dp), style = MaterialTheme.typography.bodyLarge)
            IconButton(onClick = onMoveUp, enabled = canMoveUp) { Icon(Icons.Rounded.KeyboardArrowUp, null) }
            IconButton(onClick = onMoveDown, enabled = canMoveDown) { Icon(Icons.Rounded.KeyboardArrowDown, null) }
            if (required) {
                Icon(Icons.Rounded.Lock, stringResource(R.string.settings_game_menu_required), modifier = Modifier.padding(12.dp).size(20.dp))
            } else {
                Switch(checked = visible, onCheckedChange = onVisibleChange, enabled = switchEnabled)
            }
        }
    }
}

@Composable
private fun GameMenuSectionRow(
    title: String,
    visible: Boolean,
    canMoveUp: Boolean,
    canMoveDown: Boolean,
    onVisibleChange: (Boolean) -> Unit,
    onMoveUp: () -> Unit,
    onMoveDown: () -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.32f)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(title, modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
            IconButton(onClick = onMoveUp, enabled = canMoveUp) {
                Icon(Icons.Rounded.KeyboardArrowUp, null)
            }
            IconButton(onClick = onMoveDown, enabled = canMoveDown) {
                Icon(Icons.Rounded.KeyboardArrowDown, null)
            }
            Switch(checked = visible, onCheckedChange = onVisibleChange)
        }
    }
}

@Composable
private fun gameMenuTabLabel(tab: GameMenuTabId): String = when (tab) {
    GameMenuTabId.SESSION -> stringResource(R.string.emulation_session_tab)
    GameMenuTabId.CONTROLS -> stringResource(R.string.settings_controls_tab)
    GameMenuTabId.EMULATION -> stringResource(R.string.settings_emulation_tab)
    GameMenuTabId.CHEATS -> stringResource(R.string.emulation_cheats_title)
    GameMenuTabId.SHADERS -> stringResource(R.string.emulation_shaders_tab)
    GameMenuTabId.DRIVERS -> stringResource(R.string.emulation_drivers_tab)
    GameMenuTabId.GRAPHICS -> stringResource(R.string.settings_graphics_tab)
    GameMenuTabId.FIXES -> stringResource(R.string.settings_fixes_tab)
    GameMenuTabId.ACHIEVEMENTS -> stringResource(R.string.emulation_achievements_tab)
}

private fun gameMenuTabIcon(tab: GameMenuTabId): ImageVector = when (tab) {
    GameMenuTabId.SESSION -> Icons.Rounded.MoreVert
    GameMenuTabId.CONTROLS -> Icons.Rounded.Gamepad
    GameMenuTabId.EMULATION -> Icons.Rounded.SettingsSuggest
    GameMenuTabId.CHEATS -> Icons.Rounded.AutoFixHigh
    GameMenuTabId.SHADERS -> Icons.Rounded.Gradient
    GameMenuTabId.DRIVERS -> Icons.Rounded.Memory
    GameMenuTabId.GRAPHICS -> Icons.Rounded.Wallpaper
    GameMenuTabId.FIXES -> Icons.Rounded.Star
    GameMenuTabId.ACHIEVEMENTS -> Icons.Rounded.EmojiEvents
}

@Composable
private fun gameMenuSectionLabel(section: GameMenuSectionId): String = when (section) {
    GameMenuSectionId.SAVE_STATES -> stringResource(R.string.settings_game_menu_section_save_states)
    GameMenuSectionId.AUTO_SAVE -> stringResource(R.string.settings_game_menu_section_auto_save)
    GameMenuSectionId.QUICK_ACTIONS -> stringResource(R.string.settings_game_menu_section_quick_actions)
    GameMenuSectionId.AUTOMATION -> stringResource(R.string.settings_game_menu_section_automation)
    GameMenuSectionId.GAME_PROFILE -> stringResource(R.string.settings_game_menu_section_game_profile)
    GameMenuSectionId.CONTROLS_GENERAL -> stringResource(R.string.settings_game_menu_section_controls_general)
    GameMenuSectionId.CONTROLS_TOUCH -> stringResource(R.string.settings_touch_controls_section)
    GameMenuSectionId.CONTROLS_GAMEPAD -> stringResource(R.string.settings_gamepad_controls_section)
    GameMenuSectionId.EMULATION_PERFORMANCE -> stringResource(R.string.emulation_performance_stats)
    GameMenuSectionId.EMULATION_SPEED -> stringResource(R.string.settings_speed_hacks)
    GameMenuSectionId.EMULATION_CHEATS -> stringResource(R.string.settings_enable_cheats)
    GameMenuSectionId.SHADERS_LIBRARY -> stringResource(R.string.settings_game_menu_section_shaders)
    GameMenuSectionId.DRIVERS_LIBRARY -> stringResource(R.string.settings_game_menu_section_drivers)
    GameMenuSectionId.GRAPHICS_DISPLAY -> stringResource(R.string.settings_game_menu_section_graphics_display)
    GameMenuSectionId.GRAPHICS_RENDERING -> stringResource(R.string.settings_rendering_section)
    GameMenuSectionId.GRAPHICS_SCREEN -> stringResource(R.string.emulation_screen_tab)
    GameMenuSectionId.FIXES_PATCHES -> stringResource(R.string.settings_patches_section)
    GameMenuSectionId.FIXES_HARDWARE -> stringResource(R.string.settings_hardware_fixes)
    GameMenuSectionId.FIXES_UPSCALING -> stringResource(R.string.settings_upscaling_fixes)
    GameMenuSectionId.ACHIEVEMENTS_PROGRESS -> stringResource(R.string.emulation_achievements_tab)
}

@Composable
internal fun ProSettingsTab(
    uiState: SettingsUiState,
    onPurchase: () -> Unit,
    onPurchaseTier: (ProPurchaseTier) -> Unit,
    onRestore: () -> Unit,
    onApplyCrimson: () -> Unit
) {
    var showSupportOptions by rememberSaveable { mutableStateOf(false) }
    val supportOffers = if (uiState.isProUnlocked && !uiState.isProPurchaseStatusVerified) {
        emptyList()
    } else {
        availableProSupportOffers(
            offers = uiState.proProducts,
            ownedProductIds = uiState.ownedProProductIds
        )
    }

    if (showSupportOptions) {
        ProSupportOptionsDialog(
            offers = supportOffers,
            purchaseInProgress = uiState.isProPurchaseInProgress,
            onPurchase = { tier ->
                showSupportOptions = false
                onPurchaseTier(tier)
            },
            onDismiss = { showSupportOptions = false }
        )
    }

    SettingsSection(title = stringResource(R.string.settings_pro_title)) {
        ProStatusCard(
            isUnlocked = uiState.isProUnlocked,
            price = when {
                uiState.isProUnlocked -> stringResource(R.string.settings_pro_purchased)
                uiState.proPrice != null -> uiState.proPrice
                uiState.isProProductLoading -> stringResource(R.string.pro_price_loading)
                else -> stringResource(R.string.pro_price_unavailable)
            },
            purchaseInProgress = uiState.isProPurchaseInProgress,
            onPurchase = onPurchase,
            onShowSupportOptions = if (supportOffers.isNotEmpty()) {
                { showSupportOptions = true }
            } else {
                null
            },
            onRestore = onRestore,
            onApplyCrimson = onApplyCrimson
        )
        Text(
            text = stringResource(R.string.settings_pro_included_title),
            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
            color = MaterialTheme.colorScheme.onSurface,
            modifier = Modifier
                .padding(horizontal = 16.dp)
                .padding(top = 4.dp)
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_crimson_title),
            description = stringResource(R.string.settings_pro_feature_crimson_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_theme_manager_title),
            description = stringResource(R.string.settings_pro_feature_theme_manager_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_controls_manager_title),
            description = stringResource(R.string.settings_pro_feature_controls_manager_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_icon_title),
            description = stringResource(R.string.settings_pro_feature_icon_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_profile_title),
            description = stringResource(R.string.settings_pro_feature_profile_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_stats_title),
            description = stringResource(R.string.settings_pro_feature_stats_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_card_title),
            description = stringResource(R.string.settings_pro_feature_card_desc),
            active = uiState.isProUnlocked
        )
        ProFeatureRow(
            title = stringResource(R.string.settings_pro_feature_support_title),
            description = stringResource(R.string.settings_pro_feature_support_desc),
            active = uiState.isProUnlocked
        )
    }
}

@Composable
private fun ProStatusCard(
    isUnlocked: Boolean,
    price: String,
    purchaseInProgress: Boolean,
    onPurchase: () -> Unit,
    onShowSupportOptions: (() -> Unit)?,
    onRestore: () -> Unit,
    onApplyCrimson: () -> Unit
) {
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp),
        shape = neonShape(20.dp),
        color = if (isUnlocked) {
            MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
        } else {
            MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.34f)
        },
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.68f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(44.dp)
                        .clip(neonShape(14.dp))
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.16f)),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Star,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(24.dp)
                    )
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = stringResource(
                            if (isUnlocked) R.string.settings_pro_unlocked_title
                            else R.string.settings_pro_locked_title
                        ),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Text(
                        text = stringResource(
                            if (isUnlocked) R.string.settings_pro_unlocked_body
                            else R.string.settings_pro_locked_body
                        ),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                ProMetaPill(
                    label = stringResource(R.string.settings_pro_status_label),
                    value = if (isUnlocked) stringResource(R.string.settings_pro_active) else stringResource(R.string.settings_pro_not_active),
                    modifier = Modifier.weight(1f)
                )
                ProMetaPill(
                    label = stringResource(
                        if (isUnlocked) R.string.settings_pro_purchase_label
                        else R.string.settings_pro_price_label
                    ),
                    value = price,
                    modifier = Modifier.weight(1f)
                )
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                if (isUnlocked) {
                    Button(
                        onClick = onApplyCrimson,
                        modifier = Modifier.fillMaxWidth(),
                        shape = neonShape(16.dp)
                    ) {
                        Text(
                            text = stringResource(R.string.settings_pro_apply_theme),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                } else {
                    OutlinedButton(
                        onClick = onRestore,
                        modifier = Modifier.weight(1f),
                        shape = neonShape(16.dp)
                    ) {
                        Text(
                            text = stringResource(R.string.settings_pro_restore),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    Button(
                        onClick = onPurchase,
                        enabled = !purchaseInProgress,
                        modifier = Modifier.weight(1f),
                        shape = neonShape(16.dp)
                    ) {
                        Text(
                            text = stringResource(
                                if (purchaseInProgress) R.string.pro_purchase_busy
                                else R.string.settings_pro_buy
                            ),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }
            if (onShowSupportOptions != null) {
                TextButton(
                    onClick = onShowSupportOptions,
                    enabled = !purchaseInProgress,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Star,
                        contentDescription = null,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(
                        text = stringResource(R.string.settings_pro_support_more),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
    }
}

@Composable
private fun ProMetaPill(
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier,
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.42f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.5f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp)
        ) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Text(
                text = value,
                style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}

@Composable
private fun ProFeatureRow(
    title: String,
    description: String,
    active: Boolean
) {
    Surface(
        modifier = Modifier
            .fillMaxWidth().settingsJumpAnchor(title)
            .padding(horizontal = 16.dp)
            .tvReadable(neonShape(18.dp)),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.24f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(36.dp)
                    .clip(neonShape(12.dp))
                    .background(
                        if (active) MaterialTheme.colorScheme.primary.copy(alpha = 0.16f)
                        else MaterialTheme.colorScheme.surface.copy(alpha = 0.7f)
                    ),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.Star,
                    contentDescription = null,
                    tint = if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.size(19.dp)
                )
            }
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.bodyLarge.copy(fontWeight = FontWeight.SemiBold),
                    color = MaterialTheme.colorScheme.onSurface
                )
                Text(
                    text = description,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
    }
}

@Composable
internal fun AboutNote(
    title: String,
    body: String,
    linkLabel: String? = null,
    linkUrl: String? = null
) {
    val context = LocalContext.current
    val uriHandler = LocalUriHandler.current
    // With a remote the whole card is the link.
    val tv = LocalTvUiEnvironment.current.enabled
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = ScreenHorizontalPadding, vertical = 4.dp)
            .then(
                if (tv && linkUrl != null) {
                    Modifier.focusFrame(shape).clickable(interactionSource = null, indication = null) { uriHandler.openUri(linkUrl) }
                } else {
                    Modifier.tvReadable(shape)
                }
            ),
        shape = shape,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.24f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyLarge.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface
            )
            Text(
                text = body,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            if (!linkLabel.isNullOrBlank() && !linkUrl.isNullOrBlank()) {
                Text(
                    text = linkLabel,
                    style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.Medium),
                    color = MaterialTheme.colorScheme.primary,
                    textDecoration = TextDecoration.Underline,
                    modifier = if (tv) Modifier else Modifier.focusText().clickable { openUriInChrome(context, linkUrl) }
                )
            }
        }
    }
}

private fun openUriInChrome(context: android.content.Context, url: String) {
    val uri = url.toUri()
    val chromeIntent = Intent(Intent.ACTION_VIEW, uri).apply {
        setPackage("com.android.chrome")
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    }
    val fallbackIntent = Intent(Intent.ACTION_VIEW, uri).apply {
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    }
    try {
        context.startActivity(chromeIntent)
    } catch (_: ActivityNotFoundException) {
        context.startActivity(fallbackIntent)
    }
}

@Composable
internal fun ThemeSelector(
    selected: ThemeMode,
    isProUnlocked: Boolean,
    customThemeLibrary: CustomThemeLibrary,
    themePackages: List<InstalledThemePackage>,
    activeThemePackageId: String?,
    onSelected: (ThemeMode) -> Unit,
    onThemePackageSelected: (InstalledThemePackage) -> Unit,
    onCustomThemeSelected: (String) -> Unit,
    onProLockedSelected: () -> Unit
) {
    val customThemes = customThemeLibrary.sanitized().themes
    val customThemeOptionStart = 100
    val neonThemeOptionValue = 50
    val packageOptionStart = 1000
    val supportedPackages = themePackages.filter { it.isSupported }
    val localeTag = LocalConfiguration.current.locales[0]?.language ?: "en"
    val defaultThemeName = stringResource(R.string.theme_manager_default_name)
    val options = buildList {
        add(0 to stringResource(R.string.settings_theme_system))
        add(1 to stringResource(R.string.settings_theme_light))
        add(2 to stringResource(R.string.settings_theme_dark))
        add(neonThemeOptionValue to stringResource(R.string.settings_theme_neon))
        add(
            3 to if (isProUnlocked) {
                stringResource(R.string.settings_theme_pro)
            } else {
                stringResource(R.string.settings_theme_pro_locked)
            }
        )
        customThemes.forEachIndexed { index, savedTheme ->
            val name = savedTheme.config.name
                .takeUnless { it == CustomThemeConfig.DEFAULT_NAME }
                ?: defaultThemeName
            add((customThemeOptionStart + index) to name)
        }
        supportedPackages.forEachIndexed { index, pkg ->
            val name = pkg.spec.displayName(localeTag)
            add((packageOptionStart + index) to if (pkg.spec.requiresPro && !isProUnlocked) "$name (Pro)" else name)
        }
    }
    val activeCustomThemeIndex = customThemes.indexOfFirst {
        it.id == customThemeLibrary.activeThemeId
    }

    ChoiceSection(
        title = stringResource(R.string.settings_theme),
        options = options,
        helpText = stringResource(R.string.help_app_theme),
        selectedValue = when (selected) {
            ThemeMode.SYSTEM -> 0
            ThemeMode.LIGHT -> 1
            ThemeMode.DARK -> 2
            ThemeMode.PRO -> 3
            ThemeMode.NEON -> neonThemeOptionValue
            ThemeMode.CUSTOM -> if (activeCustomThemeIndex >= 0) {
                customThemeOptionStart + activeCustomThemeIndex
            } else {
                -1
            }
            ThemeMode.PACKAGE -> supportedPackages.indexOfFirst { it.id == activeThemePackageId }
                .let { index -> if (index >= 0) packageOptionStart + index else -1 }
        },
        onResetToDefault = { onSelected(ThemeMode.SYSTEM) },
        onSelect = { value ->
            when (value) {
                1 -> onSelected(ThemeMode.LIGHT)
                2 -> onSelected(ThemeMode.DARK)
                neonThemeOptionValue -> onSelected(ThemeMode.NEON)
                3 -> if (isProUnlocked) onSelected(ThemeMode.PRO) else onProLockedSelected()
                in customThemeOptionStart until customThemeOptionStart + customThemes.size -> {
                    if (isProUnlocked) {
                        onCustomThemeSelected(customThemes[value - customThemeOptionStart].id)
                    } else {
                        onProLockedSelected()
                    }
                }
                in packageOptionStart until packageOptionStart + supportedPackages.size -> {
                    onThemePackageSelected(supportedPackages[value - packageOptionStart])
                }
                else -> onSelected(ThemeMode.SYSTEM)
            }
        }
    )
}

@Composable
private fun CustomControlsQuickSelector(
    library: CustomTouchControlLibrary,
    onEnabledChange: (controlId: String, enabled: Boolean) -> Unit
) {
    val controls = library.sanitized().controls
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = stringResource(R.string.touch_control_creator_library),
            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Medium),
            color = MaterialTheme.colorScheme.onSurface,
            modifier = Modifier.padding(horizontal = 16.dp)
        )
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(
                items = controls,
                key = { it.id }
            ) { control ->
                FilterChip(
                    shape = neonChipShape(),
                    selected = control.enabled,
                    onClick = { onEnabledChange(control.id, !control.enabled) },
                    colors = premiumFilterChipColors(),
                    label = {
                        Text(
                            text = control.name,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                )
            }
        }
    }
}

@Composable
internal fun SettingsSection(
    title: String,
    content: @Composable ColumnScope.() -> Unit
) {
    val neon = LocalNeonTheme.current
    Column(modifier = Modifier.settingsJumpAnchor(title, inset = 8.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text(
            text = if (neon) title.uppercase() else title,
            style = MaterialTheme.typography.titleLarge.copy(
                fontWeight = FontWeight.SemiBold,
                letterSpacing = if (neon) 1.2.sp else MaterialTheme.typography.titleLarge.letterSpacing
            ),
            color = if (neon) LocalThemeExtras.current.accent1 else MaterialTheme.colorScheme.onBackground,
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
        )
        if (neon) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = ScreenHorizontalPadding)
                    .height(1.dp)
                    .background(
                        Brush.horizontalGradient(
                            listOf(LocalThemeExtras.current.accent3, LocalThemeExtras.current.accent1, Color.Transparent)
                        )
                    )
            ) {
                Box(modifier = Modifier.fillMaxWidth())
            }
        }
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = ScreenHorizontalPadding),
            shape = neonShape(24.dp),
            color = MaterialTheme.colorScheme.surface,
            tonalElevation = 2.dp,
            border = if (neon) {
                BorderStroke(1.dp, LocalThemeExtras.current.accent1.copy(alpha = 0.14f))
            } else {
                null
            }
        ) {
            Column(
                modifier = Modifier.padding(vertical = 16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
                content = content
            )
        }
    }
}

@Composable
internal fun opcodeFamilyRowSummary(disabledFamilies: Int, disabledOpcodes: Int): String =
    if (disabledFamilies == 0 && disabledOpcodes == 0) {
        stringResource(R.string.opcode_families_row_none)
    } else {
        stringResource(R.string.opcode_families_row_summary, disabledFamilies, disabledOpcodes)
    }

@Composable
internal fun SettingsItem(
    icon: ImageVector,
    label: String,
    value: String,
    onClick: () -> Unit,
    helpText: String? = null,
    border: BorderStroke? = null,
    enabled: Boolean = true,
    progressVisible: Boolean = false,
    progress: Float? = null,
    progressLabel: String? = null,
    horizontalPadding: Dp = 16.dp
) {
    val debouncedClick = rememberDebouncedClick(onClick = onClick)
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val itemFocusRequester = remember { FocusRequester() }
    val helpFocusRequester = remember { FocusRequester() }
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = horizontalPadding)
            .settingsJumpAnchor(label)
            .neonCornerAccent(
                accent = neonAccentColor(label.hashCode().mod(3)),
                markSize = 9.dp
            )
            .then(
                if (tvUiEnabled && helpText != null) {
                    Modifier
                        .focusRequester(itemFocusRequester)
                        .focusProperties { right = helpFocusRequester }
                } else {
                    Modifier
                }
            ),
        shape = shape,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.3f),
        border = border,
        enabled = enabled,
        onClick = debouncedClick
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically
            ) {
                val iconShape = com.sbro.emucorex.ui.theme.style.themedIconContainerShape(neonShape(12.dp))
                Box(
                    modifier = Modifier
                        .size(38.dp)
                        .clip(iconShape ?: androidx.compose.ui.graphics.RectangleShape)
                        .then(
                            if (iconShape == null) {
                                Modifier
                            } else if (LocalNeonTheme.current) {
                                Modifier
                                    .background(if (enabled) MaterialTheme.colorScheme.background else MaterialTheme.colorScheme.background.copy(alpha = 0.6f))
                                    .border(
                                        1.dp,
                                        LocalThemeExtras.current.accent2.copy(alpha = if (enabled) 0.35f else 0.18f),
                                        neonShape(12.dp)
                                    )
                            } else {
                                Modifier.background(
                                    MaterialTheme.colorScheme.primary.copy(alpha = if (enabled) 0.1f else 0.05f)
                                )
                            }
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = icon,
                        contentDescription = null,
                        tint = if (LocalNeonTheme.current) {
                            LocalThemeExtras.current.accent2.copy(alpha = if (enabled) 1f else 0.5f)
                        } else {
                            MaterialTheme.colorScheme.primary.copy(alpha = if (enabled) 1f else 0.5f)
                        },
                        modifier = Modifier.size(20.dp)
                    )
                }
                Spacer(modifier = Modifier.width(14.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        TitleWithHelp(
                            text = label,
                            helpText = helpText,
                            focusRequester = helpFocusRequester,
                            returnFocusRequester = itemFocusRequester,
                            style = MaterialTheme.typography.bodyLarge,
                            color = MaterialTheme.colorScheme.onSurface.copy(alpha = if (enabled) 1f else 0.5f),
                            modifier = Modifier.weight(1f)
                        )
                    }
                    Text(
                        text = value,
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = if (enabled) 1f else 0.6f)
                    )
                }
            }
            if (progressVisible) {
                if (progress != null) {
                    LinearProgressIndicator(
                        progress = { progress.coerceIn(0f, 1f) },
                        modifier = Modifier.fillMaxWidth()
                    )
                } else {
                    LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                }
                progressLabel?.let { label ->
                    Text(
                        text = label,
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.fillMaxWidth(),
                        textAlign = TextAlign.End
                    )
                }
            }
        }
    }
}

@Composable
private fun CoverUrlExampleRow(
    label: String,
    onClick: () -> Unit,
    onLongClick: () -> Unit
) {
    val interactionSource = remember { MutableInteractionSource() }
    val shape = neonShape(14.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .focusFrame(shape)
            .combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = onClick,
                onLongClick = onLongClick
            ),
        shape = shape,
        border = cardOutline(),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.22f)
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp)
        )
    }
}

@Composable
internal fun GamepadBindingRow(
    title: String,
    value: String,
    autoLabel: String?,
    onBindClick: () -> Unit,
    onClearClick: (() -> Unit)?
) {
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = com.sbro.emucorex.ui.common.LocalSettingItemInset.current),
        shape = shape,
        border = cardOutline(),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.22f),
        onClick = onBindClick
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .clip(neonShape(12.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.1f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.Gamepad,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp)
                )
            }
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.bodyLarge,
                    color = MaterialTheme.colorScheme.onSurface
                )
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text(
                        text = value,
                        style = MaterialTheme.typography.bodySmall.copy(fontWeight = FontWeight.SemiBold),
                        color = MaterialTheme.colorScheme.primary
                    )
                    autoLabel?.let {
                        Text(
                            text = it,
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }
            onClearClick?.let {
                TextButton(onClick = it) {
                    Text(stringResource(R.string.settings_gamepad_mapping_clear))
                }
            }
        }
    }
}

@Composable
internal fun ToggleItem(
    icon: ImageVector,
    title: String,
    subtitle: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null,
    enabled: Boolean = true
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val itemFocusRequester = remember { FocusRequester() }
    val helpFocusRequester = remember { FocusRequester() }
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = com.sbro.emucorex.ui.common.LocalSettingItemInset.current)
            .settingsJumpAnchor(title)
            .then(
                if (tvUiEnabled && helpText != null) {
                    Modifier
                        .focusRequester(itemFocusRequester)
                        .focusProperties { right = helpFocusRequester }
                } else {
                    Modifier
                }
            )
            .focusFrame(shape)
            .combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                enabled = enabled,
                onClick = {
                    UiSoundManager.onUiInteraction()
                    onCheckedChange(!checked)
                },
                onLongClick = onResetToDefault?.let {
                    {
                        it()
                        Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                    }
                }
        ),
        shape = shape,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.22f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f))
    ) {
        Row(
            modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .clip(neonShape(12.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.1f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp)
                )
            }
            Spacer(modifier = Modifier.width(14.dp))
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(end = 16.dp)
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    TitleWithHelp(
                        text = title,
                        helpText = helpText,
                        focusRequester = helpFocusRequester,
                        returnFocusRequester = itemFocusRequester,
                        onResetToDefault = onResetToDefault,
                        style = MaterialTheme.typography.bodyLarge,
                        color = MaterialTheme.colorScheme.onSurface,
                        modifier = Modifier.weight(1f)
                    )
                }
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Switch(
                checked = checked,
                onCheckedChange = null,
                enabled = enabled,
                modifier = Modifier.padding(end = 2.dp)
            )
        }
    }
}

@Composable
internal fun ActionItem(
    icon: ImageVector,
    title: String,
    subtitle: String,
    actionIcon: ImageVector,
    actionLabel: String,
    onClick: () -> Unit,
    helpText: String? = null,
    enabled: Boolean = true
) {
    val interactionSource = remember { MutableInteractionSource() }
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val itemFocusRequester = remember { FocusRequester() }
    val helpFocusRequester = remember { FocusRequester() }
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = com.sbro.emucorex.ui.common.LocalSettingItemInset.current)
            .settingsJumpAnchor(title)
            .then(
                if (tvUiEnabled && helpText != null) {
                    Modifier
                        .focusRequester(itemFocusRequester)
                        .focusProperties { right = helpFocusRequester }
                } else {
                    Modifier
                }
            )
            .focusFrame(shape)
            .combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                enabled = enabled,
                onClick = onClick
            ),
        shape = shape,
        border = cardOutline(),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.22f)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .clip(neonShape(12.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.1f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp)
                )
            }
            Spacer(modifier = Modifier.width(14.dp))
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(end = 12.dp)
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    TitleWithHelp(
                        text = title,
                        helpText = helpText,
                        focusRequester = helpFocusRequester,
                        returnFocusRequester = itemFocusRequester,
                        style = MaterialTheme.typography.bodyLarge,
                        color = MaterialTheme.colorScheme.onSurface,
                        modifier = Modifier.weight(1f)
                    )
                }
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            TextButton(
                onClick = onClick,
                enabled = enabled
            ) {
                Icon(
                    imageVector = actionIcon,
                    contentDescription = null,
                    modifier = Modifier.size(18.dp)
                )
                Spacer(modifier = Modifier.width(6.dp))
                Text(actionLabel)
            }
        }
    }
}

@Composable
internal fun SliderItem(
    icon: ImageVector,
    title: String,
    subtitle: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    steps: Int,
    onValueChange: (Float) -> Unit,
    valueLabel: ((Float) -> String)? = null,
    onValueChangeLive: ((Float) -> Unit)? = null,
    onValueChangeFinished: ((Float) -> Unit)? = null,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    var sliderValue by remember { mutableFloatStateOf(value) }
    val sliderFocus = remember { SliderFocus() }
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)

    LaunchedEffect(value) {
        sliderValue = value
    }

    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = com.sbro.emucorex.ui.common.LocalSettingItemInset.current)
            .settingsJumpAnchor(title)
            .sliderCardFocus(sliderFocus)
            .focusFrame(neonShape(18.dp))
            .combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = {},
                onLongClick = onResetToDefault?.let {
                    {
                        it()
                        Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                    }
                }
            ),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.22f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f))
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp)
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(
                    modifier = Modifier
                        .size(38.dp)
                        .clip(neonShape(12.dp))
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.1f)),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = icon,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(20.dp)
                    )
                }
                Spacer(modifier = Modifier.width(14.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        TitleWithHelp(
                            text = title,
                            helpText = helpText,
                            onResetToDefault = onResetToDefault,
                            style = MaterialTheme.typography.bodyLarge,
                            color = MaterialTheme.colorScheme.onSurface,
                            modifier = Modifier.weight(1f).sliderHelp(sliderFocus)
                        )
                    }
                    Text(
                        text = valueLabel?.invoke(sliderValue) ?: subtitle,
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.primary,
                        fontWeight = FontWeight.Medium
                    )
                }
            }
            SyncedSlider(
                value = sliderValue,
                onValueChange = {
                    sliderValue = it
                    onValueChangeLive?.invoke(it)
                },
                onValueChangeFinished = {
                    onValueChange(sliderValue)
                    onValueChangeFinished?.invoke(sliderValue)
                },
                valueRange = range,
                steps = steps,
                colors = SliderDefaults.colors(
                    thumbColor = MaterialTheme.colorScheme.primary,
                    activeTrackColor = MaterialTheme.colorScheme.primary
                ),
                modifier = Modifier.padding(top = 4.dp)
            )
        }
    }
}

@Composable
internal fun ShaderPackDownloadItem(
    installed: Boolean,
    busy: Boolean,
    progress: ShaderPackInstallProgress?,
    onClick: () -> Unit
) {
    SettingsItem(
        icon = if (installed) {
            Icons.Rounded.CheckCircle
        } else {
            Icons.Rounded.SystemUpdateAlt
        },
        label = stringResource(R.string.settings_shader_pack_download),
        value = when {
            busy &&
                progress?.stage == ShaderPackInstallStage.DOWNLOADING ->
                stringResource(R.string.texture_download_status_downloading)
            busy -> stringResource(R.string.settings_shader_pack_working)
            installed -> stringResource(R.string.settings_shader_pack_installed)
            else -> stringResource(R.string.settings_shader_pack_download_desc)
        },
        onClick = onClick,
        enabled = !busy,
        progressVisible = busy,
        progress = progress?.fraction,
        progressLabel = progress
            ?.takeIf { it.stage == ShaderPackInstallStage.DOWNLOADING && it.downloadedBytes > 0L }
            ?.let { current ->
                val downloaded = formatDownloadBytes(current.downloadedBytes)
                if (current.totalBytes > 0L) {
                    val percent = ((current.fraction ?: 0f) * 100f).roundToInt()
                    val status = stringResource(R.string.content_downloading_percent, percent)
                    "$status · $downloaded / ${formatDownloadBytes(current.totalBytes)}"
                } else downloaded
            }
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun ShaderPresetSelector(
    title: String,
    presets: List<RetroArchShaderPreset>,
    selectedPath: String,
    onSelect: (String) -> Unit,
    helpText: String,
    leadingOptions: List<Pair<String, String>> = emptyList(),
    cardHorizontalPadding: Dp = 16.dp,
    onRemove: (suspend (Set<String>) -> Boolean)? = null
) {
    var showDialog by rememberSaveable { mutableStateOf(false) }
    var searchExpanded by rememberSaveable { mutableStateOf(false) }
    var query by rememberSaveable { mutableStateOf("") }
    var expandedCategoryKey by rememberSaveable { mutableStateOf<String?>(null) }
    var manageMode by remember { mutableStateOf(false) }
    var removalSelection by remember { mutableStateOf(emptySet<String>()) }
    var confirmRemoval by remember { mutableStateOf(false) }
    var removing by remember { mutableStateOf(false) }
    val removalScope = rememberCoroutineScope()
    val context = LocalContext.current
    val removalFailed = stringResource(R.string.settings_shader_presets_remove_failed)
    val removablePaths = remember(presets) { presets.map { it.absolutePath }.toSet() }
    LaunchedEffect(removablePaths) { removalSelection = removalSelection.intersect(removablePaths) }
    val categoryListState = rememberLazyListState()
    val noneLabel = stringResource(R.string.settings_shader_preset_none)
    val selectedLabel = leadingOptions.firstOrNull { (path, _) -> path == selectedPath }?.second
        ?: presets
            .firstOrNull { it.absolutePath == selectedPath }
            ?.label
            ?.substringAfterLast('/')
        ?: noneLabel

    SettingsItem(
        icon = Icons.Rounded.AutoFixHigh,
        label = title,
        value = selectedLabel,
        onClick = {
            query = ""
            searchExpanded = false
            expandedCategoryKey = null
            manageMode = false
            removalSelection = emptySet()
            showDialog = true
        },
        helpText = helpText,
        horizontalPadding = cardHorizontalPadding
    )

    if (showDialog) {
        val generalLabel = stringResource(R.string.settings_general_tab)
        val groups = remember(presets, noneLabel, generalLabel, leadingOptions, query) {
            buildShaderPresetDialogGroups(
                presets = presets,
                leadingOptions = leadingOptions,
                noneLabel = noneLabel,
                generalLabel = generalLabel,
                query = query
            )
        }
        val searchFocusRequester = remember { FocusRequester() }
        val keyboardController = LocalSoftwareKeyboardController.current

        LaunchedEffect(searchExpanded) {
            if (searchExpanded) searchFocusRequester.requestFocus()
        }

        LaunchedEffect(query) {
            expandedCategoryKey = null
        }

        Dialog(
            onDismissRequest = { if (!removing) showDialog = false },
            properties = DialogProperties(
                usePlatformDefaultWidth = false,
                decorFitsSystemWindows = false
            )
        ) {
            BoxWithConstraints(
                modifier = Modifier
                    .fillMaxSize()
                    .dialogCutoutPadding()
                    .imePadding()
                    .padding(start = 12.dp, top = 10.dp, end = 12.dp, bottom = 8.dp),
                contentAlignment = Alignment.Center
            ) {
                val isLandscape = maxWidth > maxHeight
                Surface(
                    modifier = Modifier
                        .fillMaxWidth(if (isLandscape) 0.82f else 0.94f)
                        .widthIn(max = if (isLandscape) 960.dp else 720.dp)
                        .fillMaxHeight(if (isLandscape) 0.94f else 0.86f),
                    shape = neonShape(30.dp),
                    color = MaterialTheme.colorScheme.surface,
                    border = BorderStroke(
                        1.dp,
                        MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f)
                    )
                ) {
                    Column(modifier = Modifier.fillMaxSize().tvDialogContent()) {
                        Row(
                            modifier = Modifier.padding(horizontal = 22.dp, vertical = 18.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(14.dp)
                        ) {
                            Surface(
                                modifier = Modifier.size(if (isLandscape) 50.dp else 56.dp),
                                shape = neonShape(18.dp),
                                color = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.78f)
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(
                                        imageVector = Icons.Rounded.AutoFixHigh,
                                        contentDescription = null,
                                        tint = MaterialTheme.colorScheme.primary,
                                        modifier = Modifier.size(if (isLandscape) 27.dp else 30.dp)
                                    )
                                }
                            }
                            Column(
                                modifier = Modifier.weight(1f),
                                verticalArrangement = Arrangement.spacedBy(2.dp)
                            ) {
                                Text(
                                    text = stringResource(R.string.settings_retroarch_shaders),
                                    style = MaterialTheme.typography.titleSmall,
                                    fontWeight = FontWeight.SemiBold,
                                    color = MaterialTheme.colorScheme.primary
                                )
                                Text(
                                    text = title,
                                    style = MaterialTheme.typography.headlineSmall,
                                    fontWeight = FontWeight.Bold,
                                    color = MaterialTheme.colorScheme.onSurface
                                )
                            }
                            IconButton(
                                onClick = {
                                    searchExpanded = !searchExpanded
                                    if (!searchExpanded) {
                                        query = ""
                                        keyboardController?.hide()
                                    }
                                }
                            ) {
                                Icon(
                                    imageVector = Icons.Rounded.Search,
                                    contentDescription = stringResource(R.string.settings_search),
                                    tint = if (searchExpanded) {
                                        MaterialTheme.colorScheme.primary
                                    } else {
                                        MaterialTheme.colorScheme.onSurfaceVariant
                                    }
                                )
                            }
                        }

                        HorizontalDivider(
                            color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f)
                        )

                        AnimatedVisibility(
                            visible = searchExpanded,
                            enter = expandVertically(expandFrom = Alignment.Top) + fadeIn(),
                            exit = shrinkVertically(shrinkTowards = Alignment.Top) + fadeOut()
                        ) {
                            OutlinedTextField(
                                value = query,
                                onValueChange = { query = it },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(
                                        start = 22.dp,
                                        top = 6.dp,
                                        end = 22.dp,
                                        bottom = 4.dp
                                    )
                                    .focusRequester(searchFocusRequester)
                                    .skipGamepadTextFieldFocus(),
                                label = { Text(title) },
                                singleLine = true,
                                leadingIcon = {
                                    Icon(imageVector = Icons.Rounded.Search, contentDescription = null)
                                },
                                trailingIcon = {
                                    IconButton(
                                        onClick = {
                                            query = ""
                                            searchExpanded = false
                                            keyboardController?.hide()
                                        }
                                    ) {
                                        Icon(
                                            imageVector = Icons.Rounded.Close,
                                            contentDescription = stringResource(R.string.home_search_clear)
                                        )
                                    }
                                },
                                shape = neonShape(18.dp)
                            )
                        }

                        if (groups.isEmpty()) {
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .weight(1f),
                                contentAlignment = Alignment.Center
                            ) {
                                Text(
                                    text = stringResource(R.string.home_empty_search_title),
                                    textAlign = TextAlign.Center,
                                    style = MaterialTheme.typography.bodyLarge,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant
                                )
                            }
                        } else {
                            AnimatedContent(
                                targetState = expandedCategoryKey,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .weight(1f),
                                label = "shader-preset-category"
                            ) { categoryKey ->
                                val expandedGroup = groups.firstOrNull { it.key == categoryKey }
                                if (expandedGroup == null) {
                                    ShaderPresetCategoryList(
                                        groups = groups,
                                        selectedPath = selectedPath,
                                        listState = categoryListState,
                                        onOpenCategory = { expandedCategoryKey = it }
                                    )
                                } else {
                                    ShaderPresetCategoryOptions(
                                        group = expandedGroup,
                                        selectedPath = selectedPath,
                                        onCloseCategory = { expandedCategoryKey = null },
                                        removalSelection = if (manageMode) removalSelection else null,
                                        removablePaths = removablePaths,
                                        onSelect = { path ->
                                            if (manageMode) {
                                                if (path in removablePaths && !removing) {
                                                    removalSelection = if (path in removalSelection) removalSelection - path else removalSelection + path
                                                }
                                            } else {
                                                onSelect(path)
                                                showDialog = false
                                            }
                                        }
                                    )
                                }
                            }
                        }

                        HorizontalDivider(
                            color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f)
                        )
                        FlowRow(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 14.dp, vertical = 8.dp),
                            horizontalArrangement = Arrangement.End
                        ) {
                            if (onRemove != null) {
                                TextButton(enabled = !removing, onClick = {
                                    manageMode = !manageMode
                                    removalSelection = emptySet()
                                }) { Text(stringResource(R.string.settings_shader_presets_manage)) }
                                if (manageMode) {
                                    TextButton(enabled = removalSelection.isNotEmpty() && !removing,
                                        onClick = { confirmRemoval = true }) { Text(stringResource(R.string.delete)) }
                                }
                            }
                            TextButton(enabled = !removing, onClick = { showDialog = false }) {
                                Text(stringResource(R.string.close))
                            }
                        }
                    }
                }
            }
        }
    }
    if (confirmRemoval) {
        AlertDialog(
            onDismissRequest = { confirmRemoval = false },
            title = { Text(stringResource(R.string.settings_shader_presets_remove_title)) },
            text = { Text(stringResource(R.string.settings_shader_presets_remove_body, removalSelection.size)) },
            confirmButton = {
                TextButton(onClick = {
                    val paths = removalSelection.intersect(removablePaths)
                    confirmRemoval = false
                    removing = true
                    removalScope.launch {
                        try {
                            if (paths.isNotEmpty() && onRemove?.invoke(paths) == true) {
                                removalSelection = emptySet()
                            } else Toast.makeText(context, removalFailed, Toast.LENGTH_SHORT).show()
                        } catch (error: kotlinx.coroutines.CancellationException) {
                            throw error
                        } catch (_: Exception) {
                            Toast.makeText(context, removalFailed, Toast.LENGTH_SHORT).show()
                        } finally { removing = false }
                    }
                }) { Text(stringResource(R.string.delete)) }
            },
            dismissButton = { TextButton(onClick = { confirmRemoval = false }) { Text(stringResource(R.string.cancel)) } }
        )
    }

}

internal data class ShaderPresetDialogGroup(
    val key: String,
    val title: String,
    val options: List<Pair<String, String>>,
    val stripsCategoryPrefix: Boolean
)

private const val SHADER_PRESET_GENERAL_GROUP_KEY = "__shader_preset_general__"

internal fun buildShaderPresetDialogGroups(
    presets: List<RetroArchShaderPreset>,
    leadingOptions: List<Pair<String, String>>,
    noneLabel: String,
    generalLabel: String,
    query: String
): List<ShaderPresetDialogGroup> {
    val rootPresets = presets
        .filterNot { '/' in it.label }
        .map { it.absolutePath to it.label }
    val generalGroup = ShaderPresetDialogGroup(
        key = SHADER_PRESET_GENERAL_GROUP_KEY,
        title = generalLabel,
        options = leadingOptions + listOf("" to noneLabel) + rootPresets,
        stripsCategoryPrefix = false
    )
    val presetGroups = presets
        .filter { '/' in it.label }
        .groupBy { it.label.substringBefore('/') }
        .map { (category, categoryPresets) ->
            ShaderPresetDialogGroup(
                key = category,
                title = shaderPresetCategoryTitle(category),
                options = categoryPresets
                    .sortedBy { it.label.lowercase() }
                    .map { it.absolutePath to it.label },
                stripsCategoryPrefix = true
            )
        }
        .sortedBy { it.title.lowercase() }

    val normalizedQuery = query.trim()
    return (listOf(generalGroup) + presetGroups).mapNotNull { group ->
        if (normalizedQuery.isEmpty() || group.title.contains(normalizedQuery, ignoreCase = true)) {
            group
        } else {
            group.copy(
                options = group.options.filter { (_, label) ->
                    label.contains(normalizedQuery, ignoreCase = true)
                }
            ).takeIf { it.options.isNotEmpty() }
        }
    }
}

internal fun shaderPresetCategoryTitle(category: String): String {
    return category
        .replace('-', ' ')
        .replace('_', ' ')
        .split(' ')
        .filter(String::isNotBlank)
        .joinToString(" ") { word ->
            when (word.lowercase()) {
                "crt", "gba", "gb", "lcd", "nes", "ntsc", "pal", "snes", "vhs" -> word.uppercase()
                else -> word.replaceFirstChar { it.titlecase() }
            }
        }
}

@Composable
private fun ShaderPresetCategoryList(
    groups: List<ShaderPresetDialogGroup>,
    selectedPath: String,
    listState: LazyListState,
    onOpenCategory: (String) -> Unit
) {
    FadingLazyColumn(
        state = listState,
        modifier = Modifier
            .fillMaxSize()
            .tvFocusGroup(),
        verticalArrangement = Arrangement.spacedBy(8.dp),
        contentPadding = PaddingValues(start = 22.dp, end = 22.dp, bottom = 10.dp)
    ) {
        items(items = groups, key = ShaderPresetDialogGroup::key) { group ->
            ShaderPresetCategoryCard(
                group = group,
                selected = group.options.any { (path, _) -> path == selectedPath },
                onClick = { onOpenCategory(group.key) }
            )
        }
    }
}

@Composable
private fun ShaderPresetCategoryOptions(
    group: ShaderPresetDialogGroup,
    selectedPath: String,
    onCloseCategory: () -> Unit,
    onSelect: (String) -> Unit,
    removalSelection: Set<String>? = null,
    removablePaths: Set<String> = emptySet()
) {
    val listState = rememberLazyListState()
    LaunchedEffect(group.key, selectedPath) {
        val selectedIndex = group.options.indexOfFirst { (path, _) -> path == selectedPath }
        if (selectedIndex >= 0) listState.scrollToItem(selectedIndex)
    }
    Column(
        modifier = Modifier.fillMaxSize(),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        ShaderPresetCategoryCard(
            group = group,
            selected = group.options.any { (path, _) -> path == selectedPath },
            expanded = true,
            onClick = onCloseCategory,
            modifier = Modifier.padding(horizontal = 22.dp)
        )
        FadingLazyColumn(
            state = listState,
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f)
                .tvFocusGroup(),
            verticalArrangement = Arrangement.spacedBy(8.dp),
            contentPadding = PaddingValues(start = 22.dp, end = 22.dp, bottom = 10.dp)
        ) {
            items(
                items = group.options,
                key = { (path, _) -> path.ifEmpty { "shader-preset-none" } }
            ) { (path, label) ->
                ShaderPresetDialogOption(
                    label = if (group.stripsCategoryPrefix) label.substringAfter('/') else label,
                    selected = path == selectedPath,
                    managementChecked = removalSelection?.let { path in it },
                    enabled = removalSelection == null || path in removablePaths,
                    onClick = { onSelect(path) }
                )
            }
        }
    }
}

@Composable
private fun ShaderPresetCategoryCard(
    group: ShaderPresetDialogGroup,
    selected: Boolean,
    expanded: Boolean = false,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    val shape = neonShape(18.dp)
    Surface(
        onClick = onClick,
        modifier = modifier
            .fillMaxWidth(),
        shape = shape,
        color = if (selected) {
            MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.34f)
        } else {
            MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f)
        },
        border = BorderStroke(
            1.dp,
            if (selected) {
                MaterialTheme.colorScheme.primary.copy(alpha = 0.58f)
            } else {
                MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f)
            }
        )
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Icon(
                imageVector = Icons.Rounded.FolderOpen,
                contentDescription = null,
                tint = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant
            )
            Text(
                text = group.title,
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.SemiBold,
                color = MaterialTheme.colorScheme.onSurface
            )
            Surface(
                shape = neonShape(999.dp),
                color = MaterialTheme.colorScheme.surface.copy(alpha = 0.72f),
                border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f))
            ) {
                Text(
                    text = group.options.size.toString(),
                    modifier = Modifier.padding(horizontal = 9.dp, vertical = 3.dp),
                    style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Icon(
                imageVector = if (expanded) Icons.Rounded.KeyboardArrowUp else Icons.Rounded.KeyboardArrowDown,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        }
    }
}

@Composable
private fun ShaderPresetDialogOption(
    label: String,
    selected: Boolean,
    onClick: () -> Unit,
    managementChecked: Boolean? = null,
    enabled: Boolean = true
) {
    val shape = neonShape(16.dp)
    Surface(
        onClick = onClick,
        enabled = enabled,
        modifier = Modifier
            .fillMaxWidth(),
        shape = shape,
        color = if (selected) {
            MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.42f)
        } else {
            MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f)
        },
        border = BorderStroke(
            1.dp,
            if (selected) {
                MaterialTheme.colorScheme.primary.copy(alpha = 0.62f)
            } else {
                MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f)
            }
        )
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = label,
                modifier = Modifier.weight(1f),
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurface
            )
            if (managementChecked != null) {
                Checkbox(checked = managementChecked, onCheckedChange = null, enabled = enabled)
            } else if (selected) {
                Icon(
                    imageVector = Icons.Rounded.CheckCircle,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(22.dp)
                )
            }
        }
    }
}

@Composable
private fun SideArtworkPicker(
    title: String,
    options: List<Pair<Int, String>>,
    selectedValue: Int,
    revision: Int,
    onSelect: (Int) -> Unit,
    helpText: String
) {
    NameAndChoices(8.dp) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            TitleWithHelp(
                text = title,
                helpText = helpText,
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Medium),
                color = MaterialTheme.colorScheme.onSurface
            )
        }
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            items(options, key = { it.first }) { (value, label) ->
                val artwork = EmulationSideArtwork.fromPreference(value)
                val selected = selectedValue == value
                Surface(
                    onClick = { onSelect(value) },
                    modifier = Modifier
                        .tvChosen(selected)
                        .width(156.dp)
                        .aspectRatio(16f / 9f),
                    shape = neonShape(14.dp),
                    color = Color.Black,
                    border = BorderStroke(
                        if (selected) 2.dp else 1.dp,
                        if (selected) MaterialTheme.colorScheme.primary
                        else MaterialTheme.colorScheme.outlineVariant
                    )
                ) {
                    Box(modifier = Modifier.fillMaxSize()) {
                        EmulationSideArtworkThumbnail(
                            artwork = artwork,
                            revision = revision,
                            modifier = Modifier.fillMaxSize()
                        )
                        Box(
                            modifier = Modifier
                                .fillMaxSize()
                                .background(
                                    Brush.verticalGradient(
                                        0.42f to Color.Transparent,
                                        1f to Color.Black.copy(alpha = 0.86f)
                                    )
                                )
                        )
                        Text(
                            text = label,
                            modifier = Modifier
                                .align(Alignment.BottomStart)
                                .padding(horizontal = 10.dp, vertical = 8.dp),
                            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.Bold),
                            color = Color.White,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }
        }
    }
}

@Composable
internal fun ChoiceSection(
    title: String,
    options: List<Pair<Int, String>>,
    selectedValue: Int,
    onSelect: (Int) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    NameAndChoices(8.dp, Modifier.settingsJumpAnchor(title, inset = 8.dp)) {
        Row(
            modifier = Modifier
                .padding(horizontal = 16.dp)
                .nameFocus(helpText)
                .combinedClickable(
                    interactionSource = interactionSource,
                    indication = null,
                    onClick = {},
                    onLongClick = onResetToDefault?.let {
                        {
                            it()
                            Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                        }
                    }
                ),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            TitleWithHelp(
                text = title,
                helpText = helpText,
                onResetToDefault = onResetToDefault,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Medium),
                color = MaterialTheme.colorScheme.onSurface,
                modifier = Modifier.weight(1f)
            )
        }
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(options) { (value, label) ->
                FilterChip(
                    shape = neonChipShape(),
                    selected = selectedValue == value,
                    onClick = { onSelect(value) },
                    colors = premiumFilterChipColors(),
                    label = { Text(text = label) }
                )
            }
        }
    }
}

@Composable
internal fun BitmaskChoiceSection(
    title: String,
    options: List<Pair<Int, String>>,
    selectedMask: Int,
    onToggle: (Int) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    NameAndChoices(8.dp) {
        Row(
            modifier = Modifier
                .padding(horizontal = 16.dp)
                .nameFocus(helpText)
                .combinedClickable(
                    interactionSource = interactionSource,
                    indication = null,
                    onClick = {},
                    onLongClick = onResetToDefault?.let {
                        {
                            it()
                            Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                        }
                    }
                ),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            TitleWithHelp(
                text = title,
                helpText = helpText,
                onResetToDefault = onResetToDefault,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Medium),
                color = MaterialTheme.colorScheme.onSurface,
                modifier = Modifier.weight(1f)
            )
        }
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(options) { (metric, label) ->
                FilterChip(
                    shape = neonChipShape(),
                    selected = PerformanceOverlayMetrics.isEnabled(selectedMask, metric),
                    onClick = { onToggle(metric) },
                    colors = premiumFilterChipColors(),
                    label = { Text(text = label) }
                )
            }
        }
    }
}

@Composable
internal fun SettingsInlineNote(text: String) {
    Text(
        text = text,
        style = MaterialTheme.typography.bodySmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = Modifier.padding(horizontal = 16.dp)
    )
}

/** Every readback mode the core accepts, for the global and the per-game lists alike. */
internal val HW_DOWNLOAD_MODE_LABELS: List<Pair<Int, Int>> = listOf(
    0 to R.string.settings_hw_download_mode_accurate,
    1 to R.string.settings_hw_download_mode_force_full,
    2 to R.string.settings_hw_download_mode_no_readbacks,
    3 to R.string.settings_hw_download_mode_unsynchronized,
    4 to R.string.settings_hw_download_mode_disabled,
    5 to R.string.settings_hw_download_mode_asynchronous
)

@Composable
internal fun hwDownloadModeOptions(): List<Pair<Int, String>> =
    HW_DOWNLOAD_MODE_LABELS.map { (mode, label) -> mode to stringResource(label) }

@Composable
internal fun touchHapticsPresetOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.TOUCH_HAPTICS_PRESET_SOFT to stringResource(R.string.settings_touch_haptics_preset_soft),
    AppPreferences.TOUCH_HAPTICS_PRESET_BALANCED to stringResource(R.string.settings_touch_haptics_preset_balanced),
    AppPreferences.TOUCH_HAPTICS_PRESET_CRISP to stringResource(R.string.settings_touch_haptics_preset_crisp),
    AppPreferences.TOUCH_HAPTICS_PRESET_STRONG to stringResource(R.string.settings_touch_haptics_preset_strong)
)

@Composable
internal fun usbDeviceOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.USB_DEVICE_NONE to stringResource(R.string.settings_usb_none),
    AppPreferences.USB_DEVICE_GUNCON2 to stringResource(R.string.settings_usb_guncon2)
)

@Composable
internal fun lightGunAimOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.LIGHT_GUN_AIM_GYRO to stringResource(R.string.settings_light_gun_aim_gyro),
    AppPreferences.LIGHT_GUN_AIM_LEFT_STICK to stringResource(R.string.settings_stick_toggle_left),
    AppPreferences.LIGHT_GUN_AIM_RIGHT_STICK to stringResource(R.string.settings_stick_toggle_right)
)

@Composable
internal fun gyroStickOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.GYRO_STICK_RIGHT to stringResource(R.string.settings_stick_toggle_right),
    AppPreferences.GYRO_STICK_LEFT to stringResource(R.string.settings_stick_toggle_left)
)

@Composable
internal fun gyroModeOptions(
    stickTarget: Int = AppPreferences.DEFAULT_GYRO_STICK_TARGET
): List<Pair<Int, String>> = listOf(
    AppPreferences.GYRO_MODE_OFF to stringResource(R.string.settings_gyro_off),
    AppPreferences.GYRO_MODE_AIM to stringResource(
        if (stickTarget == AppPreferences.GYRO_STICK_LEFT) {
            R.string.settings_gyro_aim_left
        } else {
            R.string.settings_gyro_aim
        }
    ),
    AppPreferences.GYRO_MODE_STEERING to stringResource(R.string.settings_gyro_steering),
    AppPreferences.GYRO_MODE_LIGHT_GUN to stringResource(R.string.settings_gyro_mode_light_gun)
)

@Composable
internal fun audioBackendOptions(): List<Pair<Int, String>> = listOf(
    AudioDefaults.BACKEND_AAUDIO to stringResource(R.string.settings_audio_backend_aaudio),
    AudioDefaults.BACKEND_OPENSLES to stringResource(R.string.settings_audio_backend_opensles)
)

@Composable
internal fun audioInterpolationOptions(): List<Pair<Int, String>> = listOf(
    AudioDefaults.INTERPOLATION_NEAREST to stringResource(R.string.settings_audio_interpolation_nearest),
    AudioDefaults.INTERPOLATION_LINEAR to stringResource(R.string.settings_audio_interpolation_linear),
    AudioDefaults.INTERPOLATION_GAUSSIAN to stringResource(R.string.settings_audio_interpolation_gaussian),
    AudioDefaults.INTERPOLATION_CUBIC to stringResource(R.string.settings_audio_interpolation_cubic)
)

@Composable
internal fun audioSyncModeOptions(): List<Pair<Int, String>> = listOf(
    AudioDefaults.SYNC_TIME_STRETCH to stringResource(R.string.settings_audio_sync_time_stretch),
    AudioDefaults.SYNC_DISABLED to stringResource(R.string.settings_audio_sync_disabled)
)

@Composable
internal fun floatRoundModeOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.FLOAT_ROUND_NEAREST to stringResource(R.string.settings_float_round_nearest),
    AppPreferences.FLOAT_ROUND_NEGATIVE to stringResource(R.string.settings_float_round_negative),
    AppPreferences.FLOAT_ROUND_POSITIVE to stringResource(R.string.settings_float_round_positive),
    AppPreferences.FLOAT_ROUND_CHOP to stringResource(R.string.settings_float_round_chop)
)

@Composable
internal fun eeFpuClampingModeOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.CLAMPING_NONE to stringResource(R.string.settings_clamping_none),
    AppPreferences.CLAMPING_NORMAL to stringResource(R.string.settings_clamping_normal),
    AppPreferences.CLAMPING_EXTRA to stringResource(R.string.settings_clamping_extra),
    AppPreferences.CLAMPING_FULL to stringResource(R.string.settings_clamping_full)
)

@Composable
internal fun vuClampingModeOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.CLAMPING_NONE to stringResource(R.string.settings_clamping_none),
    AppPreferences.CLAMPING_NORMAL to stringResource(R.string.settings_clamping_normal),
    AppPreferences.CLAMPING_EXTRA to stringResource(R.string.settings_clamping_extra),
    AppPreferences.CLAMPING_FULL to stringResource(R.string.settings_clamping_extra_sign)
)

@Composable
internal fun bilinearFilteringOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_bilinear_filtering_nearest),
    1 to stringResource(R.string.settings_bilinear_filtering_forced),
    2 to stringResource(R.string.settings_bilinear_filtering_ps2),
    3 to stringResource(R.string.settings_bilinear_filtering_no_sprite)
)

@Composable
internal fun trilinearFilteringOptions(): List<Pair<Int, String>> = listOf(
    -1 to stringResource(R.string.settings_trilinear_filtering_auto),
    0 to stringResource(R.string.settings_trilinear_filtering_off),
    1 to stringResource(R.string.settings_trilinear_filtering_ps2),
    2 to stringResource(R.string.settings_trilinear_filtering_forced)
)

internal fun resolveManualTargetFps(currentTargetFps: Int, defaultTargetFps: Int): Int {
    return when {
        currentTargetFps > 0 -> currentTargetFps
        defaultTargetFps > 0 -> defaultTargetFps
        else -> 60
    }
}

internal fun formatFramerateHz(value: Float): String {
    val rounded = kotlin.math.round(value * 100f) / 100f
    val whole = rounded.toInt()
    return if (rounded == whole.toFloat()) {
        "$whole Hz"
    } else {
        "$rounded Hz"
    }
}

internal fun formatSpeedMultiplier(value: Float): String {
    return "%.2fx".format(java.util.Locale.US, value)
}

@Composable
internal fun blendingAccuracyOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_blending_accuracy_minimum),
    1 to stringResource(R.string.settings_blending_accuracy_basic),
    2 to stringResource(R.string.settings_blending_accuracy_medium),
    3 to stringResource(R.string.settings_blending_accuracy_high),
    4 to stringResource(R.string.settings_blending_accuracy_full),
    5 to stringResource(R.string.settings_blending_accuracy_maximum)
)

@Composable
internal fun texturePreloadingOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_texture_preloading_none),
    1 to stringResource(R.string.settings_texture_preloading_partial),
    2 to stringResource(R.string.settings_texture_preloading_full)
)

@Composable
internal fun casModeOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_cas_mode_off),
    1 to stringResource(R.string.settings_cas_mode_sharpen_only),
    2 to stringResource(R.string.settings_cas_mode_sharpen_resize)
)

@Composable
internal fun sgsrModeOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_sgsr_off),
    1 to stringResource(R.string.settings_sgsr_quality),
    2 to stringResource(R.string.settings_sgsr_balanced),
    3 to stringResource(R.string.settings_sgsr_performance)
)

@Composable
internal fun tvShaderOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_tv_shader_none),
    1 to stringResource(R.string.settings_tv_shader_scanline),
    2 to stringResource(R.string.settings_tv_shader_diagonal),
    3 to stringResource(R.string.settings_tv_shader_triangular),
    4 to stringResource(R.string.settings_tv_shader_wave),
    5 to stringResource(R.string.settings_tv_shader_lottes_crt),
    6 to stringResource(R.string.settings_tv_shader_4x_rgss),
    7 to stringResource(R.string.settings_tv_shader_nx_agss)
)

@Composable
internal fun deinterlacingOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_deinterlacing_automatic),
    1 to stringResource(R.string.settings_deinterlacing_off),
    2 to stringResource(R.string.settings_deinterlacing_weave_tff),
    3 to stringResource(R.string.settings_deinterlacing_weave_bff),
    4 to stringResource(R.string.settings_deinterlacing_bob_tff),
    5 to stringResource(R.string.settings_deinterlacing_bob_bff),
    6 to stringResource(R.string.settings_deinterlacing_blend_tff),
    7 to stringResource(R.string.settings_deinterlacing_blend_bff),
    8 to stringResource(R.string.settings_deinterlacing_adaptive_tff),
    9 to stringResource(R.string.settings_deinterlacing_adaptive_bff)
)

@Composable
internal fun ditheringOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_dithering_off),
    1 to stringResource(R.string.settings_dithering_scaled),
    2 to stringResource(R.string.settings_dithering_unscaled),
    3 to stringResource(R.string.settings_dithering_force_32bit)
)

@Composable
internal fun fpsOverlayCornerOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.FPS_OVERLAY_CORNER_TOP_LEFT to stringResource(R.string.settings_fps_overlay_corner_top_left),
    AppPreferences.FPS_OVERLAY_CORNER_TOP_RIGHT to stringResource(R.string.settings_fps_overlay_corner_top_right),
    AppPreferences.FPS_OVERLAY_CORNER_BOTTOM_LEFT to stringResource(R.string.settings_fps_overlay_corner_bottom_left),
    AppPreferences.FPS_OVERLAY_CORNER_BOTTOM_RIGHT to stringResource(R.string.settings_fps_overlay_corner_bottom_right)
)

@Composable
internal fun cpuSpriteRenderSizeOptions(): List<Pair<Int, String>> = (0..10).map { value ->
    value to if (value == 0) stringResource(R.string.settings_disabled_short) else value.toString()
}

@Composable
internal fun cpuSpriteRenderLevelOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_cpu_sprite_render_level_sprites),
    1 to stringResource(R.string.settings_cpu_sprite_render_level_triangles),
    2 to stringResource(R.string.settings_cpu_sprite_render_level_blended)
)

@Composable
internal fun softwareClutRenderOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_disabled_short),
    1 to stringResource(R.string.settings_normal_short),
    2 to stringResource(R.string.settings_aggressive_short)
)

@Composable
internal fun gpuTargetClutOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_hw_download_mode_disabled),
    1 to stringResource(R.string.settings_gpu_target_clut_exact),
    2 to stringResource(R.string.settings_gpu_target_clut_inside)
)

@Composable
internal fun autoFlushHardwareOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_hw_download_mode_disabled),
    1 to stringResource(R.string.settings_auto_flush_sprites),
    2 to stringResource(R.string.settings_auto_flush_all)
)

@Composable
internal fun textureInsideRtOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_hw_download_mode_disabled),
    1 to stringResource(R.string.settings_texture_inside_rt_inside),
    2 to stringResource(R.string.settings_texture_inside_rt_merge)
)

@Composable
internal fun halfPixelOffsetOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_half_pixel_off),
    1 to stringResource(R.string.settings_half_pixel_normal),
    2 to stringResource(R.string.settings_half_pixel_special),
    3 to stringResource(R.string.settings_half_pixel_special_aggressive),
    4 to stringResource(R.string.settings_half_pixel_native),
    5 to stringResource(R.string.settings_half_pixel_native_tex)
)

@Composable
internal fun nativeScalingOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_native_scaling_off),
    1 to stringResource(R.string.settings_native_scaling_normal),
    2 to stringResource(R.string.settings_native_scaling_aggressive),
    3 to stringResource(R.string.settings_native_scaling_normal_maintain_upscale),
    4 to stringResource(R.string.settings_native_scaling_aggressive_maintain_upscale)
)

@Composable
internal fun fpsOverlayMetricOptions(): List<Pair<Int, String>> = listOf(
    PerformanceOverlayMetrics.VERSION to stringResource(R.string.settings_fps_metric_version),
    PerformanceOverlayMetrics.FPS to stringResource(R.string.settings_fps_metric_fps),
    PerformanceOverlayMetrics.VPS to stringResource(R.string.settings_fps_metric_vps),
    PerformanceOverlayMetrics.SPEED to stringResource(R.string.settings_fps_metric_speed),
    PerformanceOverlayMetrics.TARGET to stringResource(R.string.settings_fps_metric_target),
    PerformanceOverlayMetrics.RENDERER to stringResource(R.string.settings_fps_metric_renderer),
    PerformanceOverlayMetrics.AUDIO to stringResource(R.string.settings_fps_metric_audio),
    PerformanceOverlayMetrics.VRAM to stringResource(R.string.settings_fps_metric_vram),
    PerformanceOverlayMetrics.FRAME_TIME to stringResource(R.string.settings_fps_metric_frame_time),
    PerformanceOverlayMetrics.QUEUE to stringResource(R.string.settings_fps_metric_queue),
    PerformanceOverlayMetrics.RESOLUTION to stringResource(R.string.settings_fps_metric_resolution),
    PerformanceOverlayMetrics.HOST_CPU to stringResource(R.string.settings_fps_metric_host_cpu),
    PerformanceOverlayMetrics.HOST_GPU to stringResource(R.string.settings_fps_metric_host_gpu),
    PerformanceOverlayMetrics.DRIVER to stringResource(R.string.settings_fps_metric_driver),
    PerformanceOverlayMetrics.EE to stringResource(R.string.settings_fps_metric_ee),
    PerformanceOverlayMetrics.GS to stringResource(R.string.settings_fps_metric_gs),
    PerformanceOverlayMetrics.VU to stringResource(R.string.settings_fps_metric_vu),
    PerformanceOverlayMetrics.IOP to stringResource(R.string.settings_fps_metric_iop),
    PerformanceOverlayMetrics.SOFTWARE_THREADS to stringResource(R.string.settings_fps_metric_software_threads)
)

@Composable
internal fun roundSpriteOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_half_pixel_off),
    1 to stringResource(R.string.settings_round_sprite_half),
    2 to stringResource(R.string.settings_round_sprite_full)
)

@Composable
internal fun bilinearUpscaleOptions(): List<Pair<Int, String>> = listOf(
    0 to stringResource(R.string.settings_trilinear_filtering_auto),
    1 to stringResource(R.string.settings_bilinear_upscale_force_bilinear),
    2 to stringResource(R.string.settings_bilinear_upscale_force_nearest)
)

@Composable
internal fun gamepadPlayerLabel(padIndex: Int): String {
    return stringResource(
        if (padIndex == 0) R.string.settings_gamepad_player_1 else R.string.settings_gamepad_player_2
    )
}

@Composable
private fun GamepadAssignmentDialog(
    assignments: Map<Int, String>,
    ignoredDevices: Set<String>,
    onAssign: (Int, String?) -> Unit,
    onIgnore: (String, Boolean) -> Unit,
    onReset: () -> Unit,
    onDismiss: () -> Unit
) {
    val gamepads by GamepadManager.availableGamepadsState.collectAsState()
    SettingsStyledDialog(
        title = stringResource(R.string.settings_gamepad_assignment_title),
        eyebrow = stringResource(R.string.app_name),
        icon = Icons.Rounded.Gamepad,
        onDismissRequest = onDismiss
    ) {
        Text(
            text = stringResource(R.string.settings_gamepad_assignment_desc),
            style = MaterialTheme.typography.titleMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
        if (gamepads.isEmpty()) {
            SettingsInlineNote(text = stringResource(R.string.settings_gamepad_assignment_empty))
        } else {
            for (gamepad in gamepads) {
                GamepadAssignmentRow(
                    gamepad = gamepad,
                    assignments = assignments,
                    ignoredDevices = ignoredDevices,
                    onAssign = onAssign,
                    onIgnore = onIgnore
                )
            }
            SettingsInlineNote(text = stringResource(R.string.settings_gamepad_assignment_note))
        }
        if (gamepads.isNotEmpty() || assignments.isNotEmpty() || ignoredDevices.isNotEmpty()) {
            Button(
                onClick = onReset,
                modifier = Modifier.fillMaxWidth(),
                shape = neonShape(18.dp)
            ) {
                Text(
                    text = stringResource(R.string.settings_gamepad_assignment_reset),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.padding(vertical = 6.dp)
                )
            }
        }
        Button(
            onClick = onDismiss,
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(18.dp)
        ) {
            Text(
                text = stringResource(R.string.close),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.SemiBold,
                modifier = Modifier.padding(vertical = 6.dp)
            )
        }
    }
}

@Composable
private fun GamepadAssignmentRow(
    gamepad: GamepadManager.AvailableGamepad,
    assignments: Map<Int, String>,
    ignoredDevices: Set<String>,
    onAssign: (Int, String?) -> Unit,
    onIgnore: (String, Boolean) -> Unit
) {
    val assignedPadIndex = assignments.entries.firstOrNull { it.value == gamepad.key }?.key
    val ignored = gamepad.key in ignoredDevices
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.22f)
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Row(
                modifier = Modifier.padding(start = 14.dp, top = 12.dp, end = 14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Icon(
                    imageVector = Icons.Rounded.Gamepad,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp)
                )
                Spacer(modifier = Modifier.width(10.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = gamepad.name,
                        style = MaterialTheme.typography.bodyLarge,
                        color = MaterialTheme.colorScheme.onSurface,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Text(
                        text = stringResource(
                            if (gamepad.isExternal) {
                                R.string.settings_gamepad_assignment_external
                            } else {
                                R.string.settings_gamepad_assignment_built_in
                            }
                        ),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            FadingLazyRow(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 10.dp, bottom = 12.dp),
                contentPadding = PaddingValues(horizontal = 14.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                item {
                    GamepadAssignmentChip(
                        label = stringResource(R.string.settings_gamepad_assignment_auto),
                        selected = assignedPadIndex == null && !ignored,
                        onClick = {
                            assignedPadIndex?.let { onAssign(it, null) }
                            if (ignored) onIgnore(gamepad.key, false)
                        }
                    )
                }
                items(listOf(0, 1)) { padIndex ->
                    GamepadAssignmentChip(
                        label = gamepadPlayerLabel(padIndex),
                        selected = assignedPadIndex == padIndex && !ignored,
                        onClick = {
                            if (ignored) onIgnore(gamepad.key, false)
                            onAssign(padIndex, gamepad.key)
                        }
                    )
                }
                item {
                    GamepadAssignmentChip(
                        label = stringResource(R.string.settings_gamepad_assignment_off),
                        selected = ignored,
                        onClick = {
                            assignedPadIndex?.let { onAssign(it, null) }
                            onIgnore(gamepad.key, true)
                        }
                    )
                }
            }
        }
    }
}

@Composable
private fun GamepadAssignmentChip(
    label: String,
    selected: Boolean,
    onClick: () -> Unit
) {
    FilterChip(
        shape = neonChipShape(),
        selected = selected,
        onClick = onClick,
        colors = premiumFilterChipColors(),
        label = { Text(label) }
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun LanguageSettingsScreen(
    onBackClick: () -> Unit,
    viewModel: SettingsViewModel = viewModel()
) {
    val uiState by viewModel.uiState.collectAsState()
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()
    val options = rememberLanguageOptions()
    // A TV starts at the chosen language.
    val chosenFocus = remember { FocusRequester() }
    TvPageStart(loading = !uiState.isLoaded) { chosenFocus.requestFocus() }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(horizontalSystemBarPadding)
            .fadingVerticalScroll(rememberScrollState())
    ) {
        ScreenTopBar(
            title = stringResource(R.string.settings_language),
            subtitle = stringResource(R.string.settings_language_screen_subtitle),
            onBackClick = onBackClick,
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = ScreenHorizontalPadding, vertical = 0.dp)
                .padding(top = topInset, bottom = 10.dp),
            backContentColor = MaterialTheme.colorScheme.onSurface
        )

        Column(
            modifier = Modifier
                .padding(horizontal = ScreenHorizontalPadding, vertical = 4.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            options.forEach { option ->
                LanguageOptionCard(
                    badgeText = option.badge,
                    title = stringResource(option.titleRes),
                    subtitle = option.subtitleRes?.let { stringResource(it) },
                    selected = uiState.languageTag == option.tag,
                    onClick = { viewModel.setLanguage(option.tag) },
                    modifier = if (uiState.languageTag == option.tag) Modifier.focusRequester(chosenFocus) else Modifier
                )
            }
            Spacer(modifier = Modifier.height(18.dp))
        }

        Spacer(modifier = Modifier.height(bottomInset))
    }
}

@Composable
private fun LanguageOptionCard(
    badgeText: String,
    title: String,
    subtitle: String?,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val shape = neonShape(20.dp)
    Surface(
        modifier = modifier
            .fillMaxWidth(),
        shape = shape,
        border = cardOutline(),
        color = if (selected) {
            MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
        } else {
            MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.4f)
        },
        onClick = onClick
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(42.dp)
                    .clip(neonShape(14.dp))
                    .background(
                        if (selected) MaterialTheme.colorScheme.primary.copy(alpha = 0.18f)
                        else MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.55f)
                    ),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = badgeText,
                    style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                    color = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(start = 12.dp)
            ) {
                Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    Text(
                        text = title,
                        style = MaterialTheme.typography.bodyLarge.copy(fontWeight = FontWeight.SemiBold),
                        color = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface
                    )
                    subtitle?.let {
                        Text(
                            text = it,
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }
            if (selected) {
                Box(
                    modifier = Modifier
                        .size(10.dp)
                        .clip(neonShape(999.dp))
                        .background(MaterialTheme.colorScheme.primary)
                )
            }
        }
    }
}

private data class LanguageUiOption(
    val tag: String?,
    val badge: String,
    @param:StringRes val titleRes: Int,
    @param:StringRes val subtitleRes: Int? = null
)

@Composable
private fun rememberLanguageOptions(): List<LanguageUiOption> {
    return remember {
        listOf(
            LanguageUiOption(null, "SYS", R.string.settings_language_system, R.string.settings_language_system_subtitle),
            LanguageUiOption("en", "EN", R.string.settings_language_english, R.string.settings_language_native_english),
            LanguageUiOption("uk", "UA", R.string.settings_language_ukrainian, R.string.settings_language_native_ukrainian),
            LanguageUiOption("ru", "RU", R.string.settings_language_russian, R.string.settings_language_native_russian),
            LanguageUiOption("es", "ES", R.string.settings_language_spanish, R.string.settings_language_native_spanish),
            LanguageUiOption("fr", "FR", R.string.settings_language_french, R.string.settings_language_native_french),
            LanguageUiOption("de", "DE", R.string.settings_language_german, R.string.settings_language_native_german),
            LanguageUiOption("pt", "PT", R.string.settings_language_portuguese, R.string.settings_language_native_portuguese),
            LanguageUiOption("it", "IT", R.string.settings_language_italian, R.string.settings_language_native_italian),
            LanguageUiOption("id", "ID", R.string.settings_language_indonesian, R.string.settings_language_native_indonesian),
            LanguageUiOption("hi", "HI", R.string.settings_language_hindi, R.string.settings_language_native_hindi),
            LanguageUiOption("zh", "繁", R.string.settings_language_traditional_chinese, R.string.settings_language_native_traditional_chinese),
            LanguageUiOption("ar", "AR", R.string.settings_language_arabic, R.string.settings_language_native_arabic),
            LanguageUiOption("fa", "FA", R.string.settings_language_persian, R.string.settings_language_native_persian),
            LanguageUiOption("ja", "JA", R.string.settings_language_japanese, R.string.settings_language_native_japanese),
            LanguageUiOption("ko", "KO", R.string.settings_language_korean, R.string.settings_language_native_korean),
            LanguageUiOption("tr", "TR", R.string.settings_language_turkish, R.string.settings_language_native_turkish),
            LanguageUiOption("pl", "PL", R.string.settings_language_polish, R.string.settings_language_native_polish),
            LanguageUiOption("cs", "CS", R.string.settings_language_czech, R.string.settings_language_native_czech)
        )
    }
}

@Composable
internal fun languageLabel(tag: String?): String {
    return when (tag) {
        "en" -> stringResource(R.string.settings_language_english)
        "uk" -> stringResource(R.string.settings_language_ukrainian)
        "ru" -> stringResource(R.string.settings_language_russian)
        "es" -> stringResource(R.string.settings_language_spanish)
        "fr" -> stringResource(R.string.settings_language_french)
        "de" -> stringResource(R.string.settings_language_german)
        "pt" -> stringResource(R.string.settings_language_portuguese)
        "it" -> stringResource(R.string.settings_language_italian)
        "id", "id-ID", "in", "in-ID" -> stringResource(R.string.settings_language_indonesian)
        "hi" -> stringResource(R.string.settings_language_hindi)
        "zh", "zh-TW", "zh-Hant", "zh-Hant-TW" -> stringResource(R.string.settings_language_traditional_chinese)
        "ar" -> stringResource(R.string.settings_language_arabic)
        "fa", "fa-IR" -> stringResource(R.string.settings_language_persian)
        "ja" -> stringResource(R.string.settings_language_japanese)
        "ko" -> stringResource(R.string.settings_language_korean)
        "tr" -> stringResource(R.string.settings_language_turkish)
        "pl" -> stringResource(R.string.settings_language_polish)
        "cs" -> stringResource(R.string.settings_language_czech)
        else -> stringResource(R.string.settings_language_system)
    }
}

@Composable
private fun SettingsTab.label(): String = stringResource(labelRes)

@get:StringRes
internal val SettingsTab.labelRes: Int
    get() = when (this) {
        SettingsTab.General -> R.string.settings_general_tab
        SettingsTab.Customization -> R.string.settings_customization_tab
        SettingsTab.GameMenu -> R.string.settings_game_menu_tab
        SettingsTab.Graphics -> R.string.settings_graphics_tab
        SettingsTab.Audio -> R.string.settings_audio_tab
        SettingsTab.Controls -> R.string.settings_controls_tab
        SettingsTab.Emulation -> R.string.settings_emulation_tab
        SettingsTab.Fixes -> R.string.settings_fixes_tab
        SettingsTab.Network -> R.string.settings_network_tab
        SettingsTab.Library -> R.string.settings_library_tab
        SettingsTab.Pro -> R.string.settings_pro_tab
        SettingsTab.DualScreen -> R.string.settings_dual_screen_tab
        SettingsTab.Updates -> R.string.settings_updates_tab
        SettingsTab.Arcade -> R.string.settings_namco_arcade_tab
        SettingsTab.About -> R.string.settings_about
    }

internal fun SettingsTab.icon(): ImageVector {
    return when (this) {
        SettingsTab.General -> Icons.Rounded.Tune
        SettingsTab.Customization -> Icons.Rounded.Palette
        SettingsTab.GameMenu -> Icons.Rounded.MoreVert
        SettingsTab.Graphics -> Icons.Rounded.GraphicEq
        SettingsTab.Audio -> Icons.AutoMirrored.Rounded.VolumeUp
        SettingsTab.Controls -> Icons.Rounded.Gamepad
        SettingsTab.Emulation -> Icons.Rounded.Speed
        SettingsTab.Fixes -> Icons.Rounded.SettingsSuggest
        SettingsTab.Network -> Icons.Rounded.Link
        SettingsTab.Library -> Icons.Rounded.FolderOpen
        SettingsTab.Pro -> Icons.Rounded.Star
        SettingsTab.DualScreen -> Icons.Rounded.OndemandVideo
        SettingsTab.Updates -> Icons.Rounded.SystemUpdateAlt
        SettingsTab.Arcade -> Icons.Rounded.Gamepad
        SettingsTab.About -> Icons.Rounded.Info
    }
}

private fun String.toSettingsTab(): SettingsTab {
    return when (lowercase()) {
        "graphics" -> SettingsTab.Graphics
        "customization", "customize", "appearance", "background", "font", "layout" -> SettingsTab.Customization
        "game_menu", "game-menu", "ingame", "in-game", "menu" -> SettingsTab.GameMenu
        "audio", "sound" -> SettingsTab.Audio
        "controls" -> SettingsTab.Controls
        "paths", "files", "memorycards", "memory_cards", "memory-cards", "memcards", "covers",
        "cover-art", "cover_art", "data_transfer", "transfer", "backup", "data-transfer", "library" -> SettingsTab.Library
        "performance", "jit", "speedhacks", "speed_hacks", "speed-hacks", "cheats", "cheat", "emulation" -> SettingsTab.Emulation
        "advanced", "fixes", "hacks" -> SettingsTab.Fixes
        "network", "networking", "multiplayer", "online", "dev9" -> SettingsTab.Network
        "pro", "premium", "crimson", "support" -> SettingsTab.Pro
        "dual_screen", "second_display", "external_display" -> SettingsTab.DualScreen
        "updates", "update", "app_update", "app-update" -> SettingsTab.Updates
        "arcade", "namco", "system246", "system256", "system-246", "system-256" -> SettingsTab.Arcade
        "about" -> SettingsTab.About
        else -> SettingsTab.General
    }
}
