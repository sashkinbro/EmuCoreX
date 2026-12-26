// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.core.inOwnSize
import com.sbro.emucorex.core.ownSizeDensity
import androidx.compose.runtime.CompositionLocalProvider
import com.sbro.emucorex.ui.common.fadingHorizontalScroll
import android.annotation.SuppressLint
import android.app.Activity
import android.content.pm.ActivityInfo
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Redo
import androidx.compose.material.icons.automirrored.rounded.Undo
import androidx.compose.material.icons.rounded.Bookmarks
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Grid4x4
import androidx.compose.material.icons.rounded.GridOn
import androidx.compose.material.icons.rounded.Remove
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material.icons.rounded.Refresh
import com.sbro.emucorex.ui.common.focusSilhouette
import com.sbro.emucorex.ui.theme.style.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ColorScheme
import com.sbro.emucorex.ui.theme.style.DropdownMenu
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.DropdownMenuItem
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import androidx.compose.material3.Text
import com.sbro.emucorex.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpOffset
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.ui.common.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.zIndex
import com.sbro.emucorex.R
import com.sbro.emucorex.ui.common.AppAlertDialog
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.CustomTouchControl
import com.sbro.emucorex.data.CustomTouchControlContent
import com.sbro.emucorex.data.CustomTouchControlLibrary
import com.sbro.emucorex.data.CustomTouchControlShape
import com.sbro.emucorex.data.OverlayControlLayout
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.TouchControlVisualStyle
import com.sbro.emucorex.data.TouchControlsLayoutProfile
import com.sbro.emucorex.data.TouchLayoutDocument
import com.sbro.emucorex.ui.common.ActionSelector
import com.sbro.emucorex.ui.common.CustomControlVisual
import com.sbro.emucorex.ui.common.actionDrawableRes
import com.sbro.emucorex.ui.common.actionLabel
import com.sbro.emucorex.ui.common.composeShape
import com.sbro.emucorex.ui.common.OverlayCanvasButtonSpec
import com.sbro.emucorex.ui.common.OverlayCanvasDpadClusterSpec
import com.sbro.emucorex.ui.common.OverlayCanvasStickSpec
import com.sbro.emucorex.ui.common.OverlayDpadClusterArrowScale
import com.sbro.emucorex.ui.common.OverlayDpadDirection
import com.sbro.emucorex.ui.common.OverlayGroupScaleMember
import com.sbro.emucorex.ui.common.scaleOverlayControlGroup
import com.sbro.emucorex.ui.common.snapOverlayDragDelta
import com.sbro.emucorex.ui.common.VectorAnalogStick
import com.sbro.emucorex.ui.common.VectorDpadCluster
import com.sbro.emucorex.ui.common.VectorOverlayButton
import com.sbro.emucorex.ui.common.buildOverlayCanvasLayout
import com.sbro.emucorex.ui.common.overlayDpadArrowDefault
import com.sbro.emucorex.ui.emulation.EmulationUiState
import com.sbro.emucorex.ui.theme.neon.neonShape
import java.util.UUID
import kotlin.math.roundToInt

data class ControlsEditorState(
    val overlayScale: Int = 100,
    val touchControlVisualStyle: TouchControlVisualStyle = TouchControlVisualStyle.CLASSIC,
    val touchControlPressEffect: TouchControlPressEffect = TouchControlPressEffect.GROW,
    val dpadOffset: Pair<Float, Float> = AppPreferences.DEFAULT_DPAD_OFFSET_X to AppPreferences.DEFAULT_DPAD_OFFSET_Y,
    val lstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LSTICK_OFFSET_X to AppPreferences.DEFAULT_LSTICK_OFFSET_Y,
    val rstickOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RSTICK_OFFSET_X to AppPreferences.DEFAULT_RSTICK_OFFSET_Y,
    val actionOffset: Pair<Float, Float> = AppPreferences.DEFAULT_ACTION_OFFSET_X to AppPreferences.DEFAULT_ACTION_OFFSET_Y,
    val lbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_LBTN_OFFSET_X to AppPreferences.DEFAULT_LBTN_OFFSET_Y,
    val rbtnOffset: Pair<Float, Float> = AppPreferences.DEFAULT_RBTN_OFFSET_X to AppPreferences.DEFAULT_RBTN_OFFSET_Y,
    val centerOffset: Pair<Float, Float> = AppPreferences.DEFAULT_CENTER_OFFSET_X to AppPreferences.DEFAULT_CENTER_OFFSET_Y,
    val stickScale: Int = 100,
    val stickToggleTarget: Int = AppPreferences.DEFAULT_STICK_TOGGLE_TARGET,
    val controlLayouts: Map<String, OverlayControlLayout> = AppPreferences.defaultOverlayControlLayouts(),
    val customControls: CustomTouchControlLibrary = CustomTouchControlLibrary.Empty
)

fun EmulationUiState.toControlsEditorState(): ControlsEditorState = ControlsEditorState(
    overlayScale = overlayScale,
    touchControlVisualStyle = touchControlVisualStyle,
    touchControlPressEffect = touchControlPressEffect,
    dpadOffset = dpadOffset,
    lstickOffset = lstickOffset,
    rstickOffset = rstickOffset,
    actionOffset = actionOffset,
    lbtnOffset = lbtnOffset,
    rbtnOffset = rbtnOffset,
    centerOffset = centerOffset,
    stickScale = stickScale,
    stickToggleTarget = stickToggleTarget,
    controlLayouts = controlLayouts,
    customControls = customTouchControls
)

fun TouchControlsLayoutProfile.toControlsEditorState(
    visualStyle: TouchControlVisualStyle,
    pressEffect: TouchControlPressEffect,
    overlayScale: Int,
    stickToggleTarget: Int = AppPreferences.DEFAULT_STICK_TOGGLE_TARGET,
    customControls: CustomTouchControlLibrary = CustomTouchControlLibrary.Empty
): ControlsEditorState = ControlsEditorState(
    overlayScale = overlayScale,
    touchControlVisualStyle = visualStyle,
    touchControlPressEffect = pressEffect,
    dpadOffset = dpadOffset,
    lstickOffset = lstickOffset,
    rstickOffset = rstickOffset,
    actionOffset = actionOffset,
    lbtnOffset = lbtnOffset,
    rbtnOffset = rbtnOffset,
    centerOffset = centerOffset,
    stickScale = stickScale,
    stickToggleTarget = AppPreferences.normalizeStickToggleTarget(stickToggleTarget),
    controlLayouts = controlLayouts,
    customControls = customControls
)

