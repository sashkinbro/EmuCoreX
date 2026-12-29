// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.DirectionsWalk
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Keyboard
import androidx.compose.material.icons.rounded.Opacity
import androidx.compose.material.icons.rounded.SwapHoriz
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.TrackChanges
import com.sbro.emucorex.ui.common.AppMenu
import com.sbro.emucorex.ui.common.AppMenuItem
import androidx.compose.material3.Icon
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.ControlFeelOverride
import com.sbro.emucorex.data.InputRemapProfile
import com.sbro.emucorex.data.InputRemapRepository
import com.sbro.emucorex.data.PadKeys
import com.sbro.emucorex.ui.common.AppAlertDialog
import com.sbro.emucorex.ui.common.SettingsStyledDialog
import com.sbro.emucorex.ui.common.TitleWithHelp
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.FilterChip
import com.sbro.emucorex.ui.common.premiumFilterChipColors
import com.sbro.emucorex.ui.theme.neon.neonChipShape
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.TextButton
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlin.math.roundToInt

/** Settings → Controls: remaps, touch stick feel, overlay idle dimming and gamepad hotkeys. */
@Composable
internal fun ControlsRemapSettingsSection() {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context.applicationContext) }
    val scope = rememberCoroutineScope()
    var showRemap by remember { mutableStateOf(false) }
    var showHotkeys by remember { mutableStateOf(false) }
    val floatingLeft by preferences.touchStickFloatingLeft.collectAsState(initial = false)
    val floatingRight by preferences.touchStickFloatingRight.collectAsState(initial = false)
    val deadzone by preferences.touchStickDeadzone.collectAsState(initial = AppPreferences.DEFAULT_TOUCH_STICK_DEADZONE)
    val response by preferences.touchStickResponse.collectAsState(initial = AppPreferences.TOUCH_STICK_RESPONSE_LINEAR)
    val snap8 by preferences.touchStickSnap8.collectAsState(initial = false)
    val autoDim by preferences.overlayAutoDimSeconds.collectAsState(initial = AppPreferences.DEFAULT_OVERLAY_AUTO_DIM_SECONDS)
    val dimOpacity by preferences.overlayDimOpacity.collectAsState(initial = AppPreferences.DEFAULT_OVERLAY_DIM_OPACITY)
    val hotkeysEnabled by preferences.gamepadHotkeysEnabled.collectAsState(initial = false)

    SettingsSection(title = stringResource(R.string.controls_remap_section)) {
        SettingsItem(
            icon = Icons.Rounded.SwapHoriz,
            label = stringResource(R.string.controls_remap_title),
            value = stringResource(R.string.controls_remap_desc),
            onClick = { showRemap = true },
            helpText = stringResource(R.string.controls_remap_help)
        )
        if (touchSettingsShown()) ControlFeelEditor(
            feel = ControlFeelOverride(floatingLeft, floatingRight, deadzone, response, snap8, autoDim, dimOpacity),
            onChange = { next ->
                scope.launch {
                    if (next.floatingLeft != floatingLeft) preferences.setTouchStickFloatingLeft(next.floatingLeft)
                    if (next.floatingRight != floatingRight) preferences.setTouchStickFloatingRight(next.floatingRight)
                    if (next.deadzonePercent != deadzone) preferences.setTouchStickDeadzone(next.deadzonePercent)
                    if (next.response != response) preferences.setTouchStickResponse(next.response)
                    if (next.snap8 != snap8) preferences.setTouchStickSnap8(next.snap8)
                    if (next.autoDimSeconds != autoDim) preferences.setOverlayAutoDimSeconds(next.autoDimSeconds)
                    if (next.dimOpacity != dimOpacity) preferences.setOverlayDimOpacity(next.dimOpacity)
                }
            }
        )
        ToggleItem(
            icon = Icons.Rounded.Keyboard,
            title = stringResource(R.string.controls_hotkeys),
            subtitle = stringResource(R.string.controls_hotkeys_desc),
            checked = hotkeysEnabled,
            onCheckedChange = { scope.launch { preferences.setGamepadHotkeysEnabled(it) } },
            helpText = stringResource(R.string.controls_hotkeys_help)
        )
        if (hotkeysEnabled) {
            SettingsItem(
                icon = Icons.Rounded.Keyboard,
                label = stringResource(R.string.controls_hotkeys_configure),
                value = stringResource(R.string.controls_hotkeys_configure_desc),
                onClick = { showHotkeys = true }
            )
        }
    }

    if (showRemap) InputRemapDialog(gameKey = null, onDismiss = { showRemap = false })
    if (showHotkeys) HotkeysDialog(preferences = preferences, onDismiss = { showHotkeys = false })
}

