package com.sbro.emucorex.ui.emulation

import android.app.Application
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.util.Log
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.sbro.emucorex.BuildConfig
import com.sbro.emucorex.EmuCoreXApp
import com.sbro.emucorex.discord.DiscordIntegration
import com.sbro.emucorex.core.AndroidGamePerformance
import com.sbro.emucorex.core.AndroidGamePhase
import com.sbro.emucorex.core.AppAnalytics
import com.sbro.emucorex.core.UiTrace
import com.sbro.emucorex.core.AudioDefaults
import com.sbro.emucorex.core.BiosValidator
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.core.EmulatorBridge
import com.sbro.emucorex.core.RendererDefaults
import com.sbro.emucorex.core.SetupValidator
import com.sbro.emucorex.core.VulkanStartupGuard
import com.sbro.emucorex.core.EmulatorStorage
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.KeyboardMouseManager
import com.sbro.emucorex.core.GpuDriverManager
import com.sbro.emucorex.core.DeviceGpuInfoProvider
import com.sbro.emucorex.core.GpuDriverCatalogRepository
import com.sbro.emucorex.core.GpuDriverCompatibility
import com.sbro.emucorex.core.GpuDriverRecommendations
import com.sbro.emucorex.core.GpuDriverVendor
import com.sbro.emucorex.core.RemoteGpuDriver
import com.sbro.emucorex.core.vendor
import com.sbro.emucorex.ui.settings.recommendationRank
import com.sbro.emucorex.core.FrameGenerationManager
import com.sbro.emucorex.core.FrameGenerationSettings
import com.sbro.emucorex.core.GsHackDefaults
import com.sbro.emucorex.core.MobileSocNameMapper
import com.sbro.emucorex.core.NativeApp
import com.sbro.emucorex.core.PerformanceProfiles
import com.sbro.emucorex.core.PerformancePresets
import com.sbro.emucorex.core.resolveAndroidGamePhase
import com.sbro.emucorex.core.utils.RetroAchievementsHardcorePolicy
import com.sbro.emucorex.core.utils.RetroAchievementsLiveStateManager
import com.sbro.emucorex.core.utils.RetroAchievementsStateManager
import com.sbro.emucorex.core.normalizeUpscale
import com.sbro.emucorex.data.ActivePatchNotice
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.GameMenuMotionSpec
import com.sbro.emucorex.data.InputRemapRepository
import com.sbro.emucorex.data.AppPreferences.Companion.FPS_OVERLAY_MODE_SIMPLE
import com.sbro.emucorex.data.AppPreferences.Companion.FPS_OVERLAY_MODE_DETAILED
import com.sbro.emucorex.data.CheatBlock
import com.sbro.emucorex.data.InstalledCheatPack
import com.sbro.emucorex.data.KeyboardMouseSettings
import com.sbro.emucorex.data.PatchRepository
import com.sbro.emucorex.data.DisplayCrop
import com.sbro.emucorex.data.OverlayControlLayout
import com.sbro.emucorex.data.CheatRepository
import com.sbro.emucorex.data.GameRepository
import com.sbro.emucorex.data.MemoryCardRepository
import com.sbro.emucorex.data.OverlayLayoutSnapshot
import com.sbro.emucorex.data.PerGameKeyMatcher
import com.sbro.emucorex.data.PerGameKeyResolver
import com.sbro.emucorex.data.PerGameSettings
import com.sbro.emucorex.data.PerGameInterfaceSettings
import com.sbro.emucorex.data.PerGameSettingsRepository
import com.sbro.emucorex.data.RemoteCheatPack
import com.sbro.emucorex.data.RemoteContentCatalogRepository
import com.sbro.emucorex.data.resolveShaderChain
import com.sbro.emucorex.data.toggleStick
import com.sbro.emucorex.data.validatePerGameMemoryCardName
import com.sbro.emucorex.data.TouchControlsLayoutProfile
import com.sbro.emucorex.data.PER_GAME_CUSTOM_TOUCH_CONTROLS_KEY
import com.sbro.emucorex.data.PER_GAME_TOUCH_CONTROLS_LAYOUT_KEY
import com.sbro.emucorex.data.saveTouchControlsLayout
import com.sbro.emucorex.data.withCustomTouchControls
import com.sbro.emucorex.data.withGamepadBindingsByPad
import com.sbro.emucorex.data.withKeyboardMouseSettings
import com.sbro.emucorex.data.withTouchControlsLayout
import com.sbro.emucorex.data.TouchControlVisualStyle
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.CustomTouchControl
import com.sbro.emucorex.data.CustomTouchControlLibrary
import com.sbro.emucorex.data.GameMenuLayoutStyle
import com.sbro.emucorex.data.GameMenuTabId
import com.sbro.emucorex.data.GameMenuSectionId
import com.sbro.emucorex.data.DefaultGameMenuTabOrder
import com.sbro.emucorex.data.DefaultGameMenuSectionOrder
import com.sbro.emucorex.data.PlayTimeRepository
import com.sbro.emucorex.data.PlayTimeSyncCacheRepository
import com.sbro.emucorex.data.PerformanceOverlayMetrics
import com.sbro.emucorex.data.PlayerProfileRepository
import com.sbro.emucorex.data.PlayerPlayTimeDelta
import com.sbro.emucorex.data.RetroArchShaderRepository
import com.sbro.emucorex.data.SaveStateRepository
import com.sbro.emucorex.data.ShaderPackInstallProgress
import com.sbro.emucorex.data.ShaderPackInstallStage
import com.sbro.emucorex.data.pcsx2.Pcsx2CompatibilityRepository
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.flow.updateAndGet
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.io.File
import java.util.Locale
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds

enum class EmulationTransportMode {
    None,
    FastForward
}

private val PER_GAME_GPU_DRIVER_KEYS = setOf(
    "gpuDriverType",
    "customDriverPath",
    "mediatekAngleOpenGl"
)

private val PER_GAME_MEMORY_CARD_KEYS = setOf(
    "memoryCardSlot1",
    "memoryCardSlot2"
)

private val PER_GAME_DEDICATED_CARD_KEYS = setOf(
    "dedicatedMemoryCards"
)

private fun buildPerformanceOverlayHeader(application: Application): String {
    val packageInfo = runCatching {
        application.packageManager.getPackageInfo(application.packageName, 0)
    }.getOrNull()
    val appVersion = packageInfo?.versionName?.takeIf(String::isNotBlank) ?: "?"
    val buildNumber = packageInfo?.longVersionCode?.toString() ?: "?"
    val coreVersion = runCatching { NativeApp.getCoreVersion().orEmpty() }
        .getOrDefault("")
        .ifBlank { "?" }
    return "EmuCoreX-$appVersion | $buildNumber | $coreVersion"
}

internal fun replacePerformanceCpuName(text: String, cpuName: String): String {
    if (cpuName.isBlank() || cpuName == "Unknown") return text
    return text.lineSequence().joinToString("\n") { line ->
        if (!line.startsWith("CPU:")) return@joinToString line
        val valuesStart = line.indexOf(" | ")
        if (valuesStart < 0) "CPU:$cpuName" else "CPU:$cpuName${line.substring(valuesStart)}"
    }
}

/**
 * Save-slot thumbnail metadata. Kept out of [EmulationUiState] so the asynchronous
 * file lookups that finish after the menu opens do not recompose the whole menu.
 */
data class SaveSlotMetadata(
    val currentSlotLastModified: Long = 0L,
    val currentSlotPreviewPath: String? = null,
    val autoSaveLastModified: Long = 0L,
    val autoSavePreviewPath: String? = null
)

data class EmulationUiState(
    val isRunning: Boolean = false,
    val ps2GunProfileActive: Boolean = false,
    val isStarting: Boolean = false,
    val isPaused: Boolean = false,
    val showMenu: Boolean = false,
    val isActionInProgress: Boolean = false,
    val actionLabel: String? = null,
    val controlsVisible: Boolean = true,
    val showFps: Boolean = true,
    val confirmSaveLoadActions: Boolean = true,
    val backButtonExitsGame: Boolean = false,
    val compactControls: Boolean = true,
    val keepScreenOn: Boolean = true,
    val fpsOverlayCorner: Int = AppPreferences.FPS_OVERLAY_CORNER_TOP_RIGHT,
    val fpsOverlayScale: Int = AppPreferences.DEFAULT_FPS_OVERLAY_SCALE,
    val fpsOverlayMetrics: Int = PerformanceOverlayMetrics.DEFAULT,
    val overlayScale: Int = 100,
    val overlayOpacity: Int = AppPreferences.DEFAULT_OVERLAY_OPACITY,
    val touchControlVisualStyle: TouchControlVisualStyle = TouchControlVisualStyle.CLASSIC,
    val touchControlPressEffect: TouchControlPressEffect = TouchControlPressEffect.GROW,
    val customTouchControls: CustomTouchControlLibrary = CustomTouchControlLibrary.Empty,
    val gameMenuLayoutStyle: GameMenuLayoutStyle = GameMenuLayoutStyle.SIDEBAR,
    val gameMenuTabOrder: List<GameMenuTabId> = DefaultGameMenuTabOrder,
    val hiddenGameMenuTabs: Set<GameMenuTabId> = emptySet(),
    val gameMenuSectionOrder: List<GameMenuSectionId> = DefaultGameMenuSectionOrder,
    val hiddenGameMenuSections: Set<GameMenuSectionId> = emptySet(),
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
    val gyroMode: Int = AppPreferences.GYRO_MODE_OFF,
    val gyroSensitivity: Int = AppPreferences.DEFAULT_GYRO_SENSITIVITY,
    val gyroSmoothing: Int = AppPreferences.DEFAULT_GYRO_SMOOTHING,
    val gyroInvertX: Boolean = false,
    val gyroInvertY: Boolean = false,
    val gyroStickTarget: Int = AppPreferences.DEFAULT_GYRO_STICK_TARGET,
    val lightGunAim: Int = AppPreferences.DEFAULT_LIGHT_GUN_AIM,
    val lightGunCursorEnabled: Boolean = true,
    val usbPort1Device: Int = AppPreferences.USB_DEVICE_NONE,
    val usbPort2Device: Int = AppPreferences.USB_DEVICE_NONE,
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
    val gamepadBindingsByPad: Map<Int, Map<String, Int>> = emptyMap(),
    val pressureModifierAmount: Int = AppPreferences.DEFAULT_PRESSURE_MODIFIER_AMOUNT,
    val stickSurfaceMode: Boolean = false,
    val controlLayouts: Map<String, OverlayControlLayout> = AppPreferences.defaultOverlayControlLayouts(),
    val fpsOverlayMode: Int = FPS_OVERLAY_MODE_DETAILED,
    val performanceOverlayHeader: String = "",
    val transportMode: EmulationTransportMode = EmulationTransportMode.None,
    val toastMessage: String? = null,
    val statusMessage: String? = null,
    val currentSlot: Int = 1,
    val renderer: Int = RendererDefaults.defaultForHardware(),
    val frameGenerationReady: Boolean = false,
    val frameGenerationEnabled: Boolean = false,
    val frameGenerationMultiplier: Int = 2,
    val frameGenerationPerformance: Boolean = true,
    val frameGenerationFlowScale: Int = 100,
    val frameGenerationTargetRate: Int = 0,
    val upscale: Float = 1f,
    val aspectRatio: Int = 1,
    val localMultiplayerMode: Int = AppPreferences.LOCAL_MULTIPLAYER_OFF,
    val displayCrop: DisplayCrop = DisplayCrop.ThinEdges,
    val performancePreset: Int = PerformancePresets.CUSTOM,
    val enableInstantVu1: Boolean = true,
    val enableMtvu: Boolean = true,
    val enableIopThread: Boolean = true,
    val enableVUAot: Boolean = true,
    val enableGsBackThread: Boolean = false,
    val enableThreadPinning: Boolean = AppPreferences.DEFAULT_THREAD_PINNING,
    val enableFastCdvd: Boolean = false,
    val enableFastBoot: Boolean = true,
    val enableCheats: Boolean = false,
    val hwDownloadMode: Int = GsHackDefaults.HW_DOWNLOAD_MODE_DEFAULT,
    val hwDownloadModeUserOverride: Boolean = false,
    val eeCycleRate: Int = PerformanceProfiles.safeConfig.eeCycleRate,
    val eeCycleSkip: Int = PerformanceProfiles.safeConfig.eeCycleSkip,
    val frameSkip: Int = 0,
    val skipDuplicateFrames: Boolean = true,
    val lowLatencyMode: Boolean = false,
    val textureFiltering: Int = GsHackDefaults.BILINEAR_FILTERING_DEFAULT,
    val trilinearFiltering: Int = GsHackDefaults.TRILINEAR_FILTERING_DEFAULT,
    val blendingAccuracy: Int = GsHackDefaults.BLENDING_ACCURACY_DEFAULT,
    val blendingAccuracyUserOverride: Boolean = false,
    val texturePreloading: Int = GsHackDefaults.TEXTURE_PRELOADING_DEFAULT,
    val enableFxaa: Boolean = false,
    val casMode: Int = 0,
    val sgsrMode: Int = 0,
    val casSharpness: Int = 50,
    val tvShader: Int = GsHackDefaults.TV_SHADER_DEFAULT,
    val shadeBoostEnabled: Boolean = false,
    val shadeBoostBrightness: Int = 50,
    val shadeBoostContrast: Int = 50,
    val shadeBoostSaturation: Int = 50,
    val shadeBoostGamma: Int = 50,
    val anisotropicFiltering: Int = 0,
    val enableHwMipmapping: Boolean = GsHackDefaults.HW_MIPMAPPING_DEFAULT,
    val antiBlur: Boolean = GsHackDefaults.ANTI_BLUR_DEFAULT,
    val deinterlaceMode: Int = GsHackDefaults.DEINTERLACE_MODE_DEFAULT,
    val dithering: Int = GsHackDefaults.DITHERING_DEFAULT,
    val widescreenPatches: Boolean = false,
    val noInterlacingPatches: Boolean = false,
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
    val cheatsGameKey: String? = null,
    val availableCheats: List<CheatBlock> = emptyList(),
    val frameLimitEnabled: Boolean = true,
    val fastForwardSpeed: Float = AppPreferences.DEFAULT_FAST_FORWARD_SPEED,
    val targetFps: Int = 0,
    val ntscFramerate: Float = AppPreferences.DEFAULT_NTSC_FRAMERATE,
    val palFramerate: Float = AppPreferences.DEFAULT_PAL_FRAMERATE,
    val currentGameTitle: String = "",
    val currentGameSubtitle: String = "",
    val currentGameCoverArtPath: String? = null,
    val gameSettingsProfileActive: Boolean = false,
    val autoSaveEnabled: Boolean = false,
    val autoSaveIntervalMinutes: Int = 1,
    val autoSaveOnExit: Boolean = false,
    val autoLoadOnStart: Boolean = false,
    val isAutoSaveInProgress: Boolean = false
)

internal data class EmulationLaunchConfig(
    val performanceProfile: Int,
    val biosPath: String?,
    val emulatorDataPath: String?,
    val memoryCardSlot1: String?,
    val memoryCardSlot2: String?,
    val renderer: Int,
    val upscaleMultiplier: Float,
    val gpuDriverType: Int,
    val customDriverPath: String?,
    val gpuHardwareProfile: Int,
    val mediatekAngleOpenGl: Boolean,
    val aspectRatio: Int,
    val localMultiplayerMode: Int,
    val displayCrop: DisplayCrop,
    val audioVolume: Int,
    val audioFastForwardVolume: Int,
    val audioMuted: Boolean,
    val audioInterpolation: Int,
    val audioSyncMode: Int,
    val audioLightweightSpu2: Boolean,
    val audioBackend: Int,
    val audioBufferMs: Int,
    val audioOutputLatencyMs: Int,
    val audioMinimalOutputLatency: Boolean,
    val enableEeRecompiler: Boolean,
    val enableIopRecompiler: Boolean,
    val enableVu0Recompiler: Boolean,
    val enableVu1Recompiler: Boolean,
    val enableFastmem: Boolean,
    val eeFpuRoundMode: Int,
    val vu0RoundMode: Int,
    val vu1RoundMode: Int,
    val eeFpuClampingMode: Int,
    val vu0ClampingMode: Int,
    val vu1ClampingMode: Int,
    val enableGameFixes: Boolean,
    val autoGsHardwareFixes: Boolean,
    val eeTimingHack: Boolean,
    val waitLoopSpeedhack: Boolean,
    val intcStatSpeedhack: Boolean,
    val vuFlagHack: Boolean,
    val instantVu1: Boolean,
    val mtvu: Boolean,
    val enableIopThread: Boolean = true,
    val enableVUAot: Boolean = true,
    val enableGsBackThread: Boolean = false,
    val enableThreadPinning: Boolean,
    val fastCdvd: Boolean,
    val enableFastBoot: Boolean,
    val enableCheats: Boolean,
    val hwDownloadMode: Int,
    val hwDownloadModeUserOverride: Boolean,
    val eeCycleRate: Int,
    val eeCycleSkip: Int,
    val frameSkip: Int,
    val skipDuplicateFrames: Boolean,
    val lowLatencyMode: Boolean,
    val frameLimitEnabled: Boolean,
    val vSyncEnabled: Boolean,
    val fastForwardSpeed: Float,
    val targetFps: Int,
    val ntscFramerate: Float,
    val palFramerate: Float,
    val textureFiltering: Int,
    val trilinearFiltering: Int,
    val blendingAccuracy: Int,
    val blendingAccuracyUserOverride: Boolean,
    val texturePreloading: Int,
    val shaderChainEnabled: Boolean,
    val shaderChainPreset: String,
    val enableFxaa: Boolean,
    val casMode: Int,
    val sgsrMode: Int,
    val casSharpness: Int,
    val tvShader: Int,
    val shadeBoostEnabled: Boolean,
    val shadeBoostBrightness: Int,
    val shadeBoostContrast: Int,
    val shadeBoostSaturation: Int,
    val shadeBoostGamma: Int,
    val deinterlaceMode: Int,
    val dithering: Int,
    val anisotropicFiltering: Int,
    val enableHwMipmapping: Boolean,
    val hwRov: Boolean,
    val antiBlur: Boolean,
    val widescreenPatches: Boolean,
    val noInterlacingPatches: Boolean,
    val cpuSpriteRenderSize: Int,
    val cpuSpriteRenderLevel: Int,
    val softwareClutRender: Int,
    val gpuTargetClutMode: Int,
    val skipDrawStart: Int,
    val skipDrawEnd: Int,
    val autoFlushHardware: Int,
    val cpuFramebufferConversion: Boolean,
    val disableDepthConversion: Boolean,
    val disableSafeFeatures: Boolean,
    val disableRenderFixes: Boolean,
    val preloadFrameData: Boolean,
    val disablePartialInvalidation: Boolean,
    val textureInsideRt: Int,
    val readTargetsOnClose: Boolean,
    val estimateTextureRegion: Boolean,
    val gpuPaletteConversion: Boolean,
    val halfPixelOffset: Int,
    val nativeScaling: Int,
    val roundSprite: Int,
    val bilinearUpscale: Int,
    val textureOffsetX: Int,
    val textureOffsetY: Int,
    val alignSprite: Boolean,
    val mergeSprite: Boolean,
    val forceEvenSpritePosition: Boolean,
    val nativePaletteDraw: Boolean,
    val pressureModifierAmount: Int,
    val fpuCorrectAddSub: Boolean,
    val dev9EthernetEnabled: Boolean,
    val dev9EthernetDevice: String,
    val dev9InterceptDhcp: Boolean,
    val dev9Dns1Mode: String,
    val dev9Dns1: String,
    val dev9Dns2Mode: String,
    val dev9Dns2: String,
    val dev9LogDhcp: Boolean,
    val dev9LogDns: Boolean,
    val dev9LocalLinkMode: Int,
    val dev9LocalLinkAddress: String,
    val dev9LocalLinkPort: Int,
    val dev9LocalLinkPeerId: Int,
    val dev9LocalLinkRoomCode: String
)

internal data class LiveRuntimeSnapshot(
    val showFps: Boolean,
    val fpsOverlayMode: Int,
    val confirmSaveLoadActions: Boolean,
    val backButtonExitsGame: Boolean,
    val renderer: Int,
    val frameGenerationReady: Boolean,
    val frameGenerationEnabled: Boolean,
    val frameGenerationMultiplier: Int,
    val frameGenerationPerformance: Boolean,
    val frameGenerationFlowScale: Int,
    val frameGenerationTargetRate: Int,
    val upscale: Float,
    val aspectRatio: Int,
    val localMultiplayerMode: Int,
    val displayCrop: DisplayCrop,
    val performancePreset: Int,
    val enableInstantVu1: Boolean,
    val enableMtvu: Boolean,
    val enableIopThread: Boolean = true,
    val enableVUAot: Boolean = true,
    val enableGsBackThread: Boolean = false,
    val enableThreadPinning: Boolean,
    val enableFastCdvd: Boolean,
    val enableFastBoot: Boolean,
    val enableCheats: Boolean,
    val hwDownloadMode: Int,
    val hwDownloadModeUserOverride: Boolean,
    val eeCycleRate: Int,
    val eeCycleSkip: Int,
    val frameSkip: Int,
    val skipDuplicateFrames: Boolean,
    val lowLatencyMode: Boolean,
    val frameLimitEnabled: Boolean,
    val fastForwardSpeed: Float,
    val racingMode: Boolean,
    val stickyButtons: Set<String>,
    val touchscreenRightStick: Boolean,
    val touchscreenRightStickSensitivity: Int,
    val touchscreenLeftStick: Boolean,
    val touchscreenLeftStickSensitivity: Int,
    val touchHaptics: Boolean,
    val stickToggleTarget: Int,
    val touchHapticsPreset: Int,
    val touchHapticsStrength: Int,
    val touchControlVisualStyle: TouchControlVisualStyle,
    val touchControlPressEffect: TouchControlPressEffect,
    val gyroMode: Int,
    val gyroSensitivity: Int,
    val gyroSmoothing: Int,
    val gyroInvertX: Boolean,
    val gyroInvertY: Boolean,
    val gyroStickTarget: Int,
    val lightGunAim: Int,
    val lightGunCursorEnabled: Boolean,
    val gamepadRightStickUpToR2: Boolean,
    val gamepadRightStickDownToL2: Boolean,
    val gamepadButtonHaptics: Boolean,
    val gamepadStickDeadzone: Int,
    val gamepadLeftStickSensitivity: Int,
    val gamepadRightStickSensitivity: Int,
    val gamepadLeftStickNegativeDeadzone: Int,
    val gamepadRightStickNegativeDeadzone: Int,
    val gamepadLeftStickAntiDeadzone: Int,
    val gamepadRightStickAntiDeadzone: Int,
    val gamepadLeftStickCurve: Int,
    val gamepadRightStickCurve: Int,
    val gamepadBindingsByPad: Map<Int, Map<String, Int>>,
    val pressureModifierAmount: Int,
    val autoSaveOnExit: Boolean,
    val autoLoadOnStart: Boolean,
    val targetFps: Int,
    val ntscFramerate: Float,
    val palFramerate: Float,
    val textureFiltering: Int,
    val trilinearFiltering: Int,
    val blendingAccuracy: Int,
    val blendingAccuracyUserOverride: Boolean,
    val texturePreloading: Int,
    val enableFxaa: Boolean,
    val casMode: Int,
    val sgsrMode: Int,
    val casSharpness: Int,
    val tvShader: Int,
    val shadeBoostEnabled: Boolean,
    val shadeBoostBrightness: Int,
    val shadeBoostContrast: Int,
    val shadeBoostSaturation: Int,
    val shadeBoostGamma: Int,
    val anisotropicFiltering: Int,
    val enableHwMipmapping: Boolean,
    val antiBlur: Boolean,
    val deinterlaceMode: Int,
    val dithering: Int,
    val widescreenPatches: Boolean,
    val noInterlacingPatches: Boolean,
    val cpuSpriteRenderSize: Int,
    val cpuSpriteRenderLevel: Int,
    val softwareClutRender: Int,
    val gpuTargetClutMode: Int,
    val skipDrawStart: Int,
    val skipDrawEnd: Int,
    val autoFlushHardware: Int,
    val cpuFramebufferConversion: Boolean,
    val disableDepthConversion: Boolean,
    val disableSafeFeatures: Boolean,
    val disableRenderFixes: Boolean,
    val preloadFrameData: Boolean,
    val disablePartialInvalidation: Boolean,
    val textureInsideRt: Int,
    val readTargetsOnClose: Boolean,
    val estimateTextureRegion: Boolean,
    val gpuPaletteConversion: Boolean,
    val halfPixelOffset: Int,
    val nativeScaling: Int,
    val roundSprite: Int,
    val bilinearUpscale: Int,
    val textureOffsetX: Int,
    val textureOffsetY: Int,
    val alignSprite: Boolean,
    val mergeSprite: Boolean,
    val forceEvenSpritePosition: Boolean,
    val nativePaletteDraw: Boolean
)

internal fun buildPendingPlayTimeDelta(
    shouldTrack: Boolean,
    durationMs: Long,
    gamePath: String?,
    title: String,
    serial: String,
    coverArtPath: String?,
    countSession: Boolean
): PlayerPlayTimeDelta? {
    if (!shouldTrack || durationMs <= 0L) return null
    return PlayerPlayTimeDelta(
        gamePath = gamePath,
        title = title,
        serial = serial.takeIf { it.isNotBlank() },
        coverArtPath = coverArtPath,
        durationMs = durationMs,
        sessionCount = if (countSession) 1L else 0L
    )
}

/**
 * Process-lifetime scope for exit work (autosave, play-time sync, VM shutdown). It must outlive the
 * ViewModel, which is cleared as soon as the emulation route is popped.
 */
internal object EmulationExitCoordinator {
    val scope = kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.SupervisorJob() + Dispatchers.IO)
    private val launchLock = Any()

    @Volatile
    var inFlight: Job? = null
        private set

    suspend fun awaitIdle() {
        while (true) {
            val pending = inFlight ?: return
            pending.join()
        }
    }

    fun launchTracked(block: suspend () -> Unit): Job = synchronized(launchLock) {
        val previous = inFlight
        val job = scope.launch(start = kotlinx.coroutines.CoroutineStart.LAZY) {
            previous?.join()
            block()
        }
        inFlight = job
        job.invokeOnCompletion {
            synchronized(launchLock) {
                if (inFlight === job) inFlight = null
            }
        }
        job.start()
        job
    }
}

class EmulationViewModel(application: Application) : AndroidViewModel(application), MenuActions {
    private companion object {
        const val TAG = "EmulationViewModel"

        /** How long the exit waits for settings changes still queued. */
        val SETTINGS_DRAIN_TIMEOUT = 2.seconds
        private const val AUTO_SAVE_SLOT = 0
        private const val PLAY_TIME_LOCAL_CACHE_INTERVAL_MS = 60_000L
        private const val PLAY_TIME_CLOUD_SYNC_INTERVAL_MS = 10L * 60_000L
        private const val ACTIVE_PATCH_NOTICE_DURATION_MS = 7_000L
        private val SAVE_STATE_FILE_REGEX = Regex("""^(.+?) \(([0-9A-Fa-f]{8})\)\.(\d{2})\.p2s$""")
    }


    private val preferences = AppPreferences(application)
    private val stopDispatched = java.util.concurrent.atomic.AtomicBoolean(false)
    private var startEmulationJob: Job? = null
    private val cheatRepository = CheatRepository(application)
    private val remoteContentCatalogRepository = RemoteContentCatalogRepository(application)
    private val retroArchShaderRepository = RetroArchShaderRepository(application)
    private val memoryCardRepository = MemoryCardRepository(application, preferences)
    private val perGameSettingsRepository = PerGameSettingsRepository(application)
    private val frameGenerationManager = FrameGenerationManager(application)
    private val compatibilityRepository = Pcsx2CompatibilityRepository(application)
    private val gameRepository = GameRepository()
    private val saveStateRepository = SaveStateRepository(application)
    // Firebase Auth is only needed when play time is recorded, not to open a game.
    private val playerProfileRepository by lazy { PlayerProfileRepository(application) }
    private val playTimeSyncCacheRepository = PlayTimeSyncCacheRepository(application)
    private val playTimeSessionTracker = PlayTimeSessionTracker(PlayTimeRepository(application)) { session ->
        playerProfileRepository.recordRecentSession(session)
    }
    private val performanceCpuName = MobileSocNameMapper.currentDeviceName()
    private val androidGamePerformance = AndroidGamePerformance(application)
    private val initialFrameGeneration = frameGenerationManager.snapshot()
    private val _uiState = MutableStateFlow(
        EmulationUiState(
            performanceOverlayHeader = buildPerformanceOverlayHeader(application),
            frameGenerationReady = initialFrameGeneration.isConfigured,
            frameGenerationEnabled = initialFrameGeneration.settings.enabled,
            frameGenerationMultiplier = initialFrameGeneration.settings.multiplier,
            frameGenerationPerformance = initialFrameGeneration.settings.performanceMode,
            frameGenerationFlowScale = initialFrameGeneration.settings.flowScalePercent,
            frameGenerationTargetRate = initialFrameGeneration.settings.targetRefreshRate
        )
    )
    val uiState: StateFlow<EmulationUiState> = _uiState.asStateFlow()
    private val maxUpscale = MaxUpscaleCapability(
        scope = viewModelScope,
        renderer = _uiState.map { it.renderer },
        running = _uiState.map { it.isRunning },
        worker = Dispatchers.Default,
        query = EmulatorBridge::getMaxUpscaleMultiplier
    )
    /** The upscale list's ceiling, asked off the main thread (see [MaxUpscaleCapability]). */
    val maxUpscaleMultiplier: StateFlow<Int> get() = maxUpscale.value
    private val _saveSlotMetadata = MutableStateFlow(SaveSlotMetadata())
    val saveSlotMetadata: StateFlow<SaveSlotMetadata> = _saveSlotMetadata.asStateFlow()
    private val _performanceState = MutableStateFlow(EmulationPerformanceState())
    val performanceState: StateFlow<EmulationPerformanceState> = _performanceState.asStateFlow()
    private val _activePlayTimeMs = MutableStateFlow(0L)
    val activePlayTimeMs: StateFlow<Long> = _activePlayTimeMs.asStateFlow()
    private val _shaderPreparationUiState = MutableStateFlow(
        ShaderPreparationUiSnapshot(
            phase = ShaderPreparationUiPhase.Hidden,
            total = 0,
            completed = 0,
            alreadyAvailable = 0,
            failed = 0,
            cancelled = 0,
            inFlight = 0,
            finished = false,
            checkpointSaved = false
        )
    )
    val shaderPreparationUiState: StateFlow<ShaderPreparationUiSnapshot> = _shaderPreparationUiState.asStateFlow()
    // Kept outside EmulationUiState: that data class is near the JVM 255-argument limit.
    private val _activePatchNotice = MutableStateFlow<ActivePatchNotice?>(null)
    val activePatchNotice: StateFlow<ActivePatchNotice?> = _activePatchNotice.asStateFlow()
    private val _keyboardMouseOverride = MutableStateFlow<KeyboardMouseSettings?>(null)
    val keyboardMouseOverride: StateFlow<KeyboardMouseSettings?> = _keyboardMouseOverride.asStateFlow()
    // Kept outside EmulationUiState: that data class is near the JVM 255-argument
    // limit. The cheat pack browser is menu-scoped and must outlive the menu, so
    // its downloads and catalog cache are owned here instead of by the composable.
    private val _cheatPackBrowser = MutableStateFlow(CheatPackBrowserState())
    internal val cheatPackBrowser: StateFlow<CheatPackBrowserState> = _cheatPackBrowser.asStateFlow()
    private var cheatPackCatalogJob: Job? = null
    private var cheatPackInstallJob: Job? = null
    // The in-game Shaders tab keeps its own state: effective selection is
    // resolved from the per-game profile plus the app-wide preference, and
    // pack downloads must survive the menu being closed.
    private val _shaderBrowser = MutableStateFlow(ShaderBrowserState())
    internal val shaderBrowser: StateFlow<ShaderBrowserState> = _shaderBrowser.asStateFlow()
    private var shaderBrowserJob: Job? = null
    private var shaderBrowserRefreshGeneration = 0L
    private var shaderPackInstallJob: Job? = null
    private val shaderSelectionMutex = Mutex()
    private val gpuDriverCatalogRepository = GpuDriverCatalogRepository(application)
    private val _gpuDriverBrowser = MutableStateFlow(GpuDriverBrowserState())
    internal val gpuDriverBrowser: StateFlow<GpuDriverBrowserState> = _gpuDriverBrowser.asStateFlow()
    private var gpuDriverRefreshJob: Job? = null
    // What the game menu's cheat, shader and driver lists were last loaded from (plan B4).
    private val cheatsStamp = MenuSourceStamp()
    private val shaderStamp = MenuSourceStamp()
    private val driverStamp = MenuSourceStamp()
    private var gpuDriverImportJob: Job? = null
    private val gpuDriverDownloadJobs = HashMap<String, Job>()
    private val gpuDriverApplying = java.util.concurrent.atomic.AtomicBoolean(false)
    @Volatile
    private var rawGpuDriverCatalog: List<RemoteGpuDriver> = emptyList()
    private val lifecycleMutex = Mutex()
    // Core and disk half of every in-game settings change, in click order (mutate*Settings).
    // Its own scope, not viewModelScope: changes still queued when the screen goes away are
    // run by the exit job (drainSettingsWork) before the core shuts down, then it is cancelled.
    private val settingsScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val settingsWork = SettingsWorkQueue(settingsScope) { error ->
        Log.w(TAG, "Settings change could not be applied or saved", error)
    }

