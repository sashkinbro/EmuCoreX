// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import androidx.annotation.StringRes
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.ScrollableState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.ui.common.CollapsingHeaderLayout
import com.sbro.emucorex.ui.common.CollapsingHeaderState
import com.sbro.emucorex.ui.common.FadingLazyVerticalGrid
import com.sbro.emucorex.ui.common.PagedTabStrip
import com.sbro.emucorex.ui.common.PagedTabsState
import com.sbro.emucorex.ui.common.SwipedPageList
import com.sbro.emucorex.ui.common.SwipedPages
import com.sbro.emucorex.ui.common.StickyTabHeader
import com.sbro.emucorex.ui.common.cardOutline
import com.sbro.emucorex.ui.common.rememberDebouncedClick
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Surface

/** How the settings are laid out: tabs to swipe between, or a list of sections to open. */
enum class SettingsLook(val preferenceValue: Int) {
    TABS(0),
    SECTIONS(1);

    companion object {
        fun of(value: Int) = entries.firstOrNull { it.preferenceValue == value } ?: TABS
    }
}

/** Which part of the settings is open and how far it is scrolled, in either look. */
@Stable
internal class SettingsPagesState(
    open: SettingsTab,
    scroll: IntArray?,
    barGone: Float,
    sectionOpen: Boolean,
    /** Whether another screen led to the open section: Back returns to that screen, not to the list. */
    var openedDirectly: Boolean
) {
    val tabs = PagedTabsState(SettingsTab.entries, open, scroll)
    val bar = CollapsingHeaderState(barGone)
    val sections = LazyGridState()

    /** In the list of sections: whether one of them is open. */
    var sectionOpen by mutableStateOf(sectionOpen)

    companion object {
        val Saver = Saver<SettingsPagesState, ArrayList<Any>>(
            save = { state ->
                val open = state.tabs.aimedAt
                val list = state.tabs.list(open)
                arrayListOf(
                    open.name,
                    list.firstVisibleItemIndex,
                    list.firstVisibleItemScrollOffset,
                    state.bar.gone,
                    state.sectionOpen,
                    state.openedDirectly
                )
            },
            restore = { saved ->
                SettingsPagesState(
                    open = SettingsTab.entries.firstOrNull { it.name == saved[0] } ?: SettingsTab.General,
                    scroll = intArrayOf(saved[1] as Int, saved[2] as Int),
                    barGone = saved[3] as Float,
                    sectionOpen = saved[4] as Boolean,
                    openedDirectly = saved[5] as Boolean
                )
            }
        )
    }
}

/** [direct]: another screen led to [open], so in the list of sections it is open from the start. */
@Composable
internal fun rememberSettingsPagesState(open: SettingsTab, direct: Boolean): SettingsPagesState =
    rememberSaveable(open, direct, saver = SettingsPagesState.Saver) {
        SettingsPagesState(open, scroll = null, barGone = 0f, sectionOpen = direct, openedDirectly = direct)
    }

private enum class SettingsView { Pages, Sections }

/** The settings on a phone or a tablet: the bar, the strip of tabs, and what is open below them. */
@Composable
internal fun SettingsPages(
    state: SettingsPagesState,
    look: SettingsLook,
    env: SettingsTabEnv,
    rowHeights: MutableMap<String, Int>,
    jump: SettingsJump?,
    onTab: (SettingsTab) -> Unit,
    onOpenSection: (SettingsTab) -> Unit,
    swipe: Boolean,
    focusRequester: FocusRequester,
    bottomInset: Dp,
    modifier: Modifier = Modifier,
    topBar: @Composable () -> Unit
) {
    val tabs = state.tabs
    val view = if (look == SettingsLook.SECTIONS && !state.sectionOpen) SettingsView.Sections else SettingsView.Pages
    LaunchedEffect(tabs) { snapshotFlow { tabs.settled }.collect(tabs::rewindOthers) }

    CollapsingHeaderLayout(
        state = state.bar,
        list = {
            val list: ScrollableState = when (view) {
                SettingsView.Sections -> state.sections
                SettingsView.Pages -> tabs.list(tabs.current)
            }
            list
        },
        modifier = modifier,
        // In a section opened from the list the bar is the way back to it.
        keepBar = look == SettingsLook.SECTIONS && view == SettingsView.Pages,
        bar = topBar,
        strip = {
            if (look == SettingsLook.TABS) {
                StickyTabHeader(showDivider = state.bar.pinned) {
                    PagedTabStrip(
                        state = tabs,
                        onSelected = onTab,
                        label = SettingsTab::label,
                        icon = SettingsTab::icon,
                        selectedTabFocusRequester = focusRequester
                    )
                }
            }
        },
        pages = {
            AnimatedContent(
                targetState = view,
                transitionSpec = {
                    val deeper = targetState == SettingsView.Pages
                    (fadeIn(tween(220, delayMillis = 60)) + scaleIn(tween(280), if (deeper) 0.95f else 1.04f)) togetherWith
                        (fadeOut(tween(120)) + scaleOut(tween(200), if (deeper) 1.04f else 0.95f))
                },
                label = "settings-view"
            ) { shown ->
                when (shown) {
                    SettingsView.Sections -> SettingsSectionList(state, onOpenSection, focusRequester, bottomInset)
                    SettingsView.Pages -> SwipedPages(tabs, swipe) { tab, pageModifier ->
                        CompositionLocalProvider(LocalSettingsJump provides jump?.takeIf { it.tab == tab }) {
                            SettingsPage(tab, tabs.list(tab), env, rowHeights, bottomInset, pageModifier)
                        }
                    }
                }
            }
        }
    )
}