fun ControlsEditorState.toTouchControlsLayoutProfile(): TouchControlsLayoutProfile = TouchControlsLayoutProfile(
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

private const val ControlGroupDpad = "group_dpad"
private const val ControlGroupActions = "group_actions"
private const val CustomControlIdPrefix = "custom:"
private const val CustomControlSizeStepDp = 4
private const val GroupScaleStepPercent = 10
private const val GroupScaleMinPercent = 50
private const val GroupScaleMaxPercent = 300
private val ControlGroupIds = setOf(ControlGroupDpad, ControlGroupActions)
private val DpadControlIds = setOf("dpad_up", "dpad_down", "dpad_left", "dpad_right")
private val ActionControlIds = setOf("triangle", "circle", "cross", "square")

private fun customControlSelectionId(controlId: String): String =
    "$CustomControlIdPrefix$controlId"

private fun String.toCustomControlIdOrNull(): String? =
    takeIf { it.startsWith(CustomControlIdPrefix) }?.removePrefix(CustomControlIdPrefix)

private fun actionIdForControlId(controlId: String): String? = when (controlId) {
    "dpad_up" -> "up"
    "dpad_down" -> "down"
    "dpad_left" -> "left"
    "dpad_right" -> "right"
    else -> controlId.takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
}

private data class PreviewGroupBounds(
    val x: Dp,
    val y: Dp,
    val width: Dp,
    val height: Dp
)

// Mirrors VectorDpadCluster's internal arrow layout so the editor can place the
// per-direction drag handles exactly where the runtime draws them.
private data class DpadClusterArrowSlot(
    val controlId: String,
    val direction: OverlayDpadDirection,
    val default: Pair<Dp, Dp>
)

private fun dpadClusterArrowSlots(clusterSize: Dp): List<DpadClusterArrowSlot> =
    OverlayDpadDirection.entries.map { direction ->
        val controlId = when (direction) {
            OverlayDpadDirection.Up -> "dpad_up"
            OverlayDpadDirection.Down -> "dpad_down"
            OverlayDpadDirection.Left -> "dpad_left"
            OverlayDpadDirection.Right -> "dpad_right"
        }
        val arrowDefault = overlayDpadArrowDefault(direction, clusterSize)
        DpadClusterArrowSlot(controlId, direction, arrowDefault.x to arrowDefault.y)
    }

// The extra D-pad spec already carries the current offset in x/y, so drag clamping must
// start from the un-offset base; otherwise the offset is counted twice and the reachable
// travel is roughly halved.
internal fun dpadClusterDragBase(spec: OverlayCanvasDpadClusterSpec): Pair<Dp, Dp> =
    (spec.baseX + spec.surface.offset.x) to (spec.baseY + spec.surface.offset.y)

internal data class ControlVisibilityToggle(
    val controlVisible: Boolean,
    val pairedControlId: String? = null,
    val pairedControlVisible: Boolean = false
)

/**
 * Resolves what a visibility click in the controls editor should update.
 *
 * The stick and its toggle D-pad share one slot: turning either on hides the other,
 * but turning one off never forces the counterpart back on, so both may stay hidden.
 * This mirrors the in-game stick/toggle behaviour without changing it.
 */
internal fun resolveControlVisibilityToggle(
    controlId: String,
    nextVisible: Boolean,
    toggleStickId: String
): ControlVisibilityToggle = when (controlId) {
    toggleStickId -> ControlVisibilityToggle(
        controlVisible = nextVisible,
        pairedControlId = "dpad_toggle",
        pairedControlVisible = false
    )
    "dpad_toggle" -> ControlVisibilityToggle(
        controlVisible = nextVisible,
        pairedControlId = if (nextVisible) toggleStickId else null,
        pairedControlVisible = false
    )
    else -> ControlVisibilityToggle(controlVisible = nextVisible)
}

internal data class NormalizedPositionRange(
    val min: Float,
    val max: Float
)

// Custom controls store normalized positions relative to the safe area. Extending the
// range beyond [0, 1] lets the editor park a control over the camera cutout while every
// existing value keeps rendering in exactly the same place.
internal fun normalizedPositionRange(
    safeStartPx: Float,
    safeEndPx: Float,
    travelPx: Float
): NormalizedPositionRange {
    val travel = travelPx.coerceAtLeast(1f)
    return NormalizedPositionRange(
        min = -safeStartPx / travel,
        max = 1f + safeEndPx / travel
    )
}

private data class EditorControlGeometry(
    val positionX: Float,
    val positionY: Float,
    val widthDp: Int,
    val heightDp: Int
)

private fun CustomTouchControlLibrary.replacing(control: CustomTouchControl): CustomTouchControlLibrary =
    copy(controls = controls.map { if (it.id == control.id) control else it })

private fun CustomTouchControlLibrary.removing(controlId: String): CustomTouchControlLibrary =
    copy(controls = controls.filterNot { it.id == controlId })

private enum class ControlShapeKind { FACE, DIRECTIONAL, ROUNDED }

private data class ControlAppearance(
    val shape: CustomTouchControlShape,
    val cornerDp: Int,
    val fillColor: Int,
    val contentColor: Int,
    val borderColor: Int,
    val borderWidthDp: Float,
    val shadowElevationDp: Float,
    val opacity: Int
)

private fun ControlAppearance.applyTo(control: CustomTouchControl): CustomTouchControl = control.copy(
    shape = shape,
    cornerDp = cornerDp,
    fillColor = fillColor,
    contentColor = contentColor,
    borderColor = borderColor,
    borderWidthDp = borderWidthDp,
    shadowElevationDp = shadowElevationDp,
    opacity = opacity
)

private fun controlShapeKindForControlId(controlId: String): ControlShapeKind = when {
    controlId in ActionControlIds -> ControlShapeKind.FACE
    controlId in DpadControlIds -> ControlShapeKind.DIRECTIONAL
    else -> ControlShapeKind.ROUNDED
}

private fun controlShapeKindForAction(actionId: String): ControlShapeKind = when (actionId) {
    "triangle", "cross", "square", "circle" -> ControlShapeKind.FACE
    "up", "down", "left", "right" -> ControlShapeKind.DIRECTIONAL
    else -> ControlShapeKind.ROUNDED
}

// New controls created from the layout editor must blend with the currently selected
// touch-control visual style; buttons made in the creator keep their custom look.
private fun editorControlAppearance(
    style: TouchControlVisualStyle,
    kind: ControlShapeKind,
    scheme: ColorScheme
): ControlAppearance = when (style) {
    TouchControlVisualStyle.CLASSIC -> ControlAppearance(
        shape = if (kind == ControlShapeKind.FACE) {
            CustomTouchControlShape.CIRCLE
        } else {
            CustomTouchControlShape.ROUNDED
        },
        cornerDp = if (kind == ControlShapeKind.DIRECTIONAL) 8 else 10,
        fillColor = 0xFF121824.toInt(),
        contentColor = 0xFFFFFFFF.toInt(),
        borderColor = 0xFF6688FF.toInt(),
        borderWidthDp = 1.5f,
        shadowElevationDp = 0f,
        opacity = 90
    )
    TouchControlVisualStyle.LEGACY -> ControlAppearance(
        shape = if (kind == ControlShapeKind.FACE) {
            CustomTouchControlShape.CIRCLE
        } else {
            CustomTouchControlShape.ROUNDED
        },
        cornerDp = if (kind == ControlShapeKind.DIRECTIONAL) 12 else 16,
        fillColor = 0xFF2A2F38.toInt(),
        contentColor = 0xFFF3F5F8.toInt(),
        borderColor = 0x8AFFFFFF.toInt(),
        borderWidthDp = 1f,
        shadowElevationDp = 0f,
        opacity = 94
    )
    TouchControlVisualStyle.MODERN -> ControlAppearance(
        shape = CustomTouchControlShape.ROUNDED,
        cornerDp = when (kind) {
            ControlShapeKind.FACE -> 32
            ControlShapeKind.DIRECTIONAL -> 8
            ControlShapeKind.ROUNDED -> 10
        },
        fillColor = 0xFF141B28.toInt(),
        contentColor = 0xFFF2F6FF.toInt(),
        borderColor = scheme.primary.toArgb(),
        borderWidthDp = 1.5f,
        shadowElevationDp = 4f,
        opacity = 96
    )
    TouchControlVisualStyle.ARCADE -> ControlAppearance(
        shape = if (kind == ControlShapeKind.ROUNDED) {
            CustomTouchControlShape.ROUNDED
        } else {
            CustomTouchControlShape.CIRCLE
        },
        cornerDp = if (kind == ControlShapeKind.DIRECTIONAL) 14 else 12,
        fillColor = 0xFF3A1430.toInt(),
        contentColor = 0xFFFFFFFF.toInt(),
        borderColor = 0xFFFFE29A.toInt(),
        borderWidthDp = 2f,
        shadowElevationDp = 0f,
        opacity = 92
    )
    TouchControlVisualStyle.MINIMAL -> ControlAppearance(
        shape = if (kind == ControlShapeKind.ROUNDED) {
            CustomTouchControlShape.ROUNDED
        } else {
            CustomTouchControlShape.CIRCLE
        },
        cornerDp = if (kind == ControlShapeKind.DIRECTIONAL) 6 else 8,
        fillColor = scheme.surface.toArgb(),
        contentColor = scheme.onSurface.copy(alpha = 0.88f).toArgb(),
        borderColor = scheme.onSurface.copy(alpha = 0.52f).toArgb(),
        borderWidthDp = 1f,
        shadowElevationDp = 0f,
        opacity = 45
    )
}

/** One persisted editor state: what undo/redo and saved layouts swap in and out. */
internal data class EditorLayoutSnapshot(
    val controlLayouts: Map<String, OverlayControlLayout>,
    val customControls: CustomTouchControlLibrary
)

/**
 * Undo/redo over the layouts the host has persisted. The host writes every committed edit (drag end,
 * stepper tap, reset) and hands the new state back; [settle] runs once that state has been quiet for
 * [SETTLE_MILLIS], so a multi-write edit (a reset touches every field of a control) becomes one step.
 */
internal class EditorLayoutHistory(initial: EditorLayoutSnapshot) {
    private val undoStack = ArrayDeque<EditorLayoutSnapshot>()
    private val redoStack = ArrayDeque<EditorLayoutSnapshot>()
    private var stable = initial
    /** Set while the host applies a snapshot we asked for; its echo must not become a new step. */
    private var restoring = false
    var canUndo by mutableStateOf(false)
        private set
    var canRedo by mutableStateOf(false)
        private set

    fun settle(current: EditorLayoutSnapshot) {
        if (current == stable) {
            restoring = false
            return
        }
        if (restoring) {
            restoring = false
        } else {
            undoStack.addLast(stable)
            while (undoStack.size > MAX_STEPS) undoStack.removeFirst()
            redoStack.clear()
        }
        stable = current
        refresh()
    }

    fun undo(): EditorLayoutSnapshot? = move(from = undoStack, to = redoStack)

    fun redo(): EditorLayoutSnapshot? = move(from = redoStack, to = undoStack)

    /** Records [target] as the next state (applying a saved layout), keeping the current one undoable. */
    fun push(target: EditorLayoutSnapshot) {
        if (target == stable) return
        undoStack.addLast(stable)
        while (undoStack.size > MAX_STEPS) undoStack.removeFirst()
        redoStack.clear()
        stable = target
        restoring = true
        refresh()
    }

    private fun move(from: ArrayDeque<EditorLayoutSnapshot>, to: ArrayDeque<EditorLayoutSnapshot>): EditorLayoutSnapshot? {
        val target = from.removeLastOrNull() ?: return null
        to.addLast(stable)
        stable = target
        restoring = true
        refresh()
        return target
    }

    private fun refresh() {
        canUndo = undoStack.isNotEmpty()
        canRedo = redoStack.isNotEmpty()
    }

    companion object {
        const val SETTLE_MILLIS = 350L
        const val MAX_STEPS = 60
    }
}

@SuppressLint("ConfigurationScreenWidthHeight")
/**
 * The editor is a dark overlay drawn over gameplay with its own fixed palette, so it gets a fixed dark color scheme:
 * theme-aware widgets inside it (chips, buttons, switches) would otherwise take a light theme's dark text and vanish
 * on the dark panels. Shapes and UI style still follow the active theme.
 *
 * The controls look as they do in the game: the host provides the applied Hub skin through LocalControlSkin.
 */
@Composable
fun ControlsEditorScreen(
    state: ControlsEditorState,
    onBackClick: () -> Unit,
    subtitle: String? = null,
    manageActivityOrientation: Boolean = true,
    overlayLeftSafeInset: Dp? = null,
    overlayRightSafeInset: Dp? = null,
    overlayTopSafeInset: Dp? = null,
    overlayBottomSafeInset: Dp? = null,
    onUpdateControlOffset: (String, Pair<Float, Float>) -> Unit,
    onUpdateControlOffsets: (Map<String, Pair<Float, Float>>) -> Unit,
    onUpdateControlScale: (String, Int) -> Unit,
    onUpdateControlWidthScale: (String, Int) -> Unit,
    onUpdateControlOpacity: (String, Int) -> Unit,
    onUpdateControlSecondaryAction: (String, String?) -> Unit,
    onSetControlVisible: (String, Boolean) -> Unit,
    onSetStickSurfaceMode: (String, Boolean) -> Unit,
    onResetLayout: () -> Unit,
    onCustomControlsChange: (CustomTouchControlLibrary) -> Unit = {},
    /**
     * Replaces the whole layout (standard overlay + custom buttons) in one step. Enables undo/redo
     * and saved layouts; hosts that cannot replace a layout atomically leave it null.
     */
    onRestoreLayout: ((Map<String, OverlayControlLayout>, CustomTouchControlLibrary) -> Unit)? = null
) {
    // The editor's own panels sit over the game, so they keep a fixed dark scheme; its menus and dialogs
    // use the app theme's colours like every other dialog (see AppThemed).
    val appColorScheme = MaterialTheme.colorScheme
    androidx.compose.material3.MaterialTheme(colorScheme = controlsEditorColorScheme()) {
        androidx.compose.runtime.CompositionLocalProvider(LocalEditorAppColorScheme provides appColorScheme) {
        ControlsEditorScreenContent(
            state = state,
            onBackClick = onBackClick,
            subtitle = subtitle,
            manageActivityOrientation = manageActivityOrientation,
            overlayLeftSafeInset = overlayLeftSafeInset,
            overlayRightSafeInset = overlayRightSafeInset,
            overlayTopSafeInset = overlayTopSafeInset,
            overlayBottomSafeInset = overlayBottomSafeInset,
            onUpdateControlOffset = onUpdateControlOffset,
            onUpdateControlOffsets = onUpdateControlOffsets,
            onUpdateControlScale = onUpdateControlScale,
            onUpdateControlWidthScale = onUpdateControlWidthScale,
            onUpdateControlOpacity = onUpdateControlOpacity,
            onUpdateControlSecondaryAction = onUpdateControlSecondaryAction,
            onSetControlVisible = onSetControlVisible,
            onSetStickSurfaceMode = onSetStickSurfaceMode,
            onResetLayout = onResetLayout,
            onCustomControlsChange = onCustomControlsChange,
            onRestoreLayout = onRestoreLayout
        )
        }
    }
}

/** The app theme's colour scheme, as it was outside the editor's dark panels. */
private val LocalEditorAppColorScheme =
    androidx.compose.runtime.staticCompositionLocalOf<androidx.compose.material3.ColorScheme?> { null }

/** Menus and dialogs opened from the editor: drawn in the app theme's colours, not the editor's dark panel ones. */
@Composable
private fun AppThemed(content: @Composable () -> Unit) {
    val scheme = LocalEditorAppColorScheme.current
    if (scheme == null) {
        content()
    } else {
        androidx.compose.material3.MaterialTheme(
            colorScheme = scheme,
            typography = MaterialTheme.typography,
            shapes = MaterialTheme.shapes
        ) {
            androidx.compose.runtime.CompositionLocalProvider(
                androidx.compose.material3.LocalContentColor provides scheme.onSurface,
                content = content
            )
        }
    }
}

/** The app theme's accent for the editor's active tools and Done; the editor's own blue outside a theme. */
@Composable
private fun editorAccent(): Color = LocalEditorAppColorScheme.current?.primary ?: Color(0xFF3565FF)

@Composable
private fun editorOnAccent(): Color = LocalEditorAppColorScheme.current?.onPrimary ?: Color.White

private fun controlsEditorColorScheme() = androidx.compose.material3.darkColorScheme(
    primary = Color(0xFF7C9BFF),
    onPrimary = Color.White,
    primaryContainer = Color(0xFF3565FF),
    onPrimaryContainer = Color.White,
    secondary = Color(0xFF9DB3FF),
    onSecondary = Color(0xFF0D1424),
    secondaryContainer = Color(0xFF3565FF),
    onSecondaryContainer = Color.White,
    tertiary = Color(0xFF86D7FF),
    onTertiary = Color(0xFF0D1424),
    background = Color(0xFF0D1424),
    onBackground = Color.White,
    surface = Color(0xFF111827),
    onSurface = Color.White,
    surfaceVariant = Color(0xFF1E293B),
    onSurfaceVariant = Color.White.copy(alpha = 0.74f),
    surfaceContainerLowest = Color(0xFF0A101C),
    surfaceContainerLow = Color(0xFF0F1626),
    surfaceContainer = Color(0xFF141C2E),
    surfaceContainerHigh = Color(0xFF1A2338),
    surfaceContainerHighest = Color(0xFF212B42),
    outline = Color.White.copy(alpha = 0.34f),
    outlineVariant = Color.White.copy(alpha = 0.18f)
)

@Composable
private fun ControlsEditorScreenContent(
    state: ControlsEditorState,
    onBackClick: () -> Unit,
    subtitle: String? = null,
    manageActivityOrientation: Boolean = true,
    overlayLeftSafeInset: Dp? = null,
    overlayRightSafeInset: Dp? = null,
    overlayTopSafeInset: Dp? = null,
    overlayBottomSafeInset: Dp? = null,
    onUpdateControlOffset: (String, Pair<Float, Float>) -> Unit,
    onUpdateControlOffsets: (Map<String, Pair<Float, Float>>) -> Unit,
    onUpdateControlScale: (String, Int) -> Unit,
    onUpdateControlWidthScale: (String, Int) -> Unit,
    onUpdateControlOpacity: (String, Int) -> Unit,
    onUpdateControlSecondaryAction: (String, String?) -> Unit,
    onSetControlVisible: (String, Boolean) -> Unit,
    onSetStickSurfaceMode: (String, Boolean) -> Unit,
    onResetLayout: () -> Unit,
    onCustomControlsChange: (CustomTouchControlLibrary) -> Unit = {},
    onRestoreLayout: ((Map<String, OverlayControlLayout>, CustomTouchControlLibrary) -> Unit)? = null
) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val activity = context as? Activity
    var selectedControlId by rememberSaveable { mutableStateOf<String?>(null) }
    var editorControlLayouts by remember { mutableStateOf(state.controlLayouts) }
    var editorCustomControls by remember { mutableStateOf(state.customControls.sanitized()) }
    var selectedControlGeometry by remember { mutableStateOf<EditorControlGeometry?>(null) }
    var comboDialogControlId by remember { mutableStateOf<String?>(null) }
    var standardComboControlId by remember { mutableStateOf<String?>(null) }
    var showCreateComboDialog by remember { mutableStateOf(false) }
    var showControlAdjustPanel by remember { mutableStateOf(false) }
    var deleteCustomCandidate by remember { mutableStateOf<CustomTouchControl?>(null) }
    var showLayoutGrid by rememberSaveable { mutableStateOf(false) }
    var snapToGrid by rememberSaveable { mutableStateOf(false) }
    var groupScalePercent by remember { mutableStateOf(100) }
    val groupScaleAction = remember { mutableStateOf<((Float) -> Unit)?>(null) }
    val layoutHistory = remember {
        EditorLayoutHistory(EditorLayoutSnapshot(state.controlLayouts, state.customControls.sanitized()))
    }
    var showMoreMenu by remember { mutableStateOf(false) }
    var showLayoutsDialog by remember { mutableStateOf(false) }
    val resetSelectedToast = stringResource(R.string.settings_reset_to_default_toast)
    val defaultLayouts = remember(state.stickScale) { AppPreferences.defaultOverlayControlLayouts(state.stickScale) }
    val selectedLayout = selectedControlId?.let { id ->
        editorControlLayouts[id] ?: defaultLayouts[id] ?: OverlayControlLayout()
    }
    val selectedCustomControlId = selectedControlId?.toCustomControlIdOrNull()
    val selectedCustomControl = selectedCustomControlId?.let { id ->
        editorCustomControls.controls.firstOrNull { it.id == id }
    }
    val selectedIsGroup = selectedControlId?.let { it in ControlGroupIds } == true
    val selectedIsStick = selectedControlId == "left_stick" || selectedControlId == "right_stick"
    val selectedStickSurfaceMode = selectedIsStick && (selectedLayout?.surfaceOnly == true)
    val selectedStandardTitle = selectedControlId
        ?.takeUnless { it in ControlGroupIds || it.toCustomControlIdOrNull() != null }
        ?.let { controlTitle(it) }
        .orEmpty()
    val canDuplicateSelected = when {
        editorCustomControls.controls.size >= CustomTouchControlLibrary.MAX_CONTROLS -> false
        selectedCustomControl != null -> true
        selectedControlId != null && !selectedIsGroup ->
            actionIdForControlId(selectedControlId!!) != null && selectedControlGeometry != null
        else -> false
    }
    val copiedNameFor: (String) -> String = { name ->
        resources.getString(R.string.touch_control_creator_copy_name, name)
            .take(CustomTouchControl.MAX_NAME_LENGTH)
    }
    val editorColorScheme = MaterialTheme.colorScheme
    fun editorAppearance(kind: ControlShapeKind): ControlAppearance =
        editorControlAppearance(state.touchControlVisualStyle, kind, editorColorScheme)
    val originalOrientation = remember(activity) {
        activity?.requestedOrientation ?: ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
    }

    LaunchedEffect(state.controlLayouts) {
        editorControlLayouts = state.controlLayouts
    }

    LaunchedEffect(state.customControls) {
        editorCustomControls = state.customControls.sanitized()
    }

    LaunchedEffect(state.controlLayouts, state.customControls) {
        kotlinx.coroutines.delay(EditorLayoutHistory.SETTLE_MILLIS)
        layoutHistory.settle(EditorLayoutSnapshot(state.controlLayouts, state.customControls.sanitized()))
    }

    LaunchedEffect(selectedControlId) {
        showControlAdjustPanel = false
        groupScalePercent = 100
        groupScaleAction.value = null
    }

    fun updateCustomControls(transform: (CustomTouchControlLibrary) -> CustomTouchControlLibrary) {
        val updated = transform(editorCustomControls).sanitized()
        editorCustomControls = updated
        onCustomControlsChange(updated)
    }

    fun setCustomControlLocally(control: CustomTouchControl) {
        editorCustomControls = editorCustomControls.replacing(control)
    }

    fun persistCustomControl(control: CustomTouchControl) {
        updateCustomControls { it.replacing(control) }
    }

    fun persistCustomControlById(controlId: String) {
        val current = editorCustomControls.controls.firstOrNull { it.id == controlId } ?: return
        persistCustomControl(current.copy(updatedAtMillis = System.currentTimeMillis()))
    }

    fun duplicateSelectedControl() {
        if (!canDuplicateSelected) return
        val now = System.currentTimeMillis()
        val sourceCustom = selectedCustomControl
        val duplicate = if (sourceCustom != null) {
            sourceCustom.duplicate(
                id = UUID.randomUUID().toString(),
                name = copiedNameFor(sourceCustom.name),
                nowMillis = now
            )
        } else {
            val controlId = selectedControlId ?: return
            val actionId = actionIdForControlId(controlId) ?: return
            val geometry = selectedControlGeometry ?: return
            editorAppearance(controlShapeKindForControlId(controlId)).applyTo(
                CustomTouchControl(
                    id = UUID.randomUUID().toString(),
                    name = copiedNameFor(selectedStandardTitle.ifEmpty { controlId }),
                    actionId = actionId,
                    secondaryActionId = selectedLayout?.secondaryActionId,
                    label = CustomTouchControl.defaultLabelFor(actionId),
                    positionX = (geometry.positionX + CustomTouchControl.DEFAULT_DUPLICATE_OFFSET)
                        .coerceIn(CustomTouchControl.MIN_POSITION, CustomTouchControl.MAX_POSITION),
                    positionY = (geometry.positionY + CustomTouchControl.DEFAULT_DUPLICATE_OFFSET)
                        .coerceIn(CustomTouchControl.MIN_POSITION, CustomTouchControl.MAX_POSITION),
                    widthDp = geometry.widthDp,
                    heightDp = geometry.heightDp,
                    createdAtMillis = now,
                    updatedAtMillis = now
                )
            ).copy(usesVectorStyle = true)
        }
        val insertIndex = sourceCustom?.let { source ->
            editorCustomControls.controls.indexOfFirst { it.id == source.id }
                .takeIf { it >= 0 }
                ?.plus(1)
        } ?: editorCustomControls.controls.size
        updateCustomControls { library ->
            val controls = library.controls.toMutableList()
            controls.add(insertIndex.coerceIn(0, controls.size), duplicate)
            library.copy(controls = controls)
        }
        selectedControlId = customControlSelectionId(duplicate.id)
        selectedControlGeometry = EditorControlGeometry(
            positionX = duplicate.positionX,
            positionY = duplicate.positionY,
            widthDp = duplicate.widthDp,
            heightDp = duplicate.heightDp
        )
    }

    fun createComboControl(actionId: String, secondaryActionId: String?) {
        if (editorCustomControls.controls.size >= CustomTouchControlLibrary.MAX_CONTROLS) return
        if (actionId !in CustomTouchControl.ALLOWED_ACTION_IDS) return
        val now = System.currentTimeMillis()
        val created = editorAppearance(controlShapeKindForAction(actionId)).applyTo(
            CustomTouchControl(
                id = UUID.randomUUID().toString(),
                name = resources.getString(
                    R.string.touch_control_creator_default_name,
                    editorCustomControls.controls.size + 1
                ).take(CustomTouchControl.MAX_NAME_LENGTH),
                actionId = actionId,
                secondaryActionId = secondaryActionId
                    ?.takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS && it != actionId },
                label = CustomTouchControl.defaultLabelFor(actionId),
                positionX = 0.5f,
                positionY = 0.5f,
                createdAtMillis = now,
                updatedAtMillis = now
            )
        ).copy(usesVectorStyle = true)
        updateCustomControls { it.copy(controls = it.controls + created) }
        selectedControlId = customControlSelectionId(created.id)
    }

    fun applyComboActions(control: CustomTouchControl, actionId: String, secondaryActionId: String?) {
        updateCustomControls { library ->
            library.replacing(
                control.copy(
                    actionId = actionId,
                    secondaryActionId = secondaryActionId?.takeUnless { it == actionId },
                    label = if (control.content == CustomTouchControlContent.SYMBOL) {
                        CustomTouchControl.defaultLabelFor(actionId)
                    } else {
                        control.label
                    },
                    updatedAtMillis = System.currentTimeMillis()
                )
            )
        }
    }

    fun deleteCustomControl(control: CustomTouchControl) {
        updateCustomControls { it.removing(control.id) }
        if (selectedControlId == customControlSelectionId(control.id)) {
            selectedControlId = null
        }
    }

    fun currentLayoutFor(id: String, defaultScale: Int = 100): OverlayControlLayout {
        return editorControlLayouts[id]
            ?: defaultLayouts[id]
            ?: AppPreferences.defaultOverlayControlLayouts(defaultScale)[id]
            ?: OverlayControlLayout(scale = defaultScale)
    }

    fun setControlOffsetLocally(controlId: String, offset: Pair<Float, Float>) {
        val current = currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100)
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(offset = offset))
        }
    }

    fun persistControlPosition(controlId: String) {
        val current = currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100)
        onUpdateControlOffset(controlId, current.offset)
    }

    fun persistControlPositions(controlIds: List<String>) {
        val offsets = controlIds.associateWith { controlId ->
            currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100).offset
        }
        onUpdateControlOffsets(offsets)
    }

    fun setControlVisibleLocally(controlId: String, visible: Boolean) {
        val current = currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100)
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(visible = visible))
        }
        onSetControlVisible(controlId, visible)
    }

    fun setControlScaleLocally(controlId: String, scale: Int) {
        val current = currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100)
        val nextScale = scale.coerceIn(
            AppPreferences.OVERLAY_CONTROL_SCALE_MIN,
            AppPreferences.OVERLAY_CONTROL_SCALE_MAX
        )
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(scale = nextScale))
        }
        onUpdateControlScale(controlId, nextScale)
    }

    fun setControlWidthScaleLocally(controlId: String, widthScale: Int) {
        val current = currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100)
        val nextWidthScale = widthScale.coerceIn(100, 240)
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(widthScale = nextWidthScale))
        }
        onUpdateControlWidthScale(controlId, nextWidthScale)
    }

    fun setControlOpacityLocally(controlId: String, opacity: Int) {
        val current = currentLayoutFor(controlId, if (controlId.contains("stick")) state.stickScale else 100)
        val nextOpacity = opacity.coerceIn(
            AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
            AppPreferences.OVERLAY_CONTROL_OPACITY_MAX
        )
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(opacity = nextOpacity))
        }
        onUpdateControlOpacity(controlId, nextOpacity)
    }

    fun setStickSurfaceModeLocally(controlId: String, enabled: Boolean) {
        if (controlId != "left_stick" && controlId != "right_stick") return
        val current = currentLayoutFor(controlId, state.stickScale)
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(surfaceOnly = enabled))
        }
        onSetStickSurfaceMode(controlId, enabled)
    }

    fun setControlSecondaryActionLocally(controlId: String, secondaryActionId: String?) {
        val current = currentLayoutFor(
            controlId,
            if (controlId.contains("stick")) state.stickScale else 100
        )
        val sanitized = secondaryActionId
            ?.takeIf { it in CustomTouchControl.ALLOWED_ACTION_IDS }
            ?.takeUnless { it == actionIdForControlId(controlId) }
        editorControlLayouts = editorControlLayouts.toMutableMap().apply {
            put(controlId, current.copy(secondaryActionId = sanitized))
        }
        onUpdateControlSecondaryAction(controlId, sanitized)
    }

    fun setControlOffsetsLocally(offsets: Map<String, Pair<Float, Float>>) {
        if (offsets.isEmpty()) return
        val updated = editorControlLayouts.toMutableMap()
        offsets.forEach { (controlId, offset) ->
            val current = currentLayoutFor(
                controlId,
                if (controlId.contains("stick")) state.stickScale else 100
            )
            updated[controlId] = current.copy(offset = offset)
        }
        editorControlLayouts = updated
        onUpdateControlOffsets(offsets)
    }

    fun applyGroupScale(factor: Float) {
        groupScaleAction.value?.invoke(factor)
    }

    fun toggleTargetStickId(): String = if (
        AppPreferences.normalizeStickToggleTarget(state.stickToggleTarget) == AppPreferences.STICK_TOGGLE_LEFT
    ) {
        "left_stick"
    } else {
        "right_stick"
    }

    fun resetControlLayout(controlId: String) {
        val default = defaultLayouts[controlId] ?: OverlayControlLayout()
        editorControlLayouts = editorControlLayouts.toMutableMap().apply { put(controlId, default) }
        onUpdateControlOffset(controlId, default.offset)
        onUpdateControlScale(controlId, default.scale)
        onUpdateControlWidthScale(controlId, default.widthScale)
        onUpdateControlOpacity(controlId, default.opacity)
        onUpdateControlSecondaryAction(controlId, default.secondaryActionId)
        onSetControlVisible(controlId, default.visible)
        if (controlId == "left_stick" || controlId == "right_stick") {
            onSetStickSurfaceMode(controlId, default.surfaceOnly)
        }
    }

    fun resetSelectedControl() {
        val selectedId = selectedControlId ?: return
        val custom = selectedCustomControl
        if (custom != null) {
            val defaults = CustomTouchControl()
            updateCustomControls { library ->
                library.replacing(
                    custom.copy(
                        positionX = defaults.positionX,
                        positionY = defaults.positionY,
                        widthDp = defaults.widthDp,
                        heightDp = defaults.heightDp,
                        opacity = defaults.opacity,
                        updatedAtMillis = System.currentTimeMillis()
                    )
                )
            }
        } else {
            val ids = when (selectedId) {
                ControlGroupDpad -> DpadControlIds.toList()
                ControlGroupActions -> ActionControlIds.toList()
                else -> listOf(selectedId)
            }
            ids.forEach(::resetControlLayout)
            // Keep the stick and its toggle D-pad face in sync after a full reset.
            if (selectedId == toggleTargetStickId() || selectedId == "dpad_toggle") {
                resetControlLayout("dpad_toggle")
            }
        }
        Toast.makeText(context, resetSelectedToast, Toast.LENGTH_SHORT).show()
    }

    fun restoreSnapshot(snapshot: EditorLayoutSnapshot) {
        val restore = onRestoreLayout ?: return
        editorControlLayouts = snapshot.controlLayouts
        editorCustomControls = snapshot.customControls
        // A custom button that the restored layout does not have can no longer stay selected.
        selectedControlId?.toCustomControlIdOrNull()?.let { id ->
            if (snapshot.customControls.controls.none { it.id == id }) selectedControlId = null
        }
        restore(snapshot.controlLayouts, snapshot.customControls)
    }

    fun undoLayout() { layoutHistory.undo()?.let(::restoreSnapshot) }

    fun redoLayout() { layoutHistory.redo()?.let(::restoreSnapshot) }

    fun applyLayoutDocument(document: TouchLayoutDocument) {
        val snapshot = EditorLayoutSnapshot(document.controlLayouts, document.customControls.sanitized())
        layoutHistory.push(snapshot)
        restoreSnapshot(snapshot)
    }

    BackHandler(onBack = onBackClick)

    if (manageActivityOrientation) {
        LaunchedEffect(activity) {
            activity?.requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        }
        // The standalone editor must lay controls out on the same canvas as the game,
        // which runs with the system bars hidden. With the navigation bar showing, its
        // inset pulled right-anchored controls (R1/R2, action pad) inward while
        // left-anchored ones kept their place, so a layout arranged here came out
        // differently in game (e.g. L moved next to R overlapped it in the editor).
        DisposableEffect(activity) {
            val window = activity?.window
            val controller = window?.let { WindowCompat.getInsetsController(it, it.decorView) }
            controller?.systemBarsBehavior =
                WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            controller?.hide(WindowInsetsCompat.Type.systemBars())
            onDispose {
                activity?.requestedOrientation = originalOrientation
                // The app shell keeps the status bar hidden and the navigation bar shown.
                controller?.show(WindowInsetsCompat.Type.navigationBars())
            }
        }
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Color.Black.copy(alpha = 0.34f))
        )

        // As large as in the game, whatever the scale of the interface.
        CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr, LocalDensity provides ownSizeDensity()) {
            PreviewLayout(
                state = state,
                controlLayouts = editorControlLayouts,
                customControls = editorCustomControls.controls,
                selectedControlId = selectedControlId,
                showGrid = showLayoutGrid,
                snapToGrid = snapToGrid,
                groupScaleAction = groupScaleAction,
                onSelectControl = { selectedControlId = it },
                onSetControlOffset = ::setControlOffsetLocally,
                onUpdateControlScale = ::setControlScaleLocally,
                onUpdateControlOffsets = ::setControlOffsetsLocally,
                onCommitControlPosition = ::persistControlPosition,
                onCommitControlPositions = ::persistControlPositions,
                onSetCustomControlPosition = { controlId, x, y ->
                    val current = editorCustomControls.controls.firstOrNull { it.id == controlId } ?: return@PreviewLayout
                    setCustomControlLocally(current.copy(positionX = x, positionY = y))
                },
                onCommitCustomControlPosition = ::persistCustomControlById,
                onSelectedGeometryChange = { selectedControlGeometry = it },
                overlayLeftSafeInset = overlayLeftSafeInset?.inOwnSize(),
                overlayRightSafeInset = overlayRightSafeInset?.inOwnSize(),
                overlayTopSafeInset = overlayTopSafeInset?.inOwnSize(),
                overlayBottomSafeInset = overlayBottomSafeInset?.inOwnSize(),
                modifier = Modifier.fillMaxSize()
            )
        }

        Column(
            modifier = Modifier
                .align(Alignment.TopCenter)
                .padding(top = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Surface(
                modifier = Modifier.padding(horizontal = 16.dp),
                color = editorAccent().copy(alpha = 0.9f),
                shape = neonShape(16.dp)
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 18.dp, vertical = 10.dp),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Text(
                        text = stringResource(R.string.controls_editor_title),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                        color = editorOnAccent()
                    )
                    subtitle?.let {
                        Text(
                            text = it,
                            style = MaterialTheme.typography.labelMedium,
                            color = editorOnAccent().copy(alpha = 0.84f),
                            maxLines = 1
                        )
                    }
                    selectedControlId?.let {
                        Text(
                            text = selectedCustomControl?.name ?: controlTitle(it),
                            style = MaterialTheme.typography.labelMedium,
                            color = editorOnAccent().copy(alpha = 0.84f)
                        )
                    }
                }
            }

            val toolbarScroll = rememberScrollState()
            Row(
                modifier = Modifier.padding(top = 10.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                // Small screens cannot fit every tool: the tools scroll right up to the screen edges,
                // while Done stays pinned so it never scrolls out of reach.
                Row(
                    modifier = Modifier
                        .weight(1f, fill = false)
                        .fadingHorizontalScroll(toolbarScroll)
                        .padding(start = 16.dp, end = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    if (onRestoreLayout != null) {
                        EditorToolButton(
                            icon = Icons.AutoMirrored.Rounded.Undo,
                            contentDescription = stringResource(R.string.controls_editor_undo),
                            enabled = layoutHistory.canUndo,
                            onClick = ::undoLayout,
                            testTag = "controls_editor_undo"
                        )
                        EditorToolButton(
                            icon = Icons.AutoMirrored.Rounded.Redo,
                            contentDescription = stringResource(R.string.controls_editor_redo),
                            enabled = layoutHistory.canRedo,
                            onClick = ::redoLayout,
                            testTag = "controls_editor_redo"
                        )
                    }

                    OutlinedButton(
                        onClick = { resetSelectedControl() },
                        enabled = selectedControlId != null,
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = Color.White.copy(alpha = 0.08f),
                            contentColor = Color.White
                        ),
                        modifier = Modifier.testTag("controls_editor_reset_selected")
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.RestartAlt,
                            contentDescription = stringResource(R.string.controls_editor_reset_selected)
                        )
                    }

                    OutlinedButton(
                        onClick = {
                            val customControl = selectedCustomControl
                            selectedControlId?.let { controlId ->
                                when {
                                    customControl != null -> updateCustomControls { library ->
                                        library.replacing(
                                            customControl.copy(
                                                enabled = !customControl.enabled,
                                                updatedAtMillis = System.currentTimeMillis()
                                            )
                                        )
                                    }
                                    controlId !in ControlGroupIds -> {
                                        val nextVisible = !(selectedLayout?.visible ?: true)
                                        val toggleStickId = if (
                                            AppPreferences.normalizeStickToggleTarget(state.stickToggleTarget) ==
                                            AppPreferences.STICK_TOGGLE_LEFT
                                        ) {
                                            "left_stick"
                                        } else {
                                            "right_stick"
                                        }
                                        // The stick and its toggle D-pad share one slot. Showing
                                        // either hides the other, but hiding one never forces its
                                        // counterpart back on, so both can stay hidden.
                                        val visibility = resolveControlVisibilityToggle(
                                            controlId = controlId,
                                            nextVisible = nextVisible,
                                            toggleStickId = toggleStickId
                                        )
                                        setControlVisibleLocally(controlId, visibility.controlVisible)
                                        visibility.pairedControlId?.let { pairedId ->
                                            setControlVisibleLocally(pairedId, visibility.pairedControlVisible)
                                        }
                                    }
                                }
                            }
                        },
                        enabled = selectedControlId != null && !selectedIsGroup,
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = Color.White.copy(alpha = 0.08f),
                            contentColor = Color.White
                        )
                    ) {
                        val isVisible = selectedCustomControl?.enabled ?: (selectedLayout?.visible != false)
                        Icon(
                            imageVector = if (isVisible) {
                                Icons.Rounded.Visibility
                            } else {
                                Icons.Rounded.VisibilityOff
                            },
                            contentDescription = null
                        )
                    }

                    OutlinedButton(
                        onClick = { showCreateComboDialog = true },
                        enabled = editorCustomControls.controls.size < CustomTouchControlLibrary.MAX_CONTROLS,
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = Color.White.copy(alpha = 0.08f),
                            contentColor = Color.White
                        ),
                        modifier = Modifier.testTag("controls_editor_add_button")
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Add,
                            contentDescription = stringResource(R.string.touch_control_creator_create)
                        )
                    }

                    OutlinedButton(
                        onClick = { duplicateSelectedControl() },
                        enabled = canDuplicateSelected,
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = Color.White.copy(alpha = 0.08f),
                            contentColor = Color.White
                        ),
                        modifier = Modifier.testTag("controls_editor_duplicate")
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.ContentCopy,
                            contentDescription = stringResource(R.string.touch_control_creator_duplicate)
                        )
                    }

                    OutlinedButton(
                        onClick = {
                            showControlAdjustPanel = !showControlAdjustPanel
                            if (showControlAdjustPanel) comboDialogControlId = null
                        },
                        enabled = selectedControlId != null,
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = if (showControlAdjustPanel) editorAccent() else Color.White.copy(alpha = 0.08f),
                            contentColor = if (showControlAdjustPanel) editorOnAccent() else Color.White
                        ),
                        modifier = Modifier.testTag("controls_editor_adjust")
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Tune,
                            contentDescription = stringResource(R.string.settings_edit_controls_action)
                        )
                    }

                    if (selectedIsStick) {
                        OutlinedButton(
                            onClick = {
                                selectedControlId?.let { controlId ->
                                    setStickSurfaceModeLocally(controlId, !selectedStickSurfaceMode)
                                }
                            },
                            shape = neonShape(16.dp),
                            contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                            colors = ButtonDefaults.outlinedButtonColors(
                                containerColor = if (selectedStickSurfaceMode) {
                                    editorAccent()
                                } else {
                                    Color.White.copy(alpha = 0.06f)
                                },
                                contentColor = if (selectedStickSurfaceMode) {
                                    editorOnAccent()
                                } else {
                                    Color.White.copy(alpha = 0.58f)
                                }
                            )
                        ) {
                            Icon(Icons.Rounded.TouchApp, contentDescription = null)
                        }
                    }

                    OutlinedButton(
                        onClick = { showLayoutGrid = !showLayoutGrid },
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = if (showLayoutGrid) editorAccent() else Color.White.copy(alpha = 0.08f),
                            contentColor = if (showLayoutGrid) editorOnAccent() else Color.White
                        ),
                        modifier = Modifier.testTag("controls_editor_grid_toggle")
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.GridOn,
                            contentDescription = stringResource(R.string.controls_editor_show_grid)
                        )
                    }

                    OutlinedButton(
                        onClick = { snapToGrid = !snapToGrid },
                        shape = neonShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                        colors = ButtonDefaults.outlinedButtonColors(
                            containerColor = if (snapToGrid) editorAccent() else Color.White.copy(alpha = 0.08f),
                            contentColor = if (snapToGrid) editorOnAccent() else Color.White
                        ),
                        modifier = Modifier.testTag("controls_editor_snap_toggle")
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Grid4x4,
                            contentDescription = stringResource(R.string.controls_editor_snap_grid)
                        )
                    }

                    Box {
                        EditorToolButton(
                            icon = Icons.Rounded.MoreVert,
                            contentDescription = stringResource(R.string.controls_editor_more),
                            active = showMoreMenu,
                            onClick = { showMoreMenu = true },
                            testTag = "controls_editor_more"
                        )
                        AppThemed {
                            DropdownMenu(
                                expanded = showMoreMenu,
                                onDismissRequest = { showMoreMenu = false }
                            ) {
                                if (onRestoreLayout != null) {
                                    DropdownMenuItem(
                                        text = { Text(stringResource(R.string.controls_editor_layouts)) },
                                        leadingIcon = { Icon(Icons.Rounded.Bookmarks, contentDescription = null) },
                                        onClick = {
                                            showMoreMenu = false
                                            showLayoutsDialog = true
                                        }
                                    )
                                }
                                DropdownMenuItem(
                                    text = { Text(stringResource(R.string.controls_editor_reset_all)) },
                                    leadingIcon = { Icon(Icons.Rounded.Refresh, contentDescription = null) },
                                    onClick = {
                                        showMoreMenu = false
                                        onResetLayout()
                                    }
                                )
                        }
                        }
                    }
                }

                Button(
                    onClick = onBackClick,
                    shape = neonShape(16.dp),
                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = editorAccent(),
                        contentColor = editorOnAccent()
                    ),
                    modifier = Modifier.padding(end = 16.dp)
                ) {
                    Text(stringResource(R.string.controls_editor_done), maxLines = 1)
                }
            }

            selectedControlId?.let { controlId ->
                val customControl = selectedCustomControl
                // A combo is a second action on top of a single one. A D-pad cluster, a stick or
                // any other control without its own action has nothing to combine, so the card
                // must stay hidden instead of opening a dialog that falls back to the default
                // face button.
                val comboActionSupported = customControl != null || actionIdForControlId(controlId) != null
                if (showControlAdjustPanel && selectedIsGroup) {
                    AdjustPanel(
                        title = controlTitle(controlId),
                        onDismiss = { showControlAdjustPanel = false },
                        modifier = Modifier.padding(top = 8.dp, start = 16.dp, end = 16.dp)
                    ) {
                        AdjustStepper(
                            valueText = stringResource(
                                R.string.controls_editor_group_scale_value,
                                groupScalePercent
                            ),
                            minusEnabled = groupScalePercent > GroupScaleMinPercent,
                            plusEnabled = groupScalePercent < GroupScaleMaxPercent,
                            onMinus = {
                                val next = (groupScalePercent - GroupScaleStepPercent)
                                    .coerceAtLeast(GroupScaleMinPercent)
                                applyGroupScale(next.toFloat() / groupScalePercent.toFloat())
                                groupScalePercent = next
                            },
                            onPlus = {
                                val next = (groupScalePercent + GroupScaleStepPercent)
                                    .coerceAtMost(GroupScaleMaxPercent)
                                applyGroupScale(next.toFloat() / groupScalePercent.toFloat())
                                groupScalePercent = next
                            }
                        )
                    }
                } else if (showControlAdjustPanel) {
                    val scale = selectedLayout?.scale
                        ?: if (controlId.contains("stick")) state.stickScale else 100
                    val isStickPanel = customControl == null &&
                        (controlId == "left_stick" || controlId == "right_stick") &&
                        (selectedLayout?.surfaceOnly == true)
                    val opacity = customControl?.opacity
                        ?: selectedLayout?.opacity
                        ?: AppPreferences.OVERLAY_CONTROL_OPACITY_DEFAULT

                    fun applyOpacity(next: Int) {
                        if (customControl != null) {
                            updateCustomControls { library ->
                                library.replacing(
                                    customControl.copy(
                                        opacity = next.coerceIn(
                                            CustomTouchControl.MIN_OPACITY,
                                            CustomTouchControl.MAX_OPACITY
                                        ),
                                        updatedAtMillis = System.currentTimeMillis()
                                    )
                                )
                            }
                        } else {
                            setControlOpacityLocally(controlId, next)
                        }
                    }

                    AdjustPanel(
                        title = customControl?.name ?: controlTitle(controlId),
                        onDismiss = { showControlAdjustPanel = false },
                        modifier = Modifier.padding(top = 8.dp, start = 16.dp, end = 16.dp)
                    ) {
                        if (customControl != null) {
                            AdjustStepper(
                                    valueText = "${customControl.widthDp}×${customControl.heightDp} dp",
                                    minusEnabled = customControl.widthDp > CustomTouchControl.MIN_SIZE_DP ||
                                        customControl.heightDp > CustomTouchControl.MIN_SIZE_DP,
                                    plusEnabled = customControl.widthDp < CustomTouchControl.MAX_SIZE_DP ||
                                        customControl.heightDp < CustomTouchControl.MAX_SIZE_DP,
                                    onMinus = {
                                        updateCustomControls { library ->
                                            library.replacing(
                                                customControl.copy(
                                                    widthDp = (customControl.widthDp - CustomControlSizeStepDp)
                                                        .coerceAtLeast(CustomTouchControl.MIN_SIZE_DP),
                                                    heightDp = (customControl.heightDp - CustomControlSizeStepDp)
                                                        .coerceAtLeast(CustomTouchControl.MIN_SIZE_DP),
                                                    updatedAtMillis = System.currentTimeMillis()
                                                )
                                            )
                                        }
                                    },
                                    onPlus = {
                                        updateCustomControls { library ->
                                            library.replacing(
                                                customControl.copy(
                                                    widthDp = (customControl.widthDp + CustomControlSizeStepDp)
                                                        .coerceAtMost(CustomTouchControl.MAX_SIZE_DP),
                                                    heightDp = (customControl.heightDp + CustomControlSizeStepDp)
                                                        .coerceAtMost(CustomTouchControl.MAX_SIZE_DP),
                                                    updatedAtMillis = System.currentTimeMillis()
                                                )
                                            )
                                        }
                                    }
                                )
                            } else {
                                AdjustStepper(
                                    valueText = stringResource(R.string.controls_editor_size_value, scale),
                                    minusEnabled = scale > AppPreferences.OVERLAY_CONTROL_SCALE_MIN,
                                    plusEnabled = scale < AppPreferences.OVERLAY_CONTROL_SCALE_MAX,
                                    onMinus = { setControlScaleLocally(controlId, scale - 10) },
                                    onPlus = { setControlScaleLocally(controlId, scale + 10) }
                                )
                            }
                            if (isStickPanel) {
                                val widthScale = selectedLayout.widthScale
                                AdjustStepper(
                                    valueText = stringResource(R.string.controls_editor_width_value, widthScale),
                                    minusEnabled = widthScale > 100,
                                    plusEnabled = widthScale < 240,
                                    onMinus = { setControlWidthScaleLocally(controlId, widthScale - 10) },
                                    onPlus = { setControlWidthScaleLocally(controlId, widthScale + 10) }
                                )
                            }
                            AdjustStepper(
                                valueText = stringResource(
                                    R.string.controls_editor_opacity_value,
                                    opacity
                                ),
                                minusEnabled = opacity > AppPreferences.OVERLAY_CONTROL_OPACITY_MIN,
                                plusEnabled = opacity < AppPreferences.OVERLAY_CONTROL_OPACITY_MAX,
                                onMinus = { applyOpacity(opacity - 10) },
                                onPlus = { applyOpacity(opacity + 10) }
                            )
                        }
                    }

                if (!selectedIsGroup && !showControlAdjustPanel && comboActionSupported) {
                Surface(
                    modifier = Modifier.padding(top = 8.dp, start = 16.dp, end = 16.dp),
                    color = Color(0xFF111827).copy(alpha = 0.82f),
                    shape = neonShape(16.dp)
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        val currentSecondaryActionId =
                            customControl?.secondaryActionId ?: selectedLayout?.secondaryActionId
                        OutlinedButton(
                            onClick = {
                                showControlAdjustPanel = false
                                if (customControl != null) {
                                    comboDialogControlId = customControl.id
                                } else {
                                    standardComboControlId = controlId
                                }
                            },
                            shape = neonShape(14.dp),
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                            colors = ButtonDefaults.outlinedButtonColors(
                                containerColor = Color.White.copy(alpha = 0.08f),
                                contentColor = Color.White
                            ),
                            modifier = Modifier.testTag("controls_editor_combo")
                        ) {
                            Text(
                                if (currentSecondaryActionId != null) {
                                    stringResource(R.string.touch_control_creator_combo_action) +
                                        " · " + actionLabel(currentSecondaryActionId)
                                } else {
                                    stringResource(R.string.touch_control_creator_combo_action)
                                }
                            )
                        }
                        if (customControl != null) {
                            OutlinedButton(
                                onClick = { deleteCustomCandidate = customControl },
                                shape = neonShape(14.dp),
                                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                                colors = ButtonDefaults.outlinedButtonColors(
                                    containerColor = Color.White.copy(alpha = 0.08f),
                                    contentColor = Color.White
                                ),
                                modifier = Modifier.testTag("controls_editor_delete_custom")
                            ) {
                                Icon(Icons.Rounded.Delete, contentDescription = null)
                            }
                        }
                    }
                }
                }
            }
        }
    }

    if (showLayoutsDialog && onRestoreLayout != null) {
        AppThemed {
            TouchLayoutsDialog(
                current = { TouchLayoutDocument(name = "", controlLayouts = editorControlLayouts, customControls = editorCustomControls) },
                onApply = ::applyLayoutDocument,
                onDismiss = { showLayoutsDialog = false }
            )
        }
    }

    if (showCreateComboDialog) {
        ComboActionDialog(
            title = stringResource(R.string.touch_control_creator_create),
            initialActionId = CustomTouchControl.DEFAULT_ACTION_ID,
            initialSecondaryActionId = null,
            confirmLabel = stringResource(R.string.controls_editor_done),
            onDismiss = { showCreateComboDialog = false },
            onConfirm = { actionId, secondaryActionId ->
                createComboControl(actionId, secondaryActionId)
                showCreateComboDialog = false
            }
        )
    }

    val comboDialogControl = comboDialogControlId?.let { id ->
        editorCustomControls.controls.firstOrNull { it.id == id }
    }
    if (comboDialogControl != null) {
        ComboActionDialog(
            title = stringResource(R.string.touch_control_creator_combo_action),
            initialActionId = comboDialogControl.actionId,
            initialSecondaryActionId = comboDialogControl.secondaryActionId,
            confirmLabel = stringResource(R.string.controls_editor_done),
            onDismiss = { comboDialogControlId = null },
            onConfirm = { actionId, secondaryActionId ->
                applyComboActions(comboDialogControl, actionId, secondaryActionId)
                comboDialogControlId = null
            }
        )
    }

    val standardComboControlIdValue = standardComboControlId
    if (standardComboControlIdValue != null) {
        val standardSecondaryActionId = (
            editorControlLayouts[standardComboControlIdValue]
                ?: defaultLayouts[standardComboControlIdValue]
            )?.secondaryActionId
        ComboActionDialog(
            title = stringResource(R.string.touch_control_creator_combo_action),
            initialActionId = actionIdForControlId(standardComboControlIdValue)
                ?: CustomTouchControl.DEFAULT_ACTION_ID,
            initialSecondaryActionId = standardSecondaryActionId,
            confirmLabel = stringResource(R.string.controls_editor_done),
            primaryEditable = false,
            onDismiss = { standardComboControlId = null },
            onConfirm = { _, secondaryActionId ->
                setControlSecondaryActionLocally(standardComboControlIdValue, secondaryActionId)
                standardComboControlId = null
            }
        )
    }

    deleteCustomCandidate?.let { candidate ->
        AppThemed {
            AppAlertDialog(
                onDismissRequest = { deleteCustomCandidate = null },
                title = { Text(stringResource(R.string.touch_control_creator_delete_title)) },
                text = {
                    Text(
                        stringResource(
                            R.string.touch_control_creator_delete_message,
                            candidate.name
                        )
                    )
                },
                confirmButton = {
                    TextButton(
                        onClick = {
                            deleteCustomControl(candidate)
                            deleteCustomCandidate = null
                        },
                        modifier = Modifier.testTag("controls_editor_confirm_delete_custom")
                    ) {
                        Text(stringResource(R.string.touch_control_creator_delete))
                    }
                },
                dismissButton = {
                    TextButton(onClick = { deleteCustomCandidate = null }) {
                        Text(stringResource(R.string.theme_manager_cancel))
                    }
                }
            )
        }
    }
}

