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
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.OpenInNew
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.FormatSize
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Layers
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.Swipe
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.Wallpaper
import androidx.compose.material.icons.rounded.ZoomOutMap
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import coil3.compose.AsyncImage
import com.sbro.emucorex.R
import com.sbro.emucorex.core.AnimationSpeeds
import com.sbro.emucorex.core.MotionKind
import com.sbro.emucorex.core.UiSoundManager
import com.sbro.emucorex.core.staysWhenScaled
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.DrawerGroupId
import com.sbro.emucorex.data.EmulationSideArtwork
import com.sbro.emucorex.data.EmulationSideArtworkRepository
import com.sbro.emucorex.data.GameMenuTabId
import com.sbro.emucorex.data.HomeBackgroundPreset
import com.sbro.emucorex.data.HomeBackgroundRepository
import com.sbro.emucorex.data.HomeBackgroundType
import com.sbro.emucorex.data.TouchControlPressEffect
import com.sbro.emucorex.data.UiSoundKind
import com.sbro.emucorex.data.UiSoundPresets
import com.sbro.emucorex.data.UiSoundSettings
import com.sbro.emucorex.data.store.StoreKind
import com.sbro.emucorex.data.store.StoreSoundPacks
import com.sbro.emucorex.data.store.StoreWallpapers
import com.sbro.emucorex.ui.common.EmulationSideArtworkOverlay
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.common.LocalControlSkin
import com.sbro.emucorex.ui.common.ProPromoCard
import com.sbro.emucorex.ui.common.ProPromoVariant
import com.sbro.emucorex.ui.common.VectorAnalogStick
import com.sbro.emucorex.ui.common.VectorOverlayButton
import com.sbro.emucorex.ui.common.calculateSideArtworkPreviewLayout
import com.sbro.emucorex.ui.common.rememberAppliedControlSkin
import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.customization.HomeBackgroundMedia
import com.sbro.emucorex.ui.home.calculateHomeGridColumnCount
import com.sbro.emucorex.ui.store.StoreEntryButton
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.CircularProgressIndicator
import com.sbro.emucorex.ui.theme.style.Surface
import kotlin.math.roundToInt

