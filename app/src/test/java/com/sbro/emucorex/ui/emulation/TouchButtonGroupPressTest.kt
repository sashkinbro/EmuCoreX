package com.sbro.emucorex.ui.emulation

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composer
import androidx.compose.runtime.CompositionTracer
import androidx.compose.runtime.InternalComposeTracingApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.toPixelMap
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.TouchControlVisualStyle
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.After
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Plan C5: buttons of the on-screen pad are independent. Holding one never holds, drops or redraws
 * another, a finger moving inside a button writes nothing, and a lost finger lets go.
 *
 * Layout (dp, group 400 x 200): L1 at 20..100, cross at 140..220, circle at 260..340, all y 40..120.
 * Up and right overlap at a corner (diagonal) at the bottom: up 20..100 x 130..190, right 80..160.
 */
@OptIn(InternalComposeTracingApi::class)
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w480dp-h640dp-mdpi")
class TouchButtonGroupPressTest {
    @get:Rule val compose = createComposeRule()

    private val events = mutableListOf<String>()
    private val held = linkedSetOf<String>()

    /** Every composable body that runs, by name, through Compose's own tracing hook. */
    private val ran = mutableListOf<String>()
    private val tracer = object : CompositionTracer {
        override fun traceEventStart(key: Int, dirty1: Int, dirty2: Int, info: String) {
            ran += info.substringBefore(' ').substringBefore('(').substringAfterLast('.')
        }
        override fun traceEventEnd() = Unit
        override fun isTraceInProgress() = true
    }

    @Before fun trace() = Composer.setTracer(tracer)
    @After fun untrace() = Composer.setTracer(null)

    private fun bodiesRunDuring(block: () -> Unit): Map<String, Int> {
        ran.clear()
        block()
        return ran.groupingBy { it }.eachCount()
    }

    private fun action(owner: String) = TouchButtonPressAction(owner) { pressed ->
        events += "$owner:$pressed"
        if (pressed) held += owner else held -= owner
    }

    private fun button(id: String, x: Int, y: Int, w: Int = 80, h: Int = 80, sticky: Boolean = false) =
        TouchButtonSpec(
            id, drawableRes = R.drawable.ic_launcher_foreground,
            width = w.dp, height = h.dp, x = x.dp, y = y.dp, shape = CircleShape,
            pressActions = listOf(action(id)), tapToHold = sticky
        )

    private fun show(stickyCircle: Boolean = false) {
        compose.setContent {
            MaterialTheme {
                Box(Modifier.size(400.dp, 200.dp)) {
                    TouchButtonGroup(
                        specs = listOf(
                            button("l1", 20, 40),
                            button("cross", 140, 40),
                            button("circle", 260, 40, sticky = stickyCircle),
                            button("up", 20, 130, h = 60),
                            button("right", 80, 130, h = 60)
                        ),
                        inputWidth = 400.dp,
                        inputHeight = 200.dp,
                        touchscreenRightStick = false,
                        touchscreenRightStickSensitivity = 1f,
                        invertRightStick = false,
                        invertRightStickHorizontal = false,
                        onPadInput = { _, _, _ -> },
                        visualStyle = TouchControlVisualStyle.CLASSIC,
                        pressEffect = TouchControlPressEffect.GROW,
                        onTouchHaptic = {},
                        modifier = Modifier.testTag("pad")
                    )
                }
            }
        }
        compose.waitForIdle()
    }

    /** Touch point from dp; the test density is 1 (mdpi). */
    private fun at(x: Int, y: Int) = Offset(x.toFloat(), y.toFloat())
    private val l1 = at(60, 80)
    private val cross = at(180, 80)
    private val circle = at(300, 80)
    private val diagonal = at(90, 160)

    private fun touch(block: androidx.compose.ui.test.TouchInjectionScope.() -> Unit) {
        compose.onNodeWithTag("pad").performTouchInput(block)
        compose.waitForIdle()
    }

    private fun image(): ImageBitmap = compose.onNodeWithTag("pad").captureToImage()

    private fun differs(a: ImageBitmap, b: ImageBitmap, x0: Int, x1: Int): Boolean {
        val pa = a.toPixelMap(); val pb = b.toPixelMap()
        for (y in 0 until a.height) for (x in x0 until x1) if (pa[x, y] != pb[x, y]) return true
        return false
    }

