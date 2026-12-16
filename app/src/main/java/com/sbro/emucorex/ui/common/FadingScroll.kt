package com.sbro.emucorex.ui.common

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.gestures.FlingBehavior
import androidx.compose.foundation.gestures.ScrollableDefaults
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp

/**
 * Drop-in [LazyRow] whose edges fade out while there is more to scroll that way, so a clipped strip
 * reads as scrollable instead of cut off. Same parameters as [LazyRow].
 */
@Composable
fun FadingLazyRow(
    modifier: Modifier = Modifier,
    state: LazyListState = rememberLazyListState(),
    contentPadding: PaddingValues = PaddingValues(0.dp),
    reverseLayout: Boolean = false,
    horizontalArrangement: Arrangement.Horizontal = if (!reverseLayout) Arrangement.Start else Arrangement.End,
    verticalAlignment: Alignment.Vertical = Alignment.Top,
    flingBehavior: FlingBehavior = ScrollableDefaults.flingBehavior(),
    userScrollEnabled: Boolean = true,
    content: LazyListScope.() -> Unit
) {
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    // The fade is drawn in screen space: in RTL (or reversed) the "backward" end is on the right.
    val flipped = rtl != reverseLayout
    LazyRow(
        modifier = modifier.scrollEdgeFade(
            fadeStart = { if (flipped) state.canScrollForward else state.canScrollBackward },
            fadeEnd = { if (flipped) state.canScrollBackward else state.canScrollForward }
        ),
        state = state,
        contentPadding = contentPadding,
        reverseLayout = reverseLayout,
        horizontalArrangement = horizontalArrangement,
        verticalAlignment = verticalAlignment,
        flingBehavior = flingBehavior,
        userScrollEnabled = userScrollEnabled,
        content = content
    )
}

/** [horizontalScroll] with the same edge fade as [FadingLazyRow]. */
@Composable
fun Modifier.fadingHorizontalScroll(state: ScrollState, enabled: Boolean = true): Modifier {
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    return this
        .scrollEdgeFade(
            fadeStart = { if (rtl) state.canScrollForward else state.canScrollBackward },
            fadeEnd = { if (rtl) state.canScrollBackward else state.canScrollForward }
        )
        .horizontalScroll(state, enabled)
}
