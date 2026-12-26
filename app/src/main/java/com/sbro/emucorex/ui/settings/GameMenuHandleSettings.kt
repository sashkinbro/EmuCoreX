// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.common.tvChosen
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Menu
import androidx.compose.material.icons.rounded.Opacity
import androidx.compose.material.icons.rounded.PhotoSizeSelectSmall
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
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
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.QuickDockActionId
import com.sbro.emucorex.data.QuickDockConfig
import com.sbro.emucorex.data.QuickDockEntry
import com.sbro.emucorex.ui.common.focusFrame
import com.sbro.emucorex.ui.emulation.quickDockIcon
import com.sbro.emucorex.ui.emulation.quickDockLabel
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.emulation.GameMenuHandleGlyph
import com.sbro.emucorex.ui.emulation.GameMenuHandleLook
import com.sbro.emucorex.ui.emulation.rememberGameMenuHandleSkin
import com.sbro.emucorex.ui.store.StoreEntryButton
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.TextButton
import kotlinx.coroutines.launch
import kotlin.math.roundToInt
import com.sbro.emucorex.data.store.StoreHandleSkins
import com.sbro.emucorex.data.store.StoreKind
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.foundation.layout.width
import androidx.compose.ui.AbsoluteAlignment

private val HandleStyleNames = listOf(
    AppPreferences.GAME_MENU_HANDLE_STYLE_PILL to R.string.game_menu_handle_style_pill,
    AppPreferences.GAME_MENU_HANDLE_STYLE_GLASS to R.string.game_menu_handle_style_glass,
    AppPreferences.GAME_MENU_HANDLE_STYLE_NEON to R.string.game_menu_handle_style_neon,
    AppPreferences.GAME_MENU_HANDLE_STYLE_TAB to R.string.game_menu_handle_style_tab,
    AppPreferences.GAME_MENU_HANDLE_STYLE_DOTS to R.string.game_menu_handle_style_dots
)