/** On-screen stick feel and idle dimming; shared by Settings and the game manager. */
@Composable
private fun ControlFeelEditor(feel: ControlFeelOverride, onChange: (ControlFeelOverride) -> Unit) {
    ToggleItem(
        icon = Icons.Rounded.TouchApp,
        title = stringResource(R.string.controls_floating_left_stick),
        subtitle = stringResource(R.string.controls_floating_stick_desc),
        checked = feel.floatingLeft,
        onCheckedChange = { onChange(feel.copy(floatingLeft = it)) },
        helpText = stringResource(R.string.help_input_floating_left_stick)
    )
    ToggleItem(
        icon = Icons.Rounded.TouchApp,
        title = stringResource(R.string.controls_floating_right_stick),
        subtitle = stringResource(R.string.controls_floating_stick_desc),
        checked = feel.floatingRight,
        onCheckedChange = { onChange(feel.copy(floatingRight = it)) },
        helpText = stringResource(R.string.help_input_floating_right_stick)
    )
    SliderItem(
        icon = Icons.Rounded.TrackChanges,
        title = stringResource(R.string.controls_touch_stick_deadzone),
        subtitle = "${feel.deadzonePercent}%",
        value = feel.deadzonePercent.toFloat(),
        range = 0f..AppPreferences.MAX_TOUCH_STICK_DEADZONE.toFloat(),
        steps = AppPreferences.MAX_TOUCH_STICK_DEADZONE - 1,
        onValueChange = { onChange(feel.copy(deadzonePercent = it.roundToInt())) },
        helpText = stringResource(R.string.controls_touch_stick_deadzone_help),
        onResetToDefault = { onChange(feel.copy(deadzonePercent = AppPreferences.DEFAULT_TOUCH_STICK_DEADZONE)) }
    )
    ChoiceSection(
        title = stringResource(R.string.controls_touch_stick_response),
        options = listOf(
            AppPreferences.TOUCH_STICK_RESPONSE_LINEAR to stringResource(R.string.controls_touch_stick_response_linear),
            AppPreferences.TOUCH_STICK_RESPONSE_PRECISE to stringResource(R.string.controls_touch_stick_response_precise),
            AppPreferences.TOUCH_STICK_RESPONSE_FAST to stringResource(R.string.controls_touch_stick_response_fast)
        ),
        selectedValue = feel.response,
        onSelect = { onChange(feel.copy(response = it)) },
        helpText = stringResource(R.string.controls_touch_stick_response_help)
    )
    ToggleItem(
        icon = Icons.Rounded.Gamepad,
        title = stringResource(R.string.controls_touch_stick_snap8),
        subtitle = stringResource(R.string.controls_touch_stick_snap8_desc),
        checked = feel.snap8,
        onCheckedChange = { onChange(feel.copy(snap8 = it)) },
        helpText = stringResource(R.string.help_input_touch_stick_snap8)
    )
    ChoiceSection(
        title = stringResource(R.string.controls_overlay_auto_dim),
        options = listOf(
            0 to stringResource(R.string.controls_overlay_auto_dim_off),
            3 to stringResource(R.string.controls_seconds_value, 3),
            5 to stringResource(R.string.controls_seconds_value, 5),
            10 to stringResource(R.string.controls_seconds_value, 10)
        ),
        selectedValue = feel.autoDimSeconds,
        onSelect = { onChange(feel.copy(autoDimSeconds = it)) },
        helpText = stringResource(R.string.controls_overlay_auto_dim_help)
    )
    if (feel.autoDimSeconds > 0) {
        SliderItem(
            icon = Icons.Rounded.Opacity,
            title = stringResource(R.string.controls_overlay_dim_opacity),
            subtitle = "${feel.dimOpacity}%",
            value = feel.dimOpacity.toFloat(),
            range = AppPreferences.MIN_OVERLAY_DIM_OPACITY.toFloat()..90f,
            steps = (90 - AppPreferences.MIN_OVERLAY_DIM_OPACITY) / 5 - 1,
            onValueChange = { onChange(feel.copy(dimOpacity = (it / 5f).roundToInt() * 5)) },
            helpText = stringResource(R.string.help_input_overlay_dim_opacity)
        )
    }
}