    @Test fun holdingL1AndTappingCrossNeverTouchesL1() {
        show()
        touch { down(0, l1) }
        touch { down(1, cross) }
        touch { up(1) }
        touch { down(1, cross) }
        touch { up(1) }
        assertEquals(setOf("l1"), held)
        assertEquals(listOf("l1:true", "cross:true", "cross:false", "cross:true", "cross:false"), events)
        touch { up(0) }
        assertTrue(held.isEmpty())
    }

    @Test fun threeFingersReleaseInAnyOrder() {
        show()
        touch { down(0, l1); down(1, cross); down(2, circle) }
        assertEquals(setOf("l1", "cross", "circle"), held)
        touch { up(1) }
        assertEquals(setOf("l1", "circle"), held)
        touch { up(0) }
        assertEquals(setOf("circle"), held)
        touch { up(2) }
        assertTrue(held.isEmpty())
    }

    @Test fun slidingFromCrossToCircleHandsThePressOver() {
        show()
        touch { down(cross) }
        touch { moveTo(at(240, 80)) } // the gap between them
        assertTrue(held.isEmpty())
        touch { moveTo(circle) }
        assertEquals(setOf("circle"), held)
        touch { up() }
        assertEquals(listOf("cross:true", "cross:false", "circle:true", "circle:false"), events)
    }

    @Test fun dpadDiagonalHoldsBothAndLetsGoOfOne() {
        show()
        touch { down(diagonal) }
        assertEquals(setOf("up", "right"), held)
        touch { moveTo(at(40, 160)) }
        assertEquals(setOf("up"), held)
        touch { up() }
        assertTrue(held.isEmpty())
    }

    @Test fun cancelledTouchLetsGoOfEverything() {
        show()
        touch { down(0, l1); down(1, cross) }
        touch { cancel() }
        assertTrue("held after cancel: $held", held.isEmpty())
    }

    @Test fun stickyCircleStaysAcrossOtherPresses() {
        show(stickyCircle = true)
        touch { down(circle); up() }
        assertEquals(setOf("circle"), held)
        touch { down(cross); up() }
        assertEquals(setOf("circle"), held)
        touch { down(circle); up() }
        assertTrue(held.isEmpty())
    }

    @Test fun movingInsideAHeldButtonRecomposesNothing() {
        show()
        touch { down(0, l1); down(1, cross) }
        val ran = bodiesRunDuring {
            touch { for (i in 1..15) moveTo(1, cross + Offset(i.toFloat(), -i.toFloat())) }
            touch { for (i in 1..15) moveTo(0, l1 + Offset(-i.toFloat(), i.toFloat())) }
        }
        assertEquals("composables run while fingers moved inside their buttons", emptyMap<String, Int>(), ran)
        assertEquals(listOf("l1:true", "cross:true"), events)
        touch { up(0); up(1) }
    }

    @Test fun pressAndReleaseRedrawOnlyThatButton() {
        show()
        for (phase in listOf("press", "release")) {
            val ran = bodiesRunDuring { touch { if (phase == "press") down(cross) else up() } }
            assertEquals("$phase: group body (rebuilds every button) $ran", null, ran["TouchButtonGroup"])
            assertEquals("$phase: button visuals $ran", 1, ran["TouchButtonVisual"])
            assertEquals("$phase: vector buttons $ran", 1, ran["VectorOverlayButton"])
        }
    }

    @Test fun slidingAcrossButtonsRedrawsOnlyTheTwoInvolved() {
        show()
        touch { down(cross) }
        val ran = bodiesRunDuring { touch { moveTo(circle) } }
        assertEquals("$ran", null, ran["TouchButtonGroup"])
        assertEquals("$ran", 2, ran["TouchButtonVisual"])
        touch { up() }
    }

    @Test fun pressDrawsOnlyThePressedButton() {
        show()
        val idle = image()
        touch { down(cross) }
        val pressed = image()
        assertTrue("cross looks pressed", differs(idle, pressed, 130, 230))
        assertTrue("l1 untouched", !differs(idle, pressed, 0, 125))
        assertTrue("circle untouched", !differs(idle, pressed, 245, 400))
        touch { up() }
        assertTrue("cross back to idle", !differs(idle, image(), 0, 400))
    }
}