@Composable
private fun EditorToolButton(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    contentDescription: String,
    onClick: () -> Unit,
    enabled: Boolean = true,
    active: Boolean = false,
    testTag: String? = null
) {
    OutlinedButton(
        onClick = onClick,
        enabled = enabled,
        shape = neonShape(16.dp),
        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
        colors = ButtonDefaults.outlinedButtonColors(
            containerColor = if (active) editorAccent() else Color.White.copy(alpha = 0.08f),
            contentColor = if (active) editorOnAccent() else Color.White
        ),
        modifier = if (testTag != null) Modifier.testTag(testTag) else Modifier
    ) {
        Icon(imageVector = icon, contentDescription = contentDescription)
    }
}

@Composable
private fun AdjustPanel(
    title: String,
    onDismiss: () -> Unit,
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit
) {
    Surface(
        modifier = modifier.testTag("controls_editor_adjust_panel"),
        color = Color(0xFF111827).copy(alpha = 0.92f),
        shape = neonShape(16.dp)
    ) {
        Column(
            modifier = Modifier
                .widthIn(min = 280.dp, max = 420.dp)
                .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = title,
                    modifier = Modifier.weight(1f),
                    style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                    color = Color.White,
                    maxLines = 1
                )
                IconButton(
                    onClick = onDismiss,
                    modifier = Modifier.size(28.dp)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Close,
                        contentDescription = stringResource(R.string.controls_editor_done),
                        tint = Color.White.copy(alpha = 0.86f)
                    )
                }
            }
            content()
        }
    }
}

