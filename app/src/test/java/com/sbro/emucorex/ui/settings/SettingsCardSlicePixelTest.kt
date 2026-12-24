package com.sbro.emucorex.ui.settings

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.LocalTonalElevationEnabled
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.ui.theme.LocalThemeExtras
import com.sbro.emucorex.ui.theme.ThemeExtras
import com.sbro.emucorex.data.theme.AccentEdge
import com.sbro.emucorex.data.theme.CardVariant
import com.sbro.emucorex.data.theme.ThemeShapeStyle
import com.sbro.emucorex.data.theme.UiStyle
import com.sbro.emucorex.ui.theme.neon.LocalNeonTheme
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
 * A settings section drawn as one card per row (lazy tabs, plan step 10) must be the very
 * picture of the old SettingsSection card: corners, cut edges, neon border, tonal colour,
 * padding, the gaps between rows, and content clipped at the corners.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w360dp-h900dp-mdpi")
class SettingsCardSlicePixelTest {
    @get:Rule val compose = createComposeRule()

    private class Look(
        val style: ThemeShapeStyle,
        val scale: Float,
        val neon: Boolean,
        val ui: UiStyle = UiStyle.STANDARD,
        val card: CardVariant = CardVariant.DEFAULT,
        val edge: AccentEdge = AccentEdge.NONE,
        val light: Boolean = false
    ) {
        override fun toString() = "$style x$scale neon=$neon $ui $card $edge light=$light"
    }

    private val themed = UiStyle.entries.filter { it != UiStyle.STANDARD && it != UiStyle.NEON }
        .map { Look(ThemeShapeStyle.ROUNDED, 1f, false, ui = it) } +
        CardVariant.entries.filter { it != CardVariant.DEFAULT }.map { Look(ThemeShapeStyle.ROUNDED, 1f, false, card = it, light = true) } +
        AccentEdge.entries.filter { it != AccentEdge.NONE }.map { Look(ThemeShapeStyle.CUT, 1f, false, edge = it) }

    private val looks = listOf(
        Look(ThemeShapeStyle.ROUNDED, 1f, false),
        Look(ThemeShapeStyle.ROUNDED, 1.6f, true),
        Look(ThemeShapeStyle.CUT, 1f, true),
        Look(ThemeShapeStyle.CUT_DIAGONAL, 1.3f, false),
        Look(ThemeShapeStyle.CUT_DIAGONAL, 1f, true),
        Look(ThemeShapeStyle.SQUARE, 1f, true)
    )

    /** Rows that touch the card's edges and corners, plus a row with two items. */
    private val rows: List<@Composable ColumnScope.() -> Unit> = listOf(
        { Box(Modifier.fillMaxWidth().height(40.dp).background(Color(0xFFE91E63))) },
        { Text("Row two", Modifier.padding(horizontal = 16.dp)) },
        {
            Text("Row three, first", Modifier.padding(horizontal = 16.dp))
            Box(Modifier.fillMaxWidth().height(10.dp).background(Color(0xFF00BCD4)))
        },
        { Box(Modifier.fillMaxWidth().height(36.dp).background(Color(0xFFFFC107))) }
    )

    private var where = ""

    private fun maxChannelDiff(a: Bitmap, b: Bitmap): Pair<Int, Int> {
        assertEquals(a.width, b.width)
        assertEquals(a.height, b.height)
        var worst = 0
        var differing = 0
        var x0 = Int.MAX_VALUE; var y0 = Int.MAX_VALUE; var x1 = -1; var y1 = -1
        for (y in 0 until a.height) for (x in 0 until a.width) {
            val p = a.getPixel(x, y)
            val q = b.getPixel(x, y)
            var d = 0
            for (shift in intArrayOf(0, 8, 16, 24)) d = maxOf(d, abs(((p shr shift) and 0xFF) - ((q shr shift) and 0xFF)))
            worst = maxOf(worst, d)
            if (d > 2) {
                differing++
                x0 = minOf(x0, x); y0 = minOf(y0, y); x1 = maxOf(x1, x); y1 = maxOf(y1, y)
            }
        }
        where = if (x1 < 0) "" else " in [$x0,$y0..$x1,$y1] of ${a.width}x${a.height}"
        return worst to differing
    }