internal fun SettingsListBuilder<SettingsTabEnv>.customizationTab() {
    block("ProPromoCard") {
        ProPromoCard(
            variant = ProPromoVariant.THEMES,
            modifier = Modifier.padding(horizontal = ScreenHorizontalPadding),
            onLearnMore = onOpenProTab
        )
    }
    section("customization-preview", R.string.settings_customization_preview) {
        with(env) {
            row("library-preview") {
                LibraryPreview(uiState)
            }
        }
    }
    section("customization-library", R.string.settings_customization_library_section) {
        with(env) {
            row(
                "grid-size",
                searchAs(R.string.settings_customization_grid_size, R.string.settings_customization_grid_size_help)
            ) {
                SliderItem(
                    icon = Icons.Rounded.Wallpaper,
                    title = stringResource(R.string.settings_customization_grid_size),
                    subtitle = "",
                    value = uiState.homeGridScale,
                    range = AppPreferences.MIN_HOME_GRID_SCALE..AppPreferences.MAX_HOME_GRID_SCALE,
                    steps = 19,
                    onValueChange = viewModel::setHomeGridScale,
                    valueLabel = { "${(it * 100).roundToInt()}%" },
                    helpText = stringResource(R.string.settings_customization_grid_size_help),
                    onResetToDefault = {
                        viewModel.setHomeGridScale(AppPreferences.DEFAULT_HOME_GRID_SCALE)
                    }
                )
            }
        }
    }
    section("customization-background", R.string.settings_customization_background_section) {
        with(env) {
            row(
                "background-pictures",
                searchAs(
                    R.string.settings_customization_background_presets,
                    R.string.settings_customization_background_preset_olympus,
                    R.string.settings_customization_background_preset_neon_racing,
                    R.string.settings_customization_background_preset_tropical_ruins,
                    R.string.settings_customization_background_preset_colossus_valley,
                    R.string.settings_customization_background_preset_stealth_jungle,
                    R.string.settings_customization_background_preset_gothic_city,
                    R.string.settings_customization_background_preset_west_coast,
                    R.string.settings_customization_background_preset_samurai_night,
                    R.string.settings_customization_background_preset_crystal_pilgrimage
                )
            ) {
                BackgroundPictures(uiState, viewModel)
            }
            row(
                "background",
                searchAs(
                    R.string.settings_customization_background, R.string.settings_customization_background_help,
                    R.string.settings_customization_background_image, R.string.settings_customization_background_gif,
                    R.string.settings_customization_background_video
                )
            ) {
                val backgroundLabel = when (uiState.homeBackgroundType) {
                    HomeBackgroundType.NONE -> stringResource(R.string.settings_customization_background_none)
                    HomeBackgroundType.IMAGE -> stringResource(R.string.settings_customization_background_image)
                    HomeBackgroundType.GIF -> stringResource(R.string.settings_customization_background_gif)
                    HomeBackgroundType.VIDEO -> stringResource(R.string.settings_customization_background_video)
                    HomeBackgroundType.BUILT_IN -> homeBackgroundPresetLabel(uiState.homeBackgroundPreset)
                }
                SettingsItem(
                    icon = Icons.Rounded.Wallpaper,
                    label = stringResource(R.string.settings_customization_background),
                    value = backgroundLabel,
                    onClick = launchHomeBackgroundPicker,
                    helpText = stringResource(R.string.settings_customization_background_help)
                )
            }
            shownIf(uiState.homeBackgroundType != HomeBackgroundType.NONE, by = "background") {
                row("background-dim", searchAs(R.string.settings_customization_background_dim, R.string.help_app_background_dim)) {
                    SliderItem(
                        icon = Icons.Rounded.Visibility,
                        title = stringResource(R.string.settings_customization_background_dim),
                        subtitle = "",
                        value = uiState.homeBackgroundDim.toFloat(),
                        range = 0f..85f,
                        steps = 16,
                        onValueChange = { viewModel.setHomeBackgroundDim(it.roundToInt()) },
                        valueLabel = { "${it.roundToInt()}%" },
                        helpText = stringResource(R.string.help_app_background_dim),
                        onResetToDefault = {
                            viewModel.setHomeBackgroundDim(AppPreferences.DEFAULT_HOME_BACKGROUND_DIM)
                        }
                    )
                }
                row(
                    "background-remove",
                    searchAs(
                        R.string.settings_customization_remove_background,
                        R.string.settings_customization_remove_background_desc
                    )
                ) {
                    SettingsItem(
                        icon = Icons.Rounded.DeleteOutline,
                        label = stringResource(R.string.settings_customization_remove_background),
                        value = stringResource(R.string.settings_customization_remove_background_desc),
                        onClick = viewModel::clearHomeBackground
                    )
                }
            }
        }
    }
    section("customization-side-artwork", R.string.settings_customization_side_artwork_section) {
        with(env) {
            row("side-artwork-preview") {
                SideArtworkPreview(uiState)
            }
            row(
                "side-artwork",
                searchAs(
                    R.string.settings_customization_side_artwork, R.string.settings_customization_side_artwork_help,
                    R.string.settings_customization_side_artwork_olympus,
                    R.string.settings_customization_side_artwork_night_racing,
                    R.string.settings_customization_side_artwork_jungle,
                    R.string.settings_customization_side_artwork_colossus,
                    R.string.settings_customization_side_artwork_gothic,
                    R.string.settings_customization_side_artwork_stealth,
                    R.string.settings_customization_side_artwork_samurai,
                    R.string.settings_customization_side_artwork_west_coast,
                    R.string.settings_customization_side_artwork_crystal,
                    R.string.settings_customization_side_artwork_custom
                )
            ) {
                val hasCustomSideArtwork = remember(context, uiState.emulationSideArtworkRevision) {
                    EmulationSideArtworkRepository(context).existingCustomFile() != null
                }
                val sideArtworkOptions = listOf(
                    EmulationSideArtwork.NONE.preferenceValue to stringResource(R.string.settings_customization_side_artwork_none),
                    EmulationSideArtwork.OLYMPUS.preferenceValue to stringResource(R.string.settings_customization_side_artwork_olympus),
                    EmulationSideArtwork.NIGHT_RACING.preferenceValue to stringResource(R.string.settings_customization_side_artwork_night_racing),
                    EmulationSideArtwork.JUNGLE.preferenceValue to stringResource(R.string.settings_customization_side_artwork_jungle),
                    EmulationSideArtwork.COLOSSUS.preferenceValue to stringResource(R.string.settings_customization_side_artwork_colossus),
                    EmulationSideArtwork.GOTHIC.preferenceValue to stringResource(R.string.settings_customization_side_artwork_gothic),
                    EmulationSideArtwork.STEALTH.preferenceValue to stringResource(R.string.settings_customization_side_artwork_stealth),
                    EmulationSideArtwork.SAMURAI.preferenceValue to stringResource(R.string.settings_customization_side_artwork_samurai),
                    EmulationSideArtwork.WEST_COAST.preferenceValue to stringResource(R.string.settings_customization_side_artwork_west_coast),
                    EmulationSideArtwork.CRYSTAL.preferenceValue to stringResource(R.string.settings_customization_side_artwork_crystal)
                ) + if (hasCustomSideArtwork) {
                    listOf(EmulationSideArtwork.CUSTOM.preferenceValue to stringResource(R.string.settings_customization_side_artwork_custom))
                } else {
                    emptyList()
                }
                SideArtworkPicker(
                    title = stringResource(R.string.settings_customization_side_artwork),
                    options = sideArtworkOptions,
                    selectedValue = uiState.emulationSideArtwork.preferenceValue,
                    revision = uiState.emulationSideArtworkRevision,
                    onSelect = { value ->
                        viewModel.setEmulationSideArtwork(EmulationSideArtwork.fromPreference(value))
                    },
                    helpText = stringResource(R.string.settings_customization_side_artwork_help)
                )
            }
            shownIf(uiState.emulationSideArtwork != EmulationSideArtwork.NONE, by = "side-artwork") {
                row(
                    "side-artwork-dim",
                    searchAs(R.string.settings_customization_background_dim, R.string.help_app_side_artwork_dim)
                ) {
                    SliderItem(
                        icon = Icons.Rounded.Visibility,
                        title = stringResource(R.string.settings_customization_background_dim),
                        subtitle = "",
                        value = uiState.emulationSideArtworkDim.toFloat(),
                        range = 0f..85f,
                        steps = 16,
                        onValueChange = { viewModel.setEmulationSideArtworkDim(it.roundToInt()) },
                        valueLabel = { "${it.roundToInt()}%" },
                        helpText = stringResource(R.string.help_app_side_artwork_dim),
                        onResetToDefault = {
                            viewModel.setEmulationSideArtworkDim(AppPreferences.DEFAULT_EMULATION_SIDE_ARTWORK_DIM)
                        }
                    )
                }
            }
            row(
                "side-artwork-import",
                searchAs(
                    R.string.settings_customization_side_artwork_import,
                    R.string.settings_customization_side_artwork_import_desc
                ),
                searchAs(
                    R.string.settings_customization_side_artwork_remove,
                    R.string.settings_customization_side_artwork_remove_desc
                )
            ) {
                SettingsItem(
                    icon = Icons.Rounded.Wallpaper,
                    label = stringResource(R.string.settings_customization_side_artwork_import),
                    value = stringResource(R.string.settings_customization_side_artwork_import_desc),
                    onClick = launchSideArtworkPicker
                )
                if (remember(context, uiState.emulationSideArtworkRevision) {
                        EmulationSideArtworkRepository(context).existingCustomFile() != null
                    }
                ) {
                    SettingsItem(
                        icon = Icons.Rounded.DeleteOutline,
                        label = stringResource(R.string.settings_customization_side_artwork_remove),
                        value = stringResource(R.string.settings_customization_side_artwork_remove_desc),
                        onClick = viewModel::clearCustomEmulationSideArtwork
                    )
                }
            }
        }
    }
    section("customization-drawer", R.string.settings_customization_drawer_section) {
        with(env) {
            row("drawer-style", searchAs(R.string.settings_customization_drawer_style)) {
                SettingsInlineNote(stringResource(R.string.settings_customization_drawer_summary))
                DrawerVisualStylePicker(
                    selected = uiState.drawerVisualStyle,
                    onSelect = viewModel::setDrawerVisualStyle
                )
            }
            DrawerGroupId.entries.forEachIndexed { place, group ->
                row("drawer-${group.name}", *(if (place == 0) arrayOf(DRAWER_WORDS) else emptyArray())) {
                    val order by viewModel.drawerItemOrder.collectAsState()
                    val items = group.ordered(order)
                    FoldingListCard(
                        key = group.name,
                        icon = group.icon,
                        title = stringResource(group.title),
                        summary = stringResource(R.string.game_dock_actions_count, items.count { it !in uiState.hiddenDrawerItems }, items.size)
                    ) {
                        items.forEachIndexed { index, item ->
                            DrawerItemEditorRow(
                                icon = drawerItemIcon(item),
                                title = drawerItemLabel(item),
                                visible = item !in uiState.hiddenDrawerItems,
                                required = item.required,
                                canMoveUp = index > 0,
                                canMoveDown = index < items.lastIndex,
                                onVisibleChange = { viewModel.setDrawerItemVisible(item, it) },
                                onMove = { viewModel.moveDrawerItem(item, it) }
                            )
                        }
                    }
                }
            }
            row("drawer-required-note") {
                SettingsInlineNote(stringResource(R.string.settings_customization_drawer_required_note))
            }
        }
    }
    if ("touch-style" !in env.absentRows) {
        section("customization-touch-controls", R.string.settings_customization_touch_controls_section) {
            with(env) {
                row("touch-style-preview") {
                    TouchControlsPreview(uiState)
                }
                row(
                    "touch-style",
                    searchAs(
                        R.string.settings_customization_touch_controls_style,
                        R.string.settings_customization_touch_controls_help,
                        R.string.settings_customization_touch_style_classic, R.string.settings_customization_touch_style_glass,
                        R.string.settings_customization_touch_style_neon, R.string.settings_customization_touch_style_arcade,
                        R.string.settings_customization_touch_style_minimal
                    )
                ) {
                    TouchControlStyleChoice(
                        style = uiState.touchControlVisualStyle,
                        onSelectStyle = { viewModel.setTouchControlVisualStyle(it) }
                    )
                    StoreEntryButton(tab = "controls")
                }
                row(
                    "touch-press-effect",
                    searchAs(
                        R.string.settings_customization_touch_press_effect,
                        R.string.settings_customization_touch_press_effect_help,
                        R.string.settings_customization_touch_press_effect_grow,
                        R.string.settings_customization_touch_press_effect_shrink,
                        R.string.settings_customization_touch_press_effect_spring,
                        R.string.settings_customization_touch_press_effect_glow
                    )
                ) {
                    ChoiceSection(
                        title = stringResource(R.string.settings_customization_touch_press_effect),
                        options = listOf(
                            TouchControlPressEffect.GROW.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_grow),
                            TouchControlPressEffect.SHRINK.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_shrink),
                            TouchControlPressEffect.SPRING.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_spring),
                            TouchControlPressEffect.GLOW.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_glow)
                        ),
                        selectedValue = uiState.touchControlPressEffect.preferenceValue,
                        onSelect = { value ->
                            viewModel.setTouchControlPressEffect(TouchControlPressEffect.fromPreference(value))
                        },
                        helpText = stringResource(R.string.settings_customization_touch_press_effect_help),
                        onResetToDefault = { viewModel.setTouchControlPressEffect(TouchControlPressEffect.GROW) }
                    )
                }
                row(
                    "touch-control-creator",
                    searchAs(
                        R.string.touch_control_creator_settings_entry, R.string.touch_control_creator_settings_desc
                    )
                ) {
                    if (uiState.customTouchControls.controls.isNotEmpty()) {
                        CustomControlsQuickSelector(
                            library = uiState.customTouchControls,
                            onEnabledChange = { controlId, enabled ->
                                viewModel.saveCustomTouchControls(
                                    uiState.customTouchControls.copy(
                                        controls = uiState.customTouchControls.controls.map { control ->
                                            if (control.id == controlId) {
                                                control.copy(enabled = enabled)
                                            } else {
                                                control
                                            }
                                        }
                                    )
                                )
                            }
                        )
                    }
                    ActionItem(
                        icon = Icons.Rounded.Gamepad,
                        title = stringResource(R.string.touch_control_creator_settings_entry),
                        subtitle = stringResource(R.string.touch_control_creator_settings_desc),
                        actionIcon = Icons.Rounded.Tune,
                        actionLabel = stringResource(R.string.touch_control_creator_open),
                        onClick = { onOpenTouchControlCreator?.invoke() },
                        enabled = onOpenTouchControlCreator != null
                    )
                }
            }
        }
    }
    section("customization-text", R.string.settings_customization_text_section) {
        with(env) {
            row(
                "font",
                searchAs(
                    R.string.settings_customization_font, R.string.settings_customization_font_help,
                    R.string.settings_customization_font_system, R.string.settings_customization_font_custom
                )
            ) {
                AppFontChoiceRow(
                    font = uiState.appFontChoice,
                    customFontName = uiState.customFontName,
                    onSelectFont = { viewModel.setAppFontChoice(it) }
                )
            }
            row(
                "font-import",
                searchAs(
                    R.string.settings_customization_import_font, R.string.settings_customization_import_font_help,
                    R.string.settings_customization_import_font_desc
                ),
                searchAs(
                    R.string.settings_customization_remove_font, R.string.settings_customization_remove_font_desc
                )
            ) {
                SettingsItem(
                    icon = Icons.Rounded.FolderOpen,
                    label = stringResource(R.string.settings_customization_import_font),
                    value = uiState.customFontName
                        ?: stringResource(R.string.settings_customization_import_font_desc),
                    onClick = launchCustomFontPicker,
                    helpText = stringResource(R.string.settings_customization_import_font_help)
                )
                StoreEntryButton(tab = "fonts")
                if (uiState.customFontName != null) {
                    SettingsItem(
                        icon = Icons.Rounded.DeleteOutline,
                        label = stringResource(R.string.settings_customization_remove_font),
                        value = stringResource(R.string.settings_customization_remove_font_desc),
                        onClick = viewModel::clearCustomFont
                    )
                }
            }
            row(
                "font-size",
                searchAs(R.string.settings_customization_font_size, R.string.settings_customization_font_size_help)
            ) {
                SliderItem(
                    icon = Icons.Rounded.FormatSize,
                    title = stringResource(R.string.settings_customization_font_size),
                    subtitle = "",
                    value = uiState.appFontScale,
                    range = AppPreferences.MIN_APP_FONT_SCALE..AppPreferences.MAX_APP_FONT_SCALE,
                    steps = 14,
                    onValueChange = viewModel::setAppFontScale,
                    valueLabel = { "${(it * 100).roundToInt()}%" },
                    helpText = stringResource(R.string.settings_customization_font_size_help),
                    onResetToDefault = {
                        viewModel.setAppFontScale(AppPreferences.DEFAULT_APP_FONT_SCALE)
                    }
                )
            }
            row(
                "interface-scale",
                searchAs(
                    R.string.settings_customization_interface_scale, R.string.settings_customization_interface_scale_help
                )
            ) {
                Box(Modifier.staysWhenScaled()) {
                    SliderItem(
                        icon = Icons.Rounded.ZoomOutMap,
                        title = stringResource(R.string.settings_customization_interface_scale),
                        subtitle = "",
                        value = uiState.interfaceScale,
                        range = AppPreferences.MIN_INTERFACE_SCALE..AppPreferences.MAX_INTERFACE_SCALE,
                        steps = 19,
                        onValueChange = viewModel::setInterfaceScale,
                        valueLabel = { "${(it * 100).roundToInt()}%" },
                        helpText = stringResource(R.string.settings_customization_interface_scale_help),
                        onResetToDefault = {
                            viewModel.setInterfaceScale(AppPreferences.DEFAULT_INTERFACE_SCALE)
                        }
                    )
                }
            }
        }
    }
    section("customization-animations", R.string.settings_animations_section) {
        with(env) {
            row(
                "animation-speed",
                searchAs(
                    R.string.settings_animation_speed, R.string.settings_animation_speed_help,
                    R.string.settings_animation_off, R.string.settings_animation_fast, R.string.settings_animation_slow
                )
            ) {
                val names = listOf(
                    R.string.settings_animation_off, R.string.settings_animation_very_fast, R.string.settings_animation_fast,
                    R.string.settings_animation_normal, R.string.settings_animation_slow, R.string.settings_animation_very_slow
                )
                val speeds by viewModel.animationSpeeds.collectAsState()
                ChoiceSection(
                    title = stringResource(R.string.settings_animation_speed),
                    options = AnimationSpeeds.PRESETS.indices.map { it to stringResource(names[it]) },
                    selectedValue = AnimationSpeeds.PRESETS.indexOf(speeds.all),
                    onSelect = { viewModel.setAnimationSpeed(AnimationSpeeds.PRESETS[it]) },
                    helpText = stringResource(R.string.settings_animation_speed_help),
                    onResetToDefault = { viewModel.setAnimationSpeed(AnimationSpeeds.NORMAL) }
                )
            }
            row(
                "animation-separate",
                searchAs(
                    R.string.settings_animation_separate, R.string.settings_animation_screens, R.string.settings_animation_pages,
                    R.string.settings_animation_windows, R.string.settings_animation_game_menu, R.string.settings_animation_decorations
                )
            ) {
                val speeds by viewModel.animationSpeeds.collectAsState()
                val changed = MotionKind.entries.count { speeds.of(it) != AnimationSpeeds.NORMAL }
                FoldingListCard(
                    key = "animation-separate",
                    icon = Icons.Rounded.Speed,
                    title = stringResource(R.string.settings_animation_separate),
                    summary = if (changed == 0) stringResource(R.string.settings_animation_separate_none)
                    else stringResource(R.string.settings_animation_separate_changed, changed)
                ) {
                    val off = stringResource(R.string.settings_animation_off)
                    MotionKind.entries.forEach { kind ->
                        SliderItem(
                            icon = kind.icon,
                            title = stringResource(kind.title),
                            subtitle = "",
                            value = speeds.of(kind),
                            range = 0f..AnimationSpeeds.MAX,
                            steps = 11,
                            onValueChange = { viewModel.setAnimationSpeed(kind, it) },
                            valueLabel = { if (it == 0f) off else "${formatTimes(it)}x" },
                            helpText = stringResource(kind.help),
                            onResetToDefault = { viewModel.setAnimationSpeed(kind, AnimationSpeeds.NORMAL) }
                        )
                    }
                }
            }
        }
    }
    soundSection(
        kind = UiSoundKind.BACKGROUND_MUSIC,
        icon = Icons.Rounded.GraphicEq,
        title = R.string.settings_customization_music_section,
        description = R.string.settings_customization_music_desc,
        help = R.string.settings_customization_music_help
    )
    soundSection(
        kind = UiSoundKind.BUTTON_CLICK,
        icon = Icons.Rounded.TouchApp,
        title = R.string.settings_customization_click_sound_section,
        description = R.string.settings_customization_click_sound_desc,
        help = R.string.settings_customization_click_sound_help
    )
    soundSection(
        kind = UiSoundKind.GAME_MENU,
        icon = Icons.Rounded.Gamepad,
        title = R.string.settings_customization_menu_sound_section,
        description = R.string.settings_customization_menu_sound_desc,
        help = R.string.settings_customization_menu_sound_help
    )
    section("customization-reset", R.string.settings_customization_reset_section) {
        with(env) {
            row(
                "customization-reset",
                searchAs(R.string.settings_customization_reset, R.string.settings_customization_reset_desc)
            ) {
                SettingsItem(
                    icon = Icons.Rounded.Restore,
                    label = stringResource(R.string.settings_customization_reset),
                    value = stringResource(R.string.settings_customization_reset_desc),
                    onClick = viewModel::resetCustomization
                )
            }
        }
    }
}

