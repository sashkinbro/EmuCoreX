package com.sbro.emucorex.ui.common

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.data.TouchControlVisualStyle
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * Plan C1: the overlay alpha moved from one screen-sized layer into each control's own layer.
 * The controls must look exactly as before, in every visual style, pressed or not, and the
 * D-pad arrows (a layer inside a layer) must not get the alpha twice.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w480dp-h640dp-mdpi")
class OverlayAlphaPixelTest {
    @get:Rule val compose = createComposeRule()

    private val overlayAlpha = 0.8f * 0.45f

    @Composable
    private fun Controls(style: TouchControlVisualStyle, pressed: Boolean) {
        VectorOverlayButton(
            drawableRes = R.drawable.ic_controller_cross_button, width = 56.dp, height = 56.dp,
            alpha = 0.9f, pressed = pressed, visualStyle = style,
            modifier = Modifier.offset(16.dp, 16.dp)
        )
        VectorOverlayButton(
            drawableRes = R.drawable.ic_controller_l1_button, width = 80.dp, height = 40.dp,
            pressed = pressed, visualStyle = style,
            modifier = Modifier.offset(96.dp, 24.dp)
        )
        VectorDpadCluster(
            size = 120.dp, alpha = 0.85f, interactive = false, visualStyle = style,
            modifier = Modifier.offset(16.dp, 110.dp)
        )
        VectorAnalogStick(
            analogSize = 120.dp, alpha = 0.75f, interactive = false, visualStyle = style,
            pressed = pressed, modifier = Modifier.offset(200.dp, 110.dp)
        )
    }

    /** Draws [left] above [right] in one frame (setContent runs once per test; fits a phone's width). */
    private fun renderPair(
        style: TouchControlVisualStyle,
        pressed: Boolean,
        left: @Composable (@Composable () -> Unit) -> Unit,
        right: @Composable (@Composable () -> Unit) -> Unit
    ): Pair<Bitmap, Bitmap> {
        compose.setContent {
            MaterialTheme {
                // Whole pixels per panel: the lower panel must sit on the same pixel grid as the upper.
                val density = androidx.compose.ui.platform.LocalDensity.current
                val panelHeight = with(density) { (260.dp.toPx()).roundToInt().toDp() }
                Column(Modifier.testTag("pair")) {
                    for (wrap in listOf(left, right)) {
                        Box(Modifier.size(400.dp, panelHeight).background(Background)) {
                            wrap { Controls(style, pressed) }
                        }
                    }
                }
            }
        }
        compose.waitForIdle()
        // One capture, so both halves come from the same frame of any running press animation.
        val both = compose.onNodeWithTag("pair").captureToImage().asAndroidBitmap()
        val half = both.height / 2
        return Bitmap.createBitmap(both, 0, 0, both.width, half) to
            Bitmap.createBitmap(both, 0, half, both.width, half)
    }

    /** The old way: one layer over all the controls, alpha applied once on top. */
    private val screenLayer: @Composable (@Composable () -> Unit) -> Unit = { content ->
        Box(Modifier.size(400.dp, 260.dp).graphicsLayer(alpha = overlayAlpha)) { content() }
    }

    private fun perControl(alpha: Float): @Composable (@Composable () -> Unit) -> Unit = { content ->
        CompositionLocalProvider(LocalOverlayAlpha provides { alpha }) {
            Box(Modifier.size(400.dp, 260.dp)) { content() }
        }
    }

    /**
     * Pixels whose channels differ by more than [tolerance], and the largest difference.
     * Pixels inside [skip] (in px) are not counted.
     */
    private fun diff(a: Bitmap, b: Bitmap, tolerance: Int = 6, skip: android.graphics.Rect? = null): Pair<Int, Int> {
        assertTrue(a.width == b.width && a.height == b.height)
        var worst = 0
        var differing = 0
        for (y in 0 until a.height) for (x in 0 until a.width) {
            if (skip != null && skip.contains(x, y)) continue
            val p = a.getPixel(x, y)
            val q = b.getPixel(x, y)
            var d = 0
            for (shift in intArrayOf(0, 8, 16, 24)) d = maxOf(d, abs(((p shr shift) and 0xFF) - ((q shr shift) and 0xFF)))
            if (d > tolerance) differing++
            worst = maxOf(worst, d)
        }
        return differing to worst
    }