    /**
     * Global (no game) menu changes published but not yet in the preferences. Main thread only.
     * While above zero the preference collectors ignore what they read: the screen already
     * shows the newer value.
     */
    private var pendingGlobalSettingWrites = 0
    private val touchControlsLayoutEdits = TouchControlsLayoutEditCoordinator()
    private val transportMutex = Mutex()
    private val shaderPreparationLifecycleGate = ShaderPreparationLifecycleGate()
    private var shaderPreparationMayBeActive: Boolean
        get() = shaderPreparationLifecycleGate.mayBeActive
        set(value) = shaderPreparationLifecycleGate.setMayBeActive(value)
    private val shaderPreparationChoiceGate = ShaderPreparationChoiceGate()
    @Volatile
    private var shaderPreparationAbortRequested = false
    @Volatile
    private var shaderPreparationCancelRequested = false
    @Volatile
    private var pausedForBackground = false
    private var hostInBackground = false
    @Volatile
    private var fastForwardRequested = false
    @Volatile
    private var viewModelCleared = false
    @Volatile
    private var isShuttingDown = false
    @Volatile
    private var cancelPendingStart = false
    @Volatile
    private var currentGameTitle: String = ""
    @Volatile
    private var currentGamePath: String? = null
    /** Canonical per-game profile key; differs from [currentGamePath] when an external launcher used another URI form. */
    private var currentPerGameKey: String? = null
    private var currentLaunchRequest: ShaderPreparationLaunchRequest? = null
    private var currentAnalyticsAudioBackend: Int = AudioDefaults.BACKEND_DEFAULT
    @Volatile
    private var currentGameSerial: String = ""
    @Volatile
    private var currentGameCoverArtPath: String? = null
    @Volatile
    private var currentGameCrc: String = ""
    @Volatile
    private var currentGameSource: String = ""
    @Volatile
    private var globalInterfaceSettings = PerGameInterfaceSettings()
    @Volatile
    private var currentInterfaceSettingsProfile: PerGameInterfaceSettings? = null
    private var currentTouchControlsLayoutProfile: TouchControlsLayoutProfile? = null
    private var currentCustomTouchControlsProfile: CustomTouchControlLibrary? = null
    private var lastAutoSavePlayTimeMs: Long = 0L
    private var pendingPlayTimeSyncMs: Long = 0L
    private var playTimeSyncJob: Job? = null
    private var savePreviewJob: Job? = null
    private var lastCloudPlayTimeSyncAtMs: Long = 0L
    private var shouldCountCurrentProfileSession = false
    // Autotest and boot-smoke VMs may run for minutes, but must never enter persistent player stats.
    private var shouldTrackCurrentProfilePlayTime = false
    private val playTimeSyncMutex = Mutex()
    init {
        viewModelScope.launch {
            preferences.cleanupLegacyClampingPreferencesIfNeeded()
            preferences.migrateOverlayLayoutIfNeeded()
        }
        viewModelScope.launch {
            uiState
                .map { state ->
                    resolveAndroidGamePhase(
                        isStarting = state.isStarting,
                        isRunning = state.isRunning,
                        isPaused = state.isPaused,
                        showMenu = state.showMenu
                    )
                }
                .distinctUntilChanged()
                .collect(androidGamePerformance::update)
        }
    }

    private fun applyInterfaceSettings(state: EmulationUiState): EmulationUiState =
        state.withInterfaceSettings(currentInterfaceSettingsProfile?.resolveAgainst(globalInterfaceSettings) ?: globalInterfaceSettings)

    private fun applyGlobalInterfacePreferenceUpdate(transform: (PerGameInterfaceSettings) -> PerGameInterfaceSettings) {
        // A menu change is on screen already; its own write is what this collector would see,
        // and an older write landing first would flick the control back for a moment.
        if (pendingGlobalSettingWrites > 0) return
        globalInterfaceSettings = transform(globalInterfaceSettings).sanitized()
        _uiState.value = applyInterfaceSettings(_uiState.value)
        syncNativePerformanceOverlayState(_uiState.value)
        syncGamepadAnalogSettings(_uiState.value)
    }

    private suspend fun refreshKeyboardMouseOverride() {
        val override = perGameSettingsRepository.transaction {
            activePerGameKey()
                ?.let(perGameSettingsRepository::get)
                ?.keyboardMouse
        }
        _keyboardMouseOverride.value = override
        KeyboardMouseManager.setPerGameOverride(override)
    }

    fun setKeyboardMouseSettings(settings: KeyboardMouseSettings?) {
        viewModelScope.launch {
            val gameKey = activePerGameKey() ?: return@launch
            perGameSettingsRepository.transaction {
                val existing = perGameSettingsRepository.get(gameKey)
                val base = existing ?: PerGameSettings(
                    gameKey = gameKey,
                    gameTitle = resolvePerGameTitle(_uiState.value),
                    gameSerial = currentGameSerial.takeIf { it.isNotBlank() }
                )
                perGameSettingsRepository.save(base.withKeyboardMouseSettings(settings))
            }
            refreshKeyboardMouseOverride()
        }
    }

    private fun syncGamepadAnalogSettings(state: EmulationUiState) {
        if (!state.gameSettingsProfileActive) return
        GamepadManager.applyPerGameOverrides(
            bindingsByPad = null,
            deadzone = state.gamepadStickDeadzone,
            leftSensitivity = state.gamepadLeftStickSensitivity,
            rightSensitivity = state.gamepadRightStickSensitivity,
            leftNegativeDeadzone = state.gamepadLeftStickNegativeDeadzone,
            rightNegativeDeadzone = state.gamepadRightStickNegativeDeadzone,
            leftAntiDeadzone = state.gamepadLeftStickAntiDeadzone,
            rightAntiDeadzone = state.gamepadRightStickAntiDeadzone,
            leftStickCurve = state.gamepadLeftStickCurve,
            rightStickCurve = state.gamepadRightStickCurve,
            invertLeftStick = state.invertLeftStick,
            invertRightStick = state.invertRightStick,
            invertLeftStickHorizontal = state.invertLeftStickHorizontal,
            invertRightStickHorizontal = state.invertRightStickHorizontal,
            leftStickAsDpad = state.leftStickAsDpad
        )
    }

    private inline fun applyGlobalRuntimePreferenceUpdate(
        crossinline transform: (EmulationUiState) -> EmulationUiState
    ) {
        val current = _uiState.value
        if (current.gameSettingsProfileActive) return
        // See applyGlobalInterfacePreferenceUpdate.
        if (pendingGlobalSettingWrites > 0) return
        _uiState.value = transform(current)
        syncNativePerformanceOverlayState(_uiState.value)
        syncGamepadRuntimeSettings(_uiState.value)
    }

    private fun syncNativePerformanceOverlayState(state: EmulationUiState) {
        if (!NativeApp.hasNativeCore) return
        val visible = state.showFps || companionPerformanceRequested
        val detailed = visible && (companionPerformanceRequested || state.fpsOverlayMode != FPS_OVERLAY_MODE_SIMPLE)
        NativeApp.setPerformanceMetricsEnabled(
            visible = visible,
            detailed = detailed,
            gpuTiming = detailed && PerformanceOverlayMetrics.isEnabled(
                state.fpsOverlayMetrics,
                PerformanceOverlayMetrics.HOST_GPU
            )
        )
    }

    private fun syncGamepadRightStickTriggerMapping(state: EmulationUiState) {
        GamepadManager.setRightStickTriggerMapping(
            upToR2 = state.gamepadRightStickUpToR2,
            downToL2 = state.gamepadRightStickDownToL2
        )
    }

    private fun syncGamepadRuntimeSettings(state: EmulationUiState) {
        syncGamepadRightStickTriggerMapping(state)
        GamepadManager.setButtonHapticsEnabled(
            enabled = state.gamepadButtonHaptics,
            strengthPercent = state.touchHapticsStrength,
            preset = state.touchHapticsPreset
        )
        if (NativeApp.hasNativeCore) {
            NativeApp.setPadPressureModifierAmount(state.pressureModifierAmount.coerceIn(1, 100))
        }
    }

    private fun isRetroAchievementsHardcoreRestricted(): Boolean {
        // The saved preference may be pending until the next full reset. Only
        // the native rc_client state restricts actions in the current session.
        return RetroAchievementsLiveStateManager.state.value.hardcoreActive
    }

    private fun showHardcoreBlockedToast() {
        _uiState.value = _uiState.value.copy(
            isActionInProgress = false,
            actionLabel = null,
            transportMode = EmulationTransportMode.None,
            toastMessage = "hardcore_blocked"
        )
        viewModelScope.launch {
            delay(2000.milliseconds)
            if (_uiState.value.toastMessage == "hardcore_blocked") {
                _uiState.value = _uiState.value.copy(toastMessage = null)
            }
        }
    }

    private suspend fun enforceRetroAchievementsHardcoreRuntimeState() {
        if (!isRetroAchievementsHardcoreRestricted()) return

        fastForwardRequested = false
        if (_uiState.value.transportMode == EmulationTransportMode.FastForward || _uiState.value.enableCheats) {
            _uiState.value = _uiState.value.copy(
                transportMode = EmulationTransportMode.None,
                enableCheats = false
            )
        }
        val _ = runCatching { EmulatorBridge.setTurboModeEnabled(false) }
        val _ = runCatching { EmulatorBridge.setFrameLimitEnabled(true) }
        val _ = runCatching { EmulatorBridge.setSetting("EmuCore", "EnableCheats", "bool", "false") }
        val _ = runCatching { EmulatorBridge.reloadPatches() }
    }