private val MotionKind.icon: ImageVector
    get() = when (this) {
        MotionKind.SCREENS -> Icons.Rounded.Layers
        MotionKind.PAGES -> Icons.Rounded.Swipe
        MotionKind.WINDOWS -> Icons.AutoMirrored.Rounded.OpenInNew
        MotionKind.GAME_MENU -> Icons.Rounded.Gamepad
        MotionKind.DECORATIONS -> Icons.Rounded.AutoAwesome
    }

@get:StringRes
private val MotionKind.title: Int
    get() = when (this) {
        MotionKind.SCREENS -> R.string.settings_animation_screens
        MotionKind.PAGES -> R.string.settings_animation_pages
        MotionKind.WINDOWS -> R.string.settings_animation_windows
        MotionKind.GAME_MENU -> R.string.settings_animation_game_menu
        MotionKind.DECORATIONS -> R.string.settings_animation_decorations
    }

@get:StringRes
private val MotionKind.help: Int
    get() = when (this) {
        MotionKind.SCREENS -> R.string.settings_animation_screens_help
        MotionKind.PAGES -> R.string.settings_animation_pages_help
        MotionKind.WINDOWS -> R.string.settings_animation_windows_help
        MotionKind.GAME_MENU -> R.string.settings_animation_game_menu_help
        MotionKind.DECORATIONS -> R.string.settings_animation_decorations_help
    }

