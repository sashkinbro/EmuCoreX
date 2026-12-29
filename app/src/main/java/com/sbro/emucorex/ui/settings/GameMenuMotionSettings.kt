// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.common.tvChosen
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.AppMotion
import com.sbro.emucorex.core.MotionKind
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.GameMenuMotionSpec
import com.sbro.emucorex.data.GameMenuMotions
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.common.focusFrame
import com.sbro.emucorex.ui.emulation.enterTransition
import com.sbro.emucorex.ui.emulation.exitTransition
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Surface
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import com.sbro.emucorex.data.store.StoreKind
import com.sbro.emucorex.data.store.StoreMotions
import com.sbro.emucorex.ui.emulation.gameMenuSideIsRight

private val MotionNames = listOf(
    GameMenuMotions.SLIDE to R.string.game_menu_motion_slide,
    GameMenuMotions.FADE to R.string.game_menu_motion_fade,
    GameMenuMotions.ZOOM to R.string.game_menu_motion_zoom,
    GameMenuMotions.RISE to R.string.game_menu_motion_rise,
    GameMenuMotions.DROP to R.string.game_menu_motion_drop,
    GameMenuMotions.SPRING to R.string.game_menu_motion_spring,
    GameMenuMotions.INSTANT to R.string.game_menu_motion_instant
)

/** Settings -> Game menu: how the menu opens and closes, each choice in its own miniature. */
@Composable
internal fun GameMenuMotionPicker() {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val scope = rememberCoroutineScope()
    val choice by preferences.gameMenuMotionChoice.collectAsState(initial = GameMenuMotions.DEFAULT)
    val applied by preferences.gameMenuMotion.collectAsState(initial = GameMenuMotionSpec())
    val storeId = GameMenuMotions.storeId(choice)
    val hubMotions = rememberHubChoices(StoreKind.MOTION) { app, id -> StoreMotions.load(app, id) }
    val chooseHubItem = rememberHubChooser()

    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = stringResource(R.string.game_menu_motion),
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
            modifier = Modifier.padding(horizontal = 16.dp)
        )
        Text(
            text = stringResource(R.string.game_menu_motion_help),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(horizontal = 16.dp)
        )
        FadingLazyRow(
            modifier = Modifier.fillMaxWidth().tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            // In use from a backup, but its package is not installed here.
            if (storeId != null && hubMotions != null && hubMotions.none { it.id == storeId }) {
                item {
                    MotionPreview(spec = applied, label = stringResource(R.string.game_menu_store_item), selected = true, onClick = {})
                }
            }
            // No keys: with them the row would stay at the first built-in choice and hide the Hub ones before it.
            items(hubMotions.orEmpty()) { motion ->
                MotionPreview(
                    spec = motion.content,
                    label = motion.name,
                    selected = motion.id == storeId,
                    onClick = { chooseHubItem(motion, null) }
                )
            }
            items(MotionNames) { (key, label) ->
                MotionPreview(
                    spec = GameMenuMotions.resolve(key, null),
                    label = stringResource(label),
                    selected = storeId == null && key == choice,
                    onClick = { scope.launch { preferences.setGameMenuMotionBuiltIn(key) } }
                )
            }
        }
    }
}

/**
 * A miniature game screen. The menu panel of the chosen one keeps opening and closing with [spec], the others stand
 * open: all of them at once would only distract.
 */
@Composable
private fun MotionPreview(spec: GameMenuMotionSpec, label: String, selected: Boolean, onClick: () -> Unit) {
    val scheme = MaterialTheme.colorScheme
    val shape = neonShape(16.dp)
    var open by remember { mutableStateOf(true) }
    LaunchedEffect(spec, selected) {
        while (selected) {
            open = false
            delay(500 + (400 * AppMotion.total(MotionKind.GAME_MENU)).toLong())
            open = true
            delay(1500 + (500 * AppMotion.total(MotionKind.GAME_MENU)).toLong())
        }
        open = true
    }
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        MotionMiniature(spec = spec, open = open, selected = selected, onClick = onClick)
        Text(
            text = label,
            style = MaterialTheme.typography.labelMedium,
            color = if (selected) scheme.primary else scheme.onSurfaceVariant,
            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
            textAlign = TextAlign.Center,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.width(112.dp)
        )
    }
}

@Composable
private fun MotionMiniature(spec: GameMenuMotionSpec, open: Boolean, selected: Boolean, onClick: () -> Unit) {
    val scheme = MaterialTheme.colorScheme
    val shape = neonShape(16.dp)
        Surface(
            modifier = Modifier
                .size(width = 112.dp, height = 72.dp)
                .tvChosen(selected)
                .focusFrame(shape, outlined = selected)
                .selectable(selected = selected, role = Role.RadioButton, onClick = onClick),
            shape = shape,
            color = Color.Transparent,
            border = BorderStroke(
                if (selected) 2.dp else 1.dp,
                if (selected) scheme.primary else scheme.outlineVariant.copy(alpha = 0.6f)
            )
        ) {
            Box(
                modifier = Modifier
                    .clip(shape)
                    .background(Brush.linearGradient(listOf(Color(0xFF1B2433), Color(0xFF0B0E14), Color(0xFF1E1A2B)))),
                contentAlignment = Alignment.CenterEnd
            ) {
                AnimatedVisibility(
                    visible = open,
                    enter = spec.enterTransition(gameMenuSideIsRight()),
                    exit = spec.exitTransition(gameMenuSideIsRight()),
                    modifier = Modifier.fillMaxHeight()
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxHeight()
                            .width(46.dp)
                            .background(scheme.surface.copy(alpha = 0.94f))
                            .padding(6.dp),
                        verticalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        repeat(4) { index ->
                            Box(
                                Modifier
                                    .fillMaxWidth(if (index == 0) 1f else 0.8f)
                                    .height(7.dp)
                                    .clip(neonShape(3.dp))
                                    .background(if (index == 0) scheme.primary else scheme.onSurface.copy(alpha = 0.22f))
                            )
                        }
                    }
                }
            }
        }
}

/** Shown only while the applied theme has an animated background: lets the user keep it still. */
@Composable
internal fun LiveThemeBackgroundsToggle() {
    if (com.sbro.emucorex.ui.theme.LocalThemeExtras.current.liveBackground == null) return
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val scope = rememberCoroutineScope()
    val enabled by preferences.liveThemeBackgrounds.collectAsState(initial = true)
    ToggleItem(
        icon = Icons.Rounded.AutoAwesome,
        title = stringResource(R.string.settings_live_theme_background),
        subtitle = stringResource(R.string.settings_live_theme_background_desc),
        checked = enabled,
        onCheckedChange = { scope.launch { preferences.setLiveThemeBackgrounds(it) } },
        helpText = stringResource(R.string.settings_live_theme_background_help)
    )
}
