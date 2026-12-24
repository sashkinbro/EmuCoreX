package com.sbro.emucorex.ui.settings

import androidx.annotation.StringRes
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.material3.LocalAbsoluteTonalElevation
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.LocalTonalElevationEnabled
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.contentColorFor
import androidx.compose.material3.surfaceColorAtElevation
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Outline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.addOutline
import androidx.compose.ui.layout.layout
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.sbro.emucorex.ui.theme.LocalThemeExtras
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.neon.LocalNeonTheme
import com.sbro.emucorex.ui.theme.neon.neonShape

/*
 * The settings tabs as lazy lists (plan step 10). A tab used to be one Column in one list item,
 * so opening it composed, measured and drew every row of the tab in one frame (163 ms p50 on a
 * phone). Here every row of a section's card is its own list item: only the rows on screen exist.
 *
 * A row draws its own piece of the card: the card is painted at its full shape and clipped to
 * the row, so corners, cut edges, the neon border and the tonal colour are the very pixels
 * SettingsSection draws, for every shape style.
 */

/** Where a row sits in its section's card. */
internal enum class CardSlice(val top: Boolean, val bottom: Boolean) {
    Whole(top = true, bottom = true),
    Top(top = true, bottom = false),
    Middle(top = false, bottom = false),
    Bottom(top = false, bottom = true);

    companion object {
        fun of(index: Int, count: Int): CardSlice = when {
            count == 1 -> Whole
            index == 0 -> Top
            index == count - 1 -> Bottom
            else -> Middle
        }
    }
}

/** A section's title, as [SettingsSection] draws it, and the gap down to its card. */
@Composable
internal fun SettingsSectionTitle(title: String) {
    val neon = LocalNeonTheme.current
    Column(
        modifier = Modifier.padding(bottom = SECTION_TITLE_GAP),
        verticalArrangement = Arrangement.spacedBy(SECTION_TITLE_GAP)
    ) {
        Text(
            text = if (neon) title.uppercase() else title,
            style = MaterialTheme.typography.titleLarge.copy(
                fontWeight = FontWeight.SemiBold,
                letterSpacing = if (neon) 1.2.sp else MaterialTheme.typography.titleLarge.letterSpacing
            ),
            color = if (neon) LocalThemeExtras.current.accent1 else MaterialTheme.colorScheme.onBackground,
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding)
        )
        if (neon) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = ScreenHorizontalPadding)
                    .height(1.dp)
                    .background(
                        Brush.horizontalGradient(
                            listOf(LocalThemeExtras.current.accent3, LocalThemeExtras.current.accent1, Color.Transparent)
                        )
                    )
            ) {
                Box(modifier = Modifier.fillMaxWidth())
            }
        }
    }
}

/**
 * One row of a section's card. The card's padding goes to the first and last rows, the gap
 * between rows to every row but the last, so a column of slices is the card [SettingsSection]
 * draws. A row emitting several items keeps the card's spacing between them.
 */
@Composable
internal fun SettingsCardSlice(slice: CardSlice, jumpKey: String? = null, content: @Composable ColumnScope.() -> Unit) {
    val neon = LocalNeonTheme.current
    val shape = neonShape(24.dp)
    val elevation = LocalAbsoluteTonalElevation.current + CARD_TONAL_ELEVATION
    // Surface leaves the tint off in light themes; this card is painted by hand, so it has to ask too.
    val color = if (LocalTonalElevationEnabled.current) {
        MaterialTheme.colorScheme.surfaceColorAtElevation(elevation)
    } else {
        MaterialTheme.colorScheme.surface
    }
    val border = if (neon) BorderStroke(1.dp, LocalThemeExtras.current.accent1.copy(alpha = 0.14f)) else null
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = ScreenHorizontalPadding)
    ) {
        Box(Modifier.matchParentSize().clipToBounds().cardExtent(slice).background(color, shape))
        CompositionLocalProvider(
            LocalContentColor provides contentColorFor(MaterialTheme.colorScheme.surface),
            LocalAbsoluteTonalElevation provides elevation
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(if (slice == CardSlice.Whole) shape else SliceShape(shape, slice))
                    .padding(
                        top = if (slice.top) CARD_PADDING else 0.dp,
                        bottom = if (slice.bottom) CARD_PADDING else CARD_ROW_GAP
                    )
                    .then(if (jumpKey == null) Modifier else Modifier.settingsJumpRow(jumpKey)),
                verticalArrangement = Arrangement.spacedBy(CARD_ROW_GAP),
                content = content
            )
        }
        if (border != null) {
            Box(Modifier.matchParentSize().clipToBounds().cardExtent(slice).border(border, shape))
        }
    }
}

/** Lays the card out taller than the row, past the edges it does not own, so only its own corners show. */
private fun Modifier.cardExtent(slice: CardSlice): Modifier = layout { measurable, constraints ->
    val width = constraints.maxWidth
    val height = constraints.maxHeight
    // Corners are at most half the width, so a width past each open edge hides them.
    val above = if (slice.top) 0 else width
    val below = if (slice.bottom) 0 else width
    val placeable = measurable.measure(Constraints.fixed(width, height + above + below))
    layout(width, height) { placeable.place(0, -above) }
}