/** 1, 1.5, 0.25: no zeros that say nothing. */
private fun formatTimes(value: Float): String =
    ((value * 100).roundToInt() / 100.0).toBigDecimal().stripTrailingZeros().toPlainString()

private fun SettingsListBuilder<SettingsTabEnv>.soundSection(
    kind: UiSoundKind,
    icon: ImageVector,
    @StringRes title: Int,
    @StringRes description: Int,
    @StringRes help: Int
) {
    val name = "sound-${kind.name}"
    section(name, title) {
        with(env) {
            row("$name-enabled", searchAs(title, description, help)) {
                val setting = uiState.uiSounds[kind]
                ToggleItem(
                    icon = icon,
                    title = stringResource(title),
                    subtitle = stringResource(description),
                    checked = setting.enabled,
                    onCheckedChange = { viewModel.setUiSoundEnabled(kind, it) },
                    helpText = stringResource(help),
                    onResetToDefault = { viewModel.setUiSoundEnabled(kind, false) }
                )
            }
            row("$name-file", searchAs(R.string.settings_customization_sound_file, R.string.ui_sound_preset_custom)) {
                val setting = uiState.uiSounds[kind]
                val presets = UiSoundPresets.forKind(kind)
                val customIndex = presets.size
                val packs = rememberHubChoices(StoreKind.SOUNDS, part = kind) { app, id ->
                    val part = when (kind) {
                        UiSoundKind.BACKGROUND_MUSIC -> "music"
                        UiSoundKind.BUTTON_CLICK -> "click"
                        UiSoundKind.GAME_MENU -> "menu"
                    }
                    id.takeIf { part in StoreSoundPacks.contents(app, id) }
                }
                val chooseHubItem = rememberHubChooser()
                fun selectPreset(presetId: String) {
                    viewModel.selectUiSoundPreset(kind, presetId)
                    UiSoundManager.previewPreset(kind, presetId, setting.volume)
                }
                ChoiceSection(
                    title = stringResource(R.string.settings_customization_sound_file),
                    options = packs.asOptions() +
                        presets.mapIndexed { index, preset -> index to stringResource(preset.labelRes) } +
                        (customIndex to stringResource(R.string.ui_sound_preset_custom)),
                    selectedValue = if (setting.usesCustom) {
                        customIndex
                    } else {
                        packs.selectedValue(
                            id = UiSoundPresets.packIdOf(setting.preset),
                            builtIn = presets.indexOfFirst { it.id == setting.preset }.coerceAtLeast(0)
                        )
                    },
                    onSelect = { index ->
                        val pack = packs?.getOrNull(index - HUB_CHOICE_BASE)
                        when {
                            pack != null -> chooseHubItem(pack) { selectPreset(UiSoundPresets.packPresetId(pack.id)) }
                            index >= customIndex -> launchCustomSoundPicker(kind)
                            else -> selectPreset(presets[index].id)
                        }
                    },
                    helpText = stringResource(R.string.settings_customization_sound_file_help),
                    onResetToDefault = { viewModel.selectUiSoundPreset(kind, UiSoundPresets.DEFAULT_ID) }
                )
                StoreEntryButton(tab = "sounds")
                if (setting.usesCustom) {
                    SettingsItem(
                        icon = Icons.Rounded.FolderOpen,
                        label = stringResource(R.string.ui_sound_preset_custom),
                        value = setting.customName ?: stringResource(R.string.settings_customization_sound_custom_unnamed),
                        onClick = { launchCustomSoundPicker(kind) }
                    )
                }
            }
            row("$name-volume", searchAs(R.string.settings_customization_sound_volume, R.string.help_app_ui_sound_volume)) {
                val setting = uiState.uiSounds[kind]
                SliderItem(
                    icon = Icons.AutoMirrored.Rounded.VolumeUp,
                    title = stringResource(R.string.settings_customization_sound_volume),
                    subtitle = "",
                    value = setting.volume.toFloat(),
                    range = UiSoundSettings.MIN_VOLUME.toFloat()..UiSoundSettings.MAX_VOLUME.toFloat(),
                    steps = 19,
                    onValueChange = { viewModel.setUiSoundVolume(kind, it.roundToInt()) },
                    onValueChangeFinished = { UiSoundManager.preview(kind, it.roundToInt()) },
                    valueLabel = { "${it.roundToInt()}%" },
                    helpText = stringResource(R.string.help_app_ui_sound_volume),
                    onResetToDefault = {
                        viewModel.setUiSoundVolume(kind, UiSoundSettings.DEFAULT_VOLUME)
                    }
                )
            }
        }
    }
}

