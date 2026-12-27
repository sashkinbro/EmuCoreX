// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import android.app.Activity
import android.content.Context
import android.view.Display
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ExitToApp
import androidx.compose.material.icons.automirrored.rounded.VolumeOff
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.CloudSync
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FastForward
import androidx.compose.material.icons.rounded.FolderCopy
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.FormatSize
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Language
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.MyLocation
import androidx.compose.material.icons.rounded.Numbers
import androidx.compose.material.icons.rounded.Palette
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.SaveAs
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.ScreenRotation
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.SettingsSuggest
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.StayPrimaryPortrait
import androidx.compose.material.icons.rounded.SwapHoriz
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Vibration
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableIntState
import androidx.compose.runtime.Stable
import androidx.compose.runtime.State
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.core.AndroidGyroscopeInput
import com.sbro.emucorex.core.AudioDefaults
import com.sbro.emucorex.core.DisplayResolution
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.core.EmulatorBridge
import com.sbro.emucorex.core.FrameGenerationManager
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.GpuHardwareProfiles
import com.sbro.emucorex.core.PerformanceProfiles
import com.sbro.emucorex.core.TvInterfaceMode
import com.sbro.emucorex.core.TvUiPolicy
import com.sbro.emucorex.core.buildUpscaleOptions
import com.sbro.emucorex.core.upscaleKeyToMultiplier
import com.sbro.emucorex.core.upscaleMultiplierValue
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.AppPreferences.Companion.FPS_OVERLAY_MODE_DETAILED
import com.sbro.emucorex.data.AppPreferences.Companion.FPS_OVERLAY_MODE_SIMPLE
import com.sbro.emucorex.data.CustomThemeConfig
import com.sbro.emucorex.data.DisplayCrop
import com.sbro.emucorex.data.MemoryCardRepository
import com.sbro.emucorex.data.OverlayLayoutSnapshot
import com.sbro.emucorex.data.SettingsSnapshot
import com.sbro.emucorex.data.UiSoundKind
import com.sbro.emucorex.network.InternetLinkSession
import com.sbro.emucorex.network.InternetLinkState
import com.sbro.emucorex.data.theme.ThemePackageRepository
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.ui.common.ProPromoCard
import com.sbro.emucorex.ui.common.ProPromoVariant
import com.sbro.emucorex.ui.common.gamepadActionLabel
import com.sbro.emucorex.ui.common.premiumFilterChipColors
import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.emulation.SecondaryDisplaySettingsRows
import com.sbro.emucorex.ui.store.StoreEntryButton
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.ThemeMode
import com.sbro.emucorex.ui.theme.neon.neonChipShape
import com.sbro.emucorex.ui.theme.style.FilterChip
import kotlin.math.roundToInt
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue

/**
 * What the rows of a lazy settings tab work with: the same names the tab code always used.
 *
 * State is read through getters, inside a row, so only the rows on screen that read a value
 * compose again when it changes. Callbacks are stable forwarders to the screen's latest ones
 * ([SettingsTabCallbacks]): handing a row a callback never makes it compose again.
 */
@Stable
internal class SettingsTabEnv(
    val viewModel: SettingsViewModel,
    val context: Context,
    val callbacks: SettingsTabCallbacks,
    private val state: State<SettingsUiState>,
    private val secondaryDisplayState: State<Display?>,
    private val gamepadDeviceAssignmentsState: State<Map<Int, String>>,
    private val ignoredGamepadDevicesState: State<Set<String>>,
    private val floatingQuickActionsEnabledState: State<Boolean>,
    private val showPatchMessagesState: State<Boolean>,
    private val gyroStickTargetState: State<Int>,
    private val lightGunAimState: State<Int>,
    private val lightGunCursorEnabledState: State<Boolean>,
    private val orientationLockState: State<Int>,
    private val emulationAllowsBothOrientationsState: State<Boolean>,
    private val gameSerialEditingEnabledState: State<Boolean>,
    private val touchscreenLeftStickState: State<Boolean>,
    private val touchscreenLeftStickSensitivityState: State<Int>,
    private val selectedGamepadPadIndexState: MutableIntState,
    private val customGpuDriversSupportedState: State<Boolean>,
    private val internetLinkState: State<InternetLinkState>,
    override val absentRows: Set<String>
) : RowsAbsent {
    val uiState: SettingsUiState get() = state.value
    val secondaryDisplay: Display? get() = secondaryDisplayState.value
    val gamepadDeviceAssignments: Map<Int, String> get() = gamepadDeviceAssignmentsState.value
    val ignoredGamepadDevices: Set<String> get() = ignoredGamepadDevicesState.value
    val floatingQuickActionsEnabled: Boolean get() = floatingQuickActionsEnabledState.value
    val showPatchMessages: Boolean get() = showPatchMessagesState.value
    val gyroStickTarget: Int get() = gyroStickTargetState.value
    val lightGunAim: Int get() = lightGunAimState.value
    val lightGunCursorEnabled: Boolean get() = lightGunCursorEnabledState.value
    val orientationLock: Int get() = orientationLockState.value
    val emulationAllowsBothOrientations: Boolean get() = emulationAllowsBothOrientationsState.value
    val gameSerialEditingEnabled: Boolean get() = gameSerialEditingEnabledState.value
    val touchscreenLeftStick: Boolean get() = touchscreenLeftStickState.value
    val touchscreenLeftStickSensitivity: Int get() = touchscreenLeftStickSensitivityState.value
    var selectedGamepadPadIndex: Int
        get() = selectedGamepadPadIndexState.intValue
        set(value) { selectedGamepadPadIndexState.intValue = value }

    val customGpuDriversSupported: Boolean get() = customGpuDriversSupportedState.value
    val internetLink: InternetLinkState get() = internetLinkState.value
    val mediatekAngleAvailable: Boolean by lazy { EmulatorBridge.isBundledAngleAvailable() }
    val notSetLabel: String
        @Composable get() = stringResource(R.string.settings_not_set)

    // The Library tab's memory card summary, kept while the screen lives.
    var memoryCardCount by mutableIntStateOf(0)
    var memoryCardSlot1Name by mutableStateOf<String?>(null)
    var memoryCardSlot2Name by mutableStateOf<String?>(null)

    val gamepadActions: List<GamepadManager.MappableButtonAction> = GamepadManager.mappableButtonActions()
    val defaults = SettingsSnapshot()
    val overlayDefaults = OverlayLayoutSnapshot()

    // The screen's callbacks, under the names the tab code uses.
    val launchBiosPicker get() = callbacks.launchBiosPicker
    val launchGamePicker get() = callbacks.launchGamePicker
    val openEmulatorDataLocationDialog get() = callbacks.openEmulatorDataLocationDialog
    val launchHomeBackgroundPicker get() = callbacks.launchHomeBackgroundPicker
    val launchSideArtworkPicker get() = callbacks.launchSideArtworkPicker
    val launchCustomFontPicker get() = callbacks.launchCustomFontPicker
    val launchCustomSoundPicker get() = callbacks.launchCustomSoundPicker
    val launchShaderPackPicker get() = callbacks.launchShaderPackPicker
    val onOpenCoverUrlEditor get() = callbacks.onOpenCoverUrlEditor
    val onOpenArcadeCoverUrlEditor get() = callbacks.onOpenArcadeCoverUrlEditor
    val onOpenNamcoArcadeGuide get() = callbacks.onOpenNamcoArcadeGuide
    val onClearCoverCache get() = callbacks.onClearCoverCache
    val onResetCustomCovers get() = callbacks.onResetCustomCovers
    val launchSettingsBackupExport get() = callbacks.launchSettingsBackupExport
    val launchSettingsBackupImport get() = callbacks.launchSettingsBackupImport
    val launchCloudBackup get() = callbacks.launchCloudBackup
    val openLanguageSheet get() = callbacks.openLanguageSheet
    val onRequestGamepadBinding get() = callbacks.onRequestGamepadBinding
    val onOpenGamepadAssignment get() = callbacks.onOpenGamepadAssignment
    val onOpenProTab get() = callbacks.onOpenProTab
    val onOpenMemoryCardManager get() = callbacks.onOpenMemoryCardManager
    val onOpenFileManager get() = callbacks.onOpenFileManager
    val onOpenGpuDriverManager get() = callbacks.onOpenGpuDriverManager
    val onOpenFrameGeneration get() = callbacks.onOpenFrameGeneration
    val onOpenGameDbBrowser get() = callbacks.onOpenGameDbBrowser
    val onOpenControlsLayoutEditor get() = callbacks.onOpenControlsLayoutEditor
    val onOpenThemeManager get() = callbacks.onOpenThemeManager
    val onOpenTouchControlCreator get() = callbacks.onOpenTouchControlCreator
    val onOpenEeOpcodeFamilies get() = callbacks.onOpenEeOpcodeFamilies
    val onOpenIopOpcodeFamilies get() = callbacks.onOpenIopOpcodeFamilies
    val onOpenVu0OpcodeFamilies get() = callbacks.onOpenVu0OpcodeFamilies
    val onOpenVu1OpcodeFamilies get() = callbacks.onOpenVu1OpcodeFamilies
}

/**
 * The settings screen's callbacks as stable forwarders. The screen hands over its latest
 * callbacks after every composition ([update]); a forwarder calls the latest one, so a row that
 * keeps a forwarder never needs to compose again for a new callback. A screen callback that is
 * absent (null) stays null here, so rows that hide an entry without it still do.
 */
internal class SettingsTabCallbacks {
    class Latest(
        val launchBiosPicker: () -> Unit = {},
        val launchGamePicker: () -> Unit = {},
        val openEmulatorDataLocationDialog: () -> Unit = {},
        val launchHomeBackgroundPicker: () -> Unit = {},
        val launchSideArtworkPicker: () -> Unit = {},
        val launchCustomFontPicker: () -> Unit = {},
        val launchCustomSoundPicker: (UiSoundKind) -> Unit = {},
        val launchShaderPackPicker: () -> Unit = {},
        val onOpenCoverUrlEditor: () -> Unit = {},
        val onOpenArcadeCoverUrlEditor: () -> Unit = {},
        val onOpenNamcoArcadeGuide: () -> Unit = {},
        val onClearCoverCache: () -> Unit = {},
        val onResetCustomCovers: () -> Unit = {},
        val launchSettingsBackupExport: () -> Unit = {},
        val launchSettingsBackupImport: () -> Unit = {},
        val launchCloudBackup: () -> Unit = {},
        val openLanguageSheet: () -> Unit = {},
        val onRequestGamepadBinding: (Int, String) -> Unit = { _, _ -> },
        val onOpenGamepadAssignment: () -> Unit = {},
        val onOpenProTab: () -> Unit = {},
        val onOpenMemoryCardManager: (() -> Unit)? = null,
        val onOpenFileManager: (() -> Unit)? = null,
        val onOpenGpuDriverManager: (() -> Unit)? = null,
        val onOpenFrameGeneration: (() -> Unit)? = null,
        val onOpenGameDbBrowser: (() -> Unit)? = null,
        val onOpenControlsLayoutEditor: (() -> Unit)? = null,
        val onOpenThemeManager: (() -> Unit)? = null,
        val onOpenTouchControlCreator: (() -> Unit)? = null,
        val onOpenEeOpcodeFamilies: (() -> Unit)? = null,
        val onOpenIopOpcodeFamilies: (() -> Unit)? = null,
        val onOpenVu0OpcodeFamilies: (() -> Unit)? = null,
        val onOpenVu1OpcodeFamilies: (() -> Unit)? = null
    )

    private var latest = Latest()

    /** Called by the screen on every composition with its current callbacks. */
    fun update(callbacks: Latest) {
        latest = callbacks
    }

    private fun forward(present: Boolean, call: () -> Unit): (() -> Unit)? = if (present) call else null

    val launchBiosPicker: () -> Unit = { latest.launchBiosPicker() }
    val launchGamePicker: () -> Unit = { latest.launchGamePicker() }
    val openEmulatorDataLocationDialog: () -> Unit = { latest.openEmulatorDataLocationDialog() }
    val launchHomeBackgroundPicker: () -> Unit = { latest.launchHomeBackgroundPicker() }
    val launchSideArtworkPicker: () -> Unit = { latest.launchSideArtworkPicker() }
    val launchCustomFontPicker: () -> Unit = { latest.launchCustomFontPicker() }
    val launchCustomSoundPicker: (UiSoundKind) -> Unit = { latest.launchCustomSoundPicker(it) }
    val launchShaderPackPicker: () -> Unit = { latest.launchShaderPackPicker() }
    val onOpenCoverUrlEditor: () -> Unit = { latest.onOpenCoverUrlEditor() }
    val onOpenArcadeCoverUrlEditor: () -> Unit = { latest.onOpenArcadeCoverUrlEditor() }
    val onOpenNamcoArcadeGuide: () -> Unit = { latest.onOpenNamcoArcadeGuide() }
    val onClearCoverCache: () -> Unit = { latest.onClearCoverCache() }
    val onResetCustomCovers: () -> Unit = { latest.onResetCustomCovers() }
    val launchSettingsBackupExport: () -> Unit = { latest.launchSettingsBackupExport() }
    val launchSettingsBackupImport: () -> Unit = { latest.launchSettingsBackupImport() }
    val launchCloudBackup: () -> Unit = { latest.launchCloudBackup() }
    val openLanguageSheet: () -> Unit = { latest.openLanguageSheet() }
    val onRequestGamepadBinding: (Int, String) -> Unit = { pad, action -> latest.onRequestGamepadBinding(pad, action) }
    val onOpenGamepadAssignment: () -> Unit = { latest.onOpenGamepadAssignment() }
    val onOpenProTab: () -> Unit = { latest.onOpenProTab() }

    private val memoryCardManager: () -> Unit = { latest.onOpenMemoryCardManager?.invoke() }
    private val fileManager: () -> Unit = { latest.onOpenFileManager?.invoke() }
    private val gpuDriverManager: () -> Unit = { latest.onOpenGpuDriverManager?.invoke() }
    private val frameGeneration: () -> Unit = { latest.onOpenFrameGeneration?.invoke() }
    private val gameDbBrowser: () -> Unit = { latest.onOpenGameDbBrowser?.invoke() }
    private val controlsLayoutEditor: () -> Unit = { latest.onOpenControlsLayoutEditor?.invoke() }
    private val themeManager: () -> Unit = { latest.onOpenThemeManager?.invoke() }
    private val touchControlCreator: () -> Unit = { latest.onOpenTouchControlCreator?.invoke() }
    private val eeOpcodeFamilies: () -> Unit = { latest.onOpenEeOpcodeFamilies?.invoke() }
    private val iopOpcodeFamilies: () -> Unit = { latest.onOpenIopOpcodeFamilies?.invoke() }
    private val vu0OpcodeFamilies: () -> Unit = { latest.onOpenVu0OpcodeFamilies?.invoke() }
    private val vu1OpcodeFamilies: () -> Unit = { latest.onOpenVu1OpcodeFamilies?.invoke() }

    val onOpenMemoryCardManager get() = forward(latest.onOpenMemoryCardManager != null, memoryCardManager)
    val onOpenFileManager get() = forward(latest.onOpenFileManager != null, fileManager)
    val onOpenGpuDriverManager get() = forward(latest.onOpenGpuDriverManager != null, gpuDriverManager)
    val onOpenFrameGeneration get() = forward(latest.onOpenFrameGeneration != null, frameGeneration)
    val onOpenGameDbBrowser get() = forward(latest.onOpenGameDbBrowser != null, gameDbBrowser)
    val onOpenControlsLayoutEditor get() = forward(latest.onOpenControlsLayoutEditor != null, controlsLayoutEditor)
    val onOpenThemeManager get() = forward(latest.onOpenThemeManager != null, themeManager)
    val onOpenTouchControlCreator get() = forward(latest.onOpenTouchControlCreator != null, touchControlCreator)
    val onOpenEeOpcodeFamilies get() = forward(latest.onOpenEeOpcodeFamilies != null, eeOpcodeFamilies)
    val onOpenIopOpcodeFamilies get() = forward(latest.onOpenIopOpcodeFamilies != null, iopOpcodeFamilies)
    val onOpenVu0OpcodeFamilies get() = forward(latest.onOpenVu0OpcodeFamilies != null, vu0OpcodeFamilies)
    val onOpenVu1OpcodeFamilies get() = forward(latest.onOpenVu1OpcodeFamilies != null, vu1OpcodeFamilies)
}

/** The env of the settings screen: remembered once, its values collected here, never read here. */
@Composable
internal fun rememberSettingsTabEnv(
    viewModel: SettingsViewModel,
    uiState: State<SettingsUiState>,
    secondaryDisplay: Display?,
    callbacks: SettingsTabCallbacks.Latest
): SettingsTabEnv {
    val context = LocalContext.current
    val tabCallbacks = remember { SettingsTabCallbacks() }
    // Plain fields, not snapshot state: a new callback must not compose any row again.
    tabCallbacks.update(callbacks)
    val display = rememberUpdatedState(secondaryDisplay)
    val gamepadDeviceAssignments = GamepadManager.gamepadDeviceAssignmentsState.collectAsState()
    val ignoredGamepadDevices = GamepadManager.ignoredGamepadDevicesState.collectAsState()
    val floatingQuickActionsEnabled = viewModel.floatingQuickActionsEnabled.collectAsState()
    val showPatchMessages = viewModel.showPatchMessages.collectAsState()
    val gyroStickTarget = viewModel.gyroStickTarget.collectAsState()
    val lightGunAim = viewModel.lightGunAim.collectAsState()
    val lightGunCursorEnabled = viewModel.lightGunCursorEnabled.collectAsState()
    val orientationLock = viewModel.orientationLock.collectAsState()
    val emulationAllowsBothOrientations = viewModel.emulationAllowsBothOrientations.collectAsState()
    val gameSerialEditingEnabled = viewModel.gameSerialEditingEnabled.collectAsState()
    // Kept outside SettingsUiState: that data class already sits at the JVM argument limit.
    val settingsPreferences = remember(context) { AppPreferences(context) }
    val touchscreenLeftStick = settingsPreferences.touchscreenLeftStick.collectAsState(
        initial = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK
    )
    val touchscreenLeftStickSensitivity = settingsPreferences.touchscreenLeftStickSensitivity.collectAsState(
        initial = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY
    )
    val selectedGamepadPadIndex = rememberSaveable { mutableIntStateOf(0) }
    val gpuDriversSupported = rememberCustomGpuDriversSupported()
    val internetLink = InternetLinkSession.state.collectAsState()
    // An Internet Link session keeps the PS2 network mode in step while settings are open.
    InternetLinkModeSync(internetLink.value, viewModel)
    val tv = LocalTvUiEnvironment.current
    return remember(viewModel, context, tv) {
        SettingsTabEnv(
            viewModel = viewModel,
            context = context,
            callbacks = tabCallbacks,
            state = uiState,
            secondaryDisplayState = display,
            gamepadDeviceAssignmentsState = gamepadDeviceAssignments,
            ignoredGamepadDevicesState = ignoredGamepadDevices,
            floatingQuickActionsEnabledState = floatingQuickActionsEnabled,
            showPatchMessagesState = showPatchMessages,
            gyroStickTargetState = gyroStickTarget,
            lightGunAimState = lightGunAim,
            lightGunCursorEnabledState = lightGunCursorEnabled,
            orientationLockState = orientationLock,
            emulationAllowsBothOrientationsState = emulationAllowsBothOrientations,
            gameSerialEditingEnabledState = gameSerialEditingEnabled,
            touchscreenLeftStickState = touchscreenLeftStick,
            touchscreenLeftStickSensitivityState = touchscreenLeftStickSensitivity,
            selectedGamepadPadIndexState = selectedGamepadPadIndex,
            customGpuDriversSupportedState = gpuDriversSupported,
            internetLinkState = internetLink,
            absentRows = if (tv.enabled) {
                tvAbsentRows(tv.launchedFromTv, hasTouchscreen(), context.hasGyroscope())
            } else {
                emptySet()
            }
        )
    }
}