/** One tab. Only the rows on the screen are composed. */
@Composable
private fun SettingsPage(
    tab: SettingsTab,
    list: LazyListState,
    env: SettingsTabEnv,
    rowHeights: MutableMap<String, Int>,
    bottomInset: Dp,
    modifier: Modifier = Modifier
) {
    SwipedPageList(list, modifier) {
        item(key = "settings-content-top") { Spacer(modifier = Modifier.height(SETTINGS_PAGE_TOP)) }
        SettingsListBuilder(this, env, rowHeights).tab(tab)
        item(key = "settings-content-bottom") {
            Spacer(modifier = Modifier.imePadding().height(24.dp + bottomInset))
        }
    }
}

/** What the search has found, as list items; nothing while the search is still being made. */
internal fun androidx.compose.foundation.lazy.LazyListScope.settingsSearchHits(
    hits: List<SettingsSearchHit>?,
    rowHeights: MutableMap<String, Int>,
    onOpen: (SettingsSearchEntry) -> Unit
) {
    if (hits == null) return
    item(key = "settings-search-title") {
        SettingsSectionTitle(
            stringResource(R.string.settings_search_results_title) + if (hits.isEmpty()) "" else " · ${hits.size}"
        )
    }
    if (hits.isEmpty()) {
        item(key = "settings-search-empty") {
            SettingsCardSlice(CardSlice.Whole) { SettingsSearchEmpty() }
        }
    }
    val hitKeys = hits.map { "settings-search:${it.entry.id}" }
    itemsIndexed(
        hits,
        key = { index, _ -> hitKeys[index] },
        contentType = { _, _ -> "settings-search-hit" }
    ) { index, hit ->
        SettingsCardSlice(CardSlice.of(index, hits.size), place = CardPlace(hitKeys, index, rowHeights)) {
            SettingsSearchResult(hit, onOpen = onOpen)
        }
    }
}

/** The other look: every section as a card that says what is in it. */
@Composable
private fun SettingsSectionList(
    state: SettingsPagesState,
    onOpen: (SettingsTab) -> Unit,
    focusRequester: FocusRequester,
    bottomInset: Dp
) {
    FadingLazyVerticalGrid(
        columns = GridCells.Adaptive(300.dp),
        state = state.sections,
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(
            start = ScreenHorizontalPadding,
            end = ScreenHorizontalPadding,
            top = SETTINGS_PAGE_TOP,
            bottom = 24.dp + bottomInset
        ),
        verticalArrangement = Arrangement.spacedBy(10.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        items(state.tabs.tabs, key = { it.name }) { tab ->
            SettingsSectionCard(
                tab = tab,
                onClick = { onOpen(tab) },
                modifier = if (tab == state.tabs.current) Modifier.focusRequester(focusRequester) else Modifier
            )
        }
    }
}

@Composable
private fun SettingsSectionCard(tab: SettingsTab, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val colors = MaterialTheme.colorScheme
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(20.dp),
        color = colors.surface,
        tonalElevation = 2.dp,
        border = cardOutline(),
        onClick = rememberDebouncedClick(onClick = onClick)
    ) {
        Row(
            modifier = Modifier.heightIn(min = 84.dp).padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(48.dp)
                    .clip(neonShape(16.dp))
                    .background(colors.primary.copy(alpha = 0.12f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(tab.icon(), contentDescription = null, tint = colors.primary, modifier = Modifier.size(26.dp))
            }
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = tab.label(),
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                    color = colors.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = stringResource(tab.about),
                    style = MaterialTheme.typography.bodyMedium,
                    color = colors.onSurfaceVariant,
                    maxLines = 2,
                    minLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
            }
            Icon(
                Icons.AutoMirrored.Rounded.KeyboardArrowRight,
                contentDescription = null,
                tint = colors.onSurfaceVariant.copy(alpha = 0.7f)
            )
        }
    }
}

/** What a section holds, in a few words. */
@get:StringRes
private val SettingsTab.about: Int
    get() = when (this) {
        SettingsTab.General -> R.string.settings_section_general_desc
        SettingsTab.Graphics -> R.string.settings_section_graphics_desc
        SettingsTab.DualScreen -> R.string.settings_section_dual_screen_desc
        SettingsTab.Controls -> R.string.settings_section_controls_desc
        SettingsTab.Emulation -> R.string.settings_section_emulation_desc
        SettingsTab.Audio -> R.string.settings_section_audio_desc
        SettingsTab.Fixes -> R.string.settings_section_fixes_desc
        SettingsTab.Library -> R.string.settings_section_library_desc
        SettingsTab.Network -> R.string.settings_section_network_desc
        SettingsTab.Customization -> R.string.settings_section_customization_desc
        SettingsTab.GameMenu -> R.string.settings_section_game_menu_desc
        SettingsTab.Updates -> R.string.settings_section_updates_desc
        SettingsTab.Pro -> R.string.settings_section_pro_desc
        SettingsTab.Arcade -> R.string.settings_section_arcade_desc
        SettingsTab.About -> R.string.settings_section_about_desc
    }

/** The gap under the strip, and the list items above a page's own. */
internal val SETTINGS_PAGE_TOP = 12.dp
internal const val SETTINGS_ITEMS_ABOVE_PAGE = 1
