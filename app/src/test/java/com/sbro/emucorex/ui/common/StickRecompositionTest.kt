package com.sbro.emucorex.ui.common

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Recomposer
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.data.TouchControlVisualStyle
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * Plan C3: moving a finger on the stick moves the thumb in the layout phase only. The whole stick
 * (hundreds of lines of styles) used to recompose on every move.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "w480dp-h640dp-mdpi")
class StickRecompositionTest {
    @get:Rule val compose = createComposeRule()

    private val values = mutableListOf<Pair<Float, Float>>()

    private fun recompositions(): Long =
        Recomposer.runningRecomposers.value.sumOf { it.changeCount }

    private fun setStick(style: TouchControlVisualStyle) {
        compose.setContent {
            MaterialTheme {
                Box(Modifier.size(300.dp)) {
                    VectorAnalogStick(
                        analogSize = 200.dp,
                        visualStyle = style,
                        deadZone = 0f,
                        modifier = Modifier.testTag("stick"),
                        onValueChange = { x, y -> values += x to y }
                    )
                }
            }
        }
        compose.waitForIdle()
    }

    private fun assertMovesDoNotRecompose(style: TouchControlVisualStyle) {
        setStick(style)
        compose.onNodeWithTag("stick").performTouchInput { down(center) }
        compose.waitForIdle()
        val afterDown = recompositions()
        val sentAfterDown = values.size
        compose.onNodeWithTag("stick").performTouchInput {
            for (i in 1..20) moveTo(center + Offset(i * 3f, -i * 2f))
        }
        compose.waitForIdle()
        assertTrue("moves reached the stick", values.size >= sentAfterDown + 15)
        assertEquals("$style: recompositions while the finger moved", afterDown, recompositions())
        compose.onNodeWithTag("stick").performTouchInput { up() }
        compose.waitForIdle()
        assertEquals("$style: released stick is centred", 0f to 0f, values.last())
    }

    @Test fun classicMovesDoNotRecompose() = assertMovesDoNotRecompose(TouchControlVisualStyle.CLASSIC)
    @Test fun legacyMovesDoNotRecompose() = assertMovesDoNotRecompose(TouchControlVisualStyle.LEGACY)
    @Test fun modernMovesDoNotRecompose() = assertMovesDoNotRecompose(TouchControlVisualStyle.MODERN)
    @Test fun arcadeMovesDoNotRecompose() = assertMovesDoNotRecompose(TouchControlVisualStyle.ARCADE)
    @Test fun minimalMovesDoNotRecompose() = assertMovesDoNotRecompose(TouchControlVisualStyle.MINIMAL)

    @Test fun thumbFollowsTheFinger() {
        setStick(TouchControlVisualStyle.CLASSIC)
        compose.onNodeWithTag("stick").performTouchInput {
            down(center)
            moveTo(center + Offset(width * 0.5f, 0f))
        }
        compose.waitForIdle()
        val (x, y) = values.last()
        assertEquals(1f, x, 0.01f)
        assertEquals(0f, y, 0.01f)
        compose.onNodeWithTag("stick").performTouchInput { up() }
    }

    @Test fun cancelledTouchCentresTheStick() {
        setStick(TouchControlVisualStyle.CLASSIC)
        compose.onNodeWithTag("stick").performTouchInput {
            down(center)
            moveTo(center + Offset(width * 0.4f, height * 0.4f))
            cancel()
        }
        compose.waitForIdle()
        assertEquals(0f to 0f, values.last())
    }
}