@Composable
private fun AdjustStepper(
    valueText: String,
    minusEnabled: Boolean,
    plusEnabled: Boolean,
    onMinus: () -> Unit,
    onPlus: () -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        OutlinedButton(
            onClick = onMinus,
            enabled = minusEnabled,
            shape = neonShape(14.dp),
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
            colors = ButtonDefaults.outlinedButtonColors(
                containerColor = Color.White.copy(alpha = 0.08f),
                contentColor = Color.White
            )
        ) {
            Icon(Icons.Rounded.Remove, contentDescription = null)
        }
        Text(
            text = valueText,
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
            color = Color.White,
            maxLines = 1,
            modifier = Modifier
                .weight(1f)
                .padding(horizontal = 10.dp)
        )
        OutlinedButton(
            onClick = onPlus,
            enabled = plusEnabled,
            shape = neonShape(14.dp),
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
            colors = ButtonDefaults.outlinedButtonColors(
                containerColor = Color.White.copy(alpha = 0.08f),
                contentColor = Color.White
            )
        ) {
            Icon(Icons.Rounded.Add, contentDescription = null)
        }
    }
}

@Composable
private fun ComboActionDialog(
    title: String,
    initialActionId: String,
    initialSecondaryActionId: String?,
    confirmLabel: String,
    primaryEditable: Boolean = true,
    onDismiss: () -> Unit,
    onConfirm: (String, String?) -> Unit
) {
    var actionId by remember(initialActionId) { mutableStateOf(initialActionId) }
    var secondaryActionId by remember(initialSecondaryActionId) {
        mutableStateOf(initialSecondaryActionId)
    }
    AppThemed {
    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false)
    ) {
        Surface(
            modifier = Modifier
                .padding(horizontal = 24.dp, vertical = 16.dp)
                .widthIn(max = 560.dp)
                .fillMaxWidth()
                .testTag("controls_editor_combo_dialog"),
            shape = neonShape(24.dp),
            color = MaterialTheme.colorScheme.surface,
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)),
            shadowElevation = 16.dp
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState())
                    .padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = title,
                        modifier = Modifier.weight(1f),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface,
                        maxLines = 1
                    )
                    IconButton(onClick = onDismiss) {
                        Icon(
                            imageVector = Icons.Rounded.Close,
                            contentDescription = stringResource(R.string.theme_manager_cancel),
                            tint = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }

                ComboActionPreview(
                    primaryLabel = actionLabel(actionId),
                    secondaryLabel = secondaryActionId?.let { actionLabel(it) }
                )

                ComboActionSection(
                    title = stringResource(R.string.touch_control_creator_action)
                ) {
                    if (primaryEditable) {
                        ActionSelector(
                            selectedActionId = actionId,
                            testTagPrefix = "controls_editor_combo_primary",
                            onSelect = { selected ->
                                selected?.let { action ->
                                    actionId = action
                                    if (secondaryActionId == action) secondaryActionId = null
                                }
                            }
                        )
                    } else {
                        ComboActionBadge(
                            label = actionLabel(actionId),
                            highlighted = true
                        )
                    }
                }

                ComboActionSection(
                    title = stringResource(R.string.touch_control_creator_combo_action),
                    description = stringResource(R.string.touch_control_creator_combo_action_desc)
                ) {
                    ActionSelector(
                        selectedActionId = secondaryActionId,
                        excludedActionId = actionId,
                        allowNone = true,
                        testTagPrefix = "controls_editor_combo_secondary",
                        onSelect = { secondaryActionId = it }
                    )
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.End,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    TextButton(onClick = onDismiss) {
                        Text(stringResource(R.string.theme_manager_cancel))
                    }
                    Button(
                        onClick = { onConfirm(actionId, secondaryActionId) },
                        modifier = Modifier
                            .padding(start = 8.dp)
                            .testTag("controls_editor_combo_confirm"),
                        shape = neonShape(14.dp)
                    ) {
                        Text(confirmLabel)
                    }
                }
            }
        }
    }
    }
}