internal fun SettingsListBuilder<SettingsTabEnv>.gameMenuTab() {
    section("game-menu-preview", R.string.settings_game_menu_preview_section) {
        with(env) {
            row("game-menu-look", searchAs(R.string.settings_game_menu_layout_section, R.string.settings_game_menu_layout_help)) {
                SettingsInlineNote(stringResource(R.string.settings_game_menu_content_summary))
                GameMenuLayoutStylePicker(
                    selected = uiState.gameMenuLayoutStyle,
                    visibleTabs = uiState.gameMenuTabOrder.filterNot(uiState.hiddenGameMenuTabs::contains),
                    onSelect = viewModel::setGameMenuLayoutStyle
                )
            }
            row("game-menu-motion") {
                GameMenuMotionPicker()
            }
            row(
                "game-menu-edge-handle",
                searchAs(
                    R.string.game_menu_edge_handle, R.string.game_menu_edge_handle_desc,
                    R.string.game_menu_edge_handle_help
                ),
                searchAs(
                    R.string.game_menu_handle_style, R.string.game_menu_handle_style_pill,
                    R.string.game_menu_handle_style_glass, R.string.game_menu_handle_style_neon,
                    R.string.game_menu_handle_style_tab, R.string.game_menu_handle_style_dots
                ),
                searchAs(
                    R.string.game_menu_handle_gestures, R.string.game_menu_handle_gestures_tap_dock,
                    R.string.game_menu_handle_gestures_pull_dock, R.string.game_menu_handle_gestures_menu_only,
                    R.string.game_menu_handle_gestures_dock_only, R.string.game_menu_handle_gestures_help
                ),
                searchAs(R.string.game_dock_actions_title, R.string.game_dock_actions_desc),
                searchAs(
                    R.string.game_menu_handle_side, R.string.game_menu_handle_side_right,
                    R.string.game_menu_handle_side_left
                ),
                searchAs(R.string.game_menu_handle_size),
                searchAs(R.string.game_menu_handle_opacity)
            ) {
                GameMenuEdgeHandleToggle()
            }
        }
    }
    section("game-menu-tabs", R.string.settings_game_menu_tabs_section) {
        // By place, not by tab: a tab that moves does not take the scroll with it.
        env.uiState.gameMenuTabOrder.indices.forEach { index ->
            row("game-menu-tab-$index", *(if (index == 0) arrayOf(GAME_MENU_WORDS) else emptyArray())) {
                val tab = uiState.gameMenuTabOrder[index]
                GameMenuEditorRow(
                    icon = gameMenuTabIcon(tab),
                    title = gameMenuTabLabel(tab),
                    visible = tab !in uiState.hiddenGameMenuTabs,
                    required = tab == GameMenuTabId.SESSION,
                    canMoveUp = index > 0,
                    canMoveDown = index < uiState.gameMenuTabOrder.lastIndex,
                    onVisibleChange = { viewModel.setGameMenuTabVisible(tab, it) },
                    onMoveUp = { viewModel.moveGameMenuTab(tab, -1) },
                    onMoveDown = { viewModel.moveGameMenuTab(tab, 1) }
                )
            }
        }
    }
    env.uiState.gameMenuTabOrder.forEachIndexed { place, tab ->
        section(
            key = "game-menu-content-$place",
            title = R.string.settings_game_menu_tabs_section,
            heading = { stringResource(R.string.settings_game_menu_tab_content_format, gameMenuTabLabel(tab)) }
        ) {
            val sections = env.uiState.gameMenuSectionOrder.filter { it.tab == tab }
            sections.forEachIndexed { index, section ->
                row("part-$index") {
                    GameMenuSectionRow(
                        title = gameMenuSectionLabel(section),
                        visible = section !in uiState.hiddenGameMenuSections,
                        canMoveUp = index > 0,
                        canMoveDown = index < sections.lastIndex,
                        onVisibleChange = { viewModel.setGameMenuSectionVisible(section, it) },
                        onMoveUp = { viewModel.moveGameMenuSection(section, -1) },
                        onMoveDown = { viewModel.moveGameMenuSection(section, 1) }
                    )
                }
            }
            if (tab == GameMenuTabId.SESSION) row("safety-note") {
                SettingsInlineNote(stringResource(R.string.settings_game_menu_session_safety_note))
            }
        }
    }
    section("game-menu-reset", R.string.settings_game_menu_reset_section) {
        with(env) {
            row("game-menu-reset", searchAs(R.string.settings_game_menu_reset, R.string.settings_game_menu_full_reset_desc)) {
                SettingsItem(
                    icon = Icons.Rounded.Restore,
                    label = stringResource(R.string.settings_game_menu_reset),
                    value = stringResource(R.string.settings_game_menu_full_reset_desc),
                    onClick = viewModel::resetGameMenuCustomization
                )
            }
        }
    }
}