/** Game manager entry: the selected game's own stick feel and idle dimming. */
@Composable
internal fun PerGameControlFeelItem(gameKey: String) {
    if (!touchSettingsShown()) return
    var show by remember { mutableStateOf(false) }
    val context = LocalContext.current
    val repository = remember(context) { InputRemapRepository(context.applicationContext) }
    var hasOwn by remember(gameKey) { mutableStateOf(false) }
    LaunchedEffect(gameKey, show) {
        hasOwn = withContext(Dispatchers.IO) { gameKey in repository.read().feel }
    }
    SettingsItem(
        icon = Icons.Rounded.TouchApp,
        label = stringResource(R.string.controls_feel_title),
        value = stringResource(if (hasOwn) R.string.controls_remap_game_own else R.string.controls_remap_game_global),
        onClick = { show = true }
    )
    if (show) PerGameControlFeelDialog(gameKey = gameKey, repository = repository, onDismiss = { show = false })
}

@Composable
private fun PerGameControlFeelDialog(gameKey: String, repository: InputRemapRepository, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context.applicationContext) }
    val scope = rememberCoroutineScope()
    var loaded by remember { mutableStateOf(false) }
    var feel by remember { mutableStateOf<ControlFeelOverride?>(null) }
    var globalFeel by remember { mutableStateOf(ControlFeelOverride()) }
    LaunchedEffect(gameKey) {
        globalFeel = ControlFeelOverride(
            floatingLeft = preferences.touchStickFloatingLeft.first(),
            floatingRight = preferences.touchStickFloatingRight.first(),
            deadzonePercent = preferences.touchStickDeadzone.first(),
            response = preferences.touchStickResponse.first(),
            snap8 = preferences.touchStickSnap8.first(),
            autoDimSeconds = preferences.overlayAutoDimSeconds.first(),
            dimOpacity = preferences.overlayDimOpacity.first()
        )
        feel = withContext(Dispatchers.IO) { repository.read().feel[gameKey] }
        loaded = true
    }
    // A TV dialog puts the focus on what it shows first, so it opens with its content.
    if (!loaded && LocalTvUiEnvironment.current.enabled) return
    AppAlertDialog(
        onDismissRequest = onDismiss,
        icon = { Icon(Icons.Rounded.TouchApp, contentDescription = null, tint = MaterialTheme.colorScheme.primary) },
        title = { Text(stringResource(R.string.controls_feel_title)) },
        text = {
            if (!loaded) return@AppAlertDialog
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                ToggleItem(
                    icon = Icons.Rounded.Gamepad,
                    title = stringResource(R.string.controls_feel_game_own_toggle),
                    subtitle = stringResource(R.string.controls_feel_game_own_toggle_desc),
                    checked = feel != null,
                    onCheckedChange = { own ->
                        val next = if (own) globalFeel else null
                        feel = next
                        scope.launch { repository.setGameFeel(gameKey, next) }
                    },
                    helpText = stringResource(R.string.help_input_feel_game_own)
                )
                feel?.let { current ->
                    ControlFeelEditor(feel = current, onChange = { next ->
                        feel = next
                        scope.launch { repository.setGameFeel(gameKey, next) }
                    })
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.close)) } }
    )
}

