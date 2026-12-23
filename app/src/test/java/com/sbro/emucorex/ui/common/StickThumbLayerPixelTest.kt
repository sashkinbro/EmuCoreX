package com.sbro.emucorex.ui.common

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.data.TouchControlVisualStyle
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
 * The stick thumb now moves in its own layer (C-phase 1): a finger move changes layer properties
 * only, no layout pass. It must look exactly as the old `offset(...).graphicsLayer { scale }`, and
 * it must still follow the finger in every style.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w480dp-h640dp-mdpi")
class StickThumbLayerPixelTest {
    @get:Rule val compose = createComposeRule()

    private fun Modifier.thumbLook() = this
        .shadow(6.dp, CircleShape, clip = false)
        .clip(CircleShape)
        .background(Brush.radialGradient(listOf(Color(0xFFE0F0FF), Color(0xFF3060A0))))

    private fun maxChannelDiff(a: Bitmap, b: Bitmap): Int {
        assertEquals(a.width, b.width)
        assertEquals(a.height, b.height)
        var worst = 0
        for (y in 0 until a.height) for (x in 0 until a.width) {
            val p = a.getPixel(x, y)
            val q = b.getPixel(x, y)
            for (shift in intArrayOf(0, 8, 16, 24)) {
                worst = maxOf(worst, abs(((p shr shift) and 0xFF) - ((q shr shift) and 0xFF)))
            }
        }
        return worst
    }

    @Test
    fun theLayerDrawsTheSamePictureAsTheOldOffset() {
        val cases = listOf(IntOffset(0, 0) to 1f, IntOffset(23, -17) to 0.8f, IntOffset(-40, 31) to 0.9f, IntOffset(37, 44) to 1f)
        var case by mutableStateOf(cases.first())
        var useLayer by mutableStateOf(false)
        // Both drawn at the same spot in turn: shadows depend on where they are in the window.
        compose.setContent {
            val (placement, scale) = case
            Box(Modifier.size(200.dp).background(Color.DarkGray).testTag("thumb"), contentAlignment = Alignment.Center) {
                Box(
                    if (useLayer) {
                        Modifier.size(60.dp).stickThumbLayer({ placement }, scale).thumbLook()
                    } else {
                        Modifier.size(60.dp)
                            .offset { placement }
                            .graphicsLayer { scaleX = scale; scaleY = scale }
                            .thumbLook()
                    }
                )
            }
        }
        for (current in cases) {
            case = current
            useLayer = false
            compose.waitForIdle()
            val old = compose.onNodeWithTag("thumb").captureToImage().asAndroidBitmap()
            useLayer = true
            compose.waitForIdle()
            val new = compose.onNodeWithTag("thumb").captureToImage().asAndroidBitmap()
            val diff = maxChannelDiff(old, new)
            assertTrue("${current.first} x${current.second}: max channel difference $diff", diff <= 1)
        }
    }

    /** Mean x of the pixels that differ between two captures, or NaN when none differ. */
    private fun changedCentroidX(a: Bitmap, b: Bitmap): Double {
        var sum = 0.0
        var n = 0
        for (y in 0 until a.height) for (x in 0 until a.width) {
            if (a.getPixel(x, y) != b.getPixel(x, y)) { sum += x; n++ }
        }
        return if (n == 0) Double.NaN else sum / n
    }

    /**
     * Three sticks in one frame, the thumb shown centred, full right and full left (the editor
     * preview path: same placement lambda as a held thumb, minus the touch).
     */
    private fun assertThumbFollowsTheFinger(style: TouchControlVisualStyle) {
        compose.setContent {
            MaterialTheme {
                Row(Modifier.background(Color.Black)) {
                    for ((tag, x) in listOf("centre" to 0f, "right" to 1f, "left" to -1f)) {
                        Box(Modifier.size(150.dp)) {
                            VectorAnalogStick(
                                analogSize = 140.dp,
                                visualStyle = style,
                                visualX = x,
                                interactive = false,
                                modifier = Modifier.testTag(tag)
                            )
                        }
                    }
                }
            }
        }
        compose.mainClock.advanceTimeBy(500)
        compose.waitForIdle()
        val centre = compose.onNodeWithTag("centre").captureToImage().asAndroidBitmap()
        val right = compose.onNodeWithTag("right").captureToImage().asAndroidBitmap()
        val left = compose.onNodeWithTag("left").captureToImage().asAndroidBitmap()
        val mid = centre.width / 2.0
        val toRight = changedCentroidX(centre, right)
        val toLeft = changedCentroidX(centre, left)
        assertTrue("$style: thumb drawn right (centroid $toRight, centre $mid)", toRight > mid + 4)
        assertTrue("$style: thumb drawn left (centroid $toLeft, centre $mid)", toLeft < mid - 4)
    }

    /** The thumb at full tilt reaches past the ring; a see-through stick used to cut it off there. */
    @Test
    fun aSeeThroughThumbIsNotCutOffAtFullTilt() {
        var alpha by mutableStateOf(1f)
        var tilt by mutableStateOf(0f to 0f)
        compose.setContent {
            MaterialTheme {
                Box(Modifier.size(300.dp).background(Color.Black).testTag("room"), contentAlignment = Alignment.Center) {
                    VectorAnalogStick(
                        analogSize = 140.dp,
                        alpha = alpha,
                        visualX = tilt.first,
                        visualY = tilt.second,
                        interactive = false
                    )
                }
            }
        }
        fun shot(a: Float, to: Pair<Float, Float>): Bitmap {
            alpha = a
            tilt = to
            compose.mainClock.advanceTimeBy(500)
            compose.waitForIdle()
            return compose.onNodeWithTag("room").captureToImage().asAndroidBitmap()
        }
        // Pixels lit outside the 140 px touch area in the middle of the 300 px box
        fun outside(b: Bitmap): Int {
            var n = 0
            for (y in 0 until 300) for (x in 0 until 300) {
                val lit = (b.getPixel(x, y) and 0xFF) > 24
                if (lit && (x < 80 || x >= 220 || y < 80 || y >= 220)) n++
            }
            return n
        }
        for (to in listOf(1f to 0f, -1f to 0f, 0f to 1f, 0f to -1f)) {
            val solid = outside(shot(1f, to))
            val seeThrough = outside(shot(0.8f, to))
            assertTrue("$to: the solid thumb reaches out ($solid px)", solid > 100)
            assertTrue("$to: $seeThrough of $solid px outside", seeThrough > solid * 0.8)
        }
    }

    @Test fun classicThumbFollowsTheFinger() = assertThumbFollowsTheFinger(TouchControlVisualStyle.CLASSIC)
    @Test fun legacyThumbFollowsTheFinger() = assertThumbFollowsTheFinger(TouchControlVisualStyle.LEGACY)
    @Test fun modernThumbFollowsTheFinger() = assertThumbFollowsTheFinger(TouchControlVisualStyle.MODERN)
    @Test fun arcadeThumbFollowsTheFinger() = assertThumbFollowsTheFinger(TouchControlVisualStyle.ARCADE)
    @Test fun minimalThumbFollowsTheFinger() = assertThumbFollowsTheFinger(TouchControlVisualStyle.MINIMAL)
}