@Composable
private fun ComboActionPreview(
    primaryLabel: String,
    secondaryLabel: String?
) {
    Surface(
        color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.05f),
        shape = neonShape(16.dp),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.6f))
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.Center
        ) {
            ComboActionBadge(label = primaryLabel, highlighted = true)
            Text(
                text = "+",
                modifier = Modifier.padding(horizontal = 12.dp),
                style = MaterialTheme.typography.titleLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            if (secondaryLabel != null) {
                ComboActionBadge(label = secondaryLabel, highlighted = false)
            } else {
                Text(
                    text = "—",
                    style = MaterialTheme.typography.titleLarge,
                    color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.6f)
                )
            }
        }
    }
}

@Composable
private fun ComboActionBadge(
    label: String,
    highlighted: Boolean
) {
    Surface(
        color = if (highlighted) {
            MaterialTheme.colorScheme.primary.copy(alpha = 0.18f)
        } else {
            MaterialTheme.colorScheme.tertiary.copy(alpha = 0.16f)
        },
        shape = neonShape(12.dp),
        border = BorderStroke(
            width = 1.dp,
            color = if (highlighted) {
                MaterialTheme.colorScheme.primary.copy(alpha = 0.6f)
            } else {
                MaterialTheme.colorScheme.tertiary.copy(alpha = 0.5f)
            }
        )
    ) {
        Text(
            text = label,
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 6.dp),
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
            color = MaterialTheme.colorScheme.onSurface
        )
    }
}

