// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import androidx.compose.runtime.Immutable
import com.sbro.emucorex.data.AppPreferences.Companion.FPS_OVERLAY_MODE_DETAILED
import com.sbro.emucorex.data.CheatBlock
import com.sbro.emucorex.data.DisplayCrop
import com.sbro.emucorex.data.GameMenuLayoutStyle
import com.sbro.emucorex.data.GameMenuSectionId
import com.sbro.emucorex.data.GameMenuTabId

// The game menu's slices of [EmulationUiState] (plan B2). Each holds exactly the fields one part of the
// menu reads, so a change elsewhere in the state compares equal and recomposes nothing there. A tab
// that starts reading a field its slice lacks does not compile: add the field here.

/** What the menu frame reads, including what decides which rows each tab shows. */
@Immutable
internal data class MenuFrameState(
    val autoSaveIntervalMinutes: Int,
    val compactControls: Boolean,
    val controlsVisible: Boolean,
    val currentGameCoverArtPath: String?,
    val currentGameSubtitle: String,
    val currentGameTitle: String,
    val gameMenuLayoutStyle: GameMenuLayoutStyle,
    val gameMenuSectionOrder: List<GameMenuSectionId>,
    val gameMenuTabOrder: List<GameMenuTabId>,
    val hiddenGameMenuSections: Set<GameMenuSectionId>,
    val hiddenGameMenuTabs: Set<GameMenuTabId>,
    val touchscreenLeftStick: Boolean,
    val touchscreenRightStick: Boolean,
    val frameGenerationReady: Boolean,
    val fpsOverlayDetailed: Boolean,
    val targetFpsEnabled: Boolean,
    val casEnabled: Boolean
)

internal fun EmulationUiState.toMenuFrameState() = MenuFrameState(
    autoSaveIntervalMinutes = autoSaveIntervalMinutes,
    compactControls = compactControls,
    controlsVisible = controlsVisible,
    currentGameCoverArtPath = currentGameCoverArtPath,
    currentGameSubtitle = currentGameSubtitle,
    currentGameTitle = currentGameTitle,
    gameMenuLayoutStyle = gameMenuLayoutStyle,
    gameMenuSectionOrder = gameMenuSectionOrder,
    gameMenuTabOrder = gameMenuTabOrder,
    hiddenGameMenuSections = hiddenGameMenuSections,
    hiddenGameMenuTabs = hiddenGameMenuTabs,
    touchscreenLeftStick = touchscreenLeftStick,
    touchscreenRightStick = touchscreenRightStick,
    frameGenerationReady = frameGenerationReady,
    fpsOverlayDetailed = fpsOverlayMode == FPS_OVERLAY_MODE_DETAILED,
    targetFpsEnabled = targetFps > 0,
    casEnabled = casMode != 0
)

@Immutable
internal data class SessionMenuState(
    val actionLabel: String?,
    val autoLoadOnStart: Boolean,
    val autoSaveEnabled: Boolean,
    val autoSaveOnExit: Boolean,
    val currentGameTitle: String,
    val currentSlot: Int,
    val gameSettingsProfileActive: Boolean,
    val isActionInProgress: Boolean,
    val isPaused: Boolean
)

internal fun EmulationUiState.toSessionMenuState() = SessionMenuState(
    actionLabel = actionLabel,
    autoLoadOnStart = autoLoadOnStart,
    autoSaveEnabled = autoSaveEnabled,
    autoSaveOnExit = autoSaveOnExit,
    currentGameTitle = currentGameTitle,
    currentSlot = currentSlot,
    gameSettingsProfileActive = gameSettingsProfileActive,
    isActionInProgress = isActionInProgress,
    isPaused = isPaused
)

@Immutable
internal data class ControlsMenuState(
    val compactControls: Boolean,
    val controlsVisible: Boolean,
    val fastControlResponse: Boolean,
    val gamepadLeftStickAntiDeadzone: Int,
    val gamepadLeftStickCurve: Int,
    val gamepadLeftStickNegativeDeadzone: Int,
    val gamepadLeftStickSensitivity: Int,
    val gamepadRightStickAntiDeadzone: Int,
    val gamepadRightStickCurve: Int,
    val gamepadRightStickDownToL2: Boolean,
    val gamepadRightStickNegativeDeadzone: Int,
    val gamepadRightStickSensitivity: Int,
    val gamepadRightStickUpToR2: Boolean,
    val gamepadStickDeadzone: Int,
    val hideOverlayOnGamepad: Boolean,
    val invertLeftStick: Boolean,
    val invertLeftStickHorizontal: Boolean,
    val invertRightStick: Boolean,
    val invertRightStickHorizontal: Boolean,
    val keepScreenOn: Boolean,
    val leftStickAsDpad: Boolean,
    val leftStickSensitivity: Int,
    val overlayOpacity: Int,
    val overlayScale: Int,
    val rightStickSensitivity: Int,
    val stickScale: Int,
    val stickToggleTarget: Int,
    val touchscreenLeftStick: Boolean,
    val touchscreenLeftStickSensitivity: Int,
    val touchscreenRightStick: Boolean,
    val touchscreenRightStickSensitivity: Int
)

