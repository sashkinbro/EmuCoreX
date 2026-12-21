package com.sbro.emucorex.ui.emulation

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.data.GameMenuMotionPart
import com.sbro.emucorex.data.GameMenuMotionSpec
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import kotlin.math.abs

/**
 * Plan D2: the menu's fade no longer goes through an offscreen layer, and still looks the same.
 * The old transition (`fadeIn`) and the new one (`includeFade = false` + [gameMenuFade]) run side
 * by side on the same clock; every frame of the animation must match pixel for pixel.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w480dp-h640dp-mdpi")
class GameMenuFadePixelTest {
    @get:Rule val compose = createComposeRule()

    private val background = Color(0xFF102030)

    private fun frames(spec: GameMenuMotionSpec, opening: Boolean): List<Pair<Bitmap, Bitmap>> {
        var visible by mutableStateOf(!opening)
        compose.mainClock.autoAdvance = false
        compose.setContent {
            Column(Modifier.testTag("pair")) {
                Box(Modifier.size(200.dp, 120.dp).background(background)) {
                    androidx.compose.animation.AnimatedVisibility(visible = visible, enter = spec.enterTransition(), exit = spec.exitTransition()) {
                        Box(Modifier.size(200.dp, 120.dp).background(Color.White))
                    }
                }
                Box(Modifier.size(200.dp, 120.dp).background(background)) {
                    androidx.compose.animation.AnimatedVisibility(
                        visible = visible,
                        enter = spec.enterTransition(includeFade = false),
                        exit = spec.exitTransition(includeFade = false)
                    ) {
                        Box(Modifier.size(200.dp, 120.dp).then(gameMenuFade(spec)).background(Color.White))
                    }
                }
            }
        }
        compose.mainClock.advanceTimeByFrame()
        visible = opening
        val out = mutableListOf<Pair<Bitmap, Bitmap>>()
        repeat(16) {
            compose.mainClock.advanceTimeBy(16)
            val both = compose.onNodeWithTag("pair").captureToImage().asAndroidBitmap()
            val half = both.height / 2
            out += Bitmap.createBitmap(both, 0, 0, both.width, half) to Bitmap.createBitmap(both, 0, half, both.width, half)
        }
        return out
    }

    private fun maxDiff(a: Bitmap, b: Bitmap): Int {
        var worst = 0
        for (y in 0 until a.height) for (x in 0 until a.width) {
            val p = a.getPixel(x, y); val q = b.getPixel(x, y)
            for (shift in intArrayOf(0, 8, 16)) worst = maxOf(worst, abs((p shr shift and 0xFF) - (q shr shift and 0xFF)))
        }
        return worst
    }

    /** Red channel of the centre: background 0x10, menu 0xFF. */
    private fun centre(b: Bitmap): Int = b.getPixel(b.width / 2, b.height / 2) shr 16 and 0xFF

    private fun assertSameFade(spec: GameMenuMotionSpec, opening: Boolean, expectFade: Boolean) {
        val frames = frames(spec, opening)
        frames.forEachIndexed { i, (old, new) ->
            assertTrue("frame $i differs by ${maxDiff(old, new)}", maxDiff(old, new) <= 2)
        }
        val partial = frames.map { centre(it.second) }.any { it in 0x20..0xF0 }
        assertEquals("a fade frame between game and menu", expectFade, partial)
    }

    @Test fun defaultSlideOpensWithTheSameFade() =
        assertSameFade(GameMenuMotionSpec(), opening = true, expectFade = true)

    @Test fun defaultSlideClosesWithTheSameFade() =
        assertSameFade(GameMenuMotionSpec(), opening = false, expectFade = true)

    @Test fun fadeOnlyMotionStillFades() {
        val fadeOnly = GameMenuMotionPart(from = GameMenuMotionPart.FROM_NONE)
        assertSameFade(GameMenuMotionSpec(fadeOnly, fadeOnly.copy(durationMs = 130)), opening = true, expectFade = true)
    }

    @Test fun aMotionWithoutFadeHasNoFadeFrames() {
        val noFade = GameMenuMotionPart(from = GameMenuMotionPart.FROM_NONE, fade = false, scale = 0.9f)
        assertSameFade(GameMenuMotionSpec(noFade, noFade), opening = true, expectFade = false)
    }
}
