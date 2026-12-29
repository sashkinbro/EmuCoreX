// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusEventModifierNode
import androidx.compose.ui.focus.FocusState
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.onFocusEvent
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.geometry.toRect
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.Paint
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.addOutline
import androidx.compose.ui.graphics.compositeOver
import androidx.compose.ui.graphics.drawscope.ContentDrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.isSpecified
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.withSaveLayer
import androidx.compose.ui.node.DrawModifierNode
import androidx.compose.ui.node.ModifierNodeElement
import androidx.compose.ui.node.invalidateDraw
import androidx.compose.ui.platform.InspectorInfo
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.KeyboardMouseManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.launch
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin

/*
 * How the gamepad, keyboard or TV remote focus looks: the control's own frame lights up, on the
 * control's own shape. The shared controls (ui/theme/style) do it through [ControlFocus], which
 * swaps the border the control draws anyway; anything else takes [focusFrame].
 */

/** Set where something else shows the focus for a control: true draws its frame, false hides it, null leaves it to the control. */
internal val LocalFocusFrameShown = compositionLocalOf<Boolean?> { null }

/** Whether a control has the focus. Costs nothing until the focus comes. */
@Stable
internal class ControlFocus {
    private var focused by mutableStateOf(false)

    /** Goes on the control, outside whatever takes the focus. */
    val watch: Modifier = Modifier.onFocusEvent { focused = it.isFocused }

    /**
     * The border to give the control: [own], or the focus frame. [container] and [content] are the
     * control's colors; [covered] is how much of the border the theme's style paints over.
     */
    @Composable
    fun border(own: BorderStroke?, container: Color, content: Color, covered: Dp = 0.dp): BorderStroke? {
        if (!(LocalFocusFrameShown.current ?: focused) || !isFocusShown()) return own
        return BorderStroke(focusFrameWidth() + covered, focusFrameColor(container, content, own))
    }
}

/** The hairline around a card that has no other border. */
@Composable
internal fun cardOutline(): BorderStroke =
    BorderStroke(1.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.05f))

@Composable
internal fun rememberControlFocus(): ControlFocus = remember { ControlFocus() }

/** With touch alone nothing moves the focus on purpose, so it is not shown. */
@Composable
private fun isFocusShown(): Boolean {
    if (LocalTvUiEnvironment.current.enabled) return true
    val gamepads by GamepadManager.connectedGamepadCountState.collectAsState()
    val other by KeyboardMouseManager.connection.collectAsState()
    return gamepads > 0 || other.keyboardConnected
}

@Composable
private fun focusFrameWidth(): Dp = if (LocalTvUiEnvironment.current.enabled) 3.dp else 2.dp

/**
 * The accent color, or the control's text color on a control that is itself accent-colored. A
 * selected card already has an accent outline, so there the frame takes the page's text color.
 */
@Composable
private fun focusFrameColor(container: Color, content: Color, own: BorderStroke?): Color {
    val scheme = MaterialTheme.colorScheme
    if (own.isAccent(scheme.primary)) return scheme.onSurface
    if (!container.isSpecified || !content.isSpecified) return scheme.primary
    val behind = container.compositeOver(scheme.surface)
    return if (contrastRatio(scheme.primary, behind) >= MIN_FRAME_CONTRAST) scheme.primary else content
}

private fun BorderStroke?.isAccent(accent: Color): Boolean {
    val color = (this?.brush as? SolidColor)?.value ?: return false
    return color.alpha >= STRONG_OUTLINE && color.copy(alpha = 1f) == accent.copy(alpha = 1f)
}

private const val STRONG_OUTLINE = 0.6f
private const val MIN_FRAME_CONTRAST = 1.8f

internal fun contrastRatio(a: Color, b: Color): Float {
    val la = a.copy(alpha = 1f).luminance()
    val lb = b.copy(alpha = 1f).luminance()
    return (maxOf(la, lb) + 0.05f) / (minOf(la, lb) + 0.05f)
}

/**
 * The focus frame for a control that has no border of its own to light up. [shape] is the
 * control's shape; [visibleSize] is its size where that is less than its touch area. [outlined] is
 * for a control that has the accent color already, as the outline of a selected card or as its fill.
 */
@Composable
fun Modifier.focusFrame(shape: Shape, visibleSize: DpSize = DpSize.Unspecified, outlined: Boolean = false): Modifier = then(
    FocusFrameElement(
        shape = shape,
        visibleSize = visibleSize,
        color = if (outlined) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.primary,
        width = focusFrameWidth(),
        always = LocalTvUiEnvironment.current.enabled
    )
)