internal fun EmulationUiState.toControlsMenuState() = ControlsMenuState(
    compactControls = compactControls,
    controlsVisible = controlsVisible,
    fastControlResponse = fastControlResponse,
    gamepadLeftStickAntiDeadzone = gamepadLeftStickAntiDeadzone,
    gamepadLeftStickCurve = gamepadLeftStickCurve,
    gamepadLeftStickNegativeDeadzone = gamepadLeftStickNegativeDeadzone,
    gamepadLeftStickSensitivity = gamepadLeftStickSensitivity,
    gamepadRightStickAntiDeadzone = gamepadRightStickAntiDeadzone,
    gamepadRightStickCurve = gamepadRightStickCurve,
    gamepadRightStickDownToL2 = gamepadRightStickDownToL2,
    gamepadRightStickNegativeDeadzone = gamepadRightStickNegativeDeadzone,
    gamepadRightStickSensitivity = gamepadRightStickSensitivity,
    gamepadRightStickUpToR2 = gamepadRightStickUpToR2,
    gamepadStickDeadzone = gamepadStickDeadzone,
    hideOverlayOnGamepad = hideOverlayOnGamepad,
    invertLeftStick = invertLeftStick,
    invertLeftStickHorizontal = invertLeftStickHorizontal,
    invertRightStick = invertRightStick,
    invertRightStickHorizontal = invertRightStickHorizontal,
    keepScreenOn = keepScreenOn,
    leftStickAsDpad = leftStickAsDpad,
    leftStickSensitivity = leftStickSensitivity,
    overlayOpacity = overlayOpacity,
    overlayScale = overlayScale,
    rightStickSensitivity = rightStickSensitivity,
    stickScale = stickScale,
    stickToggleTarget = stickToggleTarget,
    touchscreenLeftStick = touchscreenLeftStick,
    touchscreenLeftStickSensitivity = touchscreenLeftStickSensitivity,
    touchscreenRightStick = touchscreenRightStick,
    touchscreenRightStickSensitivity = touchscreenRightStickSensitivity
)

@Immutable
internal data class EmulationMenuState(
    val eeCycleRate: Int,
    val eeCycleSkip: Int,
    val enableFastCdvd: Boolean,
    val enableGsBackThread: Boolean,
    val enableIopThread: Boolean,
    val enableMtvu: Boolean,
    val enableThreadPinning: Boolean,
    val enableVUAot: Boolean,
    val fpsOverlayCorner: Int,
    val fpsOverlayMetrics: Int,
    val fpsOverlayMode: Int,
    val fpsOverlayScale: Int,
    val frameLimitEnabled: Boolean,
    val frameSkip: Int,
    val hwDownloadMode: Int,
    val lowLatencyMode: Boolean,
    val renderer: Int,
    val showFps: Boolean,
    val skipDuplicateFrames: Boolean,
    val targetFps: Int
)

internal fun EmulationUiState.toEmulationMenuState() = EmulationMenuState(
    eeCycleRate = eeCycleRate,
    eeCycleSkip = eeCycleSkip,
    enableFastCdvd = enableFastCdvd,
    enableGsBackThread = enableGsBackThread,
    enableIopThread = enableIopThread,
    enableMtvu = enableMtvu,
    enableThreadPinning = enableThreadPinning,
    enableVUAot = enableVUAot,
    fpsOverlayCorner = fpsOverlayCorner,
    fpsOverlayMetrics = fpsOverlayMetrics,
    fpsOverlayMode = fpsOverlayMode,
    fpsOverlayScale = fpsOverlayScale,
    frameLimitEnabled = frameLimitEnabled,
    frameSkip = frameSkip,
    hwDownloadMode = hwDownloadMode,
    lowLatencyMode = lowLatencyMode,
    renderer = renderer,
    showFps = showFps,
    skipDuplicateFrames = skipDuplicateFrames,
    targetFps = targetFps
)

@Immutable
internal data class CheatsMenuState(
    val availableCheats: List<CheatBlock>,
    val enableCheats: Boolean
)

internal fun EmulationUiState.toCheatsMenuState() = CheatsMenuState(
    availableCheats = availableCheats,
    enableCheats = enableCheats
)



@Immutable
internal data class GraphicsMenuState(
    val anisotropicFiltering: Int,
    val aspectRatio: Int,
    val blendingAccuracy: Int,
    val casMode: Int,
    val casSharpness: Int,
    val displayCrop: DisplayCrop,
    val displayResolution: Int,
    val enableFxaa: Boolean,
    val enableHwMipmapping: Boolean,
    val frameGenerationEnabled: Boolean,
    val frameGenerationFlowScale: Int,
    val frameGenerationMultiplier: Int,
    val frameGenerationPerformance: Boolean,
    val frameGenerationTargetRate: Int,
    val hwDownloadMode: Int,
    val localMultiplayerMode: Int,
    val renderer: Int,
    val sgsrMode: Int,
    val shadeBoostBrightness: Int,
    val shadeBoostContrast: Int,
    val shadeBoostGamma: Int,
    val shadeBoostSaturation: Int,
    val textureFiltering: Int,
    val texturePreloading: Int,
    val trilinearFiltering: Int,
    val tvShader: Int,
    val upscale: Float
)

