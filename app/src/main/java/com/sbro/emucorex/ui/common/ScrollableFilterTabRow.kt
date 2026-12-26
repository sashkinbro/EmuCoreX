// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.common

import com.sbro.emucorex.core.LocalTvUiEnvironment
import androidx.compose.foundation.gestures.animateScrollBy
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import com.sbro.emucorex.ui.theme.style.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.activity.compose.BackHandler
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.focus.onFocusChanged
import com.sbro.emucorex.tv.LocalPageFocused
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import kotlin.math.abs

/** Shared top-level tab presentation used by settings and feature hubs. */
@Composable
fun <T> ScrollableFilterTabRow(
    tabs: List<T>,
    selectedTab: T,
    onSelected: (T) -> Unit,
    key: (T) -> Any,
    label: @Composable (T) -> String,
    icon: (T) -> ImageVector,
    selectedTabFocusRequester: FocusRequester? = null,
    horizontalContentPadding: Dp = ScreenHorizontalPadding,
    verticalPadding: Dp = 6.dp,
    compact: Boolean = false,
    modifier: Modifier = Modifier
) {
    val listState = rememberLazyListState()
    val rtl = androidx.compose.ui.platform.LocalLayoutDirection.current == androidx.compose.ui.unit.LayoutDirection.Rtl
    LaunchedEffect(selectedTab, tabs) {
        val selectedIndex = tabs.indexOf(selectedTab).coerceAtLeast(0)
        var selectedItem = listState.layoutInfo.visibleItemsInfo.firstOrNull { it.index == selectedIndex }
        if (selectedItem == null) {
            listState.scrollToItem(selectedIndex)
            withFrameNanos { }
            selectedItem = listState.layoutInfo.visibleItemsInfo.firstOrNull { it.index == selectedIndex }
        }
        selectedItem?.let { item ->
            val layoutInfo = listState.layoutInfo
            val viewportCenter = (layoutInfo.viewportStartOffset + layoutInfo.viewportEndOffset) / 2f
            val itemCenter = item.offset + item.size / 2f
            val delta = itemCenter - viewportCenter
            if (abs(delta) > 1f) listState.animateScrollBy(delta)
        }
    }

    // On a TV, Back climbs from deep in a tab to the tabs first.
    var inTabs by remember { mutableStateOf(false) }
    if (selectedTabFocusRequester != null) {
        BackHandler(enabled = LocalPageFocused.current && !inTabs) { selectedTabFocusRequester.requestFocus() }
    }
    LazyRow(
        state = listState,
        modifier = modifier
            .onFocusChanged { inTabs = it.hasFocus }
            .followSelected(selectedTab, selectedTabFocusRequester)
            .fillMaxWidth()
            .padding(vertical = verticalPadding)
            .scrollEdgeFade(
                fadeStart = { if (rtl) listState.canScrollForward else listState.canScrollBackward },
                fadeEnd = { if (rtl) listState.canScrollBackward else listState.canScrollForward }
            )
            .tvFocusGroup(),
        contentPadding = PaddingValues(horizontal = horizontalContentPadding),
        horizontalArrangement = Arrangement.spacedBy(if (compact) 6.dp else 8.dp)
    ) {
        items(items = tabs, key = key) { tab ->
            val focusModifier = if (tab == selectedTab && selectedTabFocusRequester != null) {
                Modifier.focusRequester(selectedTabFocusRequester)
            } else {
                Modifier
            }
            FilterChip(
                modifier = focusModifier
                    .then(if (compact) Modifier.heightIn(min = 34.dp) else Modifier),
                selected = selectedTab == tab,
                onClick = { onSelected(tab) },
                colors = premiumFilterChipColors(),
                label = {
                    Text(
                        label(tab),
                        style = if (compact) MaterialTheme.typography.labelMedium else MaterialTheme.typography.labelLarge
                    )
                },
                leadingIcon = {
                    Icon(
                        imageVector = icon(tab),
                        contentDescription = null,
                        modifier = Modifier.size(16.dp)
                    )
                }
            )
        }
    }
}

/** On a TV the focus in a row of tabs goes along when the shoulder buttons of a gamepad change the tab. */
@Composable
internal fun Modifier.followSelected(selected: Any?, selectedFocusRequester: FocusRequester?): Modifier {
    if (!LocalTvUiEnvironment.current.enabled || selectedFocusRequester == null) return this
    var inside by remember { mutableStateOf(false) }
    LaunchedEffect(selected) {
        // The row may still be scrolling the tab into view.
        repeat(20) {
            if (!inside) return@LaunchedEffect
            withFrameNanos { }
            if (runCatching { selectedFocusRequester.requestFocus() }.getOrDefault(false)) return@LaunchedEffect
        }
    }
    return onFocusChanged { inside = it.hasFocus }
}

/**
 * Fades the row's edges while more tabs are hidden past them, so a tab cut by the screen edge
 * reads as "scroll for more" instead of a clipped label.
 */
internal fun Modifier.scrollEdgeFade(
    fadeStart: () -> Boolean,
    fadeEnd: () -> Boolean,
    width: Dp = 32.dp
): Modifier = this
    .graphicsLayer { compositingStrategy = CompositingStrategy.Offscreen }
    .drawWithContent {
        drawContent()
        val fade = width.toPx().coerceAtMost(size.width / 3f)
        if (fadeStart()) {
            drawRect(
                brush = Brush.horizontalGradient(0f to Color.Transparent, 1f to Color.Black, startX = 0f, endX = fade),
                size = size.copy(width = fade),
                blendMode = BlendMode.DstIn
            )
        }
        if (fadeEnd()) {
            drawRect(
                brush = Brush.horizontalGradient(0f to Color.Black, 1f to Color.Transparent, startX = size.width - fade, endX = size.width),
                topLeft = androidx.compose.ui.geometry.Offset(size.width - fade, 0f),
                size = size.copy(width = fade),
                blendMode = BlendMode.DstIn
            )
        }
    }
