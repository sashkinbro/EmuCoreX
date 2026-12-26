// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import androidx.compose.runtime.Immutable
import com.sbro.emucorex.data.CustomTouchControlLibrary
import com.sbro.emucorex.data.OverlayControlLayout
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.TouchControlVisualStyle

// The game screen's slices of [EmulationUiState] (plan B1). Each part of the screen reads one of these
// through `derivedStateOf`, so it recomposes only when one of its own fields changes. A part that
// starts reading a field its slice lacks does not compile: add the field to the slice.

/** What the game screen itself reads (plan B1). Everything else belongs to a host or the menu. */
@Immutable
internal data class EmulationRootUiState(
    val actionLabel: String?,
    val backButtonExitsGame: Boolean,
    val confirmSaveLoadActions: Boolean,
    val controlsVisible: Boolean,
    val currentGameCoverArtPath: String?,
    val currentGameSubtitle: String,
    val currentGameTitle: String,
    val currentSlot: Int,
    val fastControlResponse: Boolean,
    val gameSettingsProfileActive: Boolean,
    val gamepadBindingsByPad: Map<Int, Map<String, Int>>,
    val gyroInvertX: Boolean,
    val gyroInvertY: Boolean,
    val gyroMode: Int,
    val gyroSensitivity: Int,
    val gyroSmoothing: Int,
    val gyroStickTarget: Int,
    val hideOverlayOnGamepad: Boolean,
    val isPaused: Boolean,
    val isRunning: Boolean,
    val lightGunAim: Int,
    val lightGunCursorEnabled: Boolean,
    val localMultiplayerMode: Int,
    val ps2GunProfileActive: Boolean,
    val showMenu: Boolean,
    val transportMode: EmulationTransportMode,
    val usbPort1Device: Int,
    val usbPort2Device: Int
)

internal fun EmulationUiState.toEmulationRootUiState() = EmulationRootUiState(
    actionLabel = actionLabel,
    backButtonExitsGame = backButtonExitsGame,
    confirmSaveLoadActions = confirmSaveLoadActions,
    controlsVisible = controlsVisible,
    currentGameCoverArtPath = currentGameCoverArtPath,
    currentGameSubtitle = currentGameSubtitle,
    currentGameTitle = currentGameTitle,
    currentSlot = currentSlot,
    fastControlResponse = fastControlResponse,
    gameSettingsProfileActive = gameSettingsProfileActive,
    gamepadBindingsByPad = gamepadBindingsByPad,
    gyroInvertX = gyroInvertX,
    gyroInvertY = gyroInvertY,
    gyroMode = gyroMode,
    gyroSensitivity = gyroSensitivity,
    gyroSmoothing = gyroSmoothing,
    gyroStickTarget = gyroStickTarget,
    hideOverlayOnGamepad = hideOverlayOnGamepad,
    isPaused = isPaused,
    isRunning = isRunning,
    lightGunAim = lightGunAim,
    lightGunCursorEnabled = lightGunCursorEnabled,
    localMultiplayerMode = localMultiplayerMode,
    ps2GunProfileActive = ps2GunProfileActive,
    showMenu = showMenu,
    transportMode = transportMode,
    usbPort1Device = usbPort1Device,
    usbPort2Device = usbPort2Device
)

