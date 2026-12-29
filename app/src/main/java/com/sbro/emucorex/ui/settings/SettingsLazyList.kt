// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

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
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Outline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.addOutline
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.layout.layout
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.sbro.emucorex.ui.theme.LocalThemeExtras
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.neon.LocalNeonTheme
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.PanelLook
import com.sbro.emucorex.ui.theme.style.panelLook

/*
 * The settings tabs as lazy lists (plan step 10). A tab used to be one Column in one list item,
 * so opening it composed, measured and drew every row of the tab in one frame (163 ms p50 on a
 * phone). Here every row of a section's card is its own list item: only the rows on screen exist.
 *
 * A row draws its own piece of the card: the card is painted at its full shape and clipped to
 * the row, so corners, cut edges, the neon border and the tonal colour are the very pixels
 * SettingsSection draws, for every shape style. A theme whose card changes with its height gets
 * the whole card laid out behind every row, see DecoratedCardSlice.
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
internal fun SettingsCardSlice(
    slice: CardSlice,
    jumpKey: String? = null,
    place: CardPlace? = null,
    radius: Dp = 24.dp,
    outline: BorderStroke? = if (LocalNeonTheme.current) BorderStroke(1.dp, LocalThemeExtras.current.accent1.copy(alpha = 0.14f)) else null,
    /** Room at the sides of the rows, for rows that bring none of their own. */
    sidePadding: Dp = 0.dp,
    content: @Composable ColumnScope.() -> Unit
) {
    val shape = neonShape(radius)
    // The theme's own card (glass, bevel, pixel frame, ...), as the styled Surface asks for it.
    val look = panelLook(
        shape = shape,
        color = MaterialTheme.colorScheme.surface,
        border = outline,
        tonalElevation = CARD_TONAL_ELEVATION,
        shadowElevation = 0.dp
    )
    val elevation = LocalAbsoluteTonalElevation.current + look.tonalElevation
    // Surface leaves the tint off in light themes; this card is painted by hand, so it has to ask too.
    val color = if (look.color == MaterialTheme.colorScheme.surface && LocalTonalElevationEnabled.current) {
        MaterialTheme.colorScheme.surfaceColorAtElevation(elevation)
    } else {
        look.color
    }
    val border = look.border
    if (!look.sameAtAnyHeight()) {
        DecoratedCardSlice(slice, jumpKey, place, shape, look, color, elevation, sidePadding, content)
        return
    }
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
                        start = sidePadding,
                        end = sidePadding,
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

/** A plain fill and outline: a row can draw its piece without knowing how tall the whole card is. */
private fun PanelLook.sameAtAnyHeight(): Boolean =
    modifier === Modifier && shadowElevation == 0.dp && (border == null || border.brush is SolidColor)

/**
 * A row of a card whose look depends on the card's full height (gradients, frames, shadows, punched edges).
 * The row's content sits inside the whole card, laid out at its full height; only the row's part is shown.
 */
@Composable
private fun DecoratedCardSlice(
    slice: CardSlice,
    jumpKey: String?,
    place: CardPlace?,
    shape: Shape,
    look: PanelLook,
    color: Color,
    elevation: Dp,
    sidePadding: Dp,
    content: @Composable ColumnScope.() -> Unit
) {
    CompositionLocalProvider(
        LocalContentColor provides contentColorFor(MaterialTheme.colorScheme.surface),
        LocalAbsoluteTonalElevation provides elevation
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = ScreenHorizontalPadding)
                .then(if (place == null) Modifier else Modifier.onSizeChanged { place.record(it.height) })
                .cutAtOpenEdges(slice)
                .layout { measurable, constraints ->
                    val above = rowsAbove(slice, place)
                    val card = measurable.measure(constraints)
                    layout(card.width, card.height - above - rowsBelow(slice, place)) { card.place(0, -above) }
                }
                .then(look.modifier)
                .then(if (look.shadowElevation > 0.dp) Modifier.shadow(look.shadowElevation, shape, clip = false) else Modifier)
                .then(if (look.border == null) Modifier else Modifier.border(look.border, shape))
                .background(color, shape)
                .clip(shape)
                .layout { measurable, constraints ->
                    val above = rowsAbove(slice, place)
                    val row = measurable.measure(constraints)
                    layout(row.width, above + row.height + rowsBelow(slice, place)) { row.place(0, above) }
                }
                .padding(
                    start = sidePadding,
                    end = sidePadding,
                    top = if (slice.top) CARD_PADDING else 0.dp,
                    bottom = if (slice.bottom) CARD_PADDING else CARD_ROW_GAP
                )
                .then(if (jumpKey == null) Modifier else Modifier.settingsJumpRow(jumpKey)),
            verticalArrangement = Arrangement.spacedBy(CARD_ROW_GAP),
            content = content
        )
    }
}