    init {
        viewModelScope.launch {
            preferences.gameMenuMotion.collect { menuExitMillis = it.sanitized().exit.durationMs.toLong() }
        }
        viewModelScope.launch {
            preferences.overlayShow.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(overlayShow = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.showFps.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(showFps = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.overlayLayoutSnapshot.collect { snapshot ->
                applyOverlayLayoutSnapshot(snapshot)
            }
        }
        viewModelScope.launch {
            preferences.touchControlVisualStyle.collect { style ->
                val override = withContext(Dispatchers.IO) {
                    activePerGameKey()
                        ?.let(perGameSettingsRepository::get)
                        ?.touchControlVisualStyle
                }
                _uiState.value = _uiState.value.copy(touchControlVisualStyle = override ?: style)
            }
        }
        viewModelScope.launch {
            preferences.touchControlPressEffect.collect { effect ->
                val override = withContext(Dispatchers.IO) {
                    activePerGameKey()
                        ?.let(perGameSettingsRepository::get)
                        ?.touchControlPressEffect
                }
                _uiState.value = _uiState.value.copy(touchControlPressEffect = override ?: effect)
            }
        }
        viewModelScope.launch {
            preferences.customTouchControls.collect { library ->
                _uiState.value = _uiState.value.copy(
                    customTouchControls = currentCustomTouchControlsProfile ?: library
                )
            }
        }
        viewModelScope.launch {
            preferences.gameMenuLayoutStyle.collect { style ->
                _uiState.value = _uiState.value.copy(gameMenuLayoutStyle = style)
            }
        }
        viewModelScope.launch {
            preferences.gameMenuTabOrder.collect { order ->
                _uiState.value = _uiState.value.copy(gameMenuTabOrder = order)
            }
        }
        viewModelScope.launch {
            preferences.hiddenGameMenuTabs.collect { hidden ->
                _uiState.value = _uiState.value.copy(hiddenGameMenuTabs = hidden)
            }
        }
        viewModelScope.launch {
            preferences.gameMenuSectionOrder.collect { order ->
                _uiState.value = _uiState.value.copy(gameMenuSectionOrder = order)
            }
        }
        viewModelScope.launch {
            preferences.hiddenGameMenuSections.collect { hidden ->
                _uiState.value = _uiState.value.copy(hiddenGameMenuSections = hidden)
            }
        }
        viewModelScope.launch {
            preferences.fpsOverlayMode.collect { mode ->
                applyGlobalRuntimePreferenceUpdate { it.copy(fpsOverlayMode = mode) }
            }
        }
        viewModelScope.launch {
            preferences.fpsOverlayCorner.collect { corner ->
                applyGlobalInterfacePreferenceUpdate { it.copy(fpsOverlayCorner = corner) }
            }
        }
        viewModelScope.launch {
            preferences.fpsOverlayScale.collect { scale ->
                applyGlobalInterfacePreferenceUpdate { it.copy(fpsOverlayScale = scale) }
            }
        }
        viewModelScope.launch {
            preferences.fpsOverlayMetrics.collect { metrics ->
                applyGlobalInterfacePreferenceUpdate { it.copy(fpsOverlayMetrics = metrics) }
            }
        }
        viewModelScope.launch {
            preferences.compactControls.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(compactControls = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadStickDeadzone.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadStickDeadzone = value) }
            }
        }
        viewModelScope.launch {
            preferences.invertLeftStick.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(invertLeftStick = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.invertRightStick.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(invertRightStick = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.invertLeftStickHorizontal.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(invertLeftStickHorizontal = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.leftStickAsDpad.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(leftStickAsDpad = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.invertRightStickHorizontal.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(invertRightStickHorizontal = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadLeftStickSensitivity.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadLeftStickSensitivity = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadRightStickSensitivity.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadRightStickSensitivity = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadLeftStickNegativeDeadzone.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadLeftStickNegativeDeadzone = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadRightStickNegativeDeadzone.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadRightStickNegativeDeadzone = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadLeftStickAntiDeadzone.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadLeftStickAntiDeadzone = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadRightStickAntiDeadzone.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadRightStickAntiDeadzone = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadLeftStickCurve.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadLeftStickCurve = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadRightStickCurve.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadRightStickCurve = value) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadRightStickUpToR2.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadRightStickUpToR2 = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadRightStickDownToL2.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadRightStickDownToL2 = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.gamepadButtonHaptics.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gamepadButtonHaptics = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.pressureModifierAmount.collect { amount ->
                applyGlobalRuntimePreferenceUpdate { it.copy(pressureModifierAmount = amount.coerceIn(1, 100)) }
            }
        }
        viewModelScope.launch {
            preferences.confirmSaveLoadActions.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(confirmSaveLoadActions = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.backButtonExitsGame.collect { enabled ->
                _uiState.value = _uiState.value.copy(backButtonExitsGame = enabled)
            }
        }
        viewModelScope.launch {
            preferences.keepScreenOn.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(keepScreenOn = enabled) }
            }
        }
        viewModelScope.launch {
            RetroAchievementsLiveStateManager.state.collect { state ->
                if (state.hardcoreActive) {
                    enforceRetroAchievementsHardcoreRuntimeState()
                }
            }
        }
        viewModelScope.launch {
            preferences.performancePreset.collect { preset ->
                applyGlobalRuntimePreferenceUpdate { it.copy(performancePreset = preset) }
            }
        }
        viewModelScope.launch {
            preferences.hwDownloadMode.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(hwDownloadMode = value) }
            }
        }
        viewModelScope.launch {
            preferences.hwDownloadModeUserOverride.collect { owned ->
                applyGlobalRuntimePreferenceUpdate { it.copy(hwDownloadModeUserOverride = owned) }
            }
        }
        viewModelScope.launch {
            preferences.eeCycleRate.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(eeCycleRate = value) }
            }
        }
        viewModelScope.launch {
            preferences.eeCycleSkip.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(eeCycleSkip = value) }
            }
        }
        viewModelScope.launch {
            preferences.renderer.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(renderer = value) }
            }
        }
        viewModelScope.launch {
            preferences.upscaleMultiplier.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(upscale = value) }
            }
        }
        viewModelScope.launch {
            preferences.aspectRatio.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(aspectRatio = value) }
            }
        }
        viewModelScope.launch {
            preferences.localMultiplayerMode.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(localMultiplayerMode = value) }
            }
        }
        viewModelScope.launch {
            preferences.displayCrop.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(displayCrop = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableInstantVu1.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableInstantVu1 = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableMtvu.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableMtvu = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableIopThread.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableIopThread = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableVUAot.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableVUAot = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableGsBackThread.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableGsBackThread = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableThreadPinning.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableThreadPinning = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableFastCdvd.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableFastCdvd = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableFastBoot.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableFastBoot = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableCheats.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableCheats = value && !isRetroAchievementsHardcoreRestricted()) }
            }
        }
        viewModelScope.launch {
            preferences.frameSkip.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(frameSkip = value) }
            }
        }
        viewModelScope.launch {
            preferences.skipDuplicateFrames.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(skipDuplicateFrames = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.lowLatencyMode.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(lowLatencyMode = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.textureFiltering.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(textureFiltering = value) }
            }
        }
        viewModelScope.launch {
            preferences.trilinearFiltering.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(trilinearFiltering = value) }
            }
        }
        viewModelScope.launch {
            preferences.blendingAccuracy.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(blendingAccuracy = value) }
            }
        }
        viewModelScope.launch {
            preferences.blendingAccuracyUserOverride.collect { owned ->
                applyGlobalRuntimePreferenceUpdate { it.copy(blendingAccuracyUserOverride = owned) }
            }
        }
        viewModelScope.launch {
            preferences.texturePreloading.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(texturePreloading = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableFxaa.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableFxaa = value) }
            }
        }
        viewModelScope.launch {
            preferences.casMode.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(casMode = value) }
            }
        }
        viewModelScope.launch {
            preferences.sgsrMode.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(sgsrMode = value) }
            }
        }
        viewModelScope.launch {
            preferences.casSharpness.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(casSharpness = value) }
            }
        }
        viewModelScope.launch {
            preferences.tvShader.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(tvShader = value) }
            }
        }
        viewModelScope.launch {
            preferences.shadeBoostEnabled.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(shadeBoostEnabled = value) }
            }
        }
        viewModelScope.launch {
            preferences.shadeBoostBrightness.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(shadeBoostBrightness = value) }
            }
        }
        viewModelScope.launch {
            preferences.shadeBoostContrast.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(shadeBoostContrast = value) }
            }
        }
        viewModelScope.launch {
            preferences.shadeBoostSaturation.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(shadeBoostSaturation = value) }
            }
        }
        viewModelScope.launch {
            preferences.shadeBoostGamma.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(shadeBoostGamma = value) }
            }
        }
        viewModelScope.launch {
            preferences.anisotropicFiltering.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(anisotropicFiltering = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableHwMipmapping.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(enableHwMipmapping = value) }
            }
        }
        viewModelScope.launch {
            preferences.antiBlur.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(antiBlur = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableWidescreenPatches.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(widescreenPatches = value) }
            }
        }
        viewModelScope.launch {
            preferences.enableNoInterlacingPatches.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(noInterlacingPatches = value) }
            }
        }
        viewModelScope.launch {
            preferences.cpuSpriteRenderSize.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(cpuSpriteRenderSize = value) }
            }
        }
        viewModelScope.launch {
            preferences.cpuSpriteRenderLevel.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(cpuSpriteRenderLevel = value) }
            }
        }
        viewModelScope.launch {
            preferences.softwareClutRender.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(softwareClutRender = value) }
            }
        }
        viewModelScope.launch {
            preferences.gpuTargetClutMode.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gpuTargetClutMode = value) }
            }
        }
        viewModelScope.launch {
            preferences.skipDrawStart.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(skipDrawStart = value) }
            }
        }
        viewModelScope.launch {
            preferences.skipDrawEnd.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(skipDrawEnd = value) }
            }
        }
        viewModelScope.launch {
            preferences.autoFlushHardware.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(autoFlushHardware = value) }
            }
        }
        viewModelScope.launch {
            preferences.cpuFramebufferConversion.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(cpuFramebufferConversion = value) }
            }
        }
        viewModelScope.launch {
            preferences.disableDepthConversion.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(disableDepthConversion = value) }
            }
        }
        viewModelScope.launch {
            preferences.disableSafeFeatures.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(disableSafeFeatures = value) }
            }
        }
        viewModelScope.launch {
            preferences.disableRenderFixes.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(disableRenderFixes = value) }
            }
        }
        viewModelScope.launch {
            preferences.preloadFrameData.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(preloadFrameData = value) }
            }
        }
        viewModelScope.launch {
            preferences.disablePartialInvalidation.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(disablePartialInvalidation = value) }
            }
        }
        viewModelScope.launch {
            preferences.textureInsideRt.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(textureInsideRt = value) }
            }
        }
        viewModelScope.launch {
            preferences.readTargetsOnClose.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(readTargetsOnClose = value) }
            }
        }
        viewModelScope.launch {
            preferences.estimateTextureRegion.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(estimateTextureRegion = value) }
            }
        }
        viewModelScope.launch {
            preferences.gpuPaletteConversion.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(gpuPaletteConversion = value) }
            }
        }
        viewModelScope.launch {
            preferences.halfPixelOffset.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(halfPixelOffset = value) }
            }
        }
        viewModelScope.launch {
            preferences.nativeScaling.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(nativeScaling = value) }
            }
        }
        viewModelScope.launch {
            preferences.roundSprite.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(roundSprite = value) }
            }
        }
        viewModelScope.launch {
            preferences.bilinearUpscale.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(bilinearUpscale = value) }
            }
        }
        viewModelScope.launch {
            preferences.textureOffsetX.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(textureOffsetX = value) }
            }
        }
        viewModelScope.launch {
            preferences.textureOffsetY.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(textureOffsetY = value) }
            }
        }
        viewModelScope.launch {
            preferences.alignSprite.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(alignSprite = value) }
            }
        }
        viewModelScope.launch {
            preferences.mergeSprite.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(mergeSprite = value) }
            }
        }
        viewModelScope.launch {
            preferences.forceEvenSpritePosition.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(forceEvenSpritePosition = value) }
            }
        }
        viewModelScope.launch {
            preferences.nativePaletteDraw.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(nativePaletteDraw = value) }
            }
        }
        viewModelScope.launch {
            preferences.frameLimitEnabled.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(frameLimitEnabled = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.targetFps.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(targetFps = value) }
            }
        }
        viewModelScope.launch {
            preferences.fastForwardSpeed.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(fastForwardSpeed = value) }
            }
        }
        viewModelScope.launch {
            preferences.racingMode.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(racingMode = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.stickyButtons.collect { buttons ->
                applyGlobalRuntimePreferenceUpdate { it.copy(stickyButtons = buttons) }
            }
        }
        viewModelScope.launch {
            preferences.touchscreenRightStick.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchscreenRightStick = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.touchscreenRightStickSensitivity.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchscreenRightStickSensitivity = value) }
            }
        }
        viewModelScope.launch {
            preferences.touchscreenLeftStick.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchscreenLeftStick = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.touchscreenLeftStickSensitivity.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchscreenLeftStickSensitivity = value) }
            }
        }
        viewModelScope.launch {
            preferences.touchHaptics.collect { enabled ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchHaptics = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.stickToggleTarget.collect { value ->
                val profile = withContext(Dispatchers.IO) {
                    activePerGameKey()?.let(perGameSettingsRepository::get)
                }
                if (profile == null || profile.providedKeys?.contains("stickToggleTarget") == false) {
                    _uiState.value = _uiState.value.copy(stickToggleTarget = value)
                }
            }
        }
        viewModelScope.launch {
            preferences.touchHapticsPreset.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchHapticsPreset = value) }
            }
        }
        viewModelScope.launch {
            preferences.touchHapticsStrength.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(touchHapticsStrength = value) }
            }
        }
        viewModelScope.launch { preferences.gyroMode.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(gyroMode = value) } } }
        viewModelScope.launch { preferences.gyroSensitivity.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(gyroSensitivity = value) } } }
        viewModelScope.launch { preferences.gyroSmoothing.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(gyroSmoothing = value) } } }
        viewModelScope.launch { preferences.gyroInvertX.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(gyroInvertX = value) } } }
        viewModelScope.launch { preferences.gyroInvertY.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(gyroInvertY = value) } } }
        viewModelScope.launch { preferences.gyroStickTarget.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(gyroStickTarget = value) } } }
        viewModelScope.launch { preferences.lightGunAim.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(lightGunAim = value) } } }
        viewModelScope.launch { preferences.lightGunCursorEnabled.collect { value -> applyGlobalRuntimePreferenceUpdate { it.copy(lightGunCursorEnabled = value) } } }
        viewModelScope.launch { preferences.usbPort1Device.collect { value -> _uiState.value = _uiState.value.copy(usbPort1Device = value) } }
        viewModelScope.launch { preferences.usbPort2Device.collect { value -> _uiState.value = _uiState.value.copy(usbPort2Device = value) } }
        viewModelScope.launch {
            preferences.ntscFramerate.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(ntscFramerate = value) }
            }
        }
        viewModelScope.launch {
            preferences.palFramerate.collect { value ->
                applyGlobalRuntimePreferenceUpdate { it.copy(palFramerate = value) }
            }
        }
        viewModelScope.launch {
            preferences.autoSaveEnabled.collect { enabled ->
                applyGlobalInterfacePreferenceUpdate { it.copy(autoSaveEnabled = enabled) }
                if (_uiState.value.autoSaveEnabled) {
                    lastAutoSavePlayTimeMs = _activePlayTimeMs.value
                }
            }
        }
        viewModelScope.launch {
            preferences.autoSaveIntervalMinutes.collect { value ->
                applyGlobalInterfacePreferenceUpdate { it.copy(autoSaveIntervalMinutes = value.coerceIn(1, 999)) }
            }
        }
        
        viewModelScope.launch {
            while (isActive) {
                delay(250.milliseconds)
                pollNativePerformanceMetrics()
            }
        }
        viewModelScope.launch {
            while (isActive) {
                delay(1_000.milliseconds)
                tickActivePlayTimeAndAutoSave()
            }
        }
        syncNativePerformanceOverlayState(_uiState.value)
    }

    private fun tickActivePlayTimeAndAutoSave() {
        val state = _uiState.value
        if (!state.isRunning || state.isStarting || state.isPaused || state.showMenu || isShuttingDown) {
            return
        }

        val nextPlayTimeMs = _activePlayTimeMs.value + 1_000L
        _activePlayTimeMs.value = nextPlayTimeMs
        playTimeSessionTracker.onActiveTick(nextPlayTimeMs)
        if (shouldTrackCurrentProfilePlayTime) {
            pendingPlayTimeSyncMs += 1_000L
            if (pendingPlayTimeSyncMs >= PLAY_TIME_LOCAL_CACHE_INTERVAL_MS) {
                schedulePlayTimeSync()
            }
        }

        val intervalMs = state.autoSaveIntervalMinutes.coerceIn(1, 999) * 60_000L
        if (!state.autoSaveEnabled ||
            state.isActionInProgress ||
            state.isAutoSaveInProgress ||
            nextPlayTimeMs - lastAutoSavePlayTimeMs < intervalMs
        ) {
            return
        }

        lastAutoSavePlayTimeMs = nextPlayTimeMs
        performAutoSave()
    }

    private fun schedulePlayTimeSync() {
        if (playTimeSyncJob?.isActive == true) return
        playTimeSyncJob = viewModelScope.launch {
            try {
                withContext(Dispatchers.IO) {
                    cachePendingPlayTime()
                    flushCachedPlayTimeIfDue(force = false)
                }
            } finally {
                playTimeSyncJob = null
            }
        }
    }

    private suspend fun cachePendingPlayTime() {
        playTimeSyncMutex.withLock {
            val shouldTrack = shouldTrackCurrentProfilePlayTime
            val delta = buildPendingPlayTimeDelta(
                shouldTrack = shouldTrack,
                durationMs = pendingPlayTimeSyncMs,
                gamePath = currentGamePath,
                title = currentGameTitle,
                serial = currentGameSerial,
                coverArtPath = currentGameCoverArtPath,
                countSession = shouldCountCurrentProfileSession
            )
            if (delta == null) {
                if (!shouldTrack) {
                    pendingPlayTimeSyncMs = 0L
                    shouldCountCurrentProfileSession = false
                }
                return@withLock
            }
            pendingPlayTimeSyncMs = 0L
            val cached = runCatching { playTimeSyncCacheRepository.add(delta) }.isSuccess
            if (cached) {
                shouldCountCurrentProfileSession = false
            } else {
                pendingPlayTimeSyncMs += delta.durationMs
            }
        }
    }

    private suspend fun flushCachedPlayTimeIfDue(force: Boolean) {
        val nowMs = System.currentTimeMillis()
        val lastSyncAtMs = maxOf(lastCloudPlayTimeSyncAtMs, playTimeSyncCacheRepository.getLastCloudSyncAtMs())
        if (!force && nowMs - lastSyncAtMs < PLAY_TIME_CLOUD_SYNC_INTERVAL_MS) {
            return
        }
        if (!playerProfileRepository.hasSignedInUser()) {
            return
        }
        // After failures, wait out the persisted exponential backoff (1, 2, 4 ... 60 min); an explicit
        // forced flush (game exit / sign-in) still tries once.
        if (!force && nowMs < playTimeSyncCacheRepository.getNextCloudAttemptAtMs()) {
            return
        }
        // At most the in-flight batch plus one fresh batch per call. Entries stay persisted until the
        // cloud commit succeeds, so a failure or process kill cannot lose play time.
        repeat(2) {
            val flight = playTimeSyncCacheRepository.beginFlush() ?: return
            val synced = runCatching {
                playerProfileRepository.recordPlayTimeBatch(flight.entries, flight.id)
            }.onFailure { error ->
                if (error is kotlinx.coroutines.CancellationException) throw error
            }.isSuccess
            if (!synced) {
                playTimeSyncCacheRepository.recordFlushFailure(nowMs)
                return
            }
            playTimeSyncCacheRepository.completeFlush(flight.id)
            playTimeSyncCacheRepository.clearFlushBackoff()
            lastCloudPlayTimeSyncAtMs = nowMs
            playTimeSyncCacheRepository.setLastCloudSyncAtMs(nowMs)
        }
    }

    private suspend fun syncPendingPlayTime(forceCloud: Boolean = true) {
        cachePendingPlayTime()
        flushCachedPlayTimeIfDue(force = forceCloud)
    }

    private fun syncCachedPlayTimeInBackground(forceCloud: Boolean = true) {
        val app = getApplication<Application>() as EmuCoreXApp
        app.applicationScope.launch {
            flushCachedPlayTimeIfDue(force = forceCloud)
        }
    }

    private fun performAutoSave() {
        viewModelScope.launch(Dispatchers.IO) {
            saveAutoSaveSlot(allowWhileMenu = false, allowPaused = false, showActionProgress = false)
        }
    }

    private suspend fun saveAutoSaveSlot(
        allowWhileMenu: Boolean,
        allowPaused: Boolean,
        showActionProgress: Boolean
    ): Boolean {
        val path = currentGamePath ?: return false
        val previousModified = saveStateLastModified(path, AUTO_SAVE_SLOT)
        val before = _uiState.value
        _uiState.value = before.copy(
            isAutoSaveInProgress = true,
            isActionInProgress = if (showActionProgress) true else before.isActionInProgress,
            actionLabel = if (showActionProgress) "saving" else before.actionLabel
        )
        val scheduled = lifecycleMutex.withLock {
            val state = _uiState.value
            if (isShuttingDown ||
                !state.isRunning ||
                (!allowPaused && state.isPaused) ||
                (!allowWhileMenu && state.showMenu)
            ) {
                false
            } else {
                try {
                    EmulatorBridge.saveState(AUTO_SAVE_SLOT)
                } catch (_: Exception) {
                    false
                }
            }
        }
        val success = scheduled && waitForSaveStateUpdate(path, AUTO_SAVE_SLOT, previousModified)
        val after = _uiState.value
        _uiState.value = after.copy(
            isAutoSaveInProgress = false,
            isActionInProgress = if (showActionProgress) false else after.isActionInProgress,
            actionLabel = if (showActionProgress) null else after.actionLabel
        )
        if (success) {
            refreshSaveStateMetadata()
        }
        AppAnalytics.logSaveStateAction(action = "save", automatic = true, success = success)
        return success
    }

    /**
     * Summarises the launch-time patch options in the app's own HUD. The core renders no
     * OSD on Android, so nothing about patches would be visible otherwise.
     */
    private fun maybeShowActivePatchNotice() {
        viewModelScope.launch {
            val enabled = runCatching { preferences.showPatchMessages.first() }.getOrDefault(false)
            if (!enabled) return@launch
            val state = _uiState.value
            val userPatchCount = withContext(Dispatchers.IO) {
                runCatching {
                    PatchRepository(getApplication(), preferences)
                        .countUserPatches(currentGameSerial, currentGameCrc)
                }.getOrDefault(0)
            }
            val notice = ActivePatchNotice(
                widescreen = state.widescreenPatches,
                noInterlacing = state.noInterlacingPatches,
                cheats = state.enableCheats,
                userPatchCount = userPatchCount
            )
            if (!notice.hasAnything) return@launch
            _activePatchNotice.value = notice
            delay(ACTIVE_PATCH_NOTICE_DURATION_MS.milliseconds)
            if (_activePatchNotice.value == notice) {
                _activePatchNotice.value = null
            }
        }
    }

    @Volatile
    private var companionPerformanceRequested = false

    internal fun setCompanionPerformanceRequested(requested: Boolean) {
        if (companionPerformanceRequested != requested) {
            companionPerformanceRequested = requested
            syncNativePerformanceOverlayState(_uiState.value)
        }
    }

    private fun pollNativePerformanceMetrics() {
        if (!NativeApp.hasNativeCore) return
        val state = _uiState.value
        if (!state.isRunning || isShuttingDown || state.isPaused || (!state.showFps && !companionPerformanceRequested)) return
        val raw = NativeApp.getPerformanceMetricsSnapshot().orEmpty()
        if (raw.isBlank()) return

        _performanceState.value = parseEmulationPerformanceSnapshot(raw, state.fpsOverlayMode, performanceCpuName) ?: return
    }

    private fun publishShaderPreparationStatus(status: com.sbro.emucorex.core.ShaderPreparationStatus) {
        val phase = when (status.state) {
            com.sbro.emucorex.core.ShaderPreparationStatus.State.IDLE -> ShaderPreparationUiPhase.Hidden
            com.sbro.emucorex.core.ShaderPreparationStatus.State.WAITING_FOR_LIFECYCLE ->
                ShaderPreparationUiPhase.WaitingForLifecycle
            com.sbro.emucorex.core.ShaderPreparationStatus.State.STARTING -> ShaderPreparationUiPhase.Starting
            com.sbro.emucorex.core.ShaderPreparationStatus.State.RUNNING -> ShaderPreparationUiPhase.Running
            com.sbro.emucorex.core.ShaderPreparationStatus.State.CANCELLING -> ShaderPreparationUiPhase.Cancelling
            com.sbro.emucorex.core.ShaderPreparationStatus.State.COMPLETED -> ShaderPreparationUiPhase.Completed
            com.sbro.emucorex.core.ShaderPreparationStatus.State.CANCELLED -> ShaderPreparationUiPhase.Cancelled
            com.sbro.emucorex.core.ShaderPreparationStatus.State.FAILED -> ShaderPreparationUiPhase.Failed
            com.sbro.emucorex.core.ShaderPreparationStatus.State.UNSUPPORTED -> ShaderPreparationUiPhase.Unsupported
        }
        val error = when (status.error) {
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.NONE -> null
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.LIFECYCLE_BUSY -> ShaderPreparationUiError.LifecycleBusy
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.UNSUPPORTED_RENDERER -> ShaderPreparationUiError.UnsupportedRenderer
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.CACHE_DISABLED -> ShaderPreparationUiError.CacheDisabled
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.MISSING_SOURCE -> ShaderPreparationUiError.MissingSource
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.DEVICE_CREATION_FAILED -> ShaderPreparationUiError.DeviceCreationFailed
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.PIPELINE_FAILURES -> ShaderPreparationUiError.PipelineFailures
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.CHECKPOINT_FAILED -> ShaderPreparationUiError.CheckpointFailed
            com.sbro.emucorex.core.ShaderPreparationStatus.Error.INTERNAL_ERROR -> ShaderPreparationUiError.InternalError
        }
        _shaderPreparationUiState.value = ShaderPreparationUiSnapshot(
            phase = phase,
            total = status.total,
            completed = status.completed,
            alreadyAvailable = status.alreadyAvailable,
            failed = status.failed,
            cancelled = status.cancelled,
            inFlight = status.inFlight,
            finished = status.finished,
            checkpointSaved = status.checkpointSaved,
            jobId = status.jobId,
            attempt = status.attempt,
            error = error,
            adapterName = status.adapterName,
            cancelRequested = status.cancelRequested
        )
    }

    private fun setShaderPreparationPhase(
        phase: ShaderPreparationUiPhase,
        error: ShaderPreparationUiError? = null
    ) {
        _shaderPreparationUiState.value = _shaderPreparationUiState.value.copy(phase = phase, error = error)
    }

    private suspend fun awaitShaderPreparationChoice(
        phase: ShaderPreparationUiPhase,
        error: ShaderPreparationUiError? = null
    ): LaunchPreparationChoice {
        if (shaderPreparationAbortRequested || cancelPendingStart) {
            return LaunchPreparationChoice.Abort
        }
        return shaderPreparationChoiceGate.await {
            setShaderPreparationPhase(phase, error)
            if (shaderPreparationAbortRequested || cancelPendingStart) {
                shaderPreparationChoiceGate.abort()
            }
        }
    }

    private fun isShaderPreparationTerminal(status: com.sbro.emucorex.core.ShaderPreparationStatus): Boolean =
        status.state == com.sbro.emucorex.core.ShaderPreparationStatus.State.COMPLETED ||
            status.state == com.sbro.emucorex.core.ShaderPreparationStatus.State.CANCELLED ||
            status.state == com.sbro.emucorex.core.ShaderPreparationStatus.State.FAILED ||
            status.state == com.sbro.emucorex.core.ShaderPreparationStatus.State.UNSUPPORTED

    private suspend fun prepareShadersBeforeLaunch(
        renderer: Int,
        bootToBios: Boolean,
        bootSmokeProbe: Boolean,
        autotestMode: Boolean,
        restoredAfterProcessDeath: Boolean
    ): Boolean {
        fun shouldOffer(readiness: ShaderPreparationReadiness) = ShaderPreparationUiPolicy.shouldOffer(
                renderer = RendererDefaults.normalizeAndroidRenderer(renderer),
                bootToBios = bootToBios,
                bootSmokeProbe = bootSmokeProbe,
                autotestMode = autotestMode,
                restoredAfterProcessDeath = restoredAfterProcessDeath,
                readiness = readiness
            )

        if (!shouldOffer(ShaderPreparationReadiness.NeedsPreparation)) {
            return true
        }

        shaderPreparationAbortRequested = false
        shaderPreparationCancelRequested = false
        shaderPreparationMayBeActive = false
        shaderPreparationChoiceGate.reset()
        _shaderPreparationUiState.value = _shaderPreparationUiState.value.copy(
            phase = ShaderPreparationUiPhase.Hidden,
            error = null,
            ownerKnown = true
        )

        val readiness = ShaderPreparationReadinessCoordinator.check(
            lifecycleGate = shaderPreparationLifecycleGate,
            isAborted = { shaderPreparationAbortRequested || cancelPendingStart },
            probe = { EmulatorBridge.checkShaderPreparationReadiness() }
        )
        if (readiness == ShaderPreparationReadinessResult.Aborted ||
            shaderPreparationAbortRequested || cancelPendingStart) {
            return false
        }
        if (readiness == ShaderPreparationReadinessResult.Prepared &&
            !shouldOffer(ShaderPreparationReadiness.ValidatedPrepared)) {
            return !shaderPreparationAbortRequested && !cancelPendingStart
        }

        _shaderPreparationUiState.value = _shaderPreparationUiState.value.copy(
            phase = ShaderPreparationUiPhase.Offer,
            error = null,
            jobId = 0L,
            attempt = 0,
            total = 0,
            completed = 0,
            alreadyAvailable = 0,
            failed = 0,
            cancelled = 0,
            inFlight = 0,
            finished = false,
            checkpointSaved = false,
            adapterName = null,
            cancelRequested = false,
            ownerKnown = true
        )

        when (awaitShaderPreparationChoice(ShaderPreparationUiPhase.Offer)) {
            LaunchPreparationChoice.Skip -> {
                setShaderPreparationPhase(ShaderPreparationUiPhase.Hidden)
                return true
            }
            LaunchPreparationChoice.Abort -> return false
            LaunchPreparationChoice.Prepare -> Unit
            else -> return false
        }

        var firstStart = true
        while (true) {
            if (shaderPreparationAbortRequested || cancelPendingStart) {
                return false
            }

            val result = shaderPreparationLifecycleGate.admitAndObserve(
                admit = {
                    shaderPreparationMayBeActive = true
                    if (firstStart) {
                        setShaderPreparationPhase(ShaderPreparationUiPhase.Starting)
                        firstStart = false
                        EmulatorBridge.startShaderPreparation()
                    } else {
                        val jobId = _shaderPreparationUiState.value.jobId
                        shaderPreparationCancelRequested = false
                        jobId > 0L && EmulatorBridge.resumeShaderPreparation(jobId)
                    }
                },
                observe = { started ->
                    if (!started) {
                        Log.w(TAG, "Shader preparation start or resume was rejected by native runtime")
                    }
                    ShaderPreparationRunCoordinator.awaitKnownTerminal(
                    startAccepted = started,
                    readStatus = { EmulatorBridge.getShaderPreparationStatusSnapshot() },
                    cancellationRequested = {
                        shaderPreparationAbortRequested || shaderPreparationCancelRequested || cancelPendingStart
                    },
                    cancel = { jobId -> EmulatorBridge.cancelShaderPreparation(jobId) },
                    waitBetweenPolls = { delay(250L) },
                    onStatus = { status -> publishShaderPreparationStatus(status) },
                    shutdownIfStatusRemainsUnknown = {
                        val stopped = EmulatorBridge.shutdownShaderPreparationRuntime()
                        if (stopped) shaderPreparationMayBeActive = false
                        stopped
                    }
                    )
                }
            )

            when (result) {
                is ShaderPreparationWaitResult.Terminal -> {
                    shaderPreparationMayBeActive = false
                    shaderPreparationCancelRequested = false
                    publishShaderPreparationStatus(result.status)
                    if (result.status.state == com.sbro.emucorex.core.ShaderPreparationStatus.State.COMPLETED) {
                        return when (awaitShaderPreparationChoice(ShaderPreparationUiPhase.Completed)) {
                            LaunchPreparationChoice.ContinueToGame -> {
                                setShaderPreparationPhase(ShaderPreparationUiPhase.Hidden)
                                true
                            }
                            LaunchPreparationChoice.Abort -> false
                            else -> false
                        }
                    }
                    if (shaderPreparationAbortRequested || cancelPendingStart) return false
                    when (awaitShaderPreparationChoice(_shaderPreparationUiState.value.phase)) {
                        LaunchPreparationChoice.Resume -> continue
                        LaunchPreparationChoice.ContinueToGame -> {
                            setShaderPreparationPhase(ShaderPreparationUiPhase.Hidden)
                            return true
                        }
                        LaunchPreparationChoice.Abort -> return false
                        else -> return false
                    }
                }
                ShaderPreparationWaitResult.NoWorker -> {
                    shaderPreparationMayBeActive = false
                    _shaderPreparationUiState.value = _shaderPreparationUiState.value.copy(
                        phase = ShaderPreparationUiPhase.Failed,
                        error = ShaderPreparationUiError.InternalError,
                        jobId = 0L,
                        ownerKnown = true
                    )
                    when (awaitShaderPreparationChoice(ShaderPreparationUiPhase.Failed, ShaderPreparationUiError.InternalError)) {
                        LaunchPreparationChoice.ContinueToGame -> {
                            setShaderPreparationPhase(ShaderPreparationUiPhase.Hidden)
                            return true
                        }
                        LaunchPreparationChoice.Abort -> return false
                        else -> return false
                    }
                }
                ShaderPreparationWaitResult.StatusUnavailable -> {
                    _shaderPreparationUiState.value = _shaderPreparationUiState.value.copy(
                        phase = ShaderPreparationUiPhase.Failed,
                        error = ShaderPreparationUiError.InternalError,
                        ownerKnown = false
                    )
                    when (awaitShaderPreparationChoice(ShaderPreparationUiPhase.Failed, ShaderPreparationUiError.InternalError)) {
                        LaunchPreparationChoice.Abort -> return false
                        else -> return false
                    }
                }
                ShaderPreparationWaitResult.RuntimeShutdown -> {
                    shaderPreparationMayBeActive = false
                    setShaderPreparationPhase(ShaderPreparationUiPhase.Hidden)
                    return false
                }
            }
        }
    }

    fun prepareShaders() {
        shaderPreparationChoiceGate.choose(LaunchPreparationChoice.Prepare)
    }

    fun skipShaderPreparation() {
        shaderPreparationChoiceGate.choose(LaunchPreparationChoice.Skip)
    }

    fun cancelShaderPreparation() {
        val jobId = _shaderPreparationUiState.value.jobId
        if (!_shaderPreparationUiState.value.ownerKnown || jobId <= 0L) {
            abortPendingShaderPreparation()
            return
        }
        shaderPreparationCancelRequested = true
        viewModelScope.launch(Dispatchers.IO) {
            val _ = runCatching { EmulatorBridge.cancelShaderPreparation(jobId) }
        }
    }

    fun resumeShaderPreparation() {
        shaderPreparationChoiceGate.choose(LaunchPreparationChoice.Resume)
    }

    fun continueLaunchWithoutShaderPreparation() {
        shaderPreparationChoiceGate.choose(LaunchPreparationChoice.ContinueToGame)
    }

    fun abortPendingShaderPreparation() {
        shaderPreparationAbortRequested = true
        shaderPreparationChoiceGate.abort()
        val state = _shaderPreparationUiState.value
        val required = ShaderPreparationExitCleanup.isRequired(
            hasActiveWorker = shaderPreparationMayBeActive || shaderPreparationLifecycleGate.mayBeActive,
            phase = state.phase
        )
        ShaderPreparationExitCleanup.scheduleIfRequired(required, viewModelScope) {
            cleanupPendingShaderPreparation()
        }
    }

    private suspend fun cleanupPendingShaderPreparation() {
        shaderPreparationLifecycleGate.withCleanup { mayBeActive ->
            if (!mayBeActive) return@withCleanup
            val result = ShaderPreparationRunCoordinator.awaitKnownTerminal(
                startAccepted = true,
                readStatus = { EmulatorBridge.getShaderPreparationStatusSnapshot() },
                cancellationRequested = { true },
                cancel = { activeJobId -> EmulatorBridge.cancelShaderPreparation(activeJobId) },
                waitBetweenPolls = { delay(250L) },
                onStatus = { status -> publishShaderPreparationStatus(status) },
                shutdownIfStatusRemainsUnknown = { EmulatorBridge.shutdownShaderPreparationRuntime() }
            )
            if (result is ShaderPreparationWaitResult.Terminal ||
                result == ShaderPreparationWaitResult.NoWorker ||
                result == ShaderPreparationWaitResult.RuntimeShutdown) {
                shaderPreparationMayBeActive = false
            }
        }
        if (!shaderPreparationMayBeActive) {
            _shaderPreparationUiState.value = _shaderPreparationUiState.value.copy(
                phase = ShaderPreparationUiPhase.Hidden,
                ownerKnown = true
            )
        }
    }

    fun startEmulation(
        path: String?,
        slotToLoad: Int? = null,
        bootToBios: Boolean = false,
        bootSmokeProbe: Boolean = false,
        autotestMode: Boolean = false,
        enableEeRecompilerOverride: Boolean? = null,
        enableIopRecompilerOverride: Boolean? = null,
        enableVu0RecompilerOverride: Boolean? = null,
        enableVu1RecompilerOverride: Boolean? = null,
        enableFastmemOverride: Boolean? = null,
        enableMtvuOverride: Boolean? = null,
        enableIopThreadOverride: Boolean? = null,
        enableVUAotOverride: Boolean? = null,
        enableGsBackThreadOverride: Boolean? = null,
        rendererOverride: Int? = null,
        gsDumpFrames: Int? = null,
        gsDumpDelayMs: Int? = null,
        vu0FamilyMaskOverride: Int? = null,
        vu1FamilyMaskOverride: Int? = null,
        restoredAfterProcessDeath: Boolean = false
    ) {
        val analyticsLaunchType = when {
            bootSmokeProbe -> "smoke_test"
            autotestMode -> "autotest"
            bootToBios -> "bios"
            else -> "game"
        }
        Log.i(
            TAG,
            "startEmulation requested path=$path bootBios=$bootToBios bootSmoke=$bootSmokeProbe autotest=$autotestMode"
        )
        if (!NativeApp.hasNativeCore) {
            Log.e(TAG, "startEmulation rejected: native library is not loaded")
            _uiState.value = _uiState.value.copy(
                isRunning = false,
                isStarting = false,
                statusMessage = null,
                toastMessage = "launch_failed"
            )
            viewModelScope.launch {
                delay(2500.milliseconds)
                if (_uiState.value.toastMessage == "launch_failed") {
                    _uiState.value = _uiState.value.copy(toastMessage = null)
                }
            }
            return
        }
        val launchRequest = ShaderPreparationLaunchRequest(
            path = if (bootToBios) null else path?.takeIf { it.isNotBlank() },
            slotToLoad = slotToLoad?.let { normalizeSaveSlot(it) },
            bootToBios = bootToBios,
            bootSmokeProbe = bootSmokeProbe,
            autotestMode = autotestMode,
            enableEeRecompilerOverride = enableEeRecompilerOverride,
            enableIopRecompilerOverride = enableIopRecompilerOverride,
            enableVu0RecompilerOverride = enableVu0RecompilerOverride,
            enableVu1RecompilerOverride = enableVu1RecompilerOverride,
            enableFastmemOverride = enableFastmemOverride,
            enableMtvuOverride = enableMtvuOverride,
            enableIopThreadOverride = enableIopThreadOverride,
            enableVUAotOverride = enableVUAotOverride,
            enableGsBackThreadOverride = enableGsBackThreadOverride,
            rendererOverride = rendererOverride,
            gsDumpFrames = gsDumpFrames,
            gsDumpDelayMs = gsDumpDelayMs,
            vu0FamilyMaskOverride = vu0FamilyMaskOverride,
            vu1FamilyMaskOverride = vu1FamilyMaskOverride,
            restoredAfterProcessDeath = restoredAfterProcessDeath
        )
        if (ShaderPreparationLaunchRetention.shouldIgnoreRecreatedLaunch(
                current = currentLaunchRequest,
                requested = launchRequest,
                isStarting = _uiState.value.isStarting,
                isRunning = _uiState.value.isRunning || EmulatorBridge.hasValidVm(),
                preparationVisible = _shaderPreparationUiState.value.phase != ShaderPreparationUiPhase.Hidden
            )) {
            Log.i(TAG, "Ignoring duplicate launch request retained across route recreation")
            return
        }
        if (_uiState.value.isStarting || startEmulationJob?.isActive == true || stopDispatched.get()) {
            Log.w(TAG, "startEmulation skipped while this session is starting or exiting")
            return
        }
        val normalizedSlotToLoad = slotToLoad?.let { normalizeSaveSlot(it) }
        val hasPendingStateLoad = !bootToBios && !bootSmokeProbe && normalizedSlotToLoad != null
        var analyticsPerformanceProfile = PerformanceProfiles.SAFE
        var launchRenderer = RendererDefaults.defaultForHardware()
        cancelPendingStart = false
        currentLaunchRequest = launchRequest
        pausedForBackground = false
        startEmulationJob = viewModelScope.launch(Dispatchers.IO) {
            _uiState.value = _uiState.value.copy(
                statusMessage = "status_preparing"
            )

            // A previous ViewModel may still be autosaving/shutting down; never start before it is done.
            EmulationExitCoordinator.awaitIdle()
            if (cancelPendingStart) return@launch
            if (_uiState.value.isRunning) {
                performShutdown()
                delay(300.milliseconds)
            } else if (EmulatorBridge.hasValidVm()) {
                // Leftover VM from a previous ViewModel: stop it through the bridge's serial queue.
                EmulatorBridge.setTurboModeEnabled(false)
                EmulatorBridge.shutdown()
                var waitTime = 0
                while (EmulatorBridge.isVmActive() && waitTime < 2000) {
                    delay(50.milliseconds)
                    waitTime += 50
                }
                delay(300.milliseconds)
            }

            var finalLaunchPath: String? = null
            var libraryLaunchPath: String? = null
            lifecycleMutex.withLock {
                if (isShuttingDown || cancelPendingStart) return@launch

                if (pendingPlayTimeSyncMs > 0L) {
                    val _ = runCatching {
                        cachePendingPlayTime()
                    }
                }
                currentGamePath = launchRequest.path
                currentPerGameKey = currentGamePath
                RetroAchievementsStateManager.setActiveGame(currentGamePath)
                // Read the per-game touch profile synchronously so the very first rendered frame
                // already uses it; otherwise the global layout flashes while the game is starting.
                val launchProfile = if (!bootToBios && !autotestMode) {
                    activePerGameKey()?.let(perGameSettingsRepository::get)
                } else {
                    null
                }
                currentInterfaceSettingsProfile = launchProfile?.interfaceSettings
                currentTouchControlsLayoutProfile = launchProfile?.touchControlsLayout
                currentCustomTouchControlsProfile = launchProfile?.customTouchControls
                currentGameCoverArtPath = null
                lastAutoSavePlayTimeMs = 0L
                pendingPlayTimeSyncMs = 0L
                shouldCountCurrentProfileSession = false
                shouldTrackCurrentProfilePlayTime = false
                playTimeSessionTracker.finish(_activePlayTimeMs.value)
                _activePlayTimeMs.value = 0L
                _saveSlotMetadata.value = SaveSlotMetadata()
                _uiState.value = applyInterfaceSettings(
                    _uiState.value
                        .copy(
                            isAutoSaveInProgress = false,
                            currentGameCoverArtPath = null
                        )
                        .withTouchControlsProfile(
                            layout = currentTouchControlsLayoutProfile,
                            customControls = currentCustomTouchControlsProfile
                        )
                )

                if (!bootToBios && !autotestMode) {
                    // External launchers send file:// or other content URIs; map them onto the
                    // key the per-game profile is stored under before any per-game lookup.
                    val rawKey = currentGamePath
                    if (rawKey != null) {
                        val resolvedKey = PerGameKeyResolver(getApplication())
                            .resolve(rawKey, vmActive = EmulatorBridge.hasValidVm())
                        if (resolvedKey != currentPerGameKey) {
                            Log.i(TAG, "Per-game key resolved: $rawKey -> $resolvedKey")
                            currentPerGameKey = resolvedKey
                            // Launchers without storage access hand over a path this process cannot read;
                            // boot from the library's SAF document URI for the same file instead.
                            if (resolvedKey.startsWith("content://") &&
                                !isLaunchPathReadable(rawKey) && isLaunchPathReadable(resolvedKey)
                            ) {
                                Log.i(TAG, "Launch path $rawKey is not readable; booting from library URI $resolvedKey")
                                libraryLaunchPath = resolvedKey
                                currentGamePath = resolvedKey
                                RetroAchievementsStateManager.setActiveGame(resolvedKey)
                            }
                            val resolvedProfile = perGameSettingsRepository.get(resolvedKey)
                            currentInterfaceSettingsProfile = resolvedProfile?.interfaceSettings
                            currentTouchControlsLayoutProfile = resolvedProfile?.touchControlsLayout
                            currentCustomTouchControlsProfile = resolvedProfile?.customTouchControls
                            _uiState.value = applyInterfaceSettings(
                                _uiState.value.withTouchControlsProfile(
                                    layout = currentTouchControlsLayoutProfile,
                                    customControls = currentCustomTouchControlsProfile
                                )
                            )
                        }
                    }
                }

                @Suppress("NAME_SHADOWING")
                val path = libraryLaunchPath ?: path

                _uiState.value = _uiState.value.copy(
                    isStarting = true,
                    statusMessage = "status_checking_bios"
                )

                val config = loadLaunchConfig()
                analyticsPerformanceProfile = config.performanceProfile
                currentAnalyticsAudioBackend = config.audioBackend
                val requestedRenderer = rendererOverride ?: config.renderer
                val fallbackRenderer = VulkanStartupGuard.resolveFallbackRenderer(
                    getApplication(),
                    requestedRenderer
                )
                val renderer = fallbackRenderer ?: requestedRenderer
                launchRenderer = renderer
                if (fallbackRenderer != null) {
                    _uiState.value = _uiState.value.copy(
                        renderer = renderer,
                        toastMessage = "vulkan_fallback_opengl"
                    )
                    viewModelScope.launch {
                        delay(6000.milliseconds)
                        if (_uiState.value.toastMessage == "vulkan_fallback_opengl") {
                            _uiState.value = _uiState.value.copy(toastMessage = null)
                        }
                    }
                }
                Log.i(
                    TAG,
                    "Launch config loaded bios=${config.biosPath} renderer=$renderer requested=$requestedRenderer fallback=${fallbackRenderer != null} override=${rendererOverride != null} eeJit=${config.enableEeRecompiler} iopJit=${config.enableIopRecompiler}"
                )
                val enableEeRecompiler = enableEeRecompilerOverride ?: config.enableEeRecompiler
                val enableIopRecompiler = enableIopRecompilerOverride ?: config.enableIopRecompiler
                val enableVu0Recompiler = enableVu0RecompilerOverride ?: config.enableVu0Recompiler
                val enableVu1Recompiler = enableVu1RecompilerOverride ?: config.enableVu1Recompiler
                val enableFastmem = enableFastmemOverride ?: config.enableFastmem
                val enableMtvu = enableMtvuOverride ?: config.mtvu
                val enableIopThread = enableIopThreadOverride ?: config.enableIopThread
                val enableVUAot = enableVUAotOverride ?: config.enableVUAot
                val enableGsBackThread = enableGsBackThreadOverride ?: config.enableGsBackThread

                if (!autotestMode) {
                    val resolvedBiosPath = DocumentPathResolver.prepareBiosDirectory(getApplication(), config.biosPath)
                        ?: config.biosPath?.let(DocumentPathResolver::resolveDirectoryPath)
                    val biosDirExists = !resolvedBiosPath.isNullOrBlank() && File(resolvedBiosPath).exists()
                    val biosLooksUsable = BiosValidator.hasUsableBiosFiles(getApplication(), config.biosPath)
                    if (!biosDirExists || !biosLooksUsable) {
                        AppAnalytics.logEmulationStartFailed(analyticsLaunchType, "bios_missing")
                        _uiState.value = _uiState.value.copy(
                            isStarting = false,
                            statusMessage = null,
                            toastMessage = "bios_missing"
                        )
                        delay(2500.milliseconds)
                        _uiState.value = _uiState.value.copy(toastMessage = null)
                        return@withLock
                    }
                }

                _uiState.value = _uiState.value.copy(
                    statusMessage = "status_applying_config"
                )
                delay(200.milliseconds)

                applyRuntimeConfigToNative(
                    config = config,
                    renderer = renderer,
                    enableEeRecompiler = enableEeRecompiler,
                    enableIopRecompiler = enableIopRecompiler,
                    enableVu0Recompiler = enableVu0Recompiler,
                    enableVu1Recompiler = enableVu1Recompiler,
                    enableFastmem = enableFastmem,
                    enableMtvu = enableMtvu,
                    enableIopThread = enableIopThread,
                    enableVUAot = enableVUAot,
                    enableGsBackThread = enableGsBackThread,
                    autotestMode = autotestMode || bootSmokeProbe,
                    vu0FamilyMaskOverride = vu0FamilyMaskOverride,
                    vu1FamilyMaskOverride = vu1FamilyMaskOverride
                )

                val frameGenerationManager = FrameGenerationManager(getApplication())
                val frameGenerationProfile = activePerGameKey()
                    ?.takeIf { !bootToBios && !autotestMode }
                    ?.let { gameKey -> withContext(Dispatchers.IO) { perGameSettingsRepository.get(gameKey) } }
                    ?.takeIf { profile ->
                        profile.providedKeys == null || "frameGenerationEnabled" in profile.providedKeys
                    }
                if (frameGenerationProfile != null) {
                    frameGenerationManager.applySettingsToNative(
                        FrameGenerationSettings(
                            enabled = frameGenerationProfile.frameGenerationEnabled,
                            multiplier = frameGenerationProfile.frameGenerationMultiplier,
                            performanceMode = frameGenerationProfile.frameGenerationPerformance,
                            flowScalePercent = frameGenerationProfile.frameGenerationFlowScale,
                            targetRefreshRate = frameGenerationProfile.frameGenerationTargetRate
                        )
                    )
                } else {
                    frameGenerationManager.applyToNative()
                }

                _uiState.value = _uiState.value.copy(
                    statusMessage = "status_loading_game"
                )
                delay(200.milliseconds)

                val launchPath = when {
                    bootToBios -> ""
                    path.isNullOrBlank() -> null
                    path.startsWith("content://") && DocumentPathResolver.getDisplayName(getApplication(), path)
                        .substringAfterLast('.', "").equals("elf", ignoreCase = true) ->
                            DocumentPathResolver.prepareElfLaunchPath(getApplication(), path)
                    else -> DocumentPathResolver.prepareGameLaunchPath(getApplication(), path)
                }

                if (!bootToBios && launchPath.isNullOrBlank()) {
                    AppAnalytics.logEmulationStartFailed(analyticsLaunchType, "path_unavailable")
                    _uiState.value = _uiState.value.copy(
                        isStarting = false,
                        statusMessage = null,
                        toastMessage = "launch_path_error"
                    )
                    delay(2500.milliseconds)
                    _uiState.value = _uiState.value.copy(toastMessage = null)
                    return@withLock
                }
                
                finalLaunchPath = launchPath
                Log.i(TAG, "Prepared launch path=$launchPath originalPath=$path bootBios=$bootToBios")
                // Vulkan prepares common pipelines on the render device itself.
                // Game launches never show a preparation dialog or create a second device.
                if (cancelPendingStart) {
                    _uiState.value = _uiState.value.copy(
                        isStarting = false,
                        statusMessage = null
                    )
                    return@withLock
                }
                // Button remaps follow the game: its own profile, or the global one.
                val _ = runCatching {
                    InputRemapRepository(getApplication())
                        .activateGame(if (bootToBios || autotestMode) null else activePerGameKey())
                }
                // Whether a per-game profile exists gates the light-gun context; the effective
                // gyro mode itself comes from the runtime snapshot applied below.
                var hasPerGameProfile = false
                if (bootToBios) {
                    currentGameTitle = "PlayStation 2 BIOS"
                    currentGamePath = null
                    currentPerGameKey = null
                    RetroAchievementsStateManager.setActiveGame(null)
                    currentGameSerial = ""
                    currentGameCoverArtPath = null
                    currentGameCrc = ""
                    currentGameSource = "bios_only"
                    shouldCountCurrentProfileSession = false
                    shouldTrackCurrentProfilePlayTime = false
                    _uiState.value = _uiState.value.copy(
                        currentGameTitle = currentGameTitle,
                        currentGameSubtitle = currentGameSubtitle(),
                        currentGameCoverArtPath = null,
                        gameSettingsProfileActive = false,
                        cheatsGameKey = null,
                        availableCheats = emptyList()
                    )
                } else if (autotestMode) {
                    val safePath = path.orEmpty()
                    currentGameTitle = File(safePath).nameWithoutExtension.ifBlank { "Autotest ELF" }
                    currentGameSerial = ""
                    currentGameCoverArtPath = null
                    currentGameCrc = ""
                    currentGameSource = "autotest_elf"
                    shouldCountCurrentProfileSession = false
                    shouldTrackCurrentProfilePlayTime = false
                    _uiState.value = _uiState.value.copy(
                        currentGameTitle = currentGameTitle,
                        currentGameSubtitle = currentGameSubtitle(),
                        currentGameCoverArtPath = null,
                        gameSettingsProfileActive = false,
                        cheatsGameKey = null,
                        availableCheats = emptyList()
                    )
                } else {
                    val safePath = path.orEmpty()
                    val existingProfile = withContext(Dispatchers.IO) {
                        activePerGameKey()?.let(perGameSettingsRepository::get)
                    }
                    hasPerGameProfile = existingProfile != null
                    refreshKeyboardMouseOverride()
                    currentInterfaceSettingsProfile = existingProfile?.interfaceSettings
                    currentTouchControlsLayoutProfile = existingProfile?.touchControlsLayout
                    currentCustomTouchControlsProfile = existingProfile?.customTouchControls
                    val detectedMetadata = EmulatorBridge.getGameMetadata(safePath)
                    val serialOverride = preferences.getGameSerialOverrideSync(safePath)
                    val metadata = if (serialOverride != null) {
                        detectedMetadata.copy(serial = serialOverride)
                    } else {
                        detectedMetadata
                    }
                    currentGameTitle = compatibilityRepository.findBySerial(metadata.serial)?.title
                        ?: EmulatorBridge.cleanGameDisplayTitle(metadata.title, safePath)
                    currentGameSerial = metadata.serial.orEmpty()
                    currentGameCoverArtPath = gameRepository.findCoverForGame(
                        path = safePath,
                        context = getApplication(),
                        serial = currentGameSerial.takeIf { it.isNotBlank() },
                        title = currentGameTitle
                    )
                    shouldTrackCurrentProfilePlayTime = !bootSmokeProbe
                    shouldCountCurrentProfileSession = shouldTrackCurrentProfilePlayTime
                    val sessionPath = currentGamePath ?: safePath
                    if (shouldTrackCurrentProfilePlayTime && sessionPath.isNotBlank()) {
                        playTimeSessionTracker.begin(
                            gamePath = sessionPath,
                            serial = currentGameSerial,
                            title = currentGameTitle,
                            coverArtPath = currentGameCoverArtPath
                        )
                    }
                    currentGameCrc = metadata.serialWithCrc.extractCrc().orEmpty()
                    currentGameSource = when {
                        safePath.startsWith("content://") -> "content_uri"
                        launchPath?.startsWith("/") == true -> "file"
                        else -> "unknown"
                    }
                    refreshCurrentGameCheats(metadata, config.enableCheats)
                    cheatsStamp.record(cheatRepository.configStamp(currentCheatLookupKeys()))
                    _uiState.value = _uiState.value.copy(
                        currentGameTitle = currentGameTitle,
                        currentGameSubtitle = currentGameSubtitle(),
                        currentGameCoverArtPath = currentGameCoverArtPath,
                        gameSettingsProfileActive = existingProfile != null
                    )
                    syncCurrentGameProfileMetadata()
                    if (!bootSmokeProbe) {
                        DiscordIntegration.setPlaying(
                            title = currentGameTitle,
                            serial = currentGameSerial.takeIf { it.isNotBlank() }
                        )
                    }
                }
                _uiState.value = _uiState.value.copy(
                    customTouchControls = currentCustomTouchControlsProfile
                        ?: preferences.customTouchControls.first()
                )
                updateCrashContext(
                    launchState = "starting",
                    launchPath = path
                )

                _uiState.value = _uiState.value.copy(
                    isRunning = true,
                    isStarting = false,
                    statusMessage = "status_starting_core"
                )
                refreshSaveStateMetadata()
                if (!autotestMode && !bootSmokeProbe && !bootToBios && !path.isNullOrBlank()) {
                    preferences.markGameLaunched(
                        path = path,
                        title = currentGameTitle.ifBlank {
                            DocumentPathResolver.getDisplayName(getApplication(), path).substringBeforeLast('.')
                        },
                        serial = currentGameSerial.takeIf { it.isNotBlank() }
                    )
                }

                val liveRuntime = loadLiveRuntimeSnapshot()
                val overlaySnapshot = preferences.overlayLayoutSnapshot.first()

                val runtimeState = _uiState.value
                    .copy(ps2GunProfileActive = isPerGameGunProfileActive(hasPerGameProfile, liveRuntime.gyroMode))
                    .withLiveRuntimeSnapshot(liveRuntime)
                val overlayState = runtimeState.withOverlayLayoutSnapshot(overlaySnapshot)
                _uiState.value = applyInterfaceSettings(currentTouchControlsLayoutProfile?.let { overlayState.withTouchControlsLayout(it) } ?: overlayState)
                syncNativePerformanceOverlayState(_uiState.value)
                syncGamepadRuntimeSettings(_uiState.value)
                if (_uiState.value.gameSettingsProfileActive) {
                    val state = _uiState.value
                    GamepadManager.applyPerGameOverrides(
                        bindingsByPad = state.gamepadBindingsByPad,
                        deadzone = state.gamepadStickDeadzone,
                        leftSensitivity = state.gamepadLeftStickSensitivity,
                        rightSensitivity = state.gamepadRightStickSensitivity,
                        leftNegativeDeadzone = state.gamepadLeftStickNegativeDeadzone,
                        rightNegativeDeadzone = state.gamepadRightStickNegativeDeadzone,
                        leftAntiDeadzone = state.gamepadLeftStickAntiDeadzone,
                        rightAntiDeadzone = state.gamepadRightStickAntiDeadzone,
                        leftStickCurve = state.gamepadLeftStickCurve,
                        rightStickCurve = state.gamepadRightStickCurve,
                        invertLeftStick = state.invertLeftStick,
                        invertRightStick = state.invertRightStick,
                        invertLeftStickHorizontal = state.invertLeftStickHorizontal,
                        invertRightStickHorizontal = state.invertRightStickHorizontal,
                        leftStickAsDpad = state.leftStickAsDpad
                    )
                }
                updateCrashContext(
                    launchState = "starting",
                    launchPath = path
                )
            }
            
            if (hasPendingStateLoad) {
                viewModelScope.launch(Dispatchers.IO) {
                    var vmReadyWaitFrames = 0
                    while (vmReadyWaitFrames < 60 && isActive) {
                        try {
                            if (EmulatorBridge.hasValidVm()) break
                        } catch (_: Exception) { }
                        delay(250.milliseconds)
                        vmReadyWaitFrames++
                    }
                    if (!isActive) return@launch

                    if (!EmulatorBridge.hasValidVm()) {
                        _uiState.value = _uiState.value.copy(
                            statusMessage = null,
                            toastMessage = "load_failed"
                        )
                        delay(2500.milliseconds)
                        if (_uiState.value.toastMessage == "load_failed") {
                            _uiState.value = _uiState.value.copy(toastMessage = null)
                        }
                        return@launch
                    }

                    delay(500.milliseconds)
                    val hardcoreBlocked = isRetroAchievementsHardcoreRestricted()
                    val loaded = if (hardcoreBlocked) {
                        false
                    } else {
                        EmulatorBridge.loadState(normalizedSlotToLoad)
                    }
                    AppAnalytics.logSaveStateAction(
                        action = "load",
                        automatic = false,
                        success = loaded
                    )
                    _uiState.value = _uiState.value.copy(
                        isRunning = true,
                        isPaused = false,
                        statusMessage = if (loaded) "status_running" else null,
                        toastMessage = when {
                            loaded -> null
                            hardcoreBlocked -> "hardcore_blocked"
                            else -> "load_failed"
                        }
                    )
                    refreshSaveStateMetadata()
                    delay(2000.milliseconds)
                    if (_uiState.value.statusMessage == "status_running") {
                        _uiState.value = _uiState.value.copy(statusMessage = null)
                    }
                    if (_uiState.value.toastMessage == "load_failed") {
                        delay(500.milliseconds)
                        if (_uiState.value.toastMessage == "load_failed") {
                            _uiState.value = _uiState.value.copy(toastMessage = null)
                        }
                    }
                    if (_uiState.value.toastMessage == "hardcore_blocked") {
                        delay(500.milliseconds)
                        if (_uiState.value.toastMessage == "hardcore_blocked") {
                            _uiState.value = _uiState.value.copy(toastMessage = null)
                        }
                    }
                }
            }

            val pathToLaunch = finalLaunchPath ?: return@launch
            
            if (cancelPendingStart) {
                _uiState.value = _uiState.value.copy(
                    isRunning = false,
                    isStarting = false,
                    statusMessage = null
                )
                return@launch
            }

            if (!hasPendingStateLoad) {
                viewModelScope.launch(Dispatchers.IO) {
                    var waitFrames = 0
                    while (waitFrames < 60 && isActive) {
                        if (EmulatorBridge.hasValidVm()) {
                            if (tryAutoLoadOnStart()) {
                                break
                            }
                            _uiState.value = _uiState.value.copy(statusMessage = "status_running")
                            delay(2000.milliseconds)
                            if (_uiState.value.statusMessage == "status_running") {
                                _uiState.value = _uiState.value.copy(statusMessage = null)
                            }
                            break
                        }
                        delay(250.milliseconds)
                        waitFrames++
                    }
                }
            }

            val started = try {
                EmulatorBridge.startEmulation(
                    pathToLaunch,
                    renderer = launchRenderer,
                    bootSmokeProbe = bootSmokeProbe,
                    allowBiosBoot = bootToBios
                )
            } catch (error: Exception) {
                Log.e(TAG, "EmulatorBridge.startEmulation failed", error)
                false
            }
            Log.i(TAG, "EmulatorBridge.startEmulation returned $started path=$pathToLaunch")
            val nativeBootError = if (started) {
                null
            } else {
                runCatching { NativeApp.getLastBootError() }.getOrNull()?.takeIf { it.isNotBlank() }
            }
            if (nativeBootError != null) {
                Log.e(TAG, "Native VM start failed: $nativeBootError")
                NativeApp.setCrashContextString("emu_launch_error", nativeBootError)
            }
            val analyticsState = _uiState.value
            if (started) {
                AppAnalytics.logEmulationStarted(
                    launchType = analyticsLaunchType,
                    renderer = analyticsState.renderer,
                    audioBackend = currentAnalyticsAudioBackend,
                    upscaleMultiplier = analyticsState.upscale,
                    performanceProfile = analyticsPerformanceProfile,
                    saveStateLoad = hasPendingStateLoad
                )
                if (!bootToBios && !bootSmokeProbe && !autotestMode) {
                    maybeShowActivePatchNotice()
                }
            } else {
                AppAnalytics.logEmulationStartFailed(analyticsLaunchType, "native_start")
            }
            if (BuildConfig.DEBUG && started && gsDumpFrames != null && gsDumpFrames > 0) {
                val delayMs = gsDumpDelayMs?.coerceAtLeast(0) ?: 0
                viewModelScope.launch(Dispatchers.IO) {
                    delay(delayMs.milliseconds)
                    if (EmulatorBridge.hasValidVm()) {
                        Log.i(TAG, "Queueing GS dump frames=$gsDumpFrames delayMs=$delayMs")
                        NativeApp.queueGsDump(gsDumpFrames)
                    }
                }
            }
            updateCrashContext(
                launchState = if (started) "running" else "launch_failed",
                launchPath = libraryLaunchPath ?: path
            )
            
            if (!started &&
                !_uiState.value.isPaused &&
                !cancelPendingStart &&
                !isShuttingDown
            ) {
                _uiState.value = _uiState.value.copy(
                    isRunning = false,
                    statusMessage = null,
                    toastMessage = nativeBootError?.let { "launch_error:$it" } ?: "launch_failed"
                )
                delay(2500.milliseconds)
                _uiState.value = _uiState.value.copy(toastMessage = null)
            }
        }
    }

    private var userPauseRequestInFlight = false

    /**
     * RetroAchievements Hardcore pause rate limit. Runs [onAllowed] when the USER may pause now
     * (rc_client_can_pause; always true in softcore), otherwise shows the "cannot pause yet" message.
     * Lifecycle pauses (app backgrounded, surface lost) must not go through here.
     */
    private fun requestUserPause(onAllowed: () -> Unit) {
        // Outside Hardcore rc_client_can_pause always allows it: pause in this frame instead of
        // hopping to a worker and back, which cost the menu at least one frame (plan F1). Either
        // flag being set takes the checked path, so a Hardcore session never skips the limit.
        val achievements = RetroAchievementsLiveStateManager.state.value
        if (!achievements.hardcoreActive && !achievements.hardcorePreference) {
            onAllowed()
            return
        }
        if (userPauseRequestInFlight) return
        userPauseRequestInFlight = true
        viewModelScope.launch {
            val framesRemaining = try {
                withContext(Dispatchers.Default) { EmulatorBridge.requestAchievementsPause() }
            } finally {
                userPauseRequestInFlight = false
            }
            if (framesRemaining > 0) {
                showPauseCooldownToast(RetroAchievementsHardcorePolicy.pauseCooldownSeconds(framesRemaining))
            } else {
                onAllowed()
            }
        }
    }

    private fun showPauseCooldownToast(seconds: Int) {
        val message = "pause_cooldown:$seconds"
        _uiState.value = _uiState.value.copy(toastMessage = message)
        viewModelScope.launch {
            delay(2000.milliseconds)
            if (_uiState.value.toastMessage == message) {
                _uiState.value = _uiState.value.copy(toastMessage = null)
            }
        }
    }

    fun togglePause() {
        val state = _uiState.value
        if (state.showMenu) {
            closeMenu()
            return
        }

        if (!state.isPaused) {
            requestUserPause { performTogglePause() }
        } else {
            performTogglePause()
        }
    }

    private fun performTogglePause() {
        val state = _uiState.value
        if (state.showMenu) return
        val isPaused = state.isPaused
        pausedForBackground = false
        _uiState.value = _uiState.value.copy(
            isPaused = !isPaused,
            showMenu = if (isPaused) false else _uiState.value.showMenu
        )
        DiscordIntegration.setPaused(!isPaused)
        updateCrashContext(launchState = if (!isPaused) "paused" else "running")
        synchronizePauseState()
    }

    fun toggleMenu() {
        val showMenu = !_uiState.value.showMenu
        if (showMenu && !_uiState.value.isPaused) {
            requestUserPause { if (!_uiState.value.showMenu) openMenu() }
        } else if (showMenu) {
            openMenu()
        } else {
            closeMenu()
        }
    }

    private fun openMenu() {
        val showMenu = !_uiState.value.showMenu
        if (showMenu) {
            // The menu state first, so the panel starts in this frame; the rest follows (plan F2).
            _uiState.value = _uiState.value.copy(showMenu = true, isPaused = true)
            UiTrace.menuVisible(true)
            pausedForBackground = false
            EmulatorBridge.resetKeyStatus()
            refreshSaveStateMetadata()
            preloadMenuBrowsers()
            DiscordIntegration.setPaused(true)
            updateCrashContext(launchState = "paused")
            synchronizePauseState()
        } else {
            closeMenu()
        }
    }

    fun swapDisc(uri: Uri) {
        viewModelScope.launch(Dispatchers.IO) {
            val context = getApplication<Application>()
            val displayName = DocumentPathResolver.getDisplayName(context, uri.toString())
            val readable = runCatching {
                context.contentResolver.openFileDescriptor(uri, "r")?.use { descriptor ->
                    descriptor.statSize != 0L
                } ?: false
            }.getOrDefault(false)

            if (!SetupValidator.isSupportedDiscImageName(displayName) || !readable) {
                _uiState.value = _uiState.value.copy(toastMessage = "disc_swap_invalid")
                delay(2500.milliseconds)
                if (_uiState.value.toastMessage == "disc_swap_invalid") {
                    _uiState.value = _uiState.value.copy(toastMessage = null)
                }
                return@launch
            }

            val _ = runCatching {
                context.contentResolver.takePersistableUriPermission(
                    uri,
                    Intent.FLAG_GRANT_READ_URI_PERMISSION
                )
            }

            _uiState.value = _uiState.value.copy(
                isActionInProgress = true,
                actionLabel = "swapping_disc"
            )
            val success = lifecycleMutex.withLock {
                if (isShuttingDown || !_uiState.value.isRunning) {
                    false
                } else {
                    EmulatorBridge.changeDisc(uri.toString())
                }
            }

            // VMManager restores the old image when opening the selected image fails.
            // Either way the tray cycle must continue, so close the menu and resume.
            withContext(Dispatchers.Main.immediate) {
                if (isShuttingDown || !_uiState.value.isRunning) return@withContext
                pausedForBackground = hostInBackground
                _uiState.update { it.copy(
                    isPaused = hostInBackground,
                    showMenu = false,
                    isActionInProgress = false,
                    actionLabel = null,
                    toastMessage = if (success) "disc_swap_success" else "disc_swap_failed"
                ) }
                DiscordIntegration.setPaused(hostInBackground)
                updateCrashContext(launchState = if (hostInBackground) "paused" else "running")
                synchronizePauseState()
            }
            delay(3000.milliseconds)
            val expectedToast = if (success) "disc_swap_success" else "disc_swap_failed"
            if (_uiState.value.toastMessage == expectedToast) {
                _uiState.value = _uiState.value.copy(toastMessage = null)
            }
        }
    }

    /**
     * Loads the menu's cheat, shader and driver lists when it opens, off the main thread (plan B4), so
     * their tabs show them at once instead of re-reading the disk on every tab switch. Each source is
     * re-read only when its files changed since its last load.
     */
    private fun preloadMenuBrowsers() {
        refreshAvailableCheatsIfChanged()
        refreshShaderBrowser()
        // Without driver support the folder does not exist: the stamp check is all that runs.
        refreshGpuDriverSources(loadCatalog = false, forceCatalog = false)
    }

    /** How long the menu's exit animation runs (Settings -> Game menu animation). */
    @Volatile
    private var menuExitMillis = GameMenuMotionSpec().exit.durationMs.toLong()
    private var resumeAfterMenuJob: Job? = null

    private fun closeMenu() {
        pausedForBackground = hostInBackground
        _uiState.value = _uiState.value.copy(showMenu = false, isPaused = hostInBackground)
        UiTrace.menuVisible(false)
        DiscordIntegration.setPaused(hostInBackground)
        updateCrashContext(launchState = if (hostInBackground) "paused" else "running")
        // The core starts again once the menu has slid away (plan F3): resuming it, rebinding the
        // surface and writing the profile inside the exit animation made the close stutter.
        // synchronizePauseState reads the state as it is then, so a menu opened again meanwhile
        // keeps the game paused.
        resumeAfterMenuJob?.cancel()
        resumeAfterMenuJob = viewModelScope.launch {
            delay(menuExitMillis.milliseconds)
            synchronizePauseState()
            flushProfileWrites()
        }
    }

    private fun synchronizePauseState() {
        // Enter on Main before dispatching native work. Independent IO launches can reach the
        // bridge in the reverse order, leaving an old pause behind a newer menu close/resume.
        viewModelScope.launch(Dispatchers.Main.immediate) {
            lifecycleMutex.withLock {
                val state = _uiState.value
                if (!state.isRunning || state.isStarting || isShuttingDown) return@withLock
                if (hostInBackground || state.isPaused || state.showMenu) EmulatorBridge.pause() else EmulatorBridge.resume()
            }
        }
    }

    fun toggleControlsVisibility() {
        mutateInterfaceSettings(persistGlobal = { state -> preferences.setOverlayShow(state.controlsVisible) }) {
            it.copy(controlsVisible = !it.controlsVisible)
        }
    }

    override fun resetCurrentGameSettingsProfile() {
        viewModelScope.launch {
            resetCurrentGameProfile()
        }
    }

    override fun setOverlayScale(value: Int) {
        mutateInterfaceSettings(persistGlobal = { preferences.setOverlayScale(value) }) {
            it.copy(overlayScale = value.coerceIn(50, 150))
        }
    }

    override fun setOverlayOpacity(value: Int) {
        mutateInterfaceSettings(persistGlobal = { preferences.setOverlayOpacity(value) }) {
            it.copy(overlayOpacity = value.coerceIn(AppPreferences.OVERLAY_OPACITY_MIN, AppPreferences.OVERLAY_OPACITY_MAX))
        }
    }

    override fun setHideOverlayOnGamepad(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setHideOverlayOnGamepad(enabled) }) {
            it.copy(hideOverlayOnGamepad = enabled)
        }
    }

    override fun setFastControlResponse(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setFastControlResponse(enabled) }) {
            it.copy(fastControlResponse = enabled)
        }
    }

    override fun setCompactControls(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setCompactControls(enabled) }) {
            it.copy(compactControls = enabled)
        }
    }

    override fun setKeepScreenOn(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setKeepScreenOn(enabled) }) {
            it.copy(keepScreenOn = enabled)
        }
    }

    override fun setStickScale(value: Int) {
        viewModelScope.launch {
            val scaledValue = value.coerceIn(
                AppPreferences.OVERLAY_CONTROL_SCALE_MIN,
                AppPreferences.OVERLAY_CONTROL_SCALE_MAX
            )
            persistTouchControlsLayout { current ->
                val updatedLayouts = current.controlLayouts.toMutableMap()
                listOf("left_stick", "right_stick").forEach { id ->
                    val existing = updatedLayouts[id]
                    if (existing != null) {
                        updatedLayouts[id] = existing.copy(scale = scaledValue)
                    }
                }
                current.copy(
                    stickScale = scaledValue,
                    controlLayouts = updatedLayouts
                )
            }
        }
    }

    override fun setLeftStickSensitivity(value: Int) {
        val normalized = value.coerceIn(50, 200)
        mutateInterfaceSettings(persistGlobal = { preferences.setLeftStickSensitivity(normalized) }) {
            it.copy(leftStickSensitivity = normalized)
        }
    }

    override fun setRightStickSensitivity(value: Int) {
        val normalized = value.coerceIn(50, 200)
        mutateInterfaceSettings(persistGlobal = { preferences.setRightStickSensitivity(normalized) }) {
            it.copy(rightStickSensitivity = normalized)
        }
    }

    override fun setInvertLeftStick(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setInvertLeftStick(enabled) }) {
            it.copy(invertLeftStick = enabled)
        }
    }

    override fun setInvertRightStick(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setInvertRightStick(enabled) }) {
            it.copy(invertRightStick = enabled)
        }
    }

    override fun setInvertLeftStickHorizontal(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setInvertLeftStickHorizontal(enabled) }) {
            it.copy(invertLeftStickHorizontal = enabled)
        }
    }

    override fun setLeftStickAsDpad(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setLeftStickAsDpad(enabled) }) {
            it.copy(leftStickAsDpad = enabled)
        }
    }

    override fun setInvertRightStickHorizontal(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setInvertRightStickHorizontal(enabled) }) {
            it.copy(invertRightStickHorizontal = enabled)
        }
    }

    override fun setGamepadStickDeadzone(value: Int) {
        val normalized = value.coerceIn(0, 35)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadStickDeadzone(normalized) }
        ) { it.copy(gamepadStickDeadzone = normalized) }
    }

    override fun setGamepadLeftStickSensitivity(value: Int) {
        val normalized = value.coerceIn(50, 200)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadLeftStickSensitivity(normalized) }
        ) { it.copy(gamepadLeftStickSensitivity = normalized) }
    }

    override fun setGamepadRightStickSensitivity(value: Int) {
        val normalized = value.coerceIn(50, 200)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadRightStickSensitivity(normalized) }
        ) { it.copy(gamepadRightStickSensitivity = normalized) }
    }

    override fun setGamepadLeftStickNegativeDeadzone(value: Int) {
        val normalized = value.coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadLeftStickNegativeDeadzone(normalized) }
        ) { it.copy(gamepadLeftStickNegativeDeadzone = normalized) }
    }

    override fun setGamepadRightStickNegativeDeadzone(value: Int) {
        val normalized = value.coerceIn(0, AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadRightStickNegativeDeadzone(normalized) }
        ) { it.copy(gamepadRightStickNegativeDeadzone = normalized) }
    }

    override fun setGamepadLeftStickAntiDeadzone(value: Int) {
        val normalized = value.coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadLeftStickAntiDeadzone(normalized) }
        ) { it.copy(gamepadLeftStickAntiDeadzone = normalized) }
    }

    override fun setGamepadRightStickAntiDeadzone(value: Int) {
        val normalized = value.coerceIn(0, AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadRightStickAntiDeadzone(normalized) }
        ) { it.copy(gamepadRightStickAntiDeadzone = normalized) }
    }

    override fun setGamepadLeftStickCurve(value: Int) {
        val normalized = value.coerceIn(
            AppPreferences.GAMEPAD_STICK_CURVE_MIN,
            AppPreferences.GAMEPAD_STICK_CURVE_MAX
        )
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadLeftStickCurve(normalized) }
        ) { it.copy(gamepadLeftStickCurve = normalized) }
    }

    override fun setGamepadRightStickCurve(value: Int) {
        val normalized = value.coerceIn(
            AppPreferences.GAMEPAD_STICK_CURVE_MIN,
            AppPreferences.GAMEPAD_STICK_CURVE_MAX
        )
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadRightStickCurve(normalized) }
        ) { it.copy(gamepadRightStickCurve = normalized) }
    }

    override fun setGamepadRightStickUpToR2(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadRightStickUpToR2(enabled) },
            apply = { state -> syncGamepadRightStickTriggerMapping(state) }
        ) { it.copy(gamepadRightStickUpToR2 = enabled) }
    }

    override fun setGamepadRightStickDownToL2(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setGamepadRightStickDownToL2(enabled) },
            apply = { state -> syncGamepadRightStickTriggerMapping(state) }
        ) { it.copy(gamepadRightStickDownToL2 = enabled) }
    }

    override fun setTouchscreenRightStick(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setTouchscreenRightStick(enabled) }
        ) { it.copy(touchscreenRightStick = enabled) }
    }

    override fun setTouchscreenRightStickSensitivity(value: Int) {
        val normalized = value.coerceIn(
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        )
        mutateRuntimeSettings(
            persistGlobal = { preferences.setTouchscreenRightStickSensitivity(normalized) }
        ) { it.copy(touchscreenRightStickSensitivity = normalized) }
    }

    override fun setTouchscreenLeftStick(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setTouchscreenLeftStick(enabled) }
        ) { it.copy(touchscreenLeftStick = enabled) }
    }

    override fun setTouchscreenLeftStickSensitivity(value: Int) {
        val normalized = value.coerceIn(
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN,
            AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX
        )
        mutateRuntimeSettings(
            persistGlobal = { preferences.setTouchscreenLeftStickSensitivity(normalized) }
        ) { it.copy(touchscreenLeftStickSensitivity = normalized) }
    }

    fun setGamepadBindingsByPad(bindingsByPad: Map<Int, Map<String, Int>>) {
        viewModelScope.launch {
            val saved = perGameSettingsRepository.transaction {
                val gameKey = activePerGameKey() ?: return@transaction false
                val existingProfile = perGameSettingsRepository.get(gameKey)
                    ?: return@transaction false
                perGameSettingsRepository.save(existingProfile.withGamepadBindingsByPad(bindingsByPad))
                true
            }
            if (saved) {
                _uiState.update { it.copy(gamepadBindingsByPad = bindingsByPad) }
            } else {
                saveRuntimeProfileNow { it.copy(gamepadBindingsByPad = bindingsByPad) }
            }
            GamepadManager.applyPerGameOverrides(
                bindingsByPad = bindingsByPad,
                deadzone = null,
                leftSensitivity = null,
                rightSensitivity = null
            )
        }
    }

    override fun setStickToggleTarget(value: Int) {
        val target = AppPreferences.normalizeStickToggleTarget(value)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setStickToggleTarget(target) }
        ) { it.copy(stickToggleTarget = target) }
    }

    fun toggleSelectedStick() {
        viewModelScope.launch {
            persistTouchControlsLayout { state ->
                state.withTouchControlsLayout(
                    state.toTouchControlsLayoutProfile().toggleStick(state.stickToggleTarget)
                )
            }
        }
    }

    fun updateTouchControlOffset(controlId: String, offset: Pair<Float, Float>) {
        updateTouchControlLayouts(listOf(controlId)) { _, layout -> layout.copy(offset = offset) }
    }

    fun updateTouchControlOffsets(offsets: Map<String, Pair<Float, Float>>) {
        if (offsets.isEmpty()) return
        updateTouchControlLayouts(offsets.keys) { controlId, layout ->
            layout.copy(offset = offsets.getValue(controlId))
        }
    }

    fun updateTouchControlScale(controlId: String, scale: Int) {
        updateTouchControlLayouts(listOf(controlId)) { _, layout ->
            layout.copy(
                scale = scale.coerceIn(
                    AppPreferences.OVERLAY_CONTROL_SCALE_MIN,
                    AppPreferences.OVERLAY_CONTROL_SCALE_MAX
                )
            )
        }
    }

    fun updateTouchControlWidthScale(controlId: String, widthScale: Int) {
        updateTouchControlLayouts(listOf(controlId)) { _, layout ->
            layout.copy(widthScale = widthScale.coerceIn(100, 240))
        }
    }

    fun updateTouchControlOpacity(controlId: String, opacity: Int) {
        updateTouchControlLayouts(listOf(controlId)) { _, layout ->
            layout.copy(
                opacity = opacity.coerceIn(
                    AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
                    AppPreferences.OVERLAY_CONTROL_OPACITY_MAX
                )
            )
        }
    }

    fun updateTouchControlSecondaryAction(controlId: String, secondaryActionId: String?) {
        updateTouchControlLayouts(listOf(controlId)) { _, layout ->
            layout.copy(
                secondaryActionId = secondaryActionId
                    ?.takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
            )
        }
    }

    fun setTouchControlVisible(controlId: String, visible: Boolean) {
        updateTouchControlLayouts(listOf(controlId)) { _, layout -> layout.copy(visible = visible) }
    }

    fun setTouchStickSurfaceMode(controlId: String, enabled: Boolean) {
        if (controlId != "left_stick" && controlId != "right_stick") return
        updateTouchControlLayouts(listOf(controlId)) { _, layout -> layout.copy(surfaceOnly = enabled) }
    }

    /**
     * Applies [transform] to the stored layouts of [controlIds] and persists the result.
     *
     * The transform runs inside [PerGameSettingsRepository.transaction], so the snapshot
     * it edits and the file it writes form one ordered read-modify-write. Without that a
     * slider tick could write a snapshot taken before a newer edit and discard it.
     */
    private fun updateTouchControlLayouts(
        controlIds: Collection<String>,
        transform: (controlId: String, layout: OverlayControlLayout) -> OverlayControlLayout
    ) {
        viewModelScope.launch {
            persistTouchControlsLayout { state ->
                val layouts = state.controlLayouts.toMutableMap()
                val defaults = AppPreferences.defaultOverlayControlLayouts(state.stickScale)
                controlIds.forEach { controlId ->
                    val current = layouts[controlId] ?: defaults[controlId] ?: OverlayControlLayout()
                    layouts[controlId] = transform(controlId, current)
                }
                state.copy(controlLayouts = layouts)
            }
        }
    }

    /** Replaces the whole layout of the current scope (editor undo/redo and saved layouts). */
    fun restoreTouchControlsLayout(layouts: Map<String, OverlayControlLayout>, library: CustomTouchControlLibrary) {
        viewModelScope.launch {
            persistTouchControlsLayout { state -> state.copy(controlLayouts = layouts) }
            val sanitized = library.sanitized()
            if (sanitized != _uiState.value.customTouchControls) setCustomTouchControls(sanitized)
        }
    }

    fun resetTouchControlsLayout() {
        viewModelScope.launch {
            resetTouchControlsLayoutForCurrentScope()
        }
    }

    fun setCustomTouchControls(library: CustomTouchControlLibrary) {
        viewModelScope.launch {
            val sanitized = library.sanitized()
            val gameKey = activePerGameKey()
            if (gameKey != null) {
                perGameSettingsRepository.transaction {
                    val existing = perGameSettingsRepository.get(gameKey)
                    perGameSettingsRepository.save(
                        existing.withCustomTouchControls(
                            gameKey = gameKey,
                            gameTitle = resolvePerGameTitle(_uiState.value),
                            gameSerial = currentGameSerial.takeIf { it.isNotBlank() },
                            library = sanitized
                        )
                    )
                }
                currentCustomTouchControlsProfile = sanitized
                _uiState.value = _uiState.value.copy(
                    customTouchControls = sanitized,
                    gameSettingsProfileActive = true
                )
            } else {
                currentCustomTouchControlsProfile = null
                preferences.setCustomTouchControls(sanitized)
                _uiState.value = _uiState.value.copy(customTouchControls = sanitized)
            }
        }
    }

    override fun toggleFpsVisibility() {
        mutateRuntimeSettings(
            persistGlobal = { state -> preferences.setShowFps(state.showFps) }
        ) { it.copy(showFps = !it.showFps) }
    }

    override fun setFpsOverlayMode(mode: Int) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setFpsOverlayMode(mode) }
        ) { it.copy(fpsOverlayMode = mode) }
    }

    override fun setFpsOverlayCorner(corner: Int) {
        mutateInterfaceSettings(persistGlobal = { preferences.setFpsOverlayCorner(corner) }) {
            it.copy(fpsOverlayCorner = corner)
        }
    }

    override fun setRenderer(renderer: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setRenderer(renderer)
            },
            apply = { EmulatorBridge.setRenderer(renderer) }
        ) { markPerformancePresetCustom(it).copy(renderer = renderer) }
    }

    override fun setFrameGeneration(settings: FrameGenerationSettings) {
        viewModelScope.launch {
            val setup = frameGenerationManager.snapshot()
            val normalized = settings.copy(
                enabled = settings.enabled && setup.isReady,
                multiplier = settings.multiplier.coerceIn(2, 4),
                flowScalePercent = FrameGenerationManager.normalizeFlowScale(settings.flowScalePercent),
                targetRefreshRate = settings.targetRefreshRate.coerceIn(0, 240)
            )
            val hasPerGameProfile = activePerGameKey() != null
            mutateRuntimeSettings(
                persistGlobal = { frameGenerationManager.updateSettings(normalized) },
                apply = {
                    if (hasPerGameProfile) {
                        frameGenerationManager.applySettingsToNative(normalized, setup)
                    }
                }
            ) {
                it.copy(
                    frameGenerationReady = setup.isConfigured,
                    frameGenerationEnabled = normalized.enabled,
                    frameGenerationMultiplier = normalized.multiplier,
                    frameGenerationPerformance = normalized.performanceMode,
                    frameGenerationFlowScale = normalized.flowScalePercent,
                    frameGenerationTargetRate = normalized.targetRefreshRate
                )
            }
        }
    }

    override fun setUpscale(upscale: Float) {
        val normalizedUpscale = normalizeUpscale(upscale)
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setUpscaleMultiplier(normalizedUpscale)
            },
            apply = { EmulatorBridge.setUpscaleMultiplier(normalizedUpscale) }
        ) { markPerformancePresetCustom(it).copy(upscale = normalizedUpscale) }
    }

    override fun setAspectRatio(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setAspectRatio(value) },
            apply = { EmulatorBridge.setAspectRatio(value) }
        ) { it.copy(aspectRatio = value) }
    }

    override fun setMtvu(enabled: Boolean) {
        viewModelScope.launch {
            val effectiveEnabled = enabled && preferences.enableVu1Recompiler.first()
            mutateRuntimeSettings(
                persistGlobal = {
                    preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                    preferences.setEnableMtvu(effectiveEnabled)
                },
                apply = { EmulatorBridge.setSetting("EmuCore/Speedhacks", "vuThread", "bool", effectiveEnabled.toString()) }
            ) { markPerformancePresetCustom(it).copy(enableMtvu = effectiveEnabled) }
        }
    }

    override fun setIopThread(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableIopThread(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/Speedhacks", "iopThread", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(enableIopThread = enabled) }
    }

    override fun setVUAot(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableVUAot(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/CPU/Recompiler", "EnableVUAot", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(enableVUAot = enabled) }
    }

    override fun setGsBackThread(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableGsBackThread(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "GSBackThreadMode", "int", if (enabled) "1" else "0") }
        ) { markPerformancePresetCustom(it).copy(enableGsBackThread = enabled) }
    }

    override fun setLocalMultiplayerMode(value: Int) {
        val normalized = value.coerceIn(
            AppPreferences.LOCAL_MULTIPLAYER_OFF,
            AppPreferences.LOCAL_MULTIPLAYER_HORIZONTAL_CROP_SWAPPED
        )
        mutateRuntimeSettings(
            persistGlobal = { preferences.setLocalMultiplayerMode(normalized) },
            apply = { EmulatorBridge.setLocalMultiplayerMode(normalized) }
        ) { it.copy(localMultiplayerMode = normalized) }
    }

    override fun setDisplayCrop(value: DisplayCrop) {
        val crop = value.sanitized()
        mutateRuntimeSettings(
            persistGlobal = { preferences.setDisplayCrop(crop) },
            apply = { EmulatorBridge.setDisplayCrop(crop) }
        ) { it.copy(displayCrop = crop) }
    }

    override fun setFpsOverlayScale(scale: Int) {
        mutateInterfaceSettings(persistGlobal = { preferences.setFpsOverlayScale(scale) }) {
            it.copy(fpsOverlayScale = scale)
        }
    }

    override fun setFpsOverlayMetrics(metrics: Int) {
        mutateInterfaceSettings(persistGlobal = { preferences.setFpsOverlayMetrics(metrics) }) {
            it.copy(fpsOverlayMetrics = metrics)
        }
    }

    override fun setThreadPinning(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableThreadPinning(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore", "EnableThreadPinning", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(enableThreadPinning = enabled) }
    }

    override fun setFastCdvd(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableFastCdvd(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/Speedhacks", "fastCDVD", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(enableFastCdvd = enabled) }
    }

    override fun setEnableCheats(enabled: Boolean) {
        if (enabled && isRetroAchievementsHardcoreRestricted()) {
            mutateRuntimeSettings(
                persistGlobal = { preferences.setEnableCheats(false) },
                apply = {
                    EmulatorBridge.setSetting("EmuCore", "EnableCheats", "bool", "false")
                    EmulatorBridge.reloadPatches()
                }
            ) { it.copy(enableCheats = false) }
            showHardcoreBlockedToast()
            return
        }

        mutateRuntimeSettings(
            persistGlobal = { preferences.setEnableCheats(enabled) },
            apply = { EmulatorBridge.setSetting("EmuCore", "EnableCheats", "bool", enabled.toString()) }
        ) { it.copy(enableCheats = enabled) }
        if (enabled) {
            // After the core has cheats on: the refresh reloads the patches.
            settingsWork.post { refreshAvailableCheats() }
        }
    }

    override fun setCheatEnabled(blockId: String, enabled: Boolean) {
        // A single switch always leaves cheats on, also when it turns its cheat off (as before).
        setCheatBlocksEnabled(setOf(blockId), enabled, turnCheatsOn = true)
    }

    /** Enables or disables every cheat in a group (category) at once. */
    override fun setCheatGroupEnabled(blockIds: Collection<String>, enabled: Boolean) {
        if (blockIds.isEmpty()) return
        setCheatBlocksEnabled(blockIds.toSet(), enabled, turnCheatsOn = enabled)
    }

    override fun setAllCheatsEnabled(enabled: Boolean) {
        setCheatBlocksEnabled(_uiState.value.availableCheats.mapTo(HashSet()) { it.id }, enabled, turnCheatsOn = enabled)
    }

    /**
     * Cheat switches: on screen at once, then the cheat files, then the core, in click order on
     * [settingsWork]. Only [blockIds] are written, so toggles made in the cheat manager (which
     * shares the same state file) are preserved. [turnCheatsOn] also switches cheats on.
     */
    private fun setCheatBlocksEnabled(blockIds: Set<String>, enabled: Boolean, turnCheatsOn: Boolean) {
        if (enabled && isRetroAchievementsHardcoreRestricted()) {
            settingsWork.post {
                val _ = runCatching { EmulatorBridge.setSetting("EmuCore", "EnableCheats", "bool", "false") }
                val _ = runCatching { EmulatorBridge.reloadPatches() }
            }
            showHardcoreBlockedToast()
            return
        }
        val gameKey = _uiState.value.cheatsGameKey ?: return
        if (blockIds.isEmpty()) return
        fun EmulationUiState.withBlocks() = copy(
            availableCheats = availableCheats.map { block ->
                if (block.id in blockIds) block.copy(enabled = enabled) else block
            }
        )
        val writeCheatFiles: suspend () -> Unit = {
            withContext(Dispatchers.IO) {
                cheatRepository.setBlocksEnabled(gameKey, blockIds, enabled)
                syncCheatsForCurrentGame(gameKey)
            }
        }
        if (turnCheatsOn) {
            mutateRuntimeSettings(
                persistGlobal = { preferences.setEnableCheats(true) },
                apply = {
                    writeCheatFiles()
                    EmulatorBridge.setSetting("EmuCore", "EnableCheats", "bool", "true")
                    EmulatorBridge.reloadPatches()
                }
            ) { it.withBlocks().copy(enableCheats = true) }
        } else {
            // Which cheats are on lives in the cheat files, not in the game profile.
            _uiState.update { it.withBlocks() }
            settingsWork.post {
                writeCheatFiles()
                EmulatorBridge.reloadPatches()
            }
        }
    }

    /**
     * Loads (or reuses) the online cheat catalog and selects the packs that match
     * the running game. Called when the Cheats tab is opened; [forceRefresh]
     * bypasses a previous result for the same game.
     */
    override fun loadCheatPacks(forceRefresh: Boolean) {
        val serial = currentGameSerial.trim()
        val crc = currentGameCrc.trim().uppercase(Locale.US)
        val title = currentGameTitle.trim().takeIf {
            it.isNotEmpty() && !it.equals("PlayStation 2 BIOS", ignoreCase = true)
        }
        val identityKey = "$serial|$crc|${title.orEmpty()}"
        val snapshot = _cheatPackBrowser.value
        if (cheatPackCatalogJob?.isActive == true || cheatPackInstallJob?.isActive == true) return
        val alreadyLoaded = snapshot.identityKey == identityKey &&
            (snapshot.phase == CheatPackBrowserPhase.Content || snapshot.phase == CheatPackBrowserPhase.Empty)
        if (!forceRefresh && alreadyLoaded) return
        if (serial.isEmpty() && crc.isEmpty() && title == null) {
            _cheatPackBrowser.value = CheatPackBrowserState(
                phase = CheatPackBrowserPhase.Empty,
                identityKey = identityKey
            )
            return
        }
        _cheatPackBrowser.value = snapshot.beginCatalogLoad(identityKey, serial, crc)
        val gameKey = resolveCheatPackGameKey(serial, crc)
        cheatPackCatalogJob = viewModelScope.launch(Dispatchers.IO) {
            // "Installed" badges must survive a game/app restart, so read the
            // packs recorded on disk instead of relying on session memory.
            val persistedInstalledIds = gameKey
                ?.let { key ->
                    runCatching { cheatRepository.getInstalledCheatPackIds(key) }
                        .getOrDefault(emptySet())
                }
                .orEmpty()
            val remote = runCatching {
                remoteContentCatalogRepository.loadCheatCatalog(forceRefresh)
            }.getOrNull()
            val entries = remote?.entries.orEmpty()
            val selection = if (entries.isEmpty()) {
                null
            } else {
                runCatching {
                    selectInGameCheatPacks(
                        entries = entries,
                        serial = serial,
                        crc = crc,
                        gameTitle = title.orEmpty()
                    )
                }.getOrNull()
            }
            _cheatPackBrowser.update { current ->
                if (current.identityKey != identityKey) {
                    current
                } else {
                    current.applyCatalogSelection(selection).copy(
                        installedPackIds = current.installedPackIds + persistedInstalledIds
                    )
                }
            }
        }
    }

    /**
     * Downloads and installs a catalog pack for the running game. Existing user
     * cheats are merged, enabled blocks are preserved, and only the newly added
     * blocks start disabled, exactly like the cheat manager.
     */
    override fun installCheatPack(pack: RemoteCheatPack) {
        if (cheatPackInstallJob?.isActive == true) return
        val serial = currentGameSerial.trim()
        val crc = currentGameCrc.trim().uppercase(Locale.US)
        val gameKey = resolveCheatPackGameKey(serial, crc)
        if (gameKey == null) {
            _cheatPackBrowser.update { it.failPackInstall(pack.id) }
            return
        }
        _cheatPackBrowser.update { it.startPackInstall(pack.id) }
        cheatPackInstallJob = viewModelScope.launch(Dispatchers.IO) {
            val installedBlocks = runCatching {
                val contents = remoteContentCatalogRepository.downloadCheatText(pack)
                cheatRepository.importCheatFile(
                    gameKey = gameKey,
                    contents = contents,
                    enableAllByDefault = false,
                    mergeWithExisting = true,
                    installedPack = InstalledCheatPack(
                        id = pack.id,
                        title = pack.title,
                        crc = pack.crc,
                        blockCount = pack.blockCount
                    )
                )
            }.getOrDefault(0)
            if (installedBlocks <= 0) {
                _cheatPackBrowser.update { it.failPackInstall(pack.id) }
                return@launch
            }
            finishCheatPackInstall(packId = pack.id)
        }
    }

    /**
     * Installs a user-selected PNACH file for the running game. Mirrors the cheat
     * manager: the file replaces the current one for this game and the newly
     * imported blocks start disabled.
     */
    override fun importCheatPackText(contents: String, fallbackName: String?) {
        if (cheatPackInstallJob?.isActive == true) return
        val gameKey = resolveCheatPackGameKey(
            serial = currentGameSerial,
            crc = currentGameCrc,
            fallbackName = fallbackName
        ) ?: "cheat_${System.currentTimeMillis()}"
        _cheatPackBrowser.update { it.startImport() }
        cheatPackInstallJob = viewModelScope.launch(Dispatchers.IO) {
            val importedBlocks = if (contents.isBlank()) {
                0
            } else {
                runCatching {
                    cheatRepository.importCheatFile(
                        gameKey = gameKey,
                        contents = contents,
                        enableAllByDefault = false
                    )
                }.getOrDefault(0)
            }
            if (importedBlocks <= 0) {
                _cheatPackBrowser.update { it.failImport() }
                return@launch
            }
            finishCheatPackInstall(packId = null)
        }
    }

    private suspend fun finishCheatPackInstall(packId: String?) = withContext(Dispatchers.Main.immediate) {
        _cheatPackBrowser.update { it.finishInstall(packId) }
        if (isRetroAchievementsHardcoreRestricted()) {
            // Installing is safe in hardcore mode, but cheats must not be enabled.
            refreshAvailableCheats()
            showHardcoreBlockedToast()
            return@withContext
        }
        mutateRuntimeSettings(
            persistGlobal = { preferences.setEnableCheats(true) },
            apply = { EmulatorBridge.setSetting("EmuCore", "EnableCheats", "bool", "true") }
        ) { it.copy(enableCheats = true) }
        // After the core has cheats on: the refresh reloads the patches.
        settingsWork.post { refreshAvailableCheats() }
    }

    /**
     * Loads the preset catalog and re-resolves the effective shader selection.
     * Called when the in-game Shaders tab is opened so a shader changed in the
     * game manager (or the app-wide setting) is shown immediately.
     */
    override fun refreshShaderBrowser() {
        if (shaderBrowserJob?.isActive == true || shaderPackInstallJob?.isActive == true) return
        val generation = ++shaderBrowserRefreshGeneration
        shaderBrowserJob = viewModelScope.launch(Dispatchers.IO) {
            // The preset list is scanned again only when the shader folder changed (plan B4); the
            // selection is cheap and can change outside the menu, so it is always re-read.
            val stamp = directoryStamp(retroArchShaderRepository.root)
            if (shaderStamp.isCurrent(stamp)) {
                refreshShaderBrowserSelection()
                return@launch
            }
            _shaderBrowser.update { it.copy(loading = true, message = null) }
            val selection = loadShaderSelection()
            val presets = runCatching { retroArchShaderRepository.listPresets() }.getOrDefault(emptyList())
            val installed = runCatching { retroArchShaderRepository.hasInstalledPack() }.getOrDefault(false)
            _shaderBrowser.update { current ->
                if (current.busy || generation != shaderBrowserRefreshGeneration) {
                    // A pack install started while the scan was running; do not
                    // replace its progress with the pre-install catalog.
                    current.copy(loading = false, selection = selection)
                } else {
                    current.copy(
                        loading = false,
                        presets = presets,
                        installed = installed,
                        selection = selection
                    )
                }
            }
            if (generation == shaderBrowserRefreshGeneration) shaderStamp.record(stamp)
        }
    }

    private suspend fun refreshShaderBrowserSelection() {
        val selection = loadShaderSelection()
        _shaderBrowser.update { it.copy(selection = selection) }
    }

    private suspend fun loadShaderSelection(): ShaderChainSelection {
        val settings = preferences.settingsSnapshot.first()
        val profile = withContext(Dispatchers.IO) {
            activePerGameKey()?.let(perGameSettingsRepository::get)
        }
        return resolveShaderChainSelection(
            globalEnabled = settings.shaderChainEnabled,
            globalPreset = settings.shaderChainPreset,
            profile = profile
        )
    }

    /** Downloads the official RetroArch Slang shader pack from inside the game. */
    override fun downloadOfficialShaderPack() {
        if (shaderPackInstallJob?.isActive == true || _shaderBrowser.value.busy) return
        ++shaderBrowserRefreshGeneration
        _shaderBrowser.update {
            it.copy(
                busy = true,
                progress = ShaderPackInstallProgress(ShaderPackInstallStage.DOWNLOADING),
                message = null
            )
        }
        shaderPackInstallJob = viewModelScope.launch(Dispatchers.IO) {
            val step = PercentStep()
            val result = runCatching {
                retroArchShaderRepository.downloadOfficialPack { progress ->
                    // One redraw per whole percent or stage, not per buffer (plan B7).
                    if (step.advanced(progress.fraction, progress.stage.ordinal)) {
                        _shaderBrowser.update { it.copy(progress = progress) }
                    }
                }
            }
            finishShaderPackInstall(succeeded = result.isSuccess)
        }
    }

    /** Imports a user-provided shader-pack archive while the game is running. */
    override fun importShaderPack(uri: Uri) {
        if (shaderPackInstallJob?.isActive == true || _shaderBrowser.value.busy) return
        ++shaderBrowserRefreshGeneration
        _shaderBrowser.update {
            it.copy(
                busy = true,
                progress = ShaderPackInstallProgress(ShaderPackInstallStage.INSTALLING),
                message = null
            )
        }
        shaderPackInstallJob = viewModelScope.launch(Dispatchers.IO) {
            val result = runCatching { retroArchShaderRepository.importArchive(uri) }
            finishShaderPackInstall(succeeded = result.isSuccess)
        }
    }

    private suspend fun finishShaderPackInstall(succeeded: Boolean) {
        val presets = runCatching { retroArchShaderRepository.listPresets() }.getOrDefault(emptyList())
        val installed = runCatching { retroArchShaderRepository.hasInstalledPack() }.getOrDefault(false)
        val selection = loadShaderSelection()
        _shaderBrowser.update {
            it.copy(
                busy = false,
                loading = false,
                progress = null,
                presets = presets,
                installed = installed,
                selection = selection,
                message = if (succeeded) ShaderPackMessage.Installed else ShaderPackMessage.Failed
            )
        }
    }

    /**
     * Selects a preset for the running game. The write always goes to the
     * per-game profile; the app-wide shader preference stays untouched.
     */
    override fun selectShaderPreset(path: String) {
        val preset = path.trim()
        applyShaderChainUpdate(
            if (preset.isEmpty()) {
                ShaderChainUpdate.GameDisabled
            } else {
                ShaderChainUpdate.gameEnabled(preset)
            }
        )
    }

    /** Restores inheritance from the app-wide shader setting for this game. */
    override fun useGlobalShaderSettings() {
        applyShaderChainUpdate(ShaderChainUpdate.InheritGlobal)
    }

    /**
     * Enables or disables the shader chain for the running game. Disabling
     * writes a game-only override but keeps the game preset so enabling the
     * switch again restores it; the global preference is never edited.
     */
    override fun setInGameShadersEnabled(enabled: Boolean) {
        val selection = _shaderBrowser.value.selection
        if (!enabled) {
            applyShaderChainUpdate(
                ShaderChainUpdate(
                    overrideEnabled = false,
                    preset = selection.gamePreset
                )
            )
            return
        }
        val targetPreset = when {
            selection.usesGameProfile && selection.gamePreset.isNotEmpty() -> selection.gamePreset
            selection.globalPreset.isNotEmpty() -> selection.globalPreset
            selection.gamePreset.isNotEmpty() -> selection.gamePreset
            else -> return
        }
        val inheritGlobal = selection.globalEnabled &&
            selection.globalPreset.isNotEmpty() &&
            !(selection.usesGameProfile && selection.gamePreset.isNotEmpty())
        applyShaderChainUpdate(
            if (inheritGlobal) {
                ShaderChainUpdate.InheritGlobal
            } else {
                ShaderChainUpdate.gameEnabled(targetPreset)
            }
        )
    }

    private fun applyShaderChainUpdate(update: ShaderChainUpdate) {
        viewModelScope.launch(Dispatchers.IO) {
            shaderSelectionMutex.withLock {
                runCatching {
                    val gameKey = activePerGameKey()
                    if (gameKey != null) {
                        // Inheriting the global shader does not need a profile:
                        // do not create one just for returning to the default.
                        val hasProfile = perGameSettingsRepository.get(gameKey) != null
                        if (hasProfile || update.overrideEnabled != null) {
                            saveRuntimeProfileNow(shaderChainUpdate = update)
                        }
                    } else {
                        // BIOS-only sessions have no per-game profile. The
                        // app-wide value is the only scope that can persist.
                        when (update.overrideEnabled) {
                            null -> Unit
                            true -> preferences.setShaderChain(true, update.preset)
                            false -> preferences.setShaderChain(false, "")
                        }
                    }
                    // Keep the app-wide "RetroArch shaders" switch in sync with
                    // a game profile that just enabled shaders. The global
                    // preset is intentionally left untouched: enabling it for
                    // other games would change the app-wide selection. When a
                    // global preset is already chosen but switched off, leave
                    // that deliberate choice alone.
                    if (gameKey != null && update.overrideEnabled == true) {
                        val globalSettings = preferences.settingsSnapshot.first()
                        if (!globalSettings.shaderChainEnabled && globalSettings.shaderChainPreset.isBlank()) {
                            preferences.setShaderChain(enabled = true, preset = "")
                        }
                    }
                    val selection = loadShaderSelection()
                    _shaderBrowser.update { it.copy(selection = selection, message = null) }
                    EmulatorBridge.setSetting(
                        "EmuCore/GS",
                        "ShaderChainEnabled",
                        "bool",
                        selection.effectiveEnabled.toString()
                    )
                    EmulatorBridge.setSetting(
                        "EmuCore/GS",
                        "ShaderChainPreset",
                        "string",
                        selection.effectivePreset
                    )
                }.onFailure { error ->
                    Log.w(TAG, "Could not apply the in-game shader selection", error)
                }
            }
        }
    }

    // region In-game Drivers tab

    /**
     * Re-reads the installed drivers and the effective selection every time the Drivers tab is
     * opened. The catalog is only fetched while it has not loaded successfully yet; [forceCatalog]
     * refetches it on demand.
     */
    override fun refreshGpuDriverBrowser(forceCatalog: Boolean) =
        refreshGpuDriverSources(loadCatalog = true, forceCatalog = forceCatalog)

    override fun loadGpuDriverCatalogIfNeeded() {
        viewModelScope.launch(Dispatchers.IO) {
            val state = _gpuDriverBrowser.value
            if (!state.catalogLoaded && !state.catalogLoading) loadGpuDriverCatalog()
        }
    }

    /**
     * Installed drivers and the effective selection. The driver folder is listed again only when it
     * changed (plan B4); the catalog is fetched only when asked, by the Drivers tab, never at menu open.
     */
    private fun refreshGpuDriverSources(loadCatalog: Boolean, forceCatalog: Boolean) {
        val previous = gpuDriverRefreshJob
        gpuDriverRefreshJob = viewModelScope.launch(Dispatchers.IO) {
            // One refresh at a time; a request during one runs after it and finds the stamp current.
            previous?.join()
            val manager = GpuDriverManager(getApplication())
            val stamp = directoryStamp(manager.driversRoot())
            val rescan = !driverStamp.isCurrent(stamp)
            val installed = if (!rescan) {
                _gpuDriverBrowser.value.installed
            } else {
                runCatching { manager.listInstalledDrivers().filter { it.isUsable } }.getOrDefault(emptyList())
            }
            val selection = loadGpuDriverSelection()
            _gpuDriverBrowser.update { current ->
                val keepScope = current.scopeInitialized &&
                    (current.scope == GpuDriverScope.Global || selection.canUseGameScope)
                current.copy(
                    installed = installed,
                    canUseGameScope = selection.canUseGameScope,
                    scope = when {
                        keepScope -> current.scope
                        selection.canUseGameScope -> GpuDriverScope.Game
                        else -> GpuDriverScope.Global
                    },
                    scopeInitialized = true,
                    globalPath = selection.globalPath,
                    gameOverride = selection.gameOverride,
                    gamePath = selection.gamePath,
                    catalog = rankGpuDriverCatalog(rawGpuDriverCatalog)
                )
            }
            if (rescan) driverStamp.record(stamp)
            val state = _gpuDriverBrowser.value
            if (loadCatalog && (forceCatalog || !state.catalogLoaded) && !state.catalogLoading) {
                loadGpuDriverCatalog()
            }
        }
    }

    private class GpuDriverSelection(
        val canUseGameScope: Boolean,
        val globalPath: String?,
        val gameOverride: Boolean,
        val gamePath: String?
    )

    private suspend fun loadGpuDriverSelection(): GpuDriverSelection {
        val settings = preferences.settingsSnapshot.first()
        val globalPath = settings.customDriverPath?.takeIf { settings.gpuDriverType == 1 && it.isNotBlank() }
        val gameKey = activePerGameKey()
        val profile = gameKey?.let { key ->
            withContext(Dispatchers.IO) { perGameSettingsRepository.get(key) }
        }
        val owns = profile?.ownsGpuDriver() == true
        return GpuDriverSelection(
            canUseGameScope = gameKey != null,
            globalPath = globalPath,
            gameOverride = owns,
            gamePath = if (owns && profile.gpuDriverType == 1) {
                profile.customDriverPath?.takeIf { it.isNotBlank() }
            } else {
                null
            }
        )
    }

    private fun rankGpuDriverCatalog(drivers: List<RemoteGpuDriver>): List<RemoteGpuDriver> {
        if (drivers.isEmpty()) return drivers
        val gpu = DeviceGpuInfoProvider.get(getApplication())
        val vendor = GpuDriverCompatibility.vendorOfGpu(gpu.model)
            .takeIf { it != GpuDriverVendor.UNKNOWN }
            ?: GpuDriverCompatibility.deviceVendor()
        val profile = GpuDriverRecommendations.profileForGpu(GpuDriverCompatibility.currentDevice().socName, gpu.model)
        return drivers
            .filter { GpuDriverCompatibility.isCatalogDriverCompatible(it, vendor, gpu) }
            .sortedByDescending { it.recommendationRank(profile, vendor) }
    }

    private suspend fun loadGpuDriverCatalog() {
        _gpuDriverBrowser.update { it.copy(catalogLoading = true, catalogFailed = false) }
        runCatching { gpuDriverCatalogRepository.loadCatalog() }
            .onSuccess { drivers ->
                rawGpuDriverCatalog = drivers
                _gpuDriverBrowser.update {
                    it.copy(
                        catalogLoading = false,
                        catalogLoaded = true,
                        catalogFailed = false,
                        catalog = rankGpuDriverCatalog(drivers)
                    )
                }
            }
            .onFailure { error ->
                if (error is kotlinx.coroutines.CancellationException) throw error
                Log.w(TAG, "Could not load the GPU driver catalog", error)
                _gpuDriverBrowser.update { it.copy(catalogLoading = false, catalogFailed = true) }
            }
    }

    override fun setGpuDriverScope(scope: GpuDriverScope) {
        _gpuDriverBrowser.update { current ->
            if (scope == GpuDriverScope.Game && !current.canUseGameScope) current else current.copy(scope = scope)
        }
    }

    override fun clearGpuDriverMessage() {
        _gpuDriverBrowser.update { it.copy(message = null, messageArg = null) }
    }

    private fun postGpuDriverMessage(message: GpuDriverTabMessage, arg: String? = null) {
        _gpuDriverBrowser.update {
            it.copy(message = message, messageArg = arg, messageNonce = it.messageNonce + 1)
        }
    }

    private suspend fun reloadInstalledGpuDrivers() {
        val installed = withContext(Dispatchers.IO) {
            runCatching { GpuDriverManager(getApplication()).listInstalledDrivers().filter { it.isUsable } }
                .getOrDefault(emptyList())
        }
        _gpuDriverBrowser.update { it.copy(installed = installed) }
    }

    /** Downloads a catalog driver and installs it; it becomes selectable but is not applied. */
    override fun downloadGpuDriver(driver: RemoteGpuDriver) {
        if (gpuDriverDownloadJobs[driver.id]?.isActive == true) return
        val job = viewModelScope.launch(Dispatchers.IO) {
            val self = coroutineContext[Job]
            _gpuDriverBrowser.update { it.copy(downloads = it.downloads + (driver.id to 0f)) }
            val step = PercentStep()
            try {
                val installedName = runCatching {
                    val archive = gpuDriverCatalogRepository.downloadDriver(driver) { progress ->
                        // Blocking copy loop: abort promptly when the view model is cleared.
                        self?.ensureActive()
                        // Every buffer reports; the tab redraws once per whole percent (plan B7).
                        if (step.advanced(progress)) {
                            _gpuDriverBrowser.update { it.copy(downloads = it.downloads + (driver.id to progress)) }
                        }
                    }
                    try {
                        GpuDriverManager(getApplication()).installFromArchive(archive, driver.vendor)
                    } finally {
                        archive.delete()
                    }
                }
                installedName.exceptionOrNull()?.let { if (it is kotlinx.coroutines.CancellationException) throw it }
                reloadInstalledGpuDrivers()
                installedName
                    .onSuccess { postGpuDriverMessage(GpuDriverTabMessage.Installed, it) }
                    .onFailure {
                        Log.w(TAG, "GPU driver install failed", it)
                        postGpuDriverMessage(GpuDriverTabMessage.InstallFailed, it.message)
                    }
            } finally {
                _gpuDriverBrowser.update { it.copy(downloads = it.downloads - driver.id) }
                gpuDriverDownloadJobs.remove(driver.id)
            }
        }
        gpuDriverDownloadJobs[driver.id] = job
    }

    override fun importGpuDriver(uri: Uri) {
        if (gpuDriverImportJob?.isActive == true) return
        _gpuDriverBrowser.update { it.copy(importing = true) }
        gpuDriverImportJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                val result = runCatching { GpuDriverManager(getApplication()).installFromArchive(uri) }
                result.exceptionOrNull()?.let { if (it is kotlinx.coroutines.CancellationException) throw it }
                reloadInstalledGpuDrivers()
                result
                    .onSuccess { postGpuDriverMessage(GpuDriverTabMessage.Installed, it) }
                    .onFailure {
                        Log.w(TAG, "GPU driver import failed", it)
                        postGpuDriverMessage(GpuDriverTabMessage.InstallFailed, it.message)
                    }
            } finally {
                _gpuDriverBrowser.update { it.copy(importing = false) }
            }
        }
    }

    /** Picks [path] (null = system driver) for the selected scope and applies it live. */
    override fun selectGpuDriver(path: String?) {
        applyGpuDriverChange(path = path, useGlobalForGame = false)
    }

    /** Drops this game's driver override so it inherits the app-wide driver again. */
    override fun useGlobalGpuDriverForGame() {
        applyGpuDriverChange(path = null, useGlobalForGame = true)
    }

    private fun applyGpuDriverChange(path: String?, useGlobalForGame: Boolean) {
        if (!gpuDriverApplying.compareAndSet(false, true)) return
        _gpuDriverBrowser.update {
            it.copy(applying = true, applyingTarget = GpuDriverTarget(if (useGlobalForGame) it.globalPath else path))
        }
        viewModelScope.launch(Dispatchers.IO) {
            var message: GpuDriverTabMessage? = null
            var messageArg: String? = null
            try {
                val before = _gpuDriverBrowser.value
                val gameKey = activePerGameKey()
                val previousEffective = before.effectivePath
                var gameOverride = before.gameOverride
                var gamePath = before.gamePath
                var globalPath = before.globalPath
                if (before.activeScope == GpuDriverScope.Game && gameKey != null) {
                    if (useGlobalForGame) {
                        if (gameOverride) {
                            saveRuntimeProfileNow(gpuDriverUpdate = GpuDriverProfileUpdate.UseGlobal)
                        }
                        gameOverride = false
                        gamePath = null
                    } else {
                        saveRuntimeProfileNow(gpuDriverUpdate = GpuDriverProfileUpdate.Override(path))
                        gameOverride = true
                        gamePath = path
                    }
                } else {
                    if (useGlobalForGame) return@launch
                    preferences.setCustomDriverPath(path)
                    preferences.setGpuDriverType(if (path == null) 0 else 1)
                    globalPath = path
                }
                val newEffective = if (gameOverride && gameKey != null) gamePath else globalPath
                val retryingFailedDriver = newEffective != null && newEffective in before.failedPaths
                var failedPaths = before.failedPaths
                if (newEffective == previousEffective && !retryingFailedDriver) {
                    // The running game already uses this driver: nothing to reload.
                    if (before.activeScope == GpuDriverScope.Global && before.gameOverride) {
                        message = GpuDriverTabMessage.SavedGlobalGameKeeps
                    }
                } else {
                    val status = EmulatorBridge.reloadGpuDriver(newEffective)
                    maxUpscale.driverReloaded()
                    message = gpuDriverMessageForReloadStatus(status)
                    if (newEffective != null) {
                        failedPaths = when (message) {
                            GpuDriverTabMessage.FellBackToSystem -> failedPaths + newEffective
                            GpuDriverTabMessage.Applied -> failedPaths - newEffective
                            else -> failedPaths
                        }
                    }
                }
                _gpuDriverBrowser.update {
                    it.copy(
                        gameOverride = gameOverride,
                        gamePath = gamePath,
                        globalPath = globalPath,
                        failedPaths = failedPaths
                    )
                }
            } catch (error: Throwable) {
                if (error is kotlinx.coroutines.CancellationException) throw error
                Log.w(TAG, "Could not apply the in-game GPU driver", error)
                message = GpuDriverTabMessage.ApplyFailed
                messageArg = null
            } finally {
                gpuDriverApplying.set(false)
                _gpuDriverBrowser.update { it.copy(applying = false, applyingTarget = null) }
                message?.let { postGpuDriverMessage(it, messageArg) }
            }
        }
    }

    // endregion

    override fun setHwDownloadMode(value: Int) {
        mutateRuntimeSettings(
            explicitlyClaimedGsKeys = setOf("hwDownloadMode"),
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setHwDownloadMode(value)
            },
            apply = {
                EmulatorBridge.setSetting("EmuCore/GS", "HWDownloadMode", "int", value.toString())
                EmulatorBridge.setSetting("EmuCore/GS", "HWDownloadModeUserOverride", "bool", "true")
            }
        ) {
            markPerformancePresetCustom(it).copy(
                hwDownloadMode = value,
                hwDownloadModeUserOverride = true
            )
        }
    }

    override fun setEeCycleRate(value: Int) {
        val clamped = value.coerceIn(-3, 3)
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEeCycleRate(clamped)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/Speedhacks", "EECycleRate", "int", clamped.toString()) }
        ) { markPerformancePresetCustom(it).copy(eeCycleRate = clamped) }
    }

    override fun setEeCycleSkip(value: Int) {
        val clamped = value.coerceIn(0, 3)
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEeCycleSkip(clamped)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/Speedhacks", "EECycleSkip", "int", clamped.toString()) }
        ) { markPerformancePresetCustom(it).copy(eeCycleSkip = clamped) }
    }

    override fun setFrameSkip(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setFrameSkip(value)
            },
            apply = { EmulatorBridge.setFrameSkip(value) }
        ) { markPerformancePresetCustom(it).copy(frameSkip = value) }
    }

    override fun setSkipDuplicateFrames(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setSkipDuplicateFrames(enabled) },
            apply = { EmulatorBridge.setSkipDuplicateFrames(enabled) }
        ) { it.copy(skipDuplicateFrames = enabled) }
    }

    override fun setLowLatencyMode(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = { preferences.setLowLatencyMode(enabled) },
            apply = { EmulatorBridge.setLowLatencyMode(enabled) }
        ) { it.copy(lowLatencyMode = enabled) }
    }

    override fun setFrameLimitEnabled(enabled: Boolean) {
        // Hardcore forbids turning the limiter off: keep it on and say why.
        val blocked = !enabled && isRetroAchievementsHardcoreRestricted()
        val effective = enabled || blocked
        mutateRuntimeSettings(
            persistGlobal = { preferences.setFrameLimitEnabled(effective) },
            apply = { EmulatorBridge.setFrameLimitEnabled(effective) }
        ) { it.copy(frameLimitEnabled = effective) }
        if (blocked) showHardcoreBlockedToast()
    }

    fun setFastForwardHeld(enabled: Boolean) {
        if (enabled && isRetroAchievementsHardcoreRestricted()) {
            fastForwardRequested = false
            _uiState.value = _uiState.value.copy(transportMode = EmulationTransportMode.None)
            viewModelScope.launch(Dispatchers.IO) {
                val _ = runCatching { EmulatorBridge.setTurboModeEnabled(false) }
            }
            showHardcoreBlockedToast()
            return
        }

        if (fastForwardRequested == enabled) return
        fastForwardRequested = enabled
        _uiState.value = _uiState.value.copy(
            transportMode = if (enabled) EmulationTransportMode.FastForward else EmulationTransportMode.None
        )
        viewModelScope.launch(Dispatchers.IO) {
            transportMutex.withLock {
                val requested = fastForwardRequested && _uiState.value.isRunning && !isShuttingDown
                try {
                    EmulatorBridge.setTurboModeEnabled(requested)
                } catch (_: Exception) { }
                if (!requested && _uiState.value.transportMode == EmulationTransportMode.FastForward) {
                    _uiState.value = _uiState.value.copy(transportMode = EmulationTransportMode.None)
                }
            }
        }
    }

    override fun setTargetFps(value: Int) {
        val clamped = if (value <= 0) 0 else value.coerceIn(20, 120)
        mutateRuntimeSettings(
            persistGlobal = { preferences.setTargetFps(clamped) },
            apply = { state -> EmulatorBridge.setTargetFps(clamped, state.ntscFramerate, state.palFramerate) }
        ) { it.copy(targetFps = clamped) }
    }

    override fun setTextureFiltering(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTextureFiltering(value)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "filter", "int", value.toString()) }
        ) { markPerformancePresetCustom(it).copy(textureFiltering = value) }
    }

    override fun setTrilinearFiltering(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTrilinearFiltering(value)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "TriFilter", "int", value.toString()) }
        ) { markPerformancePresetCustom(it).copy(trilinearFiltering = value) }
    }

    override fun setBlendingAccuracy(value: Int) {
        mutateRuntimeSettings(
            explicitlyClaimedGsKeys = setOf("blendingAccuracy"),
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setBlendingAccuracy(value)
            },
            apply = {
                EmulatorBridge.setSetting("EmuCore/GS", "accurate_blending_unit", "int", value.toString())
                EmulatorBridge.setSetting("EmuCore/GS", "BlendingAccuracyUserOverride", "bool", "true")
            }
        ) { markPerformancePresetCustom(it).copy(blendingAccuracy = value, blendingAccuracyUserOverride = true) }
    }

    override fun setTexturePreloading(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTexturePreloading(value)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "texture_preloading", "int", value.toString()) }
        ) { markPerformancePresetCustom(it).copy(texturePreloading = value) }
    }

    override fun setEnableFxaa(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableFxaa(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "fxaa", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(enableFxaa = enabled) }
    }

    override fun setCasMode(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setCasMode(value)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "CASMode", "int", value.toString()) }
        ) { markPerformancePresetCustom(it).copy(casMode = value) }
    }

    override fun setCasSharpness(value: Int) {
        val clamped = value.coerceIn(0, 100)
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setCasSharpness(clamped)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "CASSharpness", "int", clamped.toString()) }
        ) { markPerformancePresetCustom(it).copy(casSharpness = clamped) }
    }

    override fun setSgsrMode(value: Int) {
        val clamped = value.coerceIn(0, 3)
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setSgsrMode(clamped)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "SGSRMode", "int", clamped.toString()) }
        ) { markPerformancePresetCustom(it).copy(sgsrMode = clamped) }
    }

    override fun setTvShader(value: Int) {
        val clamped = GsHackDefaults.coerceTvShader(value)
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTvShader(clamped)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "TVShader", "int", clamped.toString()) }
        ) { markPerformancePresetCustom(it).copy(tvShader = clamped) }
    }

    override fun setShadeBoostBrightness(value: Int) {
        val clamped = value.coerceIn(1, 100)
        mutateRuntimeSettings(
            persistGlobal = { state ->
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setShadeBoostEnabled(state.shadeBoostEnabled)
                preferences.setShadeBoostBrightness(clamped)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost", "bool", state.shadeBoostEnabled.toString())
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost_Brightness", "int", clamped.toString())
            }
        ) { current ->
            markPerformancePresetCustom(current).copy(
                shadeBoostEnabled = isShadeBoostActive(
                    brightness = clamped,
                    contrast = current.shadeBoostContrast,
                    saturation = current.shadeBoostSaturation,
                    gamma = current.shadeBoostGamma
                ),
                shadeBoostBrightness = clamped
            )
        }
    }

    override fun setShadeBoostContrast(value: Int) {
        val clamped = value.coerceIn(1, 100)
        mutateRuntimeSettings(
            persistGlobal = { state ->
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setShadeBoostEnabled(state.shadeBoostEnabled)
                preferences.setShadeBoostContrast(clamped)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost", "bool", state.shadeBoostEnabled.toString())
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost_Contrast", "int", clamped.toString())
            }
        ) { current ->
            markPerformancePresetCustom(current).copy(
                shadeBoostEnabled = isShadeBoostActive(
                    brightness = current.shadeBoostBrightness,
                    contrast = clamped,
                    saturation = current.shadeBoostSaturation,
                    gamma = current.shadeBoostGamma
                ),
                shadeBoostContrast = clamped
            )
        }
    }

    override fun setShadeBoostSaturation(value: Int) {
        val clamped = value.coerceIn(1, 100)
        mutateRuntimeSettings(
            persistGlobal = { state ->
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setShadeBoostEnabled(state.shadeBoostEnabled)
                preferences.setShadeBoostSaturation(clamped)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost", "bool", state.shadeBoostEnabled.toString())
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost_Saturation", "int", clamped.toString())
            }
        ) { current ->
            markPerformancePresetCustom(current).copy(
                shadeBoostEnabled = isShadeBoostActive(
                    brightness = current.shadeBoostBrightness,
                    contrast = current.shadeBoostContrast,
                    saturation = clamped,
                    gamma = current.shadeBoostGamma
                ),
                shadeBoostSaturation = clamped
            )
        }
    }

    override fun setShadeBoostGamma(value: Int) {
        val clamped = value.coerceIn(1, 100)
        mutateRuntimeSettings(
            persistGlobal = { state ->
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setShadeBoostEnabled(state.shadeBoostEnabled)
                preferences.setShadeBoostGamma(clamped)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost", "bool", state.shadeBoostEnabled.toString())
                EmulatorBridge.setSetting("EmuCore/GS", "ShadeBoost_Gamma", "int", clamped.toString())
            }
        ) { current ->
            markPerformancePresetCustom(current).copy(
                shadeBoostEnabled = isShadeBoostActive(
                    brightness = current.shadeBoostBrightness,
                    contrast = current.shadeBoostContrast,
                    saturation = current.shadeBoostSaturation,
                    gamma = clamped
                ),
                shadeBoostGamma = clamped
            )
        }
    }

    private fun isShadeBoostActive(
        brightness: Int,
        contrast: Int,
        saturation: Int,
        gamma: Int
    ): Boolean {
        return brightness != 50 || contrast != 50 || saturation != 50 || gamma != 50
    }

    override fun setEnableWidescreenPatches(enabled: Boolean) {
        // Turning them off needs no restart: the core puts back what the patches wrote
        // (Patch::UndoJournal) and drops the 16:9 ratio they set.
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableWidescreenPatches(enabled)
            },
            apply = {
                EmulatorBridge.setSetting("EmuCore", "EnableWideScreenPatches", "bool", enabled.toString())
                if (NativeApp.hasNativeCore) {
                    NativeApp.reloadPatches()
                }
            }
        ) { markPerformancePresetCustom(it).copy(widescreenPatches = enabled) }
    }

    override fun setEnableNoInterlacingPatches(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableNoInterlacingPatches(enabled)
            },
            apply = {
                EmulatorBridge.setSetting("EmuCore", "EnableNoInterlacingPatches", "bool", enabled.toString())
                if (NativeApp.hasNativeCore) {
                    NativeApp.reloadPatches()
                }
            }
        ) { markPerformancePresetCustom(it).copy(noInterlacingPatches = enabled) }
    }

    override fun setAnisotropicFiltering(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setAnisotropicFiltering(value)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "MaxAnisotropy", "int", value.toString()) }
        ) { markPerformancePresetCustom(it).copy(anisotropicFiltering = value) }
    }

    override fun setEnableHwMipmapping(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEnableHwMipmapping(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "hw_mipmap", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(enableHwMipmapping = enabled) }
    }

    override fun setAntiBlur(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setAntiBlur(enabled)
            },
            apply = { EmulatorBridge.setSetting("EmuCore/GS", "pcrtc_antiblur", "bool", enabled.toString()) }
        ) { markPerformancePresetCustom(it).copy(antiBlur = enabled) }
    }

    override fun setCpuSpriteRenderSize(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setCpuSpriteRenderSize(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_CPUSpriteRenderBW", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(cpuSpriteRenderSize = value) }
    }

    override fun setCpuSpriteRenderLevel(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setCpuSpriteRenderLevel(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_CPUSpriteRenderLevel", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(cpuSpriteRenderLevel = value) }
    }

    override fun setSoftwareClutRender(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setSoftwareClutRender(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_CPUCLUTRender", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(softwareClutRender = value) }
    }

    override fun setGpuTargetClutMode(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setGpuTargetClutMode(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_GPUTargetCLUTMode", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(gpuTargetClutMode = value) }
    }

    override fun setSkipDrawStart(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setSkipDrawStart(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_SkipDraw_Start", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(skipDrawStart = value) }
    }

    override fun setSkipDrawEnd(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setSkipDrawEnd(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_SkipDraw_End", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(skipDrawEnd = value) }
    }

    override fun setAutoFlushHardware(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setAutoFlushHardware(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_AutoFlushLevel", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(autoFlushHardware = value) }
    }

    override fun setCpuFramebufferConversion(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setCpuFramebufferConversion(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_CPU_FB_Conversion", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(cpuFramebufferConversion = enabled) }
    }

    override fun setDisableDepthConversion(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setDisableDepthConversion(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_DisableDepthSupport", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(disableDepthConversion = enabled) }
    }

    override fun setDisableSafeFeatures(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setDisableSafeFeatures(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_Disable_Safe_Features", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(disableSafeFeatures = enabled) }
    }

    override fun setDisableRenderFixes(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setDisableRenderFixes(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_DisableRenderFixes", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(disableRenderFixes = enabled) }
    }

    override fun setPreloadFrameData(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setPreloadFrameData(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "preload_frame_with_gs_data", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(preloadFrameData = enabled) }
    }

    override fun setDisablePartialInvalidation(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setDisablePartialInvalidation(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_DisablePartialInvalidation", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(disablePartialInvalidation = enabled) }
    }

    override fun setTextureInsideRt(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTextureInsideRt(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_TextureInsideRt", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(textureInsideRt = value) }
    }

    override fun setReadTargetsOnClose(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setReadTargetsOnClose(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_ReadTCOnClose", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(readTargetsOnClose = enabled) }
    }

    override fun setEstimateTextureRegion(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setEstimateTextureRegion(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_EstimateTextureRegion", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(estimateTextureRegion = enabled) }
    }

    override fun setGpuPaletteConversion(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setGpuPaletteConversion(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "paltex", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(gpuPaletteConversion = enabled) }
    }

    override fun setHalfPixelOffset(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setHalfPixelOffset(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_HalfPixelOffset", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(halfPixelOffset = value) }
    }

    override fun setNativeScaling(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setNativeScaling(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_native_scaling", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(nativeScaling = value) }
    }

    override fun setRoundSprite(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setRoundSprite(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_round_sprite_offset", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(roundSprite = value) }
    }

    override fun setBilinearUpscale(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setBilinearUpscale(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_BilinearHack", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(bilinearUpscale = value) }
    }

    override fun setTextureOffsetX(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTextureOffsetX(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_TCOffsetX", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(textureOffsetX = value) }
    }

    override fun setTextureOffsetY(value: Int) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setTextureOffsetY(value)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_TCOffsetY", "int", value.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(textureOffsetY = value) }
    }

    override fun setAlignSprite(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setAlignSprite(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_align_sprite_X", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(alignSprite = enabled) }
    }

    override fun setMergeSprite(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setMergeSprite(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_merge_pp_sprite", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(mergeSprite = enabled) }
    }

    override fun setForceEvenSpritePosition(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setForceEvenSpritePosition(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_ForceEvenSpritePosition", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(forceEvenSpritePosition = enabled) }
    }

    override fun setNativePaletteDraw(enabled: Boolean) {
        mutateRuntimeSettings(
            persistGlobal = {
                preferences.setPerformancePreset(PerformancePresets.CUSTOM)
                preferences.setNativePaletteDraw(enabled)
            },
            apply = { state ->
                EmulatorBridge.setSetting("EmuCore/GS", "UserHacks_NativePaletteDraw", "bool", enabled.toString())
                refreshManualHardwareFixes(state)
            }
        ) { markPerformancePresetCustom(it).copy(nativePaletteDraw = enabled) }
    }

    private fun markPerformancePresetCustom(state: EmulationUiState): EmulationUiState {
        return if (state.performancePreset == PerformancePresets.CUSTOM) {
            state
        } else {
            state.copy(performancePreset = PerformancePresets.CUSTOM)
        }
    }

    private suspend fun refreshManualHardwareFixes(state: EmulationUiState = _uiState.value) {
        val enabled = GsHackDefaults.shouldEnableManualHardwareFixes(
            cpuSpriteRenderSize = state.cpuSpriteRenderSize,
            cpuSpriteRenderLevel = state.cpuSpriteRenderLevel,
            softwareClutRender = state.softwareClutRender,
            gpuTargetClutMode = state.gpuTargetClutMode,
            skipDrawStart = state.skipDrawStart,
            skipDrawEnd = state.skipDrawEnd,
            autoFlushHardware = state.autoFlushHardware,
            cpuFramebufferConversion = state.cpuFramebufferConversion,
            disableDepthConversion = state.disableDepthConversion,
            disableSafeFeatures = state.disableSafeFeatures,
            disableRenderFixes = state.disableRenderFixes,
            preloadFrameData = state.preloadFrameData,
            disablePartialInvalidation = state.disablePartialInvalidation,
            textureInsideRt = state.textureInsideRt,
            readTargetsOnClose = state.readTargetsOnClose,
            estimateTextureRegion = state.estimateTextureRegion,
            gpuPaletteConversion = state.gpuPaletteConversion,
            halfPixelOffset = state.halfPixelOffset,
            nativeScaling = state.nativeScaling,
            roundSprite = state.roundSprite,
            bilinearUpscale = state.bilinearUpscale,
            textureOffsetX = state.textureOffsetX,
            textureOffsetY = state.textureOffsetY,
            alignSprite = state.alignSprite,
            mergeSprite = state.mergeSprite,
            forceEvenSpritePosition = state.forceEvenSpritePosition,
            nativePaletteDraw = state.nativePaletteDraw
        )
        EmulatorBridge.setSetting("EmuCore/GS", "UserHacks", "bool", enabled.toString())
    }

    private fun applyOverlayLayoutSnapshot(snapshot: OverlayLayoutSnapshot) {
        val overlayState = _uiState.value.withOverlayLayoutSnapshot(snapshot)
        globalInterfaceSettings = globalInterfaceSettings.copy(
            overlayScale = snapshot.overlayScale, overlayOpacity = snapshot.overlayOpacity,
            hideOverlayOnGamepad = snapshot.hideOverlayOnGamepad,
            fastControlResponse = snapshot.fastControlResponse,
            leftStickSensitivity = snapshot.leftStickSensitivity, rightStickSensitivity = snapshot.rightStickSensitivity,
            invertLeftStick = snapshot.invertLeftStick, invertRightStick = snapshot.invertRightStick,
            invertLeftStickHorizontal = snapshot.invertLeftStickHorizontal,
            invertRightStickHorizontal = snapshot.invertRightStickHorizontal,
            leftStickAsDpad = snapshot.leftStickAsDpad
        )
        _uiState.value = applyInterfaceSettings(currentTouchControlsLayoutProfile?.let { overlayState.withTouchControlsLayout(it) } ?: overlayState)
        syncGamepadAnalogSettings(_uiState.value)
    }

    private fun EmulationUiState.withOverlayLayoutSnapshot(snapshot: OverlayLayoutSnapshot): EmulationUiState {
        return copy(
            overlayScale = snapshot.overlayScale,
            overlayOpacity = snapshot.overlayOpacity,
            hideOverlayOnGamepad = snapshot.hideOverlayOnGamepad,
            fastControlResponse = snapshot.fastControlResponse,
            dpadOffset = snapshot.dpadOffset,
            lstickOffset = snapshot.lstickOffset,
            rstickOffset = snapshot.rstickOffset,
            actionOffset = snapshot.actionOffset,
            lbtnOffset = snapshot.lbtnOffset,
            rbtnOffset = snapshot.rbtnOffset,
            centerOffset = snapshot.centerOffset,
            stickScale = snapshot.stickScale,
            leftStickSensitivity = snapshot.leftStickSensitivity,
            rightStickSensitivity = snapshot.rightStickSensitivity,
            invertLeftStick = snapshot.invertLeftStick,
            invertRightStick = snapshot.invertRightStick,
            invertLeftStickHorizontal = snapshot.invertLeftStickHorizontal,
            invertRightStickHorizontal = snapshot.invertRightStickHorizontal,
            leftStickAsDpad = snapshot.leftStickAsDpad,
            stickSurfaceMode = snapshot.stickSurfaceMode,
            controlLayouts = snapshot.controlLayouts
        )
    }

    private fun EmulationUiState.toTouchControlsLayoutProfile(): TouchControlsLayoutProfile {
        return TouchControlsLayoutProfile(
            dpadOffset = dpadOffset,
            lstickOffset = lstickOffset,
            rstickOffset = rstickOffset,
            actionOffset = actionOffset,
            lbtnOffset = lbtnOffset,
            rbtnOffset = rbtnOffset,
            centerOffset = centerOffset,
            stickScale = stickScale,
            controlLayouts = controlLayouts
        )
    }

    private fun currentGameSubtitle(): String = buildList {
        currentGameSerial.takeIf { it.isNotBlank() }?.let(::add)
        currentGameCrc.takeIf { it.isNotBlank() }?.let(::add)
    }.joinToString("  /  ")

    /** True when this process can actually open the launch path (file path, file:// or content:// URI). */
    private fun isLaunchPathReadable(path: String): Boolean {
        if (path.startsWith("content://")) {
            return try {
                getApplication<Application>().contentResolver.openFileDescriptor(Uri.parse(path), "r")?.use { true } ?: false
            } catch (_: Exception) {
                false
            }
        }
        return DocumentPathResolver.isReadableLocalFile(File(PerGameKeyMatcher.normalizeFileUri(path)))
    }

    private fun activePerGameKey(): String? =
        (currentPerGameKey ?: currentGamePath)?.takeIf { it.isNotBlank() }

    private fun resolvePerGameTitle(state: EmulationUiState): String {
        return state.currentGameTitle
            .takeIf { it.isNotBlank() && it != "PlayStation 2 BIOS" }
            ?: currentGameTitle.takeIf { it.isNotBlank() && it != "PlayStation 2 BIOS" }
            ?: activePerGameKey()?.let { DocumentPathResolver.getDisplayName(getApplication(), it).substringBeforeLast('.') }
            ?: "Unknown Game"
    }

    private suspend fun persistGlobalTouchControlsLayout(state: EmulationUiState) {
        preferences.saveTouchControlsLayout(state.toTouchControlsLayoutProfile())
    }

    /**
     * Applies [transform] to the live state and persists the touch layout it produces.
     *
     * The read-modify-write runs inside [PerGameSettingsRepository.transaction] so the
     * disk write is off the main thread and ordered after every earlier edit, which is
     * what keeps rapid slider moves from overwriting each other.
     * The edit coordinator also covers publication back on Main: the repository lock
     * alone is released before that happens, so a paired visibility edit could still
     * read the old UI layout and undo the first edit.
     */
    private suspend fun persistTouchControlsLayout(transform: (EmulationUiState) -> EmulationUiState) = touchControlsLayoutEdits.edit {
        val gameKey = activePerGameKey()
        if (gameKey == null) {
            val updatedState = transform(_uiState.value)
            persistGlobalTouchControlsLayout(updatedState)
            if (activePerGameKey() != gameKey) return@edit
            currentTouchControlsLayoutProfile = null
            _uiState.update { current -> current.withTouchControlsLayout(updatedState.toTouchControlsLayoutProfile()) }
            return@edit
        }

        val layout = perGameSettingsRepository.transaction {
            val updatedState = transform(_uiState.value)
            val updatedLayout = updatedState.toTouchControlsLayoutProfile()
            val existing = perGameSettingsRepository.get(gameKey)
            perGameSettingsRepository.save(
                existing.withTouchControlsLayout(
                    gameKey = gameKey,
                    gameTitle = resolvePerGameTitle(updatedState),
                    gameSerial = currentGameSerial.takeIf { it.isNotBlank() },
                    layout = updatedLayout
                )
            )
            updatedLayout
        }
        if (activePerGameKey() == gameKey) {
            currentTouchControlsLayoutProfile = layout
            _uiState.update { current -> current.withTouchControlsLayout(layout).copy(gameSettingsProfileActive = true) }
        }
    }

    private suspend fun resetTouchControlsLayoutForCurrentScope() = touchControlsLayoutEdits.edit {
        val gameKey = activePerGameKey()
        if (gameKey == null) {
            currentTouchControlsLayoutProfile = null
            currentCustomTouchControlsProfile = null
            preferences.resetControlsLayout()
            _uiState.value = _uiState.value
                .withOverlayLayoutSnapshot(preferences.overlayLayoutSnapshot.first())
                .copy(customTouchControls = preferences.customTouchControls.first())
            return@edit
        }

        // Reset to the built-in defaults for this game; dropping the override would
        // silently inherit the customized global layout.
        val resetLayout = TouchControlsLayoutProfile()
        val existing = perGameSettingsRepository.transaction {
            val profile = perGameSettingsRepository.get(gameKey)
            perGameSettingsRepository.save(
                profile.withTouchControlsLayout(
                    gameKey = gameKey,
                    gameTitle = resolvePerGameTitle(_uiState.value),
                    gameSerial = currentGameSerial.takeIf { it.isNotBlank() },
                    layout = resetLayout
                )
            )
            profile
        }
        currentTouchControlsLayoutProfile = resetLayout
        currentCustomTouchControlsProfile = existing?.customTouchControls
        _uiState.value = _uiState.value
            .withOverlayLayoutSnapshot(preferences.overlayLayoutSnapshot.first())
            .withTouchControlsLayout(resetLayout)
            .copy(
                customTouchControls = currentCustomTouchControlsProfile
                    ?: preferences.customTouchControls.first(),
                gameSettingsProfileActive = true
            )
    }

    /**
     * One in-game settings change (plan A1/A2).
     *
     * [transform] runs on the CURRENT state inside [MutableStateFlow.updateAndGet], so the new
     * value is on screen in this frame and a second change made before the first one reached the
     * disk still sees the first. [apply] (the core) and the disk write then run on [settingsWork]
     * in click order. The per-game profile is built from the newest state at write time, never
     * from the snapshot of one click, so two quick changes cannot roll each other back.
     *
     * [persistGlobal] runs instead of the profile write while no game key is active. The profile
     * is saved with write-behind (plan A3, [PerGameSettingsRepository.saveDeferred]); see
     * [flushProfileWrites] for where it reaches the disk.
     * [apply] and [persistGlobal] get the state this change published. They must not wait
     * (no `delay`, no toasts that time out): every later change waits for them.
     */
    @androidx.annotation.VisibleForTesting
    internal fun mutateRuntimeSettings(
        explicitlyClaimedGsKeys: Set<String> = emptySet(),
        persistGlobal: suspend (EmulationUiState) -> Unit = {},
        apply: suspend (EmulationUiState) -> Unit = {},
        transform: (EmulationUiState) -> EmulationUiState
    ): EmulationUiState {
        val gameKey = activePerGameKey()
        val published = _uiState.updateAndGet { current ->
            val next = transform(current)
            if (gameKey != null) applyInterfaceSettings(next.copy(gameSettingsProfileActive = true)) else next
        }
        UiTrace.settingsPublished()
        if (gameKey != null) syncGamepadAnalogSettings(published)
        syncNativePerformanceOverlayState(published)
        if (gameKey == null) pendingGlobalSettingWrites++
        settingsWork.post {
            // Saved before the core call, as before: a core call that fails or takes the
            // process down must not lose the setting.
            if (gameKey == null) {
                try {
                    persistGlobal(published)
                } finally {
                    pendingGlobalSettingWrites--
                }
            } else {
                writeRuntimeProfile(gameKey, explicitlyClaimedGsKeys)
            }
            apply(published)
            updateCrashContext()
        }
        return published
    }

    /** Tests only: settings changes go to the profile of [gameKey] as if that game were running. */
    @androidx.annotation.VisibleForTesting
    internal fun attachPerGameKeyForTest(gameKey: String) {
        currentPerGameKey = gameKey
    }

    /** Tests only: the screen state of a game that is running (no core is started). */
    @androidx.annotation.VisibleForTesting
    internal fun markRunningForTest() {
        _uiState.update { it.copy(isRunning = true) }
    }

    /** Tests only: suspends until every settings change made so far reached the core and the disk. */
    @androidx.annotation.VisibleForTesting
    internal suspend fun awaitSettingsWork() = settingsWork.awaitIdle()

    /** Writes the active game's profile from the newest state (see [mutateRuntimeSettings]). */
    private suspend fun writeRuntimeProfile(gameKey: String, explicitlyClaimedGsKeys: Set<String>) {
        perGameSettingsRepository.transaction {
            if (activePerGameKey() != gameKey) return@transaction
            val existingProfile = perGameSettingsRepository.get(gameKey)
            perGameSettingsRepository.saveDeferred(
                buildRuntimeProfile(
                    gameKey = gameKey,
                    updatedState = _uiState.value,
                    existingProfile = existingProfile,
                    explicitlyClaimedGsKeys = explicitlyClaimedGsKeys,
                    shaderChainUpdate = null
                )
            )
        }
    }

    /**
     * Interface settings (overlay, sticks, FPS overlay, auto-save) the same way as
     * [mutateRuntimeSettings]: on screen at once, saved behind. A game profile is created only
     * when the new values differ from the global ones, as before.
     */
    private fun mutateInterfaceSettings(
        persistGlobal: suspend (EmulationUiState) -> Unit,
        transform: (EmulationUiState) -> EmulationUiState
    ): EmulationUiState {
        val gameKey = activePerGameKey()
        val autoSaveWasEnabled = _uiState.value.autoSaveEnabled
        var overrides: PerGameInterfaceSettings? = null
        val published = _uiState.updateAndGet { current ->
            val next = transform(current)
            val normalized = next.toInterfaceSettings().sanitized()
            overrides = if (gameKey == null) null else normalized.overridesComparedWith(globalInterfaceSettings)
            next.withInterfaceSettings(normalized).copy(
                gameSettingsProfileActive = gameKey != null &&
                    (current.gameSettingsProfileActive || overrides != null)
            )
        }
        val normalized = published.toInterfaceSettings().sanitized()
        if (gameKey == null) {
            globalInterfaceSettings = normalized.copy(providedKeys = emptySet())
            currentInterfaceSettingsProfile = null
        } else {
            currentInterfaceSettingsProfile = overrides
        }
        UiTrace.settingsPublished()
        if (!autoSaveWasEnabled && published.autoSaveEnabled) lastAutoSavePlayTimeMs = _activePlayTimeMs.value
        syncNativePerformanceOverlayState(published)
        syncGamepadAnalogSettings(published)
        if (gameKey == null) pendingGlobalSettingWrites++
        settingsWork.post {
            if (gameKey == null) {
                try {
                    persistGlobal(published)
                } finally {
                    pendingGlobalSettingWrites--
                }
            } else {
                writeInterfaceProfile(gameKey)
            }
            refreshKeyboardMouseOverride()
        }
        return published
    }

    /** Stores the newest interface overrides in the active game's profile. */
    private suspend fun writeInterfaceProfile(gameKey: String) {
        perGameSettingsRepository.transaction {
            if (activePerGameKey() != gameKey) return@transaction
            val latest = _uiState.value
            val overrides = latest.toInterfaceSettings().sanitized().overridesComparedWith(globalInterfaceSettings)
            val existing = perGameSettingsRepository.get(gameKey)
            if (existing == null && overrides == null) {
                // Changed and changed back before the write: no profile, as if never touched.
                _uiState.update { state ->
                    if (activePerGameKey() == gameKey && state.toInterfaceSettings().sanitized()
                            .overridesComparedWith(globalInterfaceSettings) == null
                    ) state.copy(gameSettingsProfileActive = false) else state
                }
                return@transaction
            }
            val keys = existing?.providedKeys
                ?.minus("interfaceSettings")
                ?.let { if (overrides != null) it + "interfaceSettings" else it }
            perGameSettingsRepository.saveDeferred((existing ?: PerGameSettings(
                gameKey = gameKey,
                gameTitle = resolvePerGameTitle(latest),
                gameSerial = currentGameSerial.takeIf { it.isNotBlank() }
            )).copy(interfaceSettings = overrides, providedKeys = keys))
        }
    }

    /**
     * Puts the game menu's write-behind profile changes on disk once the changes already queued
     * on [settingsWork] are saved. Called where losing the last change would matter: the menu
     * closes, the app goes to the background. Stopping and clearing write directly (see
     * [stopEmulation], [onCleared]); anything later is written by the repository's own timer.
     */
    private fun flushProfileWrites() {
        settingsWork.post { withContext(Dispatchers.IO) { PerGameSettingsRepository.flushPendingWrites() } }
    }

    /**
     * For the exit job: runs the settings changes still queued (they reach the core before it
     * shuts down, and their saves are kept), then writes the profiles. Bounded, so a stuck
     * change can never hold up the exit.
     */
    private suspend fun drainSettingsWork() {
        val _ = withTimeoutOrNull(SETTINGS_DRAIN_TIMEOUT) { settingsWork.awaitIdle() }
        withContext(Dispatchers.IO) { PerGameSettingsRepository.flushPendingWrites() }
    }

    /**
     * Saves the active game's profile at once (not write-behind), built from the newest state
     * with [transform] applied, then publishes [transform] on the CURRENT state. For the paths
     * that read the saved profile back or must know the write succeeded (shader chain, GPU
     * driver, gamepad bindings). Never publishes an older snapshot, so a menu change made while
     * this waits for the file is kept. Without a game only [transform] is published.
     */
    private suspend fun saveRuntimeProfileNow(
        shaderChainUpdate: ShaderChainUpdate? = null,
        gpuDriverUpdate: GpuDriverProfileUpdate? = null,
        transform: (EmulationUiState) -> EmulationUiState = { it }
    ) {
        val gameKey = activePerGameKey()
        if (gameKey != null) {
            var saved = false
            perGameSettingsRepository.transaction {
                if (activePerGameKey() != gameKey) return@transaction
                perGameSettingsRepository.save(
                    buildRuntimeProfile(
                        gameKey = gameKey,
                        updatedState = transform(_uiState.value),
                        existingProfile = perGameSettingsRepository.get(gameKey),
                        explicitlyClaimedGsKeys = emptySet(),
                        shaderChainUpdate = shaderChainUpdate,
                        gpuDriverUpdate = gpuDriverUpdate
                    )
                )
                saved = true
            }
            if (!saved) return
        }
        val published = _uiState.updateAndGet { current ->
            val next = transform(current)
            if (gameKey != null) applyInterfaceSettings(next.copy(gameSettingsProfileActive = true)) else next
        }
        UiTrace.settingsPublished()
        if (gameKey != null) syncGamepadAnalogSettings(published)
        syncNativePerformanceOverlayState(published)
    }

    /**
     * Merges [updatedState] over [existingProfile].
     *
     * Pure apart from the DataStore snapshots read by [toPerGameSettings], so it stays
     * inside the caller's transaction and cannot read a profile newer than the one it
     * writes back.
     */
    private suspend fun buildRuntimeProfile(
        gameKey: String,
        updatedState: EmulationUiState,
        existingProfile: PerGameSettings?,
        explicitlyClaimedGsKeys: Set<String>,
        shaderChainUpdate: ShaderChainUpdate?,
        gpuDriverUpdate: GpuDriverProfileUpdate? = null
    ): PerGameSettings {
        val touchControlsLayout = existingProfile?.touchControlsLayout ?: currentTouchControlsLayoutProfile
        val customTouchControls = existingProfile?.customTouchControls
            ?: currentCustomTouchControlsProfile
        val runtimeProfile = updatedState.toPerGameSettings(
            preferences = preferences,
            frameGenerationManager = frameGenerationManager,
            gameKey = gameKey,
            gameTitle = resolvePerGameTitle(updatedState),
            gameSerial = currentGameSerial.takeIf { it.isNotBlank() }
        )
        val visualStyleOverride = existingProfile?.touchControlVisualStyle
            ?: runtimeProfile.touchControlVisualStyle
        val pressEffectOverride = existingProfile?.touchControlPressEffect
            ?: runtimeProfile.touchControlPressEffect
        val driverOverrideKeys = when {
            existingProfile == null -> emptySet()
            existingProfile.providedKeys == null -> PER_GAME_GPU_DRIVER_KEYS
            else -> existingProfile.providedKeys.intersect(PER_GAME_GPU_DRIVER_KEYS)
        }
        val memoryCardOverrideKeys = when {
            existingProfile == null -> emptySet()
            existingProfile.providedKeys == null -> PER_GAME_MEMORY_CARD_KEYS
            else -> existingProfile.providedKeys.intersect(PER_GAME_MEMORY_CARD_KEYS)
        }
        val dedicatedCardOverrideKeys = when {
            existingProfile == null -> emptySet()
            existingProfile.providedKeys == null -> PER_GAME_DEDICATED_CARD_KEYS
            else -> existingProfile.providedKeys.intersect(PER_GAME_DEDICATED_CARD_KEYS)
        }
        val visualOverrideKeys = buildSet {
            if (visualStyleOverride != null) add("touchControlVisualStyle")
            if (pressEffectOverride != null) add("touchControlPressEffect")
        }
        val providedKeys = when {
            runtimeProfile.providedKeys == null -> null
            else -> mergePerGameGsProvidedKeys(
                runtimeKeys = buildSet<String> {
                    addAll(runtimeProfile.providedKeys)
                    addAll(visualOverrideKeys)
                    addAll(driverOverrideKeys)
                    addAll(memoryCardOverrideKeys)
                    addAll(dedicatedCardOverrideKeys)
                    if (touchControlsLayout != null) add(PER_GAME_TOUCH_CONTROLS_LAYOUT_KEY)
                    if (customTouchControls != null) add(PER_GAME_CUSTOM_TOUCH_CONTROLS_KEY)
                },
                existingKeys = if (existingProfile == null) emptySet() else existingProfile.providedKeys,
                explicitlyClaimedGsKeys = explicitlyClaimedGsKeys
            )
        }
        // Shader fields are absent from EmulationUiState, so an unrelated
        // in-game change preserves the stored selection. A shader action
        // passes its new override explicitly and claims the matching keys.
        val resolvedShaderOverrideEnabled = if (shaderChainUpdate != null) {
            shaderChainUpdate.overrideEnabled
        } else {
            existingProfile?.shaderChainOverrideEnabled
        }
        val resolvedShaderPreset = if (shaderChainUpdate != null) {
            shaderChainUpdate.preset
        } else {
            existingProfile?.shaderChainPreset.orEmpty()
        }
        val finalProvidedKeys = if (shaderChainUpdate != null && providedKeys != null) {
            val shaderKeys = setOf("shaderChainOverrideEnabled", "shaderChainPreset")
            val base = providedKeys - shaderKeys
            if (shaderChainUpdate.overrideEnabled != null) base + shaderKeys else base
        } else {
            providedKeys
        }
        // keyboardMouse is not part of EmulationUiState. Preserve both its
        // value and its override marker so an unrelated in-game change
        // (including a shader switch) cannot erase it.
        val retainedProvidedKeys = if (existingProfile?.keyboardMouse != null) {
            finalProvidedKeys?.plus("keyboardMouse")
        } else {
            finalProvidedKeys
        }
        // The profile was just read inside the same transaction, so this is the same
        // value the previous code obtained with a second, redundant file read.
        return runtimeProfile.copy(
            touchControlsLayout = touchControlsLayout,
            customTouchControls = customTouchControls,
            touchControlVisualStyle = visualStyleOverride,
            touchControlPressEffect = pressEffectOverride,
            keyboardMouse = existingProfile?.keyboardMouse ?: runtimeProfile.keyboardMouse,
            gpuDriverType = existingProfile?.gpuDriverType ?: runtimeProfile.gpuDriverType,
            customDriverPath = existingProfile?.customDriverPath ?: runtimeProfile.customDriverPath,
            memoryCardSlot1 = existingProfile?.memoryCardSlot1 ?: runtimeProfile.memoryCardSlot1,
            memoryCardSlot2 = existingProfile?.memoryCardSlot2 ?: runtimeProfile.memoryCardSlot2,
            dedicatedMemoryCards = existingProfile?.dedicatedMemoryCards ?: runtimeProfile.dedicatedMemoryCards,
            mediatekAngleOpenGl = existingProfile?.mediatekAngleOpenGl ?: runtimeProfile.mediatekAngleOpenGl,
            interfaceSettings = existingProfile?.interfaceSettings,
            shaderChainOverrideEnabled = resolvedShaderOverrideEnabled,
            shaderChainPreset = resolvedShaderPreset,
            providedKeys = retainedProvidedKeys
        ).withGpuDriverUpdate(gpuDriverUpdate)
    }

    private suspend fun syncCurrentGameProfileMetadata() {
        val gameKey = activePerGameKey() ?: return
        perGameSettingsRepository.transaction {
            val profile = perGameSettingsRepository.get(gameKey) ?: return@transaction
            val resolvedTitle = resolvePerGameTitle(_uiState.value)
            val serial = currentGameSerial.takeIf { it.isNotBlank() }
            if (profile.gameTitle != resolvedTitle || profile.gameSerial != serial) {
                perGameSettingsRepository.save(
                    profile.copy(
                        gameTitle = resolvedTitle,
                        gameSerial = serial
                    )
                )
            }
        }
    }

    private suspend fun resetCurrentGameProfile() {
        val gameKey = activePerGameKey() ?: return
        val previousProfile = perGameSettingsRepository.transaction {
            val profile = perGameSettingsRepository.get(gameKey)
            perGameSettingsRepository.delete(gameKey)
            profile
        }
        currentInterfaceSettingsProfile = null
        currentTouchControlsLayoutProfile = null
        currentCustomTouchControlsProfile = null
        GamepadManager.clearPerGameOverrides()
        refreshKeyboardMouseOverride()
        _uiState.value = _uiState.value.copy(
            gameSettingsProfileActive = false,
            ps2GunProfileActive = false
        )
        viewModelScope.launch(Dispatchers.IO) {
            val settings = preferences.settingsSnapshot.first()
            val overlaySnapshot = preferences.overlayLayoutSnapshot.first()
            val interfaceSettings = preferences.readInterfaceSettings()
            globalInterfaceSettings = interfaceSettings
            val frameGeneration = frameGenerationManager.snapshot()
            val liveRuntime = loadLiveRuntimeSnapshot()
            val resetState = _uiState.value
                .withLiveRuntimeSnapshot(liveRuntime)
                .withOverlayLayoutSnapshot(overlaySnapshot)
                .withInterfaceSettings(interfaceSettings)
                .copy(
                    customTouchControls = settings.customTouchControls,
                    gameSettingsProfileActive = false,
                    ps2GunProfileActive = false
                )
            if (resetState.autoSaveEnabled) {
                lastAutoSavePlayTimeMs = _activePlayTimeMs.value
            }
            _uiState.value = resetState
            syncNativePerformanceOverlayState(resetState)
            syncGamepadRuntimeSettings(resetState)
            frameGenerationManager.applyToNative(frameGeneration)
            val globalConfig = loadLaunchConfig()
            applyRuntimeConfigToNative(
                globalConfig.keepCurrentDriverAndCards(previousProfile)
            )
            refreshShaderBrowserSelection()
            val _ = runCatching { EmulatorBridge.reloadPatches() }
        }
    }

    private fun EmulationLaunchConfig.keepCurrentDriverAndCards(
        profile: PerGameSettings?
    ): EmulationLaunchConfig {
        if (profile == null) return this
        fun owns(key: String): Boolean = profile.providedKeys == null || key in profile.providedKeys
        return copy(
            gpuDriverType = if (owns("gpuDriverType")) profile.gpuDriverType else gpuDriverType,
            customDriverPath = if (owns("customDriverPath")) {
                GpuDriverManager(getApplication()).resolveUsableDriverPath(profile.customDriverPath)
            } else {
                customDriverPath
            },
            memoryCardSlot1 = profile.memoryCardSlot1 ?: memoryCardSlot1,
            memoryCardSlot2 = profile.memoryCardSlot2 ?: memoryCardSlot2,
            mediatekAngleOpenGl = if (owns("mediatekAngleOpenGl")) profile.mediatekAngleOpenGl else mediatekAngleOpenGl
        )
    }

    private suspend fun applyRuntimeConfigToNative(
        config: EmulationLaunchConfig,
        renderer: Int = config.renderer,
        enableEeRecompiler: Boolean = config.enableEeRecompiler,
        enableIopRecompiler: Boolean = config.enableIopRecompiler,
        enableVu0Recompiler: Boolean = config.enableVu0Recompiler,
        enableVu1Recompiler: Boolean = config.enableVu1Recompiler,
        enableFastmem: Boolean = config.enableFastmem,
        enableMtvu: Boolean = config.mtvu,
        enableIopThread: Boolean = config.enableIopThread,
        enableVUAot: Boolean = config.enableVUAot,
        enableGsBackThread: Boolean = config.enableGsBackThread,
        autotestMode: Boolean = false,
        vu0FamilyMaskOverride: Int? = null,
        vu1FamilyMaskOverride: Int? = null
    ) {
        EmulatorBridge.applyRuntimeConfig(
            biosPath = config.biosPath,
            emulatorDataPath = config.emulatorDataPath,
            memoryCardSlot1 = config.memoryCardSlot1,
            memoryCardSlot2 = config.memoryCardSlot2,
            renderer = renderer,
            upscaleMultiplier = config.upscaleMultiplier,
            gpuDriverType = config.gpuDriverType,
            customDriverPath = config.customDriverPath,
            gpuHardwareProfile = config.gpuHardwareProfile,
            mediatekAngleOpenGl = config.mediatekAngleOpenGl,
            aspectRatio = config.aspectRatio,
            localMultiplayerMode = config.localMultiplayerMode,
            displayCrop = config.displayCrop,
            audioVolume = config.audioVolume,
            audioFastForwardVolume = config.audioFastForwardVolume,
            audioMuted = config.audioMuted,
            audioInterpolation = config.audioInterpolation,
            audioSyncMode = config.audioSyncMode,
            audioLightweightSpu2 = config.audioLightweightSpu2,
            audioBackend = config.audioBackend,
            audioBufferMs = config.audioBufferMs,
            audioOutputLatencyMs = config.audioOutputLatencyMs,
            audioMinimalOutputLatency = config.audioMinimalOutputLatency,
            enableEeRecompiler = enableEeRecompiler,
            enableIopRecompiler = enableIopRecompiler,
            enableVu0Recompiler = enableVu0Recompiler,
            enableVu1Recompiler = enableVu1Recompiler,
            eeFpuRoundMode = config.eeFpuRoundMode,
            vu0RoundMode = config.vu0RoundMode,
            vu1RoundMode = config.vu1RoundMode,
            eeFpuClampingMode = config.eeFpuClampingMode,
            vu0ClampingMode = config.vu0ClampingMode,
            vu1ClampingMode = config.vu1ClampingMode,
            enableGameFixes = config.enableGameFixes,
            autoGsHardwareFixes = config.autoGsHardwareFixes,
            eeTimingHack = config.eeTimingHack,
            enableFastmem = enableFastmem,
            waitLoopSpeedhack = config.waitLoopSpeedhack,
            intcStatSpeedhack = config.intcStatSpeedhack,
            vuFlagHack = config.vuFlagHack,
            instantVu1 = config.instantVu1,
            mtvu = enableMtvu,
            enableIopThread = enableIopThread,
            enableVUAot = enableVUAot,
            enableGsBackThread = enableGsBackThread,
            enableThreadPinning = config.enableThreadPinning,
            enableFastBoot = config.enableFastBoot,
            fastCdvd = config.fastCdvd,
            enableCheats = config.enableCheats,
            hwDownloadMode = config.hwDownloadMode,
            hwDownloadModeUserOverride = config.hwDownloadModeUserOverride,
            eeCycleRate = config.eeCycleRate,
            eeCycleSkip = config.eeCycleSkip,
            frameSkip = config.frameSkip,
            skipDuplicateFrames = config.skipDuplicateFrames,
            lowLatencyMode = config.lowLatencyMode,
            frameLimitEnabled = config.frameLimitEnabled,
            vSyncEnabled = config.vSyncEnabled,
            fastForwardSpeed = config.fastForwardSpeed,
            targetFps = config.targetFps,
            ntscFramerate = config.ntscFramerate,
            palFramerate = config.palFramerate,
            textureFiltering = config.textureFiltering,
            trilinearFiltering = config.trilinearFiltering,
            blendingAccuracy = config.blendingAccuracy,
            blendingAccuracyUserOverride = config.blendingAccuracyUserOverride,
            texturePreloading = config.texturePreloading,
            shaderChainEnabled = config.shaderChainEnabled,
            shaderChainPreset = config.shaderChainPreset,
            enableFxaa = config.enableFxaa,
            casMode = config.casMode,
            sgsrMode = config.sgsrMode,
            casSharpness = config.casSharpness,
            tvShader = config.tvShader,
            shadeBoostEnabled = config.shadeBoostEnabled,
            shadeBoostBrightness = config.shadeBoostBrightness,
            shadeBoostContrast = config.shadeBoostContrast,
            shadeBoostSaturation = config.shadeBoostSaturation,
            shadeBoostGamma = config.shadeBoostGamma,
            deinterlaceMode = config.deinterlaceMode,
            dithering = config.dithering,
            anisotropicFiltering = config.anisotropicFiltering,
            enableHwMipmapping = config.enableHwMipmapping,
            hwRov = config.hwRov,
            antiBlur = config.antiBlur,
            widescreenPatches = config.widescreenPatches,
            noInterlacingPatches = config.noInterlacingPatches,
            cpuSpriteRenderSize = config.cpuSpriteRenderSize,
            cpuSpriteRenderLevel = config.cpuSpriteRenderLevel,
            softwareClutRender = config.softwareClutRender,
            gpuTargetClutMode = config.gpuTargetClutMode,
            skipDrawStart = config.skipDrawStart,
            skipDrawEnd = config.skipDrawEnd,
            autoFlushHardware = config.autoFlushHardware,
            cpuFramebufferConversion = config.cpuFramebufferConversion,
            disableDepthConversion = config.disableDepthConversion,
            disableSafeFeatures = config.disableSafeFeatures,
            disableRenderFixes = config.disableRenderFixes,
            preloadFrameData = config.preloadFrameData,
            disablePartialInvalidation = config.disablePartialInvalidation,
            textureInsideRt = config.textureInsideRt,
            readTargetsOnClose = config.readTargetsOnClose,
            estimateTextureRegion = config.estimateTextureRegion,
            gpuPaletteConversion = config.gpuPaletteConversion,
            halfPixelOffset = config.halfPixelOffset,
            nativeScaling = config.nativeScaling,
            roundSprite = config.roundSprite,
            bilinearUpscale = config.bilinearUpscale,
            textureOffsetX = config.textureOffsetX,
            textureOffsetY = config.textureOffsetY,
            alignSprite = config.alignSprite,
            mergeSprite = config.mergeSprite,
            forceEvenSpritePosition = config.forceEvenSpritePosition,
            nativePaletteDraw = config.nativePaletteDraw,
            pressureModifierAmount = config.pressureModifierAmount,
            autotestMode = autotestMode,
            fpuCorrectAddSub = config.fpuCorrectAddSub,
            dev9EthernetEnabled = config.dev9EthernetEnabled,
            dev9EthernetDevice = config.dev9EthernetDevice,
            dev9InterceptDhcp = config.dev9InterceptDhcp,
            dev9Dns1Mode = config.dev9Dns1Mode,
            dev9Dns1 = config.dev9Dns1,
            dev9Dns2Mode = config.dev9Dns2Mode,
            dev9Dns2 = config.dev9Dns2,
            dev9LogDhcp = config.dev9LogDhcp,
            dev9LogDns = config.dev9LogDns,
            dev9LocalLinkMode = config.dev9LocalLinkMode,
            dev9LocalLinkAddress = config.dev9LocalLinkAddress,
            dev9LocalLinkPort = config.dev9LocalLinkPort,
            dev9LocalLinkPeerId = config.dev9LocalLinkPeerId,
            dev9LocalLinkRoomCode = config.dev9LocalLinkRoomCode,
            vu0FamilyMaskOverride = vu0FamilyMaskOverride,
            vu1FamilyMaskOverride = vu1FamilyMaskOverride
        )
    }

    private suspend fun loadLaunchConfig(): EmulationLaunchConfig {
        val profile = withContext(Dispatchers.IO) {
            activePerGameKey()?.let(perGameSettingsRepository::get)
        }
        val ensuredAssignments = memoryCardRepository.ensureDefaultCardsAssigned()
        val settings = preferences.settingsSnapshot.first()
        // Optional light-gun USB peripheral for disc-based games. Arcade manifests
        // still override these values with their own USB configuration.
        EmulatorBridge.setSetting(
            "USB1",
            "Type",
            "string",
            if (settings.usbPort1Device == AppPreferences.USB_DEVICE_GUNCON2) "guncon2" else "None"
        )
        EmulatorBridge.setSetting(
            "USB2",
            "Type",
            "string",
            if (settings.usbPort2Device == AppPreferences.USB_DEVICE_GUNCON2) "guncon2" else "None"
        )
        val savedGpuDriverType = settings.gpuDriverType
        val savedCustomDriverPath = settings.customDriverPath
        val resolvedCustomDriverPath = if (savedGpuDriverType == 1) {
            GpuDriverManager(getApplication()).resolveUsableDriverPath(savedCustomDriverPath)
        } else {
            null
        }
        val resolvedGpuDriverType = if (savedGpuDriverType == 1 && !resolvedCustomDriverPath.isNullOrBlank()) 1 else 0
        if (savedGpuDriverType == 1 && resolvedGpuDriverType == 1 && resolvedCustomDriverPath != savedCustomDriverPath) {
            preferences.setCustomDriverPath(resolvedCustomDriverPath)
        }
        val mergedConfig = EmulationLaunchConfig(
            performanceProfile = settings.performanceProfile,
            biosPath = settings.biosPath,
            emulatorDataPath = settings.emulatorDataPath,
            memoryCardSlot1 = ensuredAssignments.slot1,
            memoryCardSlot2 = ensuredAssignments.slot2,
            renderer = settings.renderer,
            upscaleMultiplier = settings.upscaleMultiplier,
            gpuDriverType = resolvedGpuDriverType,
            customDriverPath = resolvedCustomDriverPath,
            gpuHardwareProfile = settings.gpuHardwareProfile,
            mediatekAngleOpenGl = settings.mediatekAngleOpenGl,
            aspectRatio = settings.aspectRatio,
            localMultiplayerMode = settings.localMultiplayerMode,
            displayCrop = settings.displayCrop,
            audioVolume = settings.audioVolume,
            audioFastForwardVolume = settings.audioFastForwardVolume,
            audioMuted = settings.audioMuted,
            audioInterpolation = settings.audioInterpolation,
            audioSyncMode = settings.audioSyncMode,
            audioLightweightSpu2 = settings.audioLightweightSpu2,
            audioBackend = settings.audioBackend,
            audioBufferMs = settings.audioBufferMs,
            audioOutputLatencyMs = settings.audioOutputLatencyMs,
            audioMinimalOutputLatency = settings.audioMinimalOutputLatency,
            enableEeRecompiler = settings.enableEeRecompiler,
            enableIopRecompiler = settings.enableIopRecompiler,
            enableVu0Recompiler = settings.enableVu0Recompiler,
            enableVu1Recompiler = settings.enableVu1Recompiler,
            enableFastmem = settings.enableFastmem,
            eeFpuRoundMode = settings.eeFpuRoundMode,
            vu0RoundMode = settings.vu0RoundMode,
            vu1RoundMode = settings.vu1RoundMode,
            eeFpuClampingMode = settings.eeFpuClampingMode,
            vu0ClampingMode = settings.vu0ClampingMode,
            vu1ClampingMode = settings.vu1ClampingMode,
            enableGameFixes = settings.enableGameFixes,
            autoGsHardwareFixes = settings.autoGsHardwareFixes,
            eeTimingHack = settings.enableEeTimingHack,
            waitLoopSpeedhack = settings.enableWaitLoopSpeedhack,
            intcStatSpeedhack = settings.enableIntcStatSpeedhack,
            vuFlagHack = settings.enableVuFlagHack,
            instantVu1 = settings.enableInstantVu1,
            mtvu = settings.enableMtvu,
            enableIopThread = settings.enableIopThread,
            enableVUAot = settings.enableVUAot,
            enableGsBackThread = settings.enableGsBackThread,
            enableThreadPinning = settings.enableThreadPinning,
            fastCdvd = settings.enableFastCdvd,
            enableFastBoot = settings.enableFastBoot,
            enableCheats = settings.enableCheats,
            hwDownloadMode = settings.hwDownloadMode,
            hwDownloadModeUserOverride = settings.hwDownloadModeUserOverride,
            eeCycleRate = settings.eeCycleRate,
            eeCycleSkip = settings.eeCycleSkip,
            frameSkip = settings.frameSkip,
            skipDuplicateFrames = settings.skipDuplicateFrames,
            lowLatencyMode = settings.lowLatencyMode,
            frameLimitEnabled = settings.frameLimitEnabled,
            vSyncEnabled = settings.vSyncEnabled,
            fastForwardSpeed = settings.fastForwardSpeed,
            targetFps = settings.targetFps,
            ntscFramerate = settings.ntscFramerate,
            palFramerate = settings.palFramerate,
            textureFiltering = settings.textureFiltering,
            trilinearFiltering = settings.trilinearFiltering,
            blendingAccuracy = settings.blendingAccuracy,
            blendingAccuracyUserOverride = settings.blendingAccuracyUserOverride,
            texturePreloading = settings.texturePreloading,
            shaderChainEnabled = settings.shaderChainEnabled,
            shaderChainPreset = settings.shaderChainPreset,
            enableFxaa = settings.enableFxaa,
            casMode = settings.casMode,
            sgsrMode = settings.sgsrMode,
            casSharpness = settings.casSharpness,
            tvShader = settings.tvShader,
            shadeBoostEnabled = settings.shadeBoostEnabled,
            shadeBoostBrightness = settings.shadeBoostBrightness,
            shadeBoostContrast = settings.shadeBoostContrast,
            shadeBoostSaturation = settings.shadeBoostSaturation,
            shadeBoostGamma = settings.shadeBoostGamma,
            deinterlaceMode = settings.deinterlaceMode,
            dithering = settings.dithering,
            anisotropicFiltering = settings.anisotropicFiltering,
            enableHwMipmapping = settings.enableHwMipmapping,
            hwRov = settings.hwRov,
            antiBlur = settings.antiBlur,
            widescreenPatches = settings.enableWidescreenPatches,
            noInterlacingPatches = settings.enableNoInterlacingPatches,
            cpuSpriteRenderSize = settings.cpuSpriteRenderSize,
            cpuSpriteRenderLevel = settings.cpuSpriteRenderLevel,
            softwareClutRender = settings.softwareClutRender,
            gpuTargetClutMode = settings.gpuTargetClutMode,
            skipDrawStart = settings.skipDrawStart,
            skipDrawEnd = settings.skipDrawEnd,
            autoFlushHardware = settings.autoFlushHardware,
            cpuFramebufferConversion = settings.cpuFramebufferConversion,
            disableDepthConversion = settings.disableDepthConversion,
            disableSafeFeatures = settings.disableSafeFeatures,
            disableRenderFixes = settings.disableRenderFixes,
            preloadFrameData = settings.preloadFrameData,
            disablePartialInvalidation = settings.disablePartialInvalidation,
            textureInsideRt = settings.textureInsideRt,
            readTargetsOnClose = settings.readTargetsOnClose,
            estimateTextureRegion = settings.estimateTextureRegion,
            gpuPaletteConversion = settings.gpuPaletteConversion,
            halfPixelOffset = settings.halfPixelOffset,
            nativeScaling = settings.nativeScaling,
            roundSprite = settings.roundSprite,
            bilinearUpscale = settings.bilinearUpscale,
            textureOffsetX = settings.textureOffsetX,
            textureOffsetY = settings.textureOffsetY,
            alignSprite = settings.alignSprite,
            mergeSprite = settings.mergeSprite,
            forceEvenSpritePosition = settings.forceEvenSpritePosition,
            nativePaletteDraw = settings.nativePaletteDraw,
            pressureModifierAmount = settings.pressureModifierAmount,
            fpuCorrectAddSub = settings.fpuCorrectAddSub,
            dev9EthernetEnabled = settings.dev9EthernetEnabled,
            dev9EthernetDevice = settings.dev9EthernetDevice,
            dev9InterceptDhcp = settings.dev9InterceptDhcp,
            dev9Dns1Mode = settings.dev9Dns1Mode,
            dev9Dns1 = settings.dev9Dns1,
            dev9Dns2Mode = settings.dev9Dns2Mode,
            dev9Dns2 = settings.dev9Dns2,
            dev9LogDhcp = settings.dev9LogDhcp,
            dev9LogDns = settings.dev9LogDns,
            dev9LocalLinkMode = settings.dev9LocalLinkMode,
            dev9LocalLinkAddress = settings.dev9LocalLinkAddress,
            dev9LocalLinkPort = settings.dev9LocalLinkPort,
            dev9LocalLinkPeerId = settings.dev9LocalLinkPeerId,
            dev9LocalLinkRoomCode = settings.dev9LocalLinkRoomCode
        ).applyProfile(profile)
        val availableCardNames = memoryCardRepository.listCards().mapTo(HashSet()) { it.name }
        val validatedMemoryCardSlot1 = validatePerGameMemoryCardName(
            selected = mergedConfig.memoryCardSlot1,
            fallback = ensuredAssignments.slot1,
            availableCards = availableCardNames
        )
        val validatedMemoryCardSlot2 = validatePerGameMemoryCardName(
            selected = mergedConfig.memoryCardSlot2,
            fallback = ensuredAssignments.slot2,
            availableCards = availableCardNames
        ).takeUnless { it.equals(validatedMemoryCardSlot1, ignoreCase = true) }
        val mergedConfigWithCards = mergedConfig.copy(
            memoryCardSlot1 = validatedMemoryCardSlot1,
            memoryCardSlot2 = validatedMemoryCardSlot2
        )
        val mergedDriverPath = if (mergedConfigWithCards.gpuDriverType == 1) {
            GpuDriverManager(getApplication()).resolveUsableDriverPath(mergedConfigWithCards.customDriverPath)
        } else {
            null
        }
        return mergedConfigWithCards.copy(
            gpuDriverType = if (mergedConfigWithCards.gpuDriverType == 1 && !mergedDriverPath.isNullOrBlank()) 1 else 0,
            customDriverPath = mergedDriverPath
        )
    }

    private suspend fun loadLiveRuntimeSnapshot(): LiveRuntimeSnapshot {
        val profile = withContext(Dispatchers.IO) {
            activePerGameKey()?.let(perGameSettingsRepository::get)
        }
        val settings = preferences.settingsSnapshot.first()
        val frameGeneration = frameGenerationManager.snapshot()
        return LiveRuntimeSnapshot(
            showFps = settings.showFps,
            fpsOverlayMode = settings.fpsOverlayMode,
            confirmSaveLoadActions = settings.confirmSaveLoadActions,
            backButtonExitsGame = settings.backButtonExitsGame,
            renderer = settings.renderer,
            frameGenerationReady = frameGeneration.isConfigured,
            frameGenerationEnabled = frameGeneration.settings.enabled,
            frameGenerationMultiplier = frameGeneration.settings.multiplier,
            frameGenerationPerformance = frameGeneration.settings.performanceMode,
            frameGenerationFlowScale = frameGeneration.settings.flowScalePercent,
            frameGenerationTargetRate = frameGeneration.settings.targetRefreshRate,
            upscale = settings.upscaleMultiplier,
            aspectRatio = settings.aspectRatio,
            localMultiplayerMode = settings.localMultiplayerMode,
            displayCrop = settings.displayCrop,
            performancePreset = settings.performancePreset,
            enableInstantVu1 = settings.enableInstantVu1,
            enableMtvu = settings.enableMtvu,
            enableIopThread = settings.enableIopThread,
            enableVUAot = settings.enableVUAot,
            enableGsBackThread = settings.enableGsBackThread,
            enableThreadPinning = settings.enableThreadPinning,
            enableFastCdvd = settings.enableFastCdvd,
            enableFastBoot = settings.enableFastBoot,
            enableCheats = settings.enableCheats,
            hwDownloadMode = settings.hwDownloadMode,
            hwDownloadModeUserOverride = settings.hwDownloadModeUserOverride,
            eeCycleRate = settings.eeCycleRate,
            eeCycleSkip = settings.eeCycleSkip,
            frameSkip = settings.frameSkip,
            skipDuplicateFrames = settings.skipDuplicateFrames,
            lowLatencyMode = settings.lowLatencyMode,
            frameLimitEnabled = settings.frameLimitEnabled,
            fastForwardSpeed = settings.fastForwardSpeed,
            racingMode = settings.racingMode,
            stickyButtons = settings.stickyButtons,
            touchscreenRightStick = settings.touchscreenRightStick,
            touchscreenRightStickSensitivity = settings.touchscreenRightStickSensitivity,
            touchscreenLeftStick = settings.touchscreenLeftStick,
            touchscreenLeftStickSensitivity = settings.touchscreenLeftStickSensitivity,
            touchHaptics = settings.touchHaptics,
            stickToggleTarget = settings.stickToggleTarget,
            touchHapticsPreset = settings.touchHapticsPreset,
            touchHapticsStrength = settings.touchHapticsStrength,
            touchControlVisualStyle = settings.touchControlVisualStyle,
            touchControlPressEffect = settings.touchControlPressEffect,
            gyroMode = settings.gyroMode,
            gyroSensitivity = settings.gyroSensitivity,
            gyroSmoothing = settings.gyroSmoothing,
            gyroInvertX = settings.gyroInvertX,
            gyroInvertY = settings.gyroInvertY,
            gyroStickTarget = settings.gyroStickTarget,
            lightGunAim = settings.lightGunAim,
            lightGunCursorEnabled = settings.lightGunCursorEnabled,
            gamepadRightStickUpToR2 = settings.gamepadRightStickUpToR2,
            gamepadRightStickDownToL2 = settings.gamepadRightStickDownToL2,
            gamepadButtonHaptics = settings.gamepadButtonHaptics,
            gamepadStickDeadzone = settings.gamepadStickDeadzone,
            gamepadLeftStickSensitivity = settings.gamepadLeftStickSensitivity,
            gamepadRightStickSensitivity = settings.gamepadRightStickSensitivity,
            gamepadLeftStickNegativeDeadzone = settings.gamepadLeftStickNegativeDeadzone,
            gamepadRightStickNegativeDeadzone = settings.gamepadRightStickNegativeDeadzone,
            gamepadLeftStickAntiDeadzone = settings.gamepadLeftStickAntiDeadzone,
            gamepadRightStickAntiDeadzone = settings.gamepadRightStickAntiDeadzone,
            gamepadLeftStickCurve = settings.gamepadLeftStickCurve,
            gamepadRightStickCurve = settings.gamepadRightStickCurve,
            gamepadBindingsByPad = settings.gamepadBindingsByPad,
            pressureModifierAmount = settings.pressureModifierAmount,
            autoSaveOnExit = false,
            autoLoadOnStart = false,
            targetFps = settings.targetFps,
            ntscFramerate = settings.ntscFramerate,
            palFramerate = settings.palFramerate,
            textureFiltering = settings.textureFiltering,
            trilinearFiltering = settings.trilinearFiltering,
            blendingAccuracy = settings.blendingAccuracy,
            blendingAccuracyUserOverride = settings.blendingAccuracyUserOverride,
            texturePreloading = settings.texturePreloading,
            enableFxaa = settings.enableFxaa,
            casMode = settings.casMode,
            sgsrMode = settings.sgsrMode,
            casSharpness = settings.casSharpness,
            tvShader = settings.tvShader,
            shadeBoostEnabled = settings.shadeBoostEnabled,
            shadeBoostBrightness = settings.shadeBoostBrightness,
            shadeBoostContrast = settings.shadeBoostContrast,
            shadeBoostSaturation = settings.shadeBoostSaturation,
            shadeBoostGamma = settings.shadeBoostGamma,
            anisotropicFiltering = settings.anisotropicFiltering,
            enableHwMipmapping = settings.enableHwMipmapping,
            antiBlur = settings.antiBlur,
            deinterlaceMode = settings.deinterlaceMode,
            dithering = settings.dithering,
            widescreenPatches = settings.enableWidescreenPatches,
            noInterlacingPatches = settings.enableNoInterlacingPatches,
            cpuSpriteRenderSize = settings.cpuSpriteRenderSize,
            cpuSpriteRenderLevel = settings.cpuSpriteRenderLevel,
            softwareClutRender = settings.softwareClutRender,
            gpuTargetClutMode = settings.gpuTargetClutMode,
            skipDrawStart = settings.skipDrawStart,
            skipDrawEnd = settings.skipDrawEnd,
            autoFlushHardware = settings.autoFlushHardware,
            cpuFramebufferConversion = settings.cpuFramebufferConversion,
            disableDepthConversion = settings.disableDepthConversion,
            disableSafeFeatures = settings.disableSafeFeatures,
            disableRenderFixes = settings.disableRenderFixes,
            preloadFrameData = settings.preloadFrameData,
            disablePartialInvalidation = settings.disablePartialInvalidation,
            textureInsideRt = settings.textureInsideRt,
            readTargetsOnClose = settings.readTargetsOnClose,
            estimateTextureRegion = settings.estimateTextureRegion,
            gpuPaletteConversion = settings.gpuPaletteConversion,
            halfPixelOffset = settings.halfPixelOffset,
            nativeScaling = settings.nativeScaling,
            roundSprite = settings.roundSprite,
            bilinearUpscale = settings.bilinearUpscale,
            textureOffsetX = settings.textureOffsetX,
            textureOffsetY = settings.textureOffsetY,
            alignSprite = settings.alignSprite,
            mergeSprite = settings.mergeSprite,
            forceEvenSpritePosition = settings.forceEvenSpritePosition,
            nativePaletteDraw = settings.nativePaletteDraw
        ).applyProfile(profile)
    }

    /** The cheat file names [refreshAvailableCheats] looks up for the current game, best match first. */
    private fun currentCheatLookupKeys(): List<String> {
        val serial = currentGameSerial.trim()
        val crc = currentGameCrc.trim()
        val title = currentGameTitle.trim().takeIf { it.isNotBlank() && it != "PlayStation 2 BIOS" }
        return buildList {
            _uiState.value.cheatsGameKey?.takeIf { it.isNotBlank() }?.let(::add)
            if (serial.isNotBlank() && crc.isNotBlank()) add("${serial}_$crc")
            if (crc.isNotBlank()) add(crc)
            if (serial.isNotBlank()) add(serial)
            title?.let(::add)
        }
    }

    /**
     * Re-reads the game's cheats only when their files changed since the last read (plan B4): the cheat
     * manager can change them while the game runs, but opening the menu must not re-parse them, re-sync
     * them and reload the core's patches every time.
     */
    private fun refreshAvailableCheatsIfChanged() {
        val keys = currentCheatLookupKeys()
        if (keys.isEmpty()) return
        viewModelScope.launch(Dispatchers.IO) {
            if (!cheatsStamp.isCurrent(cheatRepository.configStamp(keys))) refreshAvailableCheats()
        }
    }

    override fun refreshAvailableCheats() {
        val serial = currentGameSerial.trim()
        val crc = currentGameCrc.trim()
        val previousKey = _uiState.value.cheatsGameKey
        val cheatsEnabled = _uiState.value.enableCheats
        val keys = currentCheatLookupKeys()
        if (keys.isEmpty()) return
        viewModelScope.launch(Dispatchers.IO) {
            val stamp = cheatRepository.configStamp(keys)
            val config = cheatRepository.getGameConfig(
                gameKeys = keys,
                serial = serial,
                crc = crc.takeIf { it.isNotBlank() }
            )
            _uiState.value = _uiState.value.copy(
                cheatsGameKey = config?.gameKey,
                availableCheats = config?.blocks.orEmpty()
            )
            if (cheatsEnabled) {
                if (config != null) {
                    syncCheatsForCurrentGame(config.gameKey)
                } else if (previousKey != null) {
                    syncCheatsForCurrentGame(previousKey)
                }
                val _ = runCatching { EmulatorBridge.reloadPatches() }
            }
            // Syncing rewrites the cheat state, so the stamp is taken again for the files as they are now.
            cheatsStamp.record(if (cheatsEnabled) cheatRepository.configStamp(currentCheatLookupKeys()) else stamp)
        }
    }

    private fun refreshCurrentGameCheats(
        metadata: com.sbro.emucorex.core.GameMetadata,
        cheatsEnabled: Boolean = _uiState.value.enableCheats
    ) {
        val serial = metadata.serial.orEmpty()
        val crc = metadata.serialWithCrc.extractCrc()
        val config = cheatRepository.getGameConfig(
            gameKeys = cheatLookupKeys(metadata),
            serial = serial,
            crc = crc
        )
        _uiState.value = _uiState.value.copy(
            cheatsGameKey = config?.gameKey,
            availableCheats = config?.blocks.orEmpty()
        )
        if (config != null && cheatsEnabled) {
            cheatRepository.syncActiveCheats(config.gameKey, serial, crc)
        }
    }

    private fun syncCheatsForCurrentGame(gameKeyOverride: String? = null) {
        val gameKey = gameKeyOverride ?: _uiState.value.cheatsGameKey ?: return
        cheatRepository.syncActiveCheats(
            gameKey = gameKey,
            serial = currentGameSerial.takeIf { it.isNotBlank() },
            crc = currentGameCrc.takeIf { it.isNotBlank() }
        )
    }

    private fun cheatLookupKeys(metadata: com.sbro.emucorex.core.GameMetadata): List<String> {
        val keys = linkedSetOf<String>()
        metadata.serialWithCrc?.trim()?.takeIf { it.isNotBlank() }?.let(keys::add)
        metadata.serialWithCrc.extractSerialAndCrcKey()?.let(keys::add)
        metadata.serialWithCrc.extractCrc()?.let(keys::add)
        metadata.serial?.trim()?.takeIf { it.isNotBlank() }?.let(keys::add)
        metadata.title.trim().takeIf { it.isNotBlank() }?.let(keys::add)
        return keys.toList()
    }

    override fun nextSlot() = setSlot(_uiState.value.currentSlot + 1)

    override fun prevSlot() = setSlot(_uiState.value.currentSlot - 1)

    override fun refreshGpuDriverCatalog() = refreshGpuDriverBrowser(forceCatalog = true)

    fun setSlot(slot: Int) {
        val state = _uiState.value
        val normalized = normalizeManualSaveSlot(slot)
        _uiState.value = if (normalized != state.currentSlot) {
            // Do not show the previous slot's availability while its replacement loads.
            _saveSlotMetadata.value = _saveSlotMetadata.value.copy(
                currentSlotLastModified = 0L,
                currentSlotPreviewPath = null
            )
            state.copy(currentSlot = normalized)
        } else {
            state
        }
        refreshSaveStateMetadata()
    }

    private fun normalizeSaveSlot(slot: Int): Int = slot.coerceIn(AUTO_SAVE_SLOT, 10)

    private fun normalizeManualSaveSlot(slot: Int): Int = slot.coerceIn(1, 10)

    override fun setAutoSaveEnabled(enabled: Boolean) {
        mutateInterfaceSettings(persistGlobal = { preferences.setAutoSaveEnabled(enabled) }) {
            it.copy(autoSaveEnabled = enabled)
        }
    }

    override fun setAutoSaveIntervalMinutes(value: Int) {
        mutateInterfaceSettings(persistGlobal = { preferences.setAutoSaveIntervalMinutes(value) }) {
            it.copy(autoSaveIntervalMinutes = value)
        }
    }

    override fun setAutoSaveOnExit(enabled: Boolean) {
        mutateRuntimeSettings { it.copy(autoSaveOnExit = enabled) }
    }

    override fun setAutoLoadOnStart(enabled: Boolean) {
        mutateRuntimeSettings { it.copy(autoLoadOnStart = enabled) }
    }

    private data class SaveStatePreviewMetadata(
        val currentFile: File?,
        val currentModified: Long,
        val autoFile: File?,
        val autoModified: Long
    )

    private fun refreshSaveStateMetadata() {
        // Serialize refresh ownership on Main, including calls from save/load workers.
        viewModelScope.launch(Dispatchers.Main.immediate) {
            savePreviewJob?.cancel()
            val path = currentGamePath
            val slot = _uiState.value.currentSlot
            val serial = currentGameSerial
            val crc = currentGameCrc
            fun isCurrentScope() = currentGamePath == path && _uiState.value.currentSlot == slot &&
                currentGameSerial == serial && currentGameCrc == crc
            if (path.isNullOrBlank()) {
                _saveSlotMetadata.value = SaveSlotMetadata()
                return@launch
            }

            savePreviewJob = viewModelScope.launch preview@{
                val metadata = withContext(Dispatchers.IO) {
                    val currentFile = resolveSaveStateFile(path, slot)?.takeIf { it.exists() }
                    val autoFile = resolveSaveStateFile(path, AUTO_SAVE_SLOT)?.takeIf { it.exists() }
                    SaveStatePreviewMetadata(
                        currentFile, currentFile?.lastModified() ?: 0L,
                        autoFile, autoFile?.lastModified() ?: 0L
                    )
                }
                if (!isCurrentScope()) return@preview
                _saveSlotMetadata.value = _saveSlotMetadata.value.copy(
                    currentSlotLastModified = metadata.currentModified,
                    autoSaveLastModified = metadata.autoModified
                )
                val previews = withContext(Dispatchers.IO) {
                    val currentPreview = metadata.currentFile?.let { file ->
                        runCatching { saveStateRepository.getPreviewImagePath(file) }.getOrNull()
                    }
                    ensureActive()
                    val autoPreview = metadata.autoFile?.let { file ->
                        runCatching { saveStateRepository.getPreviewImagePath(file) }.getOrNull()
                    }
                    currentPreview to autoPreview
                }
                // Cancellation and scope checks keep an old game/slot from publishing late.
                if (!isCurrentScope()) return@preview
                _saveSlotMetadata.value = _saveSlotMetadata.value.copy(
                    currentSlotPreviewPath = previews.first,
                    autoSavePreviewPath = previews.second
                )
            }
        }
    }

    /** Every manual slot with its time and picture, for the second display's save gallery. */
    internal suspend fun companionSaveSlots(): List<CompanionSaveSlot> = withContext(Dispatchers.IO) {
        val path = currentGamePath ?: return@withContext emptyList()
        (1..10).map { slot ->
            val file = resolveSaveStateFile(path, slot)?.takeIf { it.exists() }
            CompanionSaveSlot(
                slot = slot,
                modified = file?.lastModified() ?: 0L,
                previewPath = file?.let { runCatching { saveStateRepository.getPreviewImagePath(it) }.getOrNull() }
            )
        }
    }

    private fun saveStateLastModified(gamePath: String, slot: Int): Long {
        val file = resolveSaveStateFile(gamePath, slot) ?: return 0L
        return file.takeIf { it.exists() }?.lastModified() ?: 0L
    }

    private suspend fun waitForSaveStateUpdate(gamePath: String, slot: Int, previousModified: Long): Boolean {
        val statePath = runCatching { NativeApp.getSaveStatePathForFile(gamePath, slot) }.getOrNull()
            ?: return false
        val fallbackFile = File(statePath)
        repeat(40) {
            val file = resolveSaveStateFile(gamePath, slot) ?: fallbackFile
            val modified = file.takeIf { it.exists() }?.lastModified() ?: 0L
            if (modified > 0L && modified != previousModified) {
                return true
            }
            delay(250.milliseconds)
        }
        // A file that already existed before this save (unchanged timestamp) is not
        // proof of success; only a new or updated state counts.
        val finalFile = resolveSaveStateFile(gamePath, slot) ?: fallbackFile
        val finalModified = finalFile.takeIf { it.exists() }?.lastModified() ?: 0L
        return finalModified > 0L && (previousModified <= 0L || finalModified > previousModified)
    }

    private fun resolveSaveStateFile(gamePath: String, slot: Int): File? {
        val nativeFile = runCatching { NativeApp.getSaveStatePathForFile(gamePath, slot) }
            .getOrNull()
            ?.takeIf { it.isNotBlank() }
            ?.let(::File)
        if (nativeFile?.exists() == true) return nativeFile
        return findSaveStateFileForCurrentGame(slot) ?: nativeFile
    }

    private fun findSaveStateFileForCurrentGame(slot: Int): File? {
        val targetSerial = currentGameSerial.normalizeSaveSerialKey() ?: return null
        val targetCrc = currentGameCrc.trim().uppercase(Locale.ROOT)
        val matches = EmulatorStorage.saveStatesDir(getApplication(), preferences.getEmulatorDataPathSync())
            .listFiles()
            .orEmpty()
            .mapNotNull { file ->
                if (!file.isFile) return@mapNotNull null
                val parsed = SAVE_STATE_FILE_REGEX.matchEntire(file.name) ?: return@mapNotNull null
                val fileSlot = parsed.groupValues[3].toIntOrNull() ?: return@mapNotNull null
                if (fileSlot != slot) return@mapNotNull null
                val fileSerial = parsed.groupValues[1].normalizeSaveSerialKey() ?: return@mapNotNull null
                if (fileSerial != targetSerial) return@mapNotNull null
                val fileCrc = parsed.groupValues[2].uppercase(Locale.ROOT)
                file to fileCrc
            }
        if (matches.isEmpty()) return null
        return matches
            .filter { (_, fileCrc) -> targetCrc.isNotBlank() && fileCrc == targetCrc }
            .map { it.first }
            .maxByOrNull { it.lastModified() }
            ?: matches
                .map { it.first }
                .maxByOrNull { it.lastModified() }
    }

    fun quickSave() {
        val slot = _uiState.value.currentSlot
        viewModelScope.launch(Dispatchers.IO) {
            val path = currentGamePath
            val previousModified = path?.let { saveStateLastModified(it, slot) } ?: 0L
            _uiState.value = _uiState.value.copy(
                isActionInProgress = true,
                actionLabel = "saving"
            )
            val scheduled = lifecycleMutex.withLock {
                if (isShuttingDown) {
                    false
                } else {
                    try {
                        EmulatorBridge.saveState(slot)
                    } catch (_: Exception) { false }
                }
            }
            val success = scheduled && path != null && waitForSaveStateUpdate(path, slot, previousModified)
            _uiState.value = _uiState.value.copy(
                isActionInProgress = false,
                actionLabel = null,
                toastMessage = if (success) "saved" else "save_failed"
            )
            if (success) {
                refreshSaveStateMetadata()
            }
            AppAnalytics.logSaveStateAction(action = "save", automatic = false, success = success)
            delay(2000.milliseconds)
            if (_uiState.value.toastMessage == "saved" || _uiState.value.toastMessage == "save_failed") {
                _uiState.value = _uiState.value.copy(toastMessage = null)
            }
        }
    }

    fun quickLoad() {
        val slot = _uiState.value.currentSlot
        viewModelScope.launch(Dispatchers.IO) {
            if (isRetroAchievementsHardcoreRestricted()) {
                showHardcoreBlockedToast()
                return@launch
            }

            _uiState.value = _uiState.value.copy(
                isActionInProgress = true,
                actionLabel = "loading"
            )
            val success = lifecycleMutex.withLock {
                if (isShuttingDown) {
                    false
                } else {
                    try {
                        EmulatorBridge.loadState(slot)
                    } catch (_: Exception) { false }
                }
            }
            AppAnalytics.logSaveStateAction(action = "load", automatic = false, success = success)
            _uiState.value = _uiState.value.copy(
                isActionInProgress = false,
                actionLabel = null,
                toastMessage = if (success) "loaded" else null
            )
            delay(2000.milliseconds)
            _uiState.value = _uiState.value.copy(toastMessage = null)
        }
    }

    fun loadAutoSave() {
        viewModelScope.launch(Dispatchers.IO) {
            if (isRetroAchievementsHardcoreRestricted()) {
                showHardcoreBlockedToast()
                return@launch
            }

            _uiState.value = _uiState.value.copy(
                isActionInProgress = true,
                actionLabel = "loading"
            )
            val success = lifecycleMutex.withLock {
                if (isShuttingDown) {
                    false
                } else {
                    try {
                        EmulatorBridge.loadState(AUTO_SAVE_SLOT)
                    } catch (_: Exception) { false }
                }
            }
            AppAnalytics.logSaveStateAction(action = "load", automatic = true, success = success)
            _uiState.value = _uiState.value.copy(
                isActionInProgress = false,
                actionLabel = null,
                toastMessage = if (success) "loaded" else null
            )
            delay(2000.milliseconds)
            _uiState.value = _uiState.value.copy(toastMessage = null)
        }
    }

    private suspend fun tryAutoLoadOnStart(): Boolean {
        val path = currentGamePath ?: return false
        if (!_uiState.value.autoLoadOnStart || saveStateLastModified(path, AUTO_SAVE_SLOT) <= 0L) {
            return false
        }
        if (isRetroAchievementsHardcoreRestricted()) {
            showHardcoreBlockedToast()
            return false
        }

        _uiState.value = _uiState.value.copy(
            isActionInProgress = true,
            actionLabel = "loading",
            statusMessage = "status_loading_state"
        )
        val success = lifecycleMutex.withLock {
            if (isShuttingDown || !_uiState.value.isRunning) {
                false
            } else {
                try {
                    EmulatorBridge.loadState(AUTO_SAVE_SLOT)
                } catch (_: Exception) {
                    false
                }
            }
        }
        AppAnalytics.logSaveStateAction(action = "load", automatic = true, success = success)
        _uiState.value = _uiState.value.copy(
            isActionInProgress = false,
            actionLabel = null,
            statusMessage = if (success) "status_running" else null,
            toastMessage = if (success) "loaded" else "load_failed"
        )
        refreshSaveStateMetadata()
        delay(2000.milliseconds)
        if (_uiState.value.statusMessage == "status_running") {
            _uiState.value = _uiState.value.copy(statusMessage = null)
        }
        if (_uiState.value.toastMessage == "loaded" || _uiState.value.toastMessage == "load_failed") {
            _uiState.value = _uiState.value.copy(toastMessage = null)
        }
        return success
    }

    fun stopEmulation(onExit: (() -> Unit)? = null) {
        if (!stopDispatched.compareAndSet(false, true)) return
        cancelPendingStart = true
        abortPendingShaderPreparation()
        pausedForBackground = false
        // Process scope: clearing the ViewModel must not cancel the exit autosave/shutdown.
        EmulationExitCoordinator.launchTracked {
            drainSettingsWork()
            cleanupPendingShaderPreparation()
            if (_uiState.value.autoSaveOnExit && currentGamePath != null) {
                saveAutoSaveSlot(
                    allowWhileMenu = true,
                    allowPaused = true,
                    showActionProgress = true
                )
            }
            cachePendingPlayTime()
            performShutdown()
            syncCachedPlayTimeInBackground()
            if (onExit != null) {
                withContext(Dispatchers.Main) {
                    // The route may already be gone (system back during exit); never navigate twice.
                    if (!viewModelCleared) onExit.invoke()
                }
            }
        }
    }

    fun onHostBackgrounded() {
        viewModelScope.launch(Dispatchers.Main.immediate) {
            hostInBackground = true
            // Process death in the background must not lose the minute since the last heartbeat.
            playTimeSessionTracker.flush(_activePlayTimeMs.value)
            flushProfileWrites()
            val state = _uiState.value
            if (!state.isRunning || state.isStarting || isShuttingDown) {
                return@launch
            }
            if (state.isPaused || state.showMenu) {
                synchronizePauseState()
                return@launch
            }
            pausedForBackground = true
            _uiState.update { it.copy(isPaused = true) }
            DiscordIntegration.setPaused(true)
            updateCrashContext(launchState = "paused")
            synchronizePauseState()
            viewModelScope.launch(Dispatchers.IO) { syncPendingPlayTime(forceCloud = false) }
        }
    }

    fun onHostForegrounded() {
        viewModelScope.launch(Dispatchers.Main.immediate) {
            val wasInBackground = hostInBackground
            hostInBackground = false
            val state = _uiState.value
            if ((!wasInBackground && !pausedForBackground) || !state.isRunning || state.isStarting || isShuttingDown) {
                return@launch
            }
            if (pausedForBackground && !state.showMenu) {
                pausedForBackground = false
                _uiState.update { it.copy(isPaused = false) }
                DiscordIntegration.setPaused(false)
                updateCrashContext(launchState = "running")
            }
            synchronizePauseState()
        }
    }

    private suspend fun performShutdown() {
        lifecycleMutex.withLock {
            if (!_uiState.value.isRunning && !_uiState.value.isStarting) return
            if (isShuttingDown) return
            val analyticsState = _uiState.value
            val analyticsActivePlayTimeMs = _activePlayTimeMs.value
            val completedRunningSession = analyticsState.isRunning
            isShuttingDown = true
            pausedForBackground = false
            fastForwardRequested = false
            playTimeSessionTracker.finish(analyticsActivePlayTimeMs)
            try {
                try {
                    EmulatorBridge.setTurboModeEnabled(false)
                } catch (_: Exception) { }
                try {
                    EmulatorBridge.resetKeyStatus()
                } catch (_: Exception) { }
                try {
                    GamepadManager.clearPerGameOverrides()
                } catch (_: Exception) { }
                try {
                    _keyboardMouseOverride.value = null
                    KeyboardMouseManager.setPerGameOverride(null)
                } catch (_: Exception) { }
                try {
                    EmulatorBridge.shutdown()
                    var waitTime = 0
                    while (EmulatorBridge.isVmActive() && waitTime < 2000) {
                        delay(50.milliseconds)
                        waitTime += 50
                    }
                    DocumentPathResolver.releasePreparedLaunchHandles()
                } catch (_: Exception) { }
                _uiState.value = _uiState.value.copy(
                    isRunning = false,
                    isStarting = false,
                    isPaused = false,
                    showMenu = false,
                    isActionInProgress = false,
                    actionLabel = null,
                    transportMode = EmulationTransportMode.None,
                    statusMessage = null
                )
                _performanceState.value = EmulationPerformanceState(fps = "0")
                _activePlayTimeMs.value = 0L
                syncNativePerformanceOverlayState(_uiState.value)
                clearCrashContext()
                if (completedRunningSession) {
                    AppAnalytics.logEmulationEnded(
                        activePlayTimeMs = analyticsActivePlayTimeMs,
                        renderer = analyticsState.renderer,
                        audioBackend = currentAnalyticsAudioBackend
                    )
                }
            } finally {
                isShuttingDown = false
            }
        }
    }

    private fun updateCrashContext(
        launchState: String? = null,
        launchPath: String? = null
    ) {
        val state = _uiState.value
        NativeApp.setCrashContextString("emu_launch_state", launchState ?: when {
            state.isStarting -> "starting"
            state.isPaused -> "paused"
            state.isRunning -> "running"
            else -> "idle"
        })
        NativeApp.setCrashContextString("emu_game_title", currentGameTitle)
        NativeApp.setCrashContextString("emu_game_serial", currentGameSerial)
        NativeApp.setCrashContextString("emu_game_source", currentGameSource)
        NativeApp.setCrashContextString("emu_game_path_hint", launchPath?.let { File(it).name }.orEmpty())
        NativeApp.setCrashContextInt("emu_renderer", state.renderer)
        NativeApp.setCrashContextString("emu_renderer_name", when (state.renderer) {
            12 -> "OpenGL"
            13 -> "Software"
            14 -> "Vulkan"
            else -> "Unknown(${state.renderer})"
        })
        NativeApp.setCrashContextString("emu_upscale", state.upscale.toString())
        NativeApp.setCrashContextInt("emu_aspect_ratio", state.aspectRatio)
        NativeApp.setCrashContextInt("emu_local_multiplayer_mode", state.localMultiplayerMode)
        NativeApp.setCrashContextInt("emu_crop_left", state.displayCrop.left)
        NativeApp.setCrashContextInt("emu_crop_top", state.displayCrop.top)
        NativeApp.setCrashContextInt("emu_crop_right", state.displayCrop.right)
        NativeApp.setCrashContextInt("emu_crop_bottom", state.displayCrop.bottom)
        NativeApp.setCrashContextBool("emu_mtvu", state.enableMtvu)
        NativeApp.setCrashContextBool("emu_enableIopThread", state.enableIopThread)
        NativeApp.setCrashContextBool("emu_enableVUAot", state.enableVUAot)
        NativeApp.setCrashContextBool("emu_enableGsBackThread", state.enableGsBackThread)
        NativeApp.setCrashContextBool("emu_thread_pinning", state.enableThreadPinning)
        NativeApp.setCrashContextBool("emu_fast_cdvd", state.enableFastCdvd)
        NativeApp.setCrashContextBool("emu_enable_cheats", state.enableCheats)
        NativeApp.setCrashContextInt("emu_hw_download_mode", state.hwDownloadMode)
        NativeApp.setCrashContextInt("emu_frame_skip", state.frameSkip)
        NativeApp.setCrashContextBool("emu_skip_duplicate_frames", state.skipDuplicateFrames)
        NativeApp.setCrashContextBool("emu_low_latency_mode", state.lowLatencyMode)
        NativeApp.setCrashContextBool("emu_frame_limit_enabled", state.frameLimitEnabled)
        NativeApp.setCrashContextInt("emu_target_fps", state.targetFps)
        NativeApp.setCrashContextInt("emu_texture_filtering", state.textureFiltering)
        NativeApp.setCrashContextString("emu_device_model", Build.MODEL.orEmpty())
        NativeApp.setCrashContextString("emu_soc_model", if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) Build.SOC_MODEL else "")
        NativeApp.setCrashContextBool("emu_running", state.isRunning)
        NativeApp.setCrashContextBool("emu_paused", state.isPaused)
    }

    private fun clearCrashContext() {
        DiscordIntegration.clearGame()
        currentGameTitle = ""
        currentGamePath = null
        currentPerGameKey = null
        RetroAchievementsStateManager.setActiveGame(null)
        currentTouchControlsLayoutProfile = null
        currentCustomTouchControlsProfile = null
        currentGameSerial = ""
        currentGameCoverArtPath = null
        currentGameCrc = ""
        // The sidebar can still be drawing its exit animation after shutdown.
        // Keep its game identity until navigation disposes the screen; the next
        // launch replaces it while the menu is hidden.
        _uiState.value = _uiState.value.copy(
            ps2GunProfileActive = false,
            gameSettingsProfileActive = false
        )
        currentGameSource = ""
        NativeApp.setCrashContextString("emu_launch_state", "idle")
        NativeApp.setCrashContextString("emu_game_title", "")
        NativeApp.setCrashContextString("emu_game_serial", "")
        NativeApp.setCrashContextString("emu_game_source", "")
        NativeApp.setCrashContextString("emu_game_path_hint", "")
        NativeApp.setCrashContextBool("emu_running", false)
        NativeApp.setCrashContextBool("emu_paused", false)
    }

    private val padInputHandler = android.os.Handler(android.os.Looper.getMainLooper())

    // On-screen buttons: a very quick tap stays pressed long enough for the game to see it.
    private val minimumPress = MinimumPressFilter(
        clock = android.os.SystemClock::uptimeMillis,
        postDelayed = { delayMillis, release -> padInputHandler.postDelayed(release, delayMillis) },
        removeCallbacks = padInputHandler::removeCallbacks,
        send = { padIndex, keyCode, range, pressed ->
            try {
                EmulatorBridge.setPadButton(padIndex, keyCode, range, pressed)
            } catch (_: Exception) { }
        }
    )

    fun onPadInput(padIndex: Int, keyCode: Int, range: Int = 0, pressed: Boolean) {
        if (android.os.Looper.myLooper() === padInputHandler.looper) {
            minimumPress.input(padIndex, keyCode, range, pressed)
        } else {
            try {
                EmulatorBridge.setPadButton(padIndex, keyCode, range, pressed)
            } catch (_: Exception) { }
        }
    }

    override fun onCleared() {
        viewModelCleared = true
        minimumPress.flush()
        cancelPendingStart = true
        abortPendingShaderPreparation()
        DiscordIntegration.clearGame()
        androidGamePerformance.update(AndroidGamePhase.Idle)
        if (NativeApp.hasNativeCore) {
            NativeApp.setPerformanceMetricsEnabled(visible = false, detailed = false, gpuTiming = false)
        }
        fastForwardRequested = false
        playTimeSessionTracker.finish(_activePlayTimeMs.value)
        // Claim this ViewModel's exit only. Another ViewModel may already have a job in the queue.
        if (!stopDispatched.compareAndSet(false, true)) {
            // stopEmulation already drained the queue; anything posted since still runs and
            // saves, then the queue's scope goes away with this ViewModel.
            EmulationExitCoordinator.scope.launch {
                drainSettingsWork()
                settingsScope.cancel()
            }
            return
        }
        val needsShutdown = _uiState.value.let { it.isRunning || it.isStarting }
        EmulationExitCoordinator.launchTracked {
            drainSettingsWork()
            settingsScope.cancel()
            val _ = runCatching { cachePendingPlayTime() }
            if (needsShutdown) {
                val _ = runCatching {
                    EmulatorBridge.resetKeyStatus()
                    EmulatorBridge.setTurboModeEnabled(false)
                    EmulatorBridge.shutdown()
                }
            }
        }
    }
}

private fun String?.extractCrc(): String? {
    val raw = this?.trim().orEmpty()
    if (raw.isBlank()) return null
    val parenthesized = raw.substringAfter('(', "").substringBefore(')').trim()
    if (parenthesized.matches(Regex("[0-9A-Fa-f]{8}"))) return parenthesized.uppercase()
    return Regex("([0-9A-Fa-f]{8})(?!.*[0-9A-Fa-f]{8})")
        .find(raw)
        ?.groupValues
        ?.getOrNull(1)
        ?.uppercase()
}

private fun String?.extractSerialAndCrcKey(): String? {
    val raw = this?.trim().orEmpty()
    if (raw.isBlank()) return null
    val crc = raw.extractCrc()
    val serial = raw.substringBefore('(')
        .replace(Regex("_[0-9A-Fa-f]{8}$"), "")
        .trim()
    return if (serial.isNotBlank() && !crc.isNullOrBlank()) "${serial}_$crc" else null
}

private fun String?.normalizeSaveSerialKey(): String? {
    if (this.isNullOrBlank()) return null
    val cleanSerial = trim().uppercase(Locale.ROOT)
    val splitRegex = Regex("([A-Z]{4})[^A-Z0-9]*([0-9]{3})[^A-Z0-9]*([0-9]{2})")
    val compactRegex = Regex("([A-Z]{4})[^A-Z0-9]*([0-9]{5})")
    splitRegex.find(cleanSerial)?.let { match ->
        return "${match.groupValues[1]}-${match.groupValues[2]}${match.groupValues[3]}"
    }
    compactRegex.find(cleanSerial)?.let { match ->
        return "${match.groupValues[1]}-${match.groupValues[2]}"
    }
    return cleanSerial.replace(Regex("[^A-Z0-9_-]"), "").takeIf { it.isNotBlank() }
}