/** The part of [card]'s outline that falls inside a slice, for clipping the row's content. */
private class SliceShape(private val card: Shape, private val slice: CardSlice) : Shape {
    override fun createOutline(size: Size, layoutDirection: LayoutDirection, density: Density): Outline {
        val above = if (slice.top) 0f else size.width
        val below = if (slice.bottom) 0f else size.width
        val full = Path().apply {
            addOutline(card.createOutline(Size(size.width, size.height + above + below), layoutDirection, density))
            translate(Offset(0f, -above))
        }
        val bounds = Path().apply { addRect(Rect(0f, 0f, size.width, size.height)) }
        return Outline.Generic(Path.combine(PathOperation.Intersect, full, bounds))
    }

    override fun equals(other: Any?) = other is SliceShape && other.card == card && other.slice == slice
    override fun hashCode() = card.hashCode() * 31 + slice.hashCode()
}

/**
 * Builds a tab's list items: sections of rows, and whole blocks, with the tab's spacing. The
 * same tab code also gives the search its [outline]: what the tab holds, nothing composed.
 */
internal class SettingsListBuilder<E> private constructor(
    private val list: LazyListScope?,
    private val outline: MutableList<SettingsOutlineItem>?,
    val env: E
) {
    constructor(list: LazyListScope, env: E) : this(list, null, env)

    private var blocks = 0

    /** A section: its title and a card with [rows]; only rows added by [rows] exist. */
    fun section(key: String, @StringRes title: Int, rows: SectionRows<E>.() -> Unit) {
        val added = SectionRows(env, withHidden = outline != null).apply(rows).rows
        gap(key)
        item("$key$SECTION_TITLE_KEY", "settings-section-title", title, terms = arrayOf(searchAs(title))) {
            SettingsSectionTitle(stringResource(title))
        }
        if (added.none { it.shown }) {
            item("$key:empty", "settings-card-empty", title) { SettingsCardSlice(CardSlice.Whole) {} }
        }
        val shown = added.size // the list never gets hidden rows, so this is what is on screen
        added.forEachIndexed { index, row ->
            val slice = CardSlice.of(index, shown)
            val itemKey = "$key:${row.key}"
            item(itemKey, row.contentType, title, row.shown, row.shownBy?.let { "$key:$it" }, row.terms) {
                SettingsCardSlice(slice, jumpKey = itemKey) { row.content(env) }
            }
        }
    }

    /** Anything that is not a section card (a promo card, a whole panel), as one item. */
    fun block(key: String, vararg terms: SearchTerms, content: @Composable E.() -> Unit) {
        gap(key)
        item(key, "settings-block", section = 0, terms = terms) { env.content() }
    }

    private fun gap(key: String) {
        if (blocks++ > 0) item("$key:gap", "settings-gap", section = 0) { Spacer(Modifier.height(BLOCK_GAP)) }
    }

    private inline fun item(
        key: String,
        contentType: Any,
        @StringRes section: Int,
        shown: Boolean = true,
        shownBy: String? = null,
        terms: Array<out SearchTerms> = NO_TERMS,
        crossinline content: @Composable () -> Unit
    ) {
        outline?.add(SettingsOutlineItem(key, section, shown, shownBy, terms.asList()))
        list?.item(key = key, contentType = contentType) { content() }
    }

    companion object {
        fun <E> outline(env: E, build: SettingsListBuilder<E>.() -> Unit): List<SettingsOutlineItem> =
            ArrayList<SettingsOutlineItem>().also { SettingsListBuilder(null, it, env).build() }
    }
}

/**
 * The rows of a section. Whether a row exists is decided here, from [env]'s state, never inside
 * the row: a row that draws nothing would still take a gap in the card.
 */
internal class SectionRows<E>(val env: E, private val withHidden: Boolean = false) {
    internal class Row<E>(
        val key: String,
        val contentType: Any,
        val terms: Array<out SearchTerms>,
        val shown: Boolean,
        val shownBy: String?,
        val content: @Composable E.() -> Unit
    )

    val rows = ArrayList<Row<E>>()
    private var hidden = false
    private var shownBy: String? = null

    /** A row; [terms] is what the search finds it by (none for a plain note). */
    fun row(
        key: String,
        vararg terms: SearchTerms,
        contentType: Any = "settings-row",
        content: @Composable E.() -> Unit
    ) {
        rows += Row(key, contentType, terms, !hidden, shownBy, content)
    }

    /**
     * Rows that exist only while [condition] holds, such as the options of a mode; the row [by]
     * of this section turns them on. The search still knows them and leads to [by] meanwhile.
     * For a row this device can never have, use a plain `if`.
     */
    fun shownIf(condition: Boolean, by: String, rows: () -> Unit) {
        if (!condition && !withHidden) return
        val outerHidden = hidden
        val outerBy = shownBy
        hidden = hidden || !condition
        shownBy = by
        rows()
        hidden = outerHidden
        shownBy = outerBy
    }
}

private val NO_TERMS = emptyArray<SearchTerms>()
private val CARD_PADDING = 16.dp
private val CARD_ROW_GAP = 12.dp
private val CARD_TONAL_ELEVATION = 2.dp
private val SECTION_TITLE_GAP = 10.dp

/** The gap between a tab's sections (the spacing of the column a tab used to be). */
internal val BLOCK_GAP = 14.dp