internal fun SettingsListBuilder<SettingsTabEnv>.tab(tab: SettingsTab) {
    when (tab) {
        SettingsTab.General -> generalTab()
        SettingsTab.Customization -> customizationTab()
        SettingsTab.GameMenu -> gameMenuTab()
        SettingsTab.Graphics -> graphicsTab()
        SettingsTab.Audio -> audioTab()
        SettingsTab.Controls -> controlsTab()
        SettingsTab.Library -> libraryTab()
        SettingsTab.Emulation -> emulationTab()
        SettingsTab.Fixes -> fixesTab()
        SettingsTab.DualScreen -> dualScreenTab()
        SettingsTab.Updates -> updatesTab()
        SettingsTab.Network -> multiplayerTab()
        SettingsTab.Pro -> proTab()
        SettingsTab.Arcade -> arcadeTab()
        SettingsTab.About -> aboutTab()
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.generalTab() {
    section("general-tab", R.string.settings_general_tab) {
        with(env) {
            row("language", searchAs(R.string.settings_language, R.string.help_app_language)) {
                SettingsItem(
                    icon = Icons.Rounded.Language,
                    label = stringResource(R.string.settings_language),
                    value = languageLabel(uiState.languageTag),
                    onClick = openLanguageSheet,
                    helpText = stringResource(R.string.help_app_language)
                )
            }
            row(
                "tv-interface",
                searchAs(
                    R.string.settings_tv_interface, R.string.settings_tv_interface_auto, R.string.settings_tv_interface_standard,
                    R.string.settings_tv_interface_tv, R.string.settings_help_tv_interface
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_tv_interface),
                    options = listOf(
                        TvInterfaceMode.AUTO.preferenceValue to stringResource(R.string.settings_tv_interface_auto),
                        TvInterfaceMode.STANDARD.preferenceValue to stringResource(R.string.settings_tv_interface_standard),
                        TvInterfaceMode.TV.preferenceValue to stringResource(R.string.settings_tv_interface_tv)
                    ),
                    selectedValue = uiState.tvInterfaceMode.preferenceValue,
                    onSelect = { value ->
                        viewModel.setTvInterfaceMode(TvInterfaceMode.fromPreference(value))
                    },
                    helpText = stringResource(R.string.settings_help_tv_interface),
                    onResetToDefault = { viewModel.setTvInterfaceMode(TvInterfaceMode.AUTO) }
                )
            }
            row("tv-interface-detected-tv") {
                val systemTelevision = remember(context) {
                    TvUiPolicy.isSystemTelevision(context)
                }
                SettingsInlineNote(
                    stringResource(
                        if (systemTelevision) {
                            R.string.settings_tv_interface_detected_tv
                        } else {
                            R.string.settings_tv_interface_detected_standard
                        }
                    )
                )
            }
            row(
                "orientation-lock",
                searchAs(
                    R.string.settings_orientation_lock, R.string.settings_orientation_lock_auto,
                    R.string.settings_orientation_lock_portrait, R.string.settings_orientation_lock_landscape,
                    R.string.settings_help_orientation_lock
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_orientation_lock),
                    options = listOf(
                        AppPreferences.ORIENTATION_LOCK_AUTO to
                            stringResource(R.string.settings_orientation_lock_auto),
                        AppPreferences.ORIENTATION_LOCK_PORTRAIT to
                            stringResource(R.string.settings_orientation_lock_portrait),
                        AppPreferences.ORIENTATION_LOCK_LANDSCAPE to
                            stringResource(R.string.settings_orientation_lock_landscape)
                    ),
                    selectedValue = orientationLock,
                    onSelect = viewModel::setOrientationLock,
                    helpText = stringResource(R.string.settings_help_orientation_lock),
                    onResetToDefault = {
                        viewModel.setOrientationLock(AppPreferences.ORIENTATION_LOCK_AUTO)
                    }
                )
            }
            row(
                "ThemeSelector",
                searchAs(
                    R.string.settings_theme, R.string.help_app_theme, R.string.settings_theme_dark, R.string.settings_theme_light,
                    R.string.settings_theme_neon, R.string.settings_theme_pro, R.string.settings_theme_system
                )
            ) {
                val installedThemePackages by remember {
                    ThemePackageRepository.getInstance(context)
                }.installed.collectAsState()
                val themePackageId by viewModel.themePackageId.collectAsState(initial = null)
                ThemeSelector(
                    selected = uiState.themeMode,
                    isProUnlocked = uiState.isProUnlocked,
                    customThemeLibrary = uiState.customThemeLibrary,
                    themePackages = installedThemePackages,
                    activeThemePackageId = themePackageId,
                    onSelected = viewModel::setThemeMode,
                    onThemePackageSelected = { pkg ->
                        if (pkg.spec.requiresPro && !uiState.isProUnlocked) {
                            (context as? Activity)?.let { viewModel.purchasePro(it, source = "theme_package") }
                        } else {
                            viewModel.applyThemePackage(pkg.id, pkg.spec.requiresPro)
                        }
                    },
                    onCustomThemeSelected = { themeId ->
                        viewModel.saveCustomThemeLibrary(
                            uiState.customThemeLibrary.copy(activeThemeId = themeId),
                            activate = true
                        )
                    },
                    onProLockedSelected = {
                        (context as? Activity)?.let { viewModel.purchasePro(it, source = "settings") }
                    }
                )
            }
            row("StoreEntryButton", searchAs(R.string.store_get_more, R.string.settings_theme)) {
                StoreEntryButton(tab = "themes")
            }
            row(
                "LiveThemeBackgroundsToggle",
                searchAs(
                    R.string.settings_live_theme_background, R.string.settings_live_theme_background_desc,
                    R.string.settings_live_theme_background_help
                )
            ) {
                LiveThemeBackgroundsToggle()
            }
            row(
                "theme-manager",
                searchAs(
                    R.string.settings_theme_manager, R.string.theme_manager_default_name, R.string.settings_theme_manager_locked,
                    R.string.settings_theme_manager_desc
                )
            ) {
                SettingsItem(
                    icon = Icons.Rounded.Palette,
                    label = stringResource(R.string.settings_theme_manager),
                    value = if (uiState.isProUnlocked) {
                        if (uiState.customTheme.name == CustomThemeConfig.DEFAULT_NAME) {
                            stringResource(R.string.theme_manager_default_name)
                        } else {
                            uiState.customTheme.name
                        }
                    } else {
                        stringResource(R.string.settings_theme_manager_locked)
                    },
                    onClick = { onOpenThemeManager?.invoke() },
                    helpText = stringResource(R.string.settings_theme_manager_desc),
                    border = BorderStroke(
                        1.dp,
                        MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f)
                    )
                )
            }
            row(
                "keep-screen-on",
                searchAs(R.string.settings_keep_screen_on, R.string.settings_keep_screen_on_desc, R.string.settings_help_keep_screen_on)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.StayPrimaryPortrait,
                    title = stringResource(R.string.settings_keep_screen_on),
                    subtitle = stringResource(R.string.settings_keep_screen_on_desc),
                    checked = uiState.keepScreenOn,
                    onCheckedChange = viewModel::setKeepScreenOn,
                    helpText = stringResource(R.string.settings_help_keep_screen_on),
                    onResetToDefault = { viewModel.setKeepScreenOn(defaults.keepScreenOn) }
                )
            }
            row(
                "emulation-both-orientations",
                searchAs(
                    R.string.settings_emulation_both_orientations, R.string.settings_emulation_both_orientations_desc,
                    R.string.settings_help_emulation_both_orientations
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.ScreenRotation,
                    title = stringResource(R.string.settings_emulation_both_orientations),
                    subtitle = stringResource(R.string.settings_emulation_both_orientations_desc),
                    checked = emulationAllowsBothOrientations,
                    onCheckedChange = viewModel::setEmulationAllowsBothOrientations,
                    helpText = stringResource(R.string.settings_help_emulation_both_orientations),
                    onResetToDefault = { viewModel.setEmulationAllowsBothOrientations(false) }
                )
            }
            row(
                "respect-display-cutout",
                searchAs(
                    R.string.settings_respect_display_cutout, R.string.settings_respect_display_cutout_desc,
                    R.string.settings_help_respect_display_cutout
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.PhoneAndroid,
                    title = stringResource(R.string.settings_respect_display_cutout),
                    subtitle = stringResource(R.string.settings_respect_display_cutout_desc),
                    checked = uiState.respectDisplayCutout,
                    onCheckedChange = viewModel::setRespectDisplayCutout,
                    helpText = stringResource(R.string.settings_help_respect_display_cutout),
                    onResetToDefault = { viewModel.setRespectDisplayCutout(defaults.respectDisplayCutout) }
                )
            }
            row(
                "show-patch-messages",
                searchAs(
                    R.string.settings_show_patch_messages, R.string.settings_show_patch_messages_desc,
                    R.string.settings_help_show_patch_messages
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Info,
                    title = stringResource(R.string.settings_show_patch_messages),
                    subtitle = stringResource(R.string.settings_show_patch_messages_desc),
                    checked = showPatchMessages,
                    onCheckedChange = viewModel::setShowPatchMessages,
                    helpText = stringResource(R.string.settings_help_show_patch_messages),
                    onResetToDefault = { viewModel.setShowPatchMessages(false) }
                )
            }
            row(
                "back-button-exits-game",
                searchAs(
                    R.string.settings_back_button_exits_game, R.string.settings_back_button_exits_game_desc,
                    R.string.settings_help_back_button_exits_game
                )
            ) {
                ToggleItem(
                    icon = Icons.AutoMirrored.Rounded.ExitToApp,
                    title = stringResource(R.string.settings_back_button_exits_game),
                    subtitle = stringResource(R.string.settings_back_button_exits_game_desc),
                    checked = uiState.backButtonExitsGame,
                    onCheckedChange = viewModel::setBackButtonExitsGame,
                    helpText = stringResource(R.string.settings_help_back_button_exits_game),
                    onResetToDefault = { viewModel.setBackButtonExitsGame(defaults.backButtonExitsGame) }
                )
            }
            row(
                "confirm-save-load-actions",
                searchAs(
                    R.string.settings_confirm_save_load_actions, R.string.settings_confirm_save_load_actions_desc,
                    R.string.settings_help_confirm_save_load_actions
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Save,
                    title = stringResource(R.string.settings_confirm_save_load_actions),
                    subtitle = stringResource(R.string.settings_confirm_save_load_actions_desc),
                    checked = uiState.confirmSaveLoadActions,
                    onCheckedChange = viewModel::setConfirmSaveLoadActions,
                    helpText = stringResource(R.string.settings_help_confirm_save_load_actions),
                    onResetToDefault = { viewModel.setConfirmSaveLoadActions(defaults.confirmSaveLoadActions) }
                )
            }
            row(
                "floating-quick-actions",
                searchAs(
                    R.string.settings_floating_quick_actions, R.string.settings_floating_quick_actions_desc,
                    R.string.settings_help_floating_quick_actions
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Save,
                    title = stringResource(R.string.settings_floating_quick_actions),
                    subtitle = stringResource(R.string.settings_floating_quick_actions_desc),
                    checked = floatingQuickActionsEnabled,
                    onCheckedChange = viewModel::setFloatingQuickActionsEnabled,
                    helpText = stringResource(R.string.settings_help_floating_quick_actions),
                    onResetToDefault = { viewModel.setFloatingQuickActionsEnabled(false) }
                )
            }
            row(
                "show-recent-games",
                searchAs(
                    R.string.settings_show_recent_games, R.string.settings_show_recent_games_desc, R.string.settings_help_recent_games
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Visibility,
                    title = stringResource(R.string.settings_show_recent_games),
                    subtitle = stringResource(R.string.settings_show_recent_games_desc),
                    checked = uiState.showRecentGames,
                    onCheckedChange = viewModel::setShowRecentGames,
                    helpText = stringResource(R.string.settings_help_recent_games),
                    onResetToDefault = { viewModel.setShowRecentGames(defaults.showRecentGames) }
                )
            }
            row(
                "show-home-search",
                searchAs(R.string.settings_show_home_search, R.string.settings_show_home_search_desc, R.string.settings_help_home_search)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Search,
                    title = stringResource(R.string.settings_show_home_search),
                    subtitle = stringResource(R.string.settings_show_home_search_desc),
                    checked = uiState.showHomeSearch,
                    onCheckedChange = viewModel::setShowHomeSearch,
                    helpText = stringResource(R.string.settings_help_home_search),
                    onResetToDefault = { viewModel.setShowHomeSearch(defaults.showHomeSearch) }
                )
            }
            row(
                "prefer-english-game-titles",
                searchAs(
                    R.string.settings_prefer_english_game_titles, R.string.settings_prefer_english_game_titles_desc,
                    R.string.settings_help_prefer_english_game_titles
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Language,
                    title = stringResource(R.string.settings_prefer_english_game_titles),
                    subtitle = stringResource(R.string.settings_prefer_english_game_titles_desc),
                    checked = uiState.preferEnglishGameTitles,
                    onCheckedChange = viewModel::setPreferEnglishGameTitles,
                    helpText = stringResource(R.string.settings_help_prefer_english_game_titles),
                    onResetToDefault = { viewModel.setPreferEnglishGameTitles(defaults.preferEnglishGameTitles) }
                )
            }
            row(
                "game-serial-editing",
                searchAs(
                    R.string.settings_game_serial_editing, R.string.settings_game_serial_editing_desc,
                    R.string.settings_help_game_serial_editing
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Numbers,
                    title = stringResource(R.string.settings_game_serial_editing),
                    subtitle = stringResource(R.string.settings_game_serial_editing_desc),
                    checked = gameSerialEditingEnabled,
                    onCheckedChange = viewModel::setGameSerialEditingEnabled,
                    helpText = stringResource(R.string.settings_help_game_serial_editing),
                    onResetToDefault = { viewModel.setGameSerialEditingEnabled(false) }
                )
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.customizationTab() {
    block("ProPromoCard") {
        ProPromoCard(
            variant = ProPromoVariant.THEMES,
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding),
            onLearnMore = onOpenProTab
        )
    }
    block(
        "CustomizationSettingsTab",
        searchAs(
            R.string.settings_customization_grid_size, R.string.settings_customization_library_section,
            R.string.settings_customization_grid_size_help
        ),
        searchAs(
            R.string.settings_customization_background, R.string.settings_customization_background_section,
            R.string.settings_customization_background_presets, R.string.settings_customization_background_help,
            R.string.settings_customization_background_image, R.string.settings_customization_background_gif,
            R.string.settings_customization_background_video, R.string.settings_customization_background_preset_olympus,
            R.string.settings_customization_background_preset_neon_racing,
            R.string.settings_customization_background_preset_tropical_ruins,
            R.string.settings_customization_background_preset_colossus_valley,
            R.string.settings_customization_background_preset_stealth_jungle,
            R.string.settings_customization_background_preset_gothic_city, R.string.settings_customization_background_preset_west_coast,
            R.string.settings_customization_background_preset_samurai_night,
            R.string.settings_customization_background_preset_crystal_pilgrimage
        ),
        searchAs(R.string.settings_customization_background_dim, R.string.help_app_background_dim, R.string.help_app_side_artwork_dim),
        searchAs(R.string.settings_customization_remove_background, R.string.settings_customization_remove_background_desc),
        searchAs(
            R.string.settings_customization_side_artwork, R.string.settings_customization_side_artwork_section,
            R.string.settings_customization_side_artwork_help, R.string.settings_customization_side_artwork_olympus,
            R.string.settings_customization_side_artwork_night_racing, R.string.settings_customization_side_artwork_jungle,
            R.string.settings_customization_side_artwork_colossus, R.string.settings_customization_side_artwork_gothic,
            R.string.settings_customization_side_artwork_stealth, R.string.settings_customization_side_artwork_samurai,
            R.string.settings_customization_side_artwork_west_coast, R.string.settings_customization_side_artwork_crystal,
            R.string.settings_customization_side_artwork_custom
        ),
        searchAs(R.string.settings_customization_side_artwork_import, R.string.settings_customization_side_artwork_import_desc),
        searchAs(R.string.settings_customization_side_artwork_remove, R.string.settings_customization_side_artwork_remove_desc),
        searchAs(
            R.string.settings_customization_drawer_section, R.string.shell_library, R.string.shell_catalog_search, R.string.hub_title,
            R.string.settings_achievements_tab, R.string.profile_title, R.string.nav_play_time, R.string.shell_launch_game,
            R.string.shell_launch_bios, R.string.shell_ps2_mode, R.string.shell_game_settings_manager, R.string.shell_data_transfer,
            R.string.settings_reset_all_action, R.string.shell_memory_cards, R.string.shell_texture_manager,
            R.string.shell_cheat_manager, R.string.shell_save_states, R.string.shell_supported_formats, R.string.feedback_title,
            R.string.discord_title, R.string.settings_customization_drawer_summary
        ),
        searchAs(R.string.settings_customization_drawer_style),
        searchAs(
            R.string.settings_customization_touch_controls_style, R.string.settings_customization_touch_controls_section,
            R.string.settings_customization_touch_controls_help, R.string.settings_customization_touch_style_classic,
            R.string.settings_customization_touch_style_glass, R.string.settings_customization_touch_style_neon,
            R.string.settings_customization_touch_style_arcade, R.string.settings_customization_touch_style_minimal
        ),
        searchAs(
            R.string.settings_customization_touch_press_effect, R.string.settings_customization_touch_press_effect_help,
            R.string.settings_customization_touch_press_effect_grow, R.string.settings_customization_touch_press_effect_shrink,
            R.string.settings_customization_touch_press_effect_spring, R.string.settings_customization_touch_press_effect_glow
        ),
        searchAs(R.string.touch_control_creator_settings_entry, R.string.touch_control_creator_settings_desc),
        searchAs(
            R.string.settings_customization_font, R.string.settings_customization_text_section,
            R.string.settings_customization_font_help, R.string.settings_customization_font_system,
            R.string.settings_customization_font_custom
        ),
        searchAs(
            R.string.settings_customization_import_font, R.string.settings_customization_import_font_help,
            R.string.settings_customization_import_font_desc
        ),
        searchAs(R.string.settings_customization_remove_font, R.string.settings_customization_remove_font_desc),
        searchAs(R.string.settings_customization_font_size, R.string.settings_customization_font_size_help),
        searchAs(R.string.settings_customization_interface_scale, R.string.settings_customization_interface_scale_help),
        searchAs(
            R.string.settings_customization_music_section, R.string.settings_customization_music_desc,
            R.string.settings_customization_music_help, R.string.settings_customization_sound_file,
            R.string.settings_customization_sound_volume, R.string.ui_sound_preset_custom
        ),
        searchAs(
            R.string.settings_customization_click_sound_section, R.string.settings_customization_click_sound_desc,
            R.string.settings_customization_click_sound_help, R.string.settings_customization_sound_file,
            R.string.settings_customization_sound_volume, R.string.ui_sound_preset_custom
        ),
        searchAs(
            R.string.settings_customization_menu_sound_section, R.string.settings_customization_menu_sound_desc,
            R.string.settings_customization_menu_sound_help, R.string.settings_customization_sound_file,
            R.string.settings_customization_sound_volume, R.string.ui_sound_preset_custom
        ),
        searchAs(R.string.settings_customization_reset, R.string.settings_customization_reset_desc)
    ) {
        CustomizationSettingsTab(
            uiState = uiState,
            onPickBackground = launchHomeBackgroundPicker,
            onPickSideArtwork = launchSideArtworkPicker,
            onPickCustomFont = launchCustomFontPicker,
            onPickCustomSound = launchCustomSoundPicker,
            onOpenTouchControlCreator = onOpenTouchControlCreator,
            viewModel = viewModel
        )
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.gameMenuTab() {
    block(
        "GameMenuSettingsTab",
        searchAs(R.string.game_menu_edge_handle, R.string.game_menu_edge_handle_desc, R.string.game_menu_edge_handle_help),
        searchAs(
            R.string.game_menu_handle_style, R.string.game_menu_handle_style_pill, R.string.game_menu_handle_style_glass,
            R.string.game_menu_handle_style_neon, R.string.game_menu_handle_style_tab, R.string.game_menu_handle_style_dots
        ),
        searchAs(
            R.string.game_menu_handle_gestures, R.string.game_menu_handle_gestures_tap_dock,
            R.string.game_menu_handle_gestures_pull_dock, R.string.game_menu_handle_gestures_menu_only,
            R.string.game_menu_handle_gestures_dock_only, R.string.game_menu_handle_gestures_help
        ),
        searchAs(R.string.game_dock_actions_title, R.string.game_dock_actions_desc),
        searchAs(R.string.game_menu_handle_side, R.string.game_menu_handle_side_right, R.string.game_menu_handle_side_left),
        searchAs(R.string.game_menu_handle_size),
        searchAs(R.string.game_menu_handle_opacity),
        searchAs(
            R.string.settings_game_menu_tabs_section, R.string.emulation_session_tab, R.string.settings_controls_tab,
            R.string.settings_emulation_tab, R.string.emulation_cheats_title, R.string.emulation_shaders_tab,
            R.string.emulation_drivers_tab, R.string.settings_graphics_tab, R.string.settings_fixes_tab,
            R.string.emulation_achievements_tab
        ),
        searchAs(
            R.string.settings_game_menu_layout_section, R.string.settings_game_menu_section_save_states,
            R.string.settings_game_menu_section_auto_save, R.string.settings_game_menu_section_quick_actions,
            R.string.settings_game_menu_section_automation, R.string.settings_game_menu_section_game_profile,
            R.string.settings_game_menu_section_controls_general, R.string.settings_game_menu_section_shaders,
            R.string.settings_game_menu_section_drivers, R.string.settings_game_menu_section_graphics_display,
            R.string.settings_touch_controls_section, R.string.settings_gamepad_controls_section, R.string.emulation_performance_stats,
            R.string.settings_enable_cheats
        ),
        searchAs(R.string.settings_game_menu_reset, R.string.settings_game_menu_full_reset_desc)
    ) {
        GameMenuSettingsTab(uiState = uiState, viewModel = viewModel)
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.graphicsTab() {
    section("graphics", R.string.settings_graphics) {
        with(env) {
            row(
                "renderer",
                searchAs(
                    R.string.settings_renderer, R.string.settings_renderer_opengl, R.string.settings_renderer_vulkan,
                    R.string.settings_renderer_software, R.string.settings_help_renderer
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_renderer),
                    options = listOf(
                        12 to stringResource(R.string.settings_renderer_opengl),
                        14 to stringResource(R.string.settings_renderer_vulkan),
                        13 to stringResource(R.string.settings_renderer_software)
                    ),
                    selectedValue = uiState.renderer,
                    onSelect = viewModel::setRenderer,
                    helpText = stringResource(R.string.settings_help_renderer),
                    onResetToDefault = { viewModel.setRenderer(defaults.renderer) }
                )
            }
            if (customGpuDriversSupported) {
                row("gpu-driver-manager-title", searchAs(R.string.settings_gpu_driver_manager_title, R.string.settings_gpu_driver_system)) {
                    val activeDriverName = uiState.customDriverPath
                        ?.takeIf { uiState.gpuDriverType == 1 }
                        ?.let { java.io.File(it).parentFile?.name ?: java.io.File(it).name }
                    SettingsItem(
                        icon = Icons.Rounded.Tune,
                        label = stringResource(R.string.settings_gpu_driver_manager_title),
                        value = activeDriverName ?: stringResource(R.string.settings_gpu_driver_system),
                        onClick = onOpenGpuDriverManager ?: {}
                    )
                }
            }
            if (FrameGenerationManager.supportsCurrentHardware()) {
                row("frame-generation-title", searchAs(R.string.frame_generation_title, R.string.frame_generation_settings_value)) {
                    SettingsItem(
                        icon = Icons.Rounded.AutoAwesome,
                        label = stringResource(R.string.frame_generation_title),
                        value = stringResource(R.string.frame_generation_settings_value),
                        onClick = onOpenFrameGeneration ?: {}
                    )
                }
            }
            if (GpuHardwareProfiles.isMediaTekHardware() &&
                mediatekAngleAvailable
            ) {
                row(
                    "mediatek-angle-opengl",
                    searchAs(
                        R.string.settings_mediatek_angle_opengl, R.string.settings_mediatek_angle_opengl_desc,
                        R.string.settings_help_mediatek_angle_opengl
                    )
                ) {
                    ToggleItem(
                        icon = Icons.Rounded.SettingsSuggest,
                        title = stringResource(R.string.settings_mediatek_angle_opengl),
                        subtitle = stringResource(R.string.settings_mediatek_angle_opengl_desc),
                        checked = uiState.mediatekAngleOpenGl,
                        onCheckedChange = viewModel::setMediatekAngleOpenGl,
                        helpText = stringResource(R.string.settings_help_mediatek_angle_opengl),
                        onResetToDefault = { viewModel.setMediatekAngleOpenGl(false) }
                    )
                }
            }
            row("upscale", searchAs(R.string.settings_upscale, R.string.settings_upscale_native, R.string.settings_help_upscale)) {
                val maxUpscaleMultiplier = remember(uiState.renderer) {
                    EmulatorBridge.getMaxUpscaleMultiplier(uiState.renderer)
                }
                val nativeUpscaleLabel = stringResource(R.string.settings_upscale_native)
                ChoiceSection(
                    title = stringResource(R.string.settings_upscale),
                    options = buildUpscaleOptions(nativeUpscaleLabel, maxUpscaleMultiplier),
                    selectedValue = upscaleMultiplierValue(uiState.upscaleMultiplier),
                    onSelect = { viewModel.setUpscaleMultiplier(upscaleKeyToMultiplier(it)) },
                    helpText = stringResource(R.string.settings_help_upscale),
                    onResetToDefault = { viewModel.setUpscaleMultiplier(defaults.upscaleMultiplier) }
                )
            }
            row(
                "display-resolution",
                searchAs(
                    R.string.settings_display_resolution, R.string.settings_display_resolution_screen,
                    R.string.settings_help_display_resolution
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_display_resolution),
                    options = DisplayResolution.options(stringResource(R.string.settings_display_resolution_screen)),
                    selectedValue = uiState.displayResolution,
                    onSelect = viewModel::setDisplayResolution,
                    helpText = stringResource(R.string.settings_help_display_resolution),
                    onResetToDefault = { viewModel.setDisplayResolution(defaults.displayResolution) }
                )
            }
            row(
                "aspect-ratio",
                searchAs(
                    R.string.settings_aspect_ratio, R.string.settings_aspect_ratio_auto, R.string.settings_aspect_ratio_43,
                    R.string.settings_aspect_ratio_169, R.string.settings_aspect_ratio_107, R.string.settings_aspect_ratio_219,
                    R.string.settings_aspect_ratio_209, R.string.settings_aspect_ratio_1959, R.string.emulation_aspect_stretch,
                    R.string.settings_help_aspect_ratio
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_aspect_ratio),
                    options = listOf(
                        1 to stringResource(R.string.settings_aspect_ratio_auto),
                        2 to stringResource(R.string.settings_aspect_ratio_43),
                        3 to stringResource(R.string.settings_aspect_ratio_169),
                        4 to stringResource(R.string.settings_aspect_ratio_107),
                        5 to stringResource(R.string.settings_aspect_ratio_219),
                        6 to stringResource(R.string.settings_aspect_ratio_209),
                        7 to stringResource(R.string.settings_aspect_ratio_1959),
                        0 to stringResource(R.string.emulation_aspect_stretch)
                    ),
                    selectedValue = uiState.aspectRatio,
                    onSelect = viewModel::setAspectRatio,
                    helpText = stringResource(R.string.settings_help_aspect_ratio),
                    onResetToDefault = { viewModel.setAspectRatio(defaults.aspectRatio) }
                )
            }
            row(
                "emulation-local-multiplayer-title",
                searchAs(
                    R.string.emulation_local_multiplayer_title, R.string.emulation_local_multiplayer_off,
                    R.string.emulation_local_multiplayer_side_by_side, R.string.emulation_local_multiplayer_stacked,
                    R.string.emulation_local_multiplayer_crop, R.string.emulation_local_multiplayer_crop_swapped,
                    R.string.emulation_local_multiplayer_help
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.emulation_local_multiplayer_title),
                    options = listOf(
                        AppPreferences.LOCAL_MULTIPLAYER_OFF to stringResource(R.string.emulation_local_multiplayer_off),
                        AppPreferences.LOCAL_MULTIPLAYER_SIDE_BY_SIDE to stringResource(R.string.emulation_local_multiplayer_side_by_side),
                        AppPreferences.LOCAL_MULTIPLAYER_STACKED to stringResource(R.string.emulation_local_multiplayer_stacked),
                        AppPreferences.LOCAL_MULTIPLAYER_HORIZONTAL_CROP to stringResource(R.string.emulation_local_multiplayer_crop),
                        AppPreferences.LOCAL_MULTIPLAYER_HORIZONTAL_CROP_SWAPPED to stringResource(R.string.emulation_local_multiplayer_crop_swapped)
                    ),
                    selectedValue = uiState.localMultiplayerMode,
                    onSelect = viewModel::setLocalMultiplayerMode,
                    helpText = stringResource(R.string.emulation_local_multiplayer_help),
                    onResetToDefault = {
                        viewModel.setLocalMultiplayerMode(AppPreferences.LOCAL_MULTIPLAYER_OFF)
                    }
                )
            }
            row(
                "display-crop",
                searchAs(
                    R.string.settings_display_crop, R.string.settings_display_crop_off, R.string.settings_display_crop_thin,
                    R.string.settings_display_crop_safe, R.string.settings_display_crop_custom, R.string.settings_help_display_crop
                )
            ) {
                val crop = uiState.displayCrop
                val cropPreset = when (crop) {
                    DisplayCrop.None -> 0
                    DisplayCrop.ThinEdges -> 2
                    DisplayCrop.SafeEdges -> 4
                    else -> -1
                }
                ChoiceSection(
                    title = stringResource(R.string.settings_display_crop),
                    options = listOf(
                        0 to stringResource(R.string.settings_display_crop_off),
                        2 to stringResource(R.string.settings_display_crop_thin),
                        4 to stringResource(R.string.settings_display_crop_safe),
                        -1 to stringResource(R.string.settings_display_crop_custom)
                    ),
                    selectedValue = cropPreset,
                    onSelect = { preset ->
                        when (preset) {
                            0 -> viewModel.setDisplayCrop(DisplayCrop.None)
                            2 -> viewModel.setDisplayCrop(DisplayCrop.ThinEdges)
                            4 -> viewModel.setDisplayCrop(DisplayCrop.SafeEdges)
                        }
                    },
                    helpText = stringResource(R.string.settings_help_display_crop),
                    onResetToDefault = { viewModel.setDisplayCrop(DisplayCrop.ThinEdges) }
                )
            }
            row(
                "display-crop-left",
                searchAs(R.string.settings_display_crop_left, R.string.settings_help_display_crop),
                searchAs(R.string.settings_display_crop_top, R.string.settings_help_display_crop),
                searchAs(R.string.settings_display_crop_right, R.string.settings_help_display_crop),
                searchAs(R.string.settings_display_crop_bottom, R.string.settings_help_display_crop)
            ) {
                val crop = uiState.displayCrop
                listOf(
                    Triple(R.string.settings_display_crop_left, crop.left) { value: Int -> crop.copy(left = value) },
                    Triple(R.string.settings_display_crop_top, crop.top) { value: Int -> crop.copy(top = value) },
                    Triple(R.string.settings_display_crop_right, crop.right) { value: Int -> crop.copy(right = value) },
                    Triple(R.string.settings_display_crop_bottom, crop.bottom) { value: Int -> crop.copy(bottom = value) }
                ).forEach { (titleRes, pixels, update) ->
                    val pixelsUnit = stringResource(R.string.settings_display_crop_pixels_unit)
                    SliderItem(
                        icon = Icons.Rounded.Tune,
                        title = stringResource(titleRes),
                        subtitle = "$pixels $pixelsUnit",
                        value = pixels.toFloat(),
                        range = DisplayCrop.MIN_PIXELS.toFloat()..DisplayCrop.MAX_PIXELS.toFloat(),
                        steps = DisplayCrop.MAX_PIXELS - DisplayCrop.MIN_PIXELS - 1,
                        onValueChange = { viewModel.setDisplayCrop(update(it.roundToInt())) },
                        valueLabel = { "${it.roundToInt()} $pixelsUnit" },
                        helpText = stringResource(R.string.settings_help_display_crop),
                        onResetToDefault = { viewModel.setDisplayCrop(update(0)) }
                    )
                }
            }
            row(
                "retroarch-shaders",
                searchAs(
                    R.string.settings_retroarch_shaders, R.string.settings_retroarch_shaders_desc,
                    R.string.settings_help_retroarch_shaders
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.AutoFixHigh,
                    title = stringResource(R.string.settings_retroarch_shaders),
                    subtitle = stringResource(R.string.settings_retroarch_shaders_desc),
                    checked = uiState.shaderChainEnabled,
                    onCheckedChange = viewModel::setShaderChainEnabled,
                    helpText = stringResource(R.string.settings_help_retroarch_shaders),
                    onResetToDefault = { viewModel.setShaderChainEnabled(false) }
                )
            }
            row("shader-preset", searchAs(R.string.settings_shader_preset, R.string.settings_help_shader_preset)) {
                ShaderPresetSelector(
                    title = stringResource(R.string.settings_shader_preset),
                    presets = uiState.shaderPresets,
                    selectedPath = uiState.shaderChainPreset,
                    onSelect = viewModel::setShaderChainPreset,
                    onRemove = viewModel::removeShaderPresets,
                    helpText = stringResource(R.string.settings_help_shader_preset),
                )
            }
            row("ShaderPackDownloadItem", searchAs(R.string.settings_shader_pack_download, R.string.settings_shader_pack_download_desc)) {
                ShaderPackDownloadItem(
                    installed = uiState.isShaderPackInstalled,
                    busy = uiState.isShaderPackBusy,
                    progress = uiState.shaderPackProgress,
                    onClick = viewModel::downloadOfficialShaderPack
                )
            }
            row("shader-pack-import", searchAs(R.string.settings_shader_pack_import, R.string.settings_shader_pack_import_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.FolderOpen,
                    label = stringResource(R.string.settings_shader_pack_import),
                    value = stringResource(R.string.settings_shader_pack_import_desc),
                    onClick = launchShaderPackPicker
                )
            }
            row(
                "anisotropic-filtering",
                searchAs(
                    R.string.settings_anisotropic_filtering, R.string.settings_aniso_off, R.string.settings_help_anisotropic_filtering
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_anisotropic_filtering),
                    options = listOf(
                        0 to stringResource(R.string.settings_aniso_off),
                        2 to "2x",
                        4 to "4x",
                        8 to "8x",
                        16 to "16x"
                    ),
                    selectedValue = uiState.anisotropicFiltering,
                    onSelect = viewModel::setAnisotropicFiltering,
                    helpText = stringResource(R.string.settings_help_anisotropic_filtering),
                    onResetToDefault = { viewModel.setAnisotropicFiltering(defaults.anisotropicFiltering) }
                )
            }
            row("fxaa", searchAs(R.string.settings_fxaa, R.string.settings_fxaa_desc, R.string.settings_help_fxaa)) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_fxaa),
                    subtitle = stringResource(R.string.settings_fxaa_desc),
                    checked = uiState.enableFxaa,
                    onCheckedChange = viewModel::setEnableFxaa,
                    helpText = stringResource(R.string.settings_help_fxaa),
                    onResetToDefault = { viewModel.setEnableFxaa(defaults.enableFxaa) }
                )
            }
            row(
                "sgsr",
                searchAs(
                    R.string.settings_sgsr, R.string.settings_sgsr_off, R.string.settings_sgsr_quality, R.string.settings_sgsr_balanced,
                    R.string.settings_sgsr_performance, R.string.settings_help_sgsr
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_sgsr),
                    options = sgsrModeOptions(),
                    selectedValue = uiState.sgsrMode,
                    onSelect = viewModel::setSgsrMode,
                    helpText = stringResource(R.string.settings_help_sgsr),
                    onResetToDefault = { viewModel.setSgsrMode(defaults.sgsrMode) }
                )
            }
            row(
                "cas",
                searchAs(
                    R.string.settings_cas, R.string.settings_cas_mode_off, R.string.settings_cas_mode_sharpen_only,
                    R.string.settings_cas_mode_sharpen_resize, R.string.settings_help_cas
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_cas),
                    options = casModeOptions(),
                    selectedValue = uiState.casMode,
                    onSelect = viewModel::setCasMode,
                    helpText = stringResource(R.string.settings_help_cas),
                    onResetToDefault = { viewModel.setCasMode(defaults.casMode) }
                )
            }
            shownIf(uiState.casMode != 0, by = "cas") {
                row("cas-sharpness", searchAs(R.string.settings_cas_sharpness, R.string.settings_help_cas_sharpness)) {
                    SliderItem(
                        icon = Icons.Rounded.GraphicEq,
                        title = stringResource(R.string.settings_cas_sharpness),
                        subtitle = stringResource(
                            R.string.settings_cas_sharpness_value,
                            uiState.casSharpness
                        ),
                        value = uiState.casSharpness.toFloat(),
                        range = 0f..100f,
                        steps = 99,
                        onValueChange = { viewModel.setCasSharpness(it.toInt()) },
                        helpText = stringResource(R.string.settings_help_cas_sharpness),
                        onResetToDefault = { viewModel.setCasSharpness(defaults.casSharpness) }
                    )
                }
            }
            row(
                "tv-shader",
                searchAs(
                    R.string.settings_tv_shader, R.string.settings_tv_shader_none, R.string.settings_tv_shader_scanline,
                    R.string.settings_tv_shader_diagonal, R.string.settings_tv_shader_triangular, R.string.settings_tv_shader_wave,
                    R.string.settings_tv_shader_lottes_crt, R.string.settings_tv_shader_4x_rgss, R.string.settings_tv_shader_nx_agss,
                    R.string.settings_help_tv_shader
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_tv_shader),
                    options = tvShaderOptions(),
                    selectedValue = uiState.tvShader,
                    onSelect = viewModel::setTvShader,
                    helpText = stringResource(R.string.settings_help_tv_shader),
                    onResetToDefault = { viewModel.setTvShader(defaults.tvShader) }
                )
            }
        }
    }
    section("rendering-section", R.string.settings_rendering_section) {
        with(env) {
            row(
                "hw-download-mode",
                searchAs(
                    R.string.settings_hw_download_mode, R.string.settings_hw_download_mode_accurate,
                    R.string.settings_hw_download_mode_force_full, R.string.settings_hw_download_mode_no_readbacks,
                    R.string.settings_hw_download_mode_unsynchronized, R.string.settings_hw_download_mode_disabled,
                    R.string.settings_hw_download_mode_asynchronous, R.string.settings_help_hw_download_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_hw_download_mode),
                    options = hwDownloadModeOptions(),
                    selectedValue = uiState.hwDownloadMode,
                    onSelect = viewModel::setHwDownloadMode,
                    helpText = stringResource(R.string.settings_help_hw_download_mode),
                    onResetToDefault = { viewModel.setHwDownloadMode(defaults.hwDownloadMode) }
                )
            }
            row("hw-download-mode-desc") {
                SettingsInlineNote(
                    text = stringResource(R.string.settings_hw_download_mode_desc)
                )
            }
            row(
                "blending-accuracy",
                searchAs(
                    R.string.settings_blending_accuracy, R.string.settings_blending_accuracy_minimum,
                    R.string.settings_blending_accuracy_basic, R.string.settings_blending_accuracy_medium,
                    R.string.settings_blending_accuracy_high, R.string.settings_blending_accuracy_full,
                    R.string.settings_blending_accuracy_maximum, R.string.settings_help_blending_accuracy
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_blending_accuracy),
                    options = blendingAccuracyOptions(),
                    selectedValue = uiState.blendingAccuracy,
                    onSelect = viewModel::setBlendingAccuracy,
                    helpText = stringResource(R.string.settings_help_blending_accuracy),
                    onResetToDefault = {
                        viewModel.setBlendingAccuracy(defaults.blendingAccuracy)
                    }
                )
            }
            row(
                "texture-preloading",
                searchAs(
                    R.string.settings_texture_preloading, R.string.settings_texture_preloading_none,
                    R.string.settings_texture_preloading_partial, R.string.settings_texture_preloading_full,
                    R.string.settings_help_texture_preloading
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_texture_preloading),
                    options = texturePreloadingOptions(),
                    selectedValue = uiState.texturePreloading,
                    onSelect = viewModel::setTexturePreloading,
                    helpText = stringResource(R.string.settings_help_texture_preloading),
                    onResetToDefault = { viewModel.setTexturePreloading(defaults.texturePreloading) }
                )
            }
            row(
                "bilinear-filtering",
                searchAs(
                    R.string.settings_bilinear_filtering, R.string.settings_bilinear_filtering_nearest,
                    R.string.settings_bilinear_filtering_forced, R.string.settings_bilinear_filtering_ps2,
                    R.string.settings_bilinear_filtering_no_sprite, R.string.settings_help_bilinear_filtering
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_bilinear_filtering),
                    options = bilinearFilteringOptions(),
                    selectedValue = uiState.textureFiltering,
                    onSelect = viewModel::setTextureFiltering,
                    helpText = stringResource(R.string.settings_help_bilinear_filtering),
                    onResetToDefault = { viewModel.setTextureFiltering(defaults.textureFiltering) }
                )
            }
            row(
                "trilinear-filtering",
                searchAs(
                    R.string.settings_trilinear_filtering, R.string.settings_trilinear_filtering_auto,
                    R.string.settings_trilinear_filtering_off, R.string.settings_trilinear_filtering_ps2,
                    R.string.settings_trilinear_filtering_forced, R.string.settings_help_trilinear_filtering
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_trilinear_filtering),
                    options = trilinearFilteringOptions(),
                    selectedValue = uiState.trilinearFiltering,
                    onSelect = viewModel::setTrilinearFiltering,
                    helpText = stringResource(R.string.settings_help_trilinear_filtering),
                    onResetToDefault = { viewModel.setTrilinearFiltering(defaults.trilinearFiltering) }
                )
            }
            row(
                "hw-mipmapping",
                searchAs(R.string.settings_hw_mipmapping, R.string.settings_hw_mipmapping_desc, R.string.settings_help_hw_mipmapping)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_hw_mipmapping),
                    subtitle = stringResource(R.string.settings_hw_mipmapping_desc),
                    checked = uiState.enableHwMipmapping,
                    onCheckedChange = viewModel::setEnableHwMipmapping,
                    helpText = stringResource(R.string.settings_help_hw_mipmapping),
                    onResetToDefault = { viewModel.setEnableHwMipmapping(defaults.enableHwMipmapping) }
                )
            }
            row("hw-rov", searchAs(R.string.settings_hw_rov, R.string.settings_hw_rov_desc, R.string.settings_help_hw_rov)) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_hw_rov),
                    subtitle = stringResource(R.string.settings_hw_rov_desc),
                    checked = uiState.hwRov,
                    onCheckedChange = viewModel::setHwRov,
                    helpText = stringResource(R.string.settings_help_hw_rov),
                    onResetToDefault = { viewModel.setHwRov(defaults.hwRov) }
                )
            }
        }
    }
    section("emulation-screen-tab", R.string.emulation_screen_tab) {
        with(env) {
            row("shadeboost-brightness", searchAs(R.string.settings_shadeboost_brightness, R.string.settings_help_shadeboost_brightness)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_shadeboost_brightness),
                    subtitle = uiState.shadeBoostBrightness.toString(),
                    valueLabel = { it.roundToInt().toString() },
                    value = uiState.shadeBoostBrightness.toFloat(),
                    range = 1f..100f,
                    steps = 98,
                    onValueChange = { viewModel.setShadeBoostBrightness(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_shadeboost_brightness),
                    onResetToDefault = { viewModel.setShadeBoostBrightness(defaults.shadeBoostBrightness) }
                )
            }
            row("shadeboost-contrast", searchAs(R.string.settings_shadeboost_contrast, R.string.settings_help_shadeboost_contrast)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_shadeboost_contrast),
                    subtitle = uiState.shadeBoostContrast.toString(),
                    valueLabel = { it.roundToInt().toString() },
                    value = uiState.shadeBoostContrast.toFloat(),
                    range = 1f..100f,
                    steps = 98,
                    onValueChange = { viewModel.setShadeBoostContrast(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_shadeboost_contrast),
                    onResetToDefault = { viewModel.setShadeBoostContrast(defaults.shadeBoostContrast) }
                )
            }
            row("shadeboost-saturation", searchAs(R.string.settings_shadeboost_saturation, R.string.settings_help_shadeboost_saturation)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_shadeboost_saturation),
                    subtitle = uiState.shadeBoostSaturation.toString(),
                    valueLabel = { it.roundToInt().toString() },
                    value = uiState.shadeBoostSaturation.toFloat(),
                    range = 1f..100f,
                    steps = 98,
                    onValueChange = { viewModel.setShadeBoostSaturation(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_shadeboost_saturation),
                    onResetToDefault = { viewModel.setShadeBoostSaturation(defaults.shadeBoostSaturation) }
                )
            }
            row("shadeboost-gamma", searchAs(R.string.settings_shadeboost_gamma, R.string.settings_help_shadeboost_gamma)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_shadeboost_gamma),
                    subtitle = uiState.shadeBoostGamma.toString(),
                    valueLabel = { it.roundToInt().toString() },
                    value = uiState.shadeBoostGamma.toFloat(),
                    range = 1f..100f,
                    steps = 98,
                    onValueChange = { viewModel.setShadeBoostGamma(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_shadeboost_gamma),
                    onResetToDefault = { viewModel.setShadeBoostGamma(defaults.shadeBoostGamma) }
                )
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.audioTab() {
    section("audio-control", R.string.settings_audio_control) {
        with(env) {
            row(
                "audio-mute",
                searchAs(R.string.settings_audio_mute, R.string.settings_audio_mute_desc, R.string.settings_help_audio_mute)
            ) {
                ToggleItem(
                    icon = Icons.AutoMirrored.Rounded.VolumeOff,
                    title = stringResource(R.string.settings_audio_mute),
                    subtitle = stringResource(R.string.settings_audio_mute_desc),
                    checked = uiState.audioMuted,
                    onCheckedChange = viewModel::setAudioMuted,
                    helpText = stringResource(R.string.settings_help_audio_mute),
                    onResetToDefault = { viewModel.setAudioMuted(defaults.audioMuted) }
                )
            }
            row("audio-volume", searchAs(R.string.settings_audio_volume, R.string.settings_help_audio_volume)) {
                SliderItem(
                    icon = Icons.AutoMirrored.Rounded.VolumeUp,
                    title = stringResource(R.string.settings_audio_volume),
                    subtitle = "${uiState.audioVolume}%",
                    value = uiState.audioVolume.toFloat(),
                    range = AudioDefaults.VOLUME_MIN.toFloat()..AudioDefaults.VOLUME_MAX.toFloat(),
                    steps = 0,
                    onValueChange = { viewModel.setAudioVolume(it.roundToInt()) },
                    valueLabel = { "${it.roundToInt()}%" },
                    helpText = stringResource(R.string.settings_help_audio_volume),
                    onResetToDefault = { viewModel.setAudioVolume(defaults.audioVolume) }
                )
            }
            row(
                "audio-fast-forward-volume",
                searchAs(R.string.settings_audio_fast_forward_volume, R.string.settings_help_audio_fast_forward_volume)
            ) {
                SliderItem(
                    icon = Icons.Rounded.FastForward,
                    title = stringResource(R.string.settings_audio_fast_forward_volume),
                    subtitle = "${uiState.audioFastForwardVolume}%",
                    value = uiState.audioFastForwardVolume.toFloat(),
                    range = AudioDefaults.VOLUME_MIN.toFloat()..AudioDefaults.VOLUME_MAX.toFloat(),
                    steps = 0,
                    onValueChange = { viewModel.setAudioFastForwardVolume(it.roundToInt()) },
                    valueLabel = { "${it.roundToInt()}%" },
                    helpText = stringResource(R.string.settings_help_audio_fast_forward_volume),
                    onResetToDefault = { viewModel.setAudioFastForwardVolume(defaults.audioFastForwardVolume) }
                )
            }
        }
    }
    section("audio-processing", R.string.settings_audio_processing) {
        with(env) {
            row(
                "audio-backend",
                searchAs(
                    R.string.settings_audio_backend, R.string.settings_audio_backend_aaudio, R.string.settings_audio_backend_opensles,
                    R.string.settings_help_audio_backend
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_audio_backend),
                    options = audioBackendOptions(),
                    selectedValue = uiState.audioBackend,
                    onSelect = viewModel::setAudioBackend,
                    helpText = stringResource(R.string.settings_help_audio_backend),
                    onResetToDefault = { viewModel.setAudioBackend(defaults.audioBackend) }
                )
            }
            row(
                "audio-lightweight-spu2",
                searchAs(
                    R.string.settings_audio_lightweight_spu2, R.string.settings_audio_lightweight_spu2_desc,
                    R.string.settings_help_audio_lightweight_spu2
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Bolt,
                    title = stringResource(R.string.settings_audio_lightweight_spu2),
                    subtitle = stringResource(R.string.settings_audio_lightweight_spu2_desc),
                    checked = uiState.audioLightweightSpu2,
                    onCheckedChange = viewModel::setAudioLightweightSpu2,
                    helpText = stringResource(R.string.settings_help_audio_lightweight_spu2),
                    onResetToDefault = {
                        viewModel.setAudioLightweightSpu2(defaults.audioLightweightSpu2)
                    }
                )
            }
            shownIf(!uiState.audioLightweightSpu2, by = "audio-lightweight-spu2") {
                row(
                    "audio-interpolation",
                    searchAs(
                        R.string.settings_audio_interpolation, R.string.settings_audio_interpolation_nearest,
                        R.string.settings_audio_interpolation_linear, R.string.settings_audio_interpolation_gaussian,
                        R.string.settings_audio_interpolation_cubic, R.string.settings_help_audio_interpolation
                    )
                ) {
                    ChoiceSection(
                        title = stringResource(R.string.settings_audio_interpolation),
                        options = audioInterpolationOptions(),
                        selectedValue = uiState.audioInterpolation,
                        onSelect = viewModel::setAudioInterpolation,
                        helpText = stringResource(R.string.settings_help_audio_interpolation),
                        onResetToDefault = { viewModel.setAudioInterpolation(defaults.audioInterpolation) }
                    )
                }
                row(
                    "audio-sync-mode",
                    searchAs(
                        R.string.settings_audio_sync_mode, R.string.settings_audio_sync_time_stretch,
                        R.string.settings_audio_sync_disabled, R.string.settings_help_audio_sync_mode
                    )
                ) {
                    ChoiceSection(
                        title = stringResource(R.string.settings_audio_sync_mode),
                        options = audioSyncModeOptions(),
                        selectedValue = uiState.audioSyncMode,
                        onSelect = viewModel::setAudioSyncMode,
                        helpText = stringResource(R.string.settings_help_audio_sync_mode),
                        onResetToDefault = { viewModel.setAudioSyncMode(defaults.audioSyncMode) }
                    )
                }
            }
            row("audio-buffer-size", searchAs(R.string.settings_audio_buffer_size, R.string.settings_help_audio_buffer_size)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_audio_buffer_size),
                    subtitle = "${uiState.audioBufferMs} ms",
                    value = uiState.audioBufferMs.toFloat(),
                    range = AudioDefaults.BUFFER_MS_MIN.toFloat()..AudioDefaults.BUFFER_MS_MAX.toFloat(),
                    steps = 0,
                    onValueChange = {
                        val rounded = ((it / 10f).roundToInt() * 10)
                        viewModel.setAudioBufferMs(rounded)
                    },
                    valueLabel = { "${((it / 10f).roundToInt() * 10)} ms" },
                    helpText = stringResource(R.string.settings_help_audio_buffer_size),
                    onResetToDefault = { viewModel.setAudioBufferMs(defaults.audioBufferMs) }
                )
            }
            row(
                "audio-minimal-latency",
                searchAs(
                    R.string.settings_audio_minimal_latency, R.string.settings_audio_minimal_latency_desc,
                    R.string.settings_help_audio_minimal_latency
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_audio_minimal_latency),
                    subtitle = stringResource(R.string.settings_audio_minimal_latency_desc),
                    checked = uiState.audioMinimalOutputLatency,
                    onCheckedChange = viewModel::setAudioMinimalOutputLatency,
                    helpText = stringResource(R.string.settings_help_audio_minimal_latency),
                    onResetToDefault = {
                        viewModel.setAudioMinimalOutputLatency(defaults.audioMinimalOutputLatency)
                    }
                )
            }
            shownIf(!uiState.audioMinimalOutputLatency, by = "audio-minimal-latency") {
                row("audio-output-latency", searchAs(R.string.settings_audio_output_latency, R.string.settings_help_audio_output_latency)) {
                    SliderItem(
                        icon = Icons.Rounded.Speed,
                        title = stringResource(R.string.settings_audio_output_latency),
                        subtitle = "${uiState.audioOutputLatencyMs} ms",
                        value = uiState.audioOutputLatencyMs.toFloat(),
                        range = AudioDefaults.OUTPUT_LATENCY_MS_MIN.toFloat()..
                            AudioDefaults.OUTPUT_LATENCY_MS_MAX.toFloat(),
                        steps = 0,
                        onValueChange = { viewModel.setAudioOutputLatencyMs(it.roundToInt()) },
                        valueLabel = { "${it.roundToInt()} ms" },
                        helpText = stringResource(R.string.settings_help_audio_output_latency),
                        onResetToDefault = {
                            viewModel.setAudioOutputLatencyMs(defaults.audioOutputLatencyMs)
                        }
                    )
                }
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.controlsTab() {
    block("ProPromoCard") {
        ProPromoCard(
            variant = ProPromoVariant.CONTROLS,
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding),
            onLearnMore = onOpenProTab
        )
    }
    val touch = "edit-global-controls" !in env.absentRows
    section("touch-controls", if (touch) R.string.settings_touch_controls else R.string.settings_controls_tab) {
        with(env) {
            row(
                "edit-global-controls",
                searchAs(
                    R.string.settings_edit_global_controls, R.string.settings_edit_global_controls_desc,
                    R.string.settings_edit_controls_action
                )
            ) {
                ActionItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_edit_global_controls),
                    subtitle = stringResource(R.string.settings_edit_global_controls_desc),
                    actionIcon = Icons.Rounded.Gamepad,
                    actionLabel = stringResource(R.string.settings_edit_controls_action),
                    onClick = { onOpenControlsLayoutEditor?.invoke() },
                    enabled = onOpenControlsLayoutEditor != null
                )
            }
            row("overlay-scale", searchAs(R.string.settings_overlay_scale, R.string.settings_help_overlay_scale)) {
                SliderItem(
                    icon = Icons.Rounded.TouchApp,
                    title = stringResource(R.string.settings_overlay_scale),
                    subtitle = "${uiState.overlayScale}%",
                    value = uiState.overlayScale.toFloat(),
                    range = 50f..150f,
                    steps = 9,
                    onValueChange = { viewModel.setOverlayScale(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_overlay_scale),
                    onResetToDefault = { viewModel.setOverlayScale(overlayDefaults.overlayScale) }
                )
            }
            row("overlay-opacity", searchAs(R.string.settings_overlay_opacity, R.string.settings_help_overlay_opacity)) {
                SliderItem(
                    icon = Icons.Rounded.Visibility,
                    title = stringResource(R.string.settings_overlay_opacity),
                    subtitle = "${uiState.overlayOpacity}%",
                    value = uiState.overlayOpacity.toFloat(),
                    range = AppPreferences.OVERLAY_OPACITY_MIN.toFloat()..
                        AppPreferences.OVERLAY_OPACITY_MAX.toFloat(),
                    steps = AppPreferences.OVERLAY_OPACITY_MAX -
                        AppPreferences.OVERLAY_OPACITY_MIN - 1,
                    onValueChange = { viewModel.setOverlayOpacity(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_overlay_opacity),
                    onResetToDefault = { viewModel.setOverlayOpacity(overlayDefaults.overlayOpacity) }
                )
            }
            row(
                "stick-toggle-target",
                searchAs(
                    R.string.settings_stick_toggle_target, R.string.settings_stick_toggle_left, R.string.settings_stick_toggle_right,
                    R.string.settings_help_stick_toggle_target
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_stick_toggle_target),
                    options = listOf(
                        AppPreferences.STICK_TOGGLE_LEFT to stringResource(R.string.settings_stick_toggle_left),
                        AppPreferences.STICK_TOGGLE_RIGHT to stringResource(R.string.settings_stick_toggle_right)
                    ),
                    selectedValue = uiState.stickToggleTarget,
                    onSelect = viewModel::setStickToggleTarget,
                    helpText = stringResource(R.string.settings_help_stick_toggle_target),
                    onResetToDefault = { viewModel.setStickToggleTarget(AppPreferences.DEFAULT_STICK_TOGGLE_TARGET) }
                )
            }
            row(
                "touchscreen-left-stick",
                searchAs(
                    R.string.settings_touchscreen_left_stick, R.string.settings_touchscreen_left_stick_desc,
                    R.string.settings_help_touchscreen_left_stick
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.TouchApp,
                    title = stringResource(R.string.settings_touchscreen_left_stick),
                    subtitle = stringResource(R.string.settings_touchscreen_left_stick_desc),
                    checked = touchscreenLeftStick,
                    onCheckedChange = viewModel::setTouchscreenLeftStick,
                    helpText = stringResource(R.string.settings_help_touchscreen_left_stick),
                    onResetToDefault = {
                        viewModel.setTouchscreenLeftStick(
                            AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK
                        )
                    }
                )
            }
            shownIf(touchscreenLeftStick, by = "touchscreen-left-stick") {
                row(
                    "touchscreen-left-stick-sensitivity",
                    searchAs(
                        R.string.settings_touchscreen_left_stick_sensitivity, R.string.settings_help_touchscreen_left_stick_sensitivity
                    )
                ) {
                    SliderItem(
                        icon = Icons.Rounded.TouchApp,
                        title = stringResource(R.string.settings_touchscreen_left_stick_sensitivity),
                        subtitle = "${touchscreenLeftStickSensitivity}%",
                        value = touchscreenLeftStickSensitivity.toFloat(),
                        range = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN.toFloat()..
                            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX.toFloat(),
                        steps = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX -
                            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN - 1,
                        onValueChange = {
                            viewModel.setTouchscreenLeftStickSensitivity(it.roundToInt())
                        },
                        helpText = stringResource(
                            R.string.settings_help_touchscreen_left_stick_sensitivity
                        ),
                        onResetToDefault = {
                            viewModel.setTouchscreenLeftStickSensitivity(
                                AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY
                            )
                        }
                    )
                }
            }
            row(
                "touchscreen-right-stick",
                searchAs(
                    R.string.settings_touchscreen_right_stick, R.string.settings_touchscreen_right_stick_desc,
                    R.string.settings_help_touchscreen_right_stick
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.TouchApp,
                    title = stringResource(R.string.settings_touchscreen_right_stick),
                    subtitle = stringResource(R.string.settings_touchscreen_right_stick_desc),
                    checked = uiState.touchscreenRightStick,
                    onCheckedChange = viewModel::setTouchscreenRightStick,
                    helpText = stringResource(R.string.settings_help_touchscreen_right_stick),
                    onResetToDefault = {
                        viewModel.setTouchscreenRightStick(
                            AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK
                        )
                    }
                )
            }
            shownIf(uiState.touchscreenRightStick, by = "touchscreen-right-stick") {
                row(
                    "touchscreen-right-stick-sensitivity",
                    searchAs(
                        R.string.settings_touchscreen_right_stick_sensitivity, R.string.settings_help_touchscreen_right_stick_sensitivity
                    )
                ) {
                    SliderItem(
                        icon = Icons.Rounded.TouchApp,
                        title = stringResource(R.string.settings_touchscreen_right_stick_sensitivity),
                        subtitle = "${uiState.touchscreenRightStickSensitivity}%",
                        value = uiState.touchscreenRightStickSensitivity.toFloat(),
                        range = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN.toFloat()..
                            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX.toFloat(),
                        steps = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX -
                            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN - 1,
                        onValueChange = {
                            viewModel.setTouchscreenRightStickSensitivity(it.roundToInt())
                        },
                        helpText = stringResource(
                            R.string.settings_help_touchscreen_right_stick_sensitivity
                        ),
                        onResetToDefault = {
                            viewModel.setTouchscreenRightStickSensitivity(
                                AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY
                            )
                        }
                    )
                }
            }
            row(
                "racing-mode",
                searchAs(R.string.settings_racing_mode, R.string.settings_racing_mode_desc, R.string.settings_help_racing_mode)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.TouchApp,
                    title = stringResource(R.string.settings_racing_mode),
                    subtitle = stringResource(R.string.settings_racing_mode_desc),
                    checked = uiState.racingMode,
                    onCheckedChange = viewModel::setRacingMode,
                    helpText = stringResource(R.string.settings_help_racing_mode),
                    onResetToDefault = { viewModel.setRacingMode(defaults.racingMode) }
                )
            }
            row("sticky-buttons", searchAs(R.string.settings_sticky_buttons, R.string.settings_help_sticky_buttons)) {
                StickyButtonsSelector(
                    selected = uiState.stickyButtons,
                    onSelectionChange = viewModel::setStickyButtons,
                    helpText = stringResource(R.string.settings_help_sticky_buttons),
                    onResetToDefault = { viewModel.setStickyButtons(defaults.stickyButtons) }
                )
            }
            row(
                "touch-haptics",
                searchAs(R.string.settings_touch_haptics, R.string.settings_touch_haptics_desc, R.string.settings_help_touch_haptics)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Vibration,
                    title = stringResource(R.string.settings_touch_haptics),
                    subtitle = stringResource(R.string.settings_touch_haptics_desc),
                    checked = uiState.touchHaptics,
                    onCheckedChange = viewModel::setTouchHaptics,
                    helpText = stringResource(R.string.settings_help_touch_haptics),
                    onResetToDefault = { viewModel.setTouchHaptics(defaults.touchHaptics) }
                )
            }
            // Preset, strength and test only matter while touch haptics are on, like the gyro options below.
            shownIf(uiState.touchHaptics, by = "touch-haptics") {
                row(
                    "touch-haptics-preset",
                    searchAs(
                        R.string.settings_touch_haptics_preset, R.string.settings_touch_haptics_preset_soft,
                        R.string.settings_touch_haptics_preset_balanced, R.string.settings_touch_haptics_preset_crisp,
                        R.string.settings_touch_haptics_preset_strong, R.string.settings_help_touch_haptics_preset
                    )
                ) {
                    ChoiceSection(
                        title = stringResource(R.string.settings_touch_haptics_preset),
                        options = touchHapticsPresetOptions(),
                        selectedValue = uiState.touchHapticsPreset,
                        onSelect = viewModel::setTouchHapticsPreset,
                        helpText = stringResource(R.string.settings_help_touch_haptics_preset),
                        onResetToDefault = { viewModel.setTouchHapticsPreset(defaults.touchHapticsPreset) }
                    )
                }
                row("touch-haptics-preset-desc") {
                    SettingsInlineNote(text = stringResource(R.string.settings_touch_haptics_preset_desc))
                }
                row(
                    "touch-haptics-strength",
                    searchAs(R.string.settings_touch_haptics_strength, R.string.settings_help_touch_haptics_strength)
                ) {
                    SliderItem(
                        icon = Icons.Rounded.Vibration,
                        title = stringResource(R.string.settings_touch_haptics_strength),
                        subtitle = "${uiState.touchHapticsStrength}%",
                        valueLabel = { "${it.roundToInt()}%" },
                        value = uiState.touchHapticsStrength.toFloat(),
                        range = 10f..100f,
                        steps = 8,
                        onValueChange = { viewModel.setTouchHapticsStrength(it.roundToInt()) },
                        helpText = stringResource(R.string.settings_help_touch_haptics_strength),
                        onResetToDefault = { viewModel.setTouchHapticsStrength(defaults.touchHapticsStrength) }
                    )
                }
                row(
                    "touch-haptics-test",
                    searchAs(
                        R.string.settings_touch_haptics_test, R.string.settings_touch_haptics_test_desc,
                        R.string.settings_pad_vibration_test_action, R.string.settings_help_touch_haptics_test
                    )
                ) {
                    ActionItem(
                        icon = Icons.Rounded.Vibration,
                        title = stringResource(R.string.settings_touch_haptics_test),
                        subtitle = stringResource(R.string.settings_touch_haptics_test_desc),
                        actionIcon = Icons.Rounded.PlayArrow,
                        actionLabel = stringResource(R.string.settings_pad_vibration_test_action),
                        onClick = {
                            viewModel.testTouchHaptics(
                                strengthPercent = uiState.touchHapticsStrength,
                                preset = uiState.touchHapticsPreset
                            )
                        },
                        helpText = stringResource(R.string.settings_help_touch_haptics_test)
                    )
                }
            }
            row(
                "gyro-mode",
                searchAs(
                    R.string.settings_gyro_mode, R.string.settings_gyro_off, R.string.settings_gyro_aim_left, R.string.settings_gyro_aim,
                    R.string.settings_gyro_steering, R.string.settings_gyro_mode_light_gun, R.string.settings_help_gyro_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_gyro_mode),
                    options = gyroModeOptions(gyroStickTarget),
                    selectedValue = uiState.gyroMode,
                    onSelect = viewModel::setGyroMode,
                    helpText = stringResource(R.string.settings_help_gyro_mode),
                    onResetToDefault = { viewModel.setGyroMode(defaults.gyroMode) }
                )
            }
            shownIf(uiState.gyroMode == AppPreferences.GYRO_MODE_AIM, by = "gyro-mode") {
                row(
                    "gyro-stick",
                    searchAs(
                        R.string.settings_gyro_stick, R.string.settings_stick_toggle_right, R.string.settings_stick_toggle_left,
                        R.string.help_input_gyro_stick
                    )
                ) {
                    ChoiceSection(
                        title = stringResource(R.string.settings_gyro_stick),
                        options = gyroStickOptions(),
                        selectedValue = gyroStickTarget,
                        onSelect = viewModel::setGyroStickTarget,
                        helpText = stringResource(R.string.help_input_gyro_stick),
                        onResetToDefault = {
                            viewModel.setGyroStickTarget(defaults.gyroStickTarget)
                        }
                    )
                }
            }
            row(
                "light-gun-aim",
                searchAs(
                    R.string.settings_light_gun_aim, R.string.settings_light_gun_aim_gyro, R.string.settings_stick_toggle_left,
                    R.string.settings_stick_toggle_right, R.string.help_input_light_gun_aim
                )
            ) {
                // Arcade manifests and GunCon2 ports activate the gun independently
                // of the phone sensor, so keep aim and cursor settings available.
                ChoiceSection(
                    title = stringResource(R.string.settings_light_gun_aim),
                    options = lightGunAimOptions(),
                    selectedValue = lightGunAim,
                    onSelect = viewModel::setLightGunAim,
                    helpText = stringResource(R.string.help_input_light_gun_aim),
                    onResetToDefault = {
                        viewModel.setLightGunAim(defaults.lightGunAim)
                    }
                )
            }
            row(
                "light-gun-cursor",
                searchAs(
                    R.string.settings_light_gun_cursor, R.string.settings_light_gun_cursor_desc, R.string.settings_help_light_gun_cursor
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.MyLocation,
                    title = stringResource(R.string.settings_light_gun_cursor),
                    subtitle = stringResource(R.string.settings_light_gun_cursor_desc),
                    checked = lightGunCursorEnabled,
                    onCheckedChange = viewModel::setLightGunCursorEnabled,
                    helpText = stringResource(R.string.settings_help_light_gun_cursor),
                    onResetToDefault = {
                        viewModel.setLightGunCursorEnabled(true)
                    }
                )
            }
            shownIf((uiState.gyroMode == AppPreferences.GYRO_MODE_AIM ||
                uiState.gyroMode == AppPreferences.GYRO_MODE_STEERING ||
                (uiState.gyroMode == AppPreferences.GYRO_MODE_LIGHT_GUN &&
                    lightGunAim == AppPreferences.LIGHT_GUN_AIM_GYRO)) &&
                !AndroidGyroscopeInput.isModeAvailable(context, uiState.gyroMode)
            , by = "gyro-mode") {
                row("gyro-unavailable") {
                    SettingsInlineNote(text = stringResource(R.string.settings_gyro_unavailable))
                }
            }
            shownIf(uiState.gyroMode != AppPreferences.GYRO_MODE_OFF &&
                (uiState.gyroMode != AppPreferences.GYRO_MODE_LIGHT_GUN ||
                    lightGunAim == AppPreferences.LIGHT_GUN_AIM_GYRO), by = "gyro-mode") {
                row("gyro-sensitivity", searchAs(R.string.settings_gyro_sensitivity, R.string.settings_help_gyro_sensitivity)) {
                    SliderItem(
                        icon = Icons.Rounded.ScreenRotation,
                        title = stringResource(R.string.settings_gyro_sensitivity),
                        subtitle = "${uiState.gyroSensitivity}%",
                        valueLabel = { "${it.roundToInt()}%" },
                        value = uiState.gyroSensitivity.toFloat(),
                        range = 25f..300f,
                        steps = 10,
                        onValueChange = { viewModel.setGyroSensitivity(it.roundToInt()) },
                        helpText = stringResource(R.string.settings_help_gyro_sensitivity),
                        onResetToDefault = { viewModel.setGyroSensitivity(defaults.gyroSensitivity) }
                    )
                }
                row("gyro-smoothing", searchAs(R.string.settings_gyro_smoothing, R.string.settings_help_gyro_smoothing)) {
                    SliderItem(
                        icon = Icons.Rounded.Tune,
                        title = stringResource(R.string.settings_gyro_smoothing),
                        subtitle = "${uiState.gyroSmoothing}%",
                        valueLabel = { "${it.roundToInt()}%" },
                        value = uiState.gyroSmoothing.toFloat(),
                        range = 0f..90f,
                        steps = 8,
                        onValueChange = { viewModel.setGyroSmoothing(it.roundToInt()) },
                        helpText = stringResource(R.string.settings_help_gyro_smoothing),
                        onResetToDefault = { viewModel.setGyroSmoothing(defaults.gyroSmoothing) }
                    )
                }
                row(
                    "gyro-invert-x",
                    searchAs(R.string.settings_gyro_invert_x, R.string.settings_gyro_invert_x_desc, R.string.help_input_gyro_invert_x)
                ) {
                    ToggleItem(
                        icon = Icons.Rounded.SwapHoriz,
                        title = stringResource(R.string.settings_gyro_invert_x),
                        subtitle = stringResource(R.string.settings_gyro_invert_x_desc),
                        checked = uiState.gyroInvertX,
                        onCheckedChange = viewModel::setGyroInvertX,
                        helpText = stringResource(R.string.help_input_gyro_invert_x),
                        onResetToDefault = { viewModel.setGyroInvertX(defaults.gyroInvertX) }
                    )
                }
                shownIf(uiState.gyroMode == AppPreferences.GYRO_MODE_AIM ||
                    uiState.gyroMode == AppPreferences.GYRO_MODE_LIGHT_GUN
                , by = "gyro-mode") {
                    row(
                        "gyro-invert-y",
                        searchAs(R.string.settings_gyro_invert_y, R.string.settings_gyro_invert_y_desc, R.string.help_input_gyro_invert_y)
                    ) {
                        ToggleItem(
                            icon = Icons.Rounded.SwapVert,
                            title = stringResource(R.string.settings_gyro_invert_y),
                            subtitle = stringResource(R.string.settings_gyro_invert_y_desc),
                            checked = uiState.gyroInvertY,
                            onCheckedChange = viewModel::setGyroInvertY,
                            helpText = stringResource(R.string.help_input_gyro_invert_y),
                            onResetToDefault = { viewModel.setGyroInvertY(defaults.gyroInvertY) }
                        )
                    }
                }
            }
            row(
                "usb-port1",
                searchAs(
                    R.string.settings_usb_port1, R.string.settings_usb_none, R.string.settings_usb_guncon2,
                    R.string.settings_help_usb_guncon2
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_usb_port1),
                    options = usbDeviceOptions(),
                    selectedValue = uiState.usbPort1Device,
                    onSelect = viewModel::setUsbPort1Device,
                    helpText = stringResource(R.string.settings_help_usb_guncon2),
                    onResetToDefault = { viewModel.setUsbPort1Device(defaults.usbPort1Device) }
                )
            }
            row(
                "usb-port2",
                searchAs(
                    R.string.settings_usb_port2, R.string.settings_usb_none, R.string.settings_usb_guncon2,
                    R.string.settings_help_usb_guncon2
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_usb_port2),
                    options = usbDeviceOptions(),
                    selectedValue = uiState.usbPort2Device,
                    onSelect = viewModel::setUsbPort2Device,
                    helpText = stringResource(R.string.settings_help_usb_guncon2),
                    onResetToDefault = { viewModel.setUsbPort2Device(defaults.usbPort2Device) }
                )
            }
            row(
                "left-stick-sensitivity",
                searchAs(R.string.settings_left_stick_sensitivity, R.string.settings_help_left_stick_sensitivity)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_left_stick_sensitivity),
                    subtitle = "${uiState.leftStickSensitivity}%",
                    value = uiState.leftStickSensitivity.toFloat(),
                    range = 50f..200f,
                    steps = 14,
                    onValueChange = { viewModel.setLeftStickSensitivity(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_left_stick_sensitivity),
                    onResetToDefault = { viewModel.setLeftStickSensitivity(overlayDefaults.leftStickSensitivity) }
                )
            }
            row(
                "right-stick-sensitivity",
                searchAs(R.string.settings_right_stick_sensitivity, R.string.settings_help_right_stick_sensitivity)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_right_stick_sensitivity),
                    subtitle = "${uiState.rightStickSensitivity}%",
                    value = uiState.rightStickSensitivity.toFloat(),
                    range = 50f..200f,
                    steps = 14,
                    onValueChange = { viewModel.setRightStickSensitivity(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_right_stick_sensitivity),
                    onResetToDefault = { viewModel.setRightStickSensitivity(overlayDefaults.rightStickSensitivity) }
                )
            }
            row(
                "invert-left-stick",
                searchAs(
                    R.string.settings_invert_left_stick, R.string.settings_invert_left_stick_desc,
                    R.string.settings_help_invert_left_stick
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_invert_left_stick),
                    subtitle = stringResource(R.string.settings_invert_left_stick_desc),
                    checked = uiState.invertLeftStick,
                    onCheckedChange = viewModel::setInvertLeftStick,
                    helpText = stringResource(R.string.settings_help_invert_left_stick),
                    onResetToDefault = { viewModel.setInvertLeftStick(false) }
                )
            }
            row(
                "invert-left-stick-horizontal",
                searchAs(
                    R.string.settings_invert_left_stick_horizontal, R.string.settings_invert_left_stick_horizontal_desc,
                    R.string.settings_help_invert_left_stick_horizontal
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_invert_left_stick_horizontal),
                    subtitle = stringResource(R.string.settings_invert_left_stick_horizontal_desc),
                    checked = uiState.invertLeftStickHorizontal,
                    onCheckedChange = viewModel::setInvertLeftStickHorizontal,
                    helpText = stringResource(R.string.settings_help_invert_left_stick_horizontal),
                    onResetToDefault = { viewModel.setInvertLeftStickHorizontal(false) }
                )
            }
            row("left-stick-as-dpad", searchAs(R.string.settings_left_stick_as_dpad, R.string.settings_left_stick_as_dpad_desc)) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_left_stick_as_dpad),
                    subtitle = stringResource(R.string.settings_left_stick_as_dpad_desc),
                    checked = uiState.leftStickAsDpad,
                    onCheckedChange = viewModel::setLeftStickAsDpad,
                    helpText = stringResource(R.string.settings_left_stick_as_dpad_desc),
                    onResetToDefault = { viewModel.setLeftStickAsDpad(false) }
                )
            }
            row(
                "invert-right-stick",
                searchAs(
                    R.string.settings_invert_right_stick, R.string.settings_invert_right_stick_desc,
                    R.string.settings_help_invert_right_stick
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_invert_right_stick),
                    subtitle = stringResource(R.string.settings_invert_right_stick_desc),
                    checked = uiState.invertRightStick,
                    onCheckedChange = viewModel::setInvertRightStick,
                    helpText = stringResource(R.string.settings_help_invert_right_stick),
                    onResetToDefault = { viewModel.setInvertRightStick(false) }
                )
            }
            row(
                "invert-right-stick-horizontal",
                searchAs(
                    R.string.settings_invert_right_stick_horizontal, R.string.settings_invert_right_stick_horizontal_desc,
                    R.string.settings_help_invert_right_stick_horizontal
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_invert_right_stick_horizontal),
                    subtitle = stringResource(R.string.settings_invert_right_stick_horizontal_desc),
                    checked = uiState.invertRightStickHorizontal,
                    onCheckedChange = viewModel::setInvertRightStickHorizontal,
                    helpText = stringResource(R.string.settings_help_invert_right_stick_horizontal),
                    onResetToDefault = { viewModel.setInvertRightStickHorizontal(false) }
                )
            }
        }
    }
    section("gamepad-section", R.string.settings_gamepad_section) {
        with(env) {
            row(
                "gamepad-mode",
                searchAs(
                    R.string.settings_gamepad_mode, R.string.settings_gamepad_mode_replace_touch,
                    R.string.settings_gamepad_mode_touch_plus_gamepad, R.string.settings_help_gamepad_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_gamepad_mode),
                    options = listOf(
                        1 to stringResource(R.string.settings_gamepad_mode_replace_touch),
                        0 to stringResource(R.string.settings_gamepad_mode_touch_plus_gamepad)
                    ),
                    selectedValue = if (uiState.enableAutoGamepad) 1 else 0,
                    onSelect = { viewModel.setEnableAutoGamepad(it == 1) },
                    helpText = stringResource(R.string.settings_help_gamepad_mode),
                    onResetToDefault = { viewModel.setEnableAutoGamepad(defaults.enableAutoGamepad) }
                )
            }
            row("gamepad-mode-desc") {
                SettingsInlineNote(text = stringResource(R.string.settings_gamepad_mode_desc))
            }
            row(
                "gamepad-external-player-one",
                searchAs(
                    R.string.settings_gamepad_external_player_one, R.string.settings_gamepad_external_player_one_desc,
                    R.string.settings_help_gamepad_external_player_one
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.SwapHoriz,
                    title = stringResource(R.string.settings_gamepad_external_player_one),
                    subtitle = stringResource(R.string.settings_gamepad_external_player_one_desc),
                    checked = uiState.preferExternalGamepadPlayerOne,
                    onCheckedChange = viewModel::setPreferExternalGamepadPlayerOne,
                    helpText = stringResource(R.string.settings_help_gamepad_external_player_one),
                    onResetToDefault = {
                        viewModel.setPreferExternalGamepadPlayerOne(
                            defaults.preferExternalGamepadPlayerOne
                        )
                    }
                )
            }
            row(
                "gamepad-assignment-title",
                searchAs(
                    R.string.settings_gamepad_assignment_title, R.string.settings_gamepad_assignment_auto,
                    R.string.settings_gamepad_assignment_custom, R.string.settings_help_gamepad_assignment
                )
            ) {
                SettingsItem(
                    icon = Icons.Rounded.Gamepad,
                    label = stringResource(R.string.settings_gamepad_assignment_title),
                    value = if (
                        gamepadDeviceAssignments.isEmpty() &&
                        ignoredGamepadDevices.isEmpty()
                    ) {
                        stringResource(R.string.settings_gamepad_assignment_auto)
                    } else {
                        stringResource(R.string.settings_gamepad_assignment_custom)
                    },
                    onClick = onOpenGamepadAssignment,
                    helpText = stringResource(R.string.settings_help_gamepad_assignment)
                )
            }
            row(
                "gamepad-hide-overlay",
                searchAs(
                    R.string.settings_gamepad_hide_overlay, R.string.settings_gamepad_hide_overlay_desc,
                    R.string.settings_help_hide_overlay_on_gamepad
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Visibility,
                    title = stringResource(R.string.settings_gamepad_hide_overlay),
                    subtitle = stringResource(R.string.settings_gamepad_hide_overlay_desc),
                    checked = uiState.hideOverlayOnGamepad,
                    onCheckedChange = viewModel::setHideOverlayOnGamepad,
                    helpText = stringResource(R.string.settings_help_hide_overlay_on_gamepad),
                    onResetToDefault = { viewModel.setHideOverlayOnGamepad(overlayDefaults.hideOverlayOnGamepad) }
                )
            }
            row(
                "fast-control-response",
                searchAs(
                    R.string.settings_fast_control_response, R.string.settings_fast_control_response_desc,
                    R.string.settings_help_fast_control_response
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Bolt,
                    title = stringResource(R.string.settings_fast_control_response),
                    subtitle = stringResource(R.string.settings_fast_control_response_desc),
                    checked = uiState.fastControlResponse,
                    onCheckedChange = viewModel::setFastControlResponse,
                    helpText = stringResource(R.string.settings_help_fast_control_response),
                    onResetToDefault = { viewModel.setFastControlResponse(overlayDefaults.fastControlResponse) }
                )
            }
            row(
                "auto-progressive-scan",
                searchAs(
                    R.string.settings_auto_progressive_scan, R.string.settings_auto_progressive_scan_desc,
                    R.string.settings_help_auto_progressive_scan
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.SettingsSuggest,
                    title = stringResource(R.string.settings_auto_progressive_scan),
                    subtitle = stringResource(R.string.settings_auto_progressive_scan_desc),
                    checked = uiState.autoProgressiveScan,
                    onCheckedChange = viewModel::setAutoProgressiveScan,
                    helpText = stringResource(R.string.settings_help_auto_progressive_scan),
                    onResetToDefault = { viewModel.setAutoProgressiveScan(defaults.autoProgressiveScan) }
                )
            }
            row(
                "pad-vibration",
                searchAs(R.string.settings_pad_vibration, R.string.settings_pad_vibration_desc, R.string.settings_help_pad_vibration)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Vibration,
                    title = stringResource(R.string.settings_pad_vibration),
                    subtitle = stringResource(R.string.settings_pad_vibration_desc),
                    checked = uiState.padVibration,
                    onCheckedChange = viewModel::setPadVibration,
                    helpText = stringResource(R.string.settings_help_pad_vibration),
                    onResetToDefault = { viewModel.setPadVibration(defaults.padVibration) }
                )
            }
            row(
                "gamepad-button-haptics",
                searchAs(
                    R.string.settings_gamepad_button_haptics, R.string.settings_gamepad_button_haptics_desc,
                    R.string.settings_help_gamepad_button_haptics
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Vibration,
                    title = stringResource(R.string.settings_gamepad_button_haptics),
                    subtitle = stringResource(R.string.settings_gamepad_button_haptics_desc),
                    checked = uiState.gamepadButtonHaptics,
                    onCheckedChange = viewModel::setGamepadButtonHaptics,
                    helpText = stringResource(R.string.settings_help_gamepad_button_haptics),
                    onResetToDefault = { viewModel.setGamepadButtonHaptics(defaults.gamepadButtonHaptics) }
                )
            }
            row("pressure-modifier-amount", searchAs(R.string.settings_pressure_modifier_amount)) {
                SliderItem(
                    icon = Icons.Rounded.TouchApp,
                    title = stringResource(R.string.settings_pressure_modifier_amount),
                    subtitle = "${uiState.pressureModifierAmount}%",
                    valueLabel = { "${it.roundToInt()}%" },
                    value = uiState.pressureModifierAmount.toFloat(),
                    range = 1f..100f,
                    steps = 98,
                    onValueChange = { viewModel.setPressureModifierAmount(it.roundToInt()) },
                    helpText = stringResource(R.string.settings_help_pressure_modifier_amount),
                    onResetToDefault = { viewModel.setPressureModifierAmount(defaults.pressureModifierAmount) }
                )
            }
            row(
                "pad-vibration-strength",
                searchAs(R.string.settings_pad_vibration_strength, R.string.settings_help_pad_vibration_strength)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Vibration,
                    title = stringResource(R.string.settings_pad_vibration_strength),
                    subtitle = "${uiState.padVibrationStrength}%",
                    valueLabel = { "${it.roundToInt()}%" },
                    value = uiState.padVibrationStrength.toFloat(),
                    range = 0f..150f,
                    steps = 0,
                    onValueChange = { viewModel.setPadVibrationStrength(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_pad_vibration_strength),
                    onResetToDefault = { viewModel.setPadVibrationStrength(defaults.padVibrationStrength) }
                )
            }
            row(
                "pad-vibration-test",
                searchAs(
                    R.string.settings_pad_vibration_test, R.string.settings_pad_vibration_test_desc,
                    R.string.settings_pad_vibration_test_action, R.string.settings_help_pad_vibration_test
                )
            ) {
                ActionItem(
                    icon = Icons.Rounded.Vibration,
                    title = stringResource(R.string.settings_pad_vibration_test),
                    subtitle = stringResource(R.string.settings_pad_vibration_test_desc),
                    actionIcon = Icons.Rounded.PlayArrow,
                    actionLabel = stringResource(R.string.settings_pad_vibration_test_action),
                    onClick = { viewModel.testPadVibration(uiState.padVibrationStrength, 320L) },
                    helpText = stringResource(R.string.settings_help_pad_vibration_test)
                )
            }
            row(
                "pad-vibration-fallback",
                searchAs(
                    R.string.settings_pad_vibration_fallback, R.string.settings_pad_vibration_fallback_desc,
                    R.string.settings_help_pad_vibration_fallback
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Vibration,
                    title = stringResource(R.string.settings_pad_vibration_fallback),
                    subtitle = stringResource(R.string.settings_pad_vibration_fallback_desc),
                    checked = uiState.padVibrationFallback,
                    onCheckedChange = viewModel::setPadVibrationFallback,
                    helpText = stringResource(R.string.settings_help_pad_vibration_fallback),
                    onResetToDefault = { viewModel.setPadVibrationFallback(defaults.padVibrationFallback) }
                )
            }
            row(
                "gamepad-stick-deadzone",
                searchAs(R.string.settings_gamepad_stick_deadzone, R.string.settings_help_gamepad_stick_deadzone)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_gamepad_stick_deadzone),
                    subtitle = "${uiState.gamepadStickDeadzone}%",
                    value = uiState.gamepadStickDeadzone.toFloat(),
                    range = 0f..35f,
                    steps = 6,
                    onValueChange = { viewModel.setGamepadStickDeadzone(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_deadzone),
                    onResetToDefault = { viewModel.setGamepadStickDeadzone(defaults.gamepadStickDeadzone) }
                )
            }
            row(
                "gamepad-left-stick-sensitivity",
                searchAs(R.string.settings_gamepad_left_stick_sensitivity, R.string.settings_help_gamepad_left_stick_sensitivity)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_gamepad_left_stick_sensitivity),
                    subtitle = "${uiState.gamepadLeftStickSensitivity}%",
                    value = uiState.gamepadLeftStickSensitivity.toFloat(),
                    range = 50f..200f,
                    steps = 14,
                    onValueChange = { viewModel.setGamepadLeftStickSensitivity(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_left_stick_sensitivity),
                    onResetToDefault = { viewModel.setGamepadLeftStickSensitivity(defaults.gamepadLeftStickSensitivity) }
                )
            }
            row(
                "gamepad-right-stick-sensitivity",
                searchAs(R.string.settings_gamepad_right_stick_sensitivity, R.string.settings_help_gamepad_right_stick_sensitivity)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_gamepad_right_stick_sensitivity),
                    subtitle = "${uiState.gamepadRightStickSensitivity}%",
                    value = uiState.gamepadRightStickSensitivity.toFloat(),
                    range = 50f..200f,
                    steps = 14,
                    onValueChange = { viewModel.setGamepadRightStickSensitivity(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_right_stick_sensitivity),
                    onResetToDefault = { viewModel.setGamepadRightStickSensitivity(defaults.gamepadRightStickSensitivity) }
                )
            }
            row("gamepad-left-stick-negative-deadzone", searchAs(R.string.settings_gamepad_left_stick_negative_deadzone)) {
                SliderItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_gamepad_left_stick_negative_deadzone),
                    subtitle = "${uiState.gamepadLeftStickNegativeDeadzone}%",
                    value = uiState.gamepadLeftStickNegativeDeadzone.toFloat(),
                    range = 0f..AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX.toFloat(),
                    steps = AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX - 1,
                    onValueChange = { viewModel.setGamepadLeftStickNegativeDeadzone(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_negative_deadzone),
                    onResetToDefault = { viewModel.setGamepadLeftStickNegativeDeadzone(defaults.gamepadLeftStickNegativeDeadzone) }
                )
            }
            row("gamepad-right-stick-negative-deadzone", searchAs(R.string.settings_gamepad_right_stick_negative_deadzone)) {
                SliderItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_gamepad_right_stick_negative_deadzone),
                    subtitle = "${uiState.gamepadRightStickNegativeDeadzone}%",
                    value = uiState.gamepadRightStickNegativeDeadzone.toFloat(),
                    range = 0f..AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX.toFloat(),
                    steps = AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX - 1,
                    onValueChange = { viewModel.setGamepadRightStickNegativeDeadzone(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_negative_deadzone),
                    onResetToDefault = { viewModel.setGamepadRightStickNegativeDeadzone(defaults.gamepadRightStickNegativeDeadzone) }
                )
            }
            row("gamepad-left-stick-anti-deadzone", searchAs(R.string.settings_gamepad_left_stick_anti_deadzone)) {
                SliderItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_gamepad_left_stick_anti_deadzone),
                    subtitle = "${uiState.gamepadLeftStickAntiDeadzone}%",
                    value = uiState.gamepadLeftStickAntiDeadzone.toFloat(),
                    range = 0f..AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX.toFloat(),
                    steps = AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX - 1,
                    onValueChange = { viewModel.setGamepadLeftStickAntiDeadzone(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_anti_deadzone),
                    onResetToDefault = { viewModel.setGamepadLeftStickAntiDeadzone(defaults.gamepadLeftStickAntiDeadzone) }
                )
            }
            row("gamepad-right-stick-anti-deadzone", searchAs(R.string.settings_gamepad_right_stick_anti_deadzone)) {
                SliderItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_gamepad_right_stick_anti_deadzone),
                    subtitle = "${uiState.gamepadRightStickAntiDeadzone}%",
                    value = uiState.gamepadRightStickAntiDeadzone.toFloat(),
                    range = 0f..AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX.toFloat(),
                    steps = AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX - 1,
                    onValueChange = { viewModel.setGamepadRightStickAntiDeadzone(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_anti_deadzone),
                    onResetToDefault = { viewModel.setGamepadRightStickAntiDeadzone(defaults.gamepadRightStickAntiDeadzone) }
                )
            }
            row("gamepad-left-stick-curve", searchAs(R.string.settings_gamepad_left_stick_curve)) {
                SliderItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_gamepad_left_stick_curve),
                    subtitle = "${uiState.gamepadLeftStickCurve}%",
                    value = uiState.gamepadLeftStickCurve.toFloat(),
                    range = AppPreferences.GAMEPAD_STICK_CURVE_MIN.toFloat()..AppPreferences.GAMEPAD_STICK_CURVE_MAX.toFloat(),
                    steps = AppPreferences.GAMEPAD_STICK_CURVE_MAX - AppPreferences.GAMEPAD_STICK_CURVE_MIN - 1,
                    onValueChange = { viewModel.setGamepadLeftStickCurve(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_curve),
                    onResetToDefault = { viewModel.setGamepadLeftStickCurve(defaults.gamepadLeftStickCurve) }
                )
            }
            row("gamepad-right-stick-curve", searchAs(R.string.settings_gamepad_right_stick_curve)) {
                SliderItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_gamepad_right_stick_curve),
                    subtitle = "${uiState.gamepadRightStickCurve}%",
                    value = uiState.gamepadRightStickCurve.toFloat(),
                    range = AppPreferences.GAMEPAD_STICK_CURVE_MIN.toFloat()..AppPreferences.GAMEPAD_STICK_CURVE_MAX.toFloat(),
                    steps = AppPreferences.GAMEPAD_STICK_CURVE_MAX - AppPreferences.GAMEPAD_STICK_CURVE_MIN - 1,
                    onValueChange = { viewModel.setGamepadRightStickCurve(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_gamepad_stick_curve),
                    onResetToDefault = { viewModel.setGamepadRightStickCurve(defaults.gamepadRightStickCurve) }
                )
            }
            row(
                "gamepad-right-stick-up-to-r2",
                searchAs(
                    R.string.settings_gamepad_right_stick_up_to_r2, R.string.settings_gamepad_right_stick_up_to_r2_desc,
                    R.string.settings_help_gamepad_right_stick_up_to_r2
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_gamepad_right_stick_up_to_r2),
                    subtitle = stringResource(R.string.settings_gamepad_right_stick_up_to_r2_desc),
                    checked = uiState.gamepadRightStickUpToR2,
                    onCheckedChange = viewModel::setGamepadRightStickUpToR2,
                    helpText = stringResource(R.string.settings_help_gamepad_right_stick_up_to_r2),
                    onResetToDefault = { viewModel.setGamepadRightStickUpToR2(defaults.gamepadRightStickUpToR2) }
                )
            }
            row(
                "gamepad-right-stick-down-to-l2",
                searchAs(
                    R.string.settings_gamepad_right_stick_down_to_l2, R.string.settings_gamepad_right_stick_down_to_l2_desc,
                    R.string.settings_help_gamepad_right_stick_down_to_l2
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.settings_gamepad_right_stick_down_to_l2),
                    subtitle = stringResource(R.string.settings_gamepad_right_stick_down_to_l2_desc),
                    checked = uiState.gamepadRightStickDownToL2,
                    onCheckedChange = viewModel::setGamepadRightStickDownToL2,
                    helpText = stringResource(R.string.settings_help_gamepad_right_stick_down_to_l2),
                    onResetToDefault = { viewModel.setGamepadRightStickDownToL2(defaults.gamepadRightStickDownToL2) }
                )
            }
        }
    }
    section("gamepad-mapping-title", R.string.settings_gamepad_mapping_title) {
        with(env) {
            row("FadingLazyRow") {
                FadingLazyRow(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp)
                        .tvFocusGroup(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    contentPadding = PaddingValues(end = 4.dp)
                ) {
                    items(listOf(0, 1)) { padIndex ->
                        val interactionSource = remember { MutableInteractionSource() }
                        FilterChip(
                            modifier = Modifier,
                            shape = neonChipShape(),
                            selected = selectedGamepadPadIndex == padIndex,
                            onClick = { selectedGamepadPadIndex = padIndex },
                            interactionSource = interactionSource,
                            colors = premiumFilterChipColors(),
                            label = { Text(gamepadPlayerLabel(padIndex)) }
                        )
                    }
                }
            }
            row("gamepad-mapping-player-connected") {
                val connectedControllerName = GamepadManager.connectedControllerName(selectedGamepadPadIndex)
                SettingsInlineNote(
                    text = connectedControllerName?.let {
                        stringResource(
                            R.string.settings_gamepad_mapping_player_connected,
                            gamepadPlayerLabel(selectedGamepadPadIndex),
                            it
                        )
                    } ?: stringResource(
                        R.string.settings_gamepad_mapping_player_disconnected,
                        gamepadPlayerLabel(selectedGamepadPadIndex)
                    )
                )
            }
            row(
                "not-set",
                searchAs(
                    R.string.settings_gamepad_mapping_title, R.string.settings_gamepad_action_cross,
                    R.string.settings_gamepad_action_circle, R.string.settings_gamepad_action_square,
                    R.string.settings_gamepad_action_triangle, R.string.settings_gamepad_action_l1, R.string.settings_gamepad_action_r1,
                    R.string.settings_gamepad_action_l2, R.string.settings_gamepad_action_r2, R.string.settings_gamepad_action_l3,
                    R.string.settings_gamepad_action_r3, R.string.settings_gamepad_action_select, R.string.settings_gamepad_action_start,
                    R.string.settings_gamepad_action_pressure, R.string.settings_gamepad_action_gun_trigger,
                    R.string.settings_gamepad_action_gun_pedal, R.string.settings_gamepad_action_gun_reload,
                    R.string.settings_gamepad_action_gun_recalibrate, R.string.settings_gamepad_action_coin,
                    R.string.settings_gamepad_action_service, R.string.settings_gamepad_action_dpad_up,
                    R.string.settings_gamepad_action_dpad_down, R.string.settings_gamepad_action_dpad_left,
                    R.string.settings_gamepad_action_dpad_right, R.string.settings_gamepad_action_left_stick_up,
                    R.string.settings_gamepad_action_left_stick_down, R.string.settings_gamepad_action_left_stick_left,
                    R.string.controls_action_walk, R.string.emulation_quick_save, R.string.emulation_quick_load,
                    R.string.emulation_transport_fast_forward, R.string.emulation_pause
                )
            ) {
                val selectedBindings = uiState.gamepadBindingsByPad[selectedGamepadPadIndex].orEmpty()
                for (action in gamepadActions) {
                    val isCustomBinding = selectedBindings.containsKey(action.id)
                    GamepadBindingRow(
                        title = gamepadActionLabel(action.id),
                        value = GamepadManager.bindingLabel(selectedGamepadPadIndex, action.id, selectedBindings)
                            ?: stringResource(R.string.settings_not_set),
                        autoLabel = if (isCustomBinding || action.defaultKeyCodes.isEmpty()) null else {
                            stringResource(R.string.settings_gamepad_mapping_auto_format)
                        },
                        onBindClick = { onRequestGamepadBinding(selectedGamepadPadIndex, action.id) },
                        onClearClick = if (isCustomBinding) {
                            { viewModel.clearGamepadBinding(selectedGamepadPadIndex, action.id) }
                        } else {
                            null
                        }
                    )
                }
            }
            row(
                "gamepad-mapping-reset-title",
                searchAs(R.string.settings_gamepad_mapping_reset_title, R.string.settings_gamepad_mapping_reset_desc)
            ) {
                SettingsItem(
                    icon = Icons.Rounded.SettingsSuggest,
                    label = stringResource(R.string.settings_gamepad_mapping_reset_title),
                    value = stringResource(R.string.settings_gamepad_mapping_reset_desc),
                    onClick = { viewModel.resetGamepadBindingsForPad(selectedGamepadPadIndex) }
                )
            }
        }
    }
    block(
        "ControlsRemapSettingsSection",
        searchAs(
            R.string.controls_remap_title, R.string.controls_remap_section, R.string.controls_remap_desc, R.string.controls_remap_help
        ),
        searchAs(R.string.controls_hotkeys, R.string.controls_hotkeys_desc, R.string.controls_hotkeys_help),
        searchAs(R.string.controls_hotkeys_configure, R.string.controls_hotkeys_configure_desc),
        searchAs(R.string.controls_floating_left_stick, R.string.controls_floating_stick_desc, R.string.help_input_floating_left_stick),
        searchAs(R.string.controls_floating_right_stick, R.string.controls_floating_stick_desc, R.string.help_input_floating_right_stick),
        searchAs(R.string.controls_touch_stick_deadzone, R.string.controls_touch_stick_deadzone_help),
        searchAs(
            R.string.controls_touch_stick_response, R.string.controls_touch_stick_response_linear,
            R.string.controls_touch_stick_response_precise, R.string.controls_touch_stick_response_fast,
            R.string.controls_touch_stick_response_help
        ),
        searchAs(R.string.controls_touch_stick_snap8, R.string.controls_touch_stick_snap8_desc, R.string.help_input_touch_stick_snap8),
        searchAs(R.string.controls_overlay_auto_dim, R.string.controls_overlay_auto_dim_help),
        searchAs(R.string.controls_overlay_dim_opacity, R.string.help_input_overlay_dim_opacity)
    ) {
        ControlsRemapSettingsSection()
    }
    block(
        "GlobalKeyboardMouseSettingsSection",
        searchAs(
            R.string.settings_keyboard_input, R.string.settings_keyboard_mouse_section, R.string.settings_keyboard_input_desc,
            R.string.help_input_keyboard_input
        ),
        searchAs(R.string.settings_keyboard_target_player, R.string.help_input_keyboard_player),
        searchAs(R.string.settings_keyboard_mapping_title, R.string.settings_keyboard_mapping_desc),
        searchAs(R.string.settings_mouse_input, R.string.settings_mouse_input_desc, R.string.help_input_mouse_input),
        searchAs(R.string.settings_mouse_target_player, R.string.help_input_mouse_player),
        searchAs(R.string.settings_mouse_mapping_title, R.string.settings_mouse_mapping_desc),
        searchAs(R.string.settings_mouse_capture, R.string.settings_mouse_capture_desc, R.string.help_input_mouse_capture),
        searchAs(R.string.settings_mouse_left_handed, R.string.settings_mouse_left_handed_desc, R.string.help_input_mouse_left_handed),
        searchAs(R.string.settings_mouse_wheel, R.string.help_input_mouse_wheel),
        searchAs(R.string.settings_mouse_wheel_pulse, R.string.help_input_mouse_wheel_pulse),
        searchAs(
            R.string.settings_mouse_aim_mode, R.string.settings_mouse_aim_mode_desc, R.string.settings_mouse_aim_left_stick,
            R.string.settings_mouse_aim_right_stick
        ),
        searchAs(R.string.settings_mouse_sensitivity, R.string.help_input_mouse_sensitivity),
        searchAs(R.string.settings_mouse_vertical_sensitivity, R.string.help_input_mouse_vertical_sensitivity),
        searchAs(R.string.settings_mouse_smoothing, R.string.help_input_mouse_smoothing),
        searchAs(R.string.settings_mouse_deadzone, R.string.help_input_mouse_deadzone),
        searchAs(R.string.settings_mouse_invert_x, R.string.settings_mouse_invert_x_desc, R.string.help_input_mouse_invert_x),
        searchAs(R.string.settings_mouse_invert_y, R.string.settings_mouse_invert_y_desc, R.string.help_input_mouse_invert_y),
        searchAs(R.string.settings_keyboard_mouse_mapping_reset_title, R.string.settings_keyboard_mouse_mapping_reset_desc)
    ) {
        GlobalKeyboardMouseSettingsSection()
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.libraryTab() {
    section("paths", R.string.settings_paths) {
        with(env) {
            row("bios-path", searchAs(R.string.settings_bios_path, R.string.settings_help_bios_path)) {
                val notSetLabel = notSetLabel
                val biosDisplayName = remember(uiState.biosPath, context, notSetLabel) {
                    uiState.biosPath?.let { DocumentPathResolver.getFallbackDisplayName(it) }
                        ?: notSetLabel
                }
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.settings_bios_path),
                    value = biosDisplayName,
                    onClick = launchBiosPicker,
                    helpText = stringResource(R.string.settings_help_bios_path)
                )
            }
            row(
                "BiosImagePickerItem",
                searchAs(
                    R.string.settings_bios_image, R.string.settings_bios_image_desc, R.string.settings_bios_image_auto,
                    R.string.settings_help_bios_image
                )
            ) {
                BiosImagePickerItem(biosPath = uiState.biosPath)
            }
            row("game-path", searchAs(R.string.settings_game_path, R.string.settings_help_game_path)) {
                val gameDisplayName = if (uiState.gamePaths.isEmpty()) {
                    notSetLabel
                } else {
                    stringResource(R.string.settings_game_folders_count, uiState.gamePaths.size)
                }
                SettingsItem(
                    icon = Icons.Rounded.FolderOpen,
                    label = stringResource(R.string.settings_game_path),
                    value = gameDisplayName,
                    onClick = launchGamePicker,
                    helpText = stringResource(R.string.settings_help_game_path)
                )
            }
            row("game-folders-remove") {
                uiState.gamePaths.forEach { path ->
                    SettingsItem(
                        icon = Icons.Rounded.DeleteOutline,
                        label = DocumentPathResolver.getFallbackDisplayName(path),
                        value = stringResource(R.string.game_folders_remove),
                        onClick = { viewModel.removeGamePath(path) }
                    )
                }
            }
            row(
                "emulator-data-location-title",
                searchAs(
                    R.string.emulator_data_location_title, R.string.emulator_data_location_internal,
                    R.string.emulator_data_location_sd_card, R.string.emulator_data_location_description
                )
            ) {
                val uiState = uiState
                val emulatorDataDisplayName = when {
                    uiState.emulatorDataPath.isNullOrBlank() -> stringResource(
                        R.string.emulator_data_location_internal
                    )
                    uiState.sdCardDataPath != null && uiState.emulatorDataPath == uiState.sdCardDataPath -> {
                        stringResource(R.string.emulator_data_location_sd_card)
                    }
                    else -> DocumentPathResolver.getFallbackDisplayName(uiState.emulatorDataPath)
                }
                SettingsItem(
                    icon = Icons.Rounded.SaveAs,
                    label = stringResource(R.string.emulator_data_location_title),
                    value = emulatorDataDisplayName,
                    onClick = openEmulatorDataLocationDialog,
                    helpText = stringResource(R.string.emulator_data_location_description)
                )
            }
            row("file-manager", searchAs(R.string.files_title, R.string.files_desc, R.string.files_help)) {
                SettingsItem(
                    icon = Icons.Rounded.FolderCopy,
                    label = stringResource(R.string.files_title),
                    value = stringResource(R.string.files_desc),
                    onClick = { onOpenFileManager?.invoke() },
                    helpText = stringResource(R.string.files_help)
                )
            }
        }
    }
    section("memory-cards-tab", R.string.settings_memory_cards_tab) {
        with(env) {
            row("memory-cards-open", searchAs(R.string.settings_memory_cards_open, R.string.settings_memory_cards_open_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.settings_memory_cards_open),
                    value = stringResource(R.string.settings_memory_cards_open_desc),
                    onClick = { onOpenMemoryCardManager?.invoke() }
                )
            }
            row("memory-cards-summary") {
                val repository = remember(context) {
                    MemoryCardRepository(context, AppPreferences(context))
                }
                // Loaded each time the row shows; the last counts stay on screen meanwhile.
                LaunchedEffect(repository) {
                    val assignments = repository.ensureDefaultCardsAssigned()
                    val cards = repository.listCards()
                    memoryCardCount = cards.size
                    memoryCardSlot1Name = assignments.slot1
                    memoryCardSlot2Name = assignments.slot2
                }
                SettingsInlineNote(
                    text = stringResource(
                        R.string.settings_memory_cards_summary,
                        memoryCardCount,
                        memoryCardSlot1Name ?: stringResource(R.string.memory_card_slot_empty),
                        memoryCardSlot2Name ?: stringResource(R.string.memory_card_slot_empty)
                    )
                )
            }
        }
    }
    section("covers-tab", R.string.settings_covers_tab) {
        with(env) {
            row(
                "cover-art-style",
                searchAs(
                    R.string.settings_cover_art_style, R.string.settings_cover_art_style_off, R.string.settings_cover_art_style_flat,
                    R.string.settings_cover_art_style_3d, R.string.settings_help_cover_art_style
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_cover_art_style),
                    options = listOf(
                        AppPreferences.COVER_ART_STYLE_DISABLED to stringResource(R.string.settings_cover_art_style_off),
                        AppPreferences.COVER_ART_STYLE_DEFAULT to stringResource(R.string.settings_cover_art_style_flat),
                        AppPreferences.COVER_ART_STYLE_3D to stringResource(R.string.settings_cover_art_style_3d)
                    ),
                    selectedValue = uiState.coverArtStyle,
                    onSelect = viewModel::setCoverArtStyle,
                    helpText = stringResource(R.string.settings_help_cover_art_style),
                    onResetToDefault = { viewModel.setCoverArtStyle(AppPreferences.COVER_ART_STYLE_3D) }
                )
            }
            row(
                "cover-download-url",
                searchAs(
                    R.string.settings_cover_download_url, R.string.settings_cover_download_url_builtin,
                    R.string.settings_cover_download_url_disabled, R.string.settings_cover_download_url_custom,
                    R.string.settings_help_cover_download_url
                )
            ) {
                val builtInCoverSourceLabel = stringResource(R.string.settings_cover_download_url_builtin)
                val coverDownloadDisabledLabel = stringResource(R.string.settings_cover_download_url_disabled)
                val customCoverSourceLabel = stringResource(R.string.settings_cover_download_url_custom)
                val coverUrlDisplay = if (!uiState.coverDownloadBaseUrl.isNullOrBlank()) {
                    customCoverSourceLabel
                } else if (uiState.coverArtStyle == AppPreferences.COVER_ART_STYLE_DISABLED) {
                    coverDownloadDisabledLabel
                } else {
                    builtInCoverSourceLabel
                }
                SettingsItem(
                    icon = Icons.Rounded.Link,
                    label = stringResource(R.string.settings_cover_download_url),
                    value = coverUrlDisplay,
                    onClick = onOpenCoverUrlEditor,
                    helpText = stringResource(R.string.settings_help_cover_download_url)
                )
            }
            row("clear-cover-cache", searchAs(R.string.settings_clear_cover_cache, R.string.settings_clear_cover_cache_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.DeleteOutline,
                    label = stringResource(R.string.settings_clear_cover_cache),
                    value = stringResource(R.string.settings_clear_cover_cache_desc),
                    onClick = onClearCoverCache
                )
            }
            row("reset-custom-covers", searchAs(R.string.settings_reset_custom_covers, R.string.settings_reset_custom_covers_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.Restore,
                    label = stringResource(R.string.settings_reset_custom_covers),
                    value = stringResource(R.string.settings_reset_custom_covers_desc),
                    onClick = onResetCustomCovers
                )
            }
        }
    }
    section("backup-section-title", R.string.settings_backup_section_title) {
        with(env) {
            row("backup-export-title", searchAs(R.string.settings_backup_export_title, R.string.settings_backup_export_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.Save,
                    label = stringResource(R.string.settings_backup_export_title),
                    value = stringResource(R.string.settings_backup_export_desc),
                    onClick = launchSettingsBackupExport
                )
            }
            row("backup-restore-title", searchAs(R.string.settings_backup_restore_title, R.string.settings_backup_restore_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.FolderOpen,
                    label = stringResource(R.string.settings_backup_restore_title),
                    value = stringResource(R.string.settings_backup_restore_desc),
                    onClick = launchSettingsBackupImport
                )
            }
            row("drive-title", searchAs(R.string.drive_title, R.string.drive_private)) {
                SettingsItem(
                    icon = Icons.Rounded.CloudSync,
                    label = stringResource(R.string.drive_title),
                    value = stringResource(R.string.drive_private),
                    onClick = launchCloudBackup
                )
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.emulationTab() {
    section("emulation-performance-stats", R.string.emulation_performance_stats) {
        with(env) {
            row("show-fps", searchAs(R.string.settings_show_fps, R.string.settings_show_fps_desc, R.string.settings_help_show_fps)) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_show_fps),
                    subtitle = stringResource(R.string.settings_show_fps_desc),
                    checked = uiState.showFps,
                    onCheckedChange = viewModel::setShowFps,
                    helpText = stringResource(R.string.settings_help_show_fps),
                    onResetToDefault = { viewModel.setShowFps(defaults.showFps) }
                )
            }
            row(
                "fps-overlay-mode",
                searchAs(
                    R.string.settings_fps_overlay_mode, R.string.settings_fps_overlay_mode_simple,
                    R.string.settings_fps_overlay_mode_detailed, R.string.settings_help_fps_overlay_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_fps_overlay_mode),
                    options = listOf(
                        FPS_OVERLAY_MODE_SIMPLE to stringResource(R.string.settings_fps_overlay_mode_simple),
                        FPS_OVERLAY_MODE_DETAILED to stringResource(R.string.settings_fps_overlay_mode_detailed)
                    ),
                    selectedValue = uiState.fpsOverlayMode,
                    onSelect = viewModel::setFpsOverlayMode,
                    helpText = stringResource(R.string.settings_help_fps_overlay_mode),
                    onResetToDefault = { viewModel.setFpsOverlayMode(defaults.fpsOverlayMode) }
                )
            }
            row(
                "fps-overlay-position",
                searchAs(
                    R.string.settings_fps_overlay_position, R.string.settings_fps_overlay_corner_top_left,
                    R.string.settings_fps_overlay_corner_top_right, R.string.settings_fps_overlay_corner_bottom_left,
                    R.string.settings_fps_overlay_corner_bottom_right, R.string.settings_help_fps_overlay_position
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_fps_overlay_position),
                    options = fpsOverlayCornerOptions(),
                    selectedValue = uiState.fpsOverlayCorner,
                    onSelect = viewModel::setFpsOverlayCorner,
                    helpText = stringResource(R.string.settings_help_fps_overlay_position),
                    onResetToDefault = { viewModel.setFpsOverlayCorner(defaults.fpsOverlayCorner) }
                )
            }
            row("fps-overlay-scale", searchAs(R.string.settings_fps_overlay_scale, R.string.settings_help_fps_overlay_scale)) {
                SliderItem(
                    icon = Icons.Rounded.FormatSize,
                    title = stringResource(R.string.settings_fps_overlay_scale),
                    subtitle = stringResource(R.string.settings_fps_overlay_scale_value, uiState.fpsOverlayScale),
                    value = uiState.fpsOverlayScale.toFloat(),
                    range = AppPreferences.MIN_FPS_OVERLAY_SCALE.toFloat()..AppPreferences.MAX_FPS_OVERLAY_SCALE.toFloat(),
                    steps = 24,
                    onValueChange = { viewModel.setFpsOverlayScale(it.toInt()) },
                    valueLabel = { "${it.toInt()}%" },
                    helpText = stringResource(R.string.settings_help_fps_overlay_scale),
                    onResetToDefault = { viewModel.setFpsOverlayScale(defaults.fpsOverlayScale) }
                )
            }
            shownIf(uiState.fpsOverlayMode == FPS_OVERLAY_MODE_DETAILED, by = "fps-overlay-mode") {
                row(
                    "fps-overlay-metrics",
                    searchAs(
                        R.string.settings_fps_overlay_metrics, R.string.settings_fps_metric_version, R.string.settings_fps_metric_fps,
                        R.string.settings_fps_metric_vps, R.string.settings_fps_metric_speed, R.string.settings_fps_metric_target,
                        R.string.settings_fps_metric_renderer, R.string.settings_fps_metric_audio, R.string.settings_fps_metric_vram,
                        R.string.settings_fps_metric_frame_time, R.string.settings_fps_metric_queue,
                        R.string.settings_fps_metric_resolution, R.string.settings_fps_metric_host_cpu,
                        R.string.settings_fps_metric_host_gpu, R.string.settings_fps_metric_driver, R.string.settings_fps_metric_ee,
                        R.string.settings_fps_metric_gs, R.string.settings_fps_metric_vu, R.string.settings_fps_metric_iop,
                        R.string.settings_fps_metric_software_threads, R.string.settings_help_fps_overlay_metrics
                    )
                ) {
                    BitmaskChoiceSection(
                        title = stringResource(R.string.settings_fps_overlay_metrics),
                        options = fpsOverlayMetricOptions(),
                        selectedMask = uiState.fpsOverlayMetrics,
                        onToggle = { metric ->
                            viewModel.setFpsOverlayMetrics(uiState.fpsOverlayMetrics xor metric)
                        },
                        helpText = stringResource(R.string.settings_help_fps_overlay_metrics),
                        onResetToDefault = { viewModel.setFpsOverlayMetrics(defaults.fpsOverlayMetrics) }
                    )
                }
            }
        }
    }
    section("jit-section", R.string.settings_jit_section) {
        with(env) {
            row(
                "enable-ee-recompiler",
                searchAs(
                    R.string.settings_enable_ee_recompiler, R.string.settings_enable_ee_recompiler_desc,
                    R.string.settings_help_enable_ee_recompiler
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_enable_ee_recompiler),
                    subtitle = stringResource(R.string.settings_enable_ee_recompiler_desc),
                    checked = uiState.enableEeRecompiler,
                    onCheckedChange = viewModel::setEnableEeRecompiler,
                    helpText = stringResource(R.string.settings_help_enable_ee_recompiler),
                    onResetToDefault = { viewModel.setEnableEeRecompiler(defaults.enableEeRecompiler) }
                )
            }
            row("opcode-families-open-ee", searchAs(R.string.opcode_families_open_ee)) {
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.opcode_families_open_ee),
                    value = opcodeFamilyRowSummary(
                        uiState.disabledEeOpcodeFamilies.size,
                        uiState.disabledEeOpcodes.size
                    ),
                    onClick = { onOpenEeOpcodeFamilies?.invoke() },
                    enabled = uiState.enableEeRecompiler
                )
            }
            row(
                "enable-iop-recompiler",
                searchAs(
                    R.string.settings_enable_iop_recompiler, R.string.settings_enable_iop_recompiler_desc,
                    R.string.settings_help_enable_iop_recompiler
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_enable_iop_recompiler),
                    subtitle = stringResource(R.string.settings_enable_iop_recompiler_desc),
                    checked = uiState.enableIopRecompiler,
                    onCheckedChange = viewModel::setEnableIopRecompiler,
                    helpText = stringResource(R.string.settings_help_enable_iop_recompiler),
                    onResetToDefault = { viewModel.setEnableIopRecompiler(defaults.enableIopRecompiler) }
                )
            }
            row("opcode-families-open-iop", searchAs(R.string.opcode_families_open_iop)) {
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.opcode_families_open_iop),
                    value = opcodeFamilyRowSummary(
                        uiState.disabledIopOpcodeFamilies.size,
                        uiState.disabledIopOpcodes.size
                    ),
                    onClick = { onOpenIopOpcodeFamilies?.invoke() },
                    enabled = uiState.enableIopRecompiler
                )
            }
            row(
                "enable-vu0-recompiler",
                searchAs(
                    R.string.settings_enable_vu0_recompiler, R.string.settings_enable_vu0_recompiler_desc,
                    R.string.settings_help_enable_vu0_recompiler
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_enable_vu0_recompiler),
                    subtitle = stringResource(R.string.settings_enable_vu0_recompiler_desc),
                    checked = uiState.enableVu0Recompiler,
                    onCheckedChange = viewModel::setEnableVu0Recompiler,
                    helpText = stringResource(R.string.settings_help_enable_vu0_recompiler),
                    onResetToDefault = { viewModel.setEnableVu0Recompiler(defaults.enableVu0Recompiler) }
                )
            }
            row("opcode-families-open-vu0", searchAs(R.string.opcode_families_open_vu0)) {
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.opcode_families_open_vu0),
                    value = opcodeFamilyRowSummary(uiState.disabledVu0OpcodeFamilies.size, 0),
                    onClick = { onOpenVu0OpcodeFamilies?.invoke() },
                    enabled = uiState.enableVu0Recompiler
                )
            }
            row(
                "enable-vu1-recompiler",
                searchAs(
                    R.string.settings_enable_vu1_recompiler, R.string.settings_enable_vu1_recompiler_desc,
                    R.string.settings_help_enable_vu1_recompiler
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_enable_vu1_recompiler),
                    subtitle = stringResource(R.string.settings_enable_vu1_recompiler_desc),
                    checked = uiState.enableVu1Recompiler,
                    onCheckedChange = viewModel::setEnableVu1Recompiler,
                    helpText = stringResource(R.string.settings_help_enable_vu1_recompiler),
                    onResetToDefault = { viewModel.setEnableVu1Recompiler(defaults.enableVu1Recompiler) }
                )
            }
            row("opcode-families-open-vu1", searchAs(R.string.opcode_families_open_vu1)) {
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.opcode_families_open_vu1),
                    value = opcodeFamilyRowSummary(uiState.disabledVu1OpcodeFamilies.size, 0),
                    onClick = { onOpenVu1OpcodeFamilies?.invoke() },
                    enabled = uiState.enableVu1Recompiler
                )
            }
            row(
                "enable-fastmem",
                searchAs(R.string.settings_enable_fastmem, R.string.settings_enable_fastmem_desc, R.string.settings_help_enable_fastmem)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Bolt,
                    title = stringResource(R.string.settings_enable_fastmem),
                    subtitle = stringResource(R.string.settings_enable_fastmem_desc),
                    checked = uiState.enableFastmem,
                    onCheckedChange = viewModel::setEnableFastmem,
                    helpText = stringResource(R.string.settings_help_enable_fastmem),
                    onResetToDefault = { viewModel.setEnableFastmem(defaults.enableFastmem) }
                )
            }
            row("jit-section-note") {
                SettingsInlineNote(
                    text = stringResource(R.string.settings_jit_section_note)
                )
            }
            shownIf(!uiState.enableVu1Recompiler && uiState.enableMtvu, by = "enable-vu1-recompiler") {
                row("jit-mtvu-note") {
                    SettingsInlineNote(
                        text = stringResource(R.string.settings_jit_mtvu_note)
                    )
                }
            }
        }
    }
    section("cpu-float-modes", R.string.settings_cpu_float_modes) {
        with(env) {
            row(
                "ee-fpu-round-mode",
                searchAs(
                    R.string.settings_ee_fpu_round_mode, R.string.settings_float_round_nearest, R.string.settings_float_round_negative,
                    R.string.settings_float_round_positive, R.string.settings_float_round_chop, R.string.settings_help_ee_fpu_round_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_ee_fpu_round_mode),
                    options = floatRoundModeOptions(),
                    selectedValue = uiState.eeFpuRoundMode,
                    onSelect = viewModel::setEeFpuRoundMode,
                    helpText = stringResource(R.string.settings_help_ee_fpu_round_mode),
                    onResetToDefault = { viewModel.setEeFpuRoundMode(defaults.eeFpuRoundMode) }
                )
            }
            row(
                "vu0-round-mode",
                searchAs(
                    R.string.settings_vu0_round_mode, R.string.settings_float_round_nearest, R.string.settings_float_round_negative,
                    R.string.settings_float_round_positive, R.string.settings_float_round_chop, R.string.settings_help_vu0_round_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_vu0_round_mode),
                    options = floatRoundModeOptions(),
                    selectedValue = uiState.vu0RoundMode,
                    onSelect = viewModel::setVu0RoundMode,
                    helpText = stringResource(R.string.settings_help_vu0_round_mode),
                    onResetToDefault = { viewModel.setVu0RoundMode(defaults.vu0RoundMode) }
                )
            }
            row(
                "vu1-round-mode",
                searchAs(
                    R.string.settings_vu1_round_mode, R.string.settings_float_round_nearest, R.string.settings_float_round_negative,
                    R.string.settings_float_round_positive, R.string.settings_float_round_chop, R.string.settings_help_vu1_round_mode
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_vu1_round_mode),
                    options = floatRoundModeOptions(),
                    selectedValue = uiState.vu1RoundMode,
                    onSelect = viewModel::setVu1RoundMode,
                    helpText = stringResource(R.string.settings_help_vu1_round_mode),
                    onResetToDefault = { viewModel.setVu1RoundMode(defaults.vu1RoundMode) }
                )
            }
            row(
                "ee-fpu-clamping",
                searchAs(
                    R.string.settings_ee_fpu_clamping, R.string.settings_clamping_none, R.string.settings_clamping_normal,
                    R.string.settings_clamping_extra, R.string.settings_clamping_full, R.string.settings_help_ee_fpu_clamping
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_ee_fpu_clamping),
                    options = eeFpuClampingModeOptions(),
                    selectedValue = uiState.eeFpuClampingMode,
                    onSelect = viewModel::setEeFpuClampingMode,
                    helpText = stringResource(R.string.settings_help_ee_fpu_clamping),
                    onResetToDefault = { viewModel.setEeFpuClampingMode(defaults.eeFpuClampingMode) }
                )
            }
            row(
                "vu0-clamping",
                searchAs(
                    R.string.settings_vu0_clamping, R.string.settings_clamping_none, R.string.settings_clamping_normal,
                    R.string.settings_clamping_extra, R.string.settings_clamping_extra_sign, R.string.settings_help_vu0_clamping
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_vu0_clamping),
                    options = vuClampingModeOptions(),
                    selectedValue = uiState.vu0ClampingMode,
                    onSelect = viewModel::setVu0ClampingMode,
                    helpText = stringResource(R.string.settings_help_vu0_clamping),
                    onResetToDefault = { viewModel.setVu0ClampingMode(defaults.vu0ClampingMode) }
                )
            }
            row(
                "vu1-clamping",
                searchAs(
                    R.string.settings_vu1_clamping, R.string.settings_clamping_none, R.string.settings_clamping_normal,
                    R.string.settings_clamping_extra, R.string.settings_clamping_extra_sign, R.string.settings_help_vu1_clamping
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_vu1_clamping),
                    options = vuClampingModeOptions(),
                    selectedValue = uiState.vu1ClampingMode,
                    onSelect = viewModel::setVu1ClampingMode,
                    helpText = stringResource(R.string.settings_help_vu1_clamping),
                    onResetToDefault = { viewModel.setVu1ClampingMode(defaults.vu1ClampingMode) }
                )
            }
            row(
                "game-fixes",
                searchAs(R.string.settings_game_fixes, R.string.settings_game_fixes_desc, R.string.settings_help_game_fixes)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_game_fixes),
                    subtitle = stringResource(R.string.settings_game_fixes_desc),
                    checked = uiState.enableGameFixes,
                    onCheckedChange = viewModel::setEnableGameFixes,
                    helpText = stringResource(R.string.settings_help_game_fixes),
                    onResetToDefault = { viewModel.setEnableGameFixes(defaults.enableGameFixes) }
                )
            }
            row(
                "auto-gs-hw-fixes",
                searchAs(
                    R.string.settings_auto_gs_hw_fixes, R.string.settings_auto_gs_hw_fixes_desc, R.string.settings_help_auto_gs_hw_fixes
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Tune,
                    title = stringResource(R.string.settings_auto_gs_hw_fixes),
                    subtitle = stringResource(R.string.settings_auto_gs_hw_fixes_desc),
                    checked = uiState.autoGsHardwareFixes,
                    onCheckedChange = viewModel::setAutoGsHardwareFixes,
                    helpText = stringResource(R.string.settings_help_auto_gs_hw_fixes),
                    onResetToDefault = { viewModel.setAutoGsHardwareFixes(defaults.autoGsHardwareFixes) }
                )
            }
            row(
                "ee-timing-hack",
                searchAs(R.string.settings_ee_timing_hack, R.string.settings_ee_timing_hack_desc, R.string.settings_help_ee_timing_hack)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Schedule,
                    title = stringResource(R.string.settings_ee_timing_hack),
                    subtitle = stringResource(R.string.settings_ee_timing_hack_desc),
                    checked = uiState.enableEeTimingHack,
                    onCheckedChange = viewModel::setEnableEeTimingHack,
                    helpText = stringResource(R.string.settings_help_ee_timing_hack),
                    onResetToDefault = { viewModel.setEnableEeTimingHack(defaults.enableEeTimingHack) }
                )
            }
            if (onOpenGameDbBrowser != null) {
                row(
                    "gamedb-browser-settings-card-title",
                    searchAs(
                        R.string.gamedb_browser_settings_card_title, R.string.gamedb_browser_settings_card_desc,
                        R.string.gamedb_browser_browse
                    )
                ) {
                    ActionItem(
                        icon = Icons.Rounded.Visibility,
                        title = stringResource(R.string.gamedb_browser_settings_card_title),
                        subtitle = stringResource(R.string.gamedb_browser_settings_card_desc),
                        actionIcon = Icons.Rounded.Search,
                        actionLabel = stringResource(R.string.gamedb_browser_browse),
                        onClick = onOpenGameDbBrowser ?: {}
                    )
                }
            }
            row("cpu-float-modes-note") {
                SettingsInlineNote(
                    text = stringResource(R.string.settings_cpu_float_modes_note)
                )
            }
        }
    }
    section("speed-hacks", R.string.settings_speed_hacks) {
        with(env) {
            row(
                "performance-preset-custom",
                searchAs(
                    R.string.onboarding_profile_title, R.string.onboarding_profile_safe_title, R.string.onboarding_profile_fast_title,
                    R.string.onboarding_profile_ultra_title, R.string.onboarding_profile_subtitle
                )
            ) {
                // performanceProfile is derived from the effective values; CUSTOM selects
                // no option and is flagged in the title.
                val profileTitle = stringResource(R.string.onboarding_profile_title)
                ChoiceSection(
                    title = if (uiState.performanceProfile == PerformanceProfiles.CUSTOM) {
                        "$profileTitle: ${stringResource(R.string.settings_performance_preset_custom)}"
                    } else {
                        profileTitle
                    },
                    options = listOf(
                        PerformanceProfiles.SAFE to stringResource(R.string.onboarding_profile_safe_title),
                        PerformanceProfiles.FAST to stringResource(R.string.onboarding_profile_fast_title),
                        PerformanceProfiles.ULTRA to stringResource(R.string.onboarding_profile_ultra_title)
                    ),
                    selectedValue = uiState.performanceProfile,
                    onSelect = viewModel::setPerformanceProfile,
                    helpText = stringResource(R.string.onboarding_profile_subtitle),
                    onResetToDefault = { viewModel.setPerformanceProfile(defaults.performanceProfile) }
                )
            }
            row(
                "frame-limiter",
                searchAs(R.string.settings_frame_limiter, R.string.settings_frame_limiter_desc, R.string.settings_help_frame_limiter)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_frame_limiter),
                    subtitle = stringResource(R.string.settings_frame_limiter_desc),
                    checked = uiState.frameLimitEnabled,
                    onCheckedChange = viewModel::setFrameLimitEnabled,
                    helpText = stringResource(R.string.settings_help_frame_limiter),
                    onResetToDefault = { viewModel.setFrameLimitEnabled(defaults.frameLimitEnabled) }
                )
            }
            row("vsync", searchAs(R.string.settings_vsync, R.string.settings_vsync_desc, R.string.settings_help_vsync)) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_vsync),
                    subtitle = stringResource(R.string.settings_vsync_desc),
                    checked = uiState.vSyncEnabled,
                    onCheckedChange = viewModel::setVSyncEnabled,
                    helpText = stringResource(R.string.settings_help_vsync),
                    onResetToDefault = { viewModel.setVSyncEnabled(defaults.vSyncEnabled) }
                )
            }
            row("fast-forward-speed", searchAs(R.string.settings_fast_forward_speed, R.string.settings_help_fast_forward_speed)) {
                SliderItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_fast_forward_speed),
                    subtitle = stringResource(
                        R.string.settings_fast_forward_speed_desc,
                        formatSpeedMultiplier(uiState.fastForwardSpeed)
                    ),
                    value = uiState.fastForwardSpeed,
                    range = AppPreferences.MIN_FAST_FORWARD_SPEED..AppPreferences.MAX_FAST_FORWARD_SPEED,
                    steps = 14,
                    onValueChange = viewModel::setFastForwardSpeed,
                    valueLabel = { formatSpeedMultiplier(it) },
                    helpText = stringResource(R.string.settings_help_fast_forward_speed),
                    onResetToDefault = { viewModel.setFastForwardSpeed(defaults.fastForwardSpeed) }
                )
            }
            row(
                "target-fps-mode",
                searchAs(
                    R.string.settings_target_fps_mode, R.string.settings_target_fps_auto, R.string.settings_target_fps_manual,
                    R.string.settings_help_target_fps
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_target_fps_mode),
                    options = listOf(
                        0 to stringResource(R.string.settings_target_fps_auto),
                        1 to stringResource(R.string.settings_target_fps_manual)
                    ),
                    selectedValue = if (uiState.targetFps <= 0) 0 else 1,
                    onSelect = { mode ->
                        viewModel.setTargetFps(
                            if (mode == 0) 0 else resolveManualTargetFps(uiState.targetFps, defaults.targetFps)
                        )
                    },
                    helpText = stringResource(R.string.settings_help_target_fps),
                    onResetToDefault = { viewModel.setTargetFps(defaults.targetFps) }
                )
            }
            shownIf(uiState.targetFps > 0, by = "target-fps-mode") {
                row("target-fps", searchAs(R.string.settings_target_fps, R.string.settings_help_target_fps)) {
                    SliderItem(
                        icon = Icons.Rounded.Speed,
                        title = stringResource(R.string.settings_target_fps),
                        subtitle = stringResource(
                            R.string.settings_target_fps_desc,
                            uiState.targetFps
                        ),
                        value = uiState.targetFps.toFloat(),
                        range = 20f..120f,
                        steps = 99,
                        onValueChange = { viewModel.setTargetFps(it.toInt()) },
                        helpText = stringResource(R.string.settings_help_target_fps),
                        onResetToDefault = { viewModel.setTargetFps(defaults.targetFps) }
                    )
                }
            }
            row("ntsc-framerate", searchAs(R.string.settings_ntsc_framerate, R.string.settings_help_ntsc_framerate)) {
                SliderItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_ntsc_framerate),
                    subtitle = stringResource(
                        R.string.settings_region_framerate_desc,
                        formatFramerateHz(uiState.ntscFramerate)
                    ),
                    value = uiState.ntscFramerate,
                    range = 20f..120f,
                    steps = 199,
                    onValueChange = viewModel::setNtscFramerate,
                    valueLabel = { formatFramerateHz(it) },
                    helpText = stringResource(R.string.settings_help_ntsc_framerate),
                    onResetToDefault = { viewModel.setNtscFramerate(defaults.ntscFramerate) }
                )
            }
            row("pal-framerate", searchAs(R.string.settings_pal_framerate, R.string.settings_help_pal_framerate)) {
                SliderItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_pal_framerate),
                    subtitle = stringResource(
                        R.string.settings_region_framerate_desc,
                        formatFramerateHz(uiState.palFramerate)
                    ),
                    value = uiState.palFramerate,
                    range = 20f..120f,
                    steps = 199,
                    onValueChange = viewModel::setPalFramerate,
                    valueLabel = { formatFramerateHz(it) },
                    helpText = stringResource(R.string.settings_help_pal_framerate),
                    onResetToDefault = { viewModel.setPalFramerate(defaults.palFramerate) }
                )
            }
            row("ee-cycle-rate", searchAs(R.string.settings_ee_cycle_rate, R.string.settings_help_ee_cycle_rate)) {
                ChoiceSection(
                    title = stringResource(R.string.settings_ee_cycle_rate),
                    options = listOf(
                        -3 to "50%",
                        -2 to "60%",
                        -1 to "75%",
                        0 to "100%",
                        1 to "130%",
                        2 to "180%",
                        3 to "300%"
                    ),
                    selectedValue = uiState.eeCycleRate,
                    onSelect = viewModel::setEeCycleRate,
                    helpText = stringResource(R.string.settings_help_ee_cycle_rate),
                    onResetToDefault = { viewModel.setEeCycleRate(defaults.eeCycleRate) }
                )
            }
            row(
                "ee-cycle-skip",
                searchAs(
                    R.string.settings_ee_cycle_skip, R.string.settings_ee_cycle_disabled, R.string.settings_ee_cycle_mild,
                    R.string.settings_ee_cycle_moderate, R.string.settings_ee_cycle_maximum, R.string.settings_help_ee_cycle_skip
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_ee_cycle_skip),
                    options = listOf(
                        0 to stringResource(R.string.settings_ee_cycle_disabled),
                        1 to stringResource(R.string.settings_ee_cycle_mild),
                        2 to stringResource(R.string.settings_ee_cycle_moderate),
                        3 to stringResource(R.string.settings_ee_cycle_maximum)
                    ),
                    selectedValue = uiState.eeCycleSkip,
                    onSelect = viewModel::setEeCycleSkip,
                    helpText = stringResource(R.string.settings_help_ee_cycle_skip),
                    onResetToDefault = { viewModel.setEeCycleSkip(defaults.eeCycleSkip) }
                )
            }
            row(
                "wait-loop-speedhack",
                searchAs(
                    R.string.settings_wait_loop_speedhack, R.string.settings_wait_loop_speedhack_desc,
                    R.string.settings_help_wait_loop_speedhack
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_wait_loop_speedhack),
                    subtitle = stringResource(R.string.settings_wait_loop_speedhack_desc),
                    checked = uiState.enableWaitLoopSpeedhack,
                    onCheckedChange = viewModel::setEnableWaitLoopSpeedhack,
                    helpText = stringResource(R.string.settings_help_wait_loop_speedhack),
                    onResetToDefault = { viewModel.setEnableWaitLoopSpeedhack(defaults.enableWaitLoopSpeedhack) }
                )
            }
            row(
                "intc-stat-speedhack",
                searchAs(
                    R.string.settings_intc_stat_speedhack, R.string.settings_intc_stat_speedhack_desc,
                    R.string.settings_help_intc_stat_speedhack
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_intc_stat_speedhack),
                    subtitle = stringResource(R.string.settings_intc_stat_speedhack_desc),
                    checked = uiState.enableIntcStatSpeedhack,
                    onCheckedChange = viewModel::setEnableIntcStatSpeedhack,
                    helpText = stringResource(R.string.settings_help_intc_stat_speedhack),
                    onResetToDefault = { viewModel.setEnableIntcStatSpeedhack(defaults.enableIntcStatSpeedhack) }
                )
            }
            row(
                "vu-flag-hack",
                searchAs(R.string.settings_vu_flag_hack, R.string.settings_vu_flag_hack_desc, R.string.settings_help_vu_flag_hack)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_vu_flag_hack),
                    subtitle = stringResource(R.string.settings_vu_flag_hack_desc),
                    checked = uiState.enableVuFlagHack,
                    onCheckedChange = viewModel::setEnableVuFlagHack,
                    helpText = stringResource(R.string.settings_help_vu_flag_hack),
                    onResetToDefault = { viewModel.setEnableVuFlagHack(defaults.enableVuFlagHack) }
                )
            }
            row(
                "instant-vu1",
                searchAs(R.string.settings_instant_vu1, R.string.settings_instant_vu1_desc, R.string.settings_help_instant_vu1)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_instant_vu1),
                    subtitle = stringResource(R.string.settings_instant_vu1_desc),
                    checked = uiState.enableInstantVu1,
                    onCheckedChange = viewModel::setEnableInstantVu1,
                    helpText = stringResource(R.string.settings_help_instant_vu1),
                    onResetToDefault = { viewModel.setEnableInstantVu1(defaults.enableInstantVu1) }
                )
            }
            row(
                "low-latency-mode",
                searchAs(
                    R.string.settings_low_latency_mode, R.string.settings_low_latency_mode_desc, R.string.settings_help_low_latency_mode
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_low_latency_mode),
                    subtitle = stringResource(R.string.settings_low_latency_mode_desc),
                    checked = uiState.lowLatencyMode,
                    onCheckedChange = viewModel::setLowLatencyMode,
                    helpText = stringResource(R.string.settings_help_low_latency_mode),
                    onResetToDefault = { viewModel.setLowLatencyMode(defaults.lowLatencyMode) }
                )
            }
            row(
                "skip-duplicate-frames",
                searchAs(
                    R.string.settings_skip_duplicate_frames, R.string.settings_skip_duplicate_frames_desc,
                    R.string.settings_help_skip_duplicate_frames
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_skip_duplicate_frames),
                    subtitle = stringResource(R.string.settings_skip_duplicate_frames_desc),
                    checked = uiState.skipDuplicateFrames,
                    onCheckedChange = viewModel::setSkipDuplicateFrames,
                    helpText = stringResource(R.string.settings_help_skip_duplicate_frames),
                    onResetToDefault = { viewModel.setSkipDuplicateFrames(defaults.skipDuplicateFrames) }
                )
            }
            row("frame-skip", searchAs(R.string.settings_frame_skip, R.string.settings_frame_skip_off, R.string.settings_help_frame_skip)) {
                ChoiceSection(
                    title = stringResource(R.string.settings_frame_skip),
                    options = listOf(
                        0 to stringResource(R.string.settings_frame_skip_off),
                        1 to "1",
                        2 to "2",
                        3 to "3",
                        4 to "4"
                    ),
                    selectedValue = uiState.frameSkip,
                    onSelect = viewModel::setFrameSkip,
                    helpText = stringResource(R.string.settings_help_frame_skip),
                    onResetToDefault = { viewModel.setFrameSkip(defaults.frameSkip) }
                )
            }
            row("mtvu", searchAs(R.string.settings_mtvu, R.string.settings_mtvu_desc, R.string.settings_help_mtvu)) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_mtvu),
                    subtitle = stringResource(R.string.settings_mtvu_desc),
                    checked = uiState.enableMtvu && uiState.enableVu1Recompiler,
                    onCheckedChange = viewModel::setEnableMtvu,
                    helpText = stringResource(R.string.settings_help_mtvu),
                    onResetToDefault = { viewModel.setEnableMtvu(defaults.enableMtvu) },
                    enabled = uiState.enableVu1Recompiler
                )
            }
            row(
                "iop-thread",
                searchAs(R.string.settings_iop_thread, R.string.settings_iop_thread_desc, R.string.settings_help_iop_thread)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_iop_thread),
                    subtitle = stringResource(R.string.settings_iop_thread_desc),
                    checked = uiState.enableIopThread,
                    onCheckedChange = viewModel::setEnableIopThread,
                    helpText = stringResource(R.string.settings_help_iop_thread),
                    onResetToDefault = { viewModel.setEnableIopThread(defaults.enableIopThread) }
                )
            }
            row("vu-aot", searchAs(R.string.settings_vu_aot, R.string.settings_vu_aot_desc, R.string.settings_help_vu_aot)) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_vu_aot),
                    subtitle = stringResource(R.string.settings_vu_aot_desc),
                    checked = uiState.enableVUAot,
                    onCheckedChange = viewModel::setEnableVUAot,
                    helpText = stringResource(R.string.settings_help_vu_aot),
                    onResetToDefault = { viewModel.setEnableVUAot(defaults.enableVUAot) }
                )
            }
            row(
                "gs-back-thread",
                searchAs(R.string.settings_gs_back_thread, R.string.settings_gs_back_thread_desc, R.string.settings_help_gs_back_thread)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_gs_back_thread),
                    subtitle = stringResource(R.string.settings_gs_back_thread_desc),
                    checked = uiState.enableGsBackThread,
                    onCheckedChange = viewModel::setEnableGsBackThread,
                    helpText = stringResource(R.string.settings_help_gs_back_thread),
                    onResetToDefault = { viewModel.setEnableGsBackThread(defaults.enableGsBackThread) },
                    enabled = uiState.renderer != 12 && (uiState.renderer == 13 || uiState.hwDownloadMode != 3)
                )
            }
            row(
                "thread-pinning",
                searchAs(R.string.settings_thread_pinning, R.string.settings_thread_pinning_desc, R.string.settings_help_thread_pinning)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_thread_pinning),
                    subtitle = stringResource(R.string.settings_thread_pinning_desc),
                    checked = uiState.enableThreadPinning,
                    onCheckedChange = viewModel::setEnableThreadPinning,
                    helpText = stringResource(R.string.settings_help_thread_pinning),
                    onResetToDefault = { viewModel.setEnableThreadPinning(defaults.enableThreadPinning) }
                )
            }
            row("fast-boot", searchAs(R.string.settings_fast_boot, R.string.settings_fast_boot_desc, R.string.settings_help_fast_boot)) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_fast_boot),
                    subtitle = stringResource(R.string.settings_fast_boot_desc),
                    checked = uiState.enableFastBoot,
                    onCheckedChange = viewModel::setEnableFastBoot,
                    helpText = stringResource(R.string.settings_help_fast_boot),
                    onResetToDefault = { viewModel.setEnableFastBoot(defaults.enableFastBoot) }
                )
            }
            row("fast-cdvd", searchAs(R.string.settings_fast_cdvd, R.string.settings_fast_cdvd_desc, R.string.settings_help_fast_cdvd)) {
                ToggleItem(
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_fast_cdvd),
                    subtitle = stringResource(R.string.settings_fast_cdvd_desc),
                    checked = uiState.enableFastCdvd,
                    onCheckedChange = viewModel::setEnableFastCdvd,
                    helpText = stringResource(R.string.settings_help_fast_cdvd),
                    onResetToDefault = { viewModel.setEnableFastCdvd(defaults.enableFastCdvd) }
                )
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.fixesTab() {
    section("image-processing", R.string.settings_image_processing) {
        with(env) {
            row(
                "deinterlacing",
                searchAs(
                    R.string.settings_deinterlacing, R.string.settings_deinterlacing_automatic, R.string.settings_deinterlacing_off,
                    R.string.settings_deinterlacing_weave_tff, R.string.settings_deinterlacing_weave_bff,
                    R.string.settings_deinterlacing_bob_tff, R.string.settings_deinterlacing_bob_bff,
                    R.string.settings_deinterlacing_blend_tff, R.string.settings_deinterlacing_blend_bff,
                    R.string.settings_deinterlacing_adaptive_tff, R.string.settings_deinterlacing_adaptive_bff,
                    R.string.settings_help_deinterlacing
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_deinterlacing),
                    options = deinterlacingOptions(),
                    selectedValue = uiState.deinterlaceMode,
                    onSelect = viewModel::setDeinterlaceMode,
                    helpText = stringResource(R.string.settings_help_deinterlacing),
                    onResetToDefault = { viewModel.setDeinterlaceMode(defaults.deinterlaceMode) }
                )
            }
            row(
                "dithering",
                searchAs(
                    R.string.settings_dithering, R.string.settings_dithering_off, R.string.settings_dithering_scaled,
                    R.string.settings_dithering_unscaled, R.string.settings_dithering_force_32bit, R.string.settings_help_dithering
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_dithering),
                    options = ditheringOptions(),
                    selectedValue = uiState.dithering,
                    onSelect = viewModel::setDithering,
                    helpText = stringResource(R.string.settings_help_dithering),
                    onResetToDefault = { viewModel.setDithering(defaults.dithering) }
                )
            }
        }
    }
    section("patches-section", R.string.settings_patches_section) {
        with(env) {
            row(
                "widescreen-patches",
                searchAs(
                    R.string.settings_widescreen_patches, R.string.settings_widescreen_patches_desc,
                    R.string.settings_help_widescreen_patches
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Visibility,
                    title = stringResource(R.string.settings_widescreen_patches),
                    subtitle = stringResource(R.string.settings_widescreen_patches_desc),
                    checked = uiState.enableWidescreenPatches,
                    onCheckedChange = viewModel::setEnableWidescreenPatches,
                    helpText = stringResource(R.string.settings_help_widescreen_patches),
                    onResetToDefault = { viewModel.setEnableWidescreenPatches(defaults.enableWidescreenPatches) }
                )
            }
            row(
                "no-interlacing-patches",
                searchAs(
                    R.string.settings_no_interlacing_patches, R.string.settings_no_interlacing_patches_desc,
                    R.string.settings_help_no_interlacing_patches
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.Visibility,
                    title = stringResource(R.string.settings_no_interlacing_patches),
                    subtitle = stringResource(R.string.settings_no_interlacing_patches_desc),
                    checked = uiState.enableNoInterlacingPatches,
                    onCheckedChange = viewModel::setEnableNoInterlacingPatches,
                    helpText = stringResource(R.string.settings_help_no_interlacing_patches),
                    onResetToDefault = { viewModel.setEnableNoInterlacingPatches(defaults.enableNoInterlacingPatches) }
                )
            }
            row("anti-blur", searchAs(R.string.settings_anti_blur, R.string.settings_anti_blur_desc, R.string.settings_help_anti_blur)) {
                ToggleItem(
                    icon = Icons.Rounded.Visibility,
                    title = stringResource(R.string.settings_anti_blur),
                    subtitle = stringResource(R.string.settings_anti_blur_desc),
                    checked = uiState.antiBlur,
                    onCheckedChange = viewModel::setAntiBlur,
                    helpText = stringResource(R.string.settings_help_anti_blur),
                    onResetToDefault = { viewModel.setAntiBlur(defaults.antiBlur) }
                )
            }
        }
    }
    section("hardware-fixes", R.string.settings_hardware_fixes) {
        with(env) {
            row(
                "cpu-sprite-render-size",
                searchAs(
                    R.string.settings_cpu_sprite_render_size, R.string.settings_disabled_short,
                    R.string.settings_help_cpu_sprite_render_size
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_cpu_sprite_render_size),
                    options = cpuSpriteRenderSizeOptions(),
                    selectedValue = uiState.cpuSpriteRenderSize,
                    onSelect = viewModel::setCpuSpriteRenderSize,
                    helpText = stringResource(R.string.settings_help_cpu_sprite_render_size),
                    onResetToDefault = { viewModel.setCpuSpriteRenderSize(defaults.cpuSpriteRenderSize) }
                )
            }
            row(
                "cpu-sprite-render-level",
                searchAs(
                    R.string.settings_cpu_sprite_render_level, R.string.settings_cpu_sprite_render_level_sprites,
                    R.string.settings_cpu_sprite_render_level_triangles, R.string.settings_cpu_sprite_render_level_blended,
                    R.string.settings_help_cpu_sprite_render_level
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_cpu_sprite_render_level),
                    options = cpuSpriteRenderLevelOptions(),
                    selectedValue = uiState.cpuSpriteRenderLevel,
                    onSelect = viewModel::setCpuSpriteRenderLevel,
                    helpText = stringResource(R.string.settings_help_cpu_sprite_render_level),
                    onResetToDefault = { viewModel.setCpuSpriteRenderLevel(defaults.cpuSpriteRenderLevel) }
                )
            }
            row(
                "software-clut-render",
                searchAs(
                    R.string.settings_software_clut_render, R.string.settings_disabled_short, R.string.settings_normal_short,
                    R.string.settings_aggressive_short, R.string.settings_help_software_clut_render
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_software_clut_render),
                    options = softwareClutRenderOptions(),
                    selectedValue = uiState.softwareClutRender,
                    onSelect = viewModel::setSoftwareClutRender,
                    helpText = stringResource(R.string.settings_help_software_clut_render),
                    onResetToDefault = { viewModel.setSoftwareClutRender(defaults.softwareClutRender) }
                )
            }
            row(
                "gpu-target-clut",
                searchAs(
                    R.string.settings_gpu_target_clut, R.string.settings_hw_download_mode_disabled,
                    R.string.settings_gpu_target_clut_exact, R.string.settings_gpu_target_clut_inside,
                    R.string.settings_help_gpu_target_clut
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_gpu_target_clut),
                    options = gpuTargetClutOptions(),
                    selectedValue = uiState.gpuTargetClutMode,
                    onSelect = viewModel::setGpuTargetClutMode,
                    helpText = stringResource(R.string.settings_help_gpu_target_clut),
                    onResetToDefault = { viewModel.setGpuTargetClutMode(defaults.gpuTargetClutMode) }
                )
            }
            row(
                "auto-flush-hardware",
                searchAs(
                    R.string.settings_auto_flush_hardware, R.string.settings_hw_download_mode_disabled,
                    R.string.settings_auto_flush_sprites, R.string.settings_auto_flush_all, R.string.settings_help_auto_flush_hardware
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_auto_flush_hardware),
                    options = autoFlushHardwareOptions(),
                    selectedValue = uiState.autoFlushHardware,
                    onSelect = viewModel::setAutoFlushHardware,
                    helpText = stringResource(R.string.settings_help_auto_flush_hardware),
                    onResetToDefault = { viewModel.setAutoFlushHardware(defaults.autoFlushHardware) }
                )
            }
            row("skip-draw-start", searchAs(R.string.settings_skip_draw_start, R.string.settings_help_skip_draw_start)) {
                SliderItem(
                    icon = Icons.Rounded.SettingsSuggest,
                    title = stringResource(R.string.settings_skip_draw_start),
                    subtitle = uiState.skipDrawStart.toString(),
                    value = uiState.skipDrawStart.toFloat(),
                    range = 0f..100f,
                    steps = 99,
                    onValueChange = { viewModel.setSkipDrawStart(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_skip_draw_start),
                    onResetToDefault = { viewModel.setSkipDrawStart(defaults.skipDrawStart) }
                )
            }
            row("skip-draw-end", searchAs(R.string.settings_skip_draw_end, R.string.settings_help_skip_draw_end)) {
                SliderItem(
                    icon = Icons.Rounded.SettingsSuggest,
                    title = stringResource(R.string.settings_skip_draw_end),
                    subtitle = uiState.skipDrawEnd.toString(),
                    value = uiState.skipDrawEnd.toFloat(),
                    range = 0f..100f,
                    steps = 99,
                    onValueChange = { viewModel.setSkipDrawEnd(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_skip_draw_end),
                    onResetToDefault = { viewModel.setSkipDrawEnd(defaults.skipDrawEnd) }
                )
            }
            row(
                "cpu-framebuffer-conversion",
                searchAs(
                    R.string.settings_cpu_framebuffer_conversion, R.string.settings_cpu_framebuffer_conversion_desc,
                    R.string.settings_help_cpu_framebuffer_conversion
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_cpu_framebuffer_conversion),
                    subtitle = stringResource(R.string.settings_cpu_framebuffer_conversion_desc),
                    checked = uiState.cpuFramebufferConversion,
                    onCheckedChange = viewModel::setCpuFramebufferConversion,
                    helpText = stringResource(R.string.settings_help_cpu_framebuffer_conversion),
                    onResetToDefault = { viewModel.setCpuFramebufferConversion(defaults.cpuFramebufferConversion) }
                )
            }
            row(
                "disable-depth-conversion",
                searchAs(
                    R.string.settings_disable_depth_conversion, R.string.settings_disable_depth_conversion_desc,
                    R.string.settings_help_disable_depth_conversion
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_disable_depth_conversion),
                    subtitle = stringResource(R.string.settings_disable_depth_conversion_desc),
                    checked = uiState.disableDepthConversion,
                    onCheckedChange = viewModel::setDisableDepthConversion,
                    helpText = stringResource(R.string.settings_help_disable_depth_conversion),
                    onResetToDefault = { viewModel.setDisableDepthConversion(defaults.disableDepthConversion) }
                )
            }
            row(
                "disable-safe-features",
                searchAs(
                    R.string.settings_disable_safe_features, R.string.settings_disable_safe_features_desc,
                    R.string.settings_help_disable_safe_features
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_disable_safe_features),
                    subtitle = stringResource(R.string.settings_disable_safe_features_desc),
                    checked = uiState.disableSafeFeatures,
                    onCheckedChange = viewModel::setDisableSafeFeatures,
                    helpText = stringResource(R.string.settings_help_disable_safe_features),
                    onResetToDefault = { viewModel.setDisableSafeFeatures(defaults.disableSafeFeatures) }
                )
            }
            row(
                "disable-render-fixes",
                searchAs(
                    R.string.settings_disable_render_fixes, R.string.settings_disable_render_fixes_desc,
                    R.string.settings_help_disable_render_fixes
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_disable_render_fixes),
                    subtitle = stringResource(R.string.settings_disable_render_fixes_desc),
                    checked = uiState.disableRenderFixes,
                    onCheckedChange = viewModel::setDisableRenderFixes,
                    helpText = stringResource(R.string.settings_help_disable_render_fixes),
                    onResetToDefault = { viewModel.setDisableRenderFixes(defaults.disableRenderFixes) }
                )
            }
            row(
                "preload-frame-data",
                searchAs(
                    R.string.settings_preload_frame_data, R.string.settings_preload_frame_data_desc,
                    R.string.settings_help_preload_frame_data
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_preload_frame_data),
                    subtitle = stringResource(R.string.settings_preload_frame_data_desc),
                    checked = uiState.preloadFrameData,
                    onCheckedChange = viewModel::setPreloadFrameData,
                    helpText = stringResource(R.string.settings_help_preload_frame_data),
                    onResetToDefault = { viewModel.setPreloadFrameData(defaults.preloadFrameData) }
                )
            }
            row(
                "disable-partial-invalidation",
                searchAs(
                    R.string.settings_disable_partial_invalidation, R.string.settings_disable_partial_invalidation_desc,
                    R.string.settings_help_disable_partial_invalidation
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_disable_partial_invalidation),
                    subtitle = stringResource(R.string.settings_disable_partial_invalidation_desc),
                    checked = uiState.disablePartialInvalidation,
                    onCheckedChange = viewModel::setDisablePartialInvalidation,
                    helpText = stringResource(R.string.settings_help_disable_partial_invalidation),
                    onResetToDefault = { viewModel.setDisablePartialInvalidation(defaults.disablePartialInvalidation) }
                )
            }
            row(
                "texture-inside-rt",
                searchAs(
                    R.string.settings_texture_inside_rt, R.string.settings_hw_download_mode_disabled,
                    R.string.settings_texture_inside_rt_inside, R.string.settings_texture_inside_rt_merge,
                    R.string.settings_help_texture_inside_rt
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_texture_inside_rt),
                    options = textureInsideRtOptions(),
                    selectedValue = uiState.textureInsideRt,
                    onSelect = viewModel::setTextureInsideRt,
                    helpText = stringResource(R.string.settings_help_texture_inside_rt),
                    onResetToDefault = { viewModel.setTextureInsideRt(defaults.textureInsideRt) }
                )
            }
            row(
                "read-targets-on-close",
                searchAs(
                    R.string.settings_read_targets_on_close, R.string.settings_read_targets_on_close_desc,
                    R.string.settings_help_read_targets_on_close
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_read_targets_on_close),
                    subtitle = stringResource(R.string.settings_read_targets_on_close_desc),
                    checked = uiState.readTargetsOnClose,
                    onCheckedChange = viewModel::setReadTargetsOnClose,
                    helpText = stringResource(R.string.settings_help_read_targets_on_close),
                    onResetToDefault = { viewModel.setReadTargetsOnClose(defaults.readTargetsOnClose) }
                )
            }
            row(
                "estimate-texture-region",
                searchAs(
                    R.string.settings_estimate_texture_region, R.string.settings_estimate_texture_region_desc,
                    R.string.settings_help_estimate_texture_region
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_estimate_texture_region),
                    subtitle = stringResource(R.string.settings_estimate_texture_region_desc),
                    checked = uiState.estimateTextureRegion,
                    onCheckedChange = viewModel::setEstimateTextureRegion,
                    helpText = stringResource(R.string.settings_help_estimate_texture_region),
                    onResetToDefault = { viewModel.setEstimateTextureRegion(defaults.estimateTextureRegion) }
                )
            }
            row(
                "gpu-palette-conversion",
                searchAs(
                    R.string.settings_gpu_palette_conversion, R.string.settings_gpu_palette_conversion_desc,
                    R.string.settings_help_gpu_palette_conversion
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_gpu_palette_conversion),
                    subtitle = stringResource(R.string.settings_gpu_palette_conversion_desc),
                    checked = uiState.gpuPaletteConversion,
                    onCheckedChange = viewModel::setGpuPaletteConversion,
                    helpText = stringResource(R.string.settings_help_gpu_palette_conversion),
                    onResetToDefault = { viewModel.setGpuPaletteConversion(defaults.gpuPaletteConversion) }
                )
            }
        }
    }
    section("upscaling-fixes", R.string.settings_upscaling_fixes) {
        with(env) {
            row(
                "half-pixel-offset",
                searchAs(
                    R.string.settings_half_pixel_offset, R.string.settings_half_pixel_off, R.string.settings_half_pixel_normal,
                    R.string.settings_half_pixel_special, R.string.settings_half_pixel_special_aggressive,
                    R.string.settings_half_pixel_native, R.string.settings_half_pixel_native_tex,
                    R.string.settings_help_half_pixel_offset
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_half_pixel_offset),
                    options = halfPixelOffsetOptions(),
                    selectedValue = uiState.halfPixelOffset,
                    onSelect = viewModel::setHalfPixelOffset,
                    helpText = stringResource(R.string.settings_help_half_pixel_offset),
                    onResetToDefault = { viewModel.setHalfPixelOffset(defaults.halfPixelOffset) }
                )
            }
            row(
                "native-scaling",
                searchAs(
                    R.string.settings_native_scaling, R.string.settings_native_scaling_off, R.string.settings_native_scaling_normal,
                    R.string.settings_native_scaling_aggressive, R.string.settings_native_scaling_normal_maintain_upscale,
                    R.string.settings_native_scaling_aggressive_maintain_upscale, R.string.settings_help_native_scaling
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_native_scaling),
                    options = nativeScalingOptions(),
                    selectedValue = uiState.nativeScaling,
                    onSelect = viewModel::setNativeScaling,
                    helpText = stringResource(R.string.settings_help_native_scaling),
                    onResetToDefault = { viewModel.setNativeScaling(defaults.nativeScaling) }
                )
            }
            row(
                "round-sprite",
                searchAs(
                    R.string.settings_round_sprite, R.string.settings_half_pixel_off, R.string.settings_round_sprite_half,
                    R.string.settings_round_sprite_full, R.string.settings_help_round_sprite
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_round_sprite),
                    options = roundSpriteOptions(),
                    selectedValue = uiState.roundSprite,
                    onSelect = viewModel::setRoundSprite,
                    helpText = stringResource(R.string.settings_help_round_sprite),
                    onResetToDefault = { viewModel.setRoundSprite(defaults.roundSprite) }
                )
            }
            row(
                "bilinear-upscale",
                searchAs(
                    R.string.settings_bilinear_upscale, R.string.settings_trilinear_filtering_auto,
                    R.string.settings_bilinear_upscale_force_bilinear, R.string.settings_bilinear_upscale_force_nearest,
                    R.string.settings_help_bilinear_upscale
                )
            ) {
                ChoiceSection(
                    title = stringResource(R.string.settings_bilinear_upscale),
                    options = bilinearUpscaleOptions(),
                    selectedValue = uiState.bilinearUpscale,
                    onSelect = viewModel::setBilinearUpscale,
                    helpText = stringResource(R.string.settings_help_bilinear_upscale),
                    onResetToDefault = { viewModel.setBilinearUpscale(defaults.bilinearUpscale) }
                )
            }
            row("texture-offset-x", searchAs(R.string.settings_texture_offset_x, R.string.settings_help_texture_offset_x)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_texture_offset_x),
                    subtitle = uiState.textureOffsetX.toString(),
                    value = uiState.textureOffsetX.toFloat(),
                    range = -512f..512f,
                    steps = 1023,
                    onValueChange = { viewModel.setTextureOffsetX(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_texture_offset_x),
                    onResetToDefault = { viewModel.setTextureOffsetX(defaults.textureOffsetX) }
                )
            }
            row("texture-offset-y", searchAs(R.string.settings_texture_offset_y, R.string.settings_help_texture_offset_y)) {
                SliderItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_texture_offset_y),
                    subtitle = uiState.textureOffsetY.toString(),
                    value = uiState.textureOffsetY.toFloat(),
                    range = -512f..512f,
                    steps = 1023,
                    onValueChange = { viewModel.setTextureOffsetY(it.toInt()) },
                    helpText = stringResource(R.string.settings_help_texture_offset_y),
                    onResetToDefault = { viewModel.setTextureOffsetY(defaults.textureOffsetY) }
                )
            }
            row(
                "align-sprite",
                searchAs(R.string.settings_align_sprite, R.string.settings_align_sprite_desc, R.string.settings_help_align_sprite)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_align_sprite),
                    subtitle = stringResource(R.string.settings_align_sprite_desc),
                    checked = uiState.alignSprite,
                    onCheckedChange = viewModel::setAlignSprite,
                    helpText = stringResource(R.string.settings_help_align_sprite),
                    onResetToDefault = { viewModel.setAlignSprite(defaults.alignSprite) }
                )
            }
            row(
                "merge-sprite",
                searchAs(R.string.settings_merge_sprite, R.string.settings_merge_sprite_desc, R.string.settings_help_merge_sprite)
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_merge_sprite),
                    subtitle = stringResource(R.string.settings_merge_sprite_desc),
                    checked = uiState.mergeSprite,
                    onCheckedChange = viewModel::setMergeSprite,
                    helpText = stringResource(R.string.settings_help_merge_sprite),
                    onResetToDefault = { viewModel.setMergeSprite(defaults.mergeSprite) }
                )
            }
            row(
                "force-even-sprite-position",
                searchAs(
                    R.string.settings_force_even_sprite_position, R.string.settings_force_even_sprite_position_desc,
                    R.string.settings_help_force_even_sprite_position
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_force_even_sprite_position),
                    subtitle = stringResource(R.string.settings_force_even_sprite_position_desc),
                    checked = uiState.forceEvenSpritePosition,
                    onCheckedChange = viewModel::setForceEvenSpritePosition,
                    helpText = stringResource(R.string.settings_help_force_even_sprite_position),
                    onResetToDefault = { viewModel.setForceEvenSpritePosition(defaults.forceEvenSpritePosition) }
                )
            }
            row(
                "native-palette-draw",
                searchAs(
                    R.string.settings_native_palette_draw, R.string.settings_native_palette_draw_desc,
                    R.string.settings_help_native_palette_draw
                )
            ) {
                ToggleItem(
                    icon = Icons.Rounded.GraphicEq,
                    title = stringResource(R.string.settings_native_palette_draw),
                    subtitle = stringResource(R.string.settings_native_palette_draw_desc),
                    checked = uiState.nativePaletteDraw,
                    onCheckedChange = viewModel::setNativePaletteDraw,
                    helpText = stringResource(R.string.settings_help_native_palette_draw),
                    onResetToDefault = { viewModel.setNativePaletteDraw(defaults.nativePaletteDraw) }
                )
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.dualScreenTab() {
    block(
        "dual-screen-tab",
        searchAs(R.string.settings_dual_screen_gameplay, R.string.settings_dual_screen_tab, R.string.help_dual_show_game),
        searchAs(R.string.dual_start_on_second, R.string.help_dual_start_on_second),
        searchAs(R.string.settings_companion_display_mode, R.string.settings_companion_display_mode_desc, R.string.help_dual_mode),
        searchAs(R.string.settings_companion_show_performance, R.string.settings_companion_show_performance_desc),
        searchAs(R.string.dual_keep_main_overlay, R.string.help_dual_keep_main_overlay)
    ) {
        val secondaryDisplay = secondaryDisplay
        if (secondaryDisplay != null) {
            SettingsSection(title = stringResource(R.string.settings_dual_screen_tab)) {
                SecondaryDisplaySettingsRows(secondaryDisplay, Modifier.padding(horizontal = 16.dp))
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.proTab() {
    block(
        "ProSettingsTab",
        searchAs(R.string.settings_pro_title, R.string.settings_pro_included_title, R.string.settings_theme_pro),
        searchAs(R.string.settings_pro_feature_crimson_title, R.string.settings_pro_feature_crimson_desc),
        searchAs(R.string.settings_pro_feature_theme_manager_title, R.string.settings_pro_feature_theme_manager_desc),
        searchAs(R.string.settings_pro_feature_controls_manager_title, R.string.settings_pro_feature_controls_manager_desc),
        searchAs(R.string.settings_pro_feature_icon_title, R.string.settings_pro_feature_icon_desc),
        searchAs(R.string.settings_pro_feature_profile_title, R.string.settings_pro_feature_profile_desc),
        searchAs(R.string.settings_pro_feature_stats_title, R.string.settings_pro_feature_stats_desc),
        searchAs(R.string.settings_pro_feature_card_title, R.string.settings_pro_feature_card_desc),
        searchAs(R.string.settings_pro_feature_support_title, R.string.settings_pro_feature_support_desc)
    ) {
        ProSettingsTab(
            uiState = uiState,
            onPurchase = { (context as? Activity)?.let { viewModel.purchasePro(it, source = "settings") } },
            onPurchaseTier = { tier ->
                (context as? Activity)?.let { activity ->
                    viewModel.purchasePro(activity, tier, "settings")
                }
            },
            onRestore = viewModel::restoreProPurchases,
            onApplyCrimson = { viewModel.setThemeMode(ThemeMode.PRO) }
        )
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.arcadeTab() {
    section("namco-guide-title", R.string.namco_guide_title) {
        with(env) {
            row("namco-guide-title", searchAs(R.string.namco_guide_title, R.string.namco_guide_settings_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.Info,
                    label = stringResource(R.string.namco_guide_title),
                    value = stringResource(R.string.namco_guide_settings_desc),
                    onClick = onOpenNamcoArcadeGuide,
                    border = BorderStroke(
                        1.dp,
                        MaterialTheme.colorScheme.primary.copy(alpha = 0.3f)
                    )
                )
            }
        }
    }
    section("bios-picker-title", R.string.settings_bios_picker_title) {
        with(env) {
            row("bios-picker-action", searchAs(R.string.settings_bios_picker_action, R.string.settings_bios_picker_desc)) {
                val biosDisplayName = uiState.biosPath
                    ?.let(DocumentPathResolver::getFallbackDisplayName)
                    ?: notSetLabel
                SettingsItem(
                    icon = Icons.Rounded.FolderOpen,
                    label = stringResource(R.string.settings_bios_picker_action),
                    value = biosDisplayName,
                    onClick = launchBiosPicker,
                    helpText = stringResource(R.string.settings_bios_picker_desc)
                )
            }
            row("namco-guide-step-bios") {
                SettingsInlineNote(stringResource(R.string.namco_guide_step_bios))
            }
        }
    }
    section("covers-tab", R.string.settings_covers_tab) {
        with(env) {
            row(
                "arcade-cover-download-url",
                searchAs(
                    R.string.settings_arcade_cover_download_url, R.string.settings_cover_download_url_builtin,
                    R.string.settings_help_arcade_cover_download_url
                )
            ) {
                val uiState = uiState
                val arcadeCoverUrlDisplay = if (uiState.arcadeCoverDownloadBaseUrl.isNullOrBlank()) {
                    stringResource(R.string.settings_cover_download_url_builtin)
                } else {
                    uiState.arcadeCoverDownloadBaseUrl
                }
                SettingsItem(
                    icon = Icons.Rounded.Link,
                    label = stringResource(R.string.settings_arcade_cover_download_url),
                    value = arcadeCoverUrlDisplay,
                    onClick = onOpenArcadeCoverUrlEditor,
                    helpText = stringResource(R.string.settings_help_arcade_cover_download_url)
                )
            }
            row("namco-guide-step-covers") {
                SettingsInlineNote(stringResource(R.string.namco_guide_step_covers))
            }
        }
    }
}

private fun SettingsListBuilder<SettingsTabEnv>.aboutTab() {
    section("about", R.string.settings_about) {
        with(env) {
            row("version", searchAs(R.string.settings_version)) {
                SettingsItem(
                    icon = Icons.Rounded.Info,
                    label = stringResource(R.string.settings_version),
                    value = uiState.appVersion,
                    onClick = { }
                )
            }
            row("emulator-core", searchAs(R.string.settings_emulator_core, R.string.settings_emulator_core_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.Memory,
                    label = stringResource(R.string.settings_emulator_core),
                    value = stringResource(R.string.settings_emulator_core_desc),
                    onClick = { }
                )
            }
            row("about-app", searchAs(R.string.settings_about_app, R.string.settings_about_app_desc)) {
                AboutNote(
                    title = stringResource(R.string.settings_about_app),
                    body = stringResource(R.string.settings_about_app_desc)
                )
            }
            row("about-studio", searchAs(R.string.settings_about_studio, R.string.settings_about_studio_desc)) {
                AboutNote(
                    title = stringResource(R.string.settings_about_studio),
                    body = stringResource(R.string.settings_about_studio_desc)
                )
            }
            row(
                "about-website",
                searchAs(
                    R.string.settings_about_website, R.string.settings_about_website_desc, R.string.settings_about_website_link,
                    R.string.settings_about_website_url
                )
            ) {
                AboutNote(
                    title = stringResource(R.string.settings_about_website),
                    body = stringResource(R.string.settings_about_website_desc),
                    linkLabel = stringResource(R.string.settings_about_website_link),
                    linkUrl = stringResource(R.string.settings_about_website_url)
                )
            }
            row(
                "about-app-source",
                searchAs(
                    R.string.settings_about_app_source, R.string.settings_about_app_source_desc, R.string.settings_about_app_source_link,
                    R.string.settings_about_app_source_url
                )
            ) {
                AboutNote(
                    title = stringResource(R.string.settings_about_app_source),
                    body = stringResource(R.string.settings_about_app_source_desc),
                    linkLabel = stringResource(R.string.settings_about_app_source_link),
                    linkUrl = stringResource(R.string.settings_about_app_source_url)
                )
            }
            row(
                "about-support-project",
                searchAs(
                    R.string.settings_about_support_project, R.string.settings_about_support_project_desc,
                    R.string.settings_about_support_project_link, R.string.settings_about_support_project_url
                )
            ) {
                AboutNote(
                    title = stringResource(R.string.settings_about_support_project),
                    body = stringResource(R.string.settings_about_support_project_desc),
                    linkLabel = stringResource(R.string.settings_about_support_project_link),
                    linkUrl = stringResource(R.string.settings_about_support_project_url)
                )
            }
            row(
                "about-more-apps",
                searchAs(
                    R.string.settings_about_more_apps, R.string.settings_about_more_apps_desc, R.string.settings_about_more_apps_link,
                    R.string.settings_about_more_apps_url
                )
            ) {
                AboutNote(
                    title = stringResource(R.string.settings_about_more_apps),
                    body = stringResource(R.string.settings_about_more_apps_desc),
                    linkLabel = stringResource(R.string.settings_about_more_apps_link),
                    linkUrl = stringResource(R.string.settings_about_more_apps_url)
                )
            }
            row(
                "about-privacy-policy",
                searchAs(
                    R.string.settings_about_privacy_policy, R.string.settings_about_privacy_policy_desc,
                    R.string.settings_about_privacy_policy_link, R.string.settings_about_privacy_policy_url
                )
            ) {
                AboutNote(
                    title = stringResource(R.string.settings_about_privacy_policy),
                    body = stringResource(R.string.settings_about_privacy_policy_desc),
                    linkLabel = stringResource(R.string.settings_about_privacy_policy_link),
                    linkUrl = stringResource(R.string.settings_about_privacy_policy_url)
                )
            }
        }
    }
}