/**
 * The focus frame for a picture with a see-through background (a 3D game box): it runs along the
 * edge of what the picture shows.
 */
@Composable
fun Modifier.focusSilhouette(): Modifier = focusShapeless(focusFrameWidth())

/**
 * A tap on the dimmed area around a dialog or a menu. Nothing is drawn there, so the gamepad must
 * not stop at it; the back button does the same.
 */
fun Modifier.clickableBackdrop(onClick: () -> Unit): Modifier = this
    .focusProperties { canFocus = false }
    .clickable(interactionSource = null, indication = null, onClick = onClick)

/** The focus on a control that is only text: a frame would be a box around nothing, so the text lights up. */
@Composable
fun Modifier.focusText(): Modifier = focusShapeless(0.dp)

@Composable
private fun Modifier.focusShapeless(width: Dp): Modifier = then(
    FocusFrameElement(
        shape = null,
        visibleSize = DpSize.Unspecified,
        color = MaterialTheme.colorScheme.primary,
        width = width,
        always = LocalTvUiEnvironment.current.enabled
    )
)

private data class FocusFrameElement(
    /** Null to follow the content's own edge. */
    val shape: Shape?,
    val visibleSize: DpSize,
    val color: Color,
    val width: Dp,
    val always: Boolean
) : ModifierNodeElement<FocusFrameNode>() {
    override fun create() = FocusFrameNode(this)

    override fun update(node: FocusFrameNode) = node.update(this)

    override fun InspectorInfo.inspectableProperties() {
        name = "focusFrame"
    }
}

private class FocusFrameNode(private var look: FocusFrameElement) : Modifier.Node(), FocusEventModifierNode, DrawModifierNode {
    private var focused = false
    private var shown = false
    private var watching: Job? = null

    fun update(new: FocusFrameElement) {
        val alwaysChanged = new.always != look.always
        look = new
        if (alwaysChanged && focused) watch()
        invalidateDraw()
    }

    override fun onFocusEvent(focusState: FocusState) {
        if (focusState.isFocused == focused) return
        focused = focusState.isFocused
        if (focused) {
            watch()
        } else {
            watching?.cancel()
            show(false)
        }
    }

    override fun onDetach() {
        focused = false
        shown = false
    }

    private fun watch() {
        watching?.cancel()
        if (look.always) return show(true)
        watching = coroutineScope.launch {
            combine(GamepadManager.connectedGamepadCountState, KeyboardMouseManager.connection) { gamepads, other ->
                gamepads > 0 || other.keyboardConnected
            }.distinctUntilChanged().collect { show(it) }
        }
    }

    private fun show(show: Boolean) {
        if (show == shown) return
        shown = show
        if (isAttached) invalidateDraw()
    }

    override fun ContentDrawScope.draw() {
        val shape = look.shape
        if (shown && shape == null) {
            drawInColor()
            if (look.width > 0.dp) drawContent()
            return
        }
        drawContent()
        if (!shown || shape == null) return
        val area = if (look.visibleSize == DpSize.Unspecified) size else {
            Size(minOf(size.width, look.visibleSize.width.toPx()), minOf(size.height, look.visibleSize.height.toPx()))
        }
        val path = Path().apply { addOutline(shape.createOutline(area, layoutDirection, this@draw)) }
        translate((size.width - area.width) / 2, (size.height - area.height) / 2) {
            // Twice the width with the outer half cut off: the frame lies inside the shape.
            clipPath(path) {
                drawPath(path, look.color.copy(alpha = TINT))
                drawPath(path, look.color, style = Stroke(2 * look.width.toPx()))
            }
        }
    }

    /** The content in the focus color, spread by the frame's width so its edge shows around it. */
    private fun ContentDrawScope.drawInColor() {
        val width = look.width.toPx()
        val paint = Paint().apply { colorFilter = ColorFilter.tint(look.color, BlendMode.SrcIn) }
        drawContext.canvas.withSaveLayer(size.toRect().inflate(width + 1f), paint) {
            for (step in 0 until if (width == 0f) 1 else SILHOUETTE_STEPS) {
                val angle = 2 * PI * step / SILHOUETTE_STEPS
                translate((width * cos(angle)).toFloat(), (width * sin(angle)).toFloat()) { this@drawInColor.drawContent() }
            }
        }
    }

    private companion object {
        const val TINT = 0.08f
        const val SILHOUETTE_STEPS = 12
    }
}