internal fun EmulationUiState.toGraphicsMenuState() = GraphicsMenuState(
    anisotropicFiltering = anisotropicFiltering,
    aspectRatio = aspectRatio,
    blendingAccuracy = blendingAccuracy,
    casMode = casMode,
    casSharpness = casSharpness,
    displayCrop = displayCrop,
    displayResolution = displayResolution,
    enableFxaa = enableFxaa,
    enableHwMipmapping = enableHwMipmapping,
    frameGenerationEnabled = frameGenerationEnabled,
    frameGenerationFlowScale = frameGenerationFlowScale,
    frameGenerationMultiplier = frameGenerationMultiplier,
    frameGenerationPerformance = frameGenerationPerformance,
    frameGenerationTargetRate = frameGenerationTargetRate,
    hwDownloadMode = hwDownloadMode,
    localMultiplayerMode = localMultiplayerMode,
    renderer = renderer,
    sgsrMode = sgsrMode,
    shadeBoostBrightness = shadeBoostBrightness,
    shadeBoostContrast = shadeBoostContrast,
    shadeBoostGamma = shadeBoostGamma,
    shadeBoostSaturation = shadeBoostSaturation,
    textureFiltering = textureFiltering,
    texturePreloading = texturePreloading,
    trilinearFiltering = trilinearFiltering,
    tvShader = tvShader,
    upscale = upscale
)

@Immutable
internal data class FixesMenuState(
    val alignSprite: Boolean,
    val antiBlur: Boolean,
    val autoFlushHardware: Int,
    val bilinearUpscale: Int,
    val cpuFramebufferConversion: Boolean,
    val cpuSpriteRenderLevel: Int,
    val cpuSpriteRenderSize: Int,
    val disableDepthConversion: Boolean,
    val disablePartialInvalidation: Boolean,
    val disableRenderFixes: Boolean,
    val disableSafeFeatures: Boolean,
    val estimateTextureRegion: Boolean,
    val forceEvenSpritePosition: Boolean,
    val gpuPaletteConversion: Boolean,
    val gpuTargetClutMode: Int,
    val halfPixelOffset: Int,
    val mergeSprite: Boolean,
    val nativePaletteDraw: Boolean,
    val nativeScaling: Int,
    val noInterlacingPatches: Boolean,
    val preloadFrameData: Boolean,
    val readTargetsOnClose: Boolean,
    val roundSprite: Int,
    val skipDrawEnd: Int,
    val skipDrawStart: Int,
    val softwareClutRender: Int,
    val textureInsideRt: Int,
    val textureOffsetX: Int,
    val textureOffsetY: Int,
    val widescreenPatches: Boolean
)

internal fun EmulationUiState.toFixesMenuState() = FixesMenuState(
    alignSprite = alignSprite,
    antiBlur = antiBlur,
    autoFlushHardware = autoFlushHardware,
    bilinearUpscale = bilinearUpscale,
    cpuFramebufferConversion = cpuFramebufferConversion,
    cpuSpriteRenderLevel = cpuSpriteRenderLevel,
    cpuSpriteRenderSize = cpuSpriteRenderSize,
    disableDepthConversion = disableDepthConversion,
    disablePartialInvalidation = disablePartialInvalidation,
    disableRenderFixes = disableRenderFixes,
    disableSafeFeatures = disableSafeFeatures,
    estimateTextureRegion = estimateTextureRegion,
    forceEvenSpritePosition = forceEvenSpritePosition,
    gpuPaletteConversion = gpuPaletteConversion,
    gpuTargetClutMode = gpuTargetClutMode,
    halfPixelOffset = halfPixelOffset,
    mergeSprite = mergeSprite,
    nativePaletteDraw = nativePaletteDraw,
    nativeScaling = nativeScaling,
    noInterlacingPatches = noInterlacingPatches,
    preloadFrameData = preloadFrameData,
    readTargetsOnClose = readTargetsOnClose,
    roundSprite = roundSprite,
    skipDrawEnd = skipDrawEnd,
    skipDrawStart = skipDrawStart,
    softwareClutRender = softwareClutRender,
    textureInsideRt = textureInsideRt,
    textureOffsetX = textureOffsetX,
    textureOffsetY = textureOffsetY,
    widescreenPatches = widescreenPatches
)

@Immutable
internal data class AchievementsMenuState(
    val currentGameTitle: String
)

internal fun EmulationUiState.toAchievementsMenuState() = AchievementsMenuState(
    currentGameTitle = currentGameTitle
)