private fun Density.rowsAbove(slice: CardSlice, place: CardPlace?): Int =
    if (slice.top) 0 else place?.above(UNSEEN_ROW_HEIGHT.roundToPx()) ?: UNSEEN_ROW_HEIGHT.roundToPx()

private fun Density.rowsBelow(slice: CardSlice, place: CardPlace?): Int =
    if (slice.bottom) 0 else place?.below(UNSEEN_ROW_HEIGHT.roundToPx()) ?: UNSEEN_ROW_HEIGHT.roundToPx()

/** Cuts the card where the next row goes on with it; its own edges stay free, for shadows drawn outside them. */
private fun Modifier.cutAtOpenEdges(slice: CardSlice): Modifier = drawWithContent {
    val free = size.width
    clipRect(
        left = -free,
        top = if (slice.top) -free else 0f,
        right = size.width + free,
        bottom = if (slice.bottom) size.height + free else size.height
    ) { this@drawWithContent.drawContent() }
}

/**
 * Where a row is in its card: the card's rows and the heights they had when last on screen. Rows not seen yet
 * count as an average one. All rows on screen use the same numbers, so the pieces of the card always meet.
 */
internal class CardPlace(private val rows: List<String>, private val index: Int, private val heights: MutableMap<String, Int>) {
    fun record(height: Int) {
        heights[rows[index]] = height
    }

    fun above(unseen: Int): Int = sum(0, index, unseen)

    fun below(unseen: Int): Int = sum(index + 1, rows.size, unseen)

    private fun sum(from: Int, to: Int, unseen: Int): Int {
        val seen = rows.mapNotNull { heights[it] }
        val average = if (seen.isEmpty()) unseen else seen.sum() / seen.size
        var sum = 0
        for (i in from until to) sum += heights[rows[i]] ?: average
        return sum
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
    val env: E,
    private val rowHeights: MutableMap<String, Int>
) {
    /** [rowHeights] has to outlive the list's updates: it is what the rows know of each other, see [CardPlace]. */
    constructor(list: LazyListScope, env: E, rowHeights: MutableMap<String, Int> = HashMap()) : this(list, null, env, rowHeights)

    private var blocks = 0

    /**
     * A section: its title and a card with [rows]; only rows added by [rows] exist. A [heading] is shown
     * in place of [title], which then only tells the search where the rows are.
     */
    fun section(
        key: String,
        @StringRes title: Int,
        heading: (@Composable () -> String)? = null,
        rows: SectionRows<E>.() -> Unit
    ) {
        val added = SectionRows(env, withHidden = outline != null).apply(rows).rows
        gap(key)
        val terms = if (heading == null) arrayOf(searchAs(title)) else NO_TERMS
        item("$key$SECTION_TITLE_KEY", "settings-section-title", title, terms = terms) {
            SettingsSectionTitle(heading?.invoke() ?: stringResource(title))
        }
        if (added.none { it.shown }) {
            item("$key:empty", "settings-card-empty", title) { SettingsCardSlice(CardSlice.Whole) {} }
        }
        val shown = added.size // the list never gets hidden rows, so this is what is on screen
        val keys = added.map { "$key:${it.key}" }
        added.forEachIndexed { index, row ->
            val slice = CardSlice.of(index, shown)
            val itemKey = keys[index]
            val place = CardPlace(keys, index, rowHeights)
            item(itemKey, row.contentType, title, row.shown, row.shownBy?.let { "$key:$it" }, row.terms) {
                SettingsCardSlice(slice, jumpKey = itemKey, place = place) { row.content(env) }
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
            ArrayList<SettingsOutlineItem>().also { SettingsListBuilder(null, it, env, HashMap()).build() }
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
    private val absent = (env as? RowsAbsent)?.absentRows.orEmpty()
    private var hidden = false
    private var shownBy: String? = null

    /** A row; [terms] is what the search finds it by (none for a plain note). */
    fun row(
        key: String,
        vararg terms: SearchTerms,
        contentType: Any = "settings-row",
        content: @Composable E.() -> Unit
    ) {
        if (key in absent) return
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

/** A row's height before any row of its card was on screen. */
private val UNSEEN_ROW_HEIGHT = 80.dp
private val SECTION_TITLE_GAP = 10.dp

/** The gap between a tab's sections (the spacing of the column a tab used to be). */
internal val BLOCK_GAP = 14.dp