@Composable
private fun ComboActionSection(
    title: String,
    description: String? = null,
    content: @Composable () -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = title,
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
            color = MaterialTheme.colorScheme.primary
        )
        description?.let {
            Text(
                text = it,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
        content()
    }
}

@Composable
private fun controlTitle(controlId: String): String = when (controlId) {
    "l2" -> "L2"
    "l1" -> "L1"
    "r2" -> "R2"
    "r1" -> "R1"
    ControlGroupDpad -> "D-pad"
    ControlGroupActions -> "Face Buttons"
    "dpad_up" -> stringResource(R.string.settings_gamepad_action_dpad_up)
    "dpad_down" -> stringResource(R.string.settings_gamepad_action_dpad_down)
    "dpad_left" -> stringResource(R.string.settings_gamepad_action_dpad_left)
    "dpad_right" -> stringResource(R.string.settings_gamepad_action_dpad_right)
    "dpad_cluster" -> "Extra D-pad"
    "dpad_toggle" -> stringResource(R.string.settings_stick_toggle_button)
    "left_stick" -> "Left Stick"
    "triangle" -> stringResource(R.string.settings_gamepad_action_triangle)
    "square" -> stringResource(R.string.settings_gamepad_action_square)
    "circle" -> stringResource(R.string.settings_gamepad_action_circle)
    "cross" -> stringResource(R.string.settings_gamepad_action_cross)
    "right_stick" -> "Right Stick"
    "select" -> stringResource(R.string.settings_gamepad_action_select)
    "left_input_toggle" -> stringResource(R.string.settings_stick_toggle_button)
    "pressure" -> stringResource(R.string.settings_gamepad_action_pressure)
    "start" -> stringResource(R.string.settings_gamepad_action_start)
    "l3" -> stringResource(R.string.settings_gamepad_action_l3)
    "r3" -> stringResource(R.string.settings_gamepad_action_r3)
    else -> controlId
}