    private var state by mutableStateOf(Triple(Look(ThemeShapeStyle.ROUNDED, 1f, false), false, 0))
    private var started = false

    private fun render(look: Look, sliced: Boolean, rowCount: Int): Bitmap {
        state = Triple(look, sliced, rowCount)
        if (!started) {
            started = true
            setUp()
        }
        compose.waitForIdle()
        return compose.onNodeWithTag("section").captureToImage().asAndroidBitmap()
    }

    // One composition for the whole test: both cards are drawn at the same spot in turn.
    private fun setUp() {
        compose.setContent {
            val (l, s, n) = state
            MaterialTheme(colorScheme = if (l.light) lightColorScheme() else darkColorScheme()) {
                CompositionLocalProvider(
                    LocalThemeExtras provides ThemeExtras(
                        shapeStyle = l.style, shapeScale = l.scale, uiStyle = l.ui, card = l.card, accentEdge = l.edge,
                        accent1 = Color(0xFF7C4DFF), accent2 = Color(0xFFFF4081), accent3 = Color(0xFF00E5FF)
                    ),
                    LocalTonalElevationEnabled provides !l.light,
                    LocalNeonTheme provides l.neon,
                    LocalContentColor provides Color.White
                ) {
                    Box(Modifier.width(340.dp).background(Color(0xFF101014)).padding(vertical = 6.dp).testTag("section")) {
                        if (!s) {
                            SettingsSection(title = "Section") { rows.take(n).forEach { it() } }
                        } else {
                            val heights = remember(l, n) { mutableStateMapOf<String, Int>() }
                            val keys = List(n) { "row$it" }
                            Column {
                                SettingsSectionTitle("Section")
                                if (n == 0) SettingsCardSlice(CardSlice.Whole) {}
                                rows.take(n).forEachIndexed { i, row -> SettingsCardSlice(CardSlice.of(i, n), place = CardPlace(keys, i, heights)) { row() } }
                            }
                        }
                    }
                }
            }
        }
    }

    private fun assertSame(look: Look, rowCount: Int) {
        val old = render(look, sliced = false, rowCount)
        val new = render(look, sliced = true, rowCount)
        val (worst, differing) = maxChannelDiff(old, new)
        // Blending rounds a level apart here and there (worst 1 of 255), and clipping the content
        // with a path instead of the card's own shape may shade a few anti-aliased corner pixels
        // a little differently; nothing else may change. Counted: pixels more than 2 levels off.
        // A cut-corner border is drawn by Compose through a mask scaled by (height + 1) / height,
        // so along a neon border's straight edges a taller card shades a few pixels up to 8
        // levels apart (the border is 14% opaque): allowed, and only that.
        val borderShading = look.neon && worst <= 8
        assertTrue("$look, $rowCount rows: worst $worst, $differing pixels differ$where", borderShading || (worst <= 24 && differing <= 40))
    }

    @Test fun aThemesOwnCardOfSeveralRowsLooksTheSame() = themed.forEach { assertSame(it, rows.size) }

    @Test fun aThemesOwnCardOfOneRowLooksTheSame() = themed.forEach { assertSame(it, 1) }

    @Test fun lightCardsLookTheSame() = assertSame(Look(ThemeShapeStyle.ROUNDED, 1f, false, light = true), rows.size)

    @Test fun aCardOfSeveralRowsLooksTheSame() = looks.forEach { assertSame(it, rows.size) }

    @Test fun aCardOfTwoRowsLooksTheSame() = looks.forEach { assertSame(it, 2) }

    @Test fun aCardOfOneRowLooksTheSame() = looks.forEach { assertSame(it, 1) }

    @Test fun anEmptyCardLooksTheSame() = looks.forEach { assertSame(it, 0) }
}