/** The game-menu edge handle: on/off, then style (with live previews), side, size, opacity and position. */
@Composable
internal fun GameMenuEdgeHandleToggle() {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val scope = rememberCoroutineScope()
    val enabled by preferences.gameMenuEdgeHandle.collectAsState(initial = true)
    val style by preferences.gameMenuHandleStyle.collectAsState(initial = AppPreferences.GAME_MENU_HANDLE_STYLE_PILL)
    val size by preferences.gameMenuHandleSize.collectAsState(initial = AppPreferences.DEFAULT_GAME_MENU_HANDLE_SIZE)
    val opacity by preferences.gameMenuHandleOpacity.collectAsState(initial = AppPreferences.DEFAULT_GAME_MENU_HANDLE_OPACITY)
    val left by preferences.gameMenuHandleLeft.collectAsState(initial = false)
    val gestures by preferences.gameMenuHandleGestures.collectAsState(initial = AppPreferences.GAME_MENU_HANDLE_GESTURES_TAP_DOCK)
    val dockEntries by preferences.quickDockActions.collectAsState(initial = QuickDockConfig.DEFAULT)
    val position by preferences.gameMenuHandlePosition.collectAsState(initial = AppPreferences.DEFAULT_GAME_MENU_HANDLE_POSITION)
    val skinId by preferences.gameMenuHandleSkin.collectAsState(initial = HUB_ID_UNKNOWN)
    val hubSkins = rememberHubChoices(StoreKind.HANDLE) { app, id -> StoreHandleSkins.load(app, id) }
    val chooseHubItem = rememberHubChooser()

    ToggleItem(
        icon = Icons.Rounded.Menu,
        title = stringResource(R.string.game_menu_edge_handle),
        subtitle = stringResource(R.string.game_menu_edge_handle_desc),
        checked = enabled,
        onCheckedChange = { scope.launch { preferences.setGameMenuEdgeHandle(it) } },
        helpText = stringResource(R.string.game_menu_edge_handle_help)
    )
    if (!enabled) return

    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = stringResource(R.string.game_menu_handle_style),
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
            modifier = Modifier.settingsJumpAnchor(stringResource(R.string.game_menu_handle_style)).padding(horizontal = 16.dp)
        )
        FadingLazyRow(
            modifier = Modifier.fillMaxWidth().tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            // An applied Store skin replaces the built-in styles; picking a style switches back to it.
            items(hubSkins.orEmpty()) { hubSkin ->
                val skin = rememberGameMenuHandleSkin(hubSkin.id)
                HandleStylePreview(
                    look = skin?.let {
                        GameMenuHandleLook(style = style, sizePercent = size, opacityPercent = opacity, left = left, skin = it)
                    },
                    label = hubSkin.name,
                    selected = hubSkin.id == skinId,
                    onClick = { chooseHubItem(hubSkin, null) }
                )
            }
            items(HandleStyleNames) { (value, label) ->
                HandleStylePreview(
                    look = GameMenuHandleLook(style = value, sizePercent = size, opacityPercent = opacity, left = left),
                    label = stringResource(label),
                    selected = hubSkins.selectedValue(skinId, builtIn = value) == value && value == style,
                    onClick = {
                        scope.launch {
                            preferences.setGameMenuHandleStyle(value)
                            preferences.setGameMenuHandleSkin(null)
                        }
                    }
                )
            }
        }
        StoreEntryButton(tab = "gamemenu")
    }
    ChoiceSection(
        title = stringResource(R.string.game_menu_handle_gestures),
        options = listOf(
            AppPreferences.GAME_MENU_HANDLE_GESTURES_TAP_DOCK to stringResource(R.string.game_menu_handle_gestures_tap_dock),
            AppPreferences.GAME_MENU_HANDLE_GESTURES_PULL_DOCK to stringResource(R.string.game_menu_handle_gestures_pull_dock),
            AppPreferences.GAME_MENU_HANDLE_GESTURES_MENU_ONLY to stringResource(R.string.game_menu_handle_gestures_menu_only),
            AppPreferences.GAME_MENU_HANDLE_GESTURES_DOCK_ONLY to stringResource(R.string.game_menu_handle_gestures_dock_only)
        ),
        selectedValue = gestures,
        onSelect = { scope.launch { preferences.setGameMenuHandleGestures(it) } },
        helpText = stringResource(R.string.game_menu_handle_gestures_help)
    )
    if (gestures != AppPreferences.GAME_MENU_HANDLE_GESTURES_MENU_ONLY) {
        QuickDockActionsEditor(
            entries = dockEntries,
            menuLocked = gestures == AppPreferences.GAME_MENU_HANDLE_GESTURES_DOCK_ONLY,
            onChange = { scope.launch { preferences.setQuickDockActions(it) } }
        )
    }
    ChoiceSection(
        title = stringResource(R.string.game_menu_handle_side),
        options = listOf(
            0 to stringResource(R.string.game_menu_handle_side_right),
            1 to stringResource(R.string.game_menu_handle_side_left)
        ),
        selectedValue = if (left) 1 else 0,
        onSelect = { scope.launch { preferences.setGameMenuHandleLeft(it == 1) } },
        helpText = stringResource(R.string.help_input_handle_side)
    )
    SliderItem(
        icon = Icons.Rounded.PhotoSizeSelectSmall,
        title = stringResource(R.string.game_menu_handle_size),
        subtitle = "$size%",
        value = size.toFloat(),
        range = AppPreferences.MIN_GAME_MENU_HANDLE_SIZE.toFloat()..AppPreferences.MAX_GAME_MENU_HANDLE_SIZE.toFloat(),
        steps = (AppPreferences.MAX_GAME_MENU_HANDLE_SIZE - AppPreferences.MIN_GAME_MENU_HANDLE_SIZE) / 10 - 1,
        onValueChange = { scope.launch { preferences.setGameMenuHandleSize((it / 10f).roundToInt() * 10) } },
        helpText = stringResource(R.string.help_input_handle_size),
        onResetToDefault = { scope.launch { preferences.setGameMenuHandleSize(AppPreferences.DEFAULT_GAME_MENU_HANDLE_SIZE) } }
    )
    SliderItem(
        icon = Icons.Rounded.Opacity,
        title = stringResource(R.string.game_menu_handle_opacity),
        subtitle = "$opacity%",
        value = opacity.toFloat(),
        range = AppPreferences.MIN_GAME_MENU_HANDLE_OPACITY.toFloat()..AppPreferences.MAX_GAME_MENU_HANDLE_OPACITY.toFloat(),
        steps = (AppPreferences.MAX_GAME_MENU_HANDLE_OPACITY - AppPreferences.MIN_GAME_MENU_HANDLE_OPACITY) / 5 - 1,
        onValueChange = { scope.launch { preferences.setGameMenuHandleOpacity((it / 5f).roundToInt() * 5) } },
        helpText = stringResource(R.string.help_input_handle_opacity),
        onResetToDefault = { scope.launch { preferences.setGameMenuHandleOpacity(AppPreferences.DEFAULT_GAME_MENU_HANDLE_OPACITY) } }
    )
    Column(modifier = Modifier.padding(horizontal = 16.dp)) {
        Text(
            text = stringResource(R.string.game_menu_handle_move_hint),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
        if (position != AppPreferences.DEFAULT_GAME_MENU_HANDLE_POSITION) {
            TextButton(onClick = {
                scope.launch { preferences.setGameMenuHandlePosition(AppPreferences.DEFAULT_GAME_MENU_HANDLE_POSITION) }
            }) { Text(stringResource(R.string.game_menu_handle_reset_position)) }
        }
    }
}