private val DRAWER_WORDS = searchAs(
    R.string.settings_customization_drawer_section, R.string.shell_library, R.string.shell_catalog_search,
    R.string.hub_title, R.string.settings_achievements_tab, R.string.profile_title, R.string.nav_play_time,
    R.string.shell_launch_game, R.string.shell_launch_bios, R.string.shell_ps2_mode,
    R.string.shell_game_settings_manager, R.string.shell_data_transfer, R.string.settings_reset_all_action,
    R.string.shell_memory_cards, R.string.shell_texture_manager, R.string.shell_cheat_manager,
    R.string.shell_save_states, R.string.shell_supported_formats, R.string.feedback_title,
    R.string.discord_title, R.string.projects_title, R.string.settings_customization_drawer_summary
)

private val GAME_MENU_WORDS = searchAs(
    R.string.settings_game_menu_tabs_section, R.string.emulation_session_tab,
    R.string.settings_controls_tab, R.string.settings_emulation_tab, R.string.emulation_cheats_title,
    R.string.emulation_shaders_tab, R.string.emulation_drivers_tab, R.string.settings_graphics_tab,
    R.string.settings_fixes_tab, R.string.emulation_achievements_tab,
    R.string.settings_game_menu_section_save_states, R.string.settings_game_menu_section_auto_save,
    R.string.settings_game_menu_section_quick_actions, R.string.settings_game_menu_section_automation,
    R.string.settings_game_menu_section_game_profile, R.string.settings_game_menu_section_controls_general,
    R.string.settings_game_menu_section_shaders, R.string.settings_game_menu_section_drivers,
    R.string.settings_game_menu_section_graphics_display, R.string.settings_touch_controls_section,
    R.string.settings_gamepad_controls_section, R.string.emulation_performance_stats,
    R.string.settings_enable_cheats
)