/** Game manager entry: the selected game's own remap profile (or the global one). */
@Composable
internal fun PerGameInputRemapItem(gameKey: String) {
    var show by remember { mutableStateOf(false) }
    val context = LocalContext.current
    val repository = remember(context) { InputRemapRepository(context.applicationContext) }
    var hasOwn by remember(gameKey) { mutableStateOf(false) }
    LaunchedEffect(gameKey, show) {
        hasOwn = withContext(Dispatchers.IO) { gameKey in repository.read().games }
    }
    SettingsItem(
        icon = Icons.Rounded.SwapHoriz,
        label = stringResource(R.string.controls_remap_title),
        value = stringResource(if (hasOwn) R.string.controls_remap_game_own else R.string.controls_remap_game_global),
        onClick = { show = true },
        helpText = stringResource(R.string.controls_remap_help)
    )
    if (show) InputRemapDialog(gameKey = gameKey, onDismiss = { show = false })
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun InputRemapDialog(gameKey: String?, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val repository = remember(context) { InputRemapRepository(context.applicationContext) }
    val scope = rememberCoroutineScope()
    var loaded by remember { mutableStateOf(false) }
    var useOwn by remember { mutableStateOf(gameKey == null) }
    var profile by remember { mutableStateOf(InputRemapProfile()) }
    LaunchedEffect(gameKey) {
        val store = withContext(Dispatchers.IO) { repository.read() }
        if (gameKey == null) {
            profile = store.global
        } else {
            useOwn = gameKey in store.games
            profile = store.forGame(gameKey)
        }
        loaded = true
    }
    // A TV dialog puts the focus on what it shows first, so it opens with its content.
    if (!loaded && LocalTvUiEnvironment.current.enabled) return

    fun save(next: InputRemapProfile) {
        profile = next
        scope.launch {
            if (gameKey == null) repository.setGlobal(next) else repository.setGame(gameKey, next)
        }
    }

    // Same frame as the keyboard mapping dialog: content runs edge to edge and the setting cards keep
    // their usual 16dp inset, instead of an extra dialog padding on top of it.
    SettingsStyledDialog(
        title = stringResource(R.string.controls_remap_title),
        eyebrow = stringResource(R.string.app_name),
        icon = Icons.Rounded.SwapHoriz,
        onDismissRequest = onDismiss,
        edgeToEdgeContent = true
    ) {
        if (loaded) {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    stringResource(if (gameKey == null) R.string.controls_remap_scope_global else R.string.controls_remap_scope_game),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(horizontal = ItemInset)
                )
                if (gameKey != null) {
                    ToggleItem(
                        icon = Icons.Rounded.Gamepad,
                        title = stringResource(R.string.controls_remap_game_own_toggle),
                        subtitle = stringResource(R.string.controls_remap_game_own_toggle_desc),
                        checked = useOwn,
                        onCheckedChange = { own ->
                            useOwn = own
                            scope.launch {
                                if (own) repository.setGame(gameKey, profile)
                                else {
                                    repository.setGame(gameKey, null)
                                    profile = repository.read().global
                                }
                            }
                        },
                        helpText = stringResource(R.string.help_input_remap_game_own)
                    )
                }
                if (useOwn) RemapProfileEditor(profile = profile, onChange = ::save)
            }
        }
        Row(
            modifier = Modifier.fillMaxWidth().padding(horizontal = ItemInset),
            horizontalArrangement = Arrangement.End
        ) {
            if (useOwn && !profile.isDefault) {
                TextButton(onClick = { save(InputRemapProfile()) }) { Text(stringResource(R.string.controls_remap_reset)) }
            }
            TextButton(onClick = onDismiss) { Text(stringResource(R.string.close)) }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun RemapProfileEditor(profile: InputRemapProfile, onChange: (InputRemapProfile) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        RemapGroupTitle(stringResource(R.string.controls_remap_swaps))
        ToggleItem(
            icon = Icons.Rounded.SwapHoriz,
            title = stringResource(R.string.controls_swap_confirm),
            subtitle = stringResource(R.string.controls_swap_confirm_desc),
            checked = profile.swapConfirm,
            onCheckedChange = { onChange(profile.copy(swapConfirm = it)) },
            helpText = stringResource(R.string.help_input_swap_confirm)
        )
        ToggleItem(
            icon = Icons.Rounded.SwapVert,
            title = stringResource(R.string.controls_swap_shoulders),
            subtitle = stringResource(R.string.controls_swap_shoulders_desc),
            checked = profile.swapShoulders,
            onCheckedChange = { onChange(profile.copy(swapShoulders = it)) },
            helpText = stringResource(R.string.help_input_swap_shoulders)
        )
        ToggleItem(
            icon = Icons.Rounded.SwapHoriz,
            title = stringResource(R.string.controls_swap_sticks),
            subtitle = stringResource(R.string.controls_swap_sticks_desc),
            checked = profile.swapSticks,
            onCheckedChange = { onChange(profile.copy(swapSticks = it)) },
            helpText = stringResource(R.string.help_input_swap_sticks)
        )
        ToggleItem(
            icon = Icons.Rounded.Gamepad,
            title = stringResource(R.string.controls_dpad_as_stick),
            subtitle = stringResource(R.string.controls_dpad_as_stick_desc),
            checked = profile.dpadAsLeftStick,
            onCheckedChange = { onChange(profile.copy(dpadAsLeftStick = it)) },
            helpText = stringResource(R.string.help_input_dpad_as_stick)
        )
        ToggleItem(
            icon = Icons.Rounded.Gamepad,
            title = stringResource(R.string.controls_stick_as_dpad),
            subtitle = stringResource(R.string.controls_stick_as_dpad_desc),
            checked = profile.leftStickAsDpad,
            onCheckedChange = { onChange(profile.copy(leftStickAsDpad = it)) },
            helpText = stringResource(R.string.help_input_stick_as_dpad)
        )

        RemapGroupTitle(stringResource(R.string.controls_remap_buttons), helpText = stringResource(R.string.controls_remap_help))
        Text(stringResource(if (LocalTvUiEnvironment.current.enabled) R.string.controls_remap_buttons_desc_tv else R.string.controls_remap_buttons_desc), style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(horizontal = ItemInset))
        FlowRow(
            modifier = Modifier.padding(horizontal = ItemInset),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            PadKeys.BUTTONS.forEach { source ->
                RemapRow(
                    source = source,
                    target = profile.buttonRemap[source],
                    onSelect = { target ->
                        val next = if (target == null || target == source) profile.buttonRemap - source
                        else profile.buttonRemap + (source to target)
                        onChange(profile.copy(buttonRemap = next))
                    }
                )
            }
        }

        RemapGroupTitle(stringResource(R.string.controls_turbo), helpText = stringResource(R.string.help_input_turbo))
        Text(stringResource(R.string.controls_turbo_desc), style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(horizontal = ItemInset))
        KeyChips(selected = profile.turboKeys) { key ->
            onChange(profile.copy(turboKeys = profile.turboKeys.toggle(key), toggleKeys = profile.toggleKeys - key))
        }
        if (profile.turboKeys.isNotEmpty()) {
            SliderItem(
                icon = Icons.Rounded.TouchApp,
                title = stringResource(R.string.controls_turbo_rate),
                subtitle = stringResource(R.string.controls_turbo_rate_value, profile.turboRateHz),
                value = profile.turboRateHz.toFloat(),
                range = InputRemapProfile.MIN_TURBO_RATE_HZ.toFloat()..InputRemapProfile.MAX_TURBO_RATE_HZ.toFloat(),
                steps = InputRemapProfile.MAX_TURBO_RATE_HZ - InputRemapProfile.MIN_TURBO_RATE_HZ - 1,
                onValueChange = { onChange(profile.copy(turboRateHz = it.roundToInt())) },
                helpText = stringResource(R.string.help_input_turbo_rate)
            )
        }

        RemapGroupTitle(stringResource(R.string.controls_toggle_buttons), helpText = stringResource(R.string.help_input_toggle_buttons))
        Text(stringResource(R.string.controls_toggle_buttons_desc), style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(horizontal = ItemInset))
        KeyChips(selected = profile.toggleKeys) { key ->
            onChange(profile.copy(toggleKeys = profile.toggleKeys.toggle(key), turboKeys = profile.turboKeys - key))
        }

        RemapGroupTitle(stringResource(R.string.controls_action_walk))
        SliderItem(
            icon = Icons.AutoMirrored.Rounded.DirectionsWalk,
            title = stringResource(R.string.controls_walk_percent),
            subtitle = "${profile.walkPercent}%",
            value = profile.walkPercent.toFloat(),
            range = InputRemapProfile.MIN_WALK_PERCENT.toFloat()..90f,
            steps = (90 - InputRemapProfile.MIN_WALK_PERCENT) / 5 - 1,
            onValueChange = { onChange(profile.copy(walkPercent = (it / 5f).roundToInt() * 5)) },
            helpText = stringResource(R.string.controls_walk_help)
        )

        RemapGroupTitle(stringResource(R.string.controls_triggers))
        SliderItem(
            icon = Icons.Rounded.TrackChanges,
            title = stringResource(R.string.controls_trigger_deadzone),
            subtitle = "${profile.triggerDeadzonePercent}%",
            value = profile.triggerDeadzonePercent.toFloat(),
            range = 0f..InputRemapProfile.MAX_TRIGGER_DEADZONE_PERCENT.toFloat(),
            steps = InputRemapProfile.MAX_TRIGGER_DEADZONE_PERCENT / 5 - 1,
            onValueChange = { onChange(profile.copy(triggerDeadzonePercent = (it / 5f).roundToInt() * 5)) },
            helpText = stringResource(R.string.controls_trigger_deadzone_help)
        )
        ToggleItem(
            icon = Icons.Rounded.Gamepad,
            title = stringResource(R.string.controls_digital_triggers),
            subtitle = stringResource(R.string.controls_digital_triggers_desc),
            checked = profile.digitalTriggers,
            onCheckedChange = { onChange(profile.copy(digitalTriggers = it)) },
            helpText = stringResource(R.string.help_input_digital_triggers)
        )
    }
}

/** Setting items carry a 16dp inner inset; free text and chip rows line up with them. */
// Follows the setting cards: 16dp on screens, the dialog's own padding inside a dialog.
private val ItemInset: androidx.compose.ui.unit.Dp
    @Composable get() = com.sbro.emucorex.ui.common.LocalSettingItemInset.current

private fun Set<Int>.toggle(key: Int): Set<Int> = if (key in this) this - key else this + key

@Composable
private fun RemapGroupTitle(text: String, helpText: String? = null) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(start = ItemInset, end = ItemInset, top = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        TitleWithHelp(
            text,
            helpText,
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
            color = MaterialTheme.colorScheme.primary,
            modifier = Modifier.weight(1f)
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun KeyChips(selected: Set<Int>, onToggle: (Int) -> Unit) {
    FlowRow(
        modifier = Modifier.padding(horizontal = ItemInset),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        PadKeys.BUTTONS.filter { it in PadKeys.TURBO_CAPABLE }.forEach { key ->
            FilterChip(
                selected = key in selected,
                onClick = { onToggle(key) },
                shape = neonChipShape(),
                colors = premiumFilterChipColors(),
                label = { Text(PadKeys.label(key)) }
            )
        }
    }
}

@Composable
private fun RemapRow(source: Int, target: Int?, onSelect: (Int?) -> Unit) {
    var expanded by remember { mutableStateOf(false) }
    val changed = target != null
    Box {
        Surface(
            onClick = { expanded = true },
            shape = neonShape(12.dp),
            color = if (changed) MaterialTheme.colorScheme.primaryContainer else MaterialTheme.colorScheme.surfaceContainerHigh,
            modifier = Modifier.widthIn(min = 96.dp)
        ) {
            Row(
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Text(PadKeys.label(source), style = MaterialTheme.typography.titleSmall)
                Text("→", style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(horizontal = ItemInset))
                Text(
                    when (target) {
                        null -> PadKeys.label(source)
                        PadKeys.NONE -> stringResource(R.string.controls_remap_disabled)
                        else -> PadKeys.label(target)
                    },
                    style = MaterialTheme.typography.titleSmall,
                    color = if (changed) MaterialTheme.colorScheme.onPrimaryContainer else MaterialTheme.colorScheme.onSurface
                )
            }
        }
        AppMenu(expanded = expanded, onDismissRequest = { expanded = false }, minWidth = 180.dp) {
            AppMenuItem(
                text = stringResource(R.string.controls_remap_default, PadKeys.label(source)),
                selected = target == null,
                onClick = { expanded = false; onSelect(null) }
            )
            AppMenuItem(
                text = stringResource(R.string.controls_remap_disabled),
                selected = target == PadKeys.NONE,
                onClick = { expanded = false; onSelect(PadKeys.NONE) }
            )
            (PadKeys.BUTTONS + PadKeys.LEFT_STICK + PadKeys.RIGHT_STICK).filter { it != source }.forEach { key ->
                AppMenuItem(
                    text = PadKeys.label(key),
                    selected = target == key,
                    onClick = { expanded = false; onSelect(key) }
                )
            }
        }
    }
}

@Composable
private fun HotkeysDialog(preferences: AppPreferences, onDismiss: () -> Unit) {
    val scope = rememberCoroutineScope()
    val hotkeys by preferences.gamepadHotkeys.collectAsState(initial = AppPreferences.DEFAULT_HOTKEYS)
    AppAlertDialog(
        onDismissRequest = onDismiss,
        icon = { Icon(Icons.Rounded.Keyboard, contentDescription = null, tint = MaterialTheme.colorScheme.primary) },
        title = { Text(stringResource(R.string.controls_hotkeys)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(
                    stringResource(R.string.controls_hotkeys_dialog_desc),
                    style = MaterialTheme.typography.bodyMedium,
                    modifier = Modifier.padding(horizontal = ItemInset)
                )
                AppPreferences.HOTKEY_ACTIONS.forEach { action ->
                    HotkeyRow(
                        label = hotkeyActionLabel(action),
                        partner = hotkeys[action],
                        onSelect = { key -> scope.launch { preferences.setGamepadHotkey(action, key) } }
                    )
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.close)) } }
    )
}

@Composable
private fun hotkeyActionLabel(action: String): String = when (action) {
    AppPreferences.HOTKEY_QUICK_SAVE -> stringResource(R.string.emulation_quick_save)
    AppPreferences.HOTKEY_QUICK_LOAD -> stringResource(R.string.emulation_quick_load)
    AppPreferences.HOTKEY_FAST_FORWARD -> stringResource(R.string.emulation_transport_fast_forward)
    AppPreferences.HOTKEY_PAUSE -> stringResource(R.string.emulation_pause)
    AppPreferences.HOTKEY_OPEN_GUIDE -> stringResource(R.string.guide_open)
    else -> stringResource(R.string.emulation_sidebar_title)
}

@Composable
private fun HotkeyRow(label: String, partner: Int?, onSelect: (Int?) -> Unit) {
    var expanded by remember { mutableStateOf(false) }
    Surface(
        onClick = { expanded = true },
        shape = neonShape(14.dp),
        color = MaterialTheme.colorScheme.surfaceContainerHigh,
        modifier = Modifier.fillMaxWidth().padding(horizontal = ItemInset)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(label, style = MaterialTheme.typography.titleSmall, modifier = Modifier.weight(1f))
            Box {
                Text(
                    if (partner == null) stringResource(R.string.controls_remap_disabled) else "Select + ${PadKeys.label(partner)}",
                    style = MaterialTheme.typography.titleSmall,
                    color = MaterialTheme.colorScheme.primary
                )
                AppMenu(expanded = expanded, onDismissRequest = { expanded = false }, minWidth = 180.dp) {
                    AppMenuItem(
                        text = stringResource(R.string.controls_remap_disabled),
                        selected = partner == null,
                        onClick = { expanded = false; onSelect(null) }
                    )
                    PadKeys.BUTTONS.filter { it != PadKeys.SELECT }.forEach { key ->
                        AppMenuItem(
                            text = "Select + ${PadKeys.label(key)}",
                            selected = partner == key,
                            onClick = { expanded = false; onSelect(key) }
                        )
                    }
                }
            }
        }
    }
}