/** The on-screen controls, single player and local multiplayer. */
@Immutable
internal data class OverlayUiState(
    val actionOffset: Pair<Float, Float>,
    val centerOffset: Pair<Float, Float>,
    val controlLayouts: Map<String, OverlayControlLayout>,
    val customTouchControls: CustomTouchControlLibrary,
    val dpadOffset: Pair<Float, Float>,
    val gamepadRightStickDownToL2: Boolean,
    val gamepadRightStickUpToR2: Boolean,
    val invertLeftStick: Boolean,
    val invertLeftStickHorizontal: Boolean,
    val invertRightStick: Boolean,
    val invertRightStickHorizontal: Boolean,
    val lbtnOffset: Pair<Float, Float>,
    val leftStickAsDpad: Boolean,
    val leftStickSensitivity: Int,
    val lightGunAim: Int,
    val localMultiplayerMode: Int,
    val lstickOffset: Pair<Float, Float>,
    val overlayOpacity: Int,
    val overlayScale: Int,
    val racingMode: Boolean,
    val rbtnOffset: Pair<Float, Float>,
    val rightStickSensitivity: Int,
    val rstickOffset: Pair<Float, Float>,
    val stickScale: Int,
    val stickToggleTarget: Int,
    val stickyButtons: Set<String>,
    val touchControlPressEffect: TouchControlPressEffect,
    val touchControlVisualStyle: TouchControlVisualStyle,
    val touchHaptics: Boolean,
    val touchHapticsPreset: Int,
    val touchHapticsStrength: Int,
    val touchscreenLeftStick: Boolean,
    val touchscreenLeftStickSensitivity: Int,
    val touchscreenRightStick: Boolean,
    val touchscreenRightStickSensitivity: Int
)

internal fun EmulationUiState.toOverlayUiState() = OverlayUiState(
    actionOffset = actionOffset,
    centerOffset = centerOffset,
    controlLayouts = controlLayouts,
    customTouchControls = customTouchControls,
    dpadOffset = dpadOffset,
    gamepadRightStickDownToL2 = gamepadRightStickDownToL2,
    gamepadRightStickUpToR2 = gamepadRightStickUpToR2,
    invertLeftStick = invertLeftStick,
    invertLeftStickHorizontal = invertLeftStickHorizontal,
    invertRightStick = invertRightStick,
    invertRightStickHorizontal = invertRightStickHorizontal,
    lbtnOffset = lbtnOffset,
    leftStickAsDpad = leftStickAsDpad,
    leftStickSensitivity = leftStickSensitivity,
    lightGunAim = lightGunAim,
    localMultiplayerMode = localMultiplayerMode,
    lstickOffset = lstickOffset,
    overlayOpacity = overlayOpacity,
    overlayScale = overlayScale,
    racingMode = racingMode,
    rbtnOffset = rbtnOffset,
    rightStickSensitivity = rightStickSensitivity,
    rstickOffset = rstickOffset,
    stickScale = stickScale,
    stickToggleTarget = stickToggleTarget,
    stickyButtons = stickyButtons,
    touchControlPressEffect = touchControlPressEffect,
    touchControlVisualStyle = touchControlVisualStyle,
    touchHaptics = touchHaptics,
    touchHapticsPreset = touchHapticsPreset,
    touchHapticsStrength = touchHapticsStrength,
    touchscreenLeftStick = touchscreenLeftStick,
    touchscreenLeftStickSensitivity = touchscreenLeftStickSensitivity,
    touchscreenRightStick = touchscreenRightStick,
    touchscreenRightStickSensitivity = touchscreenRightStickSensitivity
)

/** Toasts, status messages and the save-state loading cover. */
@Immutable
internal data class HudUiState(
    val actionLabel: String?,
    val isActionInProgress: Boolean,
    val showMenu: Boolean,
    val statusMessage: String?,
    val toastMessage: String?
)

internal fun EmulationUiState.toHudUiState() = HudUiState(
    actionLabel = actionLabel,
    isActionInProgress = isActionInProgress,
    showMenu = showMenu,
    statusMessage = statusMessage,
    toastMessage = toastMessage
)

/** The FPS / performance overlay's settings (its metrics come from their own flow). */
@Immutable
internal data class PerformanceOverlayUiState(
    val fpsOverlayCorner: Int,
    val fpsOverlayMetrics: Int,
    val fpsOverlayMode: Int,
    val fpsOverlayScale: Int,
    val performanceOverlayHeader: String,
    val showFps: Boolean,
    val showMenu: Boolean
)

internal fun EmulationUiState.toPerformanceOverlayUiState() = PerformanceOverlayUiState(
    fpsOverlayCorner = fpsOverlayCorner,
    fpsOverlayMetrics = fpsOverlayMetrics,
    fpsOverlayMode = fpsOverlayMode,
    fpsOverlayScale = fpsOverlayScale,
    performanceOverlayHeader = performanceOverlayHeader,
    showFps = showFps,
    showMenu = showMenu
)