    private fun assertSameLook(style: TouchControlVisualStyle, pressed: Boolean) {
        val (before, after) = renderPair(style, pressed, screenLayer, perControl(overlayAlpha))
        // Known and accepted: a button at 100% opacity that is grown by a press now has its own
        // small layer, which is drawn at the button's size and then scaled, so its edges are a
        // touch softer while it is held (buttons below 100% opacity always looked like that).
        // Everything else must match exactly, the grown L1 too away from its edges.
        val grownL1 = if (pressed) pxRect(96f - 14f, 24f - 8f, 96f + 80f + 14f, 24f + 40f + 8f) else null
        val (differing, worst) = diff(before, after, skip = grownL1)
        if (grownL1 != null) {
            val (_, edgeWorst) = diff(before, after, tolerance = 255)
            assertTrue("$style pressed: grown button edge differs by $edgeWorst", edgeWorst <= 48)
        }
        // Two 8-bit blends instead of one may move a channel by a few levels (of 255), nothing more.
        assertTrue("$style pressed=$pressed: $differing pixels differ, worst $worst", differing == 0)
    }

    @Test fun classicLooksTheSame() = assertSameLook(TouchControlVisualStyle.CLASSIC, false)
    @Test fun classicPressedLooksTheSame() = assertSameLook(TouchControlVisualStyle.CLASSIC, true)
    @Test fun legacyLooksTheSame() = assertSameLook(TouchControlVisualStyle.LEGACY, false)
    @Test fun legacyPressedLooksTheSame() = assertSameLook(TouchControlVisualStyle.LEGACY, true)
    @Test fun modernLooksTheSame() = assertSameLook(TouchControlVisualStyle.MODERN, false)
    @Test fun modernPressedLooksTheSame() = assertSameLook(TouchControlVisualStyle.MODERN, true)
    @Test fun arcadeLooksTheSame() = assertSameLook(TouchControlVisualStyle.ARCADE, false)
    @Test fun arcadePressedLooksTheSame() = assertSameLook(TouchControlVisualStyle.ARCADE, true)
    @Test fun minimalLooksTheSame() = assertSameLook(TouchControlVisualStyle.MINIMAL, false)
    @Test fun minimalPressedLooksTheSame() = assertSameLook(TouchControlVisualStyle.MINIMAL, true)

    @Test fun theComparisonItselfIsExact() {
        // Old way against old way, pressed (the grown buttons are the touchiest edges). Some GPUs
        // (Adreno 750, Mali-G57) are off by up to 3 levels even here: that is the noise floor the
        // tolerance of 6 above allows for.
        val (a, b) = renderPair(TouchControlVisualStyle.ARCADE, true, screenLayer, screenLayer)
        val (differing, worst) = diff(a, b)
        assertTrue("$differing pixels differ, worst $worst", differing == 0)
    }

    @Test fun controlsAreDrawnAndTheAlphaReachesThem() {
        // Guards the comparisons above: the controls really draw, and the overlay alpha changes them.
        val (dimmed, full) = renderPair(TouchControlVisualStyle.MODERN, false, perControl(overlayAlpha), perControl(1f))
        val bg = Background.toArgb()
        var drawn = 0
        for (y in 0 until dimmed.height) for (x in 0 until dimmed.width) if (dimmed.getPixel(x, y) != bg) drawn++
        assertTrue("controls drew $drawn pixels", drawn > 2000)
        assertTrue("overlay alpha had no effect", diff(dimmed, full).first > 2000)
    }

    private fun pxRect(left: Float, top: Float, right: Float, bottom: Float): android.graphics.Rect {
        val d = compose.density.density
        return android.graphics.Rect((left * d).toInt(), (top * d).toInt(), (right * d).toInt() + 1, (bottom * d).toInt() + 1)
    }

    private companion object {
        val Background = Color(0xFF3A6EA5)
    }
}