/** The library as it will look: the background and how many games fit in a row. */
@Composable
private fun LibraryPreview(uiState: SettingsUiState) {
    val context = LocalContext.current
    val density = LocalDensity.current
    val windowSize = LocalWindowInfo.current.containerSize
    val windowWidthDp = with(density) { windowSize.width.toDp().value.roundToInt() }.coerceAtLeast(1)
    val windowHeightDp = with(density) { windowSize.height.toDp().value.roundToInt() }.coerceAtLeast(1)
    val previewColumns = calculateHomeGridColumnCount(
        screenWidthDp = windowWidthDp,
        screenHeightDp = windowHeightDp,
        smallestScreenWidthDp = minOf(windowWidthDp, windowHeightDp),
        gridScale = uiState.homeGridScale
    )
    val backgroundFile = remember(context, uiState.homeBackgroundType, uiState.homeBackgroundRevision) {
        HomeBackgroundRepository(context).existingFile(uiState.homeBackgroundType)
    }
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .height(210.dp),
        shape = neonShape(22.dp),
        color = MaterialTheme.colorScheme.background,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))
    ) {
        Box(modifier = Modifier.fillMaxSize()) {
            HomeBackgroundMedia(
                type = uiState.homeBackgroundType,
                file = backgroundFile,
                preset = uiState.homeBackgroundPreset,
                revision = uiState.homeBackgroundRevision,
                modifier = Modifier.fillMaxSize()
            )
            if (uiState.homeBackgroundType != HomeBackgroundType.NONE) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(
                            MaterialTheme.colorScheme.background.copy(
                                alpha = uiState.homeBackgroundDim / 100f
                            )
                        )
                )
            }
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = stringResource(R.string.app_name),
                        modifier = Modifier.weight(1f),
                        style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onBackground,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Surface(
                        shape = neonShape(999.dp),
                        color = MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.9f),
                        border = BorderStroke(
                            1.dp,
                            MaterialTheme.colorScheme.primary.copy(alpha = 0.38f)
                        )
                    ) {
                        Text(
                            text = pluralStringResource(
                                R.plurals.settings_customization_games_per_row,
                                previewColumns,
                                previewColumns
                            ),
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                            style = MaterialTheme.typography.labelSmall.copy(fontWeight = FontWeight.Bold),
                            color = MaterialTheme.colorScheme.onPrimaryContainer
                        )
                    }
                }
                Text(
                    text = stringResource(R.string.settings_customization_preview_caption),
                    modifier = Modifier.fillMaxWidth(),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onBackground.copy(alpha = 0.78f),
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
                Row(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
                    verticalAlignment = Alignment.Bottom
                ) {
                    repeat(previewColumns) { index ->
                        Surface(
                            modifier = Modifier
                                .width(52.dp * uiState.homeGridScale)
                                .aspectRatio(0.72f),
                            shape = neonShape(10.dp),
                            color = when (index % 3) {
                                0 -> MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.92f)
                                1 -> MaterialTheme.colorScheme.secondaryContainer.copy(alpha = 0.92f)
                                else -> MaterialTheme.colorScheme.tertiaryContainer.copy(alpha = 0.92f)
                            },
                            border = BorderStroke(
                                1.dp,
                                MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)
                            )
                        ) {
                            Column(
                                modifier = Modifier.padding(6.dp),
                                verticalArrangement = Arrangement.Bottom
                            ) {
                                Spacer(modifier = Modifier.weight(1f))
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth(0.78f)
                                        .height(3.dp)
                                        .clip(RoundedCornerShape(50))
                                        .background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.32f))
                                )
                                Spacer(modifier = Modifier.height(3.dp))
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth(0.52f)
                                        .height(2.dp)
                                        .clip(RoundedCornerShape(50))
                                        .background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.2f))
                                )
                            }
                        }
                    }
                }
            }
            if (uiState.isBackgroundImporting) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(MaterialTheme.colorScheme.scrim.copy(alpha = 0.35f)),
                    contentAlignment = Alignment.Center
                ) {
                    CircularProgressIndicator()
                }
            }
        }
    }
}

