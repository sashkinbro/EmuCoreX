// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import android.provider.Settings
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.MutablePreferences
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.floatPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.longPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.core.stringSetPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import com.sbro.emucorex.core.AnimationSpeeds
import com.sbro.emucorex.core.AudioDefaults
import com.sbro.emucorex.core.DisplayResolution
import com.sbro.emucorex.core.EmulatorBridge
import com.sbro.emucorex.core.GpuHardwareProfiles
import com.sbro.emucorex.core.GsHackDefaults
import com.sbro.emucorex.core.KeyboardMouseBindings
import com.sbro.emucorex.core.PerformanceProfiles
import com.sbro.emucorex.core.PerformancePresets
import com.sbro.emucorex.core.RendererDefaults
import com.sbro.emucorex.core.TvInterfaceMode
import com.sbro.emucorex.core.normalizeUpscale
import com.sbro.emucorex.data.compat.CompatibilityRepository
import com.sbro.emucorex.ui.theme.ThemeMode
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.first
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.UUID
import kotlin.math.roundToInt

data class RecentGameEntry(
    val path: String,
    val title: String,
    val lastPlayedAt: Long,
    val serial: String? = null
)

data class AchievementsProfileCache(
    val username: String,
    val displayName: String,
    val avatarPath: String?,
    val points: Int,
    val softcorePoints: Int,
    val unreadMessages: Int,
    val updatedAtMillis: Long
)

/** In-memory copy of the RetroAchievements preferences that native callbacks read on a hot path. */
data class AchievementsStoredSnapshot(
    val enabled: Boolean = false,
    val hardcore: Boolean = false,
    val notifications: Boolean = true,
    val leaderboardNotifications: Boolean = true,
    val indicators: Boolean = true,
    val leaderboardTrackers: Boolean = true,
    val soundEffects: Boolean = true,
    val unlockSoundPath: String? = null,
    val unlockSoundName: String? = null,
    val username: String? = null,
    val avatarPath: String? = null,
    val profile: AchievementsProfileCache? = null
)

data class AchievementsAccountProgressCache(
    val username: String,
    val json: String,
    val updatedAtMillis: Long
)

/** Code that is compiled before the game needs it. */
data class AheadOfTimeSettings(
    val vu1: Boolean = true,
    val ee: Boolean = false,
    val eeUnlocked: Boolean = false
)

data class SettingsSnapshot(
    val themeMode: ThemeMode = ThemeMode.SYSTEM,
    val customTheme: CustomThemeConfig = CustomThemeConfig.Default,
    val customThemeLibrary: CustomThemeLibrary = CustomThemeLibrary.Empty,
    val customTouchControls: CustomTouchControlLibrary = CustomTouchControlLibrary.Empty,
    val appFontChoice: AppFontChoice = AppFontChoice.SYSTEM,
    val appFontScale: Float = AppPreferences.DEFAULT_APP_FONT_SCALE,
    val customFontName: String? = null,
    val customFontRevision: Int = 0,
    val uiSounds: UiSoundSettings = UiSoundSettings(),
    val homeGridScale: Float = AppPreferences.DEFAULT_HOME_GRID_SCALE,
    val homeBackgroundType: HomeBackgroundType = HomeBackgroundType.NONE,
    val homeBackgroundPreset: HomeBackgroundPreset = HomeBackgroundPreset.OLYMPUS,
    val homeBackgroundRevision: Int = 0,
    val homeBackgroundDim: Int = AppPreferences.DEFAULT_HOME_BACKGROUND_DIM,
    val emulationSideArtwork: EmulationSideArtwork = EmulationSideArtwork.NONE,
    val emulationSideArtworkRevision: Int = 0,
    val emulationSideArtworkDim: Int = AppPreferences.DEFAULT_EMULATION_SIDE_ARTWORK_DIM,
    val localMultiplayerMode: Int = AppPreferences.LOCAL_MULTIPLAYER_OFF,
    val touchControlVisualStyle: TouchControlVisualStyle = TouchControlVisualStyle.CLASSIC,
    val touchControlPressEffect: TouchControlPressEffect = TouchControlPressEffect.GROW,
    val gameMenuLayoutStyle: GameMenuLayoutStyle = GameMenuLayoutStyle.SIDEBAR,
    val drawerVisualStyle: DrawerVisualStyle = DrawerVisualStyle.CLASSIC,
    val hiddenDrawerItems: Set<DrawerItemId> = emptySet(),
    val gameMenuTabOrder: List<GameMenuTabId> = DefaultGameMenuTabOrder,
    val hiddenGameMenuTabs: Set<GameMenuTabId> = emptySet(),
    val gameMenuSectionOrder: List<GameMenuSectionId> = DefaultGameMenuSectionOrder,
    val hiddenGameMenuSections: Set<GameMenuSectionId> = emptySet(),
    val proUnlocked: Boolean = false,
    val languageTag: String? = null,
    val tvInterfaceMode: TvInterfaceMode = TvInterfaceMode.AUTO,
    val performanceProfile: Int = PerformanceProfiles.SAFE,
    val gpuHardwareProfile: Int = GpuHardwareProfiles.UNKNOWN,
    val renderer: Int = RendererDefaults.defaultForHardware(),
    val upscaleMultiplier: Float = 1f,
    val aspectRatio: Int = 1,
    val displayCrop: DisplayCrop = DisplayCrop.ThinEdges,
    val shaderChainEnabled: Boolean = false,
    val shaderChainPreset: String = "",
    val audioVolume: Int = AudioDefaults.VOLUME_DEFAULT,
    val audioFastForwardVolume: Int = AudioDefaults.VOLUME_DEFAULT,
    val audioMuted: Boolean = false,
    val audioInterpolation: Int = AudioDefaults.INTERPOLATION_DEFAULT,
    val audioSyncMode: Int = AudioDefaults.SYNC_DEFAULT,
    val audioLightweightSpu2: Boolean = AudioDefaults.LIGHTWEIGHT_SPU2_DEFAULT,
    val audioBackend: Int = AudioDefaults.BACKEND_DEFAULT,
    val audioBufferMs: Int = AudioDefaults.BUFFER_MS_DEFAULT,
    val audioOutputLatencyMs: Int = AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT,
    val audioMinimalOutputLatency: Boolean = AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT,
    val autoProgressiveScan: Boolean = false,
    val padVibration: Boolean = true,
    val padVibrationStrength: Int = AppPreferences.DEFAULT_PAD_VIBRATION_STRENGTH,
    val padVibrationFallback: Boolean = true,
    val showFps: Boolean = false,
    val fpsOverlayMode: Int = AppPreferences.FPS_OVERLAY_MODE_DETAILED,
    val fpsOverlayCorner: Int = AppPreferences.FPS_OVERLAY_CORNER_TOP_RIGHT,
    val fpsOverlayScale: Int = AppPreferences.DEFAULT_FPS_OVERLAY_SCALE,
    val fpsOverlayMetrics: Int = PerformanceOverlayMetrics.DEFAULT,
    val confirmSaveLoadActions: Boolean = true,
    val backButtonExitsGame: Boolean = false,
    val compactControls: Boolean = true,
    val keepScreenOn: Boolean = true,
    val respectDisplayCutout: Boolean = false,
    val showRecentGames: Boolean = true,
    val showHomeSearch: Boolean = false,
    val preferEnglishGameTitles: Boolean = false,
    val biosPath: String? = null,
    val biosValid: Boolean = false,
    val gamePath: String? = null,
    val gamePaths: List<String> = emptyList(),
    val emulatorDataPath: String? = null,
    val coverDownloadBaseUrl: String? = null,
    val arcadeCoverDownloadBaseUrl: String? = null,
    val coverArtStyle: Int = AppPreferences.COVER_ART_STYLE_3D,
    val setupComplete: Boolean = false,
    val enableFastBoot: Boolean = true,
    val eeCycleRate: Int = PerformanceProfiles.safeConfig.eeCycleRate,
    val eeCycleSkip: Int = PerformanceProfiles.safeConfig.eeCycleSkip,
    val fpuCorrectAddSub: Boolean = PerformanceProfiles.safeConfig.fpuCorrectAddSub,
    val enableEeRecompiler: Boolean = true,
    val enableIopRecompiler: Boolean = true,
    val enableVu0Recompiler: Boolean = true,
    val enableVu1Recompiler: Boolean = true,
    val disabledEeOpcodeFamilies: Set<String> = emptySet(),
    val disabledEeOpcodes: Set<String> = emptySet(),
    val disabledIopOpcodeFamilies: Set<String> = emptySet(),
    val disabledIopOpcodes: Set<String> = emptySet(),
    val disabledVu0OpcodeFamilies: Set<String> = emptySet(),
    val disabledVu1OpcodeFamilies: Set<String> = emptySet(),
    val enableFastmem: Boolean = true,
    val eeFpuRoundMode: Int = AppPreferences.DEFAULT_EE_FPU_ROUND_MODE,
    val vu0RoundMode: Int = AppPreferences.DEFAULT_VU_ROUND_MODE,
    val vu1RoundMode: Int = AppPreferences.DEFAULT_VU_ROUND_MODE,
    val eeFpuClampingMode: Int = AppPreferences.DEFAULT_EE_FPU_CLAMPING_MODE,
    val vu0ClampingMode: Int = AppPreferences.DEFAULT_VU0_CLAMPING_MODE,
    val vu1ClampingMode: Int = AppPreferences.DEFAULT_VU1_CLAMPING_MODE,
    val enableGameFixes: Boolean = true,
    val autoGsHardwareFixes: Boolean = AppPreferences.DEFAULT_AUTO_GS_HARDWARE_FIXES,
    val enableEeTimingHack: Boolean = false,
    val enableWaitLoopSpeedhack: Boolean = true,
    val enableIntcStatSpeedhack: Boolean = true,
    val enableVuFlagHack: Boolean = true,
    val enableInstantVu1: Boolean = true,
    val enableMtvu: Boolean = true,
    val enableIopThread: Boolean = true,
    val aheadOfTime: AheadOfTimeSettings = AheadOfTimeSettings(),
    val enableGsBackThread: Boolean = false,
    val enableThreadPinning: Boolean = AppPreferences.DEFAULT_THREAD_PINNING,
    val enableFastCdvd: Boolean = false,
    val enableCheats: Boolean = false,
    val hwDownloadMode: Int = PerformanceProfiles.safeConfig.hwDownloadMode,
    val hwDownloadModeUserOverride: Boolean = false,
    val frameSkip: Int = 0,
    val skipDuplicateFrames: Boolean = true,
    val lowLatencyMode: Boolean = false,
    val displayResolution: Int = DisplayResolution.SCREEN,
    val textureFiltering: Int = GsHackDefaults.BILINEAR_FILTERING_DEFAULT,
    val trilinearFiltering: Int = GsHackDefaults.TRILINEAR_FILTERING_DEFAULT,
    val blendingAccuracy: Int = GsHackDefaults.BLENDING_ACCURACY_DEFAULT,
    val blendingAccuracyUserOverride: Boolean = false,
    val texturePreloading: Int = GsHackDefaults.TEXTURE_PRELOADING_DEFAULT,
    val hwRov: Boolean = false,
    val enableFxaa: Boolean = false,
    val sgsrMode: Int = 0,
    val casMode: Int = 0,
    val casSharpness: Int = 50,
    val tvShader: Int = GsHackDefaults.TV_SHADER_DEFAULT,
    val shadeBoostEnabled: Boolean = ColorPreset.DEFAULT.colors.isActive,
    val shadeBoostBrightness: Int = ColorPreset.DEFAULT.colors.brightness,
    val shadeBoostContrast: Int = ColorPreset.DEFAULT.colors.contrast,
    val shadeBoostSaturation: Int = ColorPreset.DEFAULT.colors.saturation,
    val shadeBoostGamma: Int = ColorPreset.DEFAULT.colors.gamma,
    val enableWidescreenPatches: Boolean = false,
    val enableNoInterlacingPatches: Boolean = false,
    val deinterlaceMode: Int = GsHackDefaults.DEINTERLACE_MODE_DEFAULT,
    val dithering: Int = GsHackDefaults.DITHERING_DEFAULT,
    val antiBlur: Boolean = GsHackDefaults.ANTI_BLUR_DEFAULT,
    val anisotropicFiltering: Int = 0,
    val enableHwMipmapping: Boolean = GsHackDefaults.HW_MIPMAPPING_DEFAULT,
    val cpuSpriteRenderSize: Int = GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT,
    val cpuSpriteRenderLevel: Int = GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT,
    val softwareClutRender: Int = GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT,
    val gpuTargetClutMode: Int = GsHackDefaults.GPU_TARGET_CLUT_DEFAULT,
    val skipDrawStart: Int = 0,
    val skipDrawEnd: Int = 0,
    val autoFlushHardware: Int = GsHackDefaults.AUTO_FLUSH_DEFAULT,
    val cpuFramebufferConversion: Boolean = false,
    val disableDepthConversion: Boolean = false,
    val disableSafeFeatures: Boolean = false,
    val disableRenderFixes: Boolean = false,
    val preloadFrameData: Boolean = false,
    val disablePartialInvalidation: Boolean = false,
    val textureInsideRt: Int = GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT,
    val readTargetsOnClose: Boolean = false,
    val estimateTextureRegion: Boolean = false,
    val gpuPaletteConversion: Boolean = false,
    val halfPixelOffset: Int = GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT,
    val nativeScaling: Int = GsHackDefaults.NATIVE_SCALING_DEFAULT,
    val roundSprite: Int = GsHackDefaults.ROUND_SPRITE_DEFAULT,
    val bilinearUpscale: Int = GsHackDefaults.BILINEAR_UPSCALE_DEFAULT,
    val textureOffsetX: Int = 0,
    val textureOffsetY: Int = 0,
    val alignSprite: Boolean = false,
    val mergeSprite: Boolean = false,
    val forceEvenSpritePosition: Boolean = false,
    val nativePaletteDraw: Boolean = false,
    val performancePreset: Int = PerformancePresets.CUSTOM,
    val overlayScale: Int = 100,
    val overlayOpacity: Int = AppPreferences.DEFAULT_OVERLAY_OPACITY,
    val overlayShow: Boolean = true,
    val racingMode: Boolean = false,
    val stickyButtons: Set<String> = emptySet(),
    val touchscreenRightStick: Boolean = AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK,
    val touchscreenRightStickSensitivity: Int = AppPreferences.DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY,
    val touchscreenLeftStick: Boolean = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK,
    val touchscreenLeftStickSensitivity: Int = AppPreferences.DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY,
    val touchHaptics: Boolean = false,
    val stickToggleTarget: Int = AppPreferences.DEFAULT_STICK_TOGGLE_TARGET,
    val touchHapticsPreset: Int = AppPreferences.DEFAULT_TOUCH_HAPTICS_PRESET,
    val touchHapticsStrength: Int = AppPreferences.DEFAULT_TOUCH_HAPTICS_STRENGTH,
    val gyro: GyroSettings = GyroSettings(),
    val usbPort1Device: Int = AppPreferences.USB_DEVICE_NONE,
    val usbPort2Device: Int = AppPreferences.USB_DEVICE_NONE,
    val leftStickSensitivity: Int = AppPreferences.DEFAULT_STICK_SENSITIVITY,
    val rightStickSensitivity: Int = AppPreferences.DEFAULT_STICK_SENSITIVITY,
    val invertLeftStick: Boolean = false,
    val invertRightStick: Boolean = false,
    val invertLeftStickHorizontal: Boolean = false,
    val invertRightStickHorizontal: Boolean = false,
    val leftStickAsDpad: Boolean = false,
    val enableAutoGamepad: Boolean = true,
    val preferExternalGamepadPlayerOne: Boolean = AppPreferences.DEFAULT_PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE,
    val hideOverlayOnGamepad: Boolean = true,
    val fastControlResponse: Boolean = false,
    val gamepadStickDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_DEADZONE,
    val gamepadLeftStickSensitivity: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY,
    val gamepadRightStickSensitivity: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_SENSITIVITY,
    val gamepadLeftStickNegativeDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE,
    val gamepadRightStickNegativeDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE,
    val gamepadLeftStickAntiDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE,
    val gamepadRightStickAntiDeadzone: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE,
    val gamepadLeftStickCurve: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE,
    val gamepadRightStickCurve: Int = AppPreferences.DEFAULT_GAMEPAD_STICK_CURVE,
    val gamepadRightStickUpToR2: Boolean = false,
    val gamepadRightStickDownToL2: Boolean = false,
    val gamepadButtonHaptics: Boolean = false,
    val pressureModifierAmount: Int = AppPreferences.DEFAULT_PRESSURE_MODIFIER_AMOUNT,
    val gamepadBindings: Map<String, Int> = emptyMap(),
    val gamepadBindingsByPad: Map<Int, Map<String, Int>> = emptyMap(),
    val gamepadDeviceAssignments: Map<Int, String> = emptyMap(),
    val ignoredGamepadDevices: Set<String> = emptySet(),
    val gpuDriverType: Int = 0,
    val mediatekAngleOpenGl: Boolean = false,
    val customDriverPath: String? = null,
    val dev9: Dev9Settings = Dev9Settings(),
    val frameLimitEnabled: Boolean = true,
    val vSyncEnabled: Boolean = false,
    val fastForwardSpeed: Float = AppPreferences.DEFAULT_FAST_FORWARD_SPEED,
    val targetFps: Int = 0,
    val ntscFramerate: Float = AppPreferences.DEFAULT_NTSC_FRAMERATE,
    val palFramerate: Float = AppPreferences.DEFAULT_PAL_FRAMERATE,
    val achievementsEnabled: Boolean = false,
    val achievementsHardcore: Boolean = false,
    val achievementsNotifications: Boolean = true,
    val achievementsLeaderboardNotifications: Boolean = true,
    val achievementsIndicators: Boolean = true,
    val achievementsLeaderboardTrackers: Boolean = true,
    val achievementsSoundEffects: Boolean = true,
    val achievementsUnlockSoundPath: String? = null,
    val achievementsUnlockSoundName: String? = null,
    val achievementsUsername: String? = null
) {
    // Compatibility read-only views over the nested [gyro] group.
    val gyroMode: Int get() = gyro.mode
    val gyroSensitivity: Int get() = gyro.sensitivity
    val gyroSmoothing: Int get() = gyro.smoothing
    val gyroInvertX: Boolean get() = gyro.invertX
    val gyroInvertY: Boolean get() = gyro.invertY
    val enableVUAot: Boolean get() = aheadOfTime.vu1
    val enableEePrecompile: Boolean get() = aheadOfTime.ee
    val eePrecompileUnlocked: Boolean get() = aheadOfTime.eeUnlocked
    val gyroStickTarget: Int get() = gyro.stickTarget
    val lightGunAim: Int get() = gyro.lightGunAim
    val lightGunCursorEnabled: Boolean get() = gyro.lightGunCursorEnabled
    val dev9EthernetEnabled: Boolean get() = dev9.ethernetEnabled
    val dev9EthernetDevice: String get() = dev9.ethernetDevice
    val dev9InterceptDhcp: Boolean get() = dev9.interceptDhcp
    val dev9Dns1Mode: String get() = dev9.dns1Mode
    val dev9Dns1: String get() = dev9.dns1
    val dev9Dns2Mode: String get() = dev9.dns2Mode
    val dev9Dns2: String get() = dev9.dns2
    val dev9LogDhcp: Boolean get() = dev9.logDhcp
    val dev9LogDns: Boolean get() = dev9.logDns
    val dev9LocalLinkMode: Int get() = dev9.localLinkMode
    val dev9LocalLinkAddress: String get() = dev9.localLinkAddress
    val dev9LocalLinkPort: Int get() = dev9.localLinkPort
    val dev9LocalLinkPeerId: Int get() = dev9.localLinkPeerId
    val dev9LocalLinkRoomCode: String get() = dev9.localLinkRoomCode
}

data class OverlayLayoutSnapshot(
    val overlayScale: Int = 100,
    val overlayOpacity: Int = AppPreferences.DEFAULT_OVERLAY_OPACITY,
    val hideOverlayOnGamepad: Boolean = true,
    val fastControlResponse: Boolean = false,
    val dpadOffset: Pair<Float, Float> = AppPreferences.DEFAULT_DPAD_OFFSET_X to AppPreferences.DEFAULT_DPAD_OFFSET_Y,
    val lstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LSTICK_OFFSET_X to AppPreferences.DEFAULT_LSTICK_OFFSET_Y,
    val rstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RSTICK_OFFSET_X to AppPreferences.DEFAULT_RSTICK_OFFSET_Y,
    val actionOffset: Pair<Float, Float> = AppPreferences.DEFAULT_ACTION_OFFSET_X to AppPreferences.DEFAULT_ACTION_OFFSET_Y,
    val lbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LBTN_OFFSET_X to AppPreferences.DEFAULT_LBTN_OFFSET_Y,
    val rbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RBTN_OFFSET_X to AppPreferences.DEFAULT_RBTN_OFFSET_Y,
    val centerOffset: Pair<Float, Float> = AppPreferences.DEFAULT_CENTER_OFFSET_X to AppPreferences.DEFAULT_CENTER_OFFSET_Y,
    val stickScale: Int = 100,
    val leftStickSensitivity: Int = 100,
    val rightStickSensitivity: Int = 100,
    val invertLeftStick: Boolean = false,
    val invertRightStick: Boolean = false,
    val invertLeftStickHorizontal: Boolean = false,
    val invertRightStickHorizontal: Boolean = false,
    val leftStickAsDpad: Boolean = false,
    val stickSurfaceMode: Boolean = false,
    val controlLayouts: Map<String, OverlayControlLayout> = AppPreferences.defaultOverlayControlLayouts()
)

data class OverlayControlLayout(
    val offset: Pair<Float, Float> = 0f to 0f,
    val scale: Int = 100,
    val widthScale: Int = 100,
    val opacity: Int = 100,
    val visible: Boolean = true,
    val surfaceOnly: Boolean = false,
    val secondaryActionId: String? = null
)

private val LEGACY_CLAMPING_PREF_KEYS = listOf(
    booleanPreferencesKey("enable_ee_clamping"),
    booleanPreferencesKey("enable_vu0_clamping"),
    booleanPreferencesKey("enable_vu1_clamping")
)

private val Context.settingsFile: DataStore<Preferences> by preferencesDataStore(name = "settings")

// Changes are visible at once and written to the file right after (ImmediatePreferencesStore).
private val Context.dataStore: DataStore<Preferences>
    get() = SettingsStore.of { applicationContext.settingsFile }

internal enum class CompanionDisplayMode(val storageValue: Int) {
    Dashboard(0), Info(1), Off(2), Gamepad(3), Touchpad(4), Saves(5), Monitor(6), Ambient(7);

    companion object {
        fun fromStorage(value: Int?): CompanionDisplayMode =
            entries.firstOrNull { it.storageValue == value } ?: Dashboard
    }
}

internal data class CompanionDisplaySettings(
    val mode: CompanionDisplayMode = CompanionDisplayMode.Dashboard,
    val showPerformance: Boolean = true,
    /** Touchpad drag gain in percent (50..200). */
    val touchpadSensitivity: Int = 100,
    /** Seconds without a touch before the second display dims; 0 keeps it lit. */
    val dimAfterSeconds: Int = 0,
    /** Move the game to the second display as soon as it starts. */
    val startOnSecondDisplay: Boolean = false,
    /** Keep the main screen's touch controls while the second display shows the gamepad. */
    val keepMainOverlay: Boolean = false
) {
    companion object {
        const val TOUCHPAD_MIN = 50
        const val TOUCHPAD_MAX = 200
        val DIM_CHOICES = listOf(0, 15, 30, 60, 120)
    }
}

class AppPreferences(private val context: Context) {

    private val companionModeKey = intPreferencesKey("dual_screen_companion_display_mode")
    private val companionPerformanceKey = booleanPreferencesKey("dual_screen_companion_show_performance")
    private val companionTouchpadKey = intPreferencesKey("dual_screen_touchpad_sensitivity")
    private val companionDimKey = intPreferencesKey("dual_screen_dim_after_seconds")
    private val companionStartKey = booleanPreferencesKey("dual_screen_start_on_second")
    private val companionKeepOverlayKey = booleanPreferencesKey("dual_screen_keep_main_overlay")

    internal val companionDisplaySettings: Flow<CompanionDisplaySettings> = context.dataStore.data.map { prefs ->
        CompanionDisplaySettings(
            mode = CompanionDisplayMode.fromStorage(prefs[companionModeKey]),
            showPerformance = prefs[companionPerformanceKey] ?: true,
            touchpadSensitivity = (prefs[companionTouchpadKey] ?: 100)
                .coerceIn(CompanionDisplaySettings.TOUCHPAD_MIN, CompanionDisplaySettings.TOUCHPAD_MAX),
            dimAfterSeconds = (prefs[companionDimKey] ?: 0).coerceAtLeast(0),
            startOnSecondDisplay = prefs[companionStartKey] ?: false,
            keepMainOverlay = prefs[companionKeepOverlayKey] ?: false
        )
    }.distinctUntilChanged()

    internal suspend fun setCompanionTouchpadSensitivity(value: Int) {
        context.dataStore.edit {
            it[companionTouchpadKey] = value.coerceIn(CompanionDisplaySettings.TOUCHPAD_MIN, CompanionDisplaySettings.TOUCHPAD_MAX)
        }
    }

    internal suspend fun setCompanionDimAfterSeconds(seconds: Int) {
        context.dataStore.edit { it[companionDimKey] = seconds.coerceAtLeast(0) }
    }

    internal suspend fun setCompanionStartOnSecondDisplay(enabled: Boolean) {
        context.dataStore.edit { it[companionStartKey] = enabled }
    }

    internal suspend fun setCompanionKeepMainOverlay(enabled: Boolean) {
        context.dataStore.edit { it[companionKeepOverlayKey] = enabled }
    }

    internal suspend fun setCompanionDisplayMode(mode: CompanionDisplayMode) {
        context.dataStore.edit { it[companionModeKey] = mode.storageValue }
    }

    internal suspend fun setCompanionShowPerformance(enabled: Boolean) {
        context.dataStore.edit { it[companionPerformanceKey] = enabled }
    }

    private val localePrefs = context.getSharedPreferences("ui_locale", Context.MODE_PRIVATE)

    companion object {
        /** Sanitizing decoder for the standard-overlay layout JSON (also the Store `layout.overlay` format). */
        internal fun decodeControlLayouts(raw: String?): Map<String, OverlayControlLayout> {
            if (raw.isNullOrBlank()) return emptyMap()
            return runCatching {
                val json = JSONObject(raw)
                buildMap {
                    val keys = json.keys()
                    while (keys.hasNext()) {
                        val id = keys.next()
                        val item = json.optJSONObject(id) ?: continue
                        put(
                            id,
                            OverlayControlLayout(
                                offset = (item.optDouble("x", 0.0).toFloat()) to (item.optDouble("y", 0.0).toFloat()),
                                scale = item.optInt("scale", OVERLAY_CONTROL_SCALE_DEFAULT)
                                    .coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX),
                                widthScale = item.optInt(
                                    "widthScale",
                                    if (id.contains("stick")) 160 else 100
                                ).coerceIn(100, 240),
                                opacity = item.optInt("opacity", OVERLAY_CONTROL_OPACITY_DEFAULT)
                                    .coerceIn(OVERLAY_CONTROL_OPACITY_MIN, OVERLAY_CONTROL_OPACITY_MAX),
                                visible = item.optBoolean("visible", true),
                                surfaceOnly = item.optBoolean("surfaceOnly", false),
                                secondaryActionId = item.optString("secondaryActionId")
                                    .takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
                            )
                        )
                    }
                }
            }.getOrDefault(emptyMap())
        }

        internal fun encodeControlLayouts(layouts: Map<String, OverlayControlLayout>): String? {
            if (layouts.isEmpty()) return null
            return JSONObject().apply {
                layouts.toSortedMap().forEach { (id, layout) ->
                    put(
                        id,
                        JSONObject().apply {
                            put("x", layout.offset.first.toDouble())
                            put("y", layout.offset.second.toDouble())
                            put("scale", layout.scale.coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX))
                            put("widthScale", layout.widthScale.coerceIn(100, 240))
                            put(
                                "opacity",
                                layout.opacity.coerceIn(OVERLAY_CONTROL_OPACITY_MIN, OVERLAY_CONTROL_OPACITY_MAX)
                            )
                            put("visible", layout.visible)
                            put("surfaceOnly", layout.surfaceOnly)
                            layout.secondaryActionId?.let { put("secondaryActionId", it) }
                        }
                    )
                }
            }.toString()
        }

        /**
         * Portable emulator/core settings that are safe to keep in a Firestore profile.
         *
         * Deliberately excludes library paths, BIOS/game locations, memory-card paths,
         * custom GPU-driver paths, networking identities/room codes, locale and manager UI.
         */
        internal val EMULATOR_CLOUD_KEYS = setOf(
            "performanceProfile", "fpuCorrectAddSub", "renderer", "mediatekAngleOpenGl", "upscaleMultiplier",
            "shaderChainEnabled", "shaderChainPreset", "aspectRatio", "displayCropLeft",
            "displayCropTop", "displayCropRight", "displayCropBottom", "audioVolume",
            "audioFastForwardVolume", "audioMuted", "audioInterpolation", "audioSyncMode",
            "audioLightweightSpu2", "audioBackend", "audioBufferMs", "audioOutputLatencyMs",
            "audioMinimalOutputLatency", "autoProgressiveScan", "padVibration",
            "padVibrationStrength", "padVibrationFallback", "showFps", "showPatchMessages",
            "fpsOverlayMode",
            "fpsOverlayCorner", "fpsOverlayScale", "fpsOverlayMetrics", "confirmSaveLoadActions",
            "backButtonExitsGame", "compactControls", "keepScreenOn", "overlayScale",
            "overlayOpacity", "overlayShow", "racingMode", "stickyButtons", "touchscreenRightStick",
            "touchscreenRightStickSensitivity", "touchscreenLeftStick",
            "touchscreenLeftStickSensitivity", "touchHaptics", "touchHapticsPreset", "stickToggleTarget",
            "touchHapticsStrength", "gyroMode", "gyroSensitivity", "gyroSmoothing",
            "gyroInvertX", "gyroInvertY", "gyroStickTarget", "lightGunAim",
            "lightGunCursorEnabled", "usbPort1Device", "usbPort2Device",
            "gamepadStickDeadzone", "gamepadLeftStickSensitivity",
            "gamepadRightStickSensitivity", "gamepadLeftStickNegativeDeadzone",
            "gamepadRightStickNegativeDeadzone", "gamepadLeftStickAntiDeadzone",
            "gamepadRightStickAntiDeadzone", "gamepadLeftStickCurve", "gamepadRightStickCurve",
            "gamepadRightStickUpToR2",
            "gamepadRightStickDownToL2", "gamepadButtonHaptics", "pressureModifierAmount",
            "enableFastBoot", "eeCycleRate", "eeCycleSkip", "enableEeRecompiler",
            "enableIopRecompiler", "enableVu0Recompiler", "enableVu1Recompiler", "enableFastmem",
            "eeFpuRoundMode", "vu0RoundMode", "vu1RoundMode", "eeFpuClampingMode",
            "vu0ClampingMode", "vu1ClampingMode", "enableGameFixes", "autoGsHardwareFixes", "enableEeTimingHack",
            "enableWaitLoopSpeedhack", "enableIntcStatSpeedhack", "enableVuFlagHack",
            "enableInstantVu1", "enableMtvu", "enableIopThread", "enableVUAot", "enableEePrecompile", "enableGsBackThread", "enableThreadPinning", "enableFastCdvd",
            "hwDownloadMode", "frameSkip", "skipDuplicateFrames", "lowLatencyMode", "displayResolution", "textureFiltering",
            "trilinearFiltering", "blendingAccuracy", "texturePreloading",
            "textureReplacementsEnabled", "textureReplacementsAsync", "textureReplacementsPrecache", "textureUpscaleMode",
            "textureDumpingEnabled", "enableFxaa", "sgsrMode", "casMode", "casSharpness",
            "tvShader", "enableWidescreenPatches", "enableNoInterlacingPatches",
            "deinterlaceMode", "dithering", "antiBlur", "anisotropicFiltering",
            "enableHwMipmapping", "hwRov", "cpuSpriteRenderSize", "cpuSpriteRenderLevel",
            "softwareClutRender", "gpuTargetClutMode", "skipDrawStart", "skipDrawEnd",
            "autoFlushHardware", "cpuFramebufferConversion", "disableDepthConversion",
            "disableSafeFeatures", "disableRenderFixes", "preloadFrameData",
            "disablePartialInvalidation", "textureInsideRt", "readTargetsOnClose",
            "estimateTextureRegion", "gpuPaletteConversion", "halfPixelOffset", "nativeScaling",
            "roundSprite", "bilinearUpscale", "textureOffsetX", "textureOffsetY", "alignSprite",
            "mergeSprite", "forceEvenSpritePosition", "nativePaletteDraw", "enableAutoGamepad",
            "preferExternalGamepadPlayerOne",
            "hideOverlayOnGamepad", "fastControlResponse", "gamepadBindings", "dev9EthernetEnabled", "dev9InterceptDhcp",
            "dev9Dns1Mode", "dev9Dns1", "dev9Dns2Mode", "dev9Dns2", "dev9LocalLinkMode",
            "frameLimitEnabled", "vSyncEnabled", "fastForwardSpeed", "targetFps", "ntscFramerate",
            "palFramerate", "autoSaveEnabled", "autoSaveIntervalMinutes", "overlayLayoutVersion",
            "dpadOffset", "lstickOffset", "rstickOffset", "actionOffset", "lbtnOffset",
            "rbtnOffset", "centerOffset", "stickScale", "leftStickSensitivity",
            "rightStickSensitivity", "invertLeftStick", "invertRightStick",
            "invertLeftStickHorizontal", "invertRightStickHorizontal", "leftStickAsDpad", "stickSurfaceMode",
            "controlLayouts", "customTouchControls", "touchControlVisualStyle",
            "touchControlPressEffect", "localMultiplayerMode",
            // Touch feel, idle dimming, gamepad hotkeys and the game-menu edge handle / quick dock.
            "touchStickFloatingLeft", "touchStickFloatingRight", "touchStickDeadzone",
            "touchStickResponse", "touchStickSnap8", "overlayAutoDimSeconds", "overlayDimOpacity",
            "gamepadHotkeysEnabled", "gamepadHotkeys", "gameMenuEdgeHandle", "gameMenuHandleStyle",
            "gameMenuHandleSize", "gameMenuHandleOpacity", "gameMenuHandleLeft", "gameMenuHandlePosition",
            "gameMenuHandleGestures", "quickDockActions", "gameMenuMotion", "gameMenuMotionJson", "gameMenuHandleSkin"
        )

        const val DEV9_DNS_MODE_MANUAL = "Manual"
        const val DEV9_DNS_MODE_AUTO = "Auto"
        const val DEV9_DNS_MODE_INTERNAL = "Internal"
        const val DEV9_LOCAL_LINK_OFF = 0
        const val DEV9_LOCAL_LINK_HOST = 1
        const val DEV9_LOCAL_LINK_JOIN = 2
        const val DEV9_INTERNET_LINK_HOST = 3
        const val DEV9_INTERNET_LINK_JOIN = 4
        const val DEFAULT_LOCAL_LINK_PORT = 19072
        private const val CURRENT_OVERLAY_LAYOUT_VERSION = 16
        const val DEFAULT_NTSC_FRAMERATE = 59.94f
        const val DEFAULT_THREAD_PINNING = false
        const val DEFAULT_AUTO_GS_HARDWARE_FIXES = true
        const val DEFAULT_PAL_FRAMERATE = 50f
        const val DEFAULT_FAST_FORWARD_SPEED = 2.0f
        const val DEFAULT_APP_FONT_SCALE = 1.0f
        const val MIN_APP_FONT_SCALE = 0.75f
        const val MAX_APP_FONT_SCALE = 1.50f
        const val DEFAULT_INTERFACE_SCALE = 1.0f
        const val MIN_INTERFACE_SCALE = 0.50f
        const val MAX_INTERFACE_SCALE = 1.50f
        const val DEFAULT_HOME_GRID_SCALE = 1.0f
        const val MIN_HOME_GRID_SCALE = 0.60f
        const val MAX_HOME_GRID_SCALE = 1.60f
        const val DEFAULT_HOME_BACKGROUND_DIM = 48
        const val DEFAULT_EMULATION_SIDE_ARTWORK_DIM = 0
        const val LOCAL_MULTIPLAYER_OFF = 0
        const val LOCAL_MULTIPLAYER_SIDE_BY_SIDE = 1
        const val LOCAL_MULTIPLAYER_STACKED = 2
        const val LOCAL_MULTIPLAYER_HORIZONTAL_CROP = 3
        const val LOCAL_MULTIPLAYER_HORIZONTAL_CROP_SWAPPED = 4
        const val MIN_FAST_FORWARD_SPEED = 1.25f
        const val MAX_FAST_FORWARD_SPEED = 5.0f
        private const val LEGACY_DEFAULT_LSTICK_OFFSET_X = 18f
        private const val LEGACY_DEFAULT_LSTICK_OFFSET_Y = -214f
        private const val LEFT_SIDE_LAYOUT_SHIFT_X = -8f
        private const val PREVIOUS_DEFAULT_DPAD_OFFSET_X = 20f
        const val DEFAULT_DPAD_OFFSET_X = 0f
        const val DEFAULT_DPAD_OFFSET_Y = -141f
        private const val PREVIOUS_DEFAULT_LSTICK_OFFSET_X = 20f
        const val DEFAULT_LSTICK_OFFSET_X = 0f
        const val DEFAULT_LSTICK_OFFSET_Y = -141f
        const val DEFAULT_RSTICK_OFFSET_X = 0f
        const val DEFAULT_RSTICK_OFFSET_Y = 0f
        const val DEFAULT_ACTION_OFFSET_X = 40f
        const val DEFAULT_ACTION_OFFSET_Y = -176f
        const val DEFAULT_LBTN_OFFSET_X = 74f
        const val DEFAULT_LBTN_OFFSET_Y = 78f
        const val DEFAULT_RBTN_OFFSET_X = -74f
        const val DEFAULT_RBTN_OFFSET_Y = 78f
        private const val PREVIOUS_DEFAULT_CENTER_OFFSET_X = 32f
        private const val PREVIOUS_DEFAULT_CENTER_OFFSET_Y = 10f
        const val DEFAULT_CENTER_OFFSET_X = 0f
        const val DEFAULT_CENTER_OFFSET_Y = 10f
        const val DEFAULT_STICK_SENSITIVITY = 100
        const val OVERLAY_CONTROL_SCALE_MIN = 50
        const val OVERLAY_CONTROL_SCALE_MAX = 500
        const val OVERLAY_CONTROL_SCALE_DEFAULT = 100
        const val OVERLAY_CONTROL_OPACITY_MIN = 5
        const val OVERLAY_CONTROL_OPACITY_MAX = 100
        const val OVERLAY_CONTROL_OPACITY_DEFAULT = 100
        const val OVERLAY_OPACITY_MIN = 0
        const val OVERLAY_OPACITY_MAX = 100
        const val DEFAULT_OVERLAY_OPACITY = 80
        const val DEFAULT_TOUCHSCREEN_RIGHT_STICK = false
        const val TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN = 50
        const val TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX = 200
        const val DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY = 100
        const val DEFAULT_TOUCHSCREEN_LEFT_STICK = false
        const val DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY = 100
        const val DEFAULT_GAMEPAD_STICK_DEADZONE = 15
        const val DEFAULT_GAMEPAD_STICK_SENSITIVITY = 100
        const val GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX = 30
        const val DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE = 0
        const val GAMEPAD_STICK_ANTI_DEADZONE_MAX = 50
        const val DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE = 0
        const val GAMEPAD_STICK_CURVE_MIN = 50
        const val GAMEPAD_STICK_CURVE_MAX = 200
        const val DEFAULT_GAMEPAD_STICK_CURVE = 100
        const val DEFAULT_MOUSE_SENSITIVITY = KeyboardMouseBindings.DEFAULT_MOUSE_SENSITIVITY
        const val MOUSE_SENSITIVITY_MIN = KeyboardMouseBindings.MOUSE_SENSITIVITY_MIN
        const val MOUSE_SENSITIVITY_MAX = KeyboardMouseBindings.MOUSE_SENSITIVITY_MAX
        const val DEFAULT_MOUSE_VERTICAL_SENSITIVITY =
            KeyboardMouseBindings.DEFAULT_MOUSE_VERTICAL_SENSITIVITY
        const val MOUSE_VERTICAL_SENSITIVITY_MIN =
            KeyboardMouseBindings.MOUSE_VERTICAL_SENSITIVITY_MIN
        const val MOUSE_VERTICAL_SENSITIVITY_MAX =
            KeyboardMouseBindings.MOUSE_VERTICAL_SENSITIVITY_MAX
        const val DEFAULT_MOUSE_SMOOTHING = 0
        const val MOUSE_SMOOTHING_MIN = 0
        const val MOUSE_SMOOTHING_MAX = 90
        const val DEFAULT_MOUSE_DEADZONE = KeyboardMouseBindings.DEFAULT_MOUSE_DEADZONE
        const val MOUSE_DEADZONE_MIN = KeyboardMouseBindings.MOUSE_DEADZONE_MIN
        const val MOUSE_DEADZONE_MAX = KeyboardMouseBindings.MOUSE_DEADZONE_MAX
        const val DEFAULT_MOUSE_WHEEL_PULSE_MS =
            KeyboardMouseBindings.DEFAULT_MOUSE_WHEEL_PULSE_MS
        const val MOUSE_WHEEL_PULSE_MIN_MS = KeyboardMouseBindings.MOUSE_WHEEL_PULSE_MIN_MS
        const val MOUSE_WHEEL_PULSE_MAX_MS = KeyboardMouseBindings.MOUSE_WHEEL_PULSE_MAX_MS
        const val MOUSE_AIM_OFF = KeyboardMouseBindings.MOUSE_AIM_OFF
        const val MOUSE_AIM_RIGHT_STICK = KeyboardMouseBindings.MOUSE_AIM_RIGHT_STICK
        const val MOUSE_AIM_LEFT_STICK = KeyboardMouseBindings.MOUSE_AIM_LEFT_STICK
        const val MOUSE_WHEEL_OFF = KeyboardMouseBindings.MOUSE_WHEEL_OFF
        const val MOUSE_WHEEL_DPAD = KeyboardMouseBindings.MOUSE_WHEEL_DPAD
        const val MOUSE_WHEEL_TRIGGERS = KeyboardMouseBindings.MOUSE_WHEEL_TRIGGERS
        const val MOUSE_WHEEL_LEFT_STICK = KeyboardMouseBindings.MOUSE_WHEEL_LEFT_STICK
        const val MOUSE_WHEEL_RIGHT_STICK = KeyboardMouseBindings.MOUSE_WHEEL_RIGHT_STICK
        const val MOUSE_WHEEL_SHOULDERS = KeyboardMouseBindings.MOUSE_WHEEL_SHOULDERS
        const val DEFAULT_PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE = true
        const val DEFAULT_FLOATING_QUICK_SAVE_POSITION_X = 0.88f
        const val DEFAULT_FLOATING_QUICK_SAVE_POSITION_Y = 0.42f
        const val DEFAULT_FLOATING_QUICK_LOAD_POSITION_X = 0.88f
        const val DEFAULT_FLOATING_QUICK_LOAD_POSITION_Y = 0.6f
        const val FLOATING_QUICK_ACTION_MIN = 0.03f
        const val FLOATING_QUICK_ACTION_MAX = 0.97f
        const val ORIENTATION_LOCK_AUTO = 0
        const val ORIENTATION_LOCK_PORTRAIT = 1
        const val ORIENTATION_LOCK_LANDSCAPE = 2

        fun normalizeOrientationLock(value: Int?): Int = when (value) {
            ORIENTATION_LOCK_PORTRAIT, ORIENTATION_LOCK_LANDSCAPE -> value
            else -> ORIENTATION_LOCK_AUTO
        }
        const val DEFAULT_PRESSURE_MODIFIER_AMOUNT = 50
        const val DEFAULT_PAD_VIBRATION_STRENGTH = 100
        const val DEFAULT_TOUCH_HAPTICS_STRENGTH = 60
        const val DEFAULT_TOUCH_STICK_DEADZONE = 12
        const val MAX_TOUCH_STICK_DEADZONE = 40
        const val TOUCH_STICK_RESPONSE_LINEAR = 0
        const val TOUCH_STICK_RESPONSE_PRECISE = 1
        const val TOUCH_STICK_RESPONSE_FAST = 2
        const val MAX_OVERLAY_AUTO_DIM_SECONDS = 30
        /** On by default: idle on-screen controls fade after 5 s; 0 turns it off. */
        const val DEFAULT_OVERLAY_AUTO_DIM_SECONDS = 5
        const val GAME_MENU_HANDLE_STYLE_PILL = 0
        const val GAME_MENU_HANDLE_STYLE_GLASS = 1
        const val GAME_MENU_HANDLE_STYLE_NEON = 2
        const val GAME_MENU_HANDLE_STYLE_TAB = 3
        const val GAME_MENU_HANDLE_STYLE_DOTS = 4
        const val GAME_MENU_HANDLE_STYLE_COUNT = 5
        /** Which edge-handle gesture opens what: tap → quick actions and pull → menu, swapped, or menu only. */
        const val GAME_MENU_HANDLE_GESTURES_TAP_DOCK = 0
        const val GAME_MENU_HANDLE_GESTURES_PULL_DOCK = 1
        const val GAME_MENU_HANDLE_GESTURES_MENU_ONLY = 2
        const val GAME_MENU_HANDLE_GESTURES_DOCK_ONLY = 3
        const val DEFAULT_GAME_MENU_HANDLE_SIZE = 100
        const val MIN_GAME_MENU_HANDLE_SIZE = 60
        const val MAX_GAME_MENU_HANDLE_SIZE = 160
        const val DEFAULT_GAME_MENU_HANDLE_OPACITY = 45
        const val MIN_GAME_MENU_HANDLE_OPACITY = 15
        const val MAX_GAME_MENU_HANDLE_OPACITY = 100
        /** Vertical centre of the handle as a fraction of the screen height (0 top, 1 bottom). */
        const val DEFAULT_GAME_MENU_HANDLE_POSITION = 0.28f
        const val DEFAULT_OVERLAY_DIM_OPACITY = 30
        const val MIN_OVERLAY_DIM_OPACITY = 10
        const val HOTKEY_QUICK_SAVE = "quick_save"
        const val HOTKEY_QUICK_LOAD = "quick_load"
        const val HOTKEY_FAST_FORWARD = "fast_forward"
        const val HOTKEY_OPEN_MENU = "open_menu"
        const val HOTKEY_PAUSE = "pause"
        const val HOTKEY_OPEN_GUIDE = "open_guide"
        val HOTKEY_ACTIONS = listOf(HOTKEY_QUICK_SAVE, HOTKEY_QUICK_LOAD, HOTKEY_FAST_FORWARD, HOTKEY_PAUSE, HOTKEY_OPEN_MENU, HOTKEY_OPEN_GUIDE)
        /** Select + partner defaults; partners are pad keys (see PadKeys). */
        val DEFAULT_HOTKEYS: Map<String, Int> = mapOf(
            HOTKEY_QUICK_SAVE to PadKeys.R1,
            HOTKEY_QUICK_LOAD to PadKeys.L1,
            HOTKEY_FAST_FORWARD to PadKeys.R2,
            HOTKEY_PAUSE to PadKeys.SQUARE,
            HOTKEY_OPEN_MENU to PadKeys.START,
            HOTKEY_OPEN_GUIDE to PadKeys.TRIANGLE
        )

        /** "action:key,action:key"; null or unreadable = defaults. Unknown actions/keys are dropped. */
        internal fun decodeHotkeys(raw: String?): Map<String, Int> {
            if (raw == null) return DEFAULT_HOTKEYS
            return raw.split(',').mapNotNull { part ->
                val action = part.substringBefore(':').trim()
                val key = part.substringAfter(':', "").trim().toIntOrNull()
                if (action in HOTKEY_ACTIONS && key != null && key in PadKeys.BUTTONS && key != PadKeys.SELECT) action to key else null
            }.toMap()
        }

        internal fun encodeHotkeys(map: Map<String, Int>): String =
            map.filterKeys { it in HOTKEY_ACTIONS }.entries.joinToString(",") { "${it.key}:${it.value}" }
        const val STICK_TOGGLE_LEFT = 0
        const val STICK_TOGGLE_RIGHT = 1
        const val DEFAULT_STICK_TOGGLE_TARGET = STICK_TOGGLE_LEFT

        fun normalizeStickToggleTarget(value: Int): Int =
            if (value == STICK_TOGGLE_LEFT) STICK_TOGGLE_LEFT else STICK_TOGGLE_RIGHT

        const val TOUCH_HAPTICS_PRESET_SOFT = 0
        const val TOUCH_HAPTICS_PRESET_BALANCED = 1
        const val TOUCH_HAPTICS_PRESET_CRISP = 2
        const val TOUCH_HAPTICS_PRESET_STRONG = 3
        const val DEFAULT_TOUCH_HAPTICS_PRESET = TOUCH_HAPTICS_PRESET_BALANCED
        const val GYRO_MODE_OFF = 0
        const val GYRO_MODE_AIM = 1
        const val GYRO_MODE_STEERING = 2
        const val GYRO_MODE_LIGHT_GUN = 3
        const val GYRO_STICK_RIGHT = 0
        const val GYRO_STICK_LEFT = 1
        const val DEFAULT_GYRO_STICK_TARGET = GYRO_STICK_RIGHT
        const val LIGHT_GUN_AIM_GYRO = 0
        const val LIGHT_GUN_AIM_LEFT_STICK = 1
        const val LIGHT_GUN_AIM_RIGHT_STICK = 2
        const val DEFAULT_LIGHT_GUN_AIM = LIGHT_GUN_AIM_GYRO
        const val USB_DEVICE_NONE = 0
        const val USB_DEVICE_GUNCON2 = 1
        const val DEFAULT_GYRO_SENSITIVITY = 100
        const val DEFAULT_GYRO_SMOOTHING = 45
        const val COVER_ART_STYLE_DISABLED = -1
        const val COVER_ART_STYLE_DEFAULT = 0
        const val COVER_ART_STYLE_3D = 1
        const val FPS_OVERLAY_MODE_SIMPLE = 0
        const val FPS_OVERLAY_MODE_DETAILED = 1
        const val FPS_OVERLAY_CORNER_TOP_LEFT = 0
        const val FPS_OVERLAY_CORNER_TOP_RIGHT = 1
        const val FPS_OVERLAY_CORNER_BOTTOM_LEFT = 2
        const val FPS_OVERLAY_CORNER_BOTTOM_RIGHT = 3
        const val MIN_FPS_OVERLAY_SCALE = 75
        const val MAX_FPS_OVERLAY_SCALE = 200
        const val DEFAULT_FPS_OVERLAY_SCALE = 100
        const val FLOAT_ROUND_NEAREST = 0
        const val FLOAT_ROUND_NEGATIVE = 1
        const val FLOAT_ROUND_POSITIVE = 2
        const val FLOAT_ROUND_CHOP = 3
        const val CLAMPING_NONE = 0
        const val CLAMPING_NORMAL = 1
        const val CLAMPING_EXTRA = 2
        const val CLAMPING_FULL = 3
        const val DEFAULT_EE_FPU_ROUND_MODE = FLOAT_ROUND_CHOP
        const val DEFAULT_VU_ROUND_MODE = FLOAT_ROUND_CHOP
        const val DEFAULT_EE_FPU_CLAMPING_MODE = CLAMPING_NORMAL
        const val DEFAULT_VU0_CLAMPING_MODE = CLAMPING_NORMAL
        const val DEFAULT_VU1_CLAMPING_MODE = CLAMPING_NORMAL

        fun defaultOverlayControlLayouts(stickScale: Int = OVERLAY_CONTROL_SCALE_DEFAULT): Map<String, OverlayControlLayout> = mapOf(
            "l2" to OverlayControlLayout(),
            "l1" to OverlayControlLayout(),
            "r2" to OverlayControlLayout(),
            "r1" to OverlayControlLayout(),
            "dpad_up" to OverlayControlLayout(visible = false),
            "dpad_down" to OverlayControlLayout(visible = false),
            "dpad_left" to OverlayControlLayout(visible = false),
            "dpad_right" to OverlayControlLayout(visible = false),
            "dpad_cluster" to OverlayControlLayout(visible = true),
            // Dedicated second D-pad owned by the stick toggle button: it replaces the
            // selected stick and follows it. Never the editor-managed extra D-pad.
            "dpad_toggle" to OverlayControlLayout(visible = false),
            "left_stick" to OverlayControlLayout(scale = stickScale, widthScale = 160, visible = true),
            "triangle" to OverlayControlLayout(),
            "cross" to OverlayControlLayout(),
            "square" to OverlayControlLayout(),
            "circle" to OverlayControlLayout(),
            "right_stick" to OverlayControlLayout(scale = stickScale, widthScale = 160, visible = true),
            "select" to OverlayControlLayout(scale = 80),
            "left_input_toggle" to OverlayControlLayout(scale = 80, visible = true),
            "pressure" to OverlayControlLayout(scale = 80, visible = false),
            "start" to OverlayControlLayout(scale = 80),
            "l3" to OverlayControlLayout(scale = 76, visible = true),
            "r3" to OverlayControlLayout(scale = 76, visible = true)
        )

        private val THEME_MODE = intPreferencesKey("theme_mode")
        private val THEME_PACKAGE_ID = stringPreferencesKey("theme_package_id")
        private val THEME_PACKAGE_REQUIRES_PRO = booleanPreferencesKey("theme_package_requires_pro")
        private val CUSTOM_THEME_JSON = stringPreferencesKey("custom_theme_json")
        private val CUSTOM_THEME_LIBRARY_JSON = stringPreferencesKey("custom_theme_library_json")
        private val TV_INTERFACE_MODE = intPreferencesKey("tv_interface_mode")
        private val HOME_SWIPES = booleanPreferencesKey("home_swipes")
        private val HOME_SWIPE_LEFT = stringPreferencesKey("home_swipe_left")
        private val HOME_SWIPE_RIGHT = stringPreferencesKey("home_swipe_right")
        private val APP_FONT_CHOICE = intPreferencesKey("app_font_choice")
        private val APP_FONT_SCALE = floatPreferencesKey("app_font_scale")
        private val INTERFACE_SCALE = floatPreferencesKey("interface_scale")
        private val ANIMATION_SPEEDS = stringPreferencesKey("animation_speeds")
        private val CUSTOM_FONT_NAME = stringPreferencesKey("custom_font_name")
        private val STORE_FONT_ID = stringPreferencesKey("store_font_id")
        private val CUSTOM_FONT_REVISION = intPreferencesKey("custom_font_revision")
        private fun uiSoundEnabledKey(kind: UiSoundKind) = booleanPreferencesKey("ui_sound_${kind.id}_enabled")
        private fun uiSoundVolumeKey(kind: UiSoundKind) = intPreferencesKey("ui_sound_${kind.id}_volume")
        private fun uiSoundCustomNameKey(kind: UiSoundKind) = stringPreferencesKey("ui_sound_${kind.id}_custom_name")
        private fun uiSoundCustomKey(kind: UiSoundKind) = booleanPreferencesKey("ui_sound_${kind.id}_custom")
        private fun uiSoundPresetKey(kind: UiSoundKind) = stringPreferencesKey("ui_sound_${kind.id}_preset")
        private fun uiSoundRevisionKey(kind: UiSoundKind) = intPreferencesKey("ui_sound_${kind.id}_revision")
        private val HOME_GRID_SCALE = floatPreferencesKey("home_grid_scale")
        private val HOME_BACKGROUND_TYPE = intPreferencesKey("home_background_type")
        private val HOME_BACKGROUND_PRESET = intPreferencesKey("home_background_preset")
        private val HOME_BACKGROUND_REVISION = intPreferencesKey("home_background_revision")
        private val HOME_BACKGROUND_DIM = intPreferencesKey("home_background_dim")
        private val LIVE_THEME_BACKGROUNDS = booleanPreferencesKey("live_theme_backgrounds")
        private val HELP_PREVIEW_SCENE = stringPreferencesKey("help_preview_scene")
        private val EMULATION_SIDE_ARTWORK = intPreferencesKey("emulation_side_artwork")
        private val EMULATION_SIDE_ARTWORK_REVISION = intPreferencesKey("emulation_side_artwork_revision")
        private val EMULATION_SIDE_ARTWORK_DIM = intPreferencesKey("emulation_side_artwork_dim")
        private val LOCAL_MULTIPLAYER_MODE = intPreferencesKey("local_multiplayer_mode")
        private val COVER_CACHE_REVISION = intPreferencesKey("cover_cache_revision")
        private val CUSTOM_COVERS_REVISION = intPreferencesKey("custom_covers_revision")
        private val TOUCH_CONTROL_VISUAL_STYLE = intPreferencesKey("touch_control_visual_style")
        private val TOUCH_CONTROL_PRESS_EFFECT = intPreferencesKey("touch_control_press_effect")
        private val TOUCH_CONTROL_SKIN_PACK = stringPreferencesKey("touch_control_skin_pack")
        private val CUSTOM_TOUCH_CONTROLS_JSON = stringPreferencesKey("custom_touch_controls_json")
        private val GAME_MENU_LAYOUT_STYLE = intPreferencesKey("game_menu_layout_style")
        private val DRAWER_VISUAL_STYLE = intPreferencesKey("drawer_visual_style")
        private val HIDDEN_DRAWER_ITEMS = stringPreferencesKey("hidden_drawer_items")
        private val DRAWER_ITEM_ORDER = stringPreferencesKey("drawer_item_order")
        private val GAME_MENU_TAB_ORDER = stringPreferencesKey("game_menu_tab_order")
        private val HIDDEN_GAME_MENU_TABS = stringPreferencesKey("hidden_game_menu_tabs")
        private val GAME_MENU_SECTION_ORDER = stringPreferencesKey("game_menu_section_order")
        private val HIDDEN_GAME_MENU_SECTIONS = stringPreferencesKey("hidden_game_menu_sections")
        private val PRO_UNLOCKED = booleanPreferencesKey("pro_unlocked")
        private val AGE_LOWER = intPreferencesKey("age_signals_lower")
        private val AGE_UPPER = intPreferencesKey("age_signals_upper")
        private val AGE_CHANGE_STATUS = intPreferencesKey("age_signals_change_status")
        private val AGE_SOURCE = intPreferencesKey("age_signals_source")
        private val AGE_INSTALL_ID = stringPreferencesKey("age_signals_install_id")
        private val AGE_TIMESTAMP = longPreferencesKey("age_signals_timestamp")
        private val WELCOME_DIALOG_SHOWN = booleanPreferencesKey("welcome_dialog_shown")
        private val HARDWARE_WARNING_SHOWN = booleanPreferencesKey("hardware_warning_shown")
        private val LAST_CORE_BINARY_FINGERPRINT =
            stringPreferencesKey("last_core_binary_fingerprint")
        private val MEDIATEK_SETTINGS_NOTICE_SHOWN =
            booleanPreferencesKey("mediatek_settings_notice_shown")
        private val IN_APP_REVIEW_QUALIFYING_SESSION_COUNT =
            intPreferencesKey("in_app_review_qualifying_session_count")
        private val IN_APP_REVIEW_TOTAL_ACTIVE_PLAY_TIME_MS =
            longPreferencesKey("in_app_review_total_active_play_time_ms")
        private val IN_APP_REVIEW_LAST_ATTEMPT_AT_MS =
            longPreferencesKey("in_app_review_last_attempt_at_ms")
        private val IN_APP_REVIEW_REQUESTED = booleanPreferencesKey("in_app_review_requested")
        private val PRO_REMINDER_LAST_SHOWN_AT_MS = longPreferencesKey("pro_reminder_last_shown_at_ms")
        private val PRO_REMINDER_DISMISS_STREAK = intPreferencesKey("pro_reminder_dismiss_streak")
        private fun proPromoHiddenUntilKey(id: String) = longPreferencesKey("pro_promo_hidden_until_" + id)
        private fun proPromoDismissStreakKey(id: String) = intPreferencesKey("pro_promo_dismiss_streak_" + id)
        private val RENDERER = intPreferencesKey("renderer")
        private val UPSCALE = floatPreferencesKey("upscale_multiplier_v2")
        private val UPSCALE_LEGACY = intPreferencesKey("upscale_multiplier")
        private val SHADER_CHAIN_ENABLED = booleanPreferencesKey("shader_chain_enabled")
        private val SHADER_CHAIN_PRESET = stringPreferencesKey("shader_chain_preset")
        private val BIOS_PATH = stringPreferencesKey("bios_path")
        /** File name of the BIOS image to boot when the BIOS folder holds several; absent = automatic choice. */
        private val BIOS_FILE_NAME = stringPreferencesKey("bios_file_name")
        private val GAME_PATH = stringPreferencesKey("game_path")
        private val GAME_PATHS = stringPreferencesKey("game_paths")
        private val EMULATOR_DATA_PATH = stringPreferencesKey("emulator_data_path")
        private val COVER_DOWNLOAD_BASE_URL = stringPreferencesKey("cover_download_base_url")
        private val ARCADE_COVER_DOWNLOAD_BASE_URL = stringPreferencesKey("arcade_cover_download_base_url")
        private val COVER_ART_STYLE = intPreferencesKey("cover_art_style")
        private val ONBOARDING_COMPLETED = booleanPreferencesKey("onboarding_completed")

        /** Preference names a "reset all settings" keeps: setup state, one-time notices and internal counters. */
        private val SETTINGS_RESET_KEPT_NAMES = setOf(
            "onboarding_completed", "bios_path", "bios_file_name", "game_path", "game_paths", "hidden_game_paths",
            "memory_card_slot_1", "memory_card_slot_2",
            "age_signals_install_id", "welcome_dialog_shown", "hardware_warning_shown", "mediatek_settings_notice_shown",
            "in_app_review_qualifying_session_count", "in_app_review_total_active_play_time_ms",
            "in_app_review_last_attempt_at_ms", "in_app_review_requested", "pro_reminder_last_shown_at_ms", "pro_reminder_dismiss_streak",
            "fps_overlay_driver_metric_migrated",
            "achievements_account_progress_json", "achievements_account_progress_username",
            "achievements_account_progress_updated_at"
        )

        internal fun survivesSettingsReset(key: Preferences.Key<*>): Boolean =
            key.name in SETTINGS_RESET_KEPT_NAMES || key.name.startsWith("pro_promo_")
        private val PERFORMANCE_PROFILE = intPreferencesKey("performance_profile")
        private val LANGUAGE_TAG = stringPreferencesKey("language_tag")
        private val ASPECT_RATIO = intPreferencesKey("aspect_ratio")
        private val DISPLAY_CROP_LEFT = intPreferencesKey("display_crop_left")
        private val DISPLAY_CROP_TOP = intPreferencesKey("display_crop_top")
        private val DISPLAY_CROP_RIGHT = intPreferencesKey("display_crop_right")
        private val DISPLAY_CROP_BOTTOM = intPreferencesKey("display_crop_bottom")
        private val AUDIO_VOLUME = intPreferencesKey("audio_volume")
        private val AUDIO_FAST_FORWARD_VOLUME = intPreferencesKey("audio_fast_forward_volume")
        private val AUDIO_MUTED = booleanPreferencesKey("audio_muted")
        private val AUDIO_INTERPOLATION = intPreferencesKey("audio_interpolation")
        private val AUDIO_SYNC_MODE = intPreferencesKey("audio_sync_mode")
        private val AUDIO_LIGHTWEIGHT_SPU2 = booleanPreferencesKey("audio_lightweight_spu2")
        private val AUDIO_BACKEND = intPreferencesKey("audio_backend")
        private val AUDIO_BUFFER_MS = intPreferencesKey("audio_buffer_ms")
        private val AUDIO_OUTPUT_LATENCY_MS = intPreferencesKey("audio_output_latency_ms")
        private val AUDIO_MINIMAL_OUTPUT_LATENCY = booleanPreferencesKey("audio_minimal_output_latency")
        private val AUTO_PROGRESSIVE_SCAN = booleanPreferencesKey("auto_progressive_scan")
        private val PAD_VIBRATION = booleanPreferencesKey("pad_vibration")
        private val PAD_VIBRATION_STRENGTH = intPreferencesKey("pad_vibration_strength")
        private val PAD_VIBRATION_FALLBACK = booleanPreferencesKey("pad_vibration_fallback")
        private val SHOW_FPS = booleanPreferencesKey("show_fps")
        private val SHOW_PATCH_MESSAGES = booleanPreferencesKey("show_patch_messages")
        private val FPS_OVERLAY_MODE = intPreferencesKey("fps_overlay_mode")
        private val FPS_OVERLAY_CORNER = intPreferencesKey("fps_overlay_corner")
        private val FPS_OVERLAY_SCALE = intPreferencesKey("fps_overlay_scale")
        private val FPS_OVERLAY_METRICS = intPreferencesKey("fps_overlay_metrics")
        private val FPS_OVERLAY_DRIVER_MIGRATED = booleanPreferencesKey("fps_overlay_driver_metric_migrated")
        private val CONFIRM_SAVE_LOAD_ACTIONS = booleanPreferencesKey("confirm_save_load_actions")
        private val BACK_BUTTON_EXITS_GAME = booleanPreferencesKey("back_button_exits_game")
        private val COMPACT_CONTROLS = booleanPreferencesKey("compact_controls")
        private val KEEP_SCREEN_ON = booleanPreferencesKey("keep_screen_on")
        private val RESPECT_DISPLAY_CUTOUT = booleanPreferencesKey("respect_display_cutout")
        private val SHOW_RECENT_GAMES = booleanPreferencesKey("show_recent_games")
        private val SHOW_HOME_SEARCH = booleanPreferencesKey("show_home_search")
        private val PREFER_ENGLISH_GAME_TITLES = booleanPreferencesKey("prefer_english_game_titles")
        private val GAME_SERIAL_EDITING_ENABLED = booleanPreferencesKey("game_serial_editing_enabled")
        private val GAME_SERIAL_OVERRIDES = stringPreferencesKey("game_serial_overrides")
        private val RECENT_GAMES = stringPreferencesKey("recent_games")
        private val HOME_LIBRARY_VIEW_MODE = intPreferencesKey("home_library_view_mode")
        private val SETTINGS_LOOK = intPreferencesKey("settings_look")
        private val SETTINGS_FOUND = stringPreferencesKey("settings_found")
        /** The library as the 3D cover carousel ("PS2 mode" in the drawer). */
        const val HOME_LIBRARY_VIEW_MODE_SHELL = 2
        private val HOME_LIBRARY_SORT_OPTION = stringPreferencesKey("home_library_sort_option")
        private val HIDDEN_GAME_PATHS = stringSetPreferencesKey("hidden_game_paths")
        private const val MAX_RECENT_GAMES = 8
        // Overlay customization
        private val OVERLAY_SCALE = intPreferencesKey("overlay_scale")
        private val OVERLAY_OPACITY = intPreferencesKey("overlay_opacity")
        private val OVERLAY_SHOW = booleanPreferencesKey("overlay_show")
        private val RACING_MODE = booleanPreferencesKey("racing_mode")
        private val STICKY_BUTTONS = stringSetPreferencesKey("sticky_buttons")
        private val TOUCHSCREEN_RIGHT_STICK = booleanPreferencesKey("touchscreen_right_stick")
        private val TOUCHSCREEN_RIGHT_STICK_SENSITIVITY = intPreferencesKey("touchscreen_right_stick_sensitivity")
        private val TOUCHSCREEN_LEFT_STICK = booleanPreferencesKey("touchscreen_left_stick")
        private val TOUCHSCREEN_LEFT_STICK_SENSITIVITY = intPreferencesKey("touchscreen_left_stick_sensitivity")
        // Extended emulator settings
        private val ENABLE_FAST_BOOT = booleanPreferencesKey("enable_fast_boot")
        private val EE_CYCLE_RATE = intPreferencesKey("ee_cycle_rate")
        private val EE_CYCLE_SKIP = intPreferencesKey("ee_cycle_skip")
        private val FPU_CORRECT_ADD_SUB = booleanPreferencesKey("fpu_correct_add_sub")
        private val ENABLE_EE_RECOMPILER = booleanPreferencesKey("enable_ee_recompiler")
        private val ENABLE_IOP_RECOMPILER = booleanPreferencesKey("enable_iop_recompiler")
        private val ENABLE_VU0_RECOMPILER = booleanPreferencesKey("enable_vu0_recompiler")
        private val ENABLE_VU1_RECOMPILER = booleanPreferencesKey("enable_vu1_recompiler")
        private val DISABLED_EE_OPCODE_FAMILIES = stringSetPreferencesKey("disabled_ee_opcode_families")
        private val DISABLED_EE_OPCODES = stringSetPreferencesKey("disabled_ee_opcodes")
        private val DISABLED_IOP_OPCODE_FAMILIES = stringSetPreferencesKey("disabled_iop_opcode_families")
        private val DISABLED_IOP_OPCODES = stringSetPreferencesKey("disabled_iop_opcodes")
        private val DISABLED_VU0_OPCODE_FAMILIES = stringSetPreferencesKey("disabled_vu0_opcode_families")
        private val DISABLED_VU1_OPCODE_FAMILIES = stringSetPreferencesKey("disabled_vu1_opcode_families")
        private val ENABLE_FASTMEM = booleanPreferencesKey("enable_fastmem")
        private val EE_FPU_ROUND_MODE = intPreferencesKey("ee_fpu_round_mode")
        private val VU0_ROUND_MODE = intPreferencesKey("vu0_round_mode")
        private val VU1_ROUND_MODE = intPreferencesKey("vu1_round_mode")
        private val EE_FPU_CLAMPING_MODE = intPreferencesKey("ee_fpu_clamping_mode")
        private val VU0_CLAMPING_MODE = intPreferencesKey("vu0_clamping_mode")
        private val VU1_CLAMPING_MODE = intPreferencesKey("vu1_clamping_mode")
        private val ENABLE_GAME_FIXES = booleanPreferencesKey("enable_game_fixes")
        private val AUTO_GS_HARDWARE_FIXES = booleanPreferencesKey("auto_gs_hardware_fixes")
        private val HW_ROV = booleanPreferencesKey("hw_rov")
        private val ENABLE_EE_TIMING_HACK = booleanPreferencesKey("enable_ee_timing_hack")
        private val ENABLE_WAIT_LOOP_SPEEDHACK = booleanPreferencesKey("enable_wait_loop_speedhack")
        private val ENABLE_INTC_STAT_SPEEDHACK = booleanPreferencesKey("enable_intc_stat_speedhack")
        private val ENABLE_VU_FLAG_HACK = booleanPreferencesKey("enable_vu_flag_hack")
        private val ENABLE_INSTANT_VU1 = booleanPreferencesKey("enable_instant_vu1")
        private val ENABLE_MTVU = booleanPreferencesKey("enable_mtvu")
        private val ENABLE_IOP_THREAD = booleanPreferencesKey("enable_iop_thread")
        private val ENABLE_VU_AOT = booleanPreferencesKey("enable_vu_aot")
        private val ENABLE_EE_PRECOMPILE = booleanPreferencesKey("enable_ee_precompile")
        private val EE_PRECOMPILE_UNLOCKED = booleanPreferencesKey("ee_precompile_unlocked")
        private val ENABLE_GS_BACK_THREAD = booleanPreferencesKey("enable_gs_back_thread")
        private val ENABLE_THREAD_PINNING = booleanPreferencesKey("enable_thread_pinning")
        private val ENABLE_FAST_CDVD = booleanPreferencesKey("enable_fast_cdvd")
        private val ENABLE_CHEATS = booleanPreferencesKey("enable_cheats")
        private val HW_DOWNLOAD_MODE = intPreferencesKey("hw_download_mode")
        private val HW_DOWNLOAD_MODE_USER_OVERRIDE = booleanPreferencesKey("hw_download_mode_user_override")
        private val FRAME_SKIP = intPreferencesKey("frame_skip")
        private val SKIP_DUPLICATE_FRAMES = booleanPreferencesKey("skip_duplicate_frames")
        private val LOW_LATENCY_MODE = booleanPreferencesKey("low_latency_mode")
        private val DISPLAY_RESOLUTION = intPreferencesKey("display_resolution")
        private val TEXTURE_FILTERING = intPreferencesKey("texture_filtering")
        private val TRILINEAR_FILTERING = intPreferencesKey("trilinear_filtering")
        private val BLENDING_ACCURACY = intPreferencesKey("blending_accuracy")
        private val BLENDING_ACCURACY_USER_OVERRIDE = booleanPreferencesKey("blending_accuracy_user_override")
        private val TEXTURE_PRELOADING = intPreferencesKey("texture_preloading")
        private val TEXTURE_UPSCALE_MODE = intPreferencesKey("texture_upscale_mode")
        private val TEXTURE_REPLACEMENTS_ENABLED = booleanPreferencesKey("texture_replacements_enabled")
        private val TEXTURE_REPLACEMENTS_ASYNC = booleanPreferencesKey("texture_replacements_async")
        private val TEXTURE_REPLACEMENTS_PRECACHE = booleanPreferencesKey("texture_replacements_precache")
        private val TEXTURE_DUMPING_ENABLED = booleanPreferencesKey("texture_dumping_enabled")
        private val ENABLE_FXAA = booleanPreferencesKey("enable_fxaa")
        private val SGSR_MODE = intPreferencesKey("sgsr_mode")
        private val CAS_MODE = intPreferencesKey("cas_mode")
        private val CAS_SHARPNESS = intPreferencesKey("cas_sharpness")
        private val TV_SHADER = intPreferencesKey("tv_shader")
        private val SHADEBOOST_ENABLED = booleanPreferencesKey("shadeboost_enabled")
        private val SHADEBOOST_BRIGHTNESS = intPreferencesKey("shadeboost_brightness")
        private val SHADEBOOST_CONTRAST = intPreferencesKey("shadeboost_contrast")
        private val SHADEBOOST_SATURATION = intPreferencesKey("shadeboost_saturation")
        private val SHADEBOOST_GAMMA = intPreferencesKey("shadeboost_gamma")

        /** The preset is for those who never touched the colors. Whoever did keeps them, with the neutral 50 for a missing one. */
        internal fun Preferences.pictureColors(): PictureColors {
            val stored = listOf(SHADEBOOST_BRIGHTNESS, SHADEBOOST_CONTRAST, SHADEBOOST_SATURATION, SHADEBOOST_GAMMA).map { this[it] }
            if (stored.all { it == null } && this[SHADEBOOST_ENABLED] == null) return ColorPreset.DEFAULT.colors
            val (brightness, contrast, saturation, gamma) = stored.map { it ?: PictureColors.NEUTRAL }
            return PictureColors(brightness, contrast, saturation, gamma)
        }
        private val ENABLE_WIDESCREEN_PATCHES = booleanPreferencesKey("enable_widescreen_patches")
        private val ENABLE_NO_INTERLACING_PATCHES = booleanPreferencesKey("enable_no_interlacing_patches")
        private val DEINTERLACE_MODE = intPreferencesKey("deinterlace_mode")
        private val DITHERING = intPreferencesKey("dithering")
        private val ANTI_BLUR = booleanPreferencesKey("anti_blur")
        private val ANISOTROPIC_FILTERING = intPreferencesKey("anisotropic_filtering")
        private val ENABLE_HW_MIPMAPPING = booleanPreferencesKey("enable_hw_mipmapping")
        private val CPU_SPRITE_RENDER_SIZE = intPreferencesKey("cpu_sprite_render_size")
        private val CPU_SPRITE_RENDER_LEVEL = intPreferencesKey("cpu_sprite_render_level")
        private val SOFTWARE_CLUT_RENDER = intPreferencesKey("software_clut_render")
        private val GPU_TARGET_CLUT_MODE = intPreferencesKey("gpu_target_clut_mode")
        private val SKIP_DRAW_START = intPreferencesKey("skip_draw_start")
        private val SKIP_DRAW_END = intPreferencesKey("skip_draw_end")
        private val AUTO_FLUSH_HARDWARE = intPreferencesKey("auto_flush_hardware")
        private val CPU_FRAMEBUFFER_CONVERSION = booleanPreferencesKey("cpu_framebuffer_conversion")
        private val DISABLE_DEPTH_CONVERSION = booleanPreferencesKey("disable_depth_conversion")
        private val DISABLE_SAFE_FEATURES = booleanPreferencesKey("disable_safe_features")
        private val DISABLE_RENDER_FIXES = booleanPreferencesKey("disable_render_fixes")
        private val PRELOAD_FRAME_DATA = booleanPreferencesKey("preload_frame_data")
        private val DISABLE_PARTIAL_INVALIDATION = booleanPreferencesKey("disable_partial_invalidation")
        private val TEXTURE_INSIDE_RT = intPreferencesKey("texture_inside_rt")
        private val READ_TARGETS_ON_CLOSE = booleanPreferencesKey("read_targets_on_close")
        private val ESTIMATE_TEXTURE_REGION = booleanPreferencesKey("estimate_texture_region")
        private val GPU_PALETTE_CONVERSION = booleanPreferencesKey("gpu_palette_conversion")
        private val HALF_PIXEL_OFFSET = intPreferencesKey("half_pixel_offset")
        private val NATIVE_SCALING = intPreferencesKey("native_scaling")
        private val ROUND_SPRITE = intPreferencesKey("round_sprite")
        private val BILINEAR_UPSCALE = intPreferencesKey("bilinear_upscale")
        private val TEXTURE_OFFSET_X = intPreferencesKey("texture_offset_x")
        private val TEXTURE_OFFSET_Y = intPreferencesKey("texture_offset_y")
        private val ALIGN_SPRITE = booleanPreferencesKey("align_sprite")
        private val MERGE_SPRITE = booleanPreferencesKey("merge_sprite")
        private val FORCE_EVEN_SPRITE_POSITION = booleanPreferencesKey("force_even_sprite_position")
        private val NATIVE_PALETTE_DRAW = booleanPreferencesKey("native_palette_draw")
        private val PERFORMANCE_PRESET = intPreferencesKey("performance_preset")
        private val ENABLE_AUTO_GAMEPAD = booleanPreferencesKey("enable_auto_gamepad")
        private val PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE =
            booleanPreferencesKey("prefer_external_gamepad_player_one")
        private val HIDE_OVERLAY_ON_GAMEPAD = booleanPreferencesKey("hide_overlay_on_gamepad")
        private val FAST_CONTROL_RESPONSE = booleanPreferencesKey("fast_control_response")
        private val FLOATING_QUICK_ACTIONS_ENABLED = booleanPreferencesKey("floating_quick_actions_enabled")
        private val FLOATING_QUICK_SAVE_POSITION = stringPreferencesKey("floating_quick_save_position")
        private val FLOATING_QUICK_LOAD_POSITION = stringPreferencesKey("floating_quick_load_position")
        private val ORIENTATION_LOCK = intPreferencesKey("orientation_lock")
        private val EMULATION_ALLOWS_BOTH_ORIENTATIONS =
            booleanPreferencesKey("emulation_allows_both_orientations")
        private val TOUCH_HAPTICS = booleanPreferencesKey("touch_haptics")
        private val TOUCH_STICK_FLOATING_LEFT = booleanPreferencesKey("touch_stick_floating_left")
        private val TOUCH_STICK_FLOATING_RIGHT = booleanPreferencesKey("touch_stick_floating_right")
        private val TOUCH_STICK_DEADZONE = intPreferencesKey("touch_stick_deadzone")
        private val TOUCH_STICK_RESPONSE = intPreferencesKey("touch_stick_response")
        private val TOUCH_STICK_SNAP8 = booleanPreferencesKey("touch_stick_snap8")
        private val OVERLAY_AUTO_DIM_SECONDS = intPreferencesKey("overlay_auto_dim_seconds")
        private val OVERLAY_DIM_OPACITY = intPreferencesKey("overlay_dim_opacity")
        private val GAMEPAD_HOTKEYS_ENABLED = booleanPreferencesKey("gamepad_hotkeys_enabled")
        private val GAME_MENU_EDGE_HANDLE = booleanPreferencesKey("game_menu_edge_handle")
        private val GAME_MENU_HANDLE_STYLE = intPreferencesKey("game_menu_handle_style")
        private val GAME_MENU_HANDLE_SIZE = intPreferencesKey("game_menu_handle_size")
        private val GAME_MENU_HANDLE_OPACITY = intPreferencesKey("game_menu_handle_opacity")
        private val GAME_MENU_HANDLE_LEFT = booleanPreferencesKey("game_menu_handle_left")
        private val GAME_MENU_HANDLE_POSITION = floatPreferencesKey("game_menu_handle_position")
        private val GAME_MENU_HANDLE_GESTURES = intPreferencesKey("game_menu_handle_gestures")
        private val GAME_MENU_MOTION = stringPreferencesKey("game_menu_motion")
        private val GAME_MENU_MOTION_JSON = stringPreferencesKey("game_menu_motion_json")
        private val GAME_MENU_HANDLE_SKIN = stringPreferencesKey("game_menu_handle_skin")
        private val QUICK_DOCK_ACTIONS = stringPreferencesKey("quick_dock_actions")
        private val GAMEPAD_HOTKEYS = stringPreferencesKey("gamepad_hotkeys")
        private val STICK_TOGGLE_TARGET = intPreferencesKey("stick_toggle_target")
        private val TOUCH_HAPTICS_PRESET = intPreferencesKey("touch_haptics_preset")
        private val TOUCH_HAPTICS_STRENGTH = intPreferencesKey("touch_haptics_strength")
        private val GYRO_MODE = intPreferencesKey("gyro_mode")
        private val GYRO_SENSITIVITY = intPreferencesKey("gyro_sensitivity")
        private val GYRO_SMOOTHING = intPreferencesKey("gyro_smoothing")
        private val GYRO_INVERT_X = booleanPreferencesKey("gyro_invert_x")
        private val GYRO_INVERT_Y = booleanPreferencesKey("gyro_invert_y")
        private val GYRO_STICK_TARGET = intPreferencesKey("gyro_stick_target")
        private val LIGHT_GUN_AIM = intPreferencesKey("light_gun_aim")
        private val LIGHT_GUN_CURSOR = booleanPreferencesKey("light_gun_cursor")
        private val USB_PORT1_DEVICE = intPreferencesKey("usb_port1_device")
        private val USB_PORT2_DEVICE = intPreferencesKey("usb_port2_device")
        private val GAMEPAD_BUTTON_HAPTICS = booleanPreferencesKey("gamepad_button_haptics")
        private val PRESSURE_MODIFIER_AMOUNT = intPreferencesKey("pressure_modifier_amount")
        private val GAMEPAD_STICK_DEADZONE = intPreferencesKey("gamepad_stick_deadzone")
        private val GAMEPAD_LEFT_STICK_SENSITIVITY = intPreferencesKey("gamepad_left_stick_sensitivity")
        private val GAMEPAD_RIGHT_STICK_SENSITIVITY = intPreferencesKey("gamepad_right_stick_sensitivity")
        private val GAMEPAD_LEFT_STICK_NEGATIVE_DEADZONE = intPreferencesKey("gamepad_left_stick_negative_deadzone")
        private val GAMEPAD_RIGHT_STICK_NEGATIVE_DEADZONE = intPreferencesKey("gamepad_right_stick_negative_deadzone")
        private val GAMEPAD_LEFT_STICK_ANTI_DEADZONE = intPreferencesKey("gamepad_left_stick_anti_deadzone")
        private val GAMEPAD_RIGHT_STICK_ANTI_DEADZONE = intPreferencesKey("gamepad_right_stick_anti_deadzone")
        private val GAMEPAD_LEFT_STICK_CURVE = intPreferencesKey("gamepad_left_stick_curve")
        private val GAMEPAD_RIGHT_STICK_CURVE = intPreferencesKey("gamepad_right_stick_curve")
        private val GAMEPAD_RIGHT_STICK_UP_TO_R2 = booleanPreferencesKey("gamepad_right_stick_up_to_r2")
        private val GAMEPAD_RIGHT_STICK_DOWN_TO_L2 = booleanPreferencesKey("gamepad_right_stick_down_to_l2")
        private val GAMEPAD_BINDINGS = stringPreferencesKey("gamepad_bindings")
        private val KEYBOARD_ENABLED = booleanPreferencesKey("keyboard_enabled")
        private val MOUSE_ENABLED = booleanPreferencesKey("mouse_enabled")
        private val KEYBOARD_BINDINGS = stringPreferencesKey("keyboard_bindings")
        private val MOUSE_BINDINGS = stringPreferencesKey("mouse_bindings")
        private val KEYBOARD_TARGET_PAD = intPreferencesKey("keyboard_target_pad")
        private val MOUSE_TARGET_PAD = intPreferencesKey("mouse_target_pad")
        private val MOUSE_AIM_MODE = intPreferencesKey("mouse_aim_mode")
        private val MOUSE_SENSITIVITY = intPreferencesKey("mouse_sensitivity")
        private val MOUSE_VERTICAL_SENSITIVITY = intPreferencesKey("mouse_vertical_sensitivity")
        private val MOUSE_SMOOTHING = intPreferencesKey("mouse_smoothing")
        private val MOUSE_AIM_DEADZONE = intPreferencesKey("mouse_aim_deadzone")
        private val MOUSE_WHEEL_PULSE_MS = intPreferencesKey("mouse_wheel_pulse_ms")
        private val MOUSE_INVERT_X = booleanPreferencesKey("mouse_invert_x")
        private val MOUSE_INVERT_Y = booleanPreferencesKey("mouse_invert_y")
        private val MOUSE_CAPTURE_CURSOR = booleanPreferencesKey("mouse_capture_cursor")
        private val MOUSE_LEFT_HANDED = booleanPreferencesKey("mouse_left_handed")
        private val MOUSE_WHEEL_MODE = intPreferencesKey("mouse_wheel_mode")
        private val GAMEPAD_DEVICE_ASSIGNMENTS = stringPreferencesKey("gamepad_device_assignments")
        private val GAMEPAD_IGNORED_DEVICES = stringPreferencesKey("gamepad_ignored_devices")
        private val GPU_DRIVER_TYPE = intPreferencesKey("gpu_driver_type")
        private val MEDIATEK_ANGLE_OPENGL = booleanPreferencesKey("mediatek_angle_opengl")
        private val CUSTOM_DRIVER_PATH = stringPreferencesKey("custom_driver_path")
        private val DEV9_ETHERNET_ENABLED = booleanPreferencesKey("dev9_ethernet_enabled")
        private val DEV9_ETHERNET_DEVICE = stringPreferencesKey("dev9_ethernet_device")
        private val DEV9_INTERCEPT_DHCP = booleanPreferencesKey("dev9_intercept_dhcp")
        private val DEV9_DNS1_MODE = stringPreferencesKey("dev9_dns1_mode")
        private val DEV9_DNS1 = stringPreferencesKey("dev9_dns1")
        private val DEV9_DNS2_MODE = stringPreferencesKey("dev9_dns2_mode")
        private val DEV9_DNS2 = stringPreferencesKey("dev9_dns2")
        private val DEV9_LOG_DHCP = booleanPreferencesKey("dev9_log_dhcp")
        private val DEV9_LOG_DNS = booleanPreferencesKey("dev9_log_dns")
        private val DEV9_LOCAL_LINK_MODE = intPreferencesKey("dev9_local_link_mode")
        private val DEV9_LOCAL_LINK_ADDRESS = stringPreferencesKey("dev9_local_link_address")
        private val DEV9_LOCAL_LINK_PORT = intPreferencesKey("dev9_local_link_port")
        private val DEV9_LOCAL_LINK_PEER_ID = intPreferencesKey("dev9_local_link_peer_id")
        private val DEV9_LOCAL_LINK_ROOM_CODE = stringPreferencesKey("dev9_local_link_room_code")
        private val FRAME_LIMIT_ENABLED = booleanPreferencesKey("frame_limit_enabled")
        private val VSYNC_ENABLED = booleanPreferencesKey("vsync_enabled")
        private val FAST_FORWARD_SPEED = floatPreferencesKey("fast_forward_speed")
        private val TARGET_FPS = intPreferencesKey("target_fps")
        private val NTSC_FRAMERATE = floatPreferencesKey("ntsc_framerate")
        private val PAL_FRAMERATE = floatPreferencesKey("pal_framerate")
        private val AUTO_SAVE_ENABLED = booleanPreferencesKey("auto_save_enabled")
        private val AUTO_SAVE_INTERVAL_MINUTES = intPreferencesKey("auto_save_interval_minutes")
        private val MEMORY_CARD_SLOT1 = stringPreferencesKey("memory_card_slot_1")
        private val MEMORY_CARD_SLOT2 = stringPreferencesKey("memory_card_slot_2")

        // Control Layout Customization
        private val DPAD_OFFSET = stringPreferencesKey("dpad_offset")
        private val LSTICK_OFFSET = stringPreferencesKey("lstick_offset")
        private val RSTICK_OFFSET = stringPreferencesKey("rstick_offset")
        private val ACTION_OFFSET = stringPreferencesKey("action_offset")
        private val LBTN_OFFSET = stringPreferencesKey("lbtn_offset")
        private val RBTN_OFFSET = stringPreferencesKey("rbtn_offset")
        private val CENTER_OFFSET = stringPreferencesKey("center_offset")
        private val STICK_SCALE = intPreferencesKey("stick_scale")
        private val LEFT_STICK_SENSITIVITY = intPreferencesKey("left_stick_sensitivity")
        private val RIGHT_STICK_SENSITIVITY = intPreferencesKey("right_stick_sensitivity")
        private val INVERT_LEFT_STICK = booleanPreferencesKey("invert_left_stick")
        private val INVERT_RIGHT_STICK = booleanPreferencesKey("invert_right_stick")
        private val INVERT_LEFT_STICK_HORIZONTAL = booleanPreferencesKey("invert_left_stick_horizontal")
        private val LEFT_STICK_AS_DPAD = booleanPreferencesKey("left_stick_as_dpad")
        private val INVERT_RIGHT_STICK_HORIZONTAL = booleanPreferencesKey("invert_right_stick_horizontal")
        private val STICK_SURFACE_MODE = booleanPreferencesKey("stick_surface_mode")
        private val CONTROL_LAYOUTS = stringPreferencesKey("control_layouts")
        private val OVERLAY_LAYOUT_VERSION = intPreferencesKey("overlay_layout_version")
        private val ACHIEVEMENTS_ENABLED = booleanPreferencesKey("achievements_enabled")
        private val ACHIEVEMENTS_HARDCORE = booleanPreferencesKey("achievements_hardcore")
        private val ACHIEVEMENTS_NOTIFICATIONS = booleanPreferencesKey("achievements_notifications")
        private val ACHIEVEMENTS_LEADERBOARD_NOTIFICATIONS = booleanPreferencesKey("achievements_leaderboard_notifications")
        private val ACHIEVEMENTS_INDICATORS = booleanPreferencesKey("achievements_indicators")
        private val ACHIEVEMENTS_LEADERBOARD_TRACKERS = booleanPreferencesKey("achievements_leaderboard_trackers")
        private val ACHIEVEMENTS_SOUND_EFFECTS = booleanPreferencesKey("achievements_sound_effects")
        private val ACHIEVEMENTS_UNLOCK_SOUND_PATH = stringPreferencesKey("achievements_unlock_sound_path")
        private val ACHIEVEMENTS_UNLOCK_SOUND_NAME = stringPreferencesKey("achievements_unlock_sound_name")
        private val ACHIEVEMENTS_USERNAME = stringPreferencesKey("achievements_username")
        private val ACHIEVEMENTS_TOKEN = stringPreferencesKey("achievements_token")
        @Volatile
        private var achievementsSecretsMigrated = false
        private val ACHIEVEMENTS_LOGIN_TIMESTAMP = stringPreferencesKey("achievements_login_timestamp")
        private val ACHIEVEMENTS_AVATAR_PATH = stringPreferencesKey("achievements_avatar_path")
        private val ACHIEVEMENTS_PROFILE_USERNAME = stringPreferencesKey("achievements_profile_username")
        private val ACHIEVEMENTS_DISPLAY_NAME = stringPreferencesKey("achievements_display_name")
        private val ACHIEVEMENTS_POINTS = intPreferencesKey("achievements_points")
        private val ACHIEVEMENTS_SOFTCORE_POINTS = intPreferencesKey("achievements_softcore_points")
        private val ACHIEVEMENTS_UNREAD_MESSAGES = intPreferencesKey("achievements_unread_messages")
        private val ACHIEVEMENTS_PROFILE_UPDATED_AT = longPreferencesKey("achievements_profile_updated_at")
        private val ACHIEVEMENTS_REMEMBER_PASSWORD = booleanPreferencesKey("achievements_remember_password")
        private val ACHIEVEMENTS_PASSWORD = stringPreferencesKey("achievements_password")
        private val ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON = stringPreferencesKey("achievements_account_progress_json")
        private val ACHIEVEMENTS_ACCOUNT_PROGRESS_USERNAME = stringPreferencesKey("achievements_account_progress_username")
        private val ACHIEVEMENTS_ACCOUNT_PROGRESS_UPDATED_AT = longPreferencesKey("achievements_account_progress_updated_at")
    }
    private fun readThemeMode(prefs: Preferences): ThemeMode {
        return when (prefs[THEME_MODE]) {
            1 -> ThemeMode.LIGHT
            2 -> ThemeMode.DARK
            3 -> if (prefs[PRO_UNLOCKED] == true) ThemeMode.PRO else ThemeMode.SYSTEM
            4 -> if (prefs[PRO_UNLOCKED] == true) ThemeMode.CUSTOM else ThemeMode.SYSTEM
            5 -> ThemeMode.NEON
            6 -> when {
                prefs[THEME_PACKAGE_ID].isNullOrBlank() -> ThemeMode.SYSTEM
                prefs[THEME_PACKAGE_REQUIRES_PRO] == true && prefs[PRO_UNLOCKED] != true -> ThemeMode.SYSTEM
                else -> ThemeMode.PACKAGE
            }
            else -> ThemeMode.SYSTEM
        }
    }

    private fun readCustomThemeLibrary(prefs: Preferences): CustomThemeLibrary {
        return CustomThemeLibrary.decode(
            raw = prefs[CUSTOM_THEME_LIBRARY_JSON],
            legacyThemeRaw = prefs[CUSTOM_THEME_JSON]
        )
    }

    // Theme
    val themeMode: Flow<ThemeMode> = context.dataStore.data
        .map { prefs -> readThemeMode(prefs) }
        .distinctUntilChanged()

    val customThemeLibrary: Flow<CustomThemeLibrary> = context.dataStore.data
        .map(::readCustomThemeLibrary)
        .distinctUntilChanged()

    /** Id of the applied theme package; meaningful only while [themeMode] is PACKAGE. */
    val themePackageId: Flow<String?> = context.dataStore.data
        .map { prefs -> prefs[THEME_PACKAGE_ID] }
        .distinctUntilChanged()

    /**
     * Applies an installed theme package. Pro-only packages are refused without Pro, like the
     * built-in Pro and custom themes.
     */
    suspend fun applyThemePackage(id: String, requiresPro: Boolean): Boolean {
        var applied = false
        context.dataStore.edit { prefs ->
            if (requiresPro && prefs[PRO_UNLOCKED] != true) return@edit
            prefs[THEME_PACKAGE_ID] = id
            prefs[THEME_PACKAGE_REQUIRES_PRO] = requiresPro
            prefs[THEME_MODE] = 6
            applied = true
        }
        return applied
    }

    /** Called when an installed package is deleted: falls back to SYSTEM if it was applied. */
    suspend fun clearThemePackage(id: String) {
        context.dataStore.edit { prefs ->
            if (prefs[THEME_PACKAGE_ID] == id) {
                prefs.remove(THEME_PACKAGE_ID)
                prefs.remove(THEME_PACKAGE_REQUIRES_PRO)
                if (prefs[THEME_MODE] == 6) prefs[THEME_MODE] = 0
            }
        }
    }

    val customTheme: Flow<CustomThemeConfig> = customThemeLibrary
        .map { library -> library.activeTheme()?.config ?: CustomThemeConfig.Default }
        .distinctUntilChanged()

    val customTouchControls: Flow<CustomTouchControlLibrary> = context.dataStore.data
        .map { prefs -> CustomTouchControlLibrary.decode(prefs[CUSTOM_TOUCH_CONTROLS_JSON]) }
        .distinctUntilChanged()

    val tvInterfaceMode: Flow<TvInterfaceMode> = context.dataStore.data
        .map { prefs -> TvInterfaceMode.fromPreference(prefs[TV_INTERFACE_MODE]) }
        .distinctUntilChanged()

    /** The swipes of the home screen: whether they are on and what each of them opens. */
    val homeSwipes: Flow<HomeSwipes> = context.dataStore.data.map(::readHomeSwipes).distinctUntilChanged()

    private fun readHomeSwipes(prefs: Preferences): HomeSwipes {
        val usual = HomeSwipes()
        return HomeSwipes(
            on = prefs[HOME_SWIPES] ?: usual.on,
            left = HomeSwipes.target(prefs[HOME_SWIPE_LEFT], usual.left),
            right = HomeSwipes.target(prefs[HOME_SWIPE_RIGHT], usual.right)
        )
    }

    private fun writeHomeSwipes(prefs: MutablePreferences, swipes: HomeSwipes) {
        prefs[HOME_SWIPES] = swipes.on
        prefs[HOME_SWIPE_LEFT] = swipes.left?.name ?: HomeSwipes.NOTHING
        prefs[HOME_SWIPE_RIGHT] = swipes.right?.name ?: HomeSwipes.NOTHING
    }

    suspend fun setHomeSwipes(swipes: HomeSwipes) {
        context.dataStore.edit { prefs -> writeHomeSwipes(prefs, swipes) }
    }

    val appFontChoice: Flow<AppFontChoice> = context.dataStore.data
        .map { prefs -> AppFontChoice.fromPreference(prefs[APP_FONT_CHOICE]) }
        .distinctUntilChanged()

    val appFontScale: Flow<Float> = context.dataStore.data
        .map { prefs -> (prefs[APP_FONT_SCALE] ?: DEFAULT_APP_FONT_SCALE).coerceIn(MIN_APP_FONT_SCALE, MAX_APP_FONT_SCALE) }
        .distinctUntilChanged()

    val interfaceScale: Flow<Float> = context.dataStore.data
        .map { prefs -> readInterfaceScale(prefs) }
        .distinctUntilChanged()

    val animationSpeeds: Flow<AnimationSpeeds> = context.dataStore.data
        .map { prefs -> AnimationSpeeds.decode(prefs[ANIMATION_SPEEDS]) }
        .distinctUntilChanged()

    val customFontName: Flow<String?> = context.dataStore.data
        .map { prefs -> prefs[CUSTOM_FONT_NAME]?.takeIf(String::isNotBlank) }
        .distinctUntilChanged()

    /** Id of the Store font that was applied into the custom-font slot; null for a manually imported font. */
    val storeFontId: Flow<String?> = context.dataStore.data
        .map { prefs -> prefs[STORE_FONT_ID]?.takeIf(String::isNotBlank) }
        .distinctUntilChanged()

    val customFontRevision: Flow<Int> = context.dataStore.data
        .map { prefs -> (prefs[CUSTOM_FONT_REVISION] ?: 0).coerceAtLeast(0) }
        .distinctUntilChanged()

    val uiSoundSettings: Flow<UiSoundSettings> = context.dataStore.data
        .map { prefs -> readUiSoundSettings(prefs) }
        .distinctUntilChanged()

    val homeGridScale: Flow<Float> = context.dataStore.data
        .map { prefs -> (prefs[HOME_GRID_SCALE] ?: DEFAULT_HOME_GRID_SCALE).coerceIn(MIN_HOME_GRID_SCALE, MAX_HOME_GRID_SCALE) }
        .distinctUntilChanged()

    val homeBackgroundType: Flow<HomeBackgroundType> = context.dataStore.data
        .map { prefs -> HomeBackgroundType.fromPreference(prefs[HOME_BACKGROUND_TYPE]) }
        .distinctUntilChanged()

    val homeBackgroundPreset: Flow<HomeBackgroundPreset> = context.dataStore.data
        .map { prefs -> HomeBackgroundPreset.fromPreference(prefs[HOME_BACKGROUND_PRESET]) }
        .distinctUntilChanged()

    val homeBackgroundRevision: Flow<Int> = context.dataStore.data
        .map { prefs -> (prefs[HOME_BACKGROUND_REVISION] ?: 0).coerceAtLeast(0) }
        .distinctUntilChanged()

    /** Whether themes with an animated background animate it (on by default). */
    val liveThemeBackgrounds: Flow<Boolean> = context.dataStore.data.map { it[LIVE_THEME_BACKGROUNDS] ?: true }
        .distinctUntilChanged()
    suspend fun setLiveThemeBackgrounds(enabled: Boolean) { context.dataStore.edit { it[LIVE_THEME_BACKGROUNDS] = enabled } }

    /** The miniature game the setting-help previews are drawn on: race (default), shooter or rpg. */
    val helpPreviewScene: Flow<String> = context.dataStore.data.map { it[HELP_PREVIEW_SCENE] ?: "race" }.distinctUntilChanged()
    suspend fun setHelpPreviewScene(scene: String) { context.dataStore.edit { it[HELP_PREVIEW_SCENE] = scene } }

    val homeBackgroundDim: Flow<Int> = context.dataStore.data
        .map { prefs -> (prefs[HOME_BACKGROUND_DIM] ?: DEFAULT_HOME_BACKGROUND_DIM).coerceIn(0, 85) }
        .distinctUntilChanged()

    val emulationSideArtwork: Flow<EmulationSideArtwork> = context.dataStore.data
        .map { prefs -> EmulationSideArtwork.fromPreference(prefs[EMULATION_SIDE_ARTWORK]) }
        .distinctUntilChanged()

    val emulationSideArtworkRevision: Flow<Int> = context.dataStore.data
        .map { prefs -> (prefs[EMULATION_SIDE_ARTWORK_REVISION] ?: 0).coerceAtLeast(0) }
        .distinctUntilChanged()

    val emulationSideArtworkDim: Flow<Int> = context.dataStore.data
        .map { prefs ->
            (prefs[EMULATION_SIDE_ARTWORK_DIM] ?: DEFAULT_EMULATION_SIDE_ARTWORK_DIM).coerceIn(0, 85)
        }
        .distinctUntilChanged()

    val localMultiplayerMode: Flow<Int> = context.dataStore.data
        .map { prefs -> normalizeLocalMultiplayerMode(prefs[LOCAL_MULTIPLAYER_MODE]) }
        .distinctUntilChanged()

    val coverCacheRevision: Flow<Int> = context.dataStore.data
        .map { prefs -> (prefs[COVER_CACHE_REVISION] ?: 0).coerceAtLeast(0) }
        .distinctUntilChanged()

    val customCoversRevision: Flow<Int> = context.dataStore.data
        .map { prefs -> (prefs[CUSTOM_COVERS_REVISION] ?: 0).coerceAtLeast(0) }
        .distinctUntilChanged()

    val touchControlVisualStyle: Flow<TouchControlVisualStyle> = context.dataStore.data
        .map { prefs -> TouchControlVisualStyle.fromPreference(prefs[TOUCH_CONTROL_VISUAL_STYLE]) }
        .distinctUntilChanged()

    val touchControlPressEffect: Flow<TouchControlPressEffect> = context.dataStore.data
        .map { prefs -> TouchControlPressEffect.fromPreference(prefs[TOUCH_CONTROL_PRESS_EFFECT]) }
        .distinctUntilChanged()

    /** Id of the applied Store controls skin pack (see data/store/StoreControlSkins), or null. */
    val touchControlSkinPack: Flow<String?> = context.dataStore.data
        .map { prefs -> prefs[TOUCH_CONTROL_SKIN_PACK]?.takeIf { it.isNotBlank() } }
        .distinctUntilChanged()

    suspend fun setTouchControlSkinPack(id: String?) {
        context.dataStore.edit { prefs ->
            if (id.isNullOrBlank()) prefs.remove(TOUCH_CONTROL_SKIN_PACK) else prefs[TOUCH_CONTROL_SKIN_PACK] = id
        }
    }

    /**
     * Applies a Store controls package: the skin pack id (null = leave the current skin untouched, "" =
     * clear it), and optionally a standard-overlay layout and/or a custom button library. Layout JSON goes
     * through the same decode/encode sanitizing as saved layouts. Pro gating is the caller's job.
     */
    suspend fun applyStoreControls(skinPackId: String?, overlayLayoutJson: String?, custom: CustomTouchControlLibrary?) {
        context.dataStore.edit { prefs ->
            if (skinPackId != null) {
                if (skinPackId.isBlank()) prefs.remove(TOUCH_CONTROL_SKIN_PACK) else prefs[TOUCH_CONTROL_SKIN_PACK] = skinPackId
            }
            if (overlayLayoutJson != null) {
                val layouts = decodeControlLayouts(overlayLayoutJson)
                encodeControlLayouts(layouts)?.let { prefs[CONTROL_LAYOUTS] = it } ?: prefs.remove(CONTROL_LAYOUTS)
                prefs[OVERLAY_LAYOUT_VERSION] = CURRENT_OVERLAY_LAYOUT_VERSION
            }
            if (custom != null) prefs[CUSTOM_TOUCH_CONTROLS_JSON] = custom.sanitized().encode()
        }
    }

    val gameMenuLayoutStyle: Flow<GameMenuLayoutStyle> = context.dataStore.data
        .map { prefs -> GameMenuLayoutStyle.fromPreference(prefs[GAME_MENU_LAYOUT_STYLE]) }
        .distinctUntilChanged()

    val drawerVisualStyle: Flow<DrawerVisualStyle> = context.dataStore.data
        .map { prefs -> DrawerVisualStyle.fromPreference(prefs[DRAWER_VISUAL_STYLE]) }
        .distinctUntilChanged()

    val hiddenDrawerItems: Flow<Set<DrawerItemId>> = context.dataStore.data
        .map { prefs -> sanitizeHiddenDrawerItems(prefs[HIDDEN_DRAWER_ITEMS]) }
        .distinctUntilChanged()

    val drawerItemOrder: Flow<List<DrawerItemId>> = context.dataStore.data
        .map { prefs -> sanitizeDrawerItemOrder(prefs[DRAWER_ITEM_ORDER]) }
        .distinctUntilChanged()

    val gameMenuTabOrder: Flow<List<GameMenuTabId>> = context.dataStore.data
        .map { prefs -> sanitizeGameMenuTabOrder(prefs[GAME_MENU_TAB_ORDER]) }
        .distinctUntilChanged()

    val hiddenGameMenuTabs: Flow<Set<GameMenuTabId>> = context.dataStore.data
        .map { prefs -> sanitizeHiddenGameMenuTabs(prefs[HIDDEN_GAME_MENU_TABS]) }
        .distinctUntilChanged()

    val gameMenuSectionOrder: Flow<List<GameMenuSectionId>> = context.dataStore.data
        .map { prefs -> sanitizeGameMenuSectionOrder(prefs[GAME_MENU_SECTION_ORDER]) }
        .distinctUntilChanged()

    val hiddenGameMenuSections: Flow<Set<GameMenuSectionId>> = context.dataStore.data
        .map { prefs -> sanitizeHiddenGameMenuSections(prefs[HIDDEN_GAME_MENU_SECTIONS]) }
        .distinctUntilChanged()

    suspend fun setThemeMode(mode: ThemeMode) {
        context.dataStore.edit { prefs ->
            if (mode in setOf(ThemeMode.PRO, ThemeMode.CUSTOM) && prefs[PRO_UNLOCKED] != true) return@edit
            prefs[THEME_MODE] = when (mode) {
                ThemeMode.SYSTEM -> 0
                ThemeMode.LIGHT -> 1
                ThemeMode.DARK -> 2
                ThemeMode.PRO -> 3
                ThemeMode.CUSTOM -> 4
                ThemeMode.NEON -> 5
                // Packages are applied through applyThemePackage(); keep the stored id.
                ThemeMode.PACKAGE -> if (prefs[THEME_PACKAGE_ID].isNullOrBlank()) 0 else 6
            }
        }
    }

    suspend fun setCustomTheme(config: CustomThemeConfig) {
        context.dataStore.edit { prefs ->
            if (prefs[PRO_UNLOCKED] != true) return@edit
            val safeConfig = config.sanitized()
            val current = readCustomThemeLibrary(prefs)
            val activeId = current.activeThemeId ?: CustomThemeLibrary.LEGACY_THEME_ID
            val existing = current.themes.firstOrNull { it.id == activeId }
            val updated = SavedCustomTheme(
                id = activeId,
                config = safeConfig,
                createdAtMillis = existing?.createdAtMillis ?: 0L,
                updatedAtMillis = existing?.updatedAtMillis ?: 0L
            )
            val themes = current.themes.filterNot { it.id == activeId } + updated
            val library = current.copy(activeThemeId = activeId, themes = themes).sanitized()
            prefs[CUSTOM_THEME_LIBRARY_JSON] = library.encode()
            prefs[CUSTOM_THEME_JSON] = safeConfig.encode()
        }
    }

    suspend fun applyCustomTheme(config: CustomThemeConfig) {
        setCustomTheme(config)
        setThemeMode(ThemeMode.CUSTOM)
    }

    suspend fun setCustomThemeLibrary(library: CustomThemeLibrary, activate: Boolean) {
        context.dataStore.edit { prefs ->
            if (prefs[PRO_UNLOCKED] != true) return@edit
            val safe = library.sanitized()
            prefs[CUSTOM_THEME_LIBRARY_JSON] = safe.encode()
            val activeConfig = safe.activeTheme()?.config
            if (activeConfig != null) {
                prefs[CUSTOM_THEME_JSON] = activeConfig.encode()
            } else {
                prefs.remove(CUSTOM_THEME_JSON)
                if (readThemeMode(prefs) == ThemeMode.CUSTOM) {
                    prefs[THEME_MODE] = 0
                }
            }
            if (activate && activeConfig != null) {
                prefs[THEME_MODE] = 4
            }
        }
    }

    suspend fun setCustomTouchControls(library: CustomTouchControlLibrary) {
        context.dataStore.edit { prefs ->
            prefs[CUSTOM_TOUCH_CONTROLS_JSON] = library.sanitized().encode()
        }
    }

    suspend fun setTvInterfaceMode(mode: TvInterfaceMode) {
        context.dataStore.edit { prefs -> prefs[TV_INTERFACE_MODE] = mode.preferenceValue }
    }

    suspend fun setAppFontChoice(choice: AppFontChoice) {
        context.dataStore.edit { it[APP_FONT_CHOICE] = choice.preferenceValue }
    }

    suspend fun setCustomFontInstalled(displayName: String?, storeFontId: String? = null) {
        context.dataStore.edit { prefs ->
            val cleanName = displayName?.trim()?.takeIf(String::isNotEmpty)
            if (cleanName == null) prefs.remove(CUSTOM_FONT_NAME) else prefs[CUSTOM_FONT_NAME] = cleanName
            if (storeFontId == null) prefs.remove(STORE_FONT_ID) else prefs[STORE_FONT_ID] = storeFontId
            prefs[CUSTOM_FONT_REVISION] = (prefs[CUSTOM_FONT_REVISION] ?: 0) + 1
            prefs[APP_FONT_CHOICE] = AppFontChoice.CUSTOM.preferenceValue
        }
    }

    suspend fun clearCustomFont() {
        context.dataStore.edit { prefs ->
            prefs.remove(CUSTOM_FONT_NAME)
            prefs.remove(STORE_FONT_ID)
            prefs[CUSTOM_FONT_REVISION] = (prefs[CUSTOM_FONT_REVISION] ?: 0) + 1
            if (AppFontChoice.fromPreference(prefs[APP_FONT_CHOICE]) == AppFontChoice.CUSTOM) {
                prefs[APP_FONT_CHOICE] = AppFontChoice.SYSTEM.preferenceValue
            }
        }
    }

    suspend fun setUiSoundEnabled(kind: UiSoundKind, enabled: Boolean) {
        context.dataStore.edit { it[uiSoundEnabledKey(kind)] = enabled }
    }

    suspend fun setUiSoundVolume(kind: UiSoundKind, volume: Int) {
        context.dataStore.edit {
            it[uiSoundVolumeKey(kind)] = volume.coerceIn(UiSoundSettings.MIN_VOLUME, UiSoundSettings.MAX_VOLUME)
        }
    }

    /** Selects a built-in preset; this also drops any custom file selection for [kind]. */
    suspend fun setUiSoundPreset(kind: UiSoundKind, presetId: String) {
        context.dataStore.edit { prefs ->
            prefs[uiSoundPresetKey(kind)] = UiSoundPresets.sanitizeId(kind, presetId)
            prefs.remove(uiSoundCustomNameKey(kind))
            prefs.remove(uiSoundCustomKey(kind))
            prefs[uiSoundRevisionKey(kind)] = (prefs[uiSoundRevisionKey(kind)] ?: 0) + 1
        }
    }

    /**
     * Selects Store sound pack [packId] ("pack:<id>" preset) for exactly the [kinds] the pack contains; the
     * other kinds keep their current selection. Enabled/volume are left as the user set them.
     */
    suspend fun applyUiSoundPack(packId: String, kinds: Set<UiSoundKind>) {
        val presetId = UiSoundPresets.packPresetId(packId)
        context.dataStore.edit { prefs ->
            kinds.forEach { kind ->
                prefs[uiSoundPresetKey(kind)] = UiSoundPresets.sanitizeId(kind, presetId)
                prefs.remove(uiSoundCustomNameKey(kind))
                prefs.remove(uiSoundCustomKey(kind))
                prefs[uiSoundRevisionKey(kind)] = (prefs[uiSoundRevisionKey(kind)] ?: 0) + 1
            }
        }
    }

    suspend fun setUiSoundCustomInstalled(kind: UiSoundKind, displayName: String?) {
        context.dataStore.edit { prefs ->
            prefs[uiSoundCustomKey(kind)] = true
            val cleanName = displayName?.trim()?.takeIf(String::isNotEmpty)
            if (cleanName == null) prefs.remove(uiSoundCustomNameKey(kind)) else prefs[uiSoundCustomNameKey(kind)] = cleanName
            prefs[uiSoundRevisionKey(kind)] = (prefs[uiSoundRevisionKey(kind)] ?: 0) + 1
        }
    }

    suspend fun clearUiSoundCustom(kind: UiSoundKind) {
        context.dataStore.edit { prefs ->
            prefs.remove(uiSoundCustomNameKey(kind))
            prefs.remove(uiSoundCustomKey(kind))
            prefs[uiSoundRevisionKey(kind)] = (prefs[uiSoundRevisionKey(kind)] ?: 0) + 1
        }
    }

    suspend fun resetUiSounds() {
        context.dataStore.edit { prefs ->
            UiSoundKind.entries.forEach { kind ->
                prefs.remove(uiSoundEnabledKey(kind))
                prefs.remove(uiSoundVolumeKey(kind))
                prefs.remove(uiSoundCustomNameKey(kind))
                prefs.remove(uiSoundCustomKey(kind))
                prefs.remove(uiSoundPresetKey(kind))
                prefs[uiSoundRevisionKey(kind)] = (prefs[uiSoundRevisionKey(kind)] ?: 0) + 1
            }
        }
    }

    private fun readUiSoundSettings(prefs: Preferences): UiSoundSettings {
        fun read(kind: UiSoundKind) = UiSoundSetting(
            enabled = prefs[uiSoundEnabledKey(kind)] ?: false,
            volume = (prefs[uiSoundVolumeKey(kind)] ?: UiSoundSettings.DEFAULT_VOLUME)
                .coerceIn(UiSoundSettings.MIN_VOLUME, UiSoundSettings.MAX_VOLUME),
            custom = prefs[uiSoundCustomKey(kind)] ?: false,
            customName = prefs[uiSoundCustomNameKey(kind)]?.takeIf(String::isNotBlank),
            preset = UiSoundPresets.sanitizeId(kind, prefs[uiSoundPresetKey(kind)]),
            revision = (prefs[uiSoundRevisionKey(kind)] ?: 0).coerceAtLeast(0)
        )
        return UiSoundSettings(
            music = read(UiSoundKind.BACKGROUND_MUSIC),
            click = read(UiSoundKind.BUTTON_CLICK),
            menu = read(UiSoundKind.GAME_MENU)
        )
    }

    private fun encodeUiSounds(settings: UiSoundSettings): JSONObject = JSONObject().apply {
        UiSoundKind.entries.forEach { kind ->
            val setting = settings[kind]
            put(kind.id, JSONObject().apply {
                put("enabled", setting.enabled)
                put("volume", setting.volume)
                put("custom", setting.custom)
                put("customName", setting.customName)
                put("preset", setting.preset)
            })
        }
    }

    private fun importUiSounds(prefs: MutablePreferences, json: JSONObject?) {
        UiSoundKind.entries.forEach { kind ->
            val entry = json?.optJSONObject(kind.id)
            prefs[uiSoundEnabledKey(kind)] = entry?.optBoolean("enabled", false) ?: false
            prefs[uiSoundVolumeKey(kind)] = (entry?.optInt("volume", UiSoundSettings.DEFAULT_VOLUME)
                ?: UiSoundSettings.DEFAULT_VOLUME)
                .coerceIn(UiSoundSettings.MIN_VOLUME, UiSoundSettings.MAX_VOLUME)
            val importedName = entry?.optString("customName")?.trim()?.takeIf(String::isNotEmpty)
            if (importedName != null) prefs[uiSoundCustomNameKey(kind)] = importedName else prefs.remove(uiSoundCustomNameKey(kind))
            // Backups made before presets existed have no "preset" field: fall back to the default.
            prefs[uiSoundPresetKey(kind)] = UiSoundPresets.sanitizeId(kind, entry?.takeIf { it.has("preset") }?.optString("preset"))
            val importedCustom = entry?.optBoolean("custom", importedName != null) ?: false
            if (importedCustom) prefs[uiSoundCustomKey(kind)] = true else prefs.remove(uiSoundCustomKey(kind))
            prefs[uiSoundRevisionKey(kind)] = (prefs[uiSoundRevisionKey(kind)] ?: 0) + 1
        }
    }
    suspend fun setAppFontScale(scale: Float) {
        context.dataStore.edit { it[APP_FONT_SCALE] = scale.coerceIn(MIN_APP_FONT_SCALE, MAX_APP_FONT_SCALE) }
    }

    suspend fun setInterfaceScale(scale: Float) {
        context.dataStore.edit { it[INTERFACE_SCALE] = safeInterfaceScale(scale) }
    }

    private fun readInterfaceScale(prefs: Preferences): Float = safeInterfaceScale(prefs[INTERFACE_SCALE] ?: DEFAULT_INTERFACE_SCALE)

    /** In whole percent, so that 100% is exactly 1. */
    private fun safeInterfaceScale(scale: Float): Float =
        (scale.coerceIn(MIN_INTERFACE_SCALE, MAX_INTERFACE_SCALE) * 100).roundToInt() / 100f

    /** A copy of [interfaceScale] for the moment an activity starts, when nothing may wait for the settings file. */
    fun getInterfaceScaleSync(): Float = safeInterfaceScale(localePrefs.getFloat("interface_scale", DEFAULT_INTERFACE_SCALE))

    fun rememberInterfaceScale(scale: Float) {
        if (scale != getInterfaceScaleSync()) localePrefs.edit().putFloat("interface_scale", scale).apply()
    }

    suspend fun setAnimationSpeeds(speeds: AnimationSpeeds) {
        context.dataStore.edit { it[ANIMATION_SPEEDS] = speeds.encode() }
    }

    /** A copy of [animationSpeeds] for the start of the app: its first screen already moves at the chosen speed. */
    fun getAnimationSpeedsSync(): AnimationSpeeds = AnimationSpeeds.decode(localePrefs.getString("animation_speeds", null))

    fun rememberAnimationSpeeds(speeds: AnimationSpeeds) {
        if (speeds != getAnimationSpeedsSync()) localePrefs.edit().putString("animation_speeds", speeds.encode()).apply()
    }

    suspend fun setHomeGridScale(scale: Float) {
        context.dataStore.edit { it[HOME_GRID_SCALE] = scale.coerceIn(MIN_HOME_GRID_SCALE, MAX_HOME_GRID_SCALE) }
    }

    suspend fun setHomeBackgroundType(type: HomeBackgroundType) {
        context.dataStore.edit { prefs ->
            prefs[HOME_BACKGROUND_TYPE] = type.preferenceValue
            // A separate revision makes replacing a file with the same type/path observable.
            prefs[HOME_BACKGROUND_REVISION] = (prefs[HOME_BACKGROUND_REVISION] ?: 0) + 1
        }
    }

    suspend fun setHomeBackgroundPreset(preset: HomeBackgroundPreset) {
        context.dataStore.edit { prefs ->
            prefs[HOME_BACKGROUND_PRESET] = preset.preferenceValue
            prefs[HOME_BACKGROUND_TYPE] = HomeBackgroundType.BUILT_IN.preferenceValue
            prefs[HOME_BACKGROUND_REVISION] = (prefs[HOME_BACKGROUND_REVISION] ?: 0) + 1
        }
    }

    suspend fun setHomeBackgroundDim(dim: Int) {
        context.dataStore.edit { it[HOME_BACKGROUND_DIM] = dim.coerceIn(0, 85) }
    }

    /** Selects the installed custom image as Home background and sets its dim in one write. */
    suspend fun applyStoreWallpaper(dim: Int) {
        context.dataStore.edit { prefs ->
            prefs[HOME_BACKGROUND_TYPE] = HomeBackgroundType.IMAGE.preferenceValue
            prefs[HOME_BACKGROUND_REVISION] = (prefs[HOME_BACKGROUND_REVISION] ?: 0) + 1
            prefs[HOME_BACKGROUND_DIM] = dim.coerceIn(0, 85)
        }
    }

    suspend fun setEmulationSideArtwork(artwork: EmulationSideArtwork) {
        context.dataStore.edit { prefs ->
            prefs[EMULATION_SIDE_ARTWORK] = artwork.preferenceValue
            prefs[EMULATION_SIDE_ARTWORK_REVISION] =
                (prefs[EMULATION_SIDE_ARTWORK_REVISION] ?: 0) + 1
        }
    }

    suspend fun setEmulationSideArtworkDim(dim: Int) {
        context.dataStore.edit { it[EMULATION_SIDE_ARTWORK_DIM] = dim.coerceIn(0, 85) }
    }

    suspend fun setLocalMultiplayerMode(mode: Int) {
        context.dataStore.edit { it[LOCAL_MULTIPLAYER_MODE] = normalizeLocalMultiplayerMode(mode) }
    }

    private fun normalizeLocalMultiplayerMode(mode: Int?): Int = when (mode) {
        LOCAL_MULTIPLAYER_SIDE_BY_SIDE,
        LOCAL_MULTIPLAYER_STACKED,
        LOCAL_MULTIPLAYER_HORIZONTAL_CROP,
        LOCAL_MULTIPLAYER_HORIZONTAL_CROP_SWAPPED -> mode
        else -> LOCAL_MULTIPLAYER_OFF
    }

    suspend fun notifyCoverCacheCleared() {
        context.dataStore.edit { prefs ->
            prefs[COVER_CACHE_REVISION] = (prefs[COVER_CACHE_REVISION] ?: 0) + 1
        }
    }

    suspend fun notifyCustomCoversReset() {
        context.dataStore.edit { prefs ->
            prefs[CUSTOM_COVERS_REVISION] = (prefs[CUSTOM_COVERS_REVISION] ?: 0) + 1
        }
    }

    suspend fun setTouchControlVisualStyle(style: TouchControlVisualStyle) {
        context.dataStore.edit { it[TOUCH_CONTROL_VISUAL_STYLE] = style.preferenceValue }
    }

    suspend fun setTouchControlPressEffect(effect: TouchControlPressEffect) {
        context.dataStore.edit { it[TOUCH_CONTROL_PRESS_EFFECT] = effect.preferenceValue }
    }

    suspend fun setGameMenuLayoutStyle(style: GameMenuLayoutStyle) {
        context.dataStore.edit { it[GAME_MENU_LAYOUT_STYLE] = style.preferenceValue }
    }

    suspend fun setDrawerVisualStyle(style: DrawerVisualStyle) {
        context.dataStore.edit { it[DRAWER_VISUAL_STYLE] = style.preferenceValue }
    }

    suspend fun setHiddenDrawerItems(hidden: Set<DrawerItemId>) {
        val normalized = hidden.filterNot(DrawerItemId::required).toSet()
        context.dataStore.edit {
            it[HIDDEN_DRAWER_ITEMS] = normalized.joinToString(",") { item -> item.name }
        }
    }

    suspend fun setDrawerItemOrder(order: List<DrawerItemId>) {
        context.dataStore.edit { it[DRAWER_ITEM_ORDER] = order.joinToString(",") { item -> item.name } }
    }

    suspend fun setGameMenuTabOrder(order: List<GameMenuTabId>) {
        val normalized = (order + DefaultGameMenuTabOrder).distinct()
        context.dataStore.edit { it[GAME_MENU_TAB_ORDER] = normalized.joinToString(",") { tab -> tab.name } }
    }

    suspend fun setHiddenGameMenuTabs(hidden: Set<GameMenuTabId>) {
        val normalized = hidden.filterNot { it == GameMenuTabId.SESSION }.toSet()
        context.dataStore.edit { it[HIDDEN_GAME_MENU_TABS] = normalized.joinToString(",") { tab -> tab.name } }
    }

    suspend fun setGameMenuSectionOrder(order: List<GameMenuSectionId>) {
        val normalized = sanitizeGameMenuSectionOrder(order.joinToString(",") { it.name })
        context.dataStore.edit {
            it[GAME_MENU_SECTION_ORDER] = normalized.joinToString(",") { section -> section.name }
        }
    }

    suspend fun setHiddenGameMenuSections(hidden: Set<GameMenuSectionId>) {
        context.dataStore.edit {
            it[HIDDEN_GAME_MENU_SECTIONS] = hidden.joinToString(",") { section -> section.name }
        }
    }


    val proUnlocked: Flow<Boolean> = context.dataStore.data
        .map { prefs -> prefs[PRO_UNLOCKED] ?: false }
        .distinctUntilChanged()

    fun getProUnlockedSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { prefs -> prefs[PRO_UNLOCKED] ?: false }.first()
        }
    }

    /** Last Play Age Signals result. Local only: not part of backup/cloud export. */
    suspend fun getAgeSignals(): com.sbro.emucorex.core.AgeSignalsSnapshot {
        val prefs = context.dataStore.data.first()
        return com.sbro.emucorex.core.AgeSignalsSnapshot(
            ageLower = prefs[AGE_LOWER],
            ageUpper = prefs[AGE_UPPER],
            significantChangeStatus = prefs[AGE_CHANGE_STATUS],
            installId = prefs[AGE_INSTALL_ID],
            ageRangeSource = prefs[AGE_SOURCE],
            timestampMs = prefs[AGE_TIMESTAMP] ?: 0L
        )
    }

    suspend fun setAgeSignals(snapshot: com.sbro.emucorex.core.AgeSignalsSnapshot) {
        context.dataStore.edit { prefs ->
            fun MutablePreferences.putOrRemove(key: Preferences.Key<Int>, value: Int?) {
                if (value != null) this[key] = value else remove(key)
            }
            prefs.putOrRemove(AGE_LOWER, snapshot.ageLower)
            prefs.putOrRemove(AGE_UPPER, snapshot.ageUpper)
            prefs.putOrRemove(AGE_CHANGE_STATUS, snapshot.significantChangeStatus)
            prefs.putOrRemove(AGE_SOURCE, snapshot.ageRangeSource)
            val installId = snapshot.installId
            if (installId != null) prefs[AGE_INSTALL_ID] = installId else prefs.remove(AGE_INSTALL_ID)
            prefs[AGE_TIMESTAMP] = snapshot.timestampMs
        }
    }

    val welcomeDialogShown: Flow<Boolean> = context.dataStore.data
        .map { prefs -> prefs[WELCOME_DIALOG_SHOWN] ?: false }
        .distinctUntilChanged()

    val hardwareWarningShown: Flow<Boolean> = context.dataStore.data
        .map { prefs -> prefs[HARDWARE_WARNING_SHOWN] ?: false }
        .distinctUntilChanged()

    val mediatekSettingsNoticeShown: Flow<Boolean> = context.dataStore.data
        .map { prefs -> prefs[MEDIATEK_SETTINGS_NOTICE_SHOWN] ?: false }
        .distinctUntilChanged()

    suspend fun setProUnlocked(unlocked: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[PRO_UNLOCKED] = unlocked
            if (!unlocked && prefs[THEME_MODE] in setOf(3, 4)) {
                prefs[THEME_MODE] = 0
            }
            if (!unlocked && prefs[THEME_MODE] == 6 && prefs[THEME_PACKAGE_REQUIRES_PRO] == true) {
                prefs[THEME_MODE] = 0
            }
        }
    }

    val inAppReviewLastAttemptAtMs: Flow<Long> = context.dataStore.data
        .map { prefs -> prefs[IN_APP_REVIEW_LAST_ATTEMPT_AT_MS] ?: 0L }
        .distinctUntilChanged()

    val proReminderLastShownAtMs: Flow<Long> = context.dataStore.data
        .map { prefs -> prefs[PRO_REMINDER_LAST_SHOWN_AT_MS] ?: 0L }
        .distinctUntilChanged()

    val proReminderDismissStreak: Flow<Int> = context.dataStore.data
        .map { prefs -> prefs[PRO_REMINDER_DISMISS_STREAK] ?: 0 }
        .distinctUntilChanged()

    suspend fun markProReminderShown(nowMs: Long) {
        context.dataStore.edit { prefs -> prefs[PRO_REMINDER_LAST_SHOWN_AT_MS] = nowMs }
    }

    suspend fun setProReminderDismissStreak(streak: Int) {
        context.dataStore.edit { prefs -> prefs[PRO_REMINDER_DISMISS_STREAK] = streak }
    }

    fun proPromoHiddenUntil(id: String): Flow<Long> = context.dataStore.data
        .map { prefs -> prefs[proPromoHiddenUntilKey(id)] ?: 0L }
        .distinctUntilChanged()

    suspend fun hideProPromo(id: String, untilMs: Long) {
        context.dataStore.edit { prefs -> prefs[proPromoHiddenUntilKey(id)] = untilMs }
    }

    /** Counts one more X on promo card [id] and returns the new consecutive-dismissal streak. */
    suspend fun incrementProPromoDismissStreak(id: String): Int {
        var streak = 0
        context.dataStore.edit { prefs ->
            streak = (prefs[proPromoDismissStreakKey(id)] ?: 0) + 1
            prefs[proPromoDismissStreakKey(id)] = streak
        }
        return streak
    }

    suspend fun proPromoDismissStreak(id: String): Int =
        context.dataStore.data.first()[proPromoDismissStreakKey(id)] ?: 0

    suspend fun resetProPromoDismissStreak(id: String) {
        context.dataStore.edit { prefs -> prefs.remove(proPromoDismissStreakKey(id)) }
    }

    suspend fun setWelcomeDialogShown(shown: Boolean) {
        context.dataStore.edit { prefs -> prefs[WELCOME_DIALOG_SHOWN] = shown }
    }

    suspend fun setHardwareWarningShown(shown: Boolean) {
        context.dataStore.edit { prefs -> prefs[HARDWARE_WARNING_SHOWN] = shown }
    }

    val lastCoreBinaryFingerprint: Flow<String?> = context.dataStore.data
        .map { prefs -> prefs[LAST_CORE_BINARY_FINGERPRINT] }
        .distinctUntilChanged()

    suspend fun setLastCoreBinaryFingerprint(fingerprint: String?) {
        context.dataStore.edit { prefs ->
            if (fingerprint.isNullOrBlank()) {
                prefs.remove(LAST_CORE_BINARY_FINGERPRINT)
            } else {
                prefs[LAST_CORE_BINARY_FINGERPRINT] = fingerprint
            }
        }
    }

    suspend fun markMediatekSettingsNoticeShown() {
        context.dataStore.edit { prefs -> prefs[MEDIATEK_SETTINGS_NOTICE_SHOWN] = true }
    }

    suspend fun recordInAppReviewSession(activePlayTimeMs: Long) {
        context.dataStore.edit { prefs ->
            val updated = InAppReviewPolicy.recordSession(
                progress = prefs.inAppReviewProgress(),
                activePlayTimeMs = activePlayTimeMs
            )
            prefs[IN_APP_REVIEW_QUALIFYING_SESSION_COUNT] = updated.qualifyingSessionCount
            prefs[IN_APP_REVIEW_TOTAL_ACTIVE_PLAY_TIME_MS] = updated.totalActivePlayTimeMs
        }
    }

    suspend fun claimInAppReviewAttempt(nowMs: Long = System.currentTimeMillis()): Long? {
        val claimedAtMs = nowMs.coerceAtLeast(1L)
        var claimed = false
        context.dataStore.edit { prefs ->
            if (!InAppReviewPolicy.canAttempt(prefs.inAppReviewProgress(), claimedAtMs)) return@edit
            prefs[IN_APP_REVIEW_LAST_ATTEMPT_AT_MS] = claimedAtMs
            claimed = true
        }
        return claimedAtMs.takeIf { claimed }
    }

    suspend fun releaseInAppReviewAttempt(claimedAtMs: Long) {
        context.dataStore.edit { prefs ->
            if (prefs[IN_APP_REVIEW_LAST_ATTEMPT_AT_MS] == claimedAtMs &&
                prefs[IN_APP_REVIEW_REQUESTED] != true
            ) {
                prefs.remove(IN_APP_REVIEW_LAST_ATTEMPT_AT_MS)
            }
        }
    }

    suspend fun markInAppReviewRequested(claimedAtMs: Long) {
        context.dataStore.edit { prefs ->
            if (prefs[IN_APP_REVIEW_LAST_ATTEMPT_AT_MS] == claimedAtMs) {
                prefs[IN_APP_REVIEW_REQUESTED] = true
            }
        }
    }

    private fun Preferences.inAppReviewProgress(): InAppReviewProgress = InAppReviewProgress(
        qualifyingSessionCount = this[IN_APP_REVIEW_QUALIFYING_SESSION_COUNT] ?: 0,
        totalActivePlayTimeMs = this[IN_APP_REVIEW_TOTAL_ACTIVE_PLAY_TIME_MS] ?: 0L,
        reviewRequested = this[IN_APP_REVIEW_REQUESTED] ?: false,
        lastAttemptAtMs = this[IN_APP_REVIEW_LAST_ATTEMPT_AT_MS] ?: 0L
    )

    val renderer: Flow<Int> = context.dataStore.data.map { prefs ->
        normalizeRendererPreference(prefs[RENDERER])
    }.distinctUntilChanged()

    /**
     * The profile the user effectively runs, derived from the current global values
     * (EE cycle rate/skip, FPU add/sub correction, upscale). [PerformanceProfiles.CUSTOM] when
     * the values match no preset. The stored id is never trusted for display.
     */
    val performanceProfile: Flow<Int> = context.dataStore.data.map { prefs ->
        resolveEffectiveProfile(prefs)
    }.distinctUntilChanged()

    val fpuCorrectAddSub: Flow<Boolean> = context.dataStore.data.map { prefs ->
        readFpuCorrectAddSub(prefs)
    }.distinctUntilChanged()

    suspend fun setFpuCorrectAddSub(value: Boolean) {
        context.dataStore.edit { it[FPU_CORRECT_ADD_SUB] = value }
    }

    val gpuDriverType: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[GPU_DRIVER_TYPE] ?: 0
    }.distinctUntilChanged()

    val customDriverPath: Flow<String?> = context.dataStore.data.map { prefs ->
        prefs[CUSTOM_DRIVER_PATH]
    }.distinctUntilChanged()

    suspend fun setRenderer(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[RENDERER] = normalizeRendererPreference(value)
        }
    }

    suspend fun setShaderChain(enabled: Boolean, preset: String) {
        context.dataStore.edit { prefs ->
            prefs[SHADER_CHAIN_ENABLED] = enabled
            prefs[SHADER_CHAIN_PRESET] = preset
        }
    }

    suspend fun setPerformanceProfile(value: Int) {
        val normalized = PerformanceProfiles.normalize(value)
        val config = PerformanceProfiles.configFor(normalized)
        context.dataStore.edit {
            it[PERFORMANCE_PROFILE] = normalized
            // A profile is a full preset: all of its values must win over earlier manual values,
            // otherwise switching to Fast would keep the old EE cycle settings. Everything is
            // written in this single edit so readers never observe a half-applied preset.
            it[EE_CYCLE_RATE] = config.eeCycleRate
            it[EE_CYCLE_SKIP] = config.eeCycleSkip
            it[FPU_CORRECT_ADD_SUB] = config.fpuCorrectAddSub
            // Only ULTRA owns the upscale multiplier. SAFE/FAST deliberately leave it untouched,
            // so switching ULTRA -> SAFE/FAST keeps the user's 1x instead of guessing a new value.
            // Per-game overrides live elsewhere and are never touched by presets.
            config.forcedUpscale?.let { forced -> it[UPSCALE] = normalizeUpscale(forced) }
        }
    }

    private fun normalizeRendererPreference(value: Int?): Int {
        return RendererDefaults.normalizeAndroidRenderer(value ?: RendererDefaults.AUTO)
    }

    private fun resolvePerformanceProfile(prefs: Preferences): Int {
        return PerformanceProfiles.normalize(prefs[PERFORMANCE_PROFILE] ?: PerformanceProfiles.SAFE)
    }

    private fun resolvePerformanceProfileConfig(prefs: Preferences) =
        PerformanceProfiles.configFor(resolvePerformanceProfile(prefs))

    /** Stored value, else derived from the stored profile id (migration for existing installs). */
    private fun readFpuCorrectAddSub(prefs: Preferences): Boolean =
        prefs[FPU_CORRECT_ADD_SUB] ?: resolvePerformanceProfileConfig(prefs).fpuCorrectAddSub

    private fun resolveEffectiveProfile(prefs: Preferences): Int {
        val config = resolvePerformanceProfileConfig(prefs)
        return PerformanceProfiles.detect(
            eeCycleRate = prefs[EE_CYCLE_RATE] ?: config.eeCycleRate,
            eeCycleSkip = prefs[EE_CYCLE_SKIP] ?: config.eeCycleSkip,
            fpuCorrectAddSub = readFpuCorrectAddSub(prefs),
            upscaleMultiplier = readUpscale(prefs)
        )
    }

    private fun resolveGpuHardwareProfile(): Int {
        return GpuHardwareProfiles.detectHardwareProfile()
    }

    suspend fun setGpuDriverType(value: Int) {
        context.dataStore.edit { it[GPU_DRIVER_TYPE] = value }
    }

    suspend fun setCustomDriverPath(path: String?) {
        context.dataStore.edit { prefs ->
            if (path == null) prefs.remove(CUSTOM_DRIVER_PATH)
            else prefs[CUSTOM_DRIVER_PATH] = path
        }
    }

    val frameLimitEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        if (prefs[ACHIEVEMENTS_HARDCORE] == true) true else prefs[FRAME_LIMIT_ENABLED] ?: true
    }.distinctUntilChanged()

    val audioVolume: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceVolume(prefs[AUDIO_VOLUME] ?: AudioDefaults.VOLUME_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setAudioVolume(value: Int) {
        context.dataStore.edit { it[AUDIO_VOLUME] = AudioDefaults.coerceVolume(value) }
    }

    val audioFastForwardVolume: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceVolume(prefs[AUDIO_FAST_FORWARD_VOLUME] ?: AudioDefaults.VOLUME_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setAudioFastForwardVolume(value: Int) {
        context.dataStore.edit { it[AUDIO_FAST_FORWARD_VOLUME] = AudioDefaults.coerceVolume(value) }
    }

    val audioMuted: Flow<Boolean> = context.dataStore.data.map { prefs -> prefs[AUDIO_MUTED] ?: false }
        .distinctUntilChanged()

    suspend fun setAudioMuted(muted: Boolean) {
        context.dataStore.edit { it[AUDIO_MUTED] = muted }
    }

    val audioInterpolation: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceInterpolation(prefs[AUDIO_INTERPOLATION] ?: AudioDefaults.INTERPOLATION_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setAudioInterpolation(value: Int) {
        context.dataStore.edit { it[AUDIO_INTERPOLATION] = AudioDefaults.coerceInterpolation(value) }
    }

    val audioSyncMode: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceSyncMode(prefs[AUDIO_SYNC_MODE] ?: AudioDefaults.SYNC_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setAudioSyncMode(value: Int) {
        context.dataStore.edit { it[AUDIO_SYNC_MODE] = AudioDefaults.coerceSyncMode(value) }
    }

    val audioLightweightSpu2: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[AUDIO_LIGHTWEIGHT_SPU2] ?: AudioDefaults.LIGHTWEIGHT_SPU2_DEFAULT
    }.distinctUntilChanged()

    suspend fun setAudioLightweightSpu2(enabled: Boolean) {
        context.dataStore.edit { it[AUDIO_LIGHTWEIGHT_SPU2] = enabled }
    }

    val audioBackend: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceBackend(prefs[AUDIO_BACKEND] ?: AudioDefaults.BACKEND_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setAudioBackend(value: Int) {
        context.dataStore.edit { it[AUDIO_BACKEND] = AudioDefaults.coerceBackend(value) }
    }

    val audioBufferMs: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceBufferMs(prefs[AUDIO_BUFFER_MS] ?: AudioDefaults.BUFFER_MS_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setAudioBufferMs(value: Int) {
        context.dataStore.edit { it[AUDIO_BUFFER_MS] = AudioDefaults.coerceBufferMs(value) }
    }

    val audioOutputLatencyMs: Flow<Int> = context.dataStore.data.map { prefs ->
        AudioDefaults.coerceOutputLatencyMs(
            prefs[AUDIO_OUTPUT_LATENCY_MS] ?: AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setAudioOutputLatencyMs(value: Int) {
        context.dataStore.edit { it[AUDIO_OUTPUT_LATENCY_MS] = AudioDefaults.coerceOutputLatencyMs(value) }
    }

    val audioMinimalOutputLatency: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[AUDIO_MINIMAL_OUTPUT_LATENCY] ?: AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT
    }.distinctUntilChanged()

    suspend fun setAudioMinimalOutputLatency(enabled: Boolean) {
        context.dataStore.edit { it[AUDIO_MINIMAL_OUTPUT_LATENCY] = enabled }
    }

    suspend fun setFrameLimitEnabled(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[FRAME_LIMIT_ENABLED] = if (prefs[ACHIEVEMENTS_HARDCORE] == true) true else enabled
        }
    }

    val vSyncEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[VSYNC_ENABLED] ?: false
    }.distinctUntilChanged()

    suspend fun setVSyncEnabled(enabled: Boolean) {
        context.dataStore.edit { it[VSYNC_ENABLED] = enabled }
    }

    val fastForwardSpeed: Flow<Float> = context.dataStore.data.map { prefs ->
        sanitizeFastForwardSpeed(prefs[FAST_FORWARD_SPEED])
    }.distinctUntilChanged()

    suspend fun setFastForwardSpeed(value: Float) {
        context.dataStore.edit { it[FAST_FORWARD_SPEED] = sanitizeFastForwardSpeed(value) }
    }

    val targetFps: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[TARGET_FPS] ?: 0
    }.distinctUntilChanged()

    suspend fun setTargetFps(value: Int) {
        context.dataStore.edit { it[TARGET_FPS] = if (value <= 0) 0 else value.coerceIn(20, 120) }
    }

    val ntscFramerate: Flow<Float> = context.dataStore.data.map { prefs ->
        sanitizeRegionFramerate(prefs[NTSC_FRAMERATE], DEFAULT_NTSC_FRAMERATE)
    }.distinctUntilChanged()

    suspend fun setNtscFramerate(value: Float) {
        context.dataStore.edit { it[NTSC_FRAMERATE] = sanitizeRegionFramerate(value, DEFAULT_NTSC_FRAMERATE) }
    }

    val palFramerate: Flow<Float> = context.dataStore.data.map { prefs ->
        sanitizeRegionFramerate(prefs[PAL_FRAMERATE], DEFAULT_PAL_FRAMERATE)
    }.distinctUntilChanged()

    suspend fun setPalFramerate(value: Float) {
        context.dataStore.edit { it[PAL_FRAMERATE] = sanitizeRegionFramerate(value, DEFAULT_PAL_FRAMERATE) }
    }

    val autoSaveEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[AUTO_SAVE_ENABLED] ?: false
    }.distinctUntilChanged()

    suspend fun setAutoSaveEnabled(enabled: Boolean) {
        context.dataStore.edit { it[AUTO_SAVE_ENABLED] = enabled }
    }

    val autoSaveIntervalMinutes: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[AUTO_SAVE_INTERVAL_MINUTES] ?: 1).coerceIn(1, 999)
    }.distinctUntilChanged()

    suspend fun setAutoSaveIntervalMinutes(value: Int) {
        context.dataStore.edit { it[AUTO_SAVE_INTERVAL_MINUTES] = value.coerceIn(1, 999) }
    }

    val skipDuplicateFrames: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[SKIP_DUPLICATE_FRAMES] ?: true
    }.distinctUntilChanged()

    suspend fun setSkipDuplicateFrames(enabled: Boolean) {
        context.dataStore.edit { it[SKIP_DUPLICATE_FRAMES] = enabled }
    }

    val lowLatencyMode: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[LOW_LATENCY_MODE] ?: false
    }.distinctUntilChanged()

    suspend fun setLowLatencyMode(enabled: Boolean) {
        context.dataStore.edit { it[LOW_LATENCY_MODE] = enabled }
    }

    val displayResolution: Flow<Int> = context.dataStore.data.map { prefs ->
        DisplayResolution.coerce(prefs[DISPLAY_RESOLUTION] ?: DisplayResolution.SCREEN)
    }.distinctUntilChanged()

    suspend fun setDisplayResolution(value: Int) {
        context.dataStore.edit { it[DISPLAY_RESOLUTION] = DisplayResolution.coerce(value) }
    }

    suspend fun resetAllSettings() {
        context.dataStore.edit { prefs ->
            // Setup (BIOS, game folders, finished onboarding) and one-time notices or counters are not
            // user settings: keep them, so a reset restores defaults without sending the user back
            // through onboarding or showing acknowledged notices again.
            val kept = prefs.asMap().filterKeys(::survivesSettingsReset)
            prefs.clear()
            kept.forEach { (key, value) ->
                @Suppress("UNCHECKED_CAST")
                prefs[key as Preferences.Key<Any>] = value
            }
        }
        localePrefs.edit().remove("language_tag").apply()
    }

    suspend fun cleanupLegacyClampingPreferencesIfNeeded() {
        context.dataStore.edit { prefs ->
            // One-time: stored overlay masks predate the Driver line; show it wherever GPU is shown.
            if (prefs[FPS_OVERLAY_DRIVER_MIGRATED] != true) {
                prefs[FPS_OVERLAY_METRICS]?.let { stored ->
                    if (stored and PerformanceOverlayMetrics.HOST_GPU != 0) {
                        prefs[FPS_OVERLAY_METRICS] = stored or PerformanceOverlayMetrics.DRIVER
                    }
                }
                prefs[FPS_OVERLAY_DRIVER_MIGRATED] = true
            }
        }
        context.dataStore.edit { prefs ->
            val legacyMappings = listOf(
                booleanPreferencesKey("enable_ee_clamping") to EE_FPU_CLAMPING_MODE,
                booleanPreferencesKey("enable_vu0_clamping") to VU0_CLAMPING_MODE,
                booleanPreferencesKey("enable_vu1_clamping") to VU1_CLAMPING_MODE
            )
            legacyMappings.forEach { (legacyKey, destinationKey) ->
                if (prefs[legacyKey] == false && prefs[destinationKey] == null) {
                    prefs[destinationKey] = CLAMPING_NONE
                }
                prefs.remove(legacyKey)
            }
            LEGACY_CLAMPING_PREF_KEYS.forEach(prefs::remove)
        }
    }

    val memoryCardSlot1: Flow<String?> = context.dataStore.data.map { prefs -> prefs[MEMORY_CARD_SLOT1] }
        .distinctUntilChanged()
    val memoryCardSlot2: Flow<String?> = context.dataStore.data.map { prefs -> prefs[MEMORY_CARD_SLOT2] }
        .distinctUntilChanged()

    suspend fun setMemoryCardAssignments(slot1: String?, slot2: String?) {
        context.dataStore.edit { prefs ->
            slot1?.let { prefs[MEMORY_CARD_SLOT1] = it } ?: prefs.remove(MEMORY_CARD_SLOT1)
            slot2?.let { prefs[MEMORY_CARD_SLOT2] = it } ?: prefs.remove(MEMORY_CARD_SLOT2)
        }
    }

    val upscaleMultiplier: Flow<Float> = context.dataStore.data.map { prefs ->
        readUpscale(prefs)
    }.distinctUntilChanged()

    suspend fun setUpscaleMultiplier(value: Float) {
        context.dataStore.edit { it[UPSCALE] = normalizeUpscale(value) }
    }

    // BIOS Path
    val biosPath: Flow<String?> = context.dataStore.data.map { prefs ->
        prefs[BIOS_PATH]
    }.distinctUntilChanged()

    suspend fun setBiosPath(path: String) {
        context.dataStore.edit { prefs ->
            // A chosen image belongs to the old folder; a new folder starts on the automatic choice.
            if (prefs[BIOS_PATH] != path) prefs.remove(BIOS_FILE_NAME)
            prefs[BIOS_PATH] = path
        }
    }

    val biosFileName: Flow<String?> = context.dataStore.data.map { prefs -> prefs[BIOS_FILE_NAME] }
        .distinctUntilChanged()

    /** [name] is a file name inside the BIOS folder; null returns to the automatic choice. */
    suspend fun setBiosFileName(name: String?) {
        context.dataStore.edit { prefs ->
            val safe = name?.trim()?.takeIf { it.isNotEmpty() && '/' !in it && '\\' !in it }
            if (safe == null) prefs.remove(BIOS_FILE_NAME) else prefs[BIOS_FILE_NAME] = safe
        }
    }

    // Game Path
    val gamePaths: Flow<List<String>> = context.dataStore.data.map(::readGamePaths)
        .distinctUntilChanged()

    val gamePath: Flow<String?> = gamePaths.map { it.firstOrNull() }.distinctUntilChanged()

    suspend fun setGamePath(path: String) {
        setGamePaths(listOf(path))
    }

    suspend fun setGamePaths(paths: List<String>) {
        val normalized = paths.map(String::trim).filter(String::isNotBlank).distinct()
        context.dataStore.edit { prefs ->
            if (normalized.isEmpty()) {
                prefs.remove(GAME_PATHS)
                prefs.remove(GAME_PATH)
            } else {
                prefs[GAME_PATHS] = JSONArray(normalized).toString()
                prefs[GAME_PATH] = normalized.first()
            }
        }
    }

    suspend fun addGamePath(path: String) {
        val normalized = path.trim()
        if (normalized.isBlank()) return
        context.dataStore.edit { prefs ->
            val paths = (readGamePaths(prefs) + normalized).distinct()
            prefs[GAME_PATHS] = JSONArray(paths).toString()
            prefs[GAME_PATH] = paths.first()
        }
    }

    suspend fun removeGamePath(path: String) {
        context.dataStore.edit { prefs ->
            val paths = readGamePaths(prefs).filterNot { it == path }
            if (paths.isEmpty()) {
                prefs.remove(GAME_PATHS)
                prefs.remove(GAME_PATH)
            } else {
                prefs[GAME_PATHS] = JSONArray(paths).toString()
                prefs[GAME_PATH] = paths.first()
            }
        }
    }

    private fun readGamePaths(prefs: Preferences): List<String> {
        val stored = prefs[GAME_PATHS]
        val paths = stored?.let { encoded ->
            runCatching {
                val array = JSONArray(encoded)
                buildList {
                    for (index in 0 until array.length()) {
                        array.optString(index).trim().takeIf(String::isNotBlank)?.let(::add)
                    }
                }
            }.getOrNull()
        }.orEmpty()
        return (paths.ifEmpty { listOfNotNull(prefs[GAME_PATH]?.trim()?.takeIf(String::isNotBlank)) }).distinct()
    }

    val emulatorDataPath: Flow<String?> = context.dataStore.data.map { prefs ->
        prefs[EMULATOR_DATA_PATH]
    }.distinctUntilChanged()

    suspend fun setEmulatorDataPath(path: String?) {
        context.dataStore.edit { prefs ->
            path?.takeIf { it.isNotBlank() }?.let {
                prefs[EMULATOR_DATA_PATH] = it
            } ?: prefs.remove(EMULATOR_DATA_PATH)
        }
    }

    fun getEmulatorDataPathSync(): String? {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[EMULATOR_DATA_PATH] }.first()
        }
    }

    val coverDownloadBaseUrl: Flow<String?> = context.dataStore.data.map { prefs ->
        prefs[COVER_DOWNLOAD_BASE_URL]
    }.distinctUntilChanged()

    suspend fun setCoverDownloadBaseUrl(url: String?) {
        context.dataStore.edit { prefs ->
            if (url.isNullOrBlank()) {
                prefs.remove(COVER_DOWNLOAD_BASE_URL)
            } else {
                prefs[COVER_DOWNLOAD_BASE_URL] = url.trim().trimEnd('/')
            }
        }
    }

    fun getCoverDownloadBaseUrlSync(): String? {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[COVER_DOWNLOAD_BASE_URL] }.first()
        }
    }

    val arcadeCoverDownloadBaseUrl: Flow<String?> = context.dataStore.data.map { prefs ->
        prefs[ARCADE_COVER_DOWNLOAD_BASE_URL]
    }.distinctUntilChanged()

    suspend fun setArcadeCoverDownloadBaseUrl(url: String?) {
        context.dataStore.edit { prefs ->
            if (url.isNullOrBlank()) {
                prefs.remove(ARCADE_COVER_DOWNLOAD_BASE_URL)
            } else {
                prefs[ARCADE_COVER_DOWNLOAD_BASE_URL] = url.trim().trimEnd('/')
            }
        }
    }

    fun getArcadeCoverDownloadBaseUrlSync(): String? = kotlinx.coroutines.runBlocking {
        context.dataStore.data.map { it[ARCADE_COVER_DOWNLOAD_BASE_URL] }.first()
    }

    val coverArtStyle: Flow<Int> = context.dataStore.data.map { prefs ->
        when (prefs[COVER_ART_STYLE]) {
            COVER_ART_STYLE_DISABLED -> COVER_ART_STYLE_DISABLED
            COVER_ART_STYLE_3D -> COVER_ART_STYLE_3D
            COVER_ART_STYLE_DEFAULT -> COVER_ART_STYLE_DEFAULT
            else -> COVER_ART_STYLE_3D
        }
    }.distinctUntilChanged()

    suspend fun setCoverArtStyle(style: Int) {
        context.dataStore.edit { prefs ->
            prefs[COVER_ART_STYLE] = when (style) {
                COVER_ART_STYLE_DISABLED -> COVER_ART_STYLE_DISABLED
                COVER_ART_STYLE_3D -> COVER_ART_STYLE_3D
                else -> COVER_ART_STYLE_DEFAULT
            }
        }
    }

    fun getCoverArtStyleSync(): Int {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { prefs ->
                when (prefs[COVER_ART_STYLE]) {
                    COVER_ART_STYLE_DISABLED -> COVER_ART_STYLE_DISABLED
                    COVER_ART_STYLE_3D -> COVER_ART_STYLE_3D
                    COVER_ART_STYLE_DEFAULT -> COVER_ART_STYLE_DEFAULT
                    else -> COVER_ART_STYLE_3D
                }
            }.first()
        }
    }

    val onboardingCompleted: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ONBOARDING_COMPLETED] ?: false
    }.distinctUntilChanged()

    suspend fun setOnboardingCompleted(completed: Boolean) {
        context.dataStore.edit { it[ONBOARDING_COMPLETED] = completed }
    }

    val languageTag: Flow<String?> = context.dataStore.data.map { prefs ->
        prefs[LANGUAGE_TAG]
    }.distinctUntilChanged()

    suspend fun setLanguageTag(tag: String?) {
        localePrefs.edit().putString("language_tag", tag).apply()
        context.dataStore.edit { prefs ->
            if (tag.isNullOrBlank()) {
                prefs.remove(LANGUAGE_TAG)
            } else {
                prefs[LANGUAGE_TAG] = tag
            }
        }
    }

    fun getStoredLanguageTagSync(): String? {
        return localePrefs.getString("language_tag", null)
    }

    val settingsSnapshot: Flow<SettingsSnapshot> = context.dataStore.data
        .map { prefs -> com.sbro.emucorex.core.UiTrace.section("ui.settingsSnapshot") {
            if (com.sbro.emucorex.core.UiTrace.ENABLED) com.sbro.emucorex.core.UiTrace.settingsSnapshotBuilt()
            val biosPath = prefs[BIOS_PATH]
            val performanceProfile = resolveEffectiveProfile(prefs)
            val profileConfig = resolvePerformanceProfileConfig(prefs)
            val gpuHardwareProfile = resolveGpuHardwareProfile()
            SettingsSnapshot(
                themeMode = readThemeMode(prefs),
                customTheme = readCustomThemeLibrary(prefs).activeTheme()?.config
                    ?: CustomThemeConfig.Default,
                customThemeLibrary = readCustomThemeLibrary(prefs),
                customTouchControls = CustomTouchControlLibrary.decode(
                    prefs[CUSTOM_TOUCH_CONTROLS_JSON]
                ),
                appFontChoice = AppFontChoice.fromPreference(prefs[APP_FONT_CHOICE]),
                appFontScale = (prefs[APP_FONT_SCALE] ?: DEFAULT_APP_FONT_SCALE)
                    .coerceIn(MIN_APP_FONT_SCALE, MAX_APP_FONT_SCALE),
                customFontName = prefs[CUSTOM_FONT_NAME]?.takeIf(String::isNotBlank),
                customFontRevision = (prefs[CUSTOM_FONT_REVISION] ?: 0).coerceAtLeast(0),
                uiSounds = readUiSoundSettings(prefs),
                homeGridScale = (prefs[HOME_GRID_SCALE] ?: DEFAULT_HOME_GRID_SCALE)
                    .coerceIn(MIN_HOME_GRID_SCALE, MAX_HOME_GRID_SCALE),
                homeBackgroundType = HomeBackgroundType.fromPreference(prefs[HOME_BACKGROUND_TYPE]),
                homeBackgroundPreset = HomeBackgroundPreset.fromPreference(prefs[HOME_BACKGROUND_PRESET]),
                homeBackgroundRevision = (prefs[HOME_BACKGROUND_REVISION] ?: 0).coerceAtLeast(0),
                homeBackgroundDim = (prefs[HOME_BACKGROUND_DIM] ?: DEFAULT_HOME_BACKGROUND_DIM)
                    .coerceIn(0, 85),
                emulationSideArtwork = EmulationSideArtwork.fromPreference(prefs[EMULATION_SIDE_ARTWORK]),
                emulationSideArtworkRevision = (prefs[EMULATION_SIDE_ARTWORK_REVISION] ?: 0)
                    .coerceAtLeast(0),
                emulationSideArtworkDim =
                    (prefs[EMULATION_SIDE_ARTWORK_DIM] ?: DEFAULT_EMULATION_SIDE_ARTWORK_DIM)
                        .coerceIn(0, 85),
                localMultiplayerMode = normalizeLocalMultiplayerMode(prefs[LOCAL_MULTIPLAYER_MODE]),
                touchControlVisualStyle = TouchControlVisualStyle.fromPreference(prefs[TOUCH_CONTROL_VISUAL_STYLE]),
                touchControlPressEffect = TouchControlPressEffect.fromPreference(prefs[TOUCH_CONTROL_PRESS_EFFECT]),
                gameMenuLayoutStyle = GameMenuLayoutStyle.fromPreference(prefs[GAME_MENU_LAYOUT_STYLE]),
                drawerVisualStyle = DrawerVisualStyle.fromPreference(prefs[DRAWER_VISUAL_STYLE]),
                hiddenDrawerItems = sanitizeHiddenDrawerItems(prefs[HIDDEN_DRAWER_ITEMS]),
                gameMenuTabOrder = sanitizeGameMenuTabOrder(prefs[GAME_MENU_TAB_ORDER]),
                hiddenGameMenuTabs = sanitizeHiddenGameMenuTabs(prefs[HIDDEN_GAME_MENU_TABS]),
                gameMenuSectionOrder = sanitizeGameMenuSectionOrder(prefs[GAME_MENU_SECTION_ORDER]),
                hiddenGameMenuSections = sanitizeHiddenGameMenuSections(prefs[HIDDEN_GAME_MENU_SECTIONS]),
                proUnlocked = prefs[PRO_UNLOCKED] ?: false,
                languageTag = prefs[LANGUAGE_TAG],
                tvInterfaceMode = TvInterfaceMode.fromPreference(prefs[TV_INTERFACE_MODE]),
                performanceProfile = performanceProfile,
                gpuHardwareProfile = gpuHardwareProfile,
                renderer = normalizeRendererPreference(prefs[RENDERER]),
                upscaleMultiplier = readUpscale(prefs),
                aspectRatio = normalizeAspectRatioPreference(prefs[ASPECT_RATIO]),
                displayCrop = readDisplayCrop(prefs),
                shaderChainEnabled = prefs[SHADER_CHAIN_ENABLED] ?: false,
                shaderChainPreset = prefs[SHADER_CHAIN_PRESET].orEmpty(),
                audioVolume = AudioDefaults.coerceVolume(
                    prefs[AUDIO_VOLUME] ?: AudioDefaults.VOLUME_DEFAULT
                ),
                audioFastForwardVolume = AudioDefaults.coerceVolume(
                    prefs[AUDIO_FAST_FORWARD_VOLUME] ?: AudioDefaults.VOLUME_DEFAULT
                ),
                audioMuted = prefs[AUDIO_MUTED] ?: false,
                audioInterpolation = AudioDefaults.coerceInterpolation(
                    prefs[AUDIO_INTERPOLATION] ?: AudioDefaults.INTERPOLATION_DEFAULT
                ),
                audioSyncMode = AudioDefaults.coerceSyncMode(
                    prefs[AUDIO_SYNC_MODE] ?: AudioDefaults.SYNC_DEFAULT
                ),
                audioLightweightSpu2 = prefs[AUDIO_LIGHTWEIGHT_SPU2]
                    ?: AudioDefaults.LIGHTWEIGHT_SPU2_DEFAULT,
                audioBackend = AudioDefaults.coerceBackend(
                    prefs[AUDIO_BACKEND] ?: AudioDefaults.BACKEND_DEFAULT
                ),
                audioBufferMs = AudioDefaults.coerceBufferMs(
                    prefs[AUDIO_BUFFER_MS] ?: AudioDefaults.BUFFER_MS_DEFAULT
                ),
                audioOutputLatencyMs = AudioDefaults.coerceOutputLatencyMs(
                    prefs[AUDIO_OUTPUT_LATENCY_MS] ?: AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT
                ),
                audioMinimalOutputLatency = prefs[AUDIO_MINIMAL_OUTPUT_LATENCY]
                    ?: AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT,
                autoProgressiveScan = prefs[AUTO_PROGRESSIVE_SCAN] ?: false,
                padVibration = prefs[PAD_VIBRATION] ?: true,
                padVibrationStrength = (prefs[PAD_VIBRATION_STRENGTH] ?: DEFAULT_PAD_VIBRATION_STRENGTH).coerceIn(0, 150),
                padVibrationFallback = prefs[PAD_VIBRATION_FALLBACK] ?: true,
                showFps = prefs[SHOW_FPS] ?: false,
                fpsOverlayMode = prefs[FPS_OVERLAY_MODE] ?: FPS_OVERLAY_MODE_DETAILED,
                fpsOverlayCorner = when (prefs[FPS_OVERLAY_CORNER]) {
                    FPS_OVERLAY_CORNER_TOP_LEFT,
                    FPS_OVERLAY_CORNER_TOP_RIGHT,
                    FPS_OVERLAY_CORNER_BOTTOM_LEFT,
                    FPS_OVERLAY_CORNER_BOTTOM_RIGHT -> prefs[FPS_OVERLAY_CORNER] ?: FPS_OVERLAY_CORNER_TOP_RIGHT
                    else -> FPS_OVERLAY_CORNER_TOP_RIGHT
                },
                fpsOverlayScale = (prefs[FPS_OVERLAY_SCALE] ?: DEFAULT_FPS_OVERLAY_SCALE).coerceIn(
                    MIN_FPS_OVERLAY_SCALE,
                    MAX_FPS_OVERLAY_SCALE
                ),
                fpsOverlayMetrics = PerformanceOverlayMetrics.sanitize(
                    prefs[FPS_OVERLAY_METRICS] ?: PerformanceOverlayMetrics.DEFAULT
                ),
                confirmSaveLoadActions = prefs[CONFIRM_SAVE_LOAD_ACTIONS] ?: true,
                backButtonExitsGame = prefs[BACK_BUTTON_EXITS_GAME] ?: false,
                compactControls = prefs[COMPACT_CONTROLS] ?: true,
                keepScreenOn = prefs[KEEP_SCREEN_ON] ?: true,
                respectDisplayCutout = prefs[RESPECT_DISPLAY_CUTOUT] ?: false,
                showRecentGames = prefs[SHOW_RECENT_GAMES] ?: true,
                showHomeSearch = prefs[SHOW_HOME_SEARCH] ?: false,
                preferEnglishGameTitles = prefs[PREFER_ENGLISH_GAME_TITLES] ?: false,
                biosPath = biosPath,
                gamePath = readGamePaths(prefs).firstOrNull(),
                gamePaths = readGamePaths(prefs),
                emulatorDataPath = prefs[EMULATOR_DATA_PATH],
                coverDownloadBaseUrl = prefs[COVER_DOWNLOAD_BASE_URL],
                arcadeCoverDownloadBaseUrl = prefs[ARCADE_COVER_DOWNLOAD_BASE_URL],
                coverArtStyle = when (prefs[COVER_ART_STYLE]) {
                    COVER_ART_STYLE_DISABLED -> COVER_ART_STYLE_DISABLED
                    COVER_ART_STYLE_3D -> COVER_ART_STYLE_3D
                    COVER_ART_STYLE_DEFAULT -> COVER_ART_STYLE_DEFAULT
                    else -> COVER_ART_STYLE_3D
                },
                setupComplete = prefs[ONBOARDING_COMPLETED] ?: false,
                enableFastBoot = prefs[ENABLE_FAST_BOOT] ?: true,
                eeCycleRate = prefs[EE_CYCLE_RATE] ?: profileConfig.eeCycleRate,
                eeCycleSkip = prefs[EE_CYCLE_SKIP] ?: profileConfig.eeCycleSkip,
                fpuCorrectAddSub = readFpuCorrectAddSub(prefs),
                enableEeRecompiler = prefs[ENABLE_EE_RECOMPILER] ?: true,
                enableIopRecompiler = prefs[ENABLE_IOP_RECOMPILER] ?: true,
                enableVu0Recompiler = prefs[ENABLE_VU0_RECOMPILER] ?: true,
                enableVu1Recompiler = prefs[ENABLE_VU1_RECOMPILER] ?: true,
                disabledEeOpcodeFamilies = prefs[DISABLED_EE_OPCODE_FAMILIES].orEmpty(),
                disabledEeOpcodes = prefs[DISABLED_EE_OPCODES].orEmpty(),
                disabledIopOpcodeFamilies = prefs[DISABLED_IOP_OPCODE_FAMILIES].orEmpty(),
                disabledIopOpcodes = prefs[DISABLED_IOP_OPCODES].orEmpty(),
                disabledVu0OpcodeFamilies = prefs[DISABLED_VU0_OPCODE_FAMILIES].orEmpty(),
                disabledVu1OpcodeFamilies = prefs[DISABLED_VU1_OPCODE_FAMILIES].orEmpty(),
                enableFastmem = prefs[ENABLE_FASTMEM] ?: true,
                eeFpuRoundMode = sanitizeFloatRoundMode(prefs[EE_FPU_ROUND_MODE], DEFAULT_EE_FPU_ROUND_MODE),
                vu0RoundMode = sanitizeFloatRoundMode(prefs[VU0_ROUND_MODE], DEFAULT_VU_ROUND_MODE),
                vu1RoundMode = sanitizeFloatRoundMode(prefs[VU1_ROUND_MODE], DEFAULT_VU_ROUND_MODE),
                eeFpuClampingMode = sanitizeClampingMode(prefs[EE_FPU_CLAMPING_MODE], DEFAULT_EE_FPU_CLAMPING_MODE),
                vu0ClampingMode = sanitizeClampingMode(prefs[VU0_CLAMPING_MODE], DEFAULT_VU0_CLAMPING_MODE),
                vu1ClampingMode = sanitizeClampingMode(prefs[VU1_CLAMPING_MODE], DEFAULT_VU1_CLAMPING_MODE),
                enableGameFixes = prefs[ENABLE_GAME_FIXES] ?: true,
                autoGsHardwareFixes = prefs[AUTO_GS_HARDWARE_FIXES] ?: DEFAULT_AUTO_GS_HARDWARE_FIXES,
                enableEeTimingHack = prefs[ENABLE_EE_TIMING_HACK] ?: false,
                enableWaitLoopSpeedhack = prefs[ENABLE_WAIT_LOOP_SPEEDHACK] ?: true,
                enableIntcStatSpeedhack = prefs[ENABLE_INTC_STAT_SPEEDHACK] ?: true,
                enableVuFlagHack = prefs[ENABLE_VU_FLAG_HACK] ?: true,
                enableInstantVu1 = prefs[ENABLE_INSTANT_VU1] ?: true,
                enableMtvu = prefs[ENABLE_MTVU] ?: true,
                enableIopThread = prefs[ENABLE_IOP_THREAD] ?: true,
                aheadOfTime = AheadOfTimeSettings(
                    vu1 = prefs[ENABLE_VU_AOT] ?: true,
                    ee = prefs[ENABLE_EE_PRECOMPILE] ?: false,
                    eeUnlocked = prefs[EE_PRECOMPILE_UNLOCKED] ?: false
                ),
                enableGsBackThread = prefs[ENABLE_GS_BACK_THREAD] ?: false,
                enableThreadPinning = prefs[ENABLE_THREAD_PINNING] ?: DEFAULT_THREAD_PINNING,
                enableFastCdvd = prefs[ENABLE_FAST_CDVD] ?: false,
                enableCheats = prefs[ENABLE_CHEATS] ?: false,
                hwDownloadMode = GsHackDefaults.coerceHardwareDownloadMode(
                    prefs[HW_DOWNLOAD_MODE] ?: profileConfig.hwDownloadMode
                ),
                hwDownloadModeUserOverride = prefs[HW_DOWNLOAD_MODE_USER_OVERRIDE]
                    ?: (prefs[HW_DOWNLOAD_MODE] != null),
                frameSkip = GsHackDefaults.coerceFrameSkip(
                    prefs[FRAME_SKIP] ?: GsHackDefaults.FRAME_SKIP_DEFAULT
                ),
                skipDuplicateFrames = prefs[SKIP_DUPLICATE_FRAMES] ?: true,
                lowLatencyMode = prefs[LOW_LATENCY_MODE] ?: false,
                displayResolution = DisplayResolution.coerce(prefs[DISPLAY_RESOLUTION] ?: DisplayResolution.SCREEN),
                textureFiltering = GsHackDefaults.coerceBilinearFiltering(
                    prefs[TEXTURE_FILTERING] ?: GsHackDefaults.BILINEAR_FILTERING_DEFAULT
                ),
                trilinearFiltering = prefs[TRILINEAR_FILTERING]?.let(GsHackDefaults::coerceTrilinearFiltering)
                    ?: GsHackDefaults.TRILINEAR_FILTERING_DEFAULT,
                blendingAccuracy = GsHackDefaults.coerceBlendingAccuracy(
                    prefs[BLENDING_ACCURACY] ?: GsHackDefaults.BLENDING_ACCURACY_DEFAULT
                ),
                blendingAccuracyUserOverride = prefs[BLENDING_ACCURACY_USER_OVERRIDE]
                    ?: (prefs[BLENDING_ACCURACY] != null),
                texturePreloading = GsHackDefaults.coerceTexturePreloading(
                    prefs[TEXTURE_PRELOADING] ?: GsHackDefaults.TEXTURE_PRELOADING_DEFAULT
                ),
                enableFxaa = prefs[ENABLE_FXAA] ?: false,
                sgsrMode = (prefs[SGSR_MODE] ?: 0).coerceIn(0, 3),
                casMode = prefs[CAS_MODE] ?: 0,
                casSharpness = prefs[CAS_SHARPNESS] ?: 50,
                tvShader = prefs[TV_SHADER]?.let(GsHackDefaults::coerceTvShader) ?: GsHackDefaults.TV_SHADER_DEFAULT,
                shadeBoostEnabled = prefs.pictureColors().isActive,
                shadeBoostBrightness = prefs.pictureColors().brightness,
                shadeBoostContrast = prefs.pictureColors().contrast,
                shadeBoostSaturation = prefs.pictureColors().saturation,
                shadeBoostGamma = prefs.pictureColors().gamma,
                enableWidescreenPatches = prefs[ENABLE_WIDESCREEN_PATCHES] ?: false,
                enableNoInterlacingPatches = prefs[ENABLE_NO_INTERLACING_PATCHES] ?: false,
                deinterlaceMode = GsHackDefaults.coerceDeinterlaceMode(
                    prefs[DEINTERLACE_MODE] ?: GsHackDefaults.DEINTERLACE_MODE_DEFAULT
                ),
                dithering = GsHackDefaults.coerceDithering(
                    prefs[DITHERING] ?: GsHackDefaults.DITHERING_DEFAULT
                ),
                antiBlur = prefs[ANTI_BLUR] ?: GsHackDefaults.ANTI_BLUR_DEFAULT,
                anisotropicFiltering = GsHackDefaults.coerceAnisotropicFiltering(
                    prefs[ANISOTROPIC_FILTERING] ?: GsHackDefaults.ANISOTROPIC_FILTERING_DEFAULT
                ),
                enableHwMipmapping = prefs[ENABLE_HW_MIPMAPPING] ?: GsHackDefaults.HW_MIPMAPPING_DEFAULT,
                hwRov = prefs[HW_ROV] ?: false,
                cpuSpriteRenderSize = prefs[CPU_SPRITE_RENDER_SIZE] ?: GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT,
                cpuSpriteRenderLevel = prefs[CPU_SPRITE_RENDER_LEVEL] ?: GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT,
                softwareClutRender = prefs[SOFTWARE_CLUT_RENDER] ?: GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT,
                gpuTargetClutMode = prefs[GPU_TARGET_CLUT_MODE] ?: GsHackDefaults.GPU_TARGET_CLUT_DEFAULT,
                skipDrawStart = prefs[SKIP_DRAW_START] ?: 0,
                skipDrawEnd = prefs[SKIP_DRAW_END] ?: 0,
                autoFlushHardware = prefs[AUTO_FLUSH_HARDWARE] ?: GsHackDefaults.AUTO_FLUSH_DEFAULT,
                cpuFramebufferConversion = prefs[CPU_FRAMEBUFFER_CONVERSION] ?: false,
                disableDepthConversion = prefs[DISABLE_DEPTH_CONVERSION] ?: false,
                disableSafeFeatures = prefs[DISABLE_SAFE_FEATURES] ?: false,
                disableRenderFixes = prefs[DISABLE_RENDER_FIXES] ?: false,
                preloadFrameData = prefs[PRELOAD_FRAME_DATA] ?: false,
                disablePartialInvalidation = prefs[DISABLE_PARTIAL_INVALIDATION] ?: false,
                textureInsideRt = prefs[TEXTURE_INSIDE_RT] ?: GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT,
                readTargetsOnClose = prefs[READ_TARGETS_ON_CLOSE] ?: false,
                estimateTextureRegion = prefs[ESTIMATE_TEXTURE_REGION] ?: false,
                gpuPaletteConversion = prefs[GPU_PALETTE_CONVERSION] ?: false,
                halfPixelOffset = prefs[HALF_PIXEL_OFFSET] ?: GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT,
                nativeScaling = GsHackDefaults.coerceNativeScaling(
                    prefs[NATIVE_SCALING] ?: GsHackDefaults.NATIVE_SCALING_DEFAULT
                ),
                roundSprite = prefs[ROUND_SPRITE] ?: GsHackDefaults.ROUND_SPRITE_DEFAULT,
                bilinearUpscale = prefs[BILINEAR_UPSCALE] ?: GsHackDefaults.BILINEAR_UPSCALE_DEFAULT,
                textureOffsetX = prefs[TEXTURE_OFFSET_X] ?: 0,
                textureOffsetY = prefs[TEXTURE_OFFSET_Y] ?: 0,
                alignSprite = prefs[ALIGN_SPRITE] ?: false,
                mergeSprite = prefs[MERGE_SPRITE] ?: false,
                forceEvenSpritePosition = prefs[FORCE_EVEN_SPRITE_POSITION] ?: false,
                nativePaletteDraw = prefs[NATIVE_PALETTE_DRAW] ?: false,
                performancePreset = PerformancePresets.CUSTOM,
                overlayScale = prefs[OVERLAY_SCALE] ?: 100,
                overlayOpacity = (prefs[OVERLAY_OPACITY] ?: DEFAULT_OVERLAY_OPACITY)
                    .coerceIn(OVERLAY_OPACITY_MIN, OVERLAY_OPACITY_MAX),
                overlayShow = prefs[OVERLAY_SHOW] ?: true,
                racingMode = prefs[RACING_MODE] ?: false,
                stickyButtons = prefs[STICKY_BUTTONS] ?: emptySet(),
                touchscreenRightStick = prefs[TOUCHSCREEN_RIGHT_STICK] ?: DEFAULT_TOUCHSCREEN_RIGHT_STICK,
                touchscreenRightStickSensitivity = (prefs[TOUCHSCREEN_RIGHT_STICK_SENSITIVITY]
                    ?: DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY).coerceIn(
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
                ),
                touchscreenLeftStick = prefs[TOUCHSCREEN_LEFT_STICK] ?: DEFAULT_TOUCHSCREEN_LEFT_STICK,
                touchscreenLeftStickSensitivity = (prefs[TOUCHSCREEN_LEFT_STICK_SENSITIVITY]
                    ?: DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY).coerceIn(
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
                ),
                touchHaptics = prefs[TOUCH_HAPTICS] ?: false,
                stickToggleTarget = normalizeStickToggleTarget(prefs[STICK_TOGGLE_TARGET] ?: DEFAULT_STICK_TOGGLE_TARGET),
                touchHapticsPreset = (prefs[TOUCH_HAPTICS_PRESET] ?: DEFAULT_TOUCH_HAPTICS_PRESET).coerceIn(TOUCH_HAPTICS_PRESET_SOFT, TOUCH_HAPTICS_PRESET_STRONG),
                touchHapticsStrength = (prefs[TOUCH_HAPTICS_STRENGTH] ?: DEFAULT_TOUCH_HAPTICS_STRENGTH).coerceIn(10, 100),
                gyro = GyroSettings(
                    mode = (prefs[GYRO_MODE] ?: GYRO_MODE_OFF)
                        .coerceIn(GYRO_MODE_OFF, GYRO_MODE_LIGHT_GUN),
                    sensitivity = (prefs[GYRO_SENSITIVITY] ?: DEFAULT_GYRO_SENSITIVITY)
                        .coerceIn(25, 300),
                    smoothing = (prefs[GYRO_SMOOTHING] ?: DEFAULT_GYRO_SMOOTHING)
                        .coerceIn(0, 90),
                    invertX = prefs[GYRO_INVERT_X] ?: false,
                    invertY = prefs[GYRO_INVERT_Y] ?: false,
                    stickTarget = (prefs[GYRO_STICK_TARGET] ?: DEFAULT_GYRO_STICK_TARGET)
                        .coerceIn(GYRO_STICK_RIGHT, GYRO_STICK_LEFT),
                    lightGunAim = (prefs[LIGHT_GUN_AIM] ?: DEFAULT_LIGHT_GUN_AIM)
                        .coerceIn(LIGHT_GUN_AIM_GYRO, LIGHT_GUN_AIM_RIGHT_STICK),
                    lightGunCursorEnabled = prefs[LIGHT_GUN_CURSOR] ?: true
                ),
                usbPort1Device = (prefs[USB_PORT1_DEVICE] ?: USB_DEVICE_NONE)
                    .coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2),
                usbPort2Device = (prefs[USB_PORT2_DEVICE] ?: USB_DEVICE_NONE)
                    .coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2),
                leftStickSensitivity = prefs[LEFT_STICK_SENSITIVITY] ?: DEFAULT_STICK_SENSITIVITY,
                rightStickSensitivity = prefs[RIGHT_STICK_SENSITIVITY] ?: DEFAULT_STICK_SENSITIVITY,
                invertLeftStick = prefs[INVERT_LEFT_STICK] ?: false,
                invertRightStick = prefs[INVERT_RIGHT_STICK] ?: false,
                invertLeftStickHorizontal = prefs[INVERT_LEFT_STICK_HORIZONTAL] ?: false,
                invertRightStickHorizontal = prefs[INVERT_RIGHT_STICK_HORIZONTAL] ?: false,
                leftStickAsDpad = prefs[LEFT_STICK_AS_DPAD] ?: false,
                enableAutoGamepad = prefs[ENABLE_AUTO_GAMEPAD] ?: true,
                preferExternalGamepadPlayerOne = prefs[PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE]
                    ?: DEFAULT_PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE,
                hideOverlayOnGamepad = prefs[HIDE_OVERLAY_ON_GAMEPAD] ?: true,
                fastControlResponse = prefs[FAST_CONTROL_RESPONSE] ?: false,
                gamepadStickDeadzone = prefs[GAMEPAD_STICK_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_DEADZONE,
                gamepadLeftStickSensitivity = prefs[GAMEPAD_LEFT_STICK_SENSITIVITY] ?: DEFAULT_GAMEPAD_STICK_SENSITIVITY,
                gamepadRightStickSensitivity = prefs[GAMEPAD_RIGHT_STICK_SENSITIVITY] ?: DEFAULT_GAMEPAD_STICK_SENSITIVITY,
                gamepadLeftStickNegativeDeadzone = (prefs[GAMEPAD_LEFT_STICK_NEGATIVE_DEADZONE]
                    ?: DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE).coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX),
                gamepadRightStickNegativeDeadzone = (prefs[GAMEPAD_RIGHT_STICK_NEGATIVE_DEADZONE]
                    ?: DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE).coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX),
                gamepadLeftStickAntiDeadzone = (prefs[GAMEPAD_LEFT_STICK_ANTI_DEADZONE]
                    ?: DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE).coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX),
                gamepadRightStickAntiDeadzone = (prefs[GAMEPAD_RIGHT_STICK_ANTI_DEADZONE]
                    ?: DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE).coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX),
                gamepadLeftStickCurve = (prefs[GAMEPAD_LEFT_STICK_CURVE]
                    ?: DEFAULT_GAMEPAD_STICK_CURVE).coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX),
                gamepadRightStickCurve = (prefs[GAMEPAD_RIGHT_STICK_CURVE]
                    ?: DEFAULT_GAMEPAD_STICK_CURVE).coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX),
                gamepadRightStickUpToR2 = prefs[GAMEPAD_RIGHT_STICK_UP_TO_R2] ?: false,
                gamepadRightStickDownToL2 = prefs[GAMEPAD_RIGHT_STICK_DOWN_TO_L2] ?: false,
                gamepadButtonHaptics = prefs[GAMEPAD_BUTTON_HAPTICS] ?: false,
                pressureModifierAmount = (prefs[PRESSURE_MODIFIER_AMOUNT] ?: DEFAULT_PRESSURE_MODIFIER_AMOUNT).coerceIn(1, 100),
                gamepadBindings = decodeGamepadBindings(prefs[GAMEPAD_BINDINGS]),
                gamepadBindingsByPad = decodeGamepadBindingsByPad(prefs[GAMEPAD_BINDINGS]),
                gamepadDeviceAssignments = decodeGamepadDeviceAssignments(prefs[GAMEPAD_DEVICE_ASSIGNMENTS]),
                ignoredGamepadDevices = decodeIgnoredGamepadDevices(prefs[GAMEPAD_IGNORED_DEVICES]),
                gpuDriverType = prefs[GPU_DRIVER_TYPE] ?: 0,
                mediatekAngleOpenGl = prefs[MEDIATEK_ANGLE_OPENGL] ?: false,
                customDriverPath = prefs[CUSTOM_DRIVER_PATH],
                dev9 = Dev9Settings(
                    ethernetEnabled = prefs[DEV9_ETHERNET_ENABLED] ?: false,
                    ethernetDevice = prefs[DEV9_ETHERNET_DEVICE]?.takeIf(String::isNotBlank) ?: "Auto",
                    interceptDhcp = prefs[DEV9_INTERCEPT_DHCP] ?: false,
                    dns1Mode = sanitizeDev9DnsMode(prefs[DEV9_DNS1_MODE]),
                    dns1 = sanitizeIpv4(prefs[DEV9_DNS1]),
                    dns2Mode = sanitizeDev9DnsMode(prefs[DEV9_DNS2_MODE]),
                    dns2 = sanitizeIpv4(prefs[DEV9_DNS2]),
                    logDhcp = prefs[DEV9_LOG_DHCP] ?: false,
                    logDns = prefs[DEV9_LOG_DNS] ?: false,
                    localLinkMode = sanitizeLocalLinkMode(prefs[DEV9_LOCAL_LINK_MODE]),
                    localLinkAddress = sanitizeIpv4(prefs[DEV9_LOCAL_LINK_ADDRESS], "192.168.43.1"),
                    localLinkPort = (prefs[DEV9_LOCAL_LINK_PORT] ?: DEFAULT_LOCAL_LINK_PORT).coerceIn(1024, 65535),
                    localLinkPeerId = (prefs[DEV9_LOCAL_LINK_PEER_ID] ?: defaultLocalLinkPeerId()).coerceIn(2, 65533),
                    localLinkRoomCode = sanitizeLocalLinkRoomCode(prefs[DEV9_LOCAL_LINK_ROOM_CODE])
                ),
                frameLimitEnabled = prefs[FRAME_LIMIT_ENABLED] ?: true,
                vSyncEnabled = prefs[VSYNC_ENABLED] ?: false,
                fastForwardSpeed = sanitizeFastForwardSpeed(prefs[FAST_FORWARD_SPEED]),
                targetFps = prefs[TARGET_FPS] ?: 0,
                ntscFramerate = sanitizeRegionFramerate(prefs[NTSC_FRAMERATE], DEFAULT_NTSC_FRAMERATE),
                palFramerate = sanitizeRegionFramerate(prefs[PAL_FRAMERATE], DEFAULT_PAL_FRAMERATE),
                achievementsEnabled = prefs[ACHIEVEMENTS_ENABLED] ?: false,
                achievementsHardcore = prefs[ACHIEVEMENTS_HARDCORE] ?: false,
                achievementsNotifications = prefs[ACHIEVEMENTS_NOTIFICATIONS] ?: true,
                achievementsLeaderboardNotifications = prefs[ACHIEVEMENTS_LEADERBOARD_NOTIFICATIONS] ?: true,
                achievementsIndicators = prefs[ACHIEVEMENTS_INDICATORS] ?: true,
                achievementsLeaderboardTrackers = prefs[ACHIEVEMENTS_LEADERBOARD_TRACKERS] ?: true,
                achievementsSoundEffects = prefs[ACHIEVEMENTS_SOUND_EFFECTS] ?: true,
                achievementsUnlockSoundPath = prefs[ACHIEVEMENTS_UNLOCK_SOUND_PATH],
                achievementsUnlockSoundName = prefs[ACHIEVEMENTS_UNLOCK_SOUND_NAME],
                achievementsUsername = prefs[ACHIEVEMENTS_USERNAME]
            )
        } }
        .distinctUntilChanged()

    suspend fun setDev9EthernetEnabled(enabled: Boolean) = context.dataStore.edit { it[DEV9_ETHERNET_ENABLED] = enabled }
    suspend fun setDev9EthernetDevice(device: String) = context.dataStore.edit {
        it[DEV9_ETHERNET_DEVICE] = device.ifBlank { "Auto" }
    }
    suspend fun setDev9InterceptDhcp(enabled: Boolean) = context.dataStore.edit { it[DEV9_INTERCEPT_DHCP] = enabled }
    suspend fun setDev9Dns1Mode(mode: String) = context.dataStore.edit { it[DEV9_DNS1_MODE] = sanitizeDev9DnsMode(mode) }
    suspend fun setDev9Dns1(address: String) = context.dataStore.edit { it[DEV9_DNS1] = sanitizeIpv4(address) }
    suspend fun setDev9Dns2Mode(mode: String) = context.dataStore.edit { it[DEV9_DNS2_MODE] = sanitizeDev9DnsMode(mode) }
    suspend fun setDev9Dns2(address: String) = context.dataStore.edit { it[DEV9_DNS2] = sanitizeIpv4(address) }
    suspend fun setDev9LogDhcp(enabled: Boolean) = context.dataStore.edit { it[DEV9_LOG_DHCP] = enabled }
    suspend fun setDev9LogDns(enabled: Boolean) = context.dataStore.edit { it[DEV9_LOG_DNS] = enabled }
    suspend fun setDev9LocalLinkMode(mode: Int) = context.dataStore.edit { prefs ->
        prefs[DEV9_LOCAL_LINK_MODE] = sanitizeLocalLinkMode(mode)
        if (mode != DEV9_LOCAL_LINK_OFF && sanitizeLocalLinkRoomCode(prefs[DEV9_LOCAL_LINK_ROOM_CODE]).isBlank()) {
            prefs[DEV9_LOCAL_LINK_ROOM_CODE] = UUID.randomUUID().toString()
                .filter(Char::isLetterOrDigit)
                .take(12)
                .uppercase()
        }
        if (!prefs.contains(DEV9_LOCAL_LINK_PEER_ID)) prefs[DEV9_LOCAL_LINK_PEER_ID] = defaultLocalLinkPeerId()
    }
    suspend fun setDev9LocalLinkAddress(address: String) = context.dataStore.edit {
        it[DEV9_LOCAL_LINK_ADDRESS] = sanitizeIpv4(address, "192.168.43.1")
    }
    suspend fun setDev9LocalLinkPort(port: Int) = context.dataStore.edit {
        it[DEV9_LOCAL_LINK_PORT] = port.coerceIn(1024, 65535)
    }
    suspend fun setDev9LocalLinkRoomCode(code: String) = context.dataStore.edit {
        val sanitized = sanitizeLocalLinkRoomCode(code)
        if (sanitized.length in 4..12) it[DEV9_LOCAL_LINK_ROOM_CODE] = sanitized
    }

    private fun sanitizeDev9DnsMode(mode: String?): String = when (mode) {
        DEV9_DNS_MODE_MANUAL, DEV9_DNS_MODE_INTERNAL -> mode
        else -> DEV9_DNS_MODE_AUTO
    }

    private fun sanitizeLocalLinkMode(mode: Int?): Int = when (mode) {
        DEV9_LOCAL_LINK_HOST,
        DEV9_LOCAL_LINK_JOIN,
        DEV9_INTERNET_LINK_HOST,
        DEV9_INTERNET_LINK_JOIN -> mode
        else -> DEV9_LOCAL_LINK_OFF
    }

    private fun sanitizeLocalLinkRoomCode(code: String?): String = code.orEmpty()
        .filter(Char::isLetterOrDigit)
        .take(12)
        .uppercase()

    private fun defaultLocalLinkPeerId(): Int {
        val androidId = Settings.Secure.getString(context.contentResolver, Settings.Secure.ANDROID_ID).orEmpty()
        return 2 + ((androidId.hashCode().toLong() and 0x7fffffffL) % 65532L).toInt()
    }

    private fun sanitizeIpv4(address: String?, fallback: String = "0.0.0.0"): String {
        val parts = address.orEmpty().trim().split('.')
        if (parts.size != 4 || parts.any { it.toIntOrNull() !in 0..255 }) return fallback
        return parts.joinToString(".") { it.toInt().toString() }
    }

    val overlayLayoutSnapshot: Flow<OverlayLayoutSnapshot> = context.dataStore.data
        .map { prefs ->
            OverlayLayoutSnapshot(
                overlayScale = prefs[OVERLAY_SCALE] ?: 100,
                overlayOpacity = (prefs[OVERLAY_OPACITY] ?: DEFAULT_OVERLAY_OPACITY)
                    .coerceIn(OVERLAY_OPACITY_MIN, OVERLAY_OPACITY_MAX),
                hideOverlayOnGamepad = prefs[HIDE_OVERLAY_ON_GAMEPAD] ?: true,
                fastControlResponse = prefs[FAST_CONTROL_RESPONSE] ?: false,
                dpadOffset = parseOffsetStr(
                    prefs[DPAD_OFFSET],
                    DEFAULT_DPAD_OFFSET_X to DEFAULT_DPAD_OFFSET_Y
                ),
                lstickOffset = parseOffsetStr(
                    prefs[LSTICK_OFFSET],
                    DEFAULT_LSTICK_OFFSET_X to DEFAULT_LSTICK_OFFSET_Y
                ),
                rstickOffset = parseOffsetStr(
                    prefs[RSTICK_OFFSET],
                    DEFAULT_RSTICK_OFFSET_X to DEFAULT_RSTICK_OFFSET_Y
                ),
                actionOffset = parseOffsetStr(
                    prefs[ACTION_OFFSET],
                    DEFAULT_ACTION_OFFSET_X to DEFAULT_ACTION_OFFSET_Y
                ),
                lbtnOffset = parseOffsetStr(
                    prefs[LBTN_OFFSET],
                    DEFAULT_LBTN_OFFSET_X to DEFAULT_LBTN_OFFSET_Y
                ),
                rbtnOffset = parseOffsetStr(
                    prefs[RBTN_OFFSET],
                    DEFAULT_RBTN_OFFSET_X to DEFAULT_RBTN_OFFSET_Y
                ),
                centerOffset = parseOffsetStr(
                    prefs[CENTER_OFFSET],
                    DEFAULT_CENTER_OFFSET_X to DEFAULT_CENTER_OFFSET_Y
                ),
                stickScale = (prefs[STICK_SCALE] ?: OVERLAY_CONTROL_SCALE_DEFAULT)
                    .coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX),
                leftStickSensitivity = prefs[LEFT_STICK_SENSITIVITY] ?: 100,
                rightStickSensitivity = prefs[RIGHT_STICK_SENSITIVITY] ?: 100,
                invertLeftStick = prefs[INVERT_LEFT_STICK] ?: false,
                invertRightStick = prefs[INVERT_RIGHT_STICK] ?: false,
                invertLeftStickHorizontal = prefs[INVERT_LEFT_STICK_HORIZONTAL] ?: false,
                invertRightStickHorizontal = prefs[INVERT_RIGHT_STICK_HORIZONTAL] ?: false,
                leftStickAsDpad = prefs[LEFT_STICK_AS_DPAD] ?: false,
                stickSurfaceMode = prefs[STICK_SURFACE_MODE] ?: false,
                controlLayouts = decodeControlLayouts(prefs[CONTROL_LAYOUTS])
            )
        }
        .distinctUntilChanged()

    val aspectRatio: Flow<Int> = context.dataStore.data.map { prefs ->
        normalizeAspectRatioPreference(prefs[ASPECT_RATIO])
    }.distinctUntilChanged()

    suspend fun setAspectRatio(value: Int) {
        context.dataStore.edit { it[ASPECT_RATIO] = normalizeAspectRatioPreference(value) }
    }

    val displayCrop: Flow<DisplayCrop> = context.dataStore.data
        .map(::readDisplayCrop)
        .distinctUntilChanged()

    suspend fun setDisplayCrop(value: DisplayCrop) {
        val crop = value.sanitized()
        context.dataStore.edit { prefs ->
            prefs[DISPLAY_CROP_LEFT] = crop.left
            prefs[DISPLAY_CROP_TOP] = crop.top
            prefs[DISPLAY_CROP_RIGHT] = crop.right
            prefs[DISPLAY_CROP_BOTTOM] = crop.bottom
        }
    }

    private fun readDisplayCrop(prefs: Preferences): DisplayCrop = DisplayCrop(
        left = prefs[DISPLAY_CROP_LEFT] ?: DisplayCrop.ThinEdges.left,
        top = prefs[DISPLAY_CROP_TOP] ?: DisplayCrop.ThinEdges.top,
        right = prefs[DISPLAY_CROP_RIGHT] ?: DisplayCrop.ThinEdges.right,
        bottom = prefs[DISPLAY_CROP_BOTTOM] ?: DisplayCrop.ThinEdges.bottom
    ).sanitized()

    val autoProgressiveScan: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[AUTO_PROGRESSIVE_SCAN] ?: false
    }.distinctUntilChanged()

    suspend fun setAutoProgressiveScan(enabled: Boolean) {
        context.dataStore.edit { it[AUTO_PROGRESSIVE_SCAN] = enabled }
    }

    private fun normalizeAspectRatioPreference(value: Int?): Int {
        return com.sbro.emucorex.core.GSAspectRatioSettings.normalize(value)
    }

    val padVibration: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[PAD_VIBRATION] ?: true
    }.distinctUntilChanged()

    suspend fun setPadVibration(enabled: Boolean) {
        context.dataStore.edit { it[PAD_VIBRATION] = enabled }
    }

    val padVibrationStrength: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[PAD_VIBRATION_STRENGTH] ?: DEFAULT_PAD_VIBRATION_STRENGTH).coerceIn(0, 150)
    }.distinctUntilChanged()

    suspend fun setPadVibrationStrength(value: Int) {
        context.dataStore.edit { it[PAD_VIBRATION_STRENGTH] = value.coerceIn(0, 150) }
    }

    val padVibrationFallback: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[PAD_VIBRATION_FALLBACK] ?: true
    }.distinctUntilChanged()

    suspend fun setPadVibrationFallback(enabled: Boolean) {
        context.dataStore.edit { it[PAD_VIBRATION_FALLBACK] = enabled }
    }

    val touchHaptics: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TOUCH_HAPTICS] ?: false
    }.distinctUntilChanged()

    // Touch stick feel, overlay idle dimming and gamepad hotkeys. Read where they apply
    // (overlay / GamepadManager) instead of through the settings snapshot, which is at its size limit.
    val touchStickFloatingLeft: Flow<Boolean> = context.dataStore.data.map { it[TOUCH_STICK_FLOATING_LEFT] ?: false }
        .distinctUntilChanged()
    val touchStickFloatingRight: Flow<Boolean> = context.dataStore.data.map { it[TOUCH_STICK_FLOATING_RIGHT] ?: false }
        .distinctUntilChanged()
    val touchStickDeadzone: Flow<Int> = context.dataStore.data.map { it[TOUCH_STICK_DEADZONE] ?: DEFAULT_TOUCH_STICK_DEADZONE }
        .distinctUntilChanged()
    val touchStickResponse: Flow<Int> = context.dataStore.data.map { it[TOUCH_STICK_RESPONSE] ?: TOUCH_STICK_RESPONSE_LINEAR }
        .distinctUntilChanged()
    val touchStickSnap8: Flow<Boolean> = context.dataStore.data.map { it[TOUCH_STICK_SNAP8] ?: false }
        .distinctUntilChanged()
    val overlayAutoDimSeconds: Flow<Int> = context.dataStore.data.map { it[OVERLAY_AUTO_DIM_SECONDS] ?: DEFAULT_OVERLAY_AUTO_DIM_SECONDS }
        .distinctUntilChanged()
    val overlayDimOpacity: Flow<Int> = context.dataStore.data.map { it[OVERLAY_DIM_OPACITY] ?: DEFAULT_OVERLAY_DIM_OPACITY }
        .distinctUntilChanged()
    val gamepadHotkeysEnabled: Flow<Boolean> = context.dataStore.data.map { it[GAMEPAD_HOTKEYS_ENABLED] ?: false }
        .distinctUntilChanged()
    val gameMenuEdgeHandle: Flow<Boolean> = context.dataStore.data.map { it[GAME_MENU_EDGE_HANDLE] ?: true }
        .distinctUntilChanged()
    val gameMenuHandleStyle: Flow<Int> = context.dataStore.data.map { (it[GAME_MENU_HANDLE_STYLE] ?: GAME_MENU_HANDLE_STYLE_PILL).coerceIn(0, GAME_MENU_HANDLE_STYLE_COUNT - 1) }
        .distinctUntilChanged()
    val gameMenuHandleSize: Flow<Int> = context.dataStore.data.map { (it[GAME_MENU_HANDLE_SIZE] ?: DEFAULT_GAME_MENU_HANDLE_SIZE).coerceIn(MIN_GAME_MENU_HANDLE_SIZE, MAX_GAME_MENU_HANDLE_SIZE) }
        .distinctUntilChanged()
    val gameMenuHandleOpacity: Flow<Int> = context.dataStore.data.map { (it[GAME_MENU_HANDLE_OPACITY] ?: DEFAULT_GAME_MENU_HANDLE_OPACITY).coerceIn(MIN_GAME_MENU_HANDLE_OPACITY, MAX_GAME_MENU_HANDLE_OPACITY) }
        .distinctUntilChanged()
    val gameMenuHandleLeft: Flow<Boolean> = context.dataStore.data.map { it[GAME_MENU_HANDLE_LEFT] ?: false }
        .distinctUntilChanged()
    val gameMenuHandleGestures: Flow<Int> = context.dataStore.data.map {
        (it[GAME_MENU_HANDLE_GESTURES] ?: GAME_MENU_HANDLE_GESTURES_TAP_DOCK).coerceIn(GAME_MENU_HANDLE_GESTURES_TAP_DOCK, GAME_MENU_HANDLE_GESTURES_DOCK_ONLY)
    }.distinctUntilChanged()
    val quickDockActions: Flow<List<QuickDockEntry>> = context.dataStore.data.map { QuickDockConfig.parse(it[QUICK_DOCK_ACTIONS]) }
        .distinctUntilChanged()
    val gameMenuHandlePosition: Flow<Float> = context.dataStore.data.map { (it[GAME_MENU_HANDLE_POSITION] ?: DEFAULT_GAME_MENU_HANDLE_POSITION).coerceIn(0f, 1f) }
        .distinctUntilChanged()
    /** Saved game-menu animation choice: a built-in key or `store:<id>` (see [GameMenuMotions]). */
    val gameMenuMotionChoice: Flow<String> = context.dataStore.data.map { it[GAME_MENU_MOTION] ?: GameMenuMotions.DEFAULT }
        .distinctUntilChanged()
    /** The animation the game menu opens and closes with. A Store animation is read from the copy saved when it was applied. */
    val gameMenuMotion: Flow<GameMenuMotionSpec> = context.dataStore.data.map { GameMenuMotions.resolve(it[GAME_MENU_MOTION], it[GAME_MENU_MOTION_JSON]) }
        .distinctUntilChanged()
    /** Installed Store handle skin drawn instead of the built-in handle style, or null. */
    val gameMenuHandleSkin: Flow<String?> = context.dataStore.data.map { it[GAME_MENU_HANDLE_SKIN]?.takeIf(String::isNotBlank) }
        .distinctUntilChanged()
    /** Hotkey action id -> partner pad key pressed together with Select. */
    val gamepadHotkeys: Flow<Map<String, Int>> = context.dataStore.data.map { decodeHotkeys(it[GAMEPAD_HOTKEYS]) }
        .distinctUntilChanged()

    suspend fun setTouchStickFloatingLeft(enabled: Boolean) { context.dataStore.edit { it[TOUCH_STICK_FLOATING_LEFT] = enabled } }
    suspend fun setTouchStickFloatingRight(enabled: Boolean) { context.dataStore.edit { it[TOUCH_STICK_FLOATING_RIGHT] = enabled } }
    suspend fun setTouchStickDeadzone(percent: Int) { context.dataStore.edit { it[TOUCH_STICK_DEADZONE] = percent.coerceIn(0, MAX_TOUCH_STICK_DEADZONE) } }
    suspend fun setTouchStickResponse(mode: Int) { context.dataStore.edit { it[TOUCH_STICK_RESPONSE] = mode.coerceIn(TOUCH_STICK_RESPONSE_LINEAR, TOUCH_STICK_RESPONSE_FAST) } }
    suspend fun setTouchStickSnap8(enabled: Boolean) { context.dataStore.edit { it[TOUCH_STICK_SNAP8] = enabled } }
    suspend fun setOverlayAutoDimSeconds(seconds: Int) { context.dataStore.edit { it[OVERLAY_AUTO_DIM_SECONDS] = seconds.coerceIn(0, MAX_OVERLAY_AUTO_DIM_SECONDS) } }
    suspend fun setOverlayDimOpacity(percent: Int) { context.dataStore.edit { it[OVERLAY_DIM_OPACITY] = percent.coerceIn(MIN_OVERLAY_DIM_OPACITY, 90) } }
    suspend fun setGamepadHotkeysEnabled(enabled: Boolean) { context.dataStore.edit { it[GAMEPAD_HOTKEYS_ENABLED] = enabled } }
    suspend fun setGameMenuEdgeHandle(enabled: Boolean) { context.dataStore.edit { it[GAME_MENU_EDGE_HANDLE] = enabled } }
    suspend fun setGameMenuHandleStyle(style: Int) { context.dataStore.edit { it[GAME_MENU_HANDLE_STYLE] = style.coerceIn(0, GAME_MENU_HANDLE_STYLE_COUNT - 1) } }
    suspend fun setGameMenuHandleSize(percent: Int) { context.dataStore.edit { it[GAME_MENU_HANDLE_SIZE] = percent.coerceIn(MIN_GAME_MENU_HANDLE_SIZE, MAX_GAME_MENU_HANDLE_SIZE) } }
    suspend fun setGameMenuHandleOpacity(percent: Int) { context.dataStore.edit { it[GAME_MENU_HANDLE_OPACITY] = percent.coerceIn(MIN_GAME_MENU_HANDLE_OPACITY, MAX_GAME_MENU_HANDLE_OPACITY) } }
    suspend fun setGameMenuHandleLeft(left: Boolean) { context.dataStore.edit { it[GAME_MENU_HANDLE_LEFT] = left } }
    suspend fun setGameMenuHandleGestures(mode: Int) { context.dataStore.edit { it[GAME_MENU_HANDLE_GESTURES] = mode.coerceIn(GAME_MENU_HANDLE_GESTURES_TAP_DOCK, GAME_MENU_HANDLE_GESTURES_DOCK_ONLY) } }
    suspend fun setQuickDockActions(entries: List<QuickDockEntry>) { context.dataStore.edit { it[QUICK_DOCK_ACTIONS] = QuickDockConfig.serialize(entries) } }
    suspend fun setGameMenuHandlePosition(fraction: Float) { context.dataStore.edit { it[GAME_MENU_HANDLE_POSITION] = fraction.coerceIn(0f, 1f) } }
    /** Selects a built-in game-menu animation; unknown keys fall back to the default. */
    suspend fun setGameMenuMotionBuiltIn(key: String) {
        context.dataStore.edit { prefs ->
            prefs[GAME_MENU_MOTION] = key.takeIf(GameMenuMotions::isBuiltIn) ?: GameMenuMotions.DEFAULT
            prefs.remove(GAME_MENU_MOTION_JSON)
        }
    }
    /** Applies a Store animation; its description is saved too, so it keeps working from a backup. */
    suspend fun setGameMenuMotionFromStore(id: String, spec: GameMenuMotionSpec) {
        context.dataStore.edit { prefs ->
            prefs[GAME_MENU_MOTION] = GameMenuMotions.STORE_PREFIX + id
            prefs[GAME_MENU_MOTION_JSON] = GameMenuMotions.encode(spec)
        }
    }
    /** Selects a Store handle skin, or null for the built-in style. */
    suspend fun setGameMenuHandleSkin(id: String?) {
        context.dataStore.edit { prefs -> if (id.isNullOrBlank()) prefs.remove(GAME_MENU_HANDLE_SKIN) else prefs[GAME_MENU_HANDLE_SKIN] = id }
    }
    suspend fun setGamepadHotkey(actionId: String, padKey: Int?) {
        context.dataStore.edit { prefs ->
            val current = decodeHotkeys(prefs[GAMEPAD_HOTKEYS]).toMutableMap()
            if (padKey == null) current.remove(actionId) else {
                // One partner drives one action: taking a key from another action unbinds it there.
                current.entries.removeAll { it.value == padKey }
                current[actionId] = padKey
            }
            prefs[GAMEPAD_HOTKEYS] = encodeHotkeys(current)
        }
    }

    suspend fun setTouchHaptics(enabled: Boolean) {
        context.dataStore.edit { it[TOUCH_HAPTICS] = enabled }
    }

    val stickToggleTarget: Flow<Int> = context.dataStore.data.map { prefs ->
        normalizeStickToggleTarget(prefs[STICK_TOGGLE_TARGET] ?: DEFAULT_STICK_TOGGLE_TARGET)
    }.distinctUntilChanged()

    suspend fun setStickToggleTarget(value: Int) {
        context.dataStore.edit { it[STICK_TOGGLE_TARGET] = normalizeStickToggleTarget(value) }
    }

    val touchHapticsPreset: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[TOUCH_HAPTICS_PRESET] ?: DEFAULT_TOUCH_HAPTICS_PRESET)
            .coerceIn(TOUCH_HAPTICS_PRESET_SOFT, TOUCH_HAPTICS_PRESET_STRONG)
    }.distinctUntilChanged()

    suspend fun setTouchHapticsPreset(value: Int) {
        context.dataStore.edit {
            it[TOUCH_HAPTICS_PRESET] = value.coerceIn(TOUCH_HAPTICS_PRESET_SOFT, TOUCH_HAPTICS_PRESET_STRONG)
        }
    }

    val touchHapticsStrength: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[TOUCH_HAPTICS_STRENGTH] ?: DEFAULT_TOUCH_HAPTICS_STRENGTH).coerceIn(10, 100)
    }.distinctUntilChanged()

    suspend fun setTouchHapticsStrength(value: Int) {
        context.dataStore.edit { it[TOUCH_HAPTICS_STRENGTH] = value.coerceIn(10, 100) }
    }

    val gyroMode: Flow<Int> = context.dataStore.data.map { (it[GYRO_MODE] ?: GYRO_MODE_OFF).coerceIn(GYRO_MODE_OFF, GYRO_MODE_LIGHT_GUN) }
        .distinctUntilChanged()
    suspend fun setGyroMode(value: Int) { context.dataStore.edit { it[GYRO_MODE] = value.coerceIn(GYRO_MODE_OFF, GYRO_MODE_LIGHT_GUN) } }
    val gyroSensitivity: Flow<Int> = context.dataStore.data.map { (it[GYRO_SENSITIVITY] ?: DEFAULT_GYRO_SENSITIVITY).coerceIn(25, 300) }
        .distinctUntilChanged()
    suspend fun setGyroSensitivity(value: Int) { context.dataStore.edit { it[GYRO_SENSITIVITY] = value.coerceIn(25, 300) } }
    val gyroSmoothing: Flow<Int> = context.dataStore.data.map { (it[GYRO_SMOOTHING] ?: DEFAULT_GYRO_SMOOTHING).coerceIn(0, 90) }
        .distinctUntilChanged()
    suspend fun setGyroSmoothing(value: Int) { context.dataStore.edit { it[GYRO_SMOOTHING] = value.coerceIn(0, 90) } }
    val gyroInvertX: Flow<Boolean> = context.dataStore.data.map { it[GYRO_INVERT_X] ?: false }.distinctUntilChanged()
    suspend fun setGyroInvertX(value: Boolean) { context.dataStore.edit { it[GYRO_INVERT_X] = value } }
    val gyroStickTarget: Flow<Int> = context.dataStore.data.map {
        (it[GYRO_STICK_TARGET] ?: DEFAULT_GYRO_STICK_TARGET)
            .coerceIn(GYRO_STICK_RIGHT, GYRO_STICK_LEFT)
    }.distinctUntilChanged()
    suspend fun setGyroStickTarget(value: Int) {
        context.dataStore.edit {
            it[GYRO_STICK_TARGET] = value.coerceIn(GYRO_STICK_RIGHT, GYRO_STICK_LEFT)
        }
    }
    val lightGunAim: Flow<Int> = context.dataStore.data.map {
        (it[LIGHT_GUN_AIM] ?: DEFAULT_LIGHT_GUN_AIM)
            .coerceIn(LIGHT_GUN_AIM_GYRO, LIGHT_GUN_AIM_RIGHT_STICK)
    }.distinctUntilChanged()
    suspend fun setLightGunAim(value: Int) {
        context.dataStore.edit {
            it[LIGHT_GUN_AIM] = value.coerceIn(LIGHT_GUN_AIM_GYRO, LIGHT_GUN_AIM_RIGHT_STICK)
        }
    }
    val lightGunCursorEnabled: Flow<Boolean> = context.dataStore.data.map {
        it[LIGHT_GUN_CURSOR] ?: true
    }.distinctUntilChanged()
    suspend fun setLightGunCursorEnabled(value: Boolean) {
        context.dataStore.edit { it[LIGHT_GUN_CURSOR] = value }
    }
    val usbPort1Device: Flow<Int> = context.dataStore.data.map {
        (it[USB_PORT1_DEVICE] ?: USB_DEVICE_NONE).coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2)
    }.distinctUntilChanged()
    suspend fun setUsbPort1Device(value: Int) {
        context.dataStore.edit { it[USB_PORT1_DEVICE] = value.coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2) }
    }
    val usbPort2Device: Flow<Int> = context.dataStore.data.map {
        (it[USB_PORT2_DEVICE] ?: USB_DEVICE_NONE).coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2)
    }.distinctUntilChanged()
    suspend fun setUsbPort2Device(value: Int) {
        context.dataStore.edit { it[USB_PORT2_DEVICE] = value.coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2) }
    }
    val gyroInvertY: Flow<Boolean> = context.dataStore.data.map { it[GYRO_INVERT_Y] ?: false }.distinctUntilChanged()
    suspend fun setGyroInvertY(value: Boolean) { context.dataStore.edit { it[GYRO_INVERT_Y] = value } }

    val gamepadButtonHaptics: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[GAMEPAD_BUTTON_HAPTICS] ?: false
    }.distinctUntilChanged()

    suspend fun setGamepadButtonHaptics(enabled: Boolean) {
        context.dataStore.edit { it[GAMEPAD_BUTTON_HAPTICS] = enabled }
    }

    val pressureModifierAmount: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[PRESSURE_MODIFIER_AMOUNT] ?: DEFAULT_PRESSURE_MODIFIER_AMOUNT).coerceIn(1, 100)
    }.distinctUntilChanged()

    suspend fun setPressureModifierAmount(value: Int) {
        context.dataStore.edit { it[PRESSURE_MODIFIER_AMOUNT] = value.coerceIn(1, 100) }
    }

    val showFps: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[SHOW_FPS] ?: false
    }.distinctUntilChanged()

    suspend fun setShowFps(enabled: Boolean) {
        context.dataStore.edit { it[SHOW_FPS] = enabled }
    }

    val showPatchMessages: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[SHOW_PATCH_MESSAGES] ?: false
    }.distinctUntilChanged()

    suspend fun setShowPatchMessages(enabled: Boolean) {
        context.dataStore.edit { it[SHOW_PATCH_MESSAGES] = enabled }
    }

    val fpsOverlayMode: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[FPS_OVERLAY_MODE] ?: FPS_OVERLAY_MODE_DETAILED
    }.distinctUntilChanged()

    suspend fun setFpsOverlayMode(mode: Int) {
        context.dataStore.edit { it[FPS_OVERLAY_MODE] = mode }
    }

    val fpsOverlayCorner: Flow<Int> = context.dataStore.data.map { prefs ->
        when (prefs[FPS_OVERLAY_CORNER]) {
            FPS_OVERLAY_CORNER_TOP_LEFT,
            FPS_OVERLAY_CORNER_TOP_RIGHT,
            FPS_OVERLAY_CORNER_BOTTOM_LEFT,
            FPS_OVERLAY_CORNER_BOTTOM_RIGHT -> prefs[FPS_OVERLAY_CORNER] ?: FPS_OVERLAY_CORNER_TOP_RIGHT
            else -> FPS_OVERLAY_CORNER_TOP_RIGHT
        }
    }.distinctUntilChanged()

    suspend fun setFpsOverlayCorner(corner: Int) {
        context.dataStore.edit {
            it[FPS_OVERLAY_CORNER] = when (corner) {
                FPS_OVERLAY_CORNER_TOP_LEFT,
                FPS_OVERLAY_CORNER_TOP_RIGHT,
                FPS_OVERLAY_CORNER_BOTTOM_LEFT,
                FPS_OVERLAY_CORNER_BOTTOM_RIGHT -> corner
                else -> FPS_OVERLAY_CORNER_TOP_RIGHT
            }
        }
    }

    val fpsOverlayScale: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[FPS_OVERLAY_SCALE] ?: DEFAULT_FPS_OVERLAY_SCALE).coerceIn(
            MIN_FPS_OVERLAY_SCALE,
            MAX_FPS_OVERLAY_SCALE
        )
    }.distinctUntilChanged()

    suspend fun setFpsOverlayScale(scale: Int) {
        context.dataStore.edit {
            it[FPS_OVERLAY_SCALE] = scale.coerceIn(MIN_FPS_OVERLAY_SCALE, MAX_FPS_OVERLAY_SCALE)
        }
    }

    val fpsOverlayMetrics: Flow<Int> = context.dataStore.data.map { prefs ->
        PerformanceOverlayMetrics.sanitize(
            prefs[FPS_OVERLAY_METRICS] ?: PerformanceOverlayMetrics.DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setFpsOverlayMetrics(metrics: Int) {
        context.dataStore.edit {
            it[FPS_OVERLAY_METRICS] = PerformanceOverlayMetrics.sanitize(metrics)
        }
    }

    val confirmSaveLoadActions: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[CONFIRM_SAVE_LOAD_ACTIONS] ?: true
    }.distinctUntilChanged()

    suspend fun setConfirmSaveLoadActions(enabled: Boolean) {
        context.dataStore.edit { it[CONFIRM_SAVE_LOAD_ACTIONS] = enabled }
    }

    val backButtonExitsGame: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[BACK_BUTTON_EXITS_GAME] ?: false
    }.distinctUntilChanged()

    suspend fun setBackButtonExitsGame(enabled: Boolean) {
        context.dataStore.edit { it[BACK_BUTTON_EXITS_GAME] = enabled }
    }

    val compactControls: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[COMPACT_CONTROLS] ?: true
    }.distinctUntilChanged()

    suspend fun setCompactControls(enabled: Boolean) {
        context.dataStore.edit { it[COMPACT_CONTROLS] = enabled }
    }

    val keepScreenOn: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[KEEP_SCREEN_ON] ?: true
    }.distinctUntilChanged()

    suspend fun setKeepScreenOn(enabled: Boolean) {
        context.dataStore.edit { it[KEEP_SCREEN_ON] = enabled }
    }

    val respectDisplayCutout: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[RESPECT_DISPLAY_CUTOUT] ?: false
    }.distinctUntilChanged()

    suspend fun setRespectDisplayCutout(enabled: Boolean) {
        context.dataStore.edit { it[RESPECT_DISPLAY_CUTOUT] = enabled }
    }

    val showRecentGames: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[SHOW_RECENT_GAMES] ?: true
    }.distinctUntilChanged()

    suspend fun setShowRecentGames(enabled: Boolean) {
        context.dataStore.edit { it[SHOW_RECENT_GAMES] = enabled }
    }

    val showHomeSearch: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[SHOW_HOME_SEARCH] ?: false
    }.distinctUntilChanged()

    suspend fun setShowHomeSearch(enabled: Boolean) {
        context.dataStore.edit { it[SHOW_HOME_SEARCH] = enabled }
    }

    val preferEnglishGameTitles: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[PREFER_ENGLISH_GAME_TITLES] ?: false
    }.distinctUntilChanged()

    suspend fun setPreferEnglishGameTitles(enabled: Boolean) {
        context.dataStore.edit { it[PREFER_ENGLISH_GAME_TITLES] = enabled }
    }

    val recentGames: Flow<List<RecentGameEntry>> = context.dataStore.data.map { prefs ->
        decodeRecentGames(prefs[RECENT_GAMES])
    }.distinctUntilChanged()

    suspend fun clearRecentGames() {
        context.dataStore.edit { it.remove(RECENT_GAMES) }
    }

    val homeLibrarySortOption: Flow<String> = context.dataStore.data.map { prefs ->
        prefs[HOME_LIBRARY_SORT_OPTION] ?: "TITLE_ASC"
    }.distinctUntilChanged()

    suspend fun setHomeLibrarySortOption(option: String) {
        context.dataStore.edit { prefs -> prefs[HOME_LIBRARY_SORT_OPTION] = option }
    }

    val homeLibraryViewMode: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[HOME_LIBRARY_VIEW_MODE] ?: 0
    }.distinctUntilChanged()

    /** Tabs (0) or a list of sections (1), see SettingsLook. */
    val settingsLook: Flow<Int> = context.dataStore.data.map { prefs -> prefs[SETTINGS_LOOK] ?: 0 }.distinctUntilChanged()

    suspend fun setSettingsLook(look: Int) {
        context.dataStore.edit { it[SETTINGS_LOOK] = look }
    }

    /** The options last opened from the search of the settings, the newest first. */
    val settingsFound: Flow<List<String>> = context.dataStore.data
        .map { prefs -> prefs[SETTINGS_FOUND].orEmpty().split('\n').filter { it.isNotEmpty() } }
        .distinctUntilChanged()

    suspend fun setSettingsFound(refs: List<String>) {
        context.dataStore.edit { prefs ->
            if (refs.isEmpty()) prefs.remove(SETTINGS_FOUND) else prefs[SETTINGS_FOUND] = refs.joinToString("\n")
        }
    }

    val hiddenGamePaths: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[HIDDEN_GAME_PATHS].orEmpty()
    }.distinctUntilChanged()

    suspend fun setGameHidden(path: String, hidden: Boolean) {
        if (path.isBlank()) return
        context.dataStore.edit { prefs ->
            val paths = prefs[HIDDEN_GAME_PATHS].orEmpty()
            prefs[HIDDEN_GAME_PATHS] = if (hidden) paths + path else paths - path
        }
    }

    suspend fun showHiddenGames(paths: Set<String>) {
        context.dataStore.edit { prefs ->
            prefs[HIDDEN_GAME_PATHS] = prefs[HIDDEN_GAME_PATHS].orEmpty() - paths
        }
    }

    suspend fun setHomeLibraryViewMode(mode: Int) {
        context.dataStore.edit { it[HOME_LIBRARY_VIEW_MODE] = mode.coerceIn(0, 2) }
    }

    suspend fun markGameLaunched(path: String, title: String, serial: String? = null) {
        context.dataStore.edit { prefs ->
            val cleanTitle = sanitizeRecentTitle(path, title, serial)
            val updated = buildList {
                add(
                    RecentGameEntry(
                        path = path,
                        title = cleanTitle,
                        lastPlayedAt = System.currentTimeMillis(),
                        serial = serial
                    )
                )
                addAll(
                    decodeRecentGames(prefs[RECENT_GAMES]).filterNot { it.path == path }
                )
            }.take(MAX_RECENT_GAMES)
            prefs[RECENT_GAMES] = encodeRecentGames(updated)
        }
    }

    private fun decodeRecentGames(raw: String?): List<RecentGameEntry> {
        if (raw.isNullOrBlank()) return emptyList()
        return runCatching {
            val array = JSONArray(raw)
            buildList {
                for (index in 0 until array.length()) {
                    val item = array.optJSONObject(index) ?: continue
                    val path = item.optString("path")
                    val serial = item.optString("serial").takeIf { it.isNotBlank() }
                    if (path.isBlank()) continue
                    add(
                        RecentGameEntry(
                            path = path,
                            title = sanitizeRecentTitle(path, item.optString("title"), serial),
                            lastPlayedAt = item.optLong("lastPlayedAt"),
                            serial = serial
                        )
                    )
                }
            }
        }.getOrDefault(emptyList())
    }

    private fun sanitizeRecentTitle(path: String, rawTitle: String, serial: String?): String {
        return CompatibilityRepository(context).findBySerial(serial)?.title
            ?: EmulatorBridge.cleanGameDisplayTitle(rawTitle, path)
    }

    private fun encodeRecentGames(items: List<RecentGameEntry>): String {
        val array = JSONArray()
        items.forEach { item ->
            array.put(
                JSONObject().apply {
                    put("path", item.path)
                    put("title", item.title)
                    put("lastPlayedAt", item.lastPlayedAt)
                    put("serial", item.serial ?: "")
                }
            )
        }
        return array.toString()
    }

    private fun decodeGamepadBindingsByPad(raw: String?): Map<Int, Map<String, Int>> {
        if (raw.isNullOrBlank()) return emptyMap()
        return runCatching {
            val json = JSONObject(raw)
            val nested = buildMap {
                json.keys().forEach { key ->
                    val padIndex = key.toIntOrNull() ?: return@forEach
                    val valueObject = json.optJSONObject(key) ?: return@forEach
                    val bindings = buildMap {
                        valueObject.keys().forEach { actionId ->
                            val keyCode = valueObject.optInt(actionId, Int.MIN_VALUE)
                            if (keyCode != Int.MIN_VALUE) put(actionId, keyCode)
                        }
                    }
                    if (bindings.isNotEmpty()) put(padIndex.coerceIn(0, 1), bindings)
                }
            }
            nested.ifEmpty {
                val legacy = buildMap {
                    json.keys().forEach { key ->
                        val value = json.optInt(key, Int.MIN_VALUE)
                        if (value != Int.MIN_VALUE) put(key, value)
                    }
                }
                if (legacy.isEmpty()) emptyMap() else mapOf(0 to legacy)
            }
        }.getOrDefault(emptyMap())
    }

    private fun decodeGamepadBindings(raw: String?): Map<String, Int> {
        return decodeGamepadBindingsByPad(raw)[0].orEmpty()
    }

    private fun encodeGamepadBindingsByPad(bindingsByPad: Map<Int, Map<String, Int>>): String {
        return JSONObject().apply {
            bindingsByPad.toSortedMap().forEach { (padIndex, bindings) ->
                if (bindings.isEmpty()) return@forEach
                put(
                    padIndex.toString(),
                    JSONObject().apply {
                        bindings.toSortedMap().forEach { (actionId, keyCode) ->
                            put(actionId, keyCode)
                        }
                    }
                )
            }
        }.toString()
    }

    private fun decodeGamepadDeviceAssignments(raw: String?): Map<Int, String> {
        if (raw.isNullOrBlank()) return emptyMap()
        return runCatching {
            val json = JSONObject(raw)
            buildMap {
                json.keys().forEach { key ->
                    val padIndex = key.toIntOrNull() ?: return@forEach
                    val deviceKey = json.optString(key).takeIf { it.isNotBlank() } ?: return@forEach
                    put(padIndex.coerceIn(0, 1), deviceKey)
                }
            }
        }.getOrDefault(emptyMap())
    }

    private fun encodeGamepadDeviceAssignments(assignments: Map<Int, String>): String {
        return JSONObject().apply {
            assignments.toSortedMap().forEach { (padIndex, deviceKey) ->
                if (deviceKey.isNotBlank()) put(padIndex.toString(), deviceKey)
            }
        }.toString()
    }

    private fun decodeIgnoredGamepadDevices(raw: String?): Set<String> {
        if (raw.isNullOrBlank()) return emptySet()
        return runCatching {
            val json = JSONArray(raw)
            buildSet {
                for (index in 0 until json.length()) {
                    json.optString(index).takeIf { it.isNotBlank() }?.let(::add)
                }
            }
        }.getOrDefault(emptySet())
    }

    private fun encodeIgnoredGamepadDevices(deviceKeys: Set<String>): String {
        return JSONArray().apply {
            deviceKeys.filter { it.isNotBlank() }.sorted().forEach(::put)
        }.toString()
    }

    private fun normalizeGamepadPadIndex(padIndex: Int): Int = padIndex.coerceIn(0, 1)

    private fun updateGamepadBindingsForPad(
        prefs: MutablePreferences,
        padIndex: Int,
        transform: (MutableMap<String, Int>) -> Unit
    ) {
        val normalizedPadIndex = normalizeGamepadPadIndex(padIndex)
        val updated = decodeGamepadBindingsByPad(prefs[GAMEPAD_BINDINGS])
            .mapValues { (_, bindings) -> bindings.toMutableMap() }
            .toMutableMap()
        val padBindings = updated[normalizedPadIndex]?.toMutableMap() ?: mutableMapOf()
        transform(padBindings)
        if (padBindings.isEmpty()) {
            updated.remove(normalizedPadIndex)
        } else {
            updated[normalizedPadIndex] = padBindings
        }
        if (updated.isEmpty()) {
            prefs.remove(GAMEPAD_BINDINGS)
        } else {
            prefs[GAMEPAD_BINDINGS] = encodeGamepadBindingsByPad(updated)
        }
    }

    private fun updateKeyboardMouseBindingsForPad(
        prefs: MutablePreferences,
        key: Preferences.Key<String>,
        padIndex: Int,
        transform: (MutableMap<String, Int>) -> Unit
    ) {
        val normalizedPadIndex = normalizeGamepadPadIndex(padIndex)
        val updated = decodeGamepadBindingsByPad(prefs[key])
            .mapValues { (_, bindings) -> bindings.toMutableMap() }
            .toMutableMap()
        val padBindings = updated[normalizedPadIndex]?.toMutableMap() ?: mutableMapOf()
        transform(padBindings)
        if (padBindings.isEmpty()) {
            updated.remove(normalizedPadIndex)
        } else {
            updated[normalizedPadIndex] = padBindings
        }
        if (updated.isEmpty()) {
            prefs.remove(key)
        } else {
            prefs[key] = encodeGamepadBindingsByPad(updated)
        }
    }

    // Overlay customization
    val overlayScale: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[OVERLAY_SCALE] ?: 100
    }.distinctUntilChanged()

    suspend fun setOverlayScale(scale: Int) {
        context.dataStore.edit { it[OVERLAY_SCALE] = scale.coerceIn(50, 150) }
    }

    val overlayOpacity: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[OVERLAY_OPACITY] ?: DEFAULT_OVERLAY_OPACITY)
            .coerceIn(OVERLAY_OPACITY_MIN, OVERLAY_OPACITY_MAX)
    }.distinctUntilChanged()

    suspend fun setOverlayOpacity(opacity: Int) {
        context.dataStore.edit {
            it[OVERLAY_OPACITY] = opacity.coerceIn(OVERLAY_OPACITY_MIN, OVERLAY_OPACITY_MAX)
        }
    }

    val overlayShow: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[OVERLAY_SHOW] ?: true
    }.distinctUntilChanged()

    suspend fun setOverlayShow(enabled: Boolean) {
        context.dataStore.edit { it[OVERLAY_SHOW] = enabled }
    }

    val racingMode: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[RACING_MODE] ?: false
    }.distinctUntilChanged()

    suspend fun setRacingMode(enabled: Boolean) {
        context.dataStore.edit { it[RACING_MODE] = enabled }
    }

    val stickyButtons: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[STICKY_BUTTONS] ?: emptySet()
    }.distinctUntilChanged()

    suspend fun setStickyButtons(buttons: Set<String>) {
        context.dataStore.edit { it[STICKY_BUTTONS] = buttons }
    }

    val touchscreenRightStick: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TOUCHSCREEN_RIGHT_STICK] ?: DEFAULT_TOUCHSCREEN_RIGHT_STICK
    }.distinctUntilChanged()

    suspend fun setTouchscreenRightStick(enabled: Boolean) {
        context.dataStore.edit { it[TOUCHSCREEN_RIGHT_STICK] = enabled }
    }

    val touchscreenRightStickSensitivity: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[TOUCHSCREEN_RIGHT_STICK_SENSITIVITY]
            ?: DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY).coerceIn(
            TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        )
    }.distinctUntilChanged()

    suspend fun setTouchscreenRightStickSensitivity(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[TOUCHSCREEN_RIGHT_STICK_SENSITIVITY] = value.coerceIn(
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
            )
        }
    }

    val touchscreenLeftStick: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TOUCHSCREEN_LEFT_STICK] ?: DEFAULT_TOUCHSCREEN_LEFT_STICK
    }.distinctUntilChanged()

    suspend fun setTouchscreenLeftStick(enabled: Boolean) {
        context.dataStore.edit { it[TOUCHSCREEN_LEFT_STICK] = enabled }
    }

    val touchscreenLeftStickSensitivity: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[TOUCHSCREEN_LEFT_STICK_SENSITIVITY]
            ?: DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY).coerceIn(
            TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        )
    }.distinctUntilChanged()

    suspend fun setTouchscreenLeftStickSensitivity(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[TOUCHSCREEN_LEFT_STICK_SENSITIVITY] = value.coerceIn(
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
            )
        }
    }

    val gamepadStickDeadzone: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[GAMEPAD_STICK_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_DEADZONE
    }.distinctUntilChanged()

    suspend fun setGamepadStickDeadzone(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_STICK_DEADZONE] = value.coerceIn(0, 35)
        }
    }

    val gamepadLeftStickSensitivity: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[GAMEPAD_LEFT_STICK_SENSITIVITY] ?: DEFAULT_GAMEPAD_STICK_SENSITIVITY
    }.distinctUntilChanged()

    suspend fun setGamepadLeftStickSensitivity(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_LEFT_STICK_SENSITIVITY] = value.coerceIn(50, 200)
        }
    }

    val gamepadRightStickSensitivity: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[GAMEPAD_RIGHT_STICK_SENSITIVITY] ?: DEFAULT_GAMEPAD_STICK_SENSITIVITY
    }.distinctUntilChanged()

    suspend fun setGamepadRightStickSensitivity(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_RIGHT_STICK_SENSITIVITY] = value.coerceIn(50, 200)
        }
    }

    val gamepadLeftStickNegativeDeadzone: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[GAMEPAD_LEFT_STICK_NEGATIVE_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE)
            .coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
    }.distinctUntilChanged()

    suspend fun setGamepadLeftStickNegativeDeadzone(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_LEFT_STICK_NEGATIVE_DEADZONE] = value.coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        }
    }

    val gamepadRightStickNegativeDeadzone: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[GAMEPAD_RIGHT_STICK_NEGATIVE_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE)
            .coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
    }.distinctUntilChanged()

    suspend fun setGamepadRightStickNegativeDeadzone(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_RIGHT_STICK_NEGATIVE_DEADZONE] = value.coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        }
    }

    val gamepadLeftStickAntiDeadzone: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[GAMEPAD_LEFT_STICK_ANTI_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE)
            .coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
    }.distinctUntilChanged()

    suspend fun setGamepadLeftStickAntiDeadzone(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_LEFT_STICK_ANTI_DEADZONE] = value.coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        }
    }

    val gamepadRightStickAntiDeadzone: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[GAMEPAD_RIGHT_STICK_ANTI_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE)
            .coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
    }.distinctUntilChanged()

    suspend fun setGamepadRightStickAntiDeadzone(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_RIGHT_STICK_ANTI_DEADZONE] = value.coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        }
    }

    val gamepadLeftStickCurve: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[GAMEPAD_LEFT_STICK_CURVE] ?: DEFAULT_GAMEPAD_STICK_CURVE)
            .coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
    }.distinctUntilChanged()

    suspend fun setGamepadLeftStickCurve(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_LEFT_STICK_CURVE] = value.coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
        }
    }

    val gamepadRightStickCurve: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[GAMEPAD_RIGHT_STICK_CURVE] ?: DEFAULT_GAMEPAD_STICK_CURVE)
            .coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
    }.distinctUntilChanged()

    suspend fun setGamepadRightStickCurve(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_RIGHT_STICK_CURVE] = value.coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
        }
    }

    val gamepadRightStickUpToR2: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[GAMEPAD_RIGHT_STICK_UP_TO_R2] ?: false
    }.distinctUntilChanged()

    suspend fun setGamepadRightStickUpToR2(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_RIGHT_STICK_UP_TO_R2] = enabled
        }
    }

    val gamepadRightStickDownToL2: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[GAMEPAD_RIGHT_STICK_DOWN_TO_L2] ?: false
    }.distinctUntilChanged()

    suspend fun setGamepadRightStickDownToL2(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[GAMEPAD_RIGHT_STICK_DOWN_TO_L2] = enabled
        }
    }

    val eeCycleRate: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[EE_CYCLE_RATE] ?: resolvePerformanceProfileConfig(prefs).eeCycleRate
    }.distinctUntilChanged()

    suspend fun setEeCycleRate(value: Int) {
        context.dataStore.edit { it[EE_CYCLE_RATE] = value.coerceIn(-3, 3) }
    }

    val eeCycleSkip: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[EE_CYCLE_SKIP] ?: resolvePerformanceProfileConfig(prefs).eeCycleSkip
    }.distinctUntilChanged()

    suspend fun setEeCycleSkip(value: Int) {
        context.dataStore.edit { it[EE_CYCLE_SKIP] = value.coerceIn(0, 3) }
    }

    val enableFastBoot: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_FAST_BOOT] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableFastBoot(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_FAST_BOOT] = enabled }
    }

    val enableEeRecompiler: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_EE_RECOMPILER] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableEeRecompiler(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_EE_RECOMPILER] = enabled }
    }

    val enableIopRecompiler: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_IOP_RECOMPILER] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableIopRecompiler(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_IOP_RECOMPILER] = enabled }
    }

    val enableVu0Recompiler: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_VU0_RECOMPILER] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableVu0Recompiler(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_VU0_RECOMPILER] = enabled }
    }

    val enableVu1Recompiler: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_VU1_RECOMPILER] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableVu1Recompiler(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_VU1_RECOMPILER] = enabled }
    }

    val disabledEeOpcodeFamilies: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[DISABLED_EE_OPCODE_FAMILIES].orEmpty()
    }.distinctUntilChanged()

    suspend fun setDisabledEeOpcodeFamilies(families: Set<String>) {
        context.dataStore.edit { it[DISABLED_EE_OPCODE_FAMILIES] = families }
    }

    val disabledEeOpcodes: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[DISABLED_EE_OPCODES].orEmpty()
    }.distinctUntilChanged()

    suspend fun setDisabledEeOpcodes(opcodes: Set<String>) {
        context.dataStore.edit { it[DISABLED_EE_OPCODES] = opcodes }
    }

    val disabledIopOpcodeFamilies: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[DISABLED_IOP_OPCODE_FAMILIES].orEmpty()
    }.distinctUntilChanged()

    suspend fun setDisabledIopOpcodeFamilies(families: Set<String>) {
        context.dataStore.edit { it[DISABLED_IOP_OPCODE_FAMILIES] = families }
    }

    val disabledIopOpcodes: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[DISABLED_IOP_OPCODES].orEmpty()
    }.distinctUntilChanged()

    suspend fun setDisabledIopOpcodes(opcodes: Set<String>) {
        context.dataStore.edit { it[DISABLED_IOP_OPCODES] = opcodes }
    }

    val disabledVu0OpcodeFamilies: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[DISABLED_VU0_OPCODE_FAMILIES].orEmpty()
    }.distinctUntilChanged()

    suspend fun setDisabledVu0OpcodeFamilies(families: Set<String>) {
        context.dataStore.edit { it[DISABLED_VU0_OPCODE_FAMILIES] = families }
    }

    val disabledVu1OpcodeFamilies: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        prefs[DISABLED_VU1_OPCODE_FAMILIES].orEmpty()
    }.distinctUntilChanged()

    suspend fun setDisabledVu1OpcodeFamilies(families: Set<String>) {
        context.dataStore.edit { it[DISABLED_VU1_OPCODE_FAMILIES] = families }
    }

    val enableFastmem: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_FASTMEM] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableFastmem(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_FASTMEM] = enabled }
    }

    val eeFpuRoundMode: Flow<Int> = context.dataStore.data.map { prefs ->
        sanitizeFloatRoundMode(prefs[EE_FPU_ROUND_MODE], DEFAULT_EE_FPU_ROUND_MODE)
    }.distinctUntilChanged()

    suspend fun setEeFpuRoundMode(value: Int) {
        context.dataStore.edit { it[EE_FPU_ROUND_MODE] = sanitizeFloatRoundMode(value, DEFAULT_EE_FPU_ROUND_MODE) }
    }

    val vu0RoundMode: Flow<Int> = context.dataStore.data.map { prefs ->
        sanitizeFloatRoundMode(prefs[VU0_ROUND_MODE], DEFAULT_VU_ROUND_MODE)
    }.distinctUntilChanged()

    suspend fun setVu0RoundMode(value: Int) {
        context.dataStore.edit { it[VU0_ROUND_MODE] = sanitizeFloatRoundMode(value, DEFAULT_VU_ROUND_MODE) }
    }

    val vu1RoundMode: Flow<Int> = context.dataStore.data.map { prefs ->
        sanitizeFloatRoundMode(prefs[VU1_ROUND_MODE], DEFAULT_VU_ROUND_MODE)
    }.distinctUntilChanged()

    suspend fun setVu1RoundMode(value: Int) {
        context.dataStore.edit { it[VU1_ROUND_MODE] = sanitizeFloatRoundMode(value, DEFAULT_VU_ROUND_MODE) }
    }

    val eeFpuClampingMode: Flow<Int> = context.dataStore.data.map { prefs ->
        sanitizeClampingMode(prefs[EE_FPU_CLAMPING_MODE], DEFAULT_EE_FPU_CLAMPING_MODE)
    }.distinctUntilChanged()

    suspend fun setEeFpuClampingMode(value: Int) {
        context.dataStore.edit { it[EE_FPU_CLAMPING_MODE] = sanitizeClampingMode(value, DEFAULT_EE_FPU_CLAMPING_MODE) }
    }

    val vu0ClampingMode: Flow<Int> = context.dataStore.data.map { prefs ->
        sanitizeClampingMode(prefs[VU0_CLAMPING_MODE], DEFAULT_VU0_CLAMPING_MODE)
    }.distinctUntilChanged()

    suspend fun setVu0ClampingMode(value: Int) {
        context.dataStore.edit { it[VU0_CLAMPING_MODE] = sanitizeClampingMode(value, DEFAULT_VU0_CLAMPING_MODE) }
    }

    val vu1ClampingMode: Flow<Int> = context.dataStore.data.map { prefs ->
        sanitizeClampingMode(prefs[VU1_CLAMPING_MODE], DEFAULT_VU1_CLAMPING_MODE)
    }.distinctUntilChanged()

    suspend fun setVu1ClampingMode(value: Int) {
        context.dataStore.edit { it[VU1_CLAMPING_MODE] = sanitizeClampingMode(value, DEFAULT_VU1_CLAMPING_MODE) }
    }

    val enableGameFixes: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_GAME_FIXES] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableGameFixes(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_GAME_FIXES] = enabled }
    }

    val autoGsHardwareFixes: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[AUTO_GS_HARDWARE_FIXES] ?: DEFAULT_AUTO_GS_HARDWARE_FIXES
    }.distinctUntilChanged()

    suspend fun setAutoGsHardwareFixes(enabled: Boolean) {
        context.dataStore.edit { it[AUTO_GS_HARDWARE_FIXES] = enabled }
    }

    val enableEeTimingHack: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_EE_TIMING_HACK] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableEeTimingHack(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_EE_TIMING_HACK] = enabled }
    }

    val enableWaitLoopSpeedhack: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_WAIT_LOOP_SPEEDHACK] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableWaitLoopSpeedhack(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_WAIT_LOOP_SPEEDHACK] = enabled }
    }

    val enableIntcStatSpeedhack: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_INTC_STAT_SPEEDHACK] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableIntcStatSpeedhack(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_INTC_STAT_SPEEDHACK] = enabled }
    }

    val enableVuFlagHack: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_VU_FLAG_HACK] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableVuFlagHack(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_VU_FLAG_HACK] = enabled }
    }

    val enableInstantVu1: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_INSTANT_VU1] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableInstantVu1(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_INSTANT_VU1] = enabled }
    }

    // MTVU (Multi-Threaded VU1)
    val enableMtvu: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_MTVU] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableMtvu(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_MTVU] = enabled }
    }

    val enableThreadPinning: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_THREAD_PINNING] ?: DEFAULT_THREAD_PINNING
    }.distinctUntilChanged()

    suspend fun setEnableThreadPinning(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_THREAD_PINNING] = enabled }
    }

    // IopThread defaults on; an explicitly stored false remains an opt-out.
    val enableIopThread: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_IOP_THREAD] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableIopThread(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_IOP_THREAD] = enabled }
    }

    // VUAot defaults on; an explicitly stored false remains an opt-out.
    val enableVUAot: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_VU_AOT] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableVUAot(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_VU_AOT] = enabled }
    }

    val enableEePrecompile: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_EE_PRECOMPILE] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableEePrecompile(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_EE_PRECOMPILE] = enabled }
    }

    // The option stays out of the settings until the studio's card is tapped five times.
    suspend fun unlockEePrecompile() {
        context.dataStore.edit { it[EE_PRECOMPILE_UNLOCKED] = true }
    }

    val enableGsBackThread: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_GS_BACK_THREAD] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableGsBackThread(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_GS_BACK_THREAD] = enabled }
    }

    // Fast CDVD
    val enableFastCdvd: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_FAST_CDVD] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableFastCdvd(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_FAST_CDVD] = enabled }
    }

    val enableCheats: Flow<Boolean> = context.dataStore.data.map { prefs ->
        if (prefs[ACHIEVEMENTS_HARDCORE] == true) false else prefs[ENABLE_CHEATS] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableCheats(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[ENABLE_CHEATS] = enabled && prefs[ACHIEVEMENTS_HARDCORE] != true
        }
    }

    // Hardware Download Mode
    val hwDownloadMode: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceHardwareDownloadMode(
            prefs[HW_DOWNLOAD_MODE] ?: resolvePerformanceProfileConfig(prefs).hwDownloadMode
        )
    }.distinctUntilChanged()

    suspend fun setHwDownloadMode(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[HW_DOWNLOAD_MODE] = GsHackDefaults.coerceHardwareDownloadMode(value)
            prefs[HW_DOWNLOAD_MODE_USER_OVERRIDE] = true
        }
    }

    val hwDownloadModeUserOverride: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[HW_DOWNLOAD_MODE_USER_OVERRIDE] ?: (prefs[HW_DOWNLOAD_MODE] != null)
    }.distinctUntilChanged()

    // Frame Skip: 0 = off, 1-4
    val frameSkip: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceFrameSkip(prefs[FRAME_SKIP] ?: GsHackDefaults.FRAME_SKIP_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setFrameSkip(value: Int) {
        context.dataStore.edit { it[FRAME_SKIP] = GsHackDefaults.coerceFrameSkip(value) }
    }

    // Texture Filtering: 0 = Nearest, 1 = Bilinear, 2 = Trilinear
    val textureFiltering: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceBilinearFiltering(
            prefs[TEXTURE_FILTERING] ?: GsHackDefaults.BILINEAR_FILTERING_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setTextureFiltering(value: Int) {
        context.dataStore.edit { it[TEXTURE_FILTERING] = GsHackDefaults.coerceBilinearFiltering(value) }
    }

    val trilinearFiltering: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[TRILINEAR_FILTERING]?.let(GsHackDefaults::coerceTrilinearFiltering)
            ?: GsHackDefaults.TRILINEAR_FILTERING_DEFAULT
    }.distinctUntilChanged()

    suspend fun setTrilinearFiltering(value: Int) {
        context.dataStore.edit { it[TRILINEAR_FILTERING] = GsHackDefaults.coerceTrilinearFiltering(value) }
    }

    val blendingAccuracy: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceBlendingAccuracy(
            prefs[BLENDING_ACCURACY] ?: GsHackDefaults.BLENDING_ACCURACY_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setBlendingAccuracy(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[BLENDING_ACCURACY] = GsHackDefaults.coerceBlendingAccuracy(value)
            prefs[BLENDING_ACCURACY_USER_OVERRIDE] = true
        }
    }

    val blendingAccuracyUserOverride: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[BLENDING_ACCURACY_USER_OVERRIDE] ?: (prefs[BLENDING_ACCURACY] != null)
    }.distinctUntilChanged()

    val mediatekAngleOpenGl: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MEDIATEK_ANGLE_OPENGL] ?: false
    }.distinctUntilChanged()

    suspend fun setMediatekAngleOpenGl(enabled: Boolean) {
        context.dataStore.edit { it[MEDIATEK_ANGLE_OPENGL] = enabled }
    }

    val texturePreloading: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceTexturePreloading(
            prefs[TEXTURE_PRELOADING] ?: GsHackDefaults.TEXTURE_PRELOADING_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setTexturePreloading(value: Int) {
        context.dataStore.edit { it[TEXTURE_PRELOADING] = GsHackDefaults.coerceTexturePreloading(value) }
    }

    val textureUpscaleMode: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceTextureUpscaleMode(prefs[TEXTURE_UPSCALE_MODE] ?: GsHackDefaults.TEXTURE_UPSCALE_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setTextureUpscaleMode(value: Int) {
        context.dataStore.edit { it[TEXTURE_UPSCALE_MODE] = GsHackDefaults.coerceTextureUpscaleMode(value) }
    }

    val textureReplacementsEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_REPLACEMENTS_ENABLED] ?: false
    }.distinctUntilChanged()

    suspend fun setTextureReplacementsEnabled(enabled: Boolean) {
        context.dataStore.edit { it[TEXTURE_REPLACEMENTS_ENABLED] = enabled }
    }

    val textureReplacementsAsync: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_REPLACEMENTS_ASYNC] ?: true
    }.distinctUntilChanged()

    suspend fun setTextureReplacementsAsync(enabled: Boolean) {
        context.dataStore.edit { it[TEXTURE_REPLACEMENTS_ASYNC] = enabled }
    }

    val textureReplacementsPrecache: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_REPLACEMENTS_PRECACHE] ?: false
    }.distinctUntilChanged()

    suspend fun setTextureReplacementsPrecache(enabled: Boolean) {
        context.dataStore.edit { it[TEXTURE_REPLACEMENTS_PRECACHE] = enabled }
    }

    val textureDumpingEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_DUMPING_ENABLED] ?: false
    }.distinctUntilChanged()

    suspend fun setTextureDumpingEnabled(enabled: Boolean) {
        context.dataStore.edit { it[TEXTURE_DUMPING_ENABLED] = enabled }
    }

    val enableFxaa: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_FXAA] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableFxaa(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_FXAA] = enabled }
    }

    val sgsrMode: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[SGSR_MODE] ?: 0).coerceIn(0, 3)
    }.distinctUntilChanged()

    suspend fun setSgsrMode(value: Int) {
        context.dataStore.edit { it[SGSR_MODE] = value.coerceIn(0, 3) }
    }

    val casMode: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[CAS_MODE] ?: 0
    }.distinctUntilChanged()

    suspend fun setCasMode(value: Int) {
        context.dataStore.edit { it[CAS_MODE] = value.coerceIn(0, 2) }
    }

    val casSharpness: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[CAS_SHARPNESS] ?: 50
    }.distinctUntilChanged()

    suspend fun setCasSharpness(value: Int) {
        context.dataStore.edit { it[CAS_SHARPNESS] = value.coerceIn(0, 100) }
    }

    val tvShader: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[TV_SHADER]?.let(GsHackDefaults::coerceTvShader) ?: GsHackDefaults.TV_SHADER_DEFAULT
    }.distinctUntilChanged()

    suspend fun setTvShader(value: Int) {
        context.dataStore.edit { it[TV_SHADER] = GsHackDefaults.coerceTvShader(value) }
    }

    val pictureColors: Flow<PictureColors> = context.dataStore.data.map { it.pictureColors() }.distinctUntilChanged()

    /** Returns the colors as they are after [change]. All of them are written: one alone would take the preset from the rest. */
    suspend fun updatePictureColors(change: (PictureColors) -> PictureColors): PictureColors {
        var result = PictureColors()
        context.dataStore.edit { prefs ->
            result = change(prefs.pictureColors()).coerced()
            prefs[SHADEBOOST_ENABLED] = result.isActive
            prefs[SHADEBOOST_BRIGHTNESS] = result.brightness
            prefs[SHADEBOOST_CONTRAST] = result.contrast
            prefs[SHADEBOOST_SATURATION] = result.saturation
            prefs[SHADEBOOST_GAMMA] = result.gamma
        }
        return result
    }

    // Widescreen Patches
    val enableWidescreenPatches: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_WIDESCREEN_PATCHES] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableWidescreenPatches(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_WIDESCREEN_PATCHES] = enabled }
    }

    val enableNoInterlacingPatches: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_NO_INTERLACING_PATCHES] ?: false
    }.distinctUntilChanged()

    suspend fun setEnableNoInterlacingPatches(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_NO_INTERLACING_PATCHES] = enabled }
    }

    val deinterlaceMode: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceDeinterlaceMode(
            prefs[DEINTERLACE_MODE] ?: GsHackDefaults.DEINTERLACE_MODE_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setDeinterlaceMode(value: Int) {
        context.dataStore.edit { it[DEINTERLACE_MODE] = GsHackDefaults.coerceDeinterlaceMode(value) }
    }

    val dithering: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceDithering(prefs[DITHERING] ?: GsHackDefaults.DITHERING_DEFAULT)
    }.distinctUntilChanged()

    suspend fun setDithering(value: Int) {
        context.dataStore.edit { it[DITHERING] = GsHackDefaults.coerceDithering(value) }
    }

    val antiBlur: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ANTI_BLUR] ?: GsHackDefaults.ANTI_BLUR_DEFAULT
    }.distinctUntilChanged()

    suspend fun setAntiBlur(enabled: Boolean) {
        context.dataStore.edit { it[ANTI_BLUR] = enabled }
    }

    // Anisotropic Filtering: 0 = off, 2, 4, 8, 16
    val anisotropicFiltering: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceAnisotropicFiltering(
            prefs[ANISOTROPIC_FILTERING] ?: GsHackDefaults.ANISOTROPIC_FILTERING_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setAnisotropicFiltering(value: Int) {
        context.dataStore.edit { it[ANISOTROPIC_FILTERING] = GsHackDefaults.coerceAnisotropicFiltering(value) }
    }

    val enableHwMipmapping: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_HW_MIPMAPPING] ?: GsHackDefaults.HW_MIPMAPPING_DEFAULT
    }.distinctUntilChanged()

    suspend fun setEnableHwMipmapping(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_HW_MIPMAPPING] = enabled }
    }

    val hwRov: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[HW_ROV] ?: false
    }.distinctUntilChanged()

    suspend fun setHwRov(enabled: Boolean) {
        context.dataStore.edit { it[HW_ROV] = enabled }
    }

    val cpuSpriteRenderSize: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[CPU_SPRITE_RENDER_SIZE] ?: GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT
    }.distinctUntilChanged()

    suspend fun setCpuSpriteRenderSize(value: Int) {
        context.dataStore.edit { it[CPU_SPRITE_RENDER_SIZE] = value.coerceIn(0, 10) }
    }

    val cpuSpriteRenderLevel: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[CPU_SPRITE_RENDER_LEVEL] ?: GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT
    }.distinctUntilChanged()

    suspend fun setCpuSpriteRenderLevel(value: Int) {
        context.dataStore.edit { it[CPU_SPRITE_RENDER_LEVEL] = value.coerceIn(0, 2) }
    }

    val softwareClutRender: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[SOFTWARE_CLUT_RENDER] ?: GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT
    }.distinctUntilChanged()

    suspend fun setSoftwareClutRender(value: Int) {
        context.dataStore.edit { it[SOFTWARE_CLUT_RENDER] = value.coerceIn(0, 2) }
    }

    val gpuTargetClutMode: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[GPU_TARGET_CLUT_MODE] ?: GsHackDefaults.GPU_TARGET_CLUT_DEFAULT
    }.distinctUntilChanged()

    suspend fun setGpuTargetClutMode(value: Int) {
        context.dataStore.edit { it[GPU_TARGET_CLUT_MODE] = value.coerceIn(0, 2) }
    }

    val skipDrawStart: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[SKIP_DRAW_START] ?: 0
    }.distinctUntilChanged()

    suspend fun setSkipDrawStart(value: Int) {
        context.dataStore.edit { it[SKIP_DRAW_START] = value.coerceIn(0, 5000) }
    }

    val skipDrawEnd: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[SKIP_DRAW_END] ?: 0
    }.distinctUntilChanged()

    suspend fun setSkipDrawEnd(value: Int) {
        context.dataStore.edit { it[SKIP_DRAW_END] = value.coerceIn(0, 5000) }
    }

    val autoFlushHardware: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[AUTO_FLUSH_HARDWARE] ?: GsHackDefaults.AUTO_FLUSH_DEFAULT
    }.distinctUntilChanged()

    suspend fun setAutoFlushHardware(value: Int) {
        context.dataStore.edit { it[AUTO_FLUSH_HARDWARE] = value.coerceIn(0, 2) }
    }

    val cpuFramebufferConversion: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[CPU_FRAMEBUFFER_CONVERSION] ?: false
    }.distinctUntilChanged()

    suspend fun setCpuFramebufferConversion(enabled: Boolean) {
        context.dataStore.edit { it[CPU_FRAMEBUFFER_CONVERSION] = enabled }
    }

    val disableDepthConversion: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[DISABLE_DEPTH_CONVERSION] ?: false
    }.distinctUntilChanged()

    suspend fun setDisableDepthConversion(enabled: Boolean) {
        context.dataStore.edit { it[DISABLE_DEPTH_CONVERSION] = enabled }
    }

    val disableSafeFeatures: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[DISABLE_SAFE_FEATURES] ?: false
    }.distinctUntilChanged()

    suspend fun setDisableSafeFeatures(enabled: Boolean) {
        context.dataStore.edit { it[DISABLE_SAFE_FEATURES] = enabled }
    }

    val disableRenderFixes: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[DISABLE_RENDER_FIXES] ?: false
    }.distinctUntilChanged()

    suspend fun setDisableRenderFixes(enabled: Boolean) {
        context.dataStore.edit { it[DISABLE_RENDER_FIXES] = enabled }
    }

    val preloadFrameData: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[PRELOAD_FRAME_DATA] ?: false
    }.distinctUntilChanged()

    suspend fun setPreloadFrameData(enabled: Boolean) {
        context.dataStore.edit { it[PRELOAD_FRAME_DATA] = enabled }
    }

    val disablePartialInvalidation: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[DISABLE_PARTIAL_INVALIDATION] ?: false
    }.distinctUntilChanged()

    suspend fun setDisablePartialInvalidation(enabled: Boolean) {
        context.dataStore.edit { it[DISABLE_PARTIAL_INVALIDATION] = enabled }
    }

    val textureInsideRt: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_INSIDE_RT] ?: GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT
    }.distinctUntilChanged()

    suspend fun setTextureInsideRt(value: Int) {
        context.dataStore.edit { it[TEXTURE_INSIDE_RT] = value.coerceIn(0, 2) }
    }

    val readTargetsOnClose: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[READ_TARGETS_ON_CLOSE] ?: false
    }.distinctUntilChanged()

    suspend fun setReadTargetsOnClose(enabled: Boolean) {
        context.dataStore.edit { it[READ_TARGETS_ON_CLOSE] = enabled }
    }

    val estimateTextureRegion: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ESTIMATE_TEXTURE_REGION] ?: false
    }.distinctUntilChanged()

    suspend fun setEstimateTextureRegion(enabled: Boolean) {
        context.dataStore.edit { it[ESTIMATE_TEXTURE_REGION] = enabled }
    }

    val gpuPaletteConversion: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[GPU_PALETTE_CONVERSION] ?: false
    }.distinctUntilChanged()

    suspend fun setGpuPaletteConversion(enabled: Boolean) {
        context.dataStore.edit { it[GPU_PALETTE_CONVERSION] = enabled }
    }

    val halfPixelOffset: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[HALF_PIXEL_OFFSET] ?: GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT
    }.distinctUntilChanged()

    suspend fun setHalfPixelOffset(value: Int) {
        context.dataStore.edit { it[HALF_PIXEL_OFFSET] = value.coerceIn(0, 5) }
    }

    val nativeScaling: Flow<Int> = context.dataStore.data.map { prefs ->
        GsHackDefaults.coerceNativeScaling(
            prefs[NATIVE_SCALING] ?: GsHackDefaults.NATIVE_SCALING_DEFAULT
        )
    }.distinctUntilChanged()

    suspend fun setNativeScaling(value: Int) {
        context.dataStore.edit { it[NATIVE_SCALING] = GsHackDefaults.coerceNativeScaling(value) }
    }

    val roundSprite: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[ROUND_SPRITE] ?: GsHackDefaults.ROUND_SPRITE_DEFAULT
    }.distinctUntilChanged()

    suspend fun setRoundSprite(value: Int) {
        context.dataStore.edit { it[ROUND_SPRITE] = value.coerceIn(0, 2) }
    }

    val bilinearUpscale: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[BILINEAR_UPSCALE] ?: GsHackDefaults.BILINEAR_UPSCALE_DEFAULT
    }.distinctUntilChanged()

    suspend fun setBilinearUpscale(value: Int) {
        context.dataStore.edit { it[BILINEAR_UPSCALE] = value.coerceIn(0, 2) }
    }

    val textureOffsetX: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_OFFSET_X] ?: 0
    }.distinctUntilChanged()

    suspend fun setTextureOffsetX(value: Int) {
        context.dataStore.edit { it[TEXTURE_OFFSET_X] = value.coerceIn(-4096, 4096) }
    }

    val textureOffsetY: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[TEXTURE_OFFSET_Y] ?: 0
    }.distinctUntilChanged()

    suspend fun setTextureOffsetY(value: Int) {
        context.dataStore.edit { it[TEXTURE_OFFSET_Y] = value.coerceIn(-4096, 4096) }
    }

    val alignSprite: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ALIGN_SPRITE] ?: false
    }.distinctUntilChanged()

    suspend fun setAlignSprite(enabled: Boolean) {
        context.dataStore.edit { it[ALIGN_SPRITE] = enabled }
    }

    val mergeSprite: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MERGE_SPRITE] ?: false
    }.distinctUntilChanged()

    suspend fun setMergeSprite(enabled: Boolean) {
        context.dataStore.edit { it[MERGE_SPRITE] = enabled }
    }

    val forceEvenSpritePosition: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[FORCE_EVEN_SPRITE_POSITION] ?: false
    }.distinctUntilChanged()

    suspend fun setForceEvenSpritePosition(enabled: Boolean) {
        context.dataStore.edit { it[FORCE_EVEN_SPRITE_POSITION] = enabled }
    }

    val nativePaletteDraw: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[NATIVE_PALETTE_DRAW] ?: false
    }.distinctUntilChanged()

    suspend fun setNativePaletteDraw(enabled: Boolean) {
        context.dataStore.edit { it[NATIVE_PALETTE_DRAW] = enabled }
    }

    val performancePreset: Flow<Int> = context.dataStore.data.map { prefs ->
        prefs[PERFORMANCE_PRESET] ?: PerformancePresets.CUSTOM
    }.distinctUntilChanged()

    suspend fun setPerformancePreset(value: Int) {
        context.dataStore.edit { it[PERFORMANCE_PRESET] = value }
    }

    // Gamepad auto-detect
    val enableAutoGamepad: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[ENABLE_AUTO_GAMEPAD] ?: true
    }.distinctUntilChanged()

    suspend fun setEnableAutoGamepad(enabled: Boolean) {
        context.dataStore.edit { it[ENABLE_AUTO_GAMEPAD] = enabled }
    }

    val preferExternalGamepadPlayerOne: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE] ?: DEFAULT_PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE
    }.distinctUntilChanged()

    suspend fun setPreferExternalGamepadPlayerOne(enabled: Boolean) {
        context.dataStore.edit { it[PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE] = enabled }
    }

    // Hide overlay when gamepad connected
    val hideOverlayOnGamepad: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[HIDE_OVERLAY_ON_GAMEPAD] ?: true
    }.distinctUntilChanged()

    suspend fun setHideOverlayOnGamepad(enabled: Boolean) {
        context.dataStore.edit { it[HIDE_OVERLAY_ON_GAMEPAD] = enabled }
    }

    // Deliver touch and stick moves unbatched (fast control response)
    val fastControlResponse: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[FAST_CONTROL_RESPONSE] ?: false
    }.distinctUntilChanged()

    suspend fun setFastControlResponse(enabled: Boolean) {
        context.dataStore.edit { it[FAST_CONTROL_RESPONSE] = enabled }
    }

    val gamepadBindingsByPad: Flow<Map<Int, Map<String, Int>>> = context.dataStore.data.map { prefs ->
        decodeGamepadBindingsByPad(prefs[GAMEPAD_BINDINGS])
    }.distinctUntilChanged()

    suspend fun setGamepadBinding(padIndex: Int, actionId: String, keyCode: Int) {
        context.dataStore.edit { prefs ->
            updateGamepadBindingsForPad(prefs, padIndex) { updated ->
                val assigned = GamepadBindingRules.assign(updated, actionId, keyCode)
                updated.clear()
                updated.putAll(assigned)
            }
        }
    }

    suspend fun clearGamepadBinding(padIndex: Int, actionId: String) {
        context.dataStore.edit { prefs ->
            updateGamepadBindingsForPad(prefs, padIndex) { updated ->
                updated.remove(actionId)
            }
        }
    }

    suspend fun resetGamepadBindingsForPad(padIndex: Int) {
        context.dataStore.edit { prefs ->
            updateGamepadBindingsForPad(prefs, padIndex) { updated ->
                updated.clear()
            }
        }
    }

    val keyboardMouseSettings: Flow<KeyboardMouseSettings> = context.dataStore.data.map { prefs ->
        KeyboardMouseSettings(
            keyboardEnabled = prefs[KEYBOARD_ENABLED] ?: true,
            mouseEnabled = prefs[MOUSE_ENABLED] ?: true,
            keyboardTargetPad = (prefs[KEYBOARD_TARGET_PAD] ?: 0).coerceIn(0, 1),
            mouseTargetPad = (prefs[MOUSE_TARGET_PAD] ?: 0).coerceIn(0, 1),
            keyboardBindingsByPad = decodeGamepadBindingsByPad(prefs[KEYBOARD_BINDINGS]),
            mouseBindingsByPad = decodeGamepadBindingsByPad(prefs[MOUSE_BINDINGS]),
            mouseAimMode = (prefs[MOUSE_AIM_MODE] ?: MOUSE_AIM_OFF)
                .coerceIn(MOUSE_AIM_OFF, MOUSE_AIM_LEFT_STICK),
            mouseSensitivity = (prefs[MOUSE_SENSITIVITY] ?: DEFAULT_MOUSE_SENSITIVITY)
                .coerceIn(MOUSE_SENSITIVITY_MIN, MOUSE_SENSITIVITY_MAX),
            mouseVerticalSensitivity =
                (prefs[MOUSE_VERTICAL_SENSITIVITY] ?: DEFAULT_MOUSE_VERTICAL_SENSITIVITY)
                    .coerceIn(MOUSE_VERTICAL_SENSITIVITY_MIN, MOUSE_VERTICAL_SENSITIVITY_MAX),
            mouseSmoothing = (prefs[MOUSE_SMOOTHING] ?: DEFAULT_MOUSE_SMOOTHING)
                .coerceIn(MOUSE_SMOOTHING_MIN, MOUSE_SMOOTHING_MAX),
            mouseAimDeadzone = (prefs[MOUSE_AIM_DEADZONE] ?: DEFAULT_MOUSE_DEADZONE)
                .coerceIn(MOUSE_DEADZONE_MIN, MOUSE_DEADZONE_MAX),
            mouseInvertX = prefs[MOUSE_INVERT_X] ?: false,
            mouseInvertY = prefs[MOUSE_INVERT_Y] ?: false,
            mouseCaptureCursor = prefs[MOUSE_CAPTURE_CURSOR] ?: true,
            mouseLeftHanded = prefs[MOUSE_LEFT_HANDED] ?: false,
            mouseWheelMode = (prefs[MOUSE_WHEEL_MODE] ?: MOUSE_WHEEL_OFF)
                .coerceIn(MOUSE_WHEEL_OFF, MOUSE_WHEEL_SHOULDERS),
            mouseWheelPulseMs = (prefs[MOUSE_WHEEL_PULSE_MS] ?: DEFAULT_MOUSE_WHEEL_PULSE_MS)
                .coerceIn(MOUSE_WHEEL_PULSE_MIN_MS, MOUSE_WHEEL_PULSE_MAX_MS)
        )
    }.distinctUntilChanged()

    suspend fun setKeyboardMouseSettings(settings: KeyboardMouseSettings) {
        context.dataStore.edit { prefs ->
            prefs[KEYBOARD_ENABLED] = settings.keyboardEnabled
            prefs[MOUSE_ENABLED] = settings.mouseEnabled
            prefs[KEYBOARD_TARGET_PAD] = settings.keyboardTargetPad.coerceIn(0, 1)
            prefs[MOUSE_TARGET_PAD] = settings.mouseTargetPad.coerceIn(0, 1)
            if (settings.keyboardBindingsByPad.isEmpty()) {
                prefs.remove(KEYBOARD_BINDINGS)
            } else {
                prefs[KEYBOARD_BINDINGS] = encodeGamepadBindingsByPad(settings.keyboardBindingsByPad)
            }
            if (settings.mouseBindingsByPad.isEmpty()) {
                prefs.remove(MOUSE_BINDINGS)
            } else {
                prefs[MOUSE_BINDINGS] = encodeGamepadBindingsByPad(settings.mouseBindingsByPad)
            }
            prefs[MOUSE_AIM_MODE] = settings.mouseAimMode.coerceIn(MOUSE_AIM_OFF, MOUSE_AIM_LEFT_STICK)
            prefs[MOUSE_SENSITIVITY] = settings.mouseSensitivity
                .coerceIn(MOUSE_SENSITIVITY_MIN, MOUSE_SENSITIVITY_MAX)
            prefs[MOUSE_VERTICAL_SENSITIVITY] = settings.mouseVerticalSensitivity
                .coerceIn(MOUSE_VERTICAL_SENSITIVITY_MIN, MOUSE_VERTICAL_SENSITIVITY_MAX)
            prefs[MOUSE_SMOOTHING] = settings.mouseSmoothing
                .coerceIn(MOUSE_SMOOTHING_MIN, MOUSE_SMOOTHING_MAX)
            prefs[MOUSE_AIM_DEADZONE] = settings.mouseAimDeadzone
                .coerceIn(MOUSE_DEADZONE_MIN, MOUSE_DEADZONE_MAX)
            prefs[MOUSE_INVERT_X] = settings.mouseInvertX
            prefs[MOUSE_INVERT_Y] = settings.mouseInvertY
            prefs[MOUSE_CAPTURE_CURSOR] = settings.mouseCaptureCursor
            prefs[MOUSE_LEFT_HANDED] = settings.mouseLeftHanded
            prefs[MOUSE_WHEEL_MODE] = settings.mouseWheelMode
                .coerceIn(MOUSE_WHEEL_OFF, MOUSE_WHEEL_SHOULDERS)
            prefs[MOUSE_WHEEL_PULSE_MS] = settings.mouseWheelPulseMs
                .coerceIn(MOUSE_WHEEL_PULSE_MIN_MS, MOUSE_WHEEL_PULSE_MAX_MS)
        }
    }

    val keyboardEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[KEYBOARD_ENABLED] ?: true
    }.distinctUntilChanged()

    suspend fun setKeyboardEnabled(enabled: Boolean) {
        context.dataStore.edit { it[KEYBOARD_ENABLED] = enabled }
    }

    val mouseEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MOUSE_ENABLED] ?: true
    }.distinctUntilChanged()

    suspend fun setMouseEnabled(enabled: Boolean) {
        context.dataStore.edit { it[MOUSE_ENABLED] = enabled }
    }

    val keyboardTargetPad: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[KEYBOARD_TARGET_PAD] ?: 0).coerceIn(0, 1)
    }.distinctUntilChanged()

    suspend fun setKeyboardTargetPad(padIndex: Int) {
        context.dataStore.edit { it[KEYBOARD_TARGET_PAD] = padIndex.coerceIn(0, 1) }
    }

    val mouseTargetPad: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_TARGET_PAD] ?: 0).coerceIn(0, 1)
    }.distinctUntilChanged()

    suspend fun setMouseTargetPad(padIndex: Int) {
        context.dataStore.edit { it[MOUSE_TARGET_PAD] = padIndex.coerceIn(0, 1) }
    }

    val keyboardBindingsByPad: Flow<Map<Int, Map<String, Int>>> = context.dataStore.data.map { prefs ->
        decodeGamepadBindingsByPad(prefs[KEYBOARD_BINDINGS])
    }.distinctUntilChanged()

    suspend fun setKeyboardBinding(padIndex: Int, actionId: String, keyCode: Int) {
        context.dataStore.edit { prefs ->
            updateKeyboardMouseBindingsForPad(prefs, KEYBOARD_BINDINGS, padIndex) { updated ->
                val assigned = KeyboardMouseBindings.assign(updated, actionId, keyCode)
                updated.clear()
                updated.putAll(assigned)
            }
        }
    }

    suspend fun clearKeyboardBinding(padIndex: Int, actionId: String) {
        context.dataStore.edit { prefs ->
            updateKeyboardMouseBindingsForPad(prefs, KEYBOARD_BINDINGS, padIndex) { updated ->
                val cleared = KeyboardMouseBindings.clear(updated, actionId)
                updated.clear()
                updated.putAll(cleared)
            }
        }
    }

    suspend fun resetKeyboardBindingsForPad(padIndex: Int) {
        context.dataStore.edit { prefs ->
            updateKeyboardMouseBindingsForPad(prefs, KEYBOARD_BINDINGS, padIndex) { updated ->
                updated.clear()
            }
        }
    }

    val mouseBindingsByPad: Flow<Map<Int, Map<String, Int>>> = context.dataStore.data.map { prefs ->
        decodeGamepadBindingsByPad(prefs[MOUSE_BINDINGS])
    }.distinctUntilChanged()

    suspend fun setMouseBinding(padIndex: Int, actionId: String, button: Int) {
        context.dataStore.edit { prefs ->
            updateKeyboardMouseBindingsForPad(prefs, MOUSE_BINDINGS, padIndex) { updated ->
                val assigned = KeyboardMouseBindings.assign(updated, actionId, button)
                updated.clear()
                updated.putAll(assigned)
            }
        }
    }

    suspend fun clearMouseBinding(padIndex: Int, actionId: String) {
        context.dataStore.edit { prefs ->
            updateKeyboardMouseBindingsForPad(prefs, MOUSE_BINDINGS, padIndex) { updated ->
                val cleared = KeyboardMouseBindings.clear(updated, actionId)
                updated.clear()
                updated.putAll(cleared)
            }
        }
    }

    suspend fun resetMouseBindingsForPad(padIndex: Int) {
        context.dataStore.edit { prefs ->
            updateKeyboardMouseBindingsForPad(prefs, MOUSE_BINDINGS, padIndex) { updated ->
                updated.clear()
            }
        }
    }

    val mouseAimMode: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_AIM_MODE] ?: MOUSE_AIM_OFF).coerceIn(MOUSE_AIM_OFF, MOUSE_AIM_LEFT_STICK)
    }.distinctUntilChanged()

    suspend fun setMouseAimMode(mode: Int) {
        context.dataStore.edit {
            it[MOUSE_AIM_MODE] = mode.coerceIn(MOUSE_AIM_OFF, MOUSE_AIM_LEFT_STICK)
        }
    }

    val mouseSensitivity: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_SENSITIVITY] ?: DEFAULT_MOUSE_SENSITIVITY)
            .coerceIn(MOUSE_SENSITIVITY_MIN, MOUSE_SENSITIVITY_MAX)
    }.distinctUntilChanged()

    suspend fun setMouseSensitivity(value: Int) {
        context.dataStore.edit {
            it[MOUSE_SENSITIVITY] = value.coerceIn(MOUSE_SENSITIVITY_MIN, MOUSE_SENSITIVITY_MAX)
        }
    }

    val mouseVerticalSensitivity: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_VERTICAL_SENSITIVITY] ?: DEFAULT_MOUSE_VERTICAL_SENSITIVITY)
            .coerceIn(MOUSE_VERTICAL_SENSITIVITY_MIN, MOUSE_VERTICAL_SENSITIVITY_MAX)
    }.distinctUntilChanged()

    suspend fun setMouseVerticalSensitivity(value: Int) {
        context.dataStore.edit {
            it[MOUSE_VERTICAL_SENSITIVITY] = value.coerceIn(
                MOUSE_VERTICAL_SENSITIVITY_MIN,
                MOUSE_VERTICAL_SENSITIVITY_MAX
            )
        }
    }

    val mouseSmoothing: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_SMOOTHING] ?: DEFAULT_MOUSE_SMOOTHING)
            .coerceIn(MOUSE_SMOOTHING_MIN, MOUSE_SMOOTHING_MAX)
    }.distinctUntilChanged()

    suspend fun setMouseSmoothing(value: Int) {
        context.dataStore.edit {
            it[MOUSE_SMOOTHING] = value.coerceIn(MOUSE_SMOOTHING_MIN, MOUSE_SMOOTHING_MAX)
        }
    }

    val mouseAimDeadzone: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_AIM_DEADZONE] ?: DEFAULT_MOUSE_DEADZONE)
            .coerceIn(MOUSE_DEADZONE_MIN, MOUSE_DEADZONE_MAX)
    }.distinctUntilChanged()

    suspend fun setMouseAimDeadzone(value: Int) {
        context.dataStore.edit {
            it[MOUSE_AIM_DEADZONE] = value.coerceIn(MOUSE_DEADZONE_MIN, MOUSE_DEADZONE_MAX)
        }
    }

    val mouseWheelPulseMs: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_WHEEL_PULSE_MS] ?: DEFAULT_MOUSE_WHEEL_PULSE_MS)
            .coerceIn(MOUSE_WHEEL_PULSE_MIN_MS, MOUSE_WHEEL_PULSE_MAX_MS)
    }.distinctUntilChanged()

    suspend fun setMouseWheelPulseMs(value: Int) {
        context.dataStore.edit {
            it[MOUSE_WHEEL_PULSE_MS] = value.coerceIn(
                MOUSE_WHEEL_PULSE_MIN_MS,
                MOUSE_WHEEL_PULSE_MAX_MS
            )
        }
    }

    val mouseInvertX: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MOUSE_INVERT_X] ?: false
    }.distinctUntilChanged()

    suspend fun setMouseInvertX(enabled: Boolean) {
        context.dataStore.edit { it[MOUSE_INVERT_X] = enabled }
    }

    val mouseInvertY: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MOUSE_INVERT_Y] ?: false
    }.distinctUntilChanged()

    suspend fun setMouseInvertY(enabled: Boolean) {
        context.dataStore.edit { it[MOUSE_INVERT_Y] = enabled }
    }

    val mouseCaptureCursor: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MOUSE_CAPTURE_CURSOR] ?: true
    }.distinctUntilChanged()

    suspend fun setMouseCaptureCursor(enabled: Boolean) {
        context.dataStore.edit { it[MOUSE_CAPTURE_CURSOR] = enabled }
    }

    val mouseLeftHanded: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[MOUSE_LEFT_HANDED] ?: false
    }.distinctUntilChanged()

    suspend fun setMouseLeftHanded(enabled: Boolean) {
        context.dataStore.edit { it[MOUSE_LEFT_HANDED] = enabled }
    }

    val mouseWheelMode: Flow<Int> = context.dataStore.data.map { prefs ->
        (prefs[MOUSE_WHEEL_MODE] ?: MOUSE_WHEEL_OFF)
            .coerceIn(MOUSE_WHEEL_OFF, MOUSE_WHEEL_SHOULDERS)
    }.distinctUntilChanged()

    suspend fun setMouseWheelMode(mode: Int) {
        context.dataStore.edit {
            it[MOUSE_WHEEL_MODE] = mode.coerceIn(MOUSE_WHEEL_OFF, MOUSE_WHEEL_SHOULDERS)
        }
    }

    val gamepadDeviceAssignments: Flow<Map<Int, String>> = context.dataStore.data.map { prefs ->
        decodeGamepadDeviceAssignments(prefs[GAMEPAD_DEVICE_ASSIGNMENTS])
    }.distinctUntilChanged()

    suspend fun setGamepadDeviceAssignment(padIndex: Int, deviceKey: String?) {
        context.dataStore.edit { prefs ->
            val normalizedPadIndex = normalizeGamepadPadIndex(padIndex)
            val updated = decodeGamepadDeviceAssignments(prefs[GAMEPAD_DEVICE_ASSIGNMENTS]).toMutableMap()
            if (deviceKey.isNullOrBlank()) {
                updated.remove(normalizedPadIndex)
            } else {
                updated.entries.removeAll { it.value == deviceKey }
                updated[normalizedPadIndex] = deviceKey
            }
            if (updated.isEmpty()) {
                prefs.remove(GAMEPAD_DEVICE_ASSIGNMENTS)
            } else {
                prefs[GAMEPAD_DEVICE_ASSIGNMENTS] = encodeGamepadDeviceAssignments(updated)
            }
        }
    }

    val ignoredGamepadDevices: Flow<Set<String>> = context.dataStore.data.map { prefs ->
        decodeIgnoredGamepadDevices(prefs[GAMEPAD_IGNORED_DEVICES])
    }.distinctUntilChanged()

    suspend fun setGamepadDeviceIgnored(deviceKey: String, ignored: Boolean) {
        if (deviceKey.isBlank()) return
        context.dataStore.edit { prefs ->
            val updated = decodeIgnoredGamepadDevices(prefs[GAMEPAD_IGNORED_DEVICES]).toMutableSet()
            if (ignored) updated.add(deviceKey) else updated.remove(deviceKey)
            if (updated.isEmpty()) {
                prefs.remove(GAMEPAD_IGNORED_DEVICES)
            } else {
                prefs[GAMEPAD_IGNORED_DEVICES] = encodeIgnoredGamepadDevices(updated)
            }
        }
    }

    suspend fun resetGamepadDeviceAssignments() {
        context.dataStore.edit { prefs ->
            prefs.remove(GAMEPAD_DEVICE_ASSIGNMENTS)
            prefs.remove(GAMEPAD_IGNORED_DEVICES)
        }
    }

    // Floating quick save/load buttons
    val floatingQuickActionsEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[FLOATING_QUICK_ACTIONS_ENABLED] ?: false
    }.distinctUntilChanged()

    suspend fun setFloatingQuickActionsEnabled(enabled: Boolean) {
        context.dataStore.edit { it[FLOATING_QUICK_ACTIONS_ENABLED] = enabled }
    }

    val floatingQuickSavePosition: Flow<Pair<Float, Float>> = context.dataStore.data.map { prefs ->
        sanitizeFloatingQuickActionPosition(
            parseOffsetStr(
                prefs[FLOATING_QUICK_SAVE_POSITION],
                DEFAULT_FLOATING_QUICK_SAVE_POSITION_X to DEFAULT_FLOATING_QUICK_SAVE_POSITION_Y
            )
        )
    }.distinctUntilChanged()

    suspend fun setFloatingQuickSavePosition(x: Float, y: Float) {
        context.dataStore.edit { prefs ->
            prefs[FLOATING_QUICK_SAVE_POSITION] = formatOffsetStr(
                x.coerceIn(FLOATING_QUICK_ACTION_MIN, FLOATING_QUICK_ACTION_MAX),
                y.coerceIn(FLOATING_QUICK_ACTION_MIN, FLOATING_QUICK_ACTION_MAX)
            )
        }
    }

    val floatingQuickLoadPosition: Flow<Pair<Float, Float>> = context.dataStore.data.map { prefs ->
        sanitizeFloatingQuickActionPosition(
            parseOffsetStr(
                prefs[FLOATING_QUICK_LOAD_POSITION],
                DEFAULT_FLOATING_QUICK_LOAD_POSITION_X to DEFAULT_FLOATING_QUICK_LOAD_POSITION_Y
            )
        )
    }.distinctUntilChanged()

    suspend fun setFloatingQuickLoadPosition(x: Float, y: Float) {
        context.dataStore.edit { prefs ->
            prefs[FLOATING_QUICK_LOAD_POSITION] = formatOffsetStr(
                x.coerceIn(FLOATING_QUICK_ACTION_MIN, FLOATING_QUICK_ACTION_MAX),
                y.coerceIn(FLOATING_QUICK_ACTION_MIN, FLOATING_QUICK_ACTION_MAX)
            )
        }
    }

    private fun sanitizeFloatingQuickActionPosition(position: Pair<Float, Float>): Pair<Float, Float> {
        return position.first.coerceIn(FLOATING_QUICK_ACTION_MIN, FLOATING_QUICK_ACTION_MAX) to
            position.second.coerceIn(FLOATING_QUICK_ACTION_MIN, FLOATING_QUICK_ACTION_MAX)
    }

    // Screen orientation
    val orientationLock: Flow<Int> = context.dataStore.data.map { prefs ->
        normalizeOrientationLock(prefs[ORIENTATION_LOCK])
    }.distinctUntilChanged()

    suspend fun setOrientationLock(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[ORIENTATION_LOCK] = normalizeOrientationLock(value)
        }
    }

    val emulationAllowsBothOrientations: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[EMULATION_ALLOWS_BOTH_ORIENTATIONS] ?: false
    }.distinctUntilChanged()

    suspend fun setEmulationAllowsBothOrientations(enabled: Boolean) {
        context.dataStore.edit { it[EMULATION_ALLOWS_BOTH_ORIENTATIONS] = enabled }
    }

    // Manual game serial overrides (keyed by game path)
    val gameSerialEditingEnabled: Flow<Boolean> = context.dataStore.data.map { prefs ->
        prefs[GAME_SERIAL_EDITING_ENABLED] ?: false
    }.distinctUntilChanged()

    suspend fun setGameSerialEditingEnabled(enabled: Boolean) {
        context.dataStore.edit { it[GAME_SERIAL_EDITING_ENABLED] = enabled }
    }

    val gameSerialOverrides: Flow<Map<String, String>> = context.dataStore.data.map { prefs ->
        decodeGameSerialOverrides(prefs[GAME_SERIAL_OVERRIDES])
    }.distinctUntilChanged()

    fun getGameSerialOverridesSync(): Map<String, String> = kotlinx.coroutines.runBlocking {
        context.dataStore.data
            .map { prefs -> decodeGameSerialOverrides(prefs[GAME_SERIAL_OVERRIDES]) }
            .first()
    }

    fun getGameSerialOverrideSync(gamePath: String): String? {
        if (gamePath.isBlank()) return null
        return getGameSerialOverridesSync()[gamePath]
    }

    suspend fun setGameSerialOverride(gamePath: String, serial: String?) {
        if (gamePath.isBlank()) return
        context.dataStore.edit { prefs ->
            val overrides = decodeGameSerialOverrides(prefs[GAME_SERIAL_OVERRIDES]).toMutableMap()
            val normalized = serial?.trim()?.takeIf { it.isNotBlank() }
            if (normalized == null) {
                overrides.remove(gamePath)
            } else {
                overrides[gamePath] = normalized
            }
            prefs[GAME_SERIAL_OVERRIDES] = encodeGameSerialOverrides(overrides)
        }
    }

    private fun decodeGameSerialOverrides(raw: String?): Map<String, String> {
        if (raw.isNullOrBlank()) return emptyMap()
        return runCatching {
            val json = JSONObject(raw)
            buildMap {
                json.keys().forEach { key ->
                    val value = json.optString(key).trim()
                    if (key.isNotBlank() && value.isNotBlank()) put(key, value)
                }
            }
        }.getOrDefault(emptyMap())
    }

    private fun encodeGameSerialOverrides(overrides: Map<String, String>): String {
        return JSONObject().apply {
            overrides.toSortedMap().forEach { (path, serial) -> put(path, serial) }
        }.toString()
    }

    // Custom Layout Offsets
    private fun parseOffsetStr(raw: String?, default: Pair<Float, Float> = 0f to 0f): Pair<Float, Float> {
        if (raw.isNullOrBlank()) return default
        val parts = raw.split(",")
        if (parts.size != 2) return default
        return (parts[0].toFloatOrNull() ?: default.first) to (parts[1].toFloatOrNull() ?: default.second)
    }

    private fun formatOffsetStr(x: Float, y: Float): String = "$x,$y"

    private fun migrateGlobalStickSurfaceMode(prefs: MutablePreferences) {
        if (prefs[STICK_SURFACE_MODE] == true) {
            val stickScale = (prefs[STICK_SCALE] ?: OVERLAY_CONTROL_SCALE_DEFAULT)
                .coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX)
            val defaults = defaultOverlayControlLayouts(stickScale)
            val layouts = decodeControlLayouts(prefs[CONTROL_LAYOUTS]).toMutableMap()
            listOf("left_stick", "right_stick").forEach { id ->
                val current = layouts[id] ?: defaults[id] ?: OverlayControlLayout(scale = stickScale)
                layouts[id] = current.copy(surfaceOnly = true)
            }
            encodeControlLayouts(layouts)?.let { prefs[CONTROL_LAYOUTS] = it }
        }
        prefs.remove(STICK_SURFACE_MODE)
    }

    val dpadOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[DPAD_OFFSET], DEFAULT_DPAD_OFFSET_X to DEFAULT_DPAD_OFFSET_Y)
    }.distinctUntilChanged()
    val lstickOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[LSTICK_OFFSET], DEFAULT_LSTICK_OFFSET_X to DEFAULT_LSTICK_OFFSET_Y)
    }.distinctUntilChanged()
    val rstickOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[RSTICK_OFFSET], DEFAULT_RSTICK_OFFSET_X to DEFAULT_RSTICK_OFFSET_Y)
    }.distinctUntilChanged()
    val actionOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[ACTION_OFFSET], DEFAULT_ACTION_OFFSET_X to DEFAULT_ACTION_OFFSET_Y)
    }.distinctUntilChanged()
    val lbtnOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[LBTN_OFFSET], DEFAULT_LBTN_OFFSET_X to DEFAULT_LBTN_OFFSET_Y)
    }.distinctUntilChanged()
    val rbtnOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[RBTN_OFFSET], DEFAULT_RBTN_OFFSET_X to DEFAULT_RBTN_OFFSET_Y)
    }.distinctUntilChanged()
    val centerOffset: Flow<Pair<Float, Float>> = context.dataStore.data.map {
        parseOffsetStr(it[CENTER_OFFSET], DEFAULT_CENTER_OFFSET_X to DEFAULT_CENTER_OFFSET_Y)
    }.distinctUntilChanged()
    
    val stickScale: Flow<Int> = context.dataStore.data.map {
        (it[STICK_SCALE] ?: OVERLAY_CONTROL_SCALE_DEFAULT)
            .coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX)
    }.distinctUntilChanged()

    val leftStickSensitivity: Flow<Int> = context.dataStore.data.map { it[LEFT_STICK_SENSITIVITY] ?: 100 }
        .distinctUntilChanged()

    suspend fun setLeftStickSensitivity(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[LEFT_STICK_SENSITIVITY] = value.coerceIn(50, 200)
        }
    }

    val rightStickSensitivity: Flow<Int> = context.dataStore.data.map { it[RIGHT_STICK_SENSITIVITY] ?: 100 }
        .distinctUntilChanged()

    suspend fun setRightStickSensitivity(value: Int) {
        context.dataStore.edit { prefs ->
            prefs[RIGHT_STICK_SENSITIVITY] = value.coerceIn(50, 200)
        }
    }

    val invertLeftStick: Flow<Boolean> = context.dataStore.data.map { it[INVERT_LEFT_STICK] ?: false }
        .distinctUntilChanged()

    suspend fun setInvertLeftStick(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[INVERT_LEFT_STICK] = enabled
        }
    }

    val invertRightStick: Flow<Boolean> = context.dataStore.data.map { it[INVERT_RIGHT_STICK] ?: false }
        .distinctUntilChanged()

    suspend fun setInvertRightStick(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[INVERT_RIGHT_STICK] = enabled
        }
    }

    val invertLeftStickHorizontal: Flow<Boolean> = context.dataStore.data.map { it[INVERT_LEFT_STICK_HORIZONTAL] ?: false }
        .distinctUntilChanged()

    suspend fun setInvertLeftStickHorizontal(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[INVERT_LEFT_STICK_HORIZONTAL] = enabled
        }
    }

    val leftStickAsDpad: Flow<Boolean> = context.dataStore.data.map { it[LEFT_STICK_AS_DPAD] ?: false }
        .distinctUntilChanged()

    suspend fun setLeftStickAsDpad(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[LEFT_STICK_AS_DPAD] = enabled
        }
    }

    val invertRightStickHorizontal: Flow<Boolean> = context.dataStore.data.map { it[INVERT_RIGHT_STICK_HORIZONTAL] ?: false }
        .distinctUntilChanged()

    suspend fun setInvertRightStickHorizontal(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[INVERT_RIGHT_STICK_HORIZONTAL] = enabled
        }
    }

    suspend fun setControlsLayout(
        dpadX: Float, dpadY: Float,
        lstickX: Float, lstickY: Float,
        rstickX: Float, rstickY: Float,
        actionX: Float, actionY: Float,
        lbtnX: Float, lbtnY: Float,
        rbtnX: Float, rbtnY: Float,
        centerX: Float, centerY: Float,
        stickScaleVal: Int,
        controlLayouts: Map<String, OverlayControlLayout> = emptyMap()
    ) {
        context.dataStore.edit { prefs ->
            prefs[DPAD_OFFSET] = formatOffsetStr(dpadX, dpadY)
            prefs[LSTICK_OFFSET] = formatOffsetStr(lstickX, lstickY)
            prefs[RSTICK_OFFSET] = formatOffsetStr(rstickX, rstickY)
            prefs[ACTION_OFFSET] = formatOffsetStr(actionX, actionY)
            prefs[LBTN_OFFSET] = formatOffsetStr(lbtnX, lbtnY)
            prefs[RBTN_OFFSET] = formatOffsetStr(rbtnX, rbtnY)
            prefs[CENTER_OFFSET] = formatOffsetStr(centerX, centerY)
            prefs[STICK_SCALE] = stickScaleVal.coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX)
            prefs[OVERLAY_LAYOUT_VERSION] = CURRENT_OVERLAY_LAYOUT_VERSION
            encodeControlLayouts(controlLayouts)?.let { prefs[CONTROL_LAYOUTS] = it } ?: prefs.remove(CONTROL_LAYOUTS)
        }
    }

    suspend fun resetControlsLayout() {
        context.dataStore.edit { prefs ->
            prefs.remove(DPAD_OFFSET)
            prefs.remove(LSTICK_OFFSET)
            prefs.remove(RSTICK_OFFSET)
            prefs.remove(ACTION_OFFSET)
            prefs.remove(LBTN_OFFSET)
            prefs.remove(RBTN_OFFSET)
            prefs.remove(CENTER_OFFSET)
            prefs.remove(STICK_SCALE)
            prefs.remove(STICK_SURFACE_MODE)
            prefs.remove(CONTROL_LAYOUTS)
            prefs[OVERLAY_LAYOUT_VERSION] = CURRENT_OVERLAY_LAYOUT_VERSION
        }
    }

    suspend fun migrateOverlayLayoutIfNeeded() {
        context.dataStore.edit { prefs ->
            val currentVersion = prefs[OVERLAY_LAYOUT_VERSION] ?: 0
            if (currentVersion >= CURRENT_OVERLAY_LAYOUT_VERSION) return@edit

            if (currentVersion < 10) {
                prefs.remove(DPAD_OFFSET)
                prefs.remove(LSTICK_OFFSET)
                prefs.remove(RSTICK_OFFSET)
                prefs.remove(ACTION_OFFSET)
                prefs.remove(LBTN_OFFSET)
                prefs.remove(RBTN_OFFSET)
                prefs.remove(CENTER_OFFSET)
                prefs.remove(STICK_SCALE)
                prefs.remove(LEFT_STICK_SENSITIVITY)
                prefs.remove(RIGHT_STICK_SENSITIVITY)
                prefs.remove(TOUCHSCREEN_RIGHT_STICK_SENSITIVITY)
                prefs.remove(TOUCHSCREEN_LEFT_STICK)
                prefs.remove(TOUCHSCREEN_LEFT_STICK_SENSITIVITY)
                prefs.remove(STICK_SURFACE_MODE)
                prefs.remove(CONTROL_LAYOUTS)
            } else {
                val savedLeftStickOffset = parseOffsetStr(
                    prefs[LSTICK_OFFSET],
                    LEGACY_DEFAULT_LSTICK_OFFSET_X to LEGACY_DEFAULT_LSTICK_OFFSET_Y
                )
                if (savedLeftStickOffset == (LEGACY_DEFAULT_LSTICK_OFFSET_X to LEGACY_DEFAULT_LSTICK_OFFSET_Y)) {
                    prefs[LSTICK_OFFSET] = formatOffsetStr(DEFAULT_LSTICK_OFFSET_X, DEFAULT_LSTICK_OFFSET_Y)
                }
            }
            if (currentVersion >= 11) {
                val savedDpadOffset = parseOffsetStr(
                    prefs[DPAD_OFFSET],
                    PREVIOUS_DEFAULT_DPAD_OFFSET_X - LEFT_SIDE_LAYOUT_SHIFT_X to DEFAULT_DPAD_OFFSET_Y
                )
                val savedLstickOffset = parseOffsetStr(
                    prefs[LSTICK_OFFSET],
                    PREVIOUS_DEFAULT_LSTICK_OFFSET_X - LEFT_SIDE_LAYOUT_SHIFT_X to DEFAULT_LSTICK_OFFSET_Y
                )
                prefs[DPAD_OFFSET] = formatOffsetStr(savedDpadOffset.first + LEFT_SIDE_LAYOUT_SHIFT_X, savedDpadOffset.second)
                prefs[LSTICK_OFFSET] = formatOffsetStr(savedLstickOffset.first + LEFT_SIDE_LAYOUT_SHIFT_X, savedLstickOffset.second)
            }
            if (currentVersion < 13) {
                val savedDpadOffset = parseOffsetStr(
                    prefs[DPAD_OFFSET],
                    DEFAULT_DPAD_OFFSET_X to DEFAULT_DPAD_OFFSET_Y
                )
                val savedLstickOffset = parseOffsetStr(
                    prefs[LSTICK_OFFSET],
                    DEFAULT_LSTICK_OFFSET_X to DEFAULT_LSTICK_OFFSET_Y
                )
                if (savedDpadOffset == (PREVIOUS_DEFAULT_DPAD_OFFSET_X + LEFT_SIDE_LAYOUT_SHIFT_X to DEFAULT_DPAD_OFFSET_Y) ||
                    savedDpadOffset == (12f to DEFAULT_DPAD_OFFSET_Y) ||
                    savedDpadOffset == (8f to DEFAULT_DPAD_OFFSET_Y)) {
                    prefs[DPAD_OFFSET] = formatOffsetStr(DEFAULT_DPAD_OFFSET_X, DEFAULT_DPAD_OFFSET_Y)
                }
                if (savedLstickOffset == (PREVIOUS_DEFAULT_LSTICK_OFFSET_X + LEFT_SIDE_LAYOUT_SHIFT_X to DEFAULT_LSTICK_OFFSET_Y) ||
                    savedLstickOffset == (12f to DEFAULT_LSTICK_OFFSET_Y) ||
                    savedLstickOffset == (8f to DEFAULT_LSTICK_OFFSET_Y)) {
                    prefs[LSTICK_OFFSET] = formatOffsetStr(DEFAULT_LSTICK_OFFSET_X, DEFAULT_LSTICK_OFFSET_Y)
                }
            }
            if (currentVersion < 14) {
                val savedCenterOffset = parseOffsetStr(
                    prefs[CENTER_OFFSET],
                    PREVIOUS_DEFAULT_CENTER_OFFSET_X to PREVIOUS_DEFAULT_CENTER_OFFSET_Y
                )
                if (savedCenterOffset == (PREVIOUS_DEFAULT_CENTER_OFFSET_X to PREVIOUS_DEFAULT_CENTER_OFFSET_Y)) {
                    prefs[CENTER_OFFSET] = formatOffsetStr(DEFAULT_CENTER_OFFSET_X, DEFAULT_CENTER_OFFSET_Y)
                }
            }
            if (currentVersion < 15) {
                val layouts = decodeControlLayouts(prefs[CONTROL_LAYOUTS]).toMutableMap()
                val select = layouts["select"]
                val toggle = layouts["left_input_toggle"]
                val start = layouts["start"]

                val hasDefaultCenterControls = listOf(select, toggle, start).all { layout ->
                    layout == null || (
                        layout.offset == (0f to 0f) &&
                            layout.scale == 80 &&
                            layout.visible
                        )
                }

                if (hasDefaultCenterControls) {
                    prefs.remove(CENTER_OFFSET)
                    prefs.remove(CONTROL_LAYOUTS)
                }
            }
            migrateGlobalStickSurfaceMode(prefs)
            prefs[OVERLAY_LAYOUT_VERSION] = CURRENT_OVERLAY_LAYOUT_VERSION
        }
    }

    suspend fun exportJson(): JSONObject {
        val prefs = context.dataStore.data.first()
        val gpuHardwareProfile = resolveGpuHardwareProfile()
        return JSONObject().apply {
            put("touchLayoutPresets", TouchLayoutPresetRepository(context).exportJson())
            put("themeMode", prefs[THEME_MODE] ?: 0)
            val customThemeLibrary = readCustomThemeLibrary(prefs)
            put(
                "customTheme",
                (customThemeLibrary.activeTheme()?.config ?: CustomThemeConfig.Default).encode()
            )
            put("customThemeLibrary", customThemeLibrary.encode())
            put(
                "customTouchControls",
                CustomTouchControlLibrary.decode(prefs[CUSTOM_TOUCH_CONTROLS_JSON]).encode()
            )
            put("tvInterfaceMode", TvInterfaceMode.fromPreference(prefs[TV_INTERFACE_MODE]).preferenceValue)
            readHomeSwipes(prefs).let { swipes ->
                put("homeSwipes", swipes.on)
                put("homeSwipeLeft", swipes.left?.name ?: HomeSwipes.NOTHING)
                put("homeSwipeRight", swipes.right?.name ?: HomeSwipes.NOTHING)
            }
            put("appFontChoice", prefs[APP_FONT_CHOICE] ?: AppFontChoice.SYSTEM.preferenceValue)
            put("appFontScale", (prefs[APP_FONT_SCALE] ?: DEFAULT_APP_FONT_SCALE).toDouble())
            put("interfaceScale", readInterfaceScale(prefs).toDouble())
            put("animationSpeeds", AnimationSpeeds.decode(prefs[ANIMATION_SPEEDS]).encode())
            put("customFontName", prefs[CUSTOM_FONT_NAME])
            put("uiSounds", encodeUiSounds(readUiSoundSettings(prefs)))
            put("homeGridScale", (prefs[HOME_GRID_SCALE] ?: DEFAULT_HOME_GRID_SCALE).toDouble())
            put("homeBackgroundDim", prefs[HOME_BACKGROUND_DIM] ?: DEFAULT_HOME_BACKGROUND_DIM)
            put("liveThemeBackgrounds", prefs[LIVE_THEME_BACKGROUNDS] ?: true)
            put("helpPreviewScene", prefs[HELP_PREVIEW_SCENE] ?: "race")
            put("companionDisplay", JSONObject().apply {
                put("mode", prefs[companionModeKey] ?: CompanionDisplayMode.Dashboard.storageValue)
                put("showPerformance", prefs[companionPerformanceKey] ?: true)
                put("touchpadSensitivity", prefs[companionTouchpadKey] ?: 100)
                put("dimAfterSeconds", prefs[companionDimKey] ?: 0)
                put("startOnSecondDisplay", prefs[companionStartKey] ?: false)
                put("keepMainOverlay", prefs[companionKeepOverlayKey] ?: false)
            })
            put(
                "emulationSideArtworkDim",
                prefs[EMULATION_SIDE_ARTWORK_DIM] ?: DEFAULT_EMULATION_SIDE_ARTWORK_DIM
            )
            put("localMultiplayerMode", normalizeLocalMultiplayerMode(prefs[LOCAL_MULTIPLAYER_MODE]))
            put("homeBackgroundType", prefs[HOME_BACKGROUND_TYPE] ?: HomeBackgroundType.NONE.preferenceValue)
            put("homeBackgroundPreset", prefs[HOME_BACKGROUND_PRESET] ?: HomeBackgroundPreset.OLYMPUS.preferenceValue)
            put("touchControlVisualStyle", prefs[TOUCH_CONTROL_VISUAL_STYLE] ?: TouchControlVisualStyle.CLASSIC.preferenceValue)
            put("touchControlPressEffect", prefs[TOUCH_CONTROL_PRESS_EFFECT] ?: TouchControlPressEffect.GROW.preferenceValue)
            put("gameMenuLayoutStyle", prefs[GAME_MENU_LAYOUT_STYLE] ?: GameMenuLayoutStyle.SIDEBAR.preferenceValue)
            put("drawerVisualStyle", prefs[DRAWER_VISUAL_STYLE] ?: DrawerVisualStyle.CLASSIC.preferenceValue)
            put("hiddenDrawerItems", prefs[HIDDEN_DRAWER_ITEMS] ?: "")
            put("drawerItemOrder", prefs[DRAWER_ITEM_ORDER] ?: "")
            put("gameMenuTabOrder", prefs[GAME_MENU_TAB_ORDER] ?: DefaultGameMenuTabOrder.joinToString(",") { it.name })
            put("hiddenGameMenuTabs", prefs[HIDDEN_GAME_MENU_TABS] ?: "")
            put("gameMenuSectionOrder", prefs[GAME_MENU_SECTION_ORDER] ?: DefaultGameMenuSectionOrder.joinToString(",") { it.name })
            put("hiddenGameMenuSections", prefs[HIDDEN_GAME_MENU_SECTIONS] ?: "")
            put("performanceProfile", resolvePerformanceProfile(prefs))
            put("fpuCorrectAddSub", readFpuCorrectAddSub(prefs))
            put("gpuHardwareProfile", gpuHardwareProfile)
            put("renderer", normalizeRendererPreference(prefs[RENDERER]))
            put("mediatekAngleOpenGl", prefs[MEDIATEK_ANGLE_OPENGL] ?: false)
            put("upscaleMultiplier", readUpscale(prefs).toDouble())
            put("shaderChainEnabled", prefs[SHADER_CHAIN_ENABLED] ?: false)
            put("shaderChainPreset", prefs[SHADER_CHAIN_PRESET].orEmpty())
            put("biosPath", prefs[BIOS_PATH])
            put("biosFileName", prefs[BIOS_FILE_NAME])
            put("touchStickFloatingLeft", prefs[TOUCH_STICK_FLOATING_LEFT] ?: false)
            put("touchStickFloatingRight", prefs[TOUCH_STICK_FLOATING_RIGHT] ?: false)
            put("touchStickDeadzone", prefs[TOUCH_STICK_DEADZONE] ?: DEFAULT_TOUCH_STICK_DEADZONE)
            put("touchStickResponse", prefs[TOUCH_STICK_RESPONSE] ?: TOUCH_STICK_RESPONSE_LINEAR)
            put("touchStickSnap8", prefs[TOUCH_STICK_SNAP8] ?: false)
            put("overlayAutoDimSeconds", prefs[OVERLAY_AUTO_DIM_SECONDS] ?: DEFAULT_OVERLAY_AUTO_DIM_SECONDS)
            put("overlayDimOpacity", prefs[OVERLAY_DIM_OPACITY] ?: DEFAULT_OVERLAY_DIM_OPACITY)
            put("gamepadHotkeysEnabled", prefs[GAMEPAD_HOTKEYS_ENABLED] ?: false)
            put("gameMenuEdgeHandle", prefs[GAME_MENU_EDGE_HANDLE] ?: true)
            put("gameMenuHandleStyle", prefs[GAME_MENU_HANDLE_STYLE] ?: GAME_MENU_HANDLE_STYLE_PILL)
            put("gameMenuHandleSize", prefs[GAME_MENU_HANDLE_SIZE] ?: DEFAULT_GAME_MENU_HANDLE_SIZE)
            put("gameMenuHandleOpacity", prefs[GAME_MENU_HANDLE_OPACITY] ?: DEFAULT_GAME_MENU_HANDLE_OPACITY)
            put("gameMenuHandleLeft", prefs[GAME_MENU_HANDLE_LEFT] ?: false)
            put("gameMenuHandleGestures", prefs[GAME_MENU_HANDLE_GESTURES] ?: GAME_MENU_HANDLE_GESTURES_TAP_DOCK)
            put("quickDockActions", prefs[QUICK_DOCK_ACTIONS] ?: QuickDockConfig.serialize(QuickDockConfig.DEFAULT))
            put("gameMenuHandlePosition", (prefs[GAME_MENU_HANDLE_POSITION] ?: DEFAULT_GAME_MENU_HANDLE_POSITION).toDouble())
            put("gameMenuMotion", prefs[GAME_MENU_MOTION] ?: GameMenuMotions.DEFAULT)
            put("gameMenuMotionJson", prefs[GAME_MENU_MOTION_JSON])
            put("gameMenuHandleSkin", prefs[GAME_MENU_HANDLE_SKIN])
            put("gamepadHotkeys", prefs[GAMEPAD_HOTKEYS])
            put("gamePath", prefs[GAME_PATH])
            put("gamePaths", JSONArray(readGamePaths(prefs)))
            put("emulatorDataPath", prefs[EMULATOR_DATA_PATH])
            put("coverDownloadBaseUrl", prefs[COVER_DOWNLOAD_BASE_URL])
            put("arcadeCoverDownloadBaseUrl", prefs[ARCADE_COVER_DOWNLOAD_BASE_URL])
            put("coverArtStyle", prefs[COVER_ART_STYLE] ?: COVER_ART_STYLE_3D)
            put("onboardingCompleted", prefs[ONBOARDING_COMPLETED] ?: false)
            put("languageTag", prefs[LANGUAGE_TAG])
            put("aspectRatio", normalizeAspectRatioPreference(prefs[ASPECT_RATIO]))
            readDisplayCrop(prefs).let { crop ->
                put("displayCropLeft", crop.left)
                put("displayCropTop", crop.top)
                put("displayCropRight", crop.right)
                put("displayCropBottom", crop.bottom)
            }
            put("audioVolume", AudioDefaults.coerceVolume(prefs[AUDIO_VOLUME] ?: AudioDefaults.VOLUME_DEFAULT))
            put("audioFastForwardVolume", AudioDefaults.coerceVolume(prefs[AUDIO_FAST_FORWARD_VOLUME] ?: AudioDefaults.VOLUME_DEFAULT))
            put("audioMuted", prefs[AUDIO_MUTED] ?: false)
            put("audioInterpolation", AudioDefaults.coerceInterpolation(prefs[AUDIO_INTERPOLATION] ?: AudioDefaults.INTERPOLATION_DEFAULT))
            put("audioSyncMode", AudioDefaults.coerceSyncMode(prefs[AUDIO_SYNC_MODE] ?: AudioDefaults.SYNC_DEFAULT))
            put("audioLightweightSpu2", prefs[AUDIO_LIGHTWEIGHT_SPU2] ?: AudioDefaults.LIGHTWEIGHT_SPU2_DEFAULT)
            put("audioBackend", AudioDefaults.coerceBackend(prefs[AUDIO_BACKEND] ?: AudioDefaults.BACKEND_DEFAULT))
            put("audioBufferMs", AudioDefaults.coerceBufferMs(prefs[AUDIO_BUFFER_MS] ?: AudioDefaults.BUFFER_MS_DEFAULT))
            put("audioOutputLatencyMs", AudioDefaults.coerceOutputLatencyMs(prefs[AUDIO_OUTPUT_LATENCY_MS] ?: AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT))
            put("audioMinimalOutputLatency", prefs[AUDIO_MINIMAL_OUTPUT_LATENCY] ?: AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT)
            put("autoProgressiveScan", prefs[AUTO_PROGRESSIVE_SCAN] ?: false)
            put("padVibration", prefs[PAD_VIBRATION] ?: true)
            put("padVibrationStrength", (prefs[PAD_VIBRATION_STRENGTH] ?: DEFAULT_PAD_VIBRATION_STRENGTH).coerceIn(0, 150))
            put("padVibrationFallback", prefs[PAD_VIBRATION_FALLBACK] ?: true)
            put("showFps", prefs[SHOW_FPS] ?: false)
            put("fpsOverlayMode", prefs[FPS_OVERLAY_MODE] ?: FPS_OVERLAY_MODE_DETAILED)
            put("fpsOverlayCorner", prefs[FPS_OVERLAY_CORNER] ?: FPS_OVERLAY_CORNER_TOP_RIGHT)
            put("fpsOverlayScale", (prefs[FPS_OVERLAY_SCALE] ?: DEFAULT_FPS_OVERLAY_SCALE).coerceIn(MIN_FPS_OVERLAY_SCALE, MAX_FPS_OVERLAY_SCALE))
            put("fpsOverlayMetrics", PerformanceOverlayMetrics.sanitize(prefs[FPS_OVERLAY_METRICS] ?: PerformanceOverlayMetrics.DEFAULT))
            put("confirmSaveLoadActions", prefs[CONFIRM_SAVE_LOAD_ACTIONS] ?: true)
            put("backButtonExitsGame", prefs[BACK_BUTTON_EXITS_GAME] ?: false)
            put("compactControls", prefs[COMPACT_CONTROLS] ?: true)
            put("keepScreenOn", prefs[KEEP_SCREEN_ON] ?: true)
            put("respectDisplayCutout", prefs[RESPECT_DISPLAY_CUTOUT] ?: false)
            put("showRecentGames", prefs[SHOW_RECENT_GAMES] ?: true)
            put("showHomeSearch", prefs[SHOW_HOME_SEARCH] ?: false)
            put("preferEnglishGameTitles", prefs[PREFER_ENGLISH_GAME_TITLES] ?: false)
            put("gameSerialEditingEnabled", prefs[GAME_SERIAL_EDITING_ENABLED] ?: false)
            put(
                "gameSerialOverrides",
                JSONObject(encodeGameSerialOverrides(decodeGameSerialOverrides(prefs[GAME_SERIAL_OVERRIDES])))
            )
            put("recentGames", prefs[RECENT_GAMES] ?: "[]")
            put("homeLibraryViewMode", prefs[HOME_LIBRARY_VIEW_MODE] ?: 0)
            put("settingsLook", prefs[SETTINGS_LOOK] ?: 0)
            put("homeLibrarySortOption", prefs[HOME_LIBRARY_SORT_OPTION] ?: "TITLE_ASC")
            put("hiddenGamePaths", JSONArray(prefs[HIDDEN_GAME_PATHS].orEmpty().sorted()))
            put("overlayScale", prefs[OVERLAY_SCALE] ?: 100)
            put(
                "overlayOpacity",
                (prefs[OVERLAY_OPACITY] ?: DEFAULT_OVERLAY_OPACITY)
                    .coerceIn(OVERLAY_OPACITY_MIN, OVERLAY_OPACITY_MAX)
            )
            put("overlayShow", prefs[OVERLAY_SHOW] ?: true)
            put("racingMode", prefs[RACING_MODE] ?: false)
            put("stickyButtons", JSONArray((prefs[STICKY_BUTTONS] ?: emptySet()).sorted()))
            put(
                "touchscreenRightStick",
                prefs[TOUCHSCREEN_RIGHT_STICK] ?: DEFAULT_TOUCHSCREEN_RIGHT_STICK
            )
            put(
                "touchscreenRightStickSensitivity",
                (prefs[TOUCHSCREEN_RIGHT_STICK_SENSITIVITY]
                    ?: DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY).coerceIn(
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
                )
            )
            put(
                "touchscreenLeftStick",
                prefs[TOUCHSCREEN_LEFT_STICK] ?: DEFAULT_TOUCHSCREEN_LEFT_STICK
            )
            put(
                "touchscreenLeftStickSensitivity",
                (prefs[TOUCHSCREEN_LEFT_STICK_SENSITIVITY]
                    ?: DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY).coerceIn(
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                    TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
                )
            )
            put("touchHaptics", prefs[TOUCH_HAPTICS] ?: false)
            put("stickToggleTarget", normalizeStickToggleTarget(prefs[STICK_TOGGLE_TARGET] ?: DEFAULT_STICK_TOGGLE_TARGET))
            put("touchHapticsPreset", (prefs[TOUCH_HAPTICS_PRESET] ?: DEFAULT_TOUCH_HAPTICS_PRESET).coerceIn(TOUCH_HAPTICS_PRESET_SOFT, TOUCH_HAPTICS_PRESET_STRONG))
            put("touchHapticsStrength", (prefs[TOUCH_HAPTICS_STRENGTH] ?: DEFAULT_TOUCH_HAPTICS_STRENGTH).coerceIn(10, 100))
            put("gyroMode", (prefs[GYRO_MODE] ?: GYRO_MODE_OFF).coerceIn(GYRO_MODE_OFF, GYRO_MODE_LIGHT_GUN))
            put("gyroSensitivity", (prefs[GYRO_SENSITIVITY] ?: DEFAULT_GYRO_SENSITIVITY).coerceIn(25, 300))
            put("gyroSmoothing", (prefs[GYRO_SMOOTHING] ?: DEFAULT_GYRO_SMOOTHING).coerceIn(0, 90))
        put("gyroInvertX", prefs[GYRO_INVERT_X] ?: false)
        put("gyroInvertY", prefs[GYRO_INVERT_Y] ?: false)
        put("gyroStickTarget", prefs[GYRO_STICK_TARGET] ?: DEFAULT_GYRO_STICK_TARGET)
        put("lightGunAim", prefs[LIGHT_GUN_AIM] ?: DEFAULT_LIGHT_GUN_AIM)
        put("lightGunCursorEnabled", prefs[LIGHT_GUN_CURSOR] ?: true)
        put("usbPort1Device", prefs[USB_PORT1_DEVICE] ?: USB_DEVICE_NONE)
        put("usbPort2Device", prefs[USB_PORT2_DEVICE] ?: USB_DEVICE_NONE)
            put("gamepadStickDeadzone", prefs[GAMEPAD_STICK_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_DEADZONE)
            put("gamepadLeftStickSensitivity", prefs[GAMEPAD_LEFT_STICK_SENSITIVITY] ?: DEFAULT_GAMEPAD_STICK_SENSITIVITY)
            put("gamepadRightStickSensitivity", prefs[GAMEPAD_RIGHT_STICK_SENSITIVITY] ?: DEFAULT_GAMEPAD_STICK_SENSITIVITY)
            put(
                "gamepadLeftStickNegativeDeadzone",
                (prefs[GAMEPAD_LEFT_STICK_NEGATIVE_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE)
                    .coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
            )
            put(
                "gamepadRightStickNegativeDeadzone",
                (prefs[GAMEPAD_RIGHT_STICK_NEGATIVE_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE)
                    .coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
            )
            put(
                "gamepadLeftStickAntiDeadzone",
                (prefs[GAMEPAD_LEFT_STICK_ANTI_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE)
                    .coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
            )
            put(
                "gamepadRightStickAntiDeadzone",
                (prefs[GAMEPAD_RIGHT_STICK_ANTI_DEADZONE] ?: DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE)
                    .coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
            )
            put(
                "gamepadLeftStickCurve",
                (prefs[GAMEPAD_LEFT_STICK_CURVE] ?: DEFAULT_GAMEPAD_STICK_CURVE)
                    .coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
            )
            put(
                "gamepadRightStickCurve",
                (prefs[GAMEPAD_RIGHT_STICK_CURVE] ?: DEFAULT_GAMEPAD_STICK_CURVE)
                    .coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
            )
            put("gamepadRightStickUpToR2", prefs[GAMEPAD_RIGHT_STICK_UP_TO_R2] ?: false)
            put("gamepadRightStickDownToL2", prefs[GAMEPAD_RIGHT_STICK_DOWN_TO_L2] ?: false)
            put("gamepadButtonHaptics", prefs[GAMEPAD_BUTTON_HAPTICS] ?: false)
            put("pressureModifierAmount", (prefs[PRESSURE_MODIFIER_AMOUNT] ?: DEFAULT_PRESSURE_MODIFIER_AMOUNT).coerceIn(1, 100))
            put("enableFastBoot", prefs[ENABLE_FAST_BOOT] ?: true)
            put("eeCycleRate", prefs[EE_CYCLE_RATE] ?: 0)
            put("eeCycleSkip", prefs[EE_CYCLE_SKIP] ?: 0)
            put("enableEeRecompiler", prefs[ENABLE_EE_RECOMPILER] ?: true)
            put("enableIopRecompiler", prefs[ENABLE_IOP_RECOMPILER] ?: true)
            put("enableVu0Recompiler", prefs[ENABLE_VU0_RECOMPILER] ?: true)
            put("enableVu1Recompiler", prefs[ENABLE_VU1_RECOMPILER] ?: true)
            put("disabledEeOpcodeFamilies", JSONArray(prefs[DISABLED_EE_OPCODE_FAMILIES].orEmpty().sorted()))
            put("disabledEeOpcodes", JSONArray(prefs[DISABLED_EE_OPCODES].orEmpty().sorted()))
            put("disabledIopOpcodeFamilies", JSONArray(prefs[DISABLED_IOP_OPCODE_FAMILIES].orEmpty().sorted()))
            put("disabledIopOpcodes", JSONArray(prefs[DISABLED_IOP_OPCODES].orEmpty().sorted()))
            put("disabledVu0OpcodeFamilies", JSONArray(prefs[DISABLED_VU0_OPCODE_FAMILIES].orEmpty().sorted()))
            put("disabledVu1OpcodeFamilies", JSONArray(prefs[DISABLED_VU1_OPCODE_FAMILIES].orEmpty().sorted()))
            put("enableFastmem", prefs[ENABLE_FASTMEM] ?: true)
            put("eeFpuRoundMode", sanitizeFloatRoundMode(prefs[EE_FPU_ROUND_MODE], DEFAULT_EE_FPU_ROUND_MODE))
            put("vu0RoundMode", sanitizeFloatRoundMode(prefs[VU0_ROUND_MODE], DEFAULT_VU_ROUND_MODE))
            put("vu1RoundMode", sanitizeFloatRoundMode(prefs[VU1_ROUND_MODE], DEFAULT_VU_ROUND_MODE))
            put("eeFpuClampingMode", sanitizeClampingMode(prefs[EE_FPU_CLAMPING_MODE], DEFAULT_EE_FPU_CLAMPING_MODE))
            put("vu0ClampingMode", sanitizeClampingMode(prefs[VU0_CLAMPING_MODE], DEFAULT_VU0_CLAMPING_MODE))
            put("vu1ClampingMode", sanitizeClampingMode(prefs[VU1_CLAMPING_MODE], DEFAULT_VU1_CLAMPING_MODE))
            put("enableGameFixes", prefs[ENABLE_GAME_FIXES] ?: true)
            put("autoGsHardwareFixes", prefs[AUTO_GS_HARDWARE_FIXES] ?: DEFAULT_AUTO_GS_HARDWARE_FIXES)
            put("enableEeTimingHack", prefs[ENABLE_EE_TIMING_HACK] ?: false)
            put("enableWaitLoopSpeedhack", prefs[ENABLE_WAIT_LOOP_SPEEDHACK] ?: true)
            put("enableIntcStatSpeedhack", prefs[ENABLE_INTC_STAT_SPEEDHACK] ?: true)
            put("enableVuFlagHack", prefs[ENABLE_VU_FLAG_HACK] ?: true)
            put("enableInstantVu1", prefs[ENABLE_INSTANT_VU1] ?: true)
            put("enableMtvu", prefs[ENABLE_MTVU] ?: true)
            put("enableIopThread", prefs[ENABLE_IOP_THREAD] ?: true)
            put("enableVUAot", prefs[ENABLE_VU_AOT] ?: true)
            put("enableEePrecompile", prefs[ENABLE_EE_PRECOMPILE] ?: false)
            put("enableGsBackThread", prefs[ENABLE_GS_BACK_THREAD] ?: false)
            put("enableThreadPinning", prefs[ENABLE_THREAD_PINNING] ?: DEFAULT_THREAD_PINNING)
            put("enableFastCdvd", prefs[ENABLE_FAST_CDVD] ?: false)
            put("hwDownloadMode", GsHackDefaults.coerceHardwareDownloadMode(
                prefs[HW_DOWNLOAD_MODE] ?: GsHackDefaults.HW_DOWNLOAD_MODE_DEFAULT
            ))
            put("hwDownloadModeUserOverride", prefs[HW_DOWNLOAD_MODE_USER_OVERRIDE]
                ?: (prefs[HW_DOWNLOAD_MODE] != null))
            put("frameSkip", GsHackDefaults.coerceFrameSkip(
                prefs[FRAME_SKIP] ?: GsHackDefaults.FRAME_SKIP_DEFAULT
            ))
            put("skipDuplicateFrames", prefs[SKIP_DUPLICATE_FRAMES] ?: true)
            put("lowLatencyMode", prefs[LOW_LATENCY_MODE] ?: false)
            put("displayResolution", DisplayResolution.coerce(prefs[DISPLAY_RESOLUTION] ?: DisplayResolution.SCREEN))
            put("textureFiltering", GsHackDefaults.coerceBilinearFiltering(
                prefs[TEXTURE_FILTERING] ?: GsHackDefaults.BILINEAR_FILTERING_DEFAULT
            ))
            put(
                "trilinearFiltering",
                prefs[TRILINEAR_FILTERING]?.let(GsHackDefaults::coerceTrilinearFiltering)
                    ?: GsHackDefaults.TRILINEAR_FILTERING_DEFAULT
            )
            put("blendingAccuracy", GsHackDefaults.coerceBlendingAccuracy(
                prefs[BLENDING_ACCURACY] ?: GsHackDefaults.BLENDING_ACCURACY_DEFAULT
            ))
            put("blendingAccuracyUserOverride", prefs[BLENDING_ACCURACY_USER_OVERRIDE]
                ?: (prefs[BLENDING_ACCURACY] != null))
            put("texturePreloading", GsHackDefaults.coerceTexturePreloading(
                prefs[TEXTURE_PRELOADING] ?: GsHackDefaults.TEXTURE_PRELOADING_DEFAULT
            ))
            put("textureUpscaleMode", GsHackDefaults.coerceTextureUpscaleMode(prefs[TEXTURE_UPSCALE_MODE] ?: GsHackDefaults.TEXTURE_UPSCALE_DEFAULT))
            put("textureReplacementsEnabled", prefs[TEXTURE_REPLACEMENTS_ENABLED] ?: false)
            put("textureReplacementsAsync", prefs[TEXTURE_REPLACEMENTS_ASYNC] ?: true)
            put("textureReplacementsPrecache", prefs[TEXTURE_REPLACEMENTS_PRECACHE] ?: false)
            put("textureDumpingEnabled", prefs[TEXTURE_DUMPING_ENABLED] ?: false)
            put("enableFxaa", prefs[ENABLE_FXAA] ?: false)
            put("sgsrMode", (prefs[SGSR_MODE] ?: 0).coerceIn(0, 3))
            put("casMode", prefs[CAS_MODE] ?: 0)
            put("casSharpness", prefs[CAS_SHARPNESS] ?: 50)
            put("tvShader", prefs[TV_SHADER]?.let(GsHackDefaults::coerceTvShader) ?: GsHackDefaults.TV_SHADER_DEFAULT)
            put("enableWidescreenPatches", prefs[ENABLE_WIDESCREEN_PATCHES] ?: false)
            put("enableNoInterlacingPatches", prefs[ENABLE_NO_INTERLACING_PATCHES] ?: false)
            put("deinterlaceMode", GsHackDefaults.coerceDeinterlaceMode(
                prefs[DEINTERLACE_MODE] ?: GsHackDefaults.DEINTERLACE_MODE_DEFAULT
            ))
            put("dithering", GsHackDefaults.coerceDithering(
                prefs[DITHERING] ?: GsHackDefaults.DITHERING_DEFAULT
            ))
            put("antiBlur", prefs[ANTI_BLUR] ?: GsHackDefaults.ANTI_BLUR_DEFAULT)
            put("anisotropicFiltering", GsHackDefaults.coerceAnisotropicFiltering(
                prefs[ANISOTROPIC_FILTERING] ?: GsHackDefaults.ANISOTROPIC_FILTERING_DEFAULT
            ))
            put("enableHwMipmapping", prefs[ENABLE_HW_MIPMAPPING] ?: GsHackDefaults.HW_MIPMAPPING_DEFAULT)
            put("hwRov", prefs[HW_ROV] ?: false)
            put("cpuSpriteRenderSize", prefs[CPU_SPRITE_RENDER_SIZE] ?: GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT)
            put("cpuSpriteRenderLevel", prefs[CPU_SPRITE_RENDER_LEVEL] ?: GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT)
            put("softwareClutRender", prefs[SOFTWARE_CLUT_RENDER] ?: GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT)
            put("gpuTargetClutMode", prefs[GPU_TARGET_CLUT_MODE] ?: GsHackDefaults.GPU_TARGET_CLUT_DEFAULT)
            put("skipDrawStart", prefs[SKIP_DRAW_START] ?: 0)
            put("skipDrawEnd", prefs[SKIP_DRAW_END] ?: 0)
            put("autoFlushHardware", prefs[AUTO_FLUSH_HARDWARE] ?: GsHackDefaults.AUTO_FLUSH_DEFAULT)
            put("cpuFramebufferConversion", prefs[CPU_FRAMEBUFFER_CONVERSION] ?: false)
            put("disableDepthConversion", prefs[DISABLE_DEPTH_CONVERSION] ?: false)
            put("disableSafeFeatures", prefs[DISABLE_SAFE_FEATURES] ?: false)
            put("disableRenderFixes", prefs[DISABLE_RENDER_FIXES] ?: false)
            put("preloadFrameData", prefs[PRELOAD_FRAME_DATA] ?: false)
            put("disablePartialInvalidation", prefs[DISABLE_PARTIAL_INVALIDATION] ?: false)
            put("textureInsideRt", prefs[TEXTURE_INSIDE_RT] ?: GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT)
            put("readTargetsOnClose", prefs[READ_TARGETS_ON_CLOSE] ?: false)
            put("estimateTextureRegion", prefs[ESTIMATE_TEXTURE_REGION] ?: false)
            put("gpuPaletteConversion", prefs[GPU_PALETTE_CONVERSION] ?: false)
            put("halfPixelOffset", prefs[HALF_PIXEL_OFFSET] ?: GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT)
            put("nativeScaling", GsHackDefaults.coerceNativeScaling(
                prefs[NATIVE_SCALING] ?: GsHackDefaults.NATIVE_SCALING_DEFAULT
            ))
            put("roundSprite", prefs[ROUND_SPRITE] ?: GsHackDefaults.ROUND_SPRITE_DEFAULT)
            put("bilinearUpscale", prefs[BILINEAR_UPSCALE] ?: GsHackDefaults.BILINEAR_UPSCALE_DEFAULT)
            put("textureOffsetX", prefs[TEXTURE_OFFSET_X] ?: 0)
            put("textureOffsetY", prefs[TEXTURE_OFFSET_Y] ?: 0)
            put("alignSprite", prefs[ALIGN_SPRITE] ?: false)
            put("mergeSprite", prefs[MERGE_SPRITE] ?: false)
            put("forceEvenSpritePosition", prefs[FORCE_EVEN_SPRITE_POSITION] ?: false)
            put("nativePaletteDraw", prefs[NATIVE_PALETTE_DRAW] ?: false)
            put("performancePreset", PerformancePresets.CUSTOM)
            put("enableAutoGamepad", prefs[ENABLE_AUTO_GAMEPAD] ?: true)
            put(
                "preferExternalGamepadPlayerOne",
                prefs[PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE] ?: DEFAULT_PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE
            )
            put("hideOverlayOnGamepad", prefs[HIDE_OVERLAY_ON_GAMEPAD] ?: true)
            put("fastControlResponse", prefs[FAST_CONTROL_RESPONSE] ?: false)
            put("floatingQuickActionsEnabled", prefs[FLOATING_QUICK_ACTIONS_ENABLED] ?: false)
            put("floatingQuickSavePosition", prefs[FLOATING_QUICK_SAVE_POSITION])
            put("floatingQuickLoadPosition", prefs[FLOATING_QUICK_LOAD_POSITION])
            put("orientationLock", normalizeOrientationLock(prefs[ORIENTATION_LOCK]))
            put("emulationAllowsBothOrientations", prefs[EMULATION_ALLOWS_BOTH_ORIENTATIONS] ?: false)
            put("gamepadBindings", prefs[GAMEPAD_BINDINGS])
            put("keyboardEnabled", prefs[KEYBOARD_ENABLED] ?: true)
            put("keyboardBindings", prefs[KEYBOARD_BINDINGS])
            put("keyboardTargetPad", (prefs[KEYBOARD_TARGET_PAD] ?: 0).coerceIn(0, 1))
            put("mouseEnabled", prefs[MOUSE_ENABLED] ?: true)
            put("mouseBindings", prefs[MOUSE_BINDINGS])
            put("mouseTargetPad", (prefs[MOUSE_TARGET_PAD] ?: 0).coerceIn(0, 1))
            put("mouseAimMode", prefs[MOUSE_AIM_MODE] ?: MOUSE_AIM_OFF)
            put(
                "mouseSensitivity",
                (prefs[MOUSE_SENSITIVITY] ?: DEFAULT_MOUSE_SENSITIVITY)
                    .coerceIn(MOUSE_SENSITIVITY_MIN, MOUSE_SENSITIVITY_MAX)
            )
            put(
                "mouseVerticalSensitivity",
                (prefs[MOUSE_VERTICAL_SENSITIVITY] ?: DEFAULT_MOUSE_VERTICAL_SENSITIVITY)
                    .coerceIn(
                        MOUSE_VERTICAL_SENSITIVITY_MIN,
                        MOUSE_VERTICAL_SENSITIVITY_MAX
                    )
            )
            put(
                "mouseSmoothing",
                (prefs[MOUSE_SMOOTHING] ?: DEFAULT_MOUSE_SMOOTHING)
                    .coerceIn(MOUSE_SMOOTHING_MIN, MOUSE_SMOOTHING_MAX)
            )
            put(
                "mouseAimDeadzone",
                (prefs[MOUSE_AIM_DEADZONE] ?: DEFAULT_MOUSE_DEADZONE)
                    .coerceIn(MOUSE_DEADZONE_MIN, MOUSE_DEADZONE_MAX)
            )
            put("mouseInvertX", prefs[MOUSE_INVERT_X] ?: false)
            put("mouseInvertY", prefs[MOUSE_INVERT_Y] ?: false)
            put("mouseCaptureCursor", prefs[MOUSE_CAPTURE_CURSOR] ?: true)
            put("mouseLeftHanded", prefs[MOUSE_LEFT_HANDED] ?: false)
            put("mouseWheelMode", prefs[MOUSE_WHEEL_MODE] ?: MOUSE_WHEEL_OFF)
            put(
                "mouseWheelPulseMs",
                (prefs[MOUSE_WHEEL_PULSE_MS] ?: DEFAULT_MOUSE_WHEEL_PULSE_MS)
                    .coerceIn(MOUSE_WHEEL_PULSE_MIN_MS, MOUSE_WHEEL_PULSE_MAX_MS)
            )
            put("gamepadDeviceAssignments", prefs[GAMEPAD_DEVICE_ASSIGNMENTS])
            put("gamepadIgnoredDevices", prefs[GAMEPAD_IGNORED_DEVICES])
            put("gpuDriverType", prefs[GPU_DRIVER_TYPE] ?: 0)
            put("customDriverPath", prefs[CUSTOM_DRIVER_PATH])
            put("dev9EthernetEnabled", prefs[DEV9_ETHERNET_ENABLED] ?: false)
            put("dev9EthernetDevice", prefs[DEV9_ETHERNET_DEVICE] ?: "Auto")
            put("dev9InterceptDhcp", prefs[DEV9_INTERCEPT_DHCP] ?: false)
            put("dev9Dns1Mode", sanitizeDev9DnsMode(prefs[DEV9_DNS1_MODE]))
            put("dev9Dns1", sanitizeIpv4(prefs[DEV9_DNS1]))
            put("dev9Dns2Mode", sanitizeDev9DnsMode(prefs[DEV9_DNS2_MODE]))
            put("dev9Dns2", sanitizeIpv4(prefs[DEV9_DNS2]))
            put("dev9LogDhcp", prefs[DEV9_LOG_DHCP] ?: false)
            put("dev9LogDns", prefs[DEV9_LOG_DNS] ?: false)
            put("dev9LocalLinkMode", sanitizeLocalLinkMode(prefs[DEV9_LOCAL_LINK_MODE]))
            put("dev9LocalLinkAddress", sanitizeIpv4(prefs[DEV9_LOCAL_LINK_ADDRESS], "192.168.43.1"))
            put("dev9LocalLinkPort", (prefs[DEV9_LOCAL_LINK_PORT] ?: DEFAULT_LOCAL_LINK_PORT).coerceIn(1024, 65535))
            put("dev9LocalLinkPeerId", (prefs[DEV9_LOCAL_LINK_PEER_ID] ?: defaultLocalLinkPeerId()).coerceIn(2, 65533))
            put("dev9LocalLinkRoomCode", sanitizeLocalLinkRoomCode(prefs[DEV9_LOCAL_LINK_ROOM_CODE]))
            put("frameLimitEnabled", prefs[FRAME_LIMIT_ENABLED] ?: true)
            put("vSyncEnabled", prefs[VSYNC_ENABLED] ?: false)
            put("fastForwardSpeed", sanitizeFastForwardSpeed(prefs[FAST_FORWARD_SPEED]).toDouble())
            put("targetFps", prefs[TARGET_FPS] ?: 0)
            put("ntscFramerate", sanitizeRegionFramerate(prefs[NTSC_FRAMERATE], DEFAULT_NTSC_FRAMERATE).toDouble())
            put("palFramerate", sanitizeRegionFramerate(prefs[PAL_FRAMERATE], DEFAULT_PAL_FRAMERATE).toDouble())
            put("autoSaveEnabled", prefs[AUTO_SAVE_ENABLED] ?: false)
            put("autoSaveIntervalMinutes", (prefs[AUTO_SAVE_INTERVAL_MINUTES] ?: 1).coerceIn(1, 999))
            put("overlayLayoutVersion", prefs[OVERLAY_LAYOUT_VERSION] ?: 0)
            put("dpadOffset", prefs[DPAD_OFFSET])
            put("lstickOffset", prefs[LSTICK_OFFSET])
            put("rstickOffset", prefs[RSTICK_OFFSET])
            put("actionOffset", prefs[ACTION_OFFSET])
            put("lbtnOffset", prefs[LBTN_OFFSET])
            put("rbtnOffset", prefs[RBTN_OFFSET])
            put("centerOffset", prefs[CENTER_OFFSET])
            put(
                "stickScale",
                (prefs[STICK_SCALE] ?: OVERLAY_CONTROL_SCALE_DEFAULT)
                    .coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX)
            )
            put("leftStickSensitivity", prefs[LEFT_STICK_SENSITIVITY] ?: 100)
            put("rightStickSensitivity", prefs[RIGHT_STICK_SENSITIVITY] ?: 100)
            put("invertLeftStick", prefs[INVERT_LEFT_STICK] ?: false)
            put("invertRightStick", prefs[INVERT_RIGHT_STICK] ?: false)
            put("invertLeftStickHorizontal", prefs[INVERT_LEFT_STICK_HORIZONTAL] ?: false)
            put("invertRightStickHorizontal", prefs[INVERT_RIGHT_STICK_HORIZONTAL] ?: false)
            put("leftStickAsDpad", prefs[LEFT_STICK_AS_DPAD] ?: false)
            put("stickSurfaceMode", prefs[STICK_SURFACE_MODE] ?: false)
            put("controlLayouts", prefs[CONTROL_LAYOUTS])
            put("memoryCardSlot1", prefs[MEMORY_CARD_SLOT1])
            put("memoryCardSlot2", prefs[MEMORY_CARD_SLOT2])
        }
    }

    suspend fun exportEmulatorCloudJson(): JSONObject {
        val complete = exportJson()
        return JSONObject().apply {
            EMULATOR_CLOUD_KEYS.forEach { key ->
                if (complete.has(key) && !complete.isNull(key)) put(key, complete.get(key))
            }
        }
    }

    suspend fun importEmulatorCloudJson(cloud: JSONObject) {
        val merged = exportJson()
        EMULATOR_CLOUD_KEYS.forEach { key ->
            if (cloud.has(key) && !cloud.isNull(key)) merged.put(key, cloud.get(key))
        }
        importJson(merged)
    }

    suspend fun importJson(json: JSONObject) {
        // Copies made before saved layouts were in them leave those as they are.
        json.optJSONArray("touchLayoutPresets")?.let { TouchLayoutPresetRepository(context).importJson(it) }
        val languageTag = json.optString("languageTag").takeIf { it.isNotBlank() }
        localePrefs.edit().putString("language_tag", languageTag).apply()
        context.dataStore.edit { prefs ->
            prefs[THEME_MODE] = json.optInt("themeMode", 0).takeIf { it in 0..4 } ?: 0
            val importedLibrary = CustomThemeLibrary.decode(
                raw = json.optString("customThemeLibrary").takeIf(String::isNotBlank),
                legacyThemeRaw = json.optString("customTheme").takeIf(String::isNotBlank)
            )
            prefs[CUSTOM_THEME_LIBRARY_JSON] = importedLibrary.encode()
            val customTheme = importedLibrary.activeTheme()?.config ?: CustomThemeConfig.Default
            prefs[CUSTOM_THEME_JSON] = customTheme.encode()
            prefs[CUSTOM_TOUCH_CONTROLS_JSON] = CustomTouchControlLibrary.decode(
                json.optString("customTouchControls").takeIf(String::isNotBlank)
            ).encode()
            prefs[TV_INTERFACE_MODE] = TvInterfaceMode.fromPreference(
                json.optInt("tvInterfaceMode", TvInterfaceMode.AUTO.preferenceValue)
            ).preferenceValue
            // A backup of a version without them changes nothing.
            if (json.has("homeSwipes")) {
                val usual = HomeSwipes()
                writeHomeSwipes(
                    prefs,
                    HomeSwipes(
                        on = json.optBoolean("homeSwipes", usual.on),
                        left = HomeSwipes.target(json.optString("homeSwipeLeft"), usual.left),
                        right = HomeSwipes.target(json.optString("homeSwipeRight"), usual.right)
                    )
                )
            }
            prefs[APP_FONT_CHOICE] = AppFontChoice.fromPreference(
                json.optInt("appFontChoice", AppFontChoice.SYSTEM.preferenceValue)
            ).preferenceValue
            prefs[APP_FONT_SCALE] = json.optDouble("appFontScale", DEFAULT_APP_FONT_SCALE.toDouble())
                .toFloat().coerceIn(MIN_APP_FONT_SCALE, MAX_APP_FONT_SCALE)
            prefs[INTERFACE_SCALE] = safeInterfaceScale(json.optDouble("interfaceScale", DEFAULT_INTERFACE_SCALE.toDouble()).toFloat())
            prefs[ANIMATION_SPEEDS] = AnimationSpeeds.decode(json.optString("animationSpeeds")).encode()
            json.optString("customFontName").trim().takeIf(String::isNotEmpty)?.let {
                prefs[CUSTOM_FONT_NAME] = it
            } ?: prefs.remove(CUSTOM_FONT_NAME)
            importUiSounds(prefs, json.optJSONObject("uiSounds"))
            prefs[HOME_GRID_SCALE] = json.optDouble("homeGridScale", DEFAULT_HOME_GRID_SCALE.toDouble())
                .toFloat().coerceIn(MIN_HOME_GRID_SCALE, MAX_HOME_GRID_SCALE)
            prefs[HOME_BACKGROUND_DIM] = json.optInt("homeBackgroundDim", DEFAULT_HOME_BACKGROUND_DIM)
                .coerceIn(0, 85)
            prefs[LIVE_THEME_BACKGROUNDS] = json.optBoolean("liveThemeBackgrounds", true)
            prefs[HELP_PREVIEW_SCENE] = json.optString("helpPreviewScene", "race")
            json.optJSONObject("companionDisplay")?.let { companion ->
                prefs[companionModeKey] = CompanionDisplayMode.fromStorage(companion.optInt("mode")).storageValue
                prefs[companionPerformanceKey] = companion.optBoolean("showPerformance", true)
                prefs[companionTouchpadKey] = companion.optInt("touchpadSensitivity", 100)
                    .coerceIn(CompanionDisplaySettings.TOUCHPAD_MIN, CompanionDisplaySettings.TOUCHPAD_MAX)
                prefs[companionDimKey] = companion.optInt("dimAfterSeconds", 0).coerceAtLeast(0)
                prefs[companionStartKey] = companion.optBoolean("startOnSecondDisplay", false)
                prefs[companionKeepOverlayKey] = companion.optBoolean("keepMainOverlay", false)
            }
            prefs[EMULATION_SIDE_ARTWORK_DIM] = json.optInt(
                "emulationSideArtworkDim",
                DEFAULT_EMULATION_SIDE_ARTWORK_DIM
            ).coerceIn(0, 85)
            prefs[LOCAL_MULTIPLAYER_MODE] = normalizeLocalMultiplayerMode(
                json.optInt("localMultiplayerMode", LOCAL_MULTIPLAYER_OFF)
            )
            prefs[HOME_BACKGROUND_TYPE] = HomeBackgroundType.fromPreference(
                json.optInt("homeBackgroundType", HomeBackgroundType.NONE.preferenceValue)
            ).preferenceValue
            prefs[HOME_BACKGROUND_PRESET] = HomeBackgroundPreset.fromPreference(
                json.optInt("homeBackgroundPreset", HomeBackgroundPreset.OLYMPUS.preferenceValue)
            ).preferenceValue
            prefs[TOUCH_CONTROL_VISUAL_STYLE] = TouchControlVisualStyle.fromPreference(
                json.optInt("touchControlVisualStyle", TouchControlVisualStyle.CLASSIC.preferenceValue)
            ).preferenceValue
            prefs[TOUCH_CONTROL_PRESS_EFFECT] = TouchControlPressEffect.fromPreference(
                json.optInt("touchControlPressEffect", TouchControlPressEffect.GROW.preferenceValue)
            ).preferenceValue
            prefs[GAME_MENU_LAYOUT_STYLE] = GameMenuLayoutStyle.fromPreference(
                json.optInt("gameMenuLayoutStyle", GameMenuLayoutStyle.SIDEBAR.preferenceValue)
            ).preferenceValue
            prefs[DRAWER_VISUAL_STYLE] = DrawerVisualStyle.fromPreference(
                json.optInt("drawerVisualStyle", DrawerVisualStyle.CLASSIC.preferenceValue)
            ).preferenceValue
            prefs[DRAWER_ITEM_ORDER] = sanitizeDrawerItemOrder(json.optString("drawerItemOrder")).joinToString(",") { it.name }
            prefs[HIDDEN_DRAWER_ITEMS] = sanitizeHiddenDrawerItems(json.optString("hiddenDrawerItems"))
                .joinToString(",") { it.name }
            prefs[GAME_MENU_TAB_ORDER] = sanitizeGameMenuTabOrder(json.optString("gameMenuTabOrder"))
                .joinToString(",") { it.name }
            prefs[HIDDEN_GAME_MENU_TABS] = sanitizeHiddenGameMenuTabs(json.optString("hiddenGameMenuTabs"))
                .joinToString(",") { it.name }
            prefs[GAME_MENU_SECTION_ORDER] = sanitizeGameMenuSectionOrder(json.optString("gameMenuSectionOrder"))
                .joinToString(",") { it.name }
            prefs[HIDDEN_GAME_MENU_SECTIONS] = sanitizeHiddenGameMenuSections(json.optString("hiddenGameMenuSections"))
                .joinToString(",") { it.name }
            prefs[PERFORMANCE_PROFILE] = PerformanceProfiles.normalize(
                json.optInt("performanceProfile", PerformanceProfiles.SAFE)
            )
            // Old backups have no fpuCorrectAddSub: derive it from the imported profile id.
            prefs[FPU_CORRECT_ADD_SUB] = if (json.has("fpuCorrectAddSub")) {
                json.optBoolean("fpuCorrectAddSub", true)
            } else {
                PerformanceProfiles.configFor(
                    json.optInt("performanceProfile", PerformanceProfiles.SAFE)
                ).fpuCorrectAddSub
            }
            val importedRenderer = normalizeRendererPreference(
                if (json.has("renderer")) json.optInt("renderer") else null
            )
            prefs[RENDERER] = importedRenderer
            prefs[MEDIATEK_ANGLE_OPENGL] = json.optBoolean("mediatekAngleOpenGl", false) &&
                GpuHardwareProfiles.isMediaTekHardware()
            prefs[UPSCALE] = json.readUpscaleMultiplier()
            prefs[SHADER_CHAIN_ENABLED] = json.optBoolean("shaderChainEnabled", false)
            json.optString("shaderChainPreset").trim().takeIf(String::isNotEmpty)?.let {
                prefs[SHADER_CHAIN_PRESET] = it
            } ?: prefs.remove(SHADER_CHAIN_PRESET)
            json.optString("biosPath").takeIf { it.isNotBlank() }?.let { prefs[BIOS_PATH] = it } ?: prefs.remove(BIOS_PATH)
            json.optString("biosFileName").trim().takeIf { it.isNotBlank() && '/' !in it }
                ?.let { prefs[BIOS_FILE_NAME] = it } ?: prefs.remove(BIOS_FILE_NAME)
            prefs[TOUCH_STICK_FLOATING_LEFT] = json.optBoolean("touchStickFloatingLeft", false)
            prefs[TOUCH_STICK_FLOATING_RIGHT] = json.optBoolean("touchStickFloatingRight", false)
            prefs[TOUCH_STICK_DEADZONE] = json.optInt("touchStickDeadzone", DEFAULT_TOUCH_STICK_DEADZONE).coerceIn(0, MAX_TOUCH_STICK_DEADZONE)
            prefs[TOUCH_STICK_RESPONSE] = json.optInt("touchStickResponse", TOUCH_STICK_RESPONSE_LINEAR).coerceIn(TOUCH_STICK_RESPONSE_LINEAR, TOUCH_STICK_RESPONSE_FAST)
            prefs[TOUCH_STICK_SNAP8] = json.optBoolean("touchStickSnap8", false)
            prefs[OVERLAY_AUTO_DIM_SECONDS] = json.optInt("overlayAutoDimSeconds", DEFAULT_OVERLAY_AUTO_DIM_SECONDS).coerceIn(0, MAX_OVERLAY_AUTO_DIM_SECONDS)
            prefs[OVERLAY_DIM_OPACITY] = json.optInt("overlayDimOpacity", DEFAULT_OVERLAY_DIM_OPACITY).coerceIn(MIN_OVERLAY_DIM_OPACITY, 90)
            prefs[GAMEPAD_HOTKEYS_ENABLED] = json.optBoolean("gamepadHotkeysEnabled", false)
            prefs[GAME_MENU_EDGE_HANDLE] = json.optBoolean("gameMenuEdgeHandle", true)
            prefs[GAME_MENU_HANDLE_STYLE] = json.optInt("gameMenuHandleStyle", GAME_MENU_HANDLE_STYLE_PILL).coerceIn(0, GAME_MENU_HANDLE_STYLE_COUNT - 1)
            prefs[GAME_MENU_HANDLE_SIZE] = json.optInt("gameMenuHandleSize", DEFAULT_GAME_MENU_HANDLE_SIZE).coerceIn(MIN_GAME_MENU_HANDLE_SIZE, MAX_GAME_MENU_HANDLE_SIZE)
            prefs[GAME_MENU_HANDLE_OPACITY] = json.optInt("gameMenuHandleOpacity", DEFAULT_GAME_MENU_HANDLE_OPACITY).coerceIn(MIN_GAME_MENU_HANDLE_OPACITY, MAX_GAME_MENU_HANDLE_OPACITY)
            prefs[GAME_MENU_HANDLE_LEFT] = json.optBoolean("gameMenuHandleLeft", false)
            prefs[GAME_MENU_HANDLE_GESTURES] = json.optInt("gameMenuHandleGestures", GAME_MENU_HANDLE_GESTURES_TAP_DOCK).coerceIn(GAME_MENU_HANDLE_GESTURES_TAP_DOCK, GAME_MENU_HANDLE_GESTURES_DOCK_ONLY)
            prefs[QUICK_DOCK_ACTIONS] = QuickDockConfig.serialize(QuickDockConfig.parse(json.optString("quickDockActions", "")))
            prefs[GAME_MENU_HANDLE_POSITION] = json.optDouble("gameMenuHandlePosition", DEFAULT_GAME_MENU_HANDLE_POSITION.toDouble()).toFloat().let { if (it.isNaN()) DEFAULT_GAME_MENU_HANDLE_POSITION else it.coerceIn(0f, 1f) }
            val importedMotion = json.optString("gameMenuMotion", GameMenuMotions.DEFAULT)
            val importedMotionJson = json.optString("gameMenuMotionJson").takeIf { it.isNotBlank() && it != "null" }
            if (GameMenuMotions.storeId(importedMotion) != null && GameMenuMotions.parse(importedMotionJson) != null) {
                prefs[GAME_MENU_MOTION] = importedMotion
                prefs[GAME_MENU_MOTION_JSON] = importedMotionJson!!
            } else {
                prefs[GAME_MENU_MOTION] = importedMotion.takeIf(GameMenuMotions::isBuiltIn) ?: GameMenuMotions.DEFAULT
                prefs.remove(GAME_MENU_MOTION_JSON)
            }
            json.optString("gameMenuHandleSkin").takeIf { it.isNotBlank() && it != "null" && it.length <= 48 }
                ?.let { prefs[GAME_MENU_HANDLE_SKIN] = it } ?: prefs.remove(GAME_MENU_HANDLE_SKIN)
            json.optString("gamepadHotkeys").takeIf { it.isNotBlank() && it != "null" }
                ?.let { prefs[GAMEPAD_HOTKEYS] = encodeHotkeys(decodeHotkeys(it)) } ?: prefs.remove(GAMEPAD_HOTKEYS)
            val importedGamePaths = json.optJSONArray("gamePaths")?.let { array ->
                buildList {
                    for (index in 0 until array.length()) {
                        array.optString(index).trim().takeIf(String::isNotBlank)?.let(::add)
                    }
                }
            }.orEmpty().ifEmpty {
                listOfNotNull(json.optString("gamePath").trim().takeIf(String::isNotBlank))
            }.distinct()
            if (importedGamePaths.isEmpty()) {
                prefs.remove(GAME_PATHS)
                prefs.remove(GAME_PATH)
            } else {
                prefs[GAME_PATHS] = JSONArray(importedGamePaths).toString()
                prefs[GAME_PATH] = importedGamePaths.first()
            }
            json.optString("emulatorDataPath").takeIf { it.isNotBlank() }?.let {
                prefs[EMULATOR_DATA_PATH] = it
            } ?: prefs.remove(EMULATOR_DATA_PATH)
            json.optString("coverDownloadBaseUrl").takeIf { it.isNotBlank() }?.let {
                prefs[COVER_DOWNLOAD_BASE_URL] = it.trim().trimEnd('/')
            } ?: prefs.remove(COVER_DOWNLOAD_BASE_URL)
            json.optString("arcadeCoverDownloadBaseUrl").takeIf { it.isNotBlank() }?.let {
                prefs[ARCADE_COVER_DOWNLOAD_BASE_URL] = it.trim().trimEnd('/')
            } ?: prefs.remove(ARCADE_COVER_DOWNLOAD_BASE_URL)
            prefs[COVER_ART_STYLE] = when (json.optInt("coverArtStyle", COVER_ART_STYLE_3D)) {
                COVER_ART_STYLE_DISABLED -> COVER_ART_STYLE_DISABLED
                COVER_ART_STYLE_3D -> COVER_ART_STYLE_3D
                else -> COVER_ART_STYLE_DEFAULT
            }
            prefs[ONBOARDING_COMPLETED] = json.optBoolean("onboardingCompleted", false)
            languageTag?.let { prefs[LANGUAGE_TAG] = it } ?: prefs.remove(LANGUAGE_TAG)
            prefs[ASPECT_RATIO] = normalizeAspectRatioPreference(json.optInt("aspectRatio", 1))
            DisplayCrop(
                left = json.optInt("displayCropLeft", DisplayCrop.ThinEdges.left),
                top = json.optInt("displayCropTop", DisplayCrop.ThinEdges.top),
                right = json.optInt("displayCropRight", DisplayCrop.ThinEdges.right),
                bottom = json.optInt("displayCropBottom", DisplayCrop.ThinEdges.bottom)
            ).sanitized().let { crop ->
                prefs[DISPLAY_CROP_LEFT] = crop.left
                prefs[DISPLAY_CROP_TOP] = crop.top
                prefs[DISPLAY_CROP_RIGHT] = crop.right
                prefs[DISPLAY_CROP_BOTTOM] = crop.bottom
            }
            prefs[AUDIO_VOLUME] = AudioDefaults.coerceVolume(json.optInt("audioVolume", AudioDefaults.VOLUME_DEFAULT))
            prefs[AUDIO_FAST_FORWARD_VOLUME] = AudioDefaults.coerceVolume(
                json.optInt("audioFastForwardVolume", AudioDefaults.VOLUME_DEFAULT)
            )
            prefs[AUDIO_MUTED] = json.optBoolean("audioMuted", false)
            prefs[AUDIO_INTERPOLATION] = AudioDefaults.coerceInterpolation(
                json.optInt("audioInterpolation", AudioDefaults.INTERPOLATION_DEFAULT)
            )
            prefs[AUDIO_SYNC_MODE] = AudioDefaults.coerceSyncMode(
                json.optInt("audioSyncMode", AudioDefaults.SYNC_DEFAULT)
            )
            prefs[AUDIO_LIGHTWEIGHT_SPU2] = json.optBoolean(
                "audioLightweightSpu2",
                AudioDefaults.LIGHTWEIGHT_SPU2_DEFAULT
            )
            prefs[AUDIO_BACKEND] = AudioDefaults.coerceBackend(
                json.optInt("audioBackend", AudioDefaults.BACKEND_DEFAULT)
            )
            prefs[AUDIO_BUFFER_MS] = AudioDefaults.coerceBufferMs(
                json.optInt("audioBufferMs", AudioDefaults.BUFFER_MS_DEFAULT)
            )
            prefs[AUDIO_OUTPUT_LATENCY_MS] = AudioDefaults.coerceOutputLatencyMs(
                json.optInt("audioOutputLatencyMs", AudioDefaults.OUTPUT_LATENCY_MS_DEFAULT)
            )
            prefs[AUDIO_MINIMAL_OUTPUT_LATENCY] = json.optBoolean(
                "audioMinimalOutputLatency",
                AudioDefaults.MINIMAL_OUTPUT_LATENCY_DEFAULT
            )
            prefs[AUTO_PROGRESSIVE_SCAN] = json.optBoolean("autoProgressiveScan", false)
            prefs[PAD_VIBRATION] = json.optBoolean("padVibration", true)
            prefs[PAD_VIBRATION_STRENGTH] = json.optInt("padVibrationStrength", DEFAULT_PAD_VIBRATION_STRENGTH).coerceIn(0, 150)
            prefs[PAD_VIBRATION_FALLBACK] = json.optBoolean("padVibrationFallback", true)
            prefs[SHOW_FPS] = json.optBoolean("showFps", false)
            prefs[FPS_OVERLAY_MODE] = json.optInt("fpsOverlayMode", FPS_OVERLAY_MODE_DETAILED)
            prefs[FPS_OVERLAY_CORNER] = json.optInt("fpsOverlayCorner", FPS_OVERLAY_CORNER_TOP_RIGHT).coerceIn(
                FPS_OVERLAY_CORNER_TOP_LEFT,
                FPS_OVERLAY_CORNER_BOTTOM_RIGHT
            )
            prefs[FPS_OVERLAY_SCALE] = json.optInt("fpsOverlayScale", DEFAULT_FPS_OVERLAY_SCALE).coerceIn(
                MIN_FPS_OVERLAY_SCALE,
                MAX_FPS_OVERLAY_SCALE
            )
            prefs[FPS_OVERLAY_METRICS] = PerformanceOverlayMetrics.sanitize(
                json.optInt("fpsOverlayMetrics", PerformanceOverlayMetrics.DEFAULT)
            )
            prefs[CONFIRM_SAVE_LOAD_ACTIONS] = json.optBoolean("confirmSaveLoadActions", true)
            prefs[BACK_BUTTON_EXITS_GAME] = json.optBoolean("backButtonExitsGame", false)
            prefs[COMPACT_CONTROLS] = json.optBoolean("compactControls", true)
            prefs[KEEP_SCREEN_ON] = json.optBoolean("keepScreenOn", true)
            prefs[RESPECT_DISPLAY_CUTOUT] = json.optBoolean("respectDisplayCutout", false)
            prefs[SHOW_RECENT_GAMES] = json.optBoolean("showRecentGames", true)
            prefs[SHOW_HOME_SEARCH] = json.optBoolean("showHomeSearch", false)
            prefs[PREFER_ENGLISH_GAME_TITLES] = json.optBoolean("preferEnglishGameTitles", false)
            prefs[GAME_SERIAL_EDITING_ENABLED] = json.optBoolean("gameSerialEditingEnabled", false)
            json.optJSONObject("gameSerialOverrides")?.let { overrides ->
                val restored = buildMap {
                    overrides.keys().forEach { key ->
                        val value = overrides.optString(key).trim()
                        if (key.isNotBlank() && value.isNotBlank()) put(key, value)
                    }
                }
                prefs[GAME_SERIAL_OVERRIDES] = encodeGameSerialOverrides(restored)
            }
            prefs[RECENT_GAMES] = json.optString("recentGames", "[]")
            prefs[HOME_LIBRARY_VIEW_MODE] = json.optInt("homeLibraryViewMode", 0).coerceIn(0, 2)
            prefs[SETTINGS_LOOK] = json.optInt("settingsLook", 0).coerceIn(0, 1)
            // Older backups have no saved sort choice; preserve the local selection.
            if (json.has("homeLibrarySortOption")) {
                prefs[HOME_LIBRARY_SORT_OPTION] = json.optString("homeLibrarySortOption", "TITLE_ASC")
            }
            // Older backups do not contain this preference; keep the current local choices.
            json.optJSONArray("hiddenGamePaths")?.let { paths ->
                prefs[HIDDEN_GAME_PATHS] = (0 until paths.length()).mapNotNull { index ->
                    (paths.opt(index) as? String)?.takeIf { it.isNotBlank() }
                }.toSet()
            }
            prefs[OVERLAY_SCALE] = json.optInt("overlayScale", 100)
            prefs[OVERLAY_OPACITY] = json.optInt("overlayOpacity", DEFAULT_OVERLAY_OPACITY)
                .coerceIn(OVERLAY_OPACITY_MIN, OVERLAY_OPACITY_MAX)
            prefs[OVERLAY_SHOW] = json.optBoolean("overlayShow", true)
            prefs[RACING_MODE] = json.optBoolean("racingMode", false)
            prefs[STICKY_BUTTONS] = json.optJSONArray("stickyButtons")?.let { array ->
                (0 until array.length()).mapNotNull { index ->
                    (array.opt(index) as? String)?.takeIf { it.isNotBlank() }
                }.toSet()
            } ?: emptySet()
            prefs[TOUCHSCREEN_RIGHT_STICK] = json.optBoolean(
                "touchscreenRightStick",
                DEFAULT_TOUCHSCREEN_RIGHT_STICK
            )
            prefs[TOUCHSCREEN_RIGHT_STICK_SENSITIVITY] = json.optInt(
                "touchscreenRightStickSensitivity",
                DEFAULT_TOUCHSCREEN_RIGHT_STICK_SENSITIVITY
            ).coerceIn(
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
            )
            prefs[TOUCHSCREEN_LEFT_STICK] = json.optBoolean(
                "touchscreenLeftStick",
                DEFAULT_TOUCHSCREEN_LEFT_STICK
            )
            prefs[TOUCHSCREEN_LEFT_STICK_SENSITIVITY] = json.optInt(
                "touchscreenLeftStickSensitivity",
                DEFAULT_TOUCHSCREEN_LEFT_STICK_SENSITIVITY
            ).coerceIn(
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
                TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
            )
            prefs[TOUCH_HAPTICS] = json.optBoolean("touchHaptics", false)
            prefs[STICK_TOGGLE_TARGET] = normalizeStickToggleTarget(json.optInt("stickToggleTarget", DEFAULT_STICK_TOGGLE_TARGET))
            prefs[TOUCH_HAPTICS_PRESET] = json.optInt("touchHapticsPreset", DEFAULT_TOUCH_HAPTICS_PRESET).coerceIn(TOUCH_HAPTICS_PRESET_SOFT, TOUCH_HAPTICS_PRESET_STRONG)
            prefs[TOUCH_HAPTICS_STRENGTH] = json.optInt("touchHapticsStrength", DEFAULT_TOUCH_HAPTICS_STRENGTH).coerceIn(10, 100)
            prefs[GYRO_MODE] = json.optInt("gyroMode", GYRO_MODE_OFF).coerceIn(GYRO_MODE_OFF, GYRO_MODE_LIGHT_GUN)
            prefs[GYRO_SENSITIVITY] = json.optInt("gyroSensitivity", DEFAULT_GYRO_SENSITIVITY).coerceIn(25, 300)
            prefs[GYRO_SMOOTHING] = json.optInt("gyroSmoothing", DEFAULT_GYRO_SMOOTHING).coerceIn(0, 90)
        prefs[GYRO_INVERT_X] = json.optBoolean("gyroInvertX", false)
        prefs[GYRO_INVERT_Y] = json.optBoolean("gyroInvertY", false)
        prefs[GYRO_STICK_TARGET] = json.optInt("gyroStickTarget", DEFAULT_GYRO_STICK_TARGET)
            .coerceIn(GYRO_STICK_RIGHT, GYRO_STICK_LEFT)
        prefs[LIGHT_GUN_AIM] = json.optInt("lightGunAim", DEFAULT_LIGHT_GUN_AIM)
            .coerceIn(LIGHT_GUN_AIM_GYRO, LIGHT_GUN_AIM_RIGHT_STICK)
        prefs[LIGHT_GUN_CURSOR] = json.optBoolean("lightGunCursorEnabled", true)
        prefs[USB_PORT1_DEVICE] = json.optInt("usbPort1Device", USB_DEVICE_NONE)
            .coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2)
        prefs[USB_PORT2_DEVICE] = json.optInt("usbPort2Device", USB_DEVICE_NONE)
            .coerceIn(USB_DEVICE_NONE, USB_DEVICE_GUNCON2)
            prefs[GAMEPAD_STICK_DEADZONE] = json.optInt("gamepadStickDeadzone", DEFAULT_GAMEPAD_STICK_DEADZONE).coerceIn(0, 35)
            prefs[GAMEPAD_LEFT_STICK_SENSITIVITY] = json.optInt("gamepadLeftStickSensitivity", DEFAULT_GAMEPAD_STICK_SENSITIVITY).coerceIn(50, 200)
            prefs[GAMEPAD_RIGHT_STICK_SENSITIVITY] = json.optInt("gamepadRightStickSensitivity", DEFAULT_GAMEPAD_STICK_SENSITIVITY).coerceIn(50, 200)
            prefs[GAMEPAD_LEFT_STICK_NEGATIVE_DEADZONE] = json.optInt(
                "gamepadLeftStickNegativeDeadzone",
                DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE
            ).coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
            prefs[GAMEPAD_RIGHT_STICK_NEGATIVE_DEADZONE] = json.optInt(
                "gamepadRightStickNegativeDeadzone",
                DEFAULT_GAMEPAD_STICK_NEGATIVE_DEADZONE
            ).coerceIn(0, GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
            prefs[GAMEPAD_LEFT_STICK_ANTI_DEADZONE] = json.optInt(
                "gamepadLeftStickAntiDeadzone",
                DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE
            ).coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
            prefs[GAMEPAD_RIGHT_STICK_ANTI_DEADZONE] = json.optInt(
                "gamepadRightStickAntiDeadzone",
                DEFAULT_GAMEPAD_STICK_ANTI_DEADZONE
            ).coerceIn(0, GAMEPAD_STICK_ANTI_DEADZONE_MAX)
            prefs[GAMEPAD_LEFT_STICK_CURVE] = json.optInt(
                "gamepadLeftStickCurve",
                DEFAULT_GAMEPAD_STICK_CURVE
            ).coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
            prefs[GAMEPAD_RIGHT_STICK_CURVE] = json.optInt(
                "gamepadRightStickCurve",
                DEFAULT_GAMEPAD_STICK_CURVE
            ).coerceIn(GAMEPAD_STICK_CURVE_MIN, GAMEPAD_STICK_CURVE_MAX)
            prefs[GAMEPAD_RIGHT_STICK_UP_TO_R2] = json.optBoolean("gamepadRightStickUpToR2", false)
            prefs[GAMEPAD_RIGHT_STICK_DOWN_TO_L2] = json.optBoolean("gamepadRightStickDownToL2", false)
            prefs[GAMEPAD_BUTTON_HAPTICS] = json.optBoolean("gamepadButtonHaptics", false)
            prefs[PRESSURE_MODIFIER_AMOUNT] = json.optInt("pressureModifierAmount", DEFAULT_PRESSURE_MODIFIER_AMOUNT).coerceIn(1, 100)
            prefs[ENABLE_FAST_BOOT] = json.optBoolean("enableFastBoot", true)
            prefs[EE_CYCLE_RATE] = json.optInt("eeCycleRate", 0)
            prefs[EE_CYCLE_SKIP] = json.optInt("eeCycleSkip", 0)
            prefs[ENABLE_EE_RECOMPILER] = json.optBoolean("enableEeRecompiler", true)
            prefs[ENABLE_IOP_RECOMPILER] = json.optBoolean("enableIopRecompiler", true)
            prefs[ENABLE_VU0_RECOMPILER] = json.optBoolean("enableVu0Recompiler", true)
            prefs[ENABLE_VU1_RECOMPILER] = json.optBoolean("enableVu1Recompiler", true)
            fun readStringSet(key: String, prefsKey: androidx.datastore.preferences.core.Preferences.Key<Set<String>>) {
                json.optJSONArray(key)?.let { arr ->
                    prefs[prefsKey] = (0 until arr.length()).mapNotNull { index ->
                        (arr.opt(index) as? String)?.takeIf { it.isNotBlank() }
                    }.toSet()
                }
            }
            readStringSet("disabledEeOpcodeFamilies", DISABLED_EE_OPCODE_FAMILIES)
            readStringSet("disabledEeOpcodes", DISABLED_EE_OPCODES)
            readStringSet("disabledIopOpcodeFamilies", DISABLED_IOP_OPCODE_FAMILIES)
            readStringSet("disabledIopOpcodes", DISABLED_IOP_OPCODES)
            readStringSet("disabledVu0OpcodeFamilies", DISABLED_VU0_OPCODE_FAMILIES)
            readStringSet("disabledVu1OpcodeFamilies", DISABLED_VU1_OPCODE_FAMILIES)
            prefs[ENABLE_FASTMEM] = json.optBoolean("enableFastmem", true)
            prefs[EE_FPU_ROUND_MODE] = sanitizeFloatRoundMode(json.optInt("eeFpuRoundMode", DEFAULT_EE_FPU_ROUND_MODE), DEFAULT_EE_FPU_ROUND_MODE)
            prefs[VU0_ROUND_MODE] = sanitizeFloatRoundMode(json.optInt("vu0RoundMode", DEFAULT_VU_ROUND_MODE), DEFAULT_VU_ROUND_MODE)
            prefs[VU1_ROUND_MODE] = sanitizeFloatRoundMode(json.optInt("vu1RoundMode", DEFAULT_VU_ROUND_MODE), DEFAULT_VU_ROUND_MODE)
            prefs[EE_FPU_CLAMPING_MODE] = sanitizeClampingMode(json.optInt("eeFpuClampingMode", DEFAULT_EE_FPU_CLAMPING_MODE), DEFAULT_EE_FPU_CLAMPING_MODE)
            val legacyVuClampingMode = json.optInt("vuClampingMode", DEFAULT_VU0_CLAMPING_MODE)
            prefs[VU0_CLAMPING_MODE] = sanitizeClampingMode(json.optInt("vu0ClampingMode", legacyVuClampingMode), DEFAULT_VU0_CLAMPING_MODE)
            prefs[VU1_CLAMPING_MODE] = sanitizeClampingMode(json.optInt("vu1ClampingMode", DEFAULT_VU1_CLAMPING_MODE), DEFAULT_VU1_CLAMPING_MODE)
            prefs[ENABLE_GAME_FIXES] = json.optBoolean("enableGameFixes", true)
            prefs[AUTO_GS_HARDWARE_FIXES] = json.optBoolean("autoGsHardwareFixes", DEFAULT_AUTO_GS_HARDWARE_FIXES)
            prefs[ENABLE_EE_TIMING_HACK] = json.optBoolean("enableEeTimingHack", false)
            prefs[ENABLE_WAIT_LOOP_SPEEDHACK] = json.optBoolean("enableWaitLoopSpeedhack", true)
            prefs[ENABLE_INTC_STAT_SPEEDHACK] = json.optBoolean("enableIntcStatSpeedhack", true)
            prefs[ENABLE_VU_FLAG_HACK] = json.optBoolean("enableVuFlagHack", true)
            prefs[ENABLE_INSTANT_VU1] = json.optBoolean("enableInstantVu1", true)
            prefs[ENABLE_MTVU] = json.optBoolean("enableMtvu", true)
            prefs[ENABLE_IOP_THREAD] = json.optBoolean("enableIopThread", true)
            prefs[ENABLE_VU_AOT] = json.optBoolean("enableVUAot", true)
            prefs[ENABLE_EE_PRECOMPILE] = json.optBoolean("enableEePrecompile", false)
            prefs[ENABLE_GS_BACK_THREAD] = json.optBoolean("enableGsBackThread", false)
            prefs[ENABLE_THREAD_PINNING] = json.optBoolean("enableThreadPinning", DEFAULT_THREAD_PINNING)
            prefs[ENABLE_FAST_CDVD] = json.optBoolean("enableFastCdvd", false)
            prefs[HW_DOWNLOAD_MODE] = GsHackDefaults.coerceHardwareDownloadMode(
                json.optInt("hwDownloadMode", GsHackDefaults.HW_DOWNLOAD_MODE_DEFAULT)
            )
            prefs[HW_DOWNLOAD_MODE_USER_OVERRIDE] = json.has("hwDownloadMode") &&
                json.optBoolean("hwDownloadModeUserOverride", true)
            prefs[FRAME_SKIP] = GsHackDefaults.coerceFrameSkip(
                json.optInt("frameSkip", GsHackDefaults.FRAME_SKIP_DEFAULT)
            )
            prefs[SKIP_DUPLICATE_FRAMES] = json.optBoolean("skipDuplicateFrames", true)
            prefs[LOW_LATENCY_MODE] = json.optBoolean("lowLatencyMode", false)
            prefs[DISPLAY_RESOLUTION] = DisplayResolution.coerce(json.optInt("displayResolution", DisplayResolution.SCREEN))
            prefs[TEXTURE_FILTERING] = GsHackDefaults.coerceBilinearFiltering(
                json.optInt("textureFiltering", GsHackDefaults.BILINEAR_FILTERING_DEFAULT)
            )
            prefs[TRILINEAR_FILTERING] = GsHackDefaults.coerceTrilinearFiltering(
                json.optInt("trilinearFiltering", GsHackDefaults.TRILINEAR_FILTERING_DEFAULT)
            )
            val importedBlendingAccuracy = if (json.has("blendingAccuracy")) {
                json.optInt("blendingAccuracy")
            } else {
                GsHackDefaults.BLENDING_ACCURACY_DEFAULT
            }
            prefs[BLENDING_ACCURACY] = GsHackDefaults.coerceBlendingAccuracy(importedBlendingAccuracy)
            prefs[BLENDING_ACCURACY_USER_OVERRIDE] = json.has("blendingAccuracy") &&
                json.optBoolean("blendingAccuracyUserOverride", true)
            prefs[TEXTURE_PRELOADING] = GsHackDefaults.coerceTexturePreloading(
                json.optInt("texturePreloading", GsHackDefaults.TEXTURE_PRELOADING_DEFAULT)
            )
            prefs[TEXTURE_UPSCALE_MODE] = GsHackDefaults.coerceTextureUpscaleMode(json.optInt("textureUpscaleMode", GsHackDefaults.TEXTURE_UPSCALE_DEFAULT))
            prefs[TEXTURE_REPLACEMENTS_ENABLED] = json.optBoolean("textureReplacementsEnabled", false)
            prefs[TEXTURE_REPLACEMENTS_ASYNC] = json.optBoolean("textureReplacementsAsync", true)
            prefs[TEXTURE_REPLACEMENTS_PRECACHE] = json.optBoolean("textureReplacementsPrecache", false)
            prefs[TEXTURE_DUMPING_ENABLED] = json.optBoolean("textureDumpingEnabled", false)
            prefs[ENABLE_FXAA] = json.optBoolean("enableFxaa", false)
            prefs[SGSR_MODE] = json.optInt("sgsrMode", 0).coerceIn(0, 3)
            prefs[CAS_MODE] = json.optInt("casMode", 0).coerceIn(0, 2)
            prefs[CAS_SHARPNESS] = json.optInt("casSharpness", 50).coerceIn(0, 100)
            prefs[TV_SHADER] = GsHackDefaults.coerceTvShader(
                json.optInt("tvShader", GsHackDefaults.TV_SHADER_DEFAULT)
            )
            prefs[ENABLE_WIDESCREEN_PATCHES] = json.optBoolean("enableWidescreenPatches", false)
            prefs[ENABLE_NO_INTERLACING_PATCHES] = json.optBoolean("enableNoInterlacingPatches", false)
            prefs[DEINTERLACE_MODE] = GsHackDefaults.coerceDeinterlaceMode(
                json.optInt("deinterlaceMode", GsHackDefaults.DEINTERLACE_MODE_DEFAULT)
            )
            prefs[DITHERING] = GsHackDefaults.coerceDithering(
                json.optInt("dithering", GsHackDefaults.DITHERING_DEFAULT)
            )
            prefs[ANTI_BLUR] = json.optBoolean("antiBlur", GsHackDefaults.ANTI_BLUR_DEFAULT)
            prefs[ANISOTROPIC_FILTERING] = GsHackDefaults.coerceAnisotropicFiltering(
                json.optInt("anisotropicFiltering", GsHackDefaults.ANISOTROPIC_FILTERING_DEFAULT)
            )
            prefs[ENABLE_HW_MIPMAPPING] = json.optBoolean("enableHwMipmapping", GsHackDefaults.HW_MIPMAPPING_DEFAULT)
            prefs[HW_ROV] = json.optBoolean("hwRov", false)
            prefs[CPU_SPRITE_RENDER_SIZE] = json.optInt("cpuSpriteRenderSize", GsHackDefaults.CPU_SPRITE_RENDER_SIZE_DEFAULT).coerceIn(0, 10)
            prefs[CPU_SPRITE_RENDER_LEVEL] = json.optInt("cpuSpriteRenderLevel", GsHackDefaults.CPU_SPRITE_RENDER_LEVEL_DEFAULT).coerceIn(0, 2)
            prefs[SOFTWARE_CLUT_RENDER] = json.optInt("softwareClutRender", GsHackDefaults.SOFTWARE_CLUT_RENDER_DEFAULT).coerceIn(0, 2)
            prefs[GPU_TARGET_CLUT_MODE] = json.optInt("gpuTargetClutMode", GsHackDefaults.GPU_TARGET_CLUT_DEFAULT).coerceIn(0, 2)
            prefs[SKIP_DRAW_START] = json.optInt("skipDrawStart", 0).coerceIn(0, 5000)
            prefs[SKIP_DRAW_END] = json.optInt("skipDrawEnd", json.optInt("skipDraw", 0)).coerceIn(0, 5000)
            prefs[AUTO_FLUSH_HARDWARE] = json.optInt("autoFlushHardware", GsHackDefaults.AUTO_FLUSH_DEFAULT).coerceIn(0, 2)
            prefs[CPU_FRAMEBUFFER_CONVERSION] = json.optBoolean("cpuFramebufferConversion", false)
            prefs[DISABLE_DEPTH_CONVERSION] = json.optBoolean("disableDepthConversion", false)
            prefs[DISABLE_SAFE_FEATURES] = json.optBoolean("disableSafeFeatures", false)
            prefs[DISABLE_RENDER_FIXES] = json.optBoolean("disableRenderFixes", false)
            prefs[PRELOAD_FRAME_DATA] = json.optBoolean("preloadFrameData", false)
            prefs[DISABLE_PARTIAL_INVALIDATION] = json.optBoolean("disablePartialInvalidation", false)
            prefs[TEXTURE_INSIDE_RT] = json.optInt("textureInsideRt", GsHackDefaults.TEXTURE_INSIDE_RT_DEFAULT).coerceIn(0, 2)
            prefs[READ_TARGETS_ON_CLOSE] = json.optBoolean("readTargetsOnClose", false)
            prefs[ESTIMATE_TEXTURE_REGION] = json.optBoolean("estimateTextureRegion", false)
            prefs[GPU_PALETTE_CONVERSION] = json.optBoolean("gpuPaletteConversion", false)
            prefs[HALF_PIXEL_OFFSET] = json.optInt("halfPixelOffset", GsHackDefaults.HALF_PIXEL_OFFSET_DEFAULT).coerceIn(0, 5)
            prefs[NATIVE_SCALING] = GsHackDefaults.coerceNativeScaling(
                json.optInt("nativeScaling", GsHackDefaults.NATIVE_SCALING_DEFAULT)
            )
            prefs[ROUND_SPRITE] = json.optInt("roundSprite", GsHackDefaults.ROUND_SPRITE_DEFAULT).coerceIn(0, 2)
            prefs[BILINEAR_UPSCALE] = json.optInt("bilinearUpscale", GsHackDefaults.BILINEAR_UPSCALE_DEFAULT).coerceIn(0, 2)
            prefs[TEXTURE_OFFSET_X] = json.optInt("textureOffsetX", 0).coerceIn(-4096, 4096)
            prefs[TEXTURE_OFFSET_Y] = json.optInt("textureOffsetY", 0).coerceIn(-4096, 4096)
            prefs[ALIGN_SPRITE] = json.optBoolean("alignSprite", false)
            prefs[MERGE_SPRITE] = json.optBoolean("mergeSprite", false)
            prefs[FORCE_EVEN_SPRITE_POSITION] = json.optBoolean("forceEvenSpritePosition", false)
            prefs[NATIVE_PALETTE_DRAW] = json.optBoolean("nativePaletteDraw", false)
            prefs[ENABLE_AUTO_GAMEPAD] = json.optBoolean("enableAutoGamepad", true)
            prefs[PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE] = json.optBoolean(
                "preferExternalGamepadPlayerOne",
                DEFAULT_PREFER_EXTERNAL_GAMEPAD_PLAYER_ONE
            )
            prefs[HIDE_OVERLAY_ON_GAMEPAD] = json.optBoolean("hideOverlayOnGamepad", true)
            prefs[FAST_CONTROL_RESPONSE] = json.optBoolean("fastControlResponse", false)
            prefs[FLOATING_QUICK_ACTIONS_ENABLED] = json.optBoolean("floatingQuickActionsEnabled", false)
            json.optString("floatingQuickSavePosition").takeIf { it.isNotBlank() }?.let { prefs[FLOATING_QUICK_SAVE_POSITION] = it } ?: prefs.remove(FLOATING_QUICK_SAVE_POSITION)
            json.optString("floatingQuickLoadPosition").takeIf { it.isNotBlank() }?.let { prefs[FLOATING_QUICK_LOAD_POSITION] = it } ?: prefs.remove(FLOATING_QUICK_LOAD_POSITION)
            prefs[ORIENTATION_LOCK] = normalizeOrientationLock(json.optInt("orientationLock", ORIENTATION_LOCK_AUTO))
            prefs[EMULATION_ALLOWS_BOTH_ORIENTATIONS] = json.optBoolean("emulationAllowsBothOrientations", false)
            json.optString("gamepadBindings").takeIf { it.isNotBlank() }?.let { prefs[GAMEPAD_BINDINGS] = it } ?: prefs.remove(GAMEPAD_BINDINGS)
            prefs[KEYBOARD_ENABLED] = json.optBoolean("keyboardEnabled", true)
            json.optString("keyboardBindings").takeIf { it.isNotBlank() }?.let { prefs[KEYBOARD_BINDINGS] = it } ?: prefs.remove(KEYBOARD_BINDINGS)
            prefs[KEYBOARD_TARGET_PAD] = json.optInt("keyboardTargetPad", 0).coerceIn(0, 1)
            prefs[MOUSE_ENABLED] = json.optBoolean("mouseEnabled", true)
            json.optString("mouseBindings").takeIf { it.isNotBlank() }?.let { prefs[MOUSE_BINDINGS] = it } ?: prefs.remove(MOUSE_BINDINGS)
            prefs[MOUSE_TARGET_PAD] = json.optInt("mouseTargetPad", 0).coerceIn(0, 1)
            prefs[MOUSE_AIM_MODE] = json.optInt("mouseAimMode", MOUSE_AIM_OFF)
                .coerceIn(MOUSE_AIM_OFF, MOUSE_AIM_LEFT_STICK)
            prefs[MOUSE_SENSITIVITY] = json.optInt("mouseSensitivity", DEFAULT_MOUSE_SENSITIVITY)
                .coerceIn(MOUSE_SENSITIVITY_MIN, MOUSE_SENSITIVITY_MAX)
            prefs[MOUSE_VERTICAL_SENSITIVITY] = json.optInt(
                "mouseVerticalSensitivity",
                DEFAULT_MOUSE_VERTICAL_SENSITIVITY
            ).coerceIn(MOUSE_VERTICAL_SENSITIVITY_MIN, MOUSE_VERTICAL_SENSITIVITY_MAX)
            prefs[MOUSE_SMOOTHING] = json.optInt("mouseSmoothing", DEFAULT_MOUSE_SMOOTHING)
                .coerceIn(MOUSE_SMOOTHING_MIN, MOUSE_SMOOTHING_MAX)
            prefs[MOUSE_AIM_DEADZONE] = json.optInt("mouseAimDeadzone", DEFAULT_MOUSE_DEADZONE)
                .coerceIn(MOUSE_DEADZONE_MIN, MOUSE_DEADZONE_MAX)
            prefs[MOUSE_INVERT_X] = json.optBoolean("mouseInvertX", false)
            prefs[MOUSE_INVERT_Y] = json.optBoolean("mouseInvertY", false)
            prefs[MOUSE_CAPTURE_CURSOR] = json.optBoolean("mouseCaptureCursor", true)
            prefs[MOUSE_LEFT_HANDED] = json.optBoolean("mouseLeftHanded", false)
            prefs[MOUSE_WHEEL_MODE] = json.optInt("mouseWheelMode", MOUSE_WHEEL_OFF)
                .coerceIn(MOUSE_WHEEL_OFF, MOUSE_WHEEL_SHOULDERS)
            prefs[MOUSE_WHEEL_PULSE_MS] = json.optInt(
                "mouseWheelPulseMs",
                DEFAULT_MOUSE_WHEEL_PULSE_MS
            ).coerceIn(MOUSE_WHEEL_PULSE_MIN_MS, MOUSE_WHEEL_PULSE_MAX_MS)
            json.optString("gamepadDeviceAssignments").takeIf { it.isNotBlank() }?.let { prefs[GAMEPAD_DEVICE_ASSIGNMENTS] = it } ?: prefs.remove(GAMEPAD_DEVICE_ASSIGNMENTS)
            json.optString("gamepadIgnoredDevices").takeIf { it.isNotBlank() }?.let { prefs[GAMEPAD_IGNORED_DEVICES] = it } ?: prefs.remove(GAMEPAD_IGNORED_DEVICES)
            prefs[GPU_DRIVER_TYPE] = json.optInt("gpuDriverType", 0)
            json.optString("customDriverPath").takeIf { it.isNotBlank() }?.let { prefs[CUSTOM_DRIVER_PATH] = it } ?: prefs.remove(CUSTOM_DRIVER_PATH)
            prefs[DEV9_ETHERNET_ENABLED] = json.optBoolean("dev9EthernetEnabled", false)
            prefs[DEV9_ETHERNET_DEVICE] = json.optString("dev9EthernetDevice", "Auto").ifBlank { "Auto" }
            prefs[DEV9_INTERCEPT_DHCP] = json.optBoolean("dev9InterceptDhcp", false)
            prefs[DEV9_DNS1_MODE] = sanitizeDev9DnsMode(json.optString("dev9Dns1Mode", DEV9_DNS_MODE_AUTO))
            prefs[DEV9_DNS1] = sanitizeIpv4(json.optString("dev9Dns1", "0.0.0.0"))
            prefs[DEV9_DNS2_MODE] = sanitizeDev9DnsMode(json.optString("dev9Dns2Mode", DEV9_DNS_MODE_AUTO))
            prefs[DEV9_DNS2] = sanitizeIpv4(json.optString("dev9Dns2", "0.0.0.0"))
            prefs[DEV9_LOG_DHCP] = json.optBoolean("dev9LogDhcp", false)
            prefs[DEV9_LOG_DNS] = json.optBoolean("dev9LogDns", false)
            prefs[DEV9_LOCAL_LINK_MODE] = sanitizeLocalLinkMode(json.optInt("dev9LocalLinkMode", DEV9_LOCAL_LINK_OFF))
            prefs[DEV9_LOCAL_LINK_ADDRESS] = sanitizeIpv4(json.optString("dev9LocalLinkAddress", "192.168.43.1"), "192.168.43.1")
            prefs[DEV9_LOCAL_LINK_PORT] = json.optInt("dev9LocalLinkPort", DEFAULT_LOCAL_LINK_PORT).coerceIn(1024, 65535)
            prefs[DEV9_LOCAL_LINK_PEER_ID] = json.optInt("dev9LocalLinkPeerId", defaultLocalLinkPeerId()).coerceIn(2, 65533)
            prefs[DEV9_LOCAL_LINK_ROOM_CODE] = sanitizeLocalLinkRoomCode(json.optString("dev9LocalLinkRoomCode", ""))
            prefs[FRAME_LIMIT_ENABLED] = json.optBoolean("frameLimitEnabled", true)
            prefs[VSYNC_ENABLED] = json.optBoolean("vSyncEnabled", false)
            prefs[FAST_FORWARD_SPEED] = sanitizeFastForwardSpeed(json.optDouble("fastForwardSpeed", DEFAULT_FAST_FORWARD_SPEED.toDouble()).toFloat())
            prefs[TARGET_FPS] = json.optInt("targetFps", 0).let { if (it <= 0) 0 else it.coerceIn(20, 120) }
            prefs[NTSC_FRAMERATE] = sanitizeRegionFramerate(json.optDouble("ntscFramerate", DEFAULT_NTSC_FRAMERATE.toDouble()).toFloat(), DEFAULT_NTSC_FRAMERATE)
            prefs[PAL_FRAMERATE] = sanitizeRegionFramerate(json.optDouble("palFramerate", DEFAULT_PAL_FRAMERATE.toDouble()).toFloat(), DEFAULT_PAL_FRAMERATE)
            prefs[AUTO_SAVE_ENABLED] = json.optBoolean("autoSaveEnabled", false)
            prefs[AUTO_SAVE_INTERVAL_MINUTES] = json.optInt("autoSaveIntervalMinutes", 1).coerceIn(1, 999)
            val importedOverlayVersion = json.optInt("overlayLayoutVersion", 0)
            json.optString("dpadOffset").takeIf { it.isNotBlank() }?.let {
                prefs[DPAD_OFFSET] = if (importedOverlayVersion >= 12) {
                    it
                } else {
                    val (x, y) = parseOffsetStr(it, DEFAULT_DPAD_OFFSET_X to DEFAULT_DPAD_OFFSET_Y)
                    formatOffsetStr(x + LEFT_SIDE_LAYOUT_SHIFT_X, y)
                }
            } ?: prefs.remove(DPAD_OFFSET)
            json.optString("lstickOffset").takeIf { it.isNotBlank() }?.let {
                prefs[LSTICK_OFFSET] = if (importedOverlayVersion >= 12) {
                    it
                } else {
                    val (x, y) = parseOffsetStr(it, DEFAULT_LSTICK_OFFSET_X to DEFAULT_LSTICK_OFFSET_Y)
                    formatOffsetStr(x + LEFT_SIDE_LAYOUT_SHIFT_X, y)
                }
            } ?: prefs.remove(LSTICK_OFFSET)
            json.optString("rstickOffset").takeIf { it.isNotBlank() }?.let { prefs[RSTICK_OFFSET] = it } ?: prefs.remove(RSTICK_OFFSET)
            json.optString("actionOffset").takeIf { it.isNotBlank() }?.let { prefs[ACTION_OFFSET] = it } ?: prefs.remove(ACTION_OFFSET)
            json.optString("lbtnOffset").takeIf { it.isNotBlank() }?.let { prefs[LBTN_OFFSET] = it } ?: prefs.remove(LBTN_OFFSET)
            json.optString("rbtnOffset").takeIf { it.isNotBlank() }?.let { prefs[RBTN_OFFSET] = it } ?: prefs.remove(RBTN_OFFSET)
            json.optString("centerOffset").takeIf { it.isNotBlank() }?.let { prefs[CENTER_OFFSET] = it } ?: prefs.remove(CENTER_OFFSET)
            prefs[STICK_SCALE] = json.optInt("stickScale", OVERLAY_CONTROL_SCALE_DEFAULT)
                .coerceIn(OVERLAY_CONTROL_SCALE_MIN, OVERLAY_CONTROL_SCALE_MAX)
            prefs[LEFT_STICK_SENSITIVITY] = json.optInt("leftStickSensitivity", 100).coerceIn(50, 200)
            prefs[RIGHT_STICK_SENSITIVITY] = json.optInt("rightStickSensitivity", 100).coerceIn(50, 200)
            prefs[INVERT_LEFT_STICK] = json.optBoolean("invertLeftStick", false)
            prefs[INVERT_RIGHT_STICK] = json.optBoolean("invertRightStick", false)
            prefs[INVERT_LEFT_STICK_HORIZONTAL] = json.optBoolean("invertLeftStickHorizontal", false)
            prefs[INVERT_RIGHT_STICK_HORIZONTAL] = json.optBoolean("invertRightStickHorizontal", false)
            prefs[LEFT_STICK_AS_DPAD] = json.optBoolean("leftStickAsDpad", false)
            prefs[STICK_SURFACE_MODE] = json.optBoolean("stickSurfaceMode", false)
            json.optString("controlLayouts").takeIf { it.isNotBlank() }?.let { prefs[CONTROL_LAYOUTS] = it } ?: prefs.remove(CONTROL_LAYOUTS)
            migrateGlobalStickSurfaceMode(prefs)
            json.optString("memoryCardSlot1").takeIf { it.isNotBlank() }?.let { prefs[MEMORY_CARD_SLOT1] = it } ?: prefs.remove(MEMORY_CARD_SLOT1)
            json.optString("memoryCardSlot2").takeIf { it.isNotBlank() }?.let { prefs[MEMORY_CARD_SLOT2] = it } ?: prefs.remove(MEMORY_CARD_SLOT2)
        }
    }

    private fun readUpscale(prefs: Preferences): Float {
        return (prefs[UPSCALE]
            ?: prefs[UPSCALE_LEGACY]?.toFloat()
            ?: 1f).let(::normalizeUpscale)
    }

    private fun sanitizeRegionFramerate(value: Float?, fallback: Float): Float {
        val raw = value ?: fallback
        return if (raw.isFinite()) raw.coerceIn(20f, 120f) else fallback
    }

    private fun sanitizeFloatRoundMode(value: Int?, fallback: Int): Int {
        return when (value) {
            FLOAT_ROUND_NEAREST,
            FLOAT_ROUND_NEGATIVE,
            FLOAT_ROUND_POSITIVE,
            FLOAT_ROUND_CHOP -> value
            else -> fallback
        }
    }

    private fun sanitizeClampingMode(value: Int?, fallback: Int): Int {
        return when (value) {
            CLAMPING_NONE,
            CLAMPING_NORMAL,
            CLAMPING_EXTRA,
            CLAMPING_FULL -> value
            else -> fallback
        }
    }

    private fun sanitizeFastForwardSpeed(value: Float?): Float {
        val raw = value ?: DEFAULT_FAST_FORWARD_SPEED
        return if (raw.isFinite()) raw.coerceIn(MIN_FAST_FORWARD_SPEED, MAX_FAST_FORWARD_SPEED) else DEFAULT_FAST_FORWARD_SPEED
    }

    suspend fun setAchievementsEnabled(enabled: Boolean) {
        context.dataStore.edit { it[ACHIEVEMENTS_ENABLED] = enabled }
    }

    suspend fun setAchievementsHardcore(enabled: Boolean) {
        context.dataStore.edit { prefs ->
            prefs[ACHIEVEMENTS_HARDCORE] = enabled
            if (enabled) {
                prefs[ENABLE_CHEATS] = false
                prefs[FRAME_LIMIT_ENABLED] = true
            }
        }
    }

    suspend fun setAchievementsNotifications(enabled: Boolean) {
        context.dataStore.edit { it[ACHIEVEMENTS_NOTIFICATIONS] = enabled }
    }

    suspend fun setAchievementsLeaderboardNotifications(enabled: Boolean) {
        context.dataStore.edit { it[ACHIEVEMENTS_LEADERBOARD_NOTIFICATIONS] = enabled }
    }

    suspend fun setAchievementsIndicators(enabled: Boolean) {
        context.dataStore.edit { it[ACHIEVEMENTS_INDICATORS] = enabled }
    }

    suspend fun setAchievementsLeaderboardTrackers(enabled: Boolean) {
        context.dataStore.edit { it[ACHIEVEMENTS_LEADERBOARD_TRACKERS] = enabled }
    }

    suspend fun setAchievementsSoundEffects(enabled: Boolean) {
        context.dataStore.edit { it[ACHIEVEMENTS_SOUND_EFFECTS] = enabled }
    }

    suspend fun setAchievementsUnlockSound(path: String?, displayName: String?) {
        context.dataStore.edit { prefs ->
            if (path.isNullOrBlank() || displayName.isNullOrBlank()) {
                prefs.remove(ACHIEVEMENTS_UNLOCK_SOUND_PATH)
                prefs.remove(ACHIEVEMENTS_UNLOCK_SOUND_NAME)
            } else {
                prefs[ACHIEVEMENTS_UNLOCK_SOUND_PATH] = path
                prefs[ACHIEVEMENTS_UNLOCK_SOUND_NAME] = displayName
            }
        }
    }

    suspend fun setAchievementsUsername(username: String?) {
        context.dataStore.edit { prefs ->
            if (username == null) prefs.remove(ACHIEVEMENTS_USERNAME)
            else prefs[ACHIEVEMENTS_USERNAME] = username
        }
    }

    private val achievementsSecrets by lazy { RetroAchievementsSecretStore(context) }

    /**
     * One-time move of the plaintext RetroAchievements token/password out of DataStore into the
     * Keystore-backed store. Plaintext is only deleted after the secure write succeeded.
     */
    private fun migrateAchievementsSecrets() {
        if (achievementsSecretsMigrated) return
        synchronized(AppPreferences::class.java) {
            if (achievementsSecretsMigrated) return
            val plain = kotlinx.coroutines.runBlocking {
                context.dataStore.data.map { it[ACHIEVEMENTS_TOKEN] to it[ACHIEVEMENTS_PASSWORD] }.first()
            }
            var removeToken = plain.first == null
            var removePassword = plain.second == null
            plain.first?.let { legacy ->
                removeToken = achievementsSecrets.load(RetroAchievementsSecretStore.TOKEN) != null ||
                    achievementsSecrets.save(RetroAchievementsSecretStore.TOKEN, legacy)
            }
            plain.second?.let { legacy ->
                removePassword = achievementsSecrets.load(RetroAchievementsSecretStore.PASSWORD) != null ||
                    achievementsSecrets.save(RetroAchievementsSecretStore.PASSWORD, legacy)
            }
            if (removeToken || removePassword) {
                kotlinx.coroutines.runBlocking {
                    context.dataStore.edit { prefs ->
                        if (removeToken) prefs.remove(ACHIEVEMENTS_TOKEN)
                        if (removePassword) prefs.remove(ACHIEVEMENTS_PASSWORD)
                    }
                }
            }
            // A failed secure write keeps the plaintext as a fallback and retries next launch.
            achievementsSecretsMigrated = removeToken && removePassword
        }
    }

    suspend fun setAchievementsToken(token: String?) {
        migrateAchievementsSecrets()
        if (!token.isNullOrEmpty() && achievementsSecrets.save(RetroAchievementsSecretStore.TOKEN, token)) {
            context.dataStore.edit { prefs -> prefs.remove(ACHIEVEMENTS_TOKEN) }
            return
        }
        achievementsSecrets.remove(RetroAchievementsSecretStore.TOKEN)
        context.dataStore.edit { prefs ->
            if (token == null) prefs.remove(ACHIEVEMENTS_TOKEN)
            else prefs[ACHIEVEMENTS_TOKEN] = token
        }
    }

    suspend fun setAchievementsLoginTimestamp(timestamp: String?) {
        context.dataStore.edit { prefs ->
            if (timestamp == null) prefs.remove(ACHIEVEMENTS_LOGIN_TIMESTAMP)
            else prefs[ACHIEVEMENTS_LOGIN_TIMESTAMP] = timestamp
        }
    }

    suspend fun setAchievementsAvatarPath(avatarPath: String?) {
        context.dataStore.edit { prefs ->
            if (avatarPath.isNullOrBlank()) prefs.remove(ACHIEVEMENTS_AVATAR_PATH)
            else prefs[ACHIEVEMENTS_AVATAR_PATH] = avatarPath
        }
    }

    suspend fun setAchievementsProfileCache(cache: AchievementsProfileCache?) {
        context.dataStore.edit { prefs ->
            if (cache == null) {
                prefs.remove(ACHIEVEMENTS_PROFILE_USERNAME)
                prefs.remove(ACHIEVEMENTS_DISPLAY_NAME)
                prefs.remove(ACHIEVEMENTS_AVATAR_PATH)
                prefs.remove(ACHIEVEMENTS_POINTS)
                prefs.remove(ACHIEVEMENTS_SOFTCORE_POINTS)
                prefs.remove(ACHIEVEMENTS_UNREAD_MESSAGES)
                prefs.remove(ACHIEVEMENTS_PROFILE_UPDATED_AT)
            } else {
                prefs[ACHIEVEMENTS_PROFILE_USERNAME] = cache.username
                prefs[ACHIEVEMENTS_DISPLAY_NAME] = cache.displayName
                if (cache.avatarPath.isNullOrBlank()) prefs.remove(ACHIEVEMENTS_AVATAR_PATH)
                else prefs[ACHIEVEMENTS_AVATAR_PATH] = cache.avatarPath
                prefs[ACHIEVEMENTS_POINTS] = cache.points.coerceAtLeast(0)
                prefs[ACHIEVEMENTS_SOFTCORE_POINTS] = cache.softcorePoints.coerceAtLeast(0)
                prefs[ACHIEVEMENTS_UNREAD_MESSAGES] = cache.unreadMessages.coerceAtLeast(0)
                prefs[ACHIEVEMENTS_PROFILE_UPDATED_AT] = cache.updatedAtMillis
            }
        }
    }

    suspend fun setAchievementsRememberPassword(remember: Boolean) {
        migrateAchievementsSecrets()
        context.dataStore.edit { prefs ->
            prefs[ACHIEVEMENTS_REMEMBER_PASSWORD] = remember
            if (!remember) {
                prefs.remove(ACHIEVEMENTS_PASSWORD)
            }
        }
        if (!remember) achievementsSecrets.remove(RetroAchievementsSecretStore.PASSWORD)
    }

    suspend fun setAchievementsPassword(password: String?) {
        migrateAchievementsSecrets()
        if (!password.isNullOrEmpty() && achievementsSecrets.save(RetroAchievementsSecretStore.PASSWORD, password)) {
            context.dataStore.edit { prefs -> prefs.remove(ACHIEVEMENTS_PASSWORD) }
            return
        }
        achievementsSecrets.remove(RetroAchievementsSecretStore.PASSWORD)
        context.dataStore.edit { prefs ->
            if (password == null) prefs.remove(ACHIEVEMENTS_PASSWORD)
            else prefs[ACHIEVEMENTS_PASSWORD] = password
        }
    }

    suspend fun setAchievementsAccountProgressJson(json: String?) {
        context.dataStore.edit { prefs ->
            if (json.isNullOrBlank()) {
                prefs.remove(ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON)
                prefs.remove(ACHIEVEMENTS_ACCOUNT_PROGRESS_USERNAME)
                prefs.remove(ACHIEVEMENTS_ACCOUNT_PROGRESS_UPDATED_AT)
            } else {
                prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON] = json
            }
        }
    }

    suspend fun setAchievementsAccountProgressCache(cache: AchievementsAccountProgressCache?) {
        context.dataStore.edit { prefs ->
            if (cache == null) {
                prefs.remove(ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON)
                prefs.remove(ACHIEVEMENTS_ACCOUNT_PROGRESS_USERNAME)
                prefs.remove(ACHIEVEMENTS_ACCOUNT_PROGRESS_UPDATED_AT)
            } else {
                prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON] = cache.json
                prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_USERNAME] = cache.username
                prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_UPDATED_AT] = cache.updatedAtMillis
            }
        }
    }

    val achievementsSnapshotFlow: Flow<AchievementsStoredSnapshot> = context.dataStore.data
        .map { prefs ->
            val profileUsername = prefs[ACHIEVEMENTS_PROFILE_USERNAME]?.trim().orEmpty()
            AchievementsStoredSnapshot(
                enabled = prefs[ACHIEVEMENTS_ENABLED] ?: false,
                hardcore = prefs[ACHIEVEMENTS_HARDCORE] ?: false,
                notifications = prefs[ACHIEVEMENTS_NOTIFICATIONS] ?: true,
                leaderboardNotifications = prefs[ACHIEVEMENTS_LEADERBOARD_NOTIFICATIONS] ?: true,
                indicators = prefs[ACHIEVEMENTS_INDICATORS] ?: true,
                leaderboardTrackers = prefs[ACHIEVEMENTS_LEADERBOARD_TRACKERS] ?: true,
                soundEffects = prefs[ACHIEVEMENTS_SOUND_EFFECTS] ?: true,
                unlockSoundPath = prefs[ACHIEVEMENTS_UNLOCK_SOUND_PATH],
                unlockSoundName = prefs[ACHIEVEMENTS_UNLOCK_SOUND_NAME],
                username = prefs[ACHIEVEMENTS_USERNAME],
                avatarPath = prefs[ACHIEVEMENTS_AVATAR_PATH],
                profile = if (profileUsername.isBlank()) null else AchievementsProfileCache(
                    username = profileUsername,
                    displayName = prefs[ACHIEVEMENTS_DISPLAY_NAME]?.takeIf { it.isNotBlank() } ?: profileUsername,
                    avatarPath = prefs[ACHIEVEMENTS_AVATAR_PATH]?.takeIf { it.isNotBlank() },
                    points = (prefs[ACHIEVEMENTS_POINTS] ?: 0).coerceAtLeast(0),
                    softcorePoints = (prefs[ACHIEVEMENTS_SOFTCORE_POINTS] ?: 0).coerceAtLeast(0),
                    unreadMessages = (prefs[ACHIEVEMENTS_UNREAD_MESSAGES] ?: 0).coerceAtLeast(0),
                    updatedAtMillis = prefs[ACHIEVEMENTS_PROFILE_UPDATED_AT] ?: 0L
                )
            )
        }
        .distinctUntilChanged()

    fun getAchievementsEnabledSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_ENABLED] ?: false }.first()
        }
    }

    fun getAchievementsHardcoreSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_HARDCORE] ?: false }.first()
        }
    }

    fun getAchievementsNotificationsSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_NOTIFICATIONS] ?: true }.first()
        }
    }

    fun getAchievementsLeaderboardNotificationsSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_LEADERBOARD_NOTIFICATIONS] ?: true }.first()
        }
    }

    fun getAchievementsIndicatorsSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_INDICATORS] ?: true }.first()
        }
    }

    fun getAchievementsLeaderboardTrackersSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_LEADERBOARD_TRACKERS] ?: true }.first()
        }
    }

    fun getAchievementsSoundEffectsSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_SOUND_EFFECTS] ?: true }.first()
        }
    }

    fun getAchievementsUnlockSoundPathSync(): String? {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_UNLOCK_SOUND_PATH] }.first()
        }?.takeIf { File(it).isFile }
    }

    fun getAchievementsUnlockSoundNameSync(): String? {
        if (getAchievementsUnlockSoundPathSync() == null) return null
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_UNLOCK_SOUND_NAME] }.first()
        }
    }

    fun getAchievementsUsernameSync(): String? {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_USERNAME] }.first()
        }
    }

    fun getAchievementsTokenSync(): String? {
        migrateAchievementsSecrets()
        achievementsSecrets.load(RetroAchievementsSecretStore.TOKEN)?.let { return it }
        // Fallback when the Keystore write failed during migration.
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_TOKEN] }.first()
        }
    }

    fun getAchievementsAvatarPathSync(): String? {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_AVATAR_PATH] }.first()
        }
    }

    fun getAchievementsProfileCacheSync(): AchievementsProfileCache? {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { prefs ->
                val username = prefs[ACHIEVEMENTS_PROFILE_USERNAME]?.trim().orEmpty()
                if (username.isBlank()) return@map null
                AchievementsProfileCache(
                    username = username,
                    displayName = prefs[ACHIEVEMENTS_DISPLAY_NAME]?.takeIf { it.isNotBlank() } ?: username,
                    avatarPath = prefs[ACHIEVEMENTS_AVATAR_PATH]?.takeIf { it.isNotBlank() },
                    points = (prefs[ACHIEVEMENTS_POINTS] ?: 0).coerceAtLeast(0),
                    softcorePoints = (prefs[ACHIEVEMENTS_SOFTCORE_POINTS] ?: 0).coerceAtLeast(0),
                    unreadMessages = (prefs[ACHIEVEMENTS_UNREAD_MESSAGES] ?: 0).coerceAtLeast(0),
                    updatedAtMillis = prefs[ACHIEVEMENTS_PROFILE_UPDATED_AT] ?: 0L
                )
            }.first()
        }
    }

    fun getAchievementsRememberPasswordSync(): Boolean {
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_REMEMBER_PASSWORD] ?: false }.first()
        }
    }

    fun getAchievementsPasswordSync(): String? {
        migrateAchievementsSecrets()
        achievementsSecrets.load(RetroAchievementsSecretStore.PASSWORD)?.let { return it }
        return kotlinx.coroutines.runBlocking {
            context.dataStore.data.map { it[ACHIEVEMENTS_PASSWORD] }.first()
        }
    }

    suspend fun getAchievementsAccountProgressJson(): String? {
        return context.dataStore.data.map { it[ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON] }.first()
    }

    suspend fun getAchievementsAccountProgressCache(): AchievementsAccountProgressCache? {
        return context.dataStore.data.map { prefs ->
            val username = prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_USERNAME]?.trim().orEmpty()
            val json = prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_JSON].orEmpty()
            if (username.isBlank() || json.isBlank()) return@map null
            AchievementsAccountProgressCache(
                username = username,
                json = json,
                updatedAtMillis = prefs[ACHIEVEMENTS_ACCOUNT_PROGRESS_UPDATED_AT] ?: 0L
            )
        }.first()
    }

    private fun JSONObject.readUpscaleMultiplier(): Float {
        val doubleValue = optDouble("upscaleMultiplier", Double.NaN)
        return when {
            !doubleValue.isNaN() -> doubleValue.toFloat()
            has("upscaleMultiplier") -> optInt("upscaleMultiplier", 1).toFloat()
            else -> 1f
        }.let(::normalizeUpscale)
    }
}