@SuppressLint("ConfigurationScreenWidthHeight")
@Composable
private fun PreviewLayout(
    state: ControlsEditorState,
    controlLayouts: Map<String, OverlayControlLayout>,
    customControls: List<CustomTouchControl>,
    selectedControlId: String?,
    showGrid: Boolean,
    snapToGrid: Boolean,
    groupScaleAction: MutableState<((Float) -> Unit)?>,
    onSelectControl: (String) -> Unit,
    onSetControlOffset: (String, Pair<Float, Float>) -> Unit,
    onUpdateControlScale: (String, Int) -> Unit,
    onUpdateControlOffsets: (Map<String, Pair<Float, Float>>) -> Unit,
    onCommitControlPosition: (String) -> Unit,
    onCommitControlPositions: (List<String>) -> Unit,
    onSetCustomControlPosition: (String, Float, Float) -> Unit,
    onCommitCustomControlPosition: (String) -> Unit,
    onSelectedGeometryChange: (EditorControlGeometry?) -> Unit,
    modifier: Modifier = Modifier,
    overlayLeftSafeInset: Dp? = null,
    overlayRightSafeInset: Dp? = null,
    overlayTopSafeInset: Dp? = null,
    overlayBottomSafeInset: Dp? = null
) {
    val density = LocalDensity.current
    val safeDrawingPadding = WindowInsets.safeDrawing.asPaddingValues()
    val safeLeftInset = overlayLeftSafeInset
        ?: safeDrawingPadding.calculateLeftPadding(LayoutDirection.Ltr)
    val safeRightInset = overlayRightSafeInset
        ?: safeDrawingPadding.calculateRightPadding(LayoutDirection.Ltr)
    val safeTop = overlayTopSafeInset
        ?: safeDrawingPadding.calculateTopPadding()
    val safeBottom = overlayBottomSafeInset ?: safeDrawingPadding.calculateBottomPadding()
    BoxWithConstraints(
        modifier = modifier.fillMaxSize()
    ) {
        val gridStepDp = 24.dp
        // Sub-cell drag remainder per control, kept between drag events so snapping
        // never swallows slow movements. The drag gesture reports selection on every
        // event, so the remainder is only cleared when a gesture actually ends.
        val snapResiduals = remember { mutableMapOf<String, Pair<Float, Float>>() }
        val selectControl: (String) -> Unit = onSelectControl
        val commitControl: (String) -> Unit = { id ->
            snapResiduals.clear()
            onCommitControlPosition(id)
        }
        val commitCustomControl: (String) -> Unit = { id ->
            snapResiduals.clear()
            onCommitCustomControlPosition(id)
        }
        if (showGrid) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .drawBehind {
                        val stepPx = gridStepDp.toPx()
                        if (stepPx <= 0f) return@drawBehind
                        var x = stepPx
                        while (x < size.width) {
                            drawLine(
                                color = Color.White.copy(alpha = 0.14f),
                                start = androidx.compose.ui.geometry.Offset(x, 0f),
                                end = androidx.compose.ui.geometry.Offset(x, size.height),
                                strokeWidth = 1f
                            )
                            x += stepPx
                        }
                        var y = stepPx
                        while (y < size.height) {
                            drawLine(
                                color = Color.White.copy(alpha = 0.14f),
                                start = androidx.compose.ui.geometry.Offset(0f, y),
                                end = androidx.compose.ui.geometry.Offset(size.width, y),
                                strokeWidth = 1f
                            )
                            y += stepPx
                        }
                    }
            )
        }

        val layout = buildOverlayCanvasLayout(
            canvasWidth = maxWidth,
            canvasHeight = maxHeight,
            density = density,
            scaleFactor = state.overlayScale / 100f,
            stickScaleFactor = state.stickScale / 100f,
            dpadOffset = state.dpadOffset,
            lstickOffset = state.lstickOffset,
            rstickOffset = state.rstickOffset,
            actionOffset = state.actionOffset,
            lbtnOffset = state.lbtnOffset,
            rbtnOffset = state.rbtnOffset,
            centerOffset = state.centerOffset,
            controlLayouts = controlLayouts,
            safeLeftInset = safeLeftInset,
            safeRightInset = safeRightInset,
            safeTopInset = safeTop,
            safeBottomInset = safeBottom,
            previewMode = true,
            stickToggleTarget = state.stickToggleTarget
        )

        val showLeftStick = layout.leftStick?.visible == true
        val showIndependentDpad = layout.dpadCluster?.visible == true
        val showToggleDpad = layout.toggleDpad?.visible == true

        fun shouldShowButton(id: String): Boolean = when (id) {
            "dpad_up", "dpad_down", "dpad_left", "dpad_right" ->
                !showLeftStick && !showIndependentDpad && !showToggleDpad
            else -> true
        }

        fun clampOffset(
            currentOffset: Pair<Float, Float>,
            delta: Pair<Float, Float>,
            baseX: Dp,
            baseY: Dp,
            width: Dp,
            height: Dp
        ): Pair<Float, Float> {
            val baseXPx = with(density) { baseX.toPx() }
            val baseYPx = with(density) { baseY.toPx() }
            val currentX = baseXPx + currentOffset.first
            val currentY = baseYPx + currentOffset.second
            val widthPx = with(density) { width.toPx() }
            val heightPx = with(density) { height.toPx() }
            val canvasWidthPx = with(density) { maxWidth.toPx() }
            val canvasHeightPx = with(density) { maxHeight.toPx() }
            // Dragging only stops at the physical screen edge: users may deliberately
            // park a control over the camera cutout or the system bar strip.
            val nextX = (currentX + delta.first).coerceIn(
                0f,
                (canvasWidthPx - widthPx).coerceAtLeast(0f)
            )
            val nextY = (currentY + delta.second).coerceIn(
                0f,
                (canvasHeightPx - heightPx).coerceAtLeast(0f)
            )
            return (nextX - baseXPx) to (nextY - baseYPx)
        }

        // Snapping rounds the absolute on-screen position to the grid, not the drag
        // delta, so a control always lands on a grid intersection no matter where it
        // started. The shared residual keeps slow drags accumulating instead of being
        // rounded away on every event.
        fun snapDeltaPx(controlId: String, currentX: Float, currentY: Float, delta: Pair<Float, Float>): Pair<Float, Float> =
            snapOverlayDragDelta(
                residuals = snapResiduals,
                controlId = controlId,
                currentX = currentX,
                currentY = currentY,
                delta = delta,
                stepPx = with(density) { gridStepDp.toPx() },
                enabled = snapToGrid
            )

        fun snapDelta(controlId: String, currentX: Dp, currentY: Dp, delta: Pair<Float, Float>): Pair<Float, Float> =
            snapDeltaPx(
                controlId,
                with(density) { currentX.toPx() },
                with(density) { currentY.toPx() },
                delta
            )

        fun moveButton(
            controlId: String,
            spec: OverlayCanvasButtonSpec,
            delta: Pair<Float, Float>,
            applySnap: Boolean = true
        ) {
            val current = controlLayouts[controlId] ?: OverlayControlLayout()
            onSetControlOffset(
                controlId,
                clampOffset(
                    currentOffset = current.offset,
                    delta = if (applySnap) snapDelta(controlId, spec.x, spec.y, delta) else delta,
                    baseX = spec.baseX,
                    baseY = spec.baseY,
                    width = spec.width,
                    height = spec.height
                )
            )
        }

        fun stickSurfaceMode(controlId: String): Boolean {
            return (
                controlLayouts[controlId]
                    ?: AppPreferences.defaultOverlayControlLayouts(state.stickScale)[controlId]
                    ?: OverlayControlLayout(scale = state.stickScale)
                ).surfaceOnly
        }

        fun stickPanelWidth(spec: OverlayCanvasStickSpec): Dp {
            return if (stickSurfaceMode(spec.id)) spec.size * (spec.widthScale / 100f) else spec.size
        }

        fun stickPanelX(spec: OverlayCanvasStickSpec): Dp {
            val width = stickPanelWidth(spec)
            return if (stickSurfaceMode(spec.id)) spec.x - ((width - spec.size) / 2f) else spec.x
        }

        fun stickPanelBaseX(spec: OverlayCanvasStickSpec): Dp {
            val width = stickPanelWidth(spec)
            return if (stickSurfaceMode(spec.id)) spec.baseX - ((width - spec.size) / 2f) else spec.baseX
        }

        fun moveStick(controlId: String, spec: OverlayCanvasStickSpec, delta: Pair<Float, Float>) {
            val current = controlLayouts[controlId] ?: OverlayControlLayout(scale = state.stickScale)
            onSetControlOffset(
                controlId,
                clampOffset(
                    currentOffset = current.offset,
                    delta = snapDelta(controlId, spec.x, spec.y, delta),
                    baseX = stickPanelBaseX(spec),
                    baseY = spec.baseY,
                    width = stickPanelWidth(spec),
                    height = spec.size
                )
            )
        }

        fun moveDpadCluster(controlId: String, spec: OverlayCanvasDpadClusterSpec, delta: Pair<Float, Float>) {
            val current = controlLayouts[controlId] ?: OverlayControlLayout()
            val surface = spec.surface
            val dragBase = dpadClusterDragBase(spec)
            onSetControlOffset(
                controlId,
                clampOffset(
                    currentOffset = current.offset,
                    delta = snapDelta(controlId, spec.x + surface.offset.x, spec.y + surface.offset.y, delta),
                    baseX = dragBase.first,
                    baseY = dragBase.second,
                    width = surface.width,
                    height = surface.height
                )
            )
        }

        // D-pad arrows can be moved anywhere inside the safe canvas; the block surface
        // follows them, so offsets are stored relative to the arrow's default slot.
        fun moveDpadClusterButton(
            controlId: String,
            spec: OverlayCanvasDpadClusterSpec,
            slot: DpadClusterArrowSlot,
            delta: Pair<Float, Float>
        ) {
            val current = controlLayouts[controlId] ?: OverlayControlLayout()
            val arrowSize = spec.size * OverlayDpadClusterArrowScale
            onSetControlOffset(
                controlId,
                clampOffset(
                    currentOffset = current.offset,
                    delta = snapDelta(
                        controlId,
                        spec.x + slot.default.first,
                        spec.y + slot.default.second,
                        delta
                    ),
                    baseX = spec.x + slot.default.first,
                    baseY = spec.y + slot.default.second,
                    width = arrowSize,
                    height = arrowSize
                )
            )
        }

        fun buttonGroupBounds(specs: List<OverlayCanvasButtonSpec>): PreviewGroupBounds? {
            if (specs.isEmpty()) return null
            val padding = 10.dp
            val rawLeft = specs.minOf { it.x } - padding
            val rawTop = specs.minOf { it.y } - padding
            val rawRight = specs.maxOf { it.x + it.width } + padding
            val rawBottom = specs.maxOf { it.y + it.height } + padding
            val left = rawLeft.coerceAtLeast(0.dp)
            val top = rawTop.coerceAtLeast(0.dp)
            val right = rawRight.coerceAtMost(maxWidth)
            val bottom = rawBottom.coerceAtMost(maxHeight)
            return PreviewGroupBounds(
                x = left,
                y = top,
                width = (right - left).coerceAtLeast(1.dp),
                height = (bottom - top).coerceAtLeast(1.dp)
            )
        }

        fun clampGroupDelta(specs: List<OverlayCanvasButtonSpec>, delta: Pair<Float, Float>): Pair<Float, Float> {
            if (specs.isEmpty()) return 0f to 0f
            val minX = specs.minOf { with(density) { it.x.toPx() } }
            val minY = specs.minOf { with(density) { it.y.toPx() } }
            val maxX = specs.maxOf { with(density) { (it.x + it.width).toPx() } }
            val maxY = specs.maxOf { with(density) { (it.y + it.height).toPx() } }
            val canvasWidthPx = with(density) { maxWidth.toPx() }
            val canvasHeightPx = with(density) { maxHeight.toPx() }
            val dx = delta.first.coerceIn(-minX, canvasWidthPx - maxX)
            val dy = delta.second.coerceIn(-minY, canvasHeightPx - maxY)
            return dx to dy
        }

        fun moveButtonGroup(specs: List<OverlayCanvasButtonSpec>, delta: Pair<Float, Float>) {
            if (specs.isEmpty()) return
            // Snap the whole block by its top-left corner so the members never spread apart.
            val snappedDelta = snapDelta(
                specs.first().id,
                specs.minOf { it.x },
                specs.minOf { it.y },
                delta
            )
            val clampedDelta = clampGroupDelta(specs, snappedDelta)
            specs.forEach { spec -> moveButton(spec.id, spec, clampedDelta, applySnap = false) }
        }

        fun commitButtonGroup(specs: List<OverlayCanvasButtonSpec>) {
            snapResiduals.clear()
            onCommitControlPositions(specs.map { it.id })
        }

        val visibleButtonSpecs = layout.allButtons.filter { shouldShowButton(it.id) }
        val actionGroupSpecs = visibleButtonSpecs.filter { it.id in ActionControlIds }
        val dpadGroupSpecs = visibleButtonSpecs.filter { it.id in DpadControlIds }

        // Group scaling needs the live canvas geometry, so the action is published from
        // here and the adjust panel simply invokes it with a zoom factor.
        val currentOnUpdateControlScale by rememberUpdatedState(onUpdateControlScale)
        val currentOnUpdateControlOffsets by rememberUpdatedState(onUpdateControlOffsets)
        LaunchedEffect(selectedControlId, layout, controlLayouts) {
            val groupSpecs = when (selectedControlId) {
                ControlGroupDpad -> dpadGroupSpecs
                ControlGroupActions -> actionGroupSpecs
                else -> emptyList()
            }
            if (groupSpecs.isEmpty()) {
                groupScaleAction.value = null
                return@LaunchedEffect
            }
            val canvasWidthPx = with(density) { maxWidth.toPx() }
            val canvasHeightPx = with(density) { maxHeight.toPx() }
            groupScaleAction.value = { factor ->
                val members = groupSpecs.map { spec ->
                    val control = controlLayouts[spec.id] ?: OverlayControlLayout()
                    OverlayGroupScaleMember(
                        controlId = spec.id,
                        baseX = with(density) { spec.baseX.toPx() },
                        baseY = with(density) { spec.baseY.toPx() },
                        offsetX = control.offset.first,
                        offsetY = control.offset.second,
                        scale = control.scale,
                        width = with(density) { spec.width.toPx() },
                        height = with(density) { spec.height.toPx() }
                    )
                }
                val results = scaleOverlayControlGroup(
                    members = members,
                    factor = factor,
                    minScale = AppPreferences.OVERLAY_CONTROL_SCALE_MIN,
                    maxScale = AppPreferences.OVERLAY_CONTROL_SCALE_MAX,
                    canvasWidth = canvasWidthPx,
                    canvasHeight = canvasHeightPx
                )
                results.forEach { result ->
                    currentOnUpdateControlScale(result.controlId, result.scale)
                }
                currentOnUpdateControlOffsets(
                    results.associate { it.controlId to it.offset }
                )
            }
        }

        buttonGroupBounds(dpadGroupSpecs)?.let { bounds ->
            PreviewCanvasButtonGroup(
                id = ControlGroupDpad,
                bounds = bounds,
                selected = selectedControlId == ControlGroupDpad,
                onSelectControl = selectControl,
                onMoveGroupBy = { delta -> moveButtonGroup(dpadGroupSpecs, delta) },
                onCommitGroupPosition = { commitButtonGroup(dpadGroupSpecs) }
            )
        }

        buttonGroupBounds(actionGroupSpecs)?.let { bounds ->
            PreviewCanvasButtonGroup(
                id = ControlGroupActions,
                bounds = bounds,
                selected = selectedControlId == ControlGroupActions,
                onSelectControl = selectControl,
                onMoveGroupBy = { delta -> moveButtonGroup(actionGroupSpecs, delta) },
                onCommitGroupPosition = { commitButtonGroup(actionGroupSpecs) }
            )
        }

        visibleButtonSpecs.forEach { spec ->
            val baseZIndex = when (spec.id) {
                "select", "left_input_toggle", "pressure", "start", "l3", "r3" -> 3f
                else -> 1f
            }
            PreviewCanvasButton(
                spec = spec,
                visualStyle = state.touchControlVisualStyle,
                pressEffect = state.touchControlPressEffect,
                selected = selectedControlId == spec.id,
                onSelectControl = selectControl,
                onMoveControlBy = { id, delta -> moveButton(id, spec, delta) },
                onCommitControlPosition = commitControl,
                baseZIndex = baseZIndex
            )
        }

        layout.dpadCluster?.let { spec ->
            PreviewCanvasDpadCluster(
                spec = spec,
                visualStyle = state.touchControlVisualStyle,
                pressEffect = state.touchControlPressEffect,
                selected = selectedControlId == spec.id,
                onSelectControl = selectControl,
                onMoveControlBy = { id, delta -> moveDpadCluster(id, spec, delta) },
                onCommitControlPosition = commitControl,
                showDirections = !showIndependentDpad,
                baseZIndex = if (showIndependentDpad) 0.5f else 1.5f,
                selectedZBoost = if (showIndependentDpad) 0.5f else 10f
            )

            // Individual D-pad arrows stay draggable even outside the base square: the
            // block surface expands around them so nothing becomes unreachable.
            if (showIndependentDpad) {
                dpadClusterArrowSlots(spec.size).forEach { slot ->
                    val arrowSpec = layout.button(slot.controlId) ?: return@forEach
                    val offset = spec.directionOffsets[slot.direction] ?: DpOffset.Zero
                    PreviewCanvasButton(
                        spec = arrowSpec.copy(
                            width = spec.size * OverlayDpadClusterArrowScale,
                            height = spec.size * OverlayDpadClusterArrowScale,
                            shape = neonShape(8.dp),
                            baseX = spec.x + slot.default.first,
                            baseY = spec.y + slot.default.second,
                            x = spec.x + slot.default.first + offset.x,
                            y = spec.y + slot.default.second + offset.y,
                            opacity = spec.opacity,
                            visible = true
                        ),
                        visualStyle = state.touchControlVisualStyle,
                        pressEffect = state.touchControlPressEffect,
                        selected = selectedControlId == slot.controlId,
                        onSelectControl = selectControl,
                        onMoveControlBy = { movedId, delta ->
                            moveDpadClusterButton(movedId, spec, slot, delta)
                        },
                        onCommitControlPosition = commitControl,
                        baseZIndex = 5f
                    )
                }
            }
        }

        // The stick-toggle D-pad represents the switched stick. It is edited as that
        // stick, so a single position is stored no matter which face is active.
        val toggleDpadSpec = layout.toggleDpad?.takeIf { it.visible }
        val replacedStickId = toggleDpadSpec?.replacesStickId
        toggleDpadSpec?.let { spec ->
            val targetStickSpec = replacedStickId?.let(layout::stick)
            PreviewCanvasDpadCluster(
                spec = spec,
                visualStyle = state.touchControlVisualStyle,
                pressEffect = state.touchControlPressEffect,
                selected = selectedControlId == (replacedStickId ?: spec.id),
                // The toggle D-pad is the stick's other face: selecting or moving it
                // always edits the shared stick entry.
                onSelectControl = { id -> selectControl(replacedStickId ?: id) },
                onMoveControlBy = { _, delta ->
                    targetStickSpec?.let { stick -> moveStick(stick.id, stick, delta) }
                },
                onCommitControlPosition = commitControl,
                baseZIndex = 2.5f,
                selectedZBoost = 10f
            )
        }

        // Hidden controls stay on the canvas (dimmed) so they can be re-enabled; while
        // hidden they sit below active controls so they never steal their touches.
        layout.leftStick
            ?.takeIf { it.id != replacedStickId }
            ?.let { spec ->
            PreviewCanvasStick(
                spec = spec,
                visualStyle = state.touchControlVisualStyle,
                pressEffect = state.touchControlPressEffect,
                selected = selectedControlId == spec.id,
                surfaceOnly = stickSurfaceMode(spec.id),
                panelWidth = stickPanelWidth(spec),
                panelX = stickPanelX(spec),
                baseZIndex = if (spec.visible) 2f else 0.5f,
                onSelectControl = selectControl,
                onMoveControlBy = { id, delta -> moveStick(id, spec, delta) },
                onCommitControlPosition = commitControl
            )
        }

        layout.rightStick
            ?.takeIf { it.id != replacedStickId }
            ?.let { spec ->
            PreviewCanvasStick(
                spec = spec,
                visualStyle = state.touchControlVisualStyle,
                pressEffect = state.touchControlPressEffect,
                selected = selectedControlId == spec.id,
                surfaceOnly = stickSurfaceMode(spec.id),
                panelWidth = stickPanelWidth(spec),
                panelX = stickPanelX(spec),
                baseZIndex = if (spec.visible) 2f else 0.5f,
                onSelectControl = selectControl,
                onMoveControlBy = { id, delta -> moveStick(id, spec, delta) },
                onCommitControlPosition = commitControl
            )
        }

        val canvasWidthPx = with(density) { maxWidth.toPx() }
        val canvasHeightPx = with(density) { maxHeight.toPx() }
        val safeLeftPx = with(density) { safeLeftInset.toPx() }
        val safeRightPx = with(density) { safeRightInset.toPx() }
        val safeTopPx = with(density) { safeTop.toPx() }
        val safeBottomPx = with(density) { safeBottom.toPx() }

        customControls.forEach { control ->
            val widthPx = with(density) { control.widthDp.dp.toPx() }
            val heightPx = with(density) { control.heightDp.dp.toPx() }
            val travelX = (canvasWidthPx - safeLeftPx - safeRightPx - widthPx).coerceAtLeast(1f)
            val travelY = (canvasHeightPx - safeTopPx - safeBottomPx - heightPx).coerceAtLeast(1f)
            val positionRangeX = normalizedPositionRange(safeLeftPx, safeRightPx, travelX)
            val positionRangeY = normalizedPositionRange(safeTopPx, safeBottomPx, travelY)
            val selectionId = customControlSelectionId(control.id)
            val selected = selectedControlId == selectionId
            DraggableControl(
                id = selectionId,
                selected = selected,
                onSelectControl = selectControl,
                onMoveControlBy = { _, delta ->
                    val snapped = snapDeltaPx(
                        customControlSelectionId(control.id),
                        safeLeftPx + travelX * control.positionX,
                        safeTopPx + travelY * control.positionY,
                        delta
                    )
                    onSetCustomControlPosition(
                        control.id,
                        (control.positionX + snapped.first / travelX)
                            .coerceIn(positionRangeX.min, positionRangeX.max),
                        (control.positionY + snapped.second / travelY)
                            .coerceIn(positionRangeY.min, positionRangeY.max)
                    )
                },
                onCommitControlPosition = { commitCustomControl(control.id) },
                baseZIndex = 4f,
                modifier = Modifier.offset {
                    IntOffset(
                        (safeLeftPx + travelX * control.positionX).roundToInt(),
                        (safeTopPx + travelY * control.positionY).roundToInt()
                    )
                }
            ) {
                val vectorDrawable = control.takeIf { it.usesVectorStyle }
                    ?.let { actionDrawableRes(it.actionId) }
                if (vectorDrawable != null) {
                    VectorOverlayButton(
                        drawableRes = vectorDrawable,
                        width = control.widthDp.dp,
                        height = control.heightDp.dp,
                        shape = control.composeShape(),
                        alpha = if (control.enabled) control.opacity / 100f else 0.38f,
                        selected = selected,
                        visualStyle = state.touchControlVisualStyle,
                        pressEffect = state.touchControlPressEffect,
                        modifier = Modifier.testTag("controls_editor_custom_${control.id}")
                    )
                } else {
                    CustomControlVisual(
                        control = control,
                        pressed = selected,
                        selected = selected,
                        modifier = Modifier
                            .size(control.widthDp.dp, control.heightDp.dp)
                            .graphicsLayer(alpha = if (control.enabled) 1f else 0.38f)
                            .testTag("controls_editor_custom_${control.id}")
                    )
                }
            }
        }

        LaunchedEffect(layout, controlLayouts, customControls, selectedControlId) {
            val selection = selectedControlId
            val geometry = when {
                selection == null -> null
                else -> {
                    val customId = selection.toCustomControlIdOrNull()
                    if (customId != null) {
                        customControls.firstOrNull { it.id == customId }?.let { control ->
                            EditorControlGeometry(
                                positionX = control.positionX,
                                positionY = control.positionY,
                                widthDp = control.widthDp,
                                heightDp = control.heightDp
                            )
                        }
                    } else {
                        layout.button(selection)?.let { spec ->
                            val cluster = layout.dpadCluster?.takeIf { showIndependentDpad }
                            val clusterSlot = if (cluster != null) {
                                dpadClusterArrowSlots(cluster.size)
                                    .firstOrNull { it.controlId == selection }
                            } else {
                                null
                            }
                            val visualX: Dp
                            val visualY: Dp
                            val visualWidth: Dp
                            val visualHeight: Dp
                            if (cluster != null && clusterSlot != null) {
                                val offset = cluster.directionOffsets[clusterSlot.direction]
                                    ?: DpOffset.Zero
                                visualX = cluster.x + clusterSlot.default.first + offset.x
                                visualY = cluster.y + clusterSlot.default.second + offset.y
                                visualWidth = cluster.size * OverlayDpadClusterArrowScale
                                visualHeight = visualWidth
                            } else {
                                visualX = spec.x
                                visualY = spec.y
                                visualWidth = spec.width
                                visualHeight = spec.height
                            }
                            val widthPx = with(density) { visualWidth.toPx() }
                            val heightPx = with(density) { visualHeight.toPx() }
                            val travelX = (canvasWidthPx - safeLeftPx - safeRightPx - widthPx)
                                .coerceAtLeast(1f)
                            val travelY = (canvasHeightPx - safeTopPx - safeBottomPx - heightPx)
                                .coerceAtLeast(1f)
                            val positionRangeX = normalizedPositionRange(
                                safeLeftPx,
                                safeRightPx,
                                travelX
                            )
                            val positionRangeY = normalizedPositionRange(
                                safeTopPx,
                                safeBottomPx,
                                travelY
                            )
                            EditorControlGeometry(
                                positionX = (
                                    (with(density) { visualX.toPx() } - safeLeftPx) / travelX
                                    ).coerceIn(positionRangeX.min, positionRangeX.max),
                                positionY = (
                                    (with(density) { visualY.toPx() } - safeTopPx) / travelY
                                    ).coerceIn(positionRangeY.min, positionRangeY.max),
                                widthDp = visualWidth.value.roundToInt()
                                    .coerceIn(CustomTouchControl.MIN_SIZE_DP, CustomTouchControl.MAX_SIZE_DP),
                                heightDp = visualHeight.value.roundToInt()
                                    .coerceIn(CustomTouchControl.MIN_SIZE_DP, CustomTouchControl.MAX_SIZE_DP)
                            )
                        }
                    }
                }
            }
            onSelectedGeometryChange(geometry)
        }
    }
}