/** The Hub's wallpapers and the built-in pictures. */
@Composable
private fun BackgroundPictures(uiState: SettingsUiState, viewModel: SettingsViewModel) {
    val context = LocalContext.current
    val chooseHubItem = rememberHubChooser()
    val wallpapers = rememberHubChoices(StoreKind.WALLPAPER) { app, id -> StoreWallpapers.image(app, id) }
    val appliedWallpaperId by produceState<String?>(null, wallpapers, uiState.homeBackgroundType, uiState.homeBackgroundRevision) {
        value = StoreWallpapers.appliedId(context, uiState.homeBackgroundType)
    }
    Text(
        text = stringResource(R.string.settings_customization_background_presets),
        modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
        style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
        color = MaterialTheme.colorScheme.onSurface
    )
    FadingLazyRow(
        modifier = Modifier.fillMaxWidth().tvFocusGroup(),
        contentPadding = PaddingValues(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        // No keys: with them the row would keep the first built-in picture in place and hide the Hub ones before it.
        items(wallpapers.orEmpty()) { wallpaper ->
            HomeBackgroundCard(
                label = wallpaper.name,
                selected = wallpaper.id == appliedWallpaperId,
                onClick = { chooseHubItem(wallpaper, null) }
            ) {
                AsyncImage(
                    model = wallpaper.content,
                    contentDescription = null,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize()
                )
            }
        }
        items(HomeBackgroundPreset.entries) { preset ->
            HomeBackgroundCard(
                label = homeBackgroundPresetLabel(preset),
                selected = uiState.homeBackgroundType == HomeBackgroundType.BUILT_IN &&
                    uiState.homeBackgroundPreset == preset,
                onClick = { viewModel.setHomeBackgroundPreset(preset) }
            ) {
                HomeBackgroundMedia(
                    type = HomeBackgroundType.BUILT_IN,
                    file = null,
                    preset = preset,
                    modifier = Modifier.fillMaxSize()
                )
            }
        }
    }
    StoreEntryButton(tab = "wallpapers")
}

/** What is at the sides of a game's picture. */
@Composable
private fun SideArtworkPreview(uiState: SettingsUiState) {
    val density = LocalDensity.current
    val windowSize = LocalWindowInfo.current.containerSize
    val windowWidthDp = with(density) { windowSize.width.toDp().value.roundToInt() }.coerceAtLeast(1)
    val windowHeightDp = with(density) { windowSize.height.toDp().value.roundToInt() }.coerceAtLeast(1)
    val sideArtworkPreviewLayout = calculateSideArtworkPreviewLayout(windowWidthDp, windowHeightDp)
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .height(sideArtworkPreviewLayout.heightDp.dp),
        shape = neonShape(18.dp),
        color = Color.Black,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f))
    ) {
        Box(modifier = Modifier.fillMaxSize()) {
            EmulationSideArtworkOverlay(
                artwork = uiState.emulationSideArtwork,
                revision = uiState.emulationSideArtworkRevision,
                aspectRatioMode = 2,
                modifier = Modifier.fillMaxSize(),
                preview = true,
                previewContentFraction = sideArtworkPreviewLayout.contentFraction,
                dimPercent = uiState.emulationSideArtworkDim
            )
            Box(
                modifier = Modifier
                    .fillMaxHeight()
                    .fillMaxWidth(sideArtworkPreviewLayout.contentFraction)
                    .align(Alignment.Center)
                    .background(
                        Brush.linearGradient(
                            listOf(Color(0xFF071A33), Color(0xFF142B46), Color(0xFF301B46), Color(0xFF081524))
                        )
                    )
                    .background(
                        Brush.radialGradient(
                            colors = listOf(Color(0xFF4A86E8).copy(alpha = 0.24f), Color.Transparent)
                        )
                    ),
                contentAlignment = Alignment.Center
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 12.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Gamepad,
                        contentDescription = null,
                        modifier = Modifier.size(30.dp),
                        tint = Color.White.copy(alpha = 0.72f)
                    )
                    Text(
                        text = stringResource(R.string.settings_customization_side_artwork_preview),
                        textAlign = TextAlign.Center,
                        color = Color.White.copy(alpha = 0.88f),
                        style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.Bold)
                    )
                }
            }
            if (uiState.isSideArtworkImporting) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(MaterialTheme.colorScheme.scrim.copy(alpha = 0.45f)),
                    contentAlignment = Alignment.Center
                ) {
                    CircularProgressIndicator()
                }
            }
        }
    }
}

@Composable
private fun TouchControlsPreview(uiState: SettingsUiState) {
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .height(124.dp),
        shape = neonShape(22.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.34f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f))
    ) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = 22.dp, vertical = 18.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            val controlSkin = rememberAppliedControlSkin()
            if (controlSkin.loaded) CompositionLocalProvider(LocalControlSkin provides controlSkin.bitmaps) {
            VectorAnalogStick(
                analogSize = 76.dp,
                visualStyle = uiState.touchControlVisualStyle,
                pressEffect = uiState.touchControlPressEffect,
                pressed = true,
                interactive = false
            )
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                VectorOverlayButton(
                    drawableRes = R.drawable.ic_controller_square_button,
                    width = 44.dp,
                    height = 44.dp,
                    visualStyle = uiState.touchControlVisualStyle,
                    pressEffect = uiState.touchControlPressEffect,
                )
                VectorOverlayButton(
                    drawableRes = R.drawable.ic_controller_cross_button,
                    width = 44.dp,
                    height = 44.dp,
                    visualStyle = uiState.touchControlVisualStyle,
                    pressEffect = uiState.touchControlPressEffect,
                    pressed = true,
                )
            }
            }
        }
    }
}