/** A tiny "game screen" with the handle drawn on its edge, so each style can be judged before choosing it. */
@Composable
private fun HandleStylePreview(
    /** Null while its pictures are being read: the card stays empty. */
    look: GameMenuHandleLook?,
    label: String,
    selected: Boolean,
    onClick: () -> Unit
) {
    val scheme = MaterialTheme.colorScheme
    val shape = neonShape(16.dp)
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Surface(
            modifier = Modifier
                .size(width = 76.dp, height = 96.dp)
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
                    .background(
                        Brush.linearGradient(listOf(Color(0xFF1B2433), Color(0xFF0B0E14), Color(0xFF1E1A2B)))
                    ),
                contentAlignment = if (look?.left == true) AbsoluteAlignment.CenterLeft else AbsoluteAlignment.CenterRight
            ) {
                // Previews draw at a fixed size so the cards stay comparable; the size slider still shows live.
                if (look != null) GameMenuHandleGlyph(look = look.copy(sizePercent = look.sizePercent.coerceAtMost(110)), progress = 0f)
            }
        }
        Text(
            text = label,
            style = MaterialTheme.typography.labelMedium,
            color = if (selected) scheme.primary else scheme.onSurfaceVariant,
            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
            textAlign = TextAlign.Center,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.width(76.dp)
        )
    }
}

/** Which buttons the quick-actions dock shows and in what order. */
@Composable
private fun QuickDockActionsEditor(
    entries: List<QuickDockEntry>,
    menuLocked: Boolean,
    onChange: (List<QuickDockEntry>) -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = stringResource(R.string.game_dock_actions_title),
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
            modifier = Modifier.settingsJumpAnchor(stringResource(R.string.game_dock_actions_title)).padding(horizontal = 16.dp)
        )
        val enabledCount = entries.count { it.enabled }
        Text(
            text = stringResource(R.string.game_dock_actions_desc),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(horizontal = 16.dp)
        )
        Text(
            text = stringResource(R.string.game_dock_actions_count, enabledCount, QuickDockConfig.MAX_VISIBLE),
            style = MaterialTheme.typography.labelMedium,
            color = if (enabledCount >= QuickDockConfig.MAX_VISIBLE) MaterialTheme.colorScheme.primary
            else MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(horizontal = 16.dp)
        )
        entries.forEachIndexed { index, entry ->
            // With "quick actions only" the dock is the handle's only way to the menu, so it stays.
            val locked = menuLocked && entry.id == QuickDockActionId.MENU
            GameMenuEditorRow(
                icon = quickDockIcon(entry.id),
                title = quickDockLabel(entry.id),
                visible = entry.enabled || locked,
                required = locked || (entry.enabled && enabledCount <= 1),
                canMoveUp = index > 0,
                canMoveDown = index < entries.lastIndex,
                onVisibleChange = { onChange(QuickDockConfig.setEnabled(entries, entry.id, it)) },
                onMoveUp = { onChange(QuickDockConfig.move(entries, index, -1)) },
                onMoveDown = { onChange(QuickDockConfig.move(entries, index, 1)) },
                // A sixth button cannot be switched on; turn another one off first.
                switchEnabled = entry.enabled || enabledCount < QuickDockConfig.MAX_VISIBLE
            )
        }
        if (entries != QuickDockConfig.DEFAULT) {
            TextButton(
                onClick = { onChange(QuickDockConfig.DEFAULT) },
                modifier = Modifier.padding(horizontal = 8.dp)
            ) { Text(stringResource(R.string.game_dock_actions_reset)) }
        }
    }
}
