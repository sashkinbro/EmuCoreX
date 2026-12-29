// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import androidx.compose.animation.AnimatedVisibilityScope
import androidx.compose.animation.EnterExitState
import androidx.compose.animation.EnterTransition
import androidx.compose.animation.ExitTransition
import androidx.compose.animation.core.FastOutLinearInEasing
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.FiniteAnimationSpec
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.LinearOutSlowInEasing
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.slideOutVertically
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.LayoutDirection
import com.sbro.emucorex.core.AnimationSpeeds
import com.sbro.emucorex.core.AppMotion
import com.sbro.emucorex.core.MotionKind
import com.sbro.emucorex.data.GameMenuMotionPart
import com.sbro.emucorex.data.GameMenuMotionSpec
import kotlin.math.roundToInt

/** The menu sits at the end edge: the right one, or the left one in a right-to-left language. */
@Composable
internal fun gameMenuSideIsRight(): Boolean = LocalLayoutDirection.current == LayoutDirection.Ltr

/**
 * Turns a [GameMenuMotionSpec] into Compose transitions. [sideIsRight] says which screen edge the menu
 * sits at, so "side" slides from that edge and "opposite" from the other one.
 */
internal fun GameMenuMotionSpec.enterTransition(sideIsRight: Boolean = true, includeFade: Boolean = true): EnterTransition {
    val part = enter.atPresentSpeed()
    if (part.durationMs <= 0) return EnterTransition.None
    var transition = EnterTransition.None
    when (part.from) {
        GameMenuMotionPart.FROM_SIDE, GameMenuMotionPart.FROM_OPPOSITE -> {
            val sign = horizontalSign(part.from, sideIsRight)
            transition += slideInHorizontally(part.spec()) { width -> (sign * width * part.distance).roundToInt() }
        }
        GameMenuMotionPart.FROM_TOP -> transition += slideInVertically(part.spec()) { height -> -(height * part.distance).roundToInt() }
        GameMenuMotionPart.FROM_BOTTOM -> transition += slideInVertically(part.spec()) { height -> (height * part.distance).roundToInt() }
    }
    if (part.scale != 1f) transition += scaleIn(part.spec(), initialScale = part.scale)
    if (part.fade && includeFade) transition += fadeIn(tween(part.fadeDurationMs()))
    return transition
}

internal fun GameMenuMotionSpec.exitTransition(sideIsRight: Boolean = true, includeFade: Boolean = true): ExitTransition {
    val part = exit.atPresentSpeed()
    if (part.durationMs <= 0) return ExitTransition.None
    var transition = ExitTransition.None
    when (part.from) {
        GameMenuMotionPart.FROM_SIDE, GameMenuMotionPart.FROM_OPPOSITE -> {
            val sign = horizontalSign(part.from, sideIsRight)
            transition += slideOutHorizontally(part.spec()) { width -> (sign * width * part.distance).roundToInt() }
        }
        GameMenuMotionPart.FROM_TOP -> transition += slideOutVertically(part.spec()) { height -> -(height * part.distance).roundToInt() }
        GameMenuMotionPart.FROM_BOTTOM -> transition += slideOutVertically(part.spec()) { height -> (height * part.distance).roundToInt() }
    }
    if (part.scale != 1f) transition += scaleOut(part.spec(), targetScale = part.scale)
    if (part.fade && includeFade) transition += fadeOut(tween(part.fadeDurationMs()))
    return transition
}

/**
 * The fade of [GameMenuMotionSpec], for transitions built with `includeFade = false` (plan D2).
 *
 * `fadeIn`/`fadeOut` give the whole animated content a layer with group alpha, which renders the
 * full-screen menu into an offscreen buffer on every frame of the animation, over a running game.
 * This fade uses the same timing but modulates each drawing's alpha instead: no offscreen buffer.
 * The only difference is where the menu's own translucent pieces overlap, during ~120 ms.
 */
@Composable
internal fun AnimatedVisibilityScope.gameMenuFade(spec: GameMenuMotionSpec): Modifier {
    val alpha = transition.animateFloat(
        transitionSpec = {
            val part = (if (targetState == EnterExitState.Visible) spec.enter else spec.exit).atPresentSpeed()
            if (part.fade && part.durationMs > 0) tween(part.fadeDurationMs()) else snap()
        },
        label = "gameMenuFade"
    ) { state ->
        when (state) {
            EnterExitState.Visible -> 1f
            EnterExitState.PreEnter -> if (spec.enter.fade && spec.enter.durationMs > 0) 0f else 1f
            EnterExitState.PostExit -> if (spec.exit.fade && spec.exit.durationMs > 0) 0f else 1f
        }
    }
    return Modifier.graphicsLayer {
        this.alpha = alpha.value
        compositingStrategy = CompositingStrategy.ModulateAlpha
    }
}

private fun horizontalSign(from: String, sideIsRight: Boolean): Int {
    val fromRight = (from == GameMenuMotionPart.FROM_SIDE) == sideIsRight
    return if (fromRight) 1 else -1
}

/** The part of [MotionKind.GAME_MENU]; the speed of all animations is added by Compose. */
private fun GameMenuMotionPart.atPresentSpeed(): GameMenuMotionPart =
    if (AppMotion.speeds.gameMenu == AnimationSpeeds.NORMAL) this
    else copy(durationMs = AppMotion.millis(MotionKind.GAME_MENU, durationMs))

/** The fade runs a little shorter than the movement, as the original slide did (170 ms slide, 120 ms fade). */
private fun GameMenuMotionPart.fadeDurationMs(): Int =
    if (easing == GameMenuMotionPart.EASING_SPRING) (durationMs * 0.5f).roundToInt().coerceAtLeast(60)
    else (durationMs * 0.72f).roundToInt().coerceAtLeast(1)

private fun <T> GameMenuMotionPart.spec(): FiniteAnimationSpec<T> = when (easing) {
    GameMenuMotionPart.EASING_SPRING -> spring(
        dampingRatio = (1f - bounce).coerceIn(0.2f, 1f),
        // A longer duration means a softer spring; 320 ms maps to roughly Compose's medium-low stiffness.
        stiffness = (Spring.StiffnessMediumLow * (320f / durationMs.coerceAtLeast(80)).let { it * it }).coerceIn(50f, 10_000f)
    )
    GameMenuMotionPart.EASING_DECELERATE -> tween(durationMs, easing = LinearOutSlowInEasing)
    GameMenuMotionPart.EASING_ACCELERATE -> tween(durationMs, easing = FastOutLinearInEasing)
    GameMenuMotionPart.EASING_LINEAR -> tween(durationMs, easing = LinearEasing)
    else -> tween(durationMs, easing = FastOutSlowInEasing)
}