@Composable
private fun PreviewCanvasDpadCluster(
    spec: OverlayCanvasDpadClusterSpec,
    visualStyle: com.sbro.emucorex.data.TouchControlVisualStyle,
    pressEffect: com.sbro.emucorex.data.TouchControlPressEffect,
    selected: Boolean,
    onSelectControl: (String) -> Unit,
    onMoveControlBy: (String, Pair<Float, Float>) -> Unit,
    onCommitControlPosition: (String) -> Unit,
    showDirections: Boolean = true,
    baseZIndex: Float = 1.5f,
    selectedZBoost: Float = 10f
) {
    val surface = spec.surface
    DraggableControl(
        id = spec.id,
        selected = selected,
        onSelectControl = onSelectControl,
        onMoveControlBy = onMoveControlBy,
        onCommitControlPosition = onCommitControlPosition,
        modifier = Modifier.offset {
            IntOffset(
                (spec.x + surface.offset.x).roundToPx(),
                (spec.y + surface.offset.y).roundToPx()
            )
        },
        baseZIndex = baseZIndex,
        selectedZBoost = selectedZBoost
    ) {
        VectorDpadCluster(
            size = spec.size,
            alpha = if (spec.visible) spec.opacity / 100f else 0.38f,
            selected = selected,
            interactive = false,
            visualStyle = visualStyle,
            pressEffect = pressEffect,
            directionOffsets = spec.directionOffsets,
            surface = surface,
            showDirections = showDirections,
            previewOutline = true
        )
    }
}

@Composable
private fun DraggableControl(
    id: String,
    selected: Boolean,
    onSelectControl: (String) -> Unit,
    onMoveControlBy: (String, Pair<Float, Float>) -> Unit,
    onCommitControlPosition: (String) -> Unit,
    modifier: Modifier = Modifier,
    baseZIndex: Float = 0f,
    selectedZBoost: Float = 10f,
    content: @Composable () -> Unit
) {
    val interactionSource = remember { MutableInteractionSource() }
    val currentOnSelectControl by rememberUpdatedState(onSelectControl)
    val currentOnMoveControlBy by rememberUpdatedState(onMoveControlBy)
    val currentOnCommitControlPosition by rememberUpdatedState(onCommitControlPosition)
    Box(
        modifier = modifier
            .zIndex(baseZIndex + if (selected) selectedZBoost else 0f)
            .focusSilhouette()
            .clickable(
                interactionSource = interactionSource,
                indication = null
            ) {
                currentOnSelectControl(id)
            }
            .pointerInput(id) {
                detectDragGestures(
                    onDragStart = { currentOnSelectControl(id) },
                    onDragEnd = { currentOnCommitControlPosition(id) },
                    onDragCancel = { currentOnCommitControlPosition(id) }
                ) { change, dragAmount ->
                    change.consume()
                    currentOnSelectControl(id)
                    currentOnMoveControlBy(id, dragAmount.x to dragAmount.y)
                }
            }
    ) {
        content()
    }
}

@Composable
private fun PreviewCanvasButton(
    spec: OverlayCanvasButtonSpec,
    visualStyle: com.sbro.emucorex.data.TouchControlVisualStyle,
    pressEffect: com.sbro.emucorex.data.TouchControlPressEffect,
    selected: Boolean,
    onSelectControl: (String) -> Unit,
    onMoveControlBy: (String, Pair<Float, Float>) -> Unit,
    onCommitControlPosition: (String) -> Unit,
    baseZIndex: Float = 0f
) {
    DraggableControl(
        id = spec.id,
        selected = selected,
        onSelectControl = onSelectControl,
        onMoveControlBy = onMoveControlBy,
        onCommitControlPosition = onCommitControlPosition,
        baseZIndex = baseZIndex,
        modifier = Modifier.offset {
            IntOffset(
                spec.x.roundToPx(),
                spec.y.roundToPx()
            )
        }
    ) {
        VectorOverlayButton(
            drawableRes = spec.drawableRes,
            width = spec.width,
            height = spec.height,
            shape = spec.shape,
            alpha = if (spec.visible) spec.opacity / 100f else 0.38f,
            selected = selected,
            visualStyle = visualStyle,
            pressEffect = pressEffect
        )
    }
}

@Composable
private fun PreviewCanvasButtonGroup(
    id: String,
    bounds: PreviewGroupBounds,
    selected: Boolean,
    onSelectControl: (String) -> Unit,
    onMoveGroupBy: (Pair<Float, Float>) -> Unit,
    onCommitGroupPosition: () -> Unit
) {
    val shape = neonShape(22.dp)
    DraggableControl(
        id = id,
        selected = selected,
        onSelectControl = onSelectControl,
        onMoveControlBy = { _, delta -> onMoveGroupBy(delta) },
        onCommitControlPosition = { onCommitGroupPosition() },
        modifier = Modifier.offset {
            IntOffset(
                bounds.x.roundToPx(),
                bounds.y.roundToPx()
            )
        },
        baseZIndex = 0.2f,
        selectedZBoost = 0.4f
    ) {
        Box(
            modifier = Modifier
                .size(width = bounds.width, height = bounds.height)
                .clip(shape)
                .background(
                    if (selected) {
                        Color(0xFF7CC8FF).copy(alpha = 0.11f)
                    } else {
                        Color.White.copy(alpha = 0.04f)
                    }
                )
                .border(
                    width = 1.dp,
                    color = if (selected) {
                        Color(0xFF7CC8FF).copy(alpha = 0.72f)
                    } else {
                        Color.White.copy(alpha = 0.20f)
                    },
                    shape = shape
                )
        )
    }
}

@Composable
private fun PreviewCanvasStick(
    spec: OverlayCanvasStickSpec,
    visualStyle: com.sbro.emucorex.data.TouchControlVisualStyle,
    pressEffect: com.sbro.emucorex.data.TouchControlPressEffect,
    selected: Boolean,
    surfaceOnly: Boolean = false,
    panelWidth: Dp = spec.size,
    panelX: Dp = spec.x,
    baseZIndex: Float = 2f,
    onSelectControl: (String) -> Unit,
    onMoveControlBy: (String, Pair<Float, Float>) -> Unit,
    onCommitControlPosition: (String) -> Unit
) {
    DraggableControl(
        id = spec.id,
        selected = selected,
        onSelectControl = onSelectControl,
        onMoveControlBy = onMoveControlBy,
        onCommitControlPosition = onCommitControlPosition,
        modifier = Modifier.offset {
            IntOffset(
                panelX.roundToPx(),
                spec.y.roundToPx()
            )
        },
        baseZIndex = baseZIndex
    ) {
        VectorAnalogStick(
            analogSize = spec.size,
            analogWidth = panelWidth,
            analogHeight = spec.size,
            alpha = if (spec.visible) spec.opacity / 100f else 0.38f,
            selected = selected,
            surfaceOnly = surfaceOnly,
            interactive = false,
            visualStyle = visualStyle,
            pressEffect = pressEffect
        )
    }
}
