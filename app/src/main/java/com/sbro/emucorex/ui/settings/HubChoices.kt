// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.ui.common.tvChosen
import android.content.Context
import android.widget.Toast
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.utils.RetroAchievementsBridge
import com.sbro.emucorex.data.AppFontChoice
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.TouchControlVisualStyle
import com.sbro.emucorex.data.hub.HubLocaleResolver
import com.sbro.emucorex.data.store.StoreApplier
import com.sbro.emucorex.data.store.StoreApplyResult
import com.sbro.emucorex.data.store.StoreControlSkins
import com.sbro.emucorex.data.store.StoreFontPacks
import com.sbro.emucorex.data.store.StoreInstalls
import com.sbro.emucorex.data.store.StoreItem
import com.sbro.emucorex.data.store.StoreKind
import com.sbro.emucorex.data.store.StoreRepository
import com.sbro.emucorex.data.store.StoreSoundPacks
import com.sbro.emucorex.ui.common.FadingLazyRow
import com.sbro.emucorex.ui.common.focusFrame
import com.sbro.emucorex.ui.common.premiumFilterChipColors
import com.sbro.emucorex.ui.theme.neon.neonChipShape
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.FilterChip
import com.sbro.emucorex.ui.theme.style.Surface
import java.lang.ref.SoftReference
import java.util.concurrent.ConcurrentHashMap
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Row values of installed Hub items; the built-in choices of every row keep their small values. */
internal const val HUB_CHOICE_BASE = 1000

/** A preference that holds the id of a Hub item and has not been read yet; no real id is empty. */
internal const val HUB_ID_UNKNOWN = ""

private val readChoices = ConcurrentHashMap<Any, SoftReference<List<HubChoice<*>>>>()

/** Something installed from the Hub, offered in a settings row next to the built-in choices. */
@Immutable
internal data class HubChoice<out T>(val id: String, val name: String, val item: StoreItem?, val content: T)

/**
 * The installed Hub items of [kind] that [load] can use, by name; null until they have been read. Follows
 * installing and removing. [load] runs off the main thread and returns null for an item that does not fit.
 * A row that comes back on the screen has what was read last at once; [part] tells rows with a [load] of their
 * own for the same [kind] apart.
 */
@Composable
internal fun <T : Any> rememberHubChoices(kind: StoreKind, part: Any? = null, load: (Context, String) -> T?): List<HubChoice<T>>? {
    val context = LocalContext.current.applicationContext
    val locale = HubLocaleResolver.current()
    val key = Triple(kind, part, locale)
    @Suppress("UNCHECKED_CAST")
    val known = remember(key) { readChoices[key]?.get() as List<HubChoice<T>>? }
    val choices by produceState(initialValue = known, context, key) {
        withContext(Dispatchers.IO) {
            combine(StoreInstalls.getInstance(context).installed, StoreRepository.get(context).catalog, ::Pair)
                .collectLatest { (installed, catalog) ->
                    val items = catalog?.catalog?.items.orEmpty()
                    value = installed.values
                        .filter { it.kind == kind }
                        .mapNotNull { pack ->
                            val content = load(context, pack.id) ?: return@mapNotNull null
                            val item = items.firstOrNull { it.id == pack.id }
                            val name = item?.displayName(locale)
                                ?: pack.id.replace('-', ' ').replaceFirstChar { it.titlecase() }
                            HubChoice(pack.id, name, item, content)
                        }
                        .sortedBy { it.name.lowercase() }
                        .also { readChoices[key] = SoftReference(it) }
                }
        }
    }
    return choices
}

/** Puts a picked Hub item to use, or says why it cannot be. A caller with its own way to apply passes `apply`. */
@Composable
internal fun rememberHubChooser(): (HubChoice<*>, (() -> Unit)?) -> Unit {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val applier = remember(context) { StoreApplier(context) }
    return { choice, apply ->
        scope.launch {
            val result = if (apply == null) applier.applyChoice(choice.id, choice.item) else applier.allows(choice.item)
            val problem = when (result) {
                StoreApplyResult.APPLIED -> null
                StoreApplyResult.NEEDS_PRO -> R.string.store_pro_sheet_title
                StoreApplyResult.NOT_INSTALLED -> R.string.store_msg_not_installed
                StoreApplyResult.UNSUPPORTED -> R.string.hub_theme_requires_newer_app
                StoreApplyResult.FAILED -> R.string.store_msg_apply_failed
            }
            if (problem != null) Toast.makeText(context, problem, Toast.LENGTH_SHORT).show() else apply?.invoke()
        }
    }
}

/** Installed Hub items as options of a [ChoiceSection]. */
internal fun List<HubChoice<*>>?.asOptions(): List<Pair<Int, String>> =
    orEmpty().mapIndexed { index, choice -> HUB_CHOICE_BASE + index to choice.name }

/** The row value of the item [id], [builtIn] when no installed item has it, nothing chosen until both are known. */
internal fun List<HubChoice<*>>?.selectedValue(id: String?, builtIn: Int): Int {
    if (this == null || id == HUB_ID_UNKNOWN) return -1
    val index = indexOfFirst { it.id == id }
    return if (index >= 0) HUB_CHOICE_BASE + index else builtIn
}

/** Customization -> control style: skins from the Hub, then the built-in styles. */
@Composable
internal fun TouchControlStyleChoice(style: TouchControlVisualStyle, onSelectStyle: (TouchControlVisualStyle) -> Unit) {
    val context = LocalContext.current
    val skins = rememberHubChoices(StoreKind.CONTROLS) { app, id -> StoreControlSkins.load(app, id) }
    val appliedId by remember(context) { AppPreferences(context).touchControlSkinPack }.collectAsState(initial = HUB_ID_UNKNOWN)
    val choose = rememberHubChooser()
    ChoiceSection(
        title = stringResource(R.string.settings_customization_touch_controls_style),
        options = skins.asOptions() + listOf(
            TouchControlVisualStyle.CLASSIC.preferenceValue to stringResource(R.string.settings_customization_touch_style_classic),
            TouchControlVisualStyle.LEGACY.preferenceValue to stringResource(R.string.settings_customization_touch_style_glass),
            TouchControlVisualStyle.MODERN.preferenceValue to stringResource(R.string.settings_customization_touch_style_neon),
            TouchControlVisualStyle.ARCADE.preferenceValue to stringResource(R.string.settings_customization_touch_style_arcade),
            TouchControlVisualStyle.MINIMAL.preferenceValue to stringResource(R.string.settings_customization_touch_style_minimal)
        ),
        selectedValue = skins.selectedValue(appliedId, style.preferenceValue),
        onSelect = { value ->
            val skin = skins?.getOrNull(value - HUB_CHOICE_BASE)
            if (skin != null) choose(skin, null) else onSelectStyle(TouchControlVisualStyle.fromPreference(value))
        },
        helpText = stringResource(R.string.settings_customization_touch_controls_help),
        onResetToDefault = { onSelectStyle(TouchControlVisualStyle.CLASSIC) }
    )
}

/** Customization -> font: fonts from the Hub, the built-in ones, and a font of the user's own when there is one. */
@Composable
internal fun AppFontChoiceRow(font: AppFontChoice, customFontName: String?, onSelectFont: (AppFontChoice) -> Unit) {
    val context = LocalContext.current
    val fonts = rememberHubChoices(StoreKind.FONT) { app, id -> StoreFontPacks.file(app, id) }
    // A Hub font is used through the slot of the user's own font, so that slot is not a choice of its own then.
    val slotFontId by remember(context) { AppPreferences(context).storeFontId }.collectAsState(initial = HUB_ID_UNKNOWN)
    val slotIsHubFont = slotFontId == HUB_ID_UNKNOWN || fonts == null || fonts.any { it.id == slotFontId }
    val choose = rememberHubChooser()
    ChoiceSection(
        title = stringResource(R.string.settings_customization_font),
        options = fonts.asOptions() + listOf(
            AppFontChoice.SYSTEM.preferenceValue to stringResource(R.string.settings_customization_font_system),
            AppFontChoice.RUBIK.preferenceValue to stringResource(R.string.settings_customization_font_rubik),
            AppFontChoice.EXO_2.preferenceValue to stringResource(R.string.settings_customization_font_exo2)
        ) + if (customFontName != null && !slotIsHubFont) {
            listOf(AppFontChoice.CUSTOM.preferenceValue to stringResource(R.string.settings_customization_font_custom))
        } else {
            emptyList()
        },
        selectedValue = if (font == AppFontChoice.CUSTOM) {
            fonts.selectedValue(slotFontId, font.preferenceValue)
        } else {
            font.preferenceValue
        },
        onSelect = { value ->
            val hubFont = fonts?.getOrNull(value - HUB_CHOICE_BASE)
            if (hubFont != null) choose(hubFont, null) else onSelectFont(AppFontChoice.fromPreference(value))
        },
        helpText = stringResource(R.string.settings_customization_font_help),
        onResetToDefault = { onSelectFont(AppFontChoice.SYSTEM) }
    )
}

/** Achievement settings: unlock sounds from the Hub and the default one. Nothing to show without a Hub sound. */
@Composable
internal fun HubAchievementSounds(currentName: String?, onSelectDefault: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val sounds = rememberHubChoices(StoreKind.SOUNDS) { app, id -> StoreSoundPacks.file(app, id, "achievement") }
    if (sounds.isNullOrEmpty()) return
    val appliedId by produceState<String?>(HUB_ID_UNKNOWN, sounds, currentName) {
        value = if (currentName == null) null else StoreSoundPacks.appliedAchievementId(context)
    }
    val choose = rememberHubChooser()
    FadingLazyRow(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        items(sounds) { sound ->
            FilterChip(
                shape = neonChipShape(),
                selected = sound.id == appliedId,
                onClick = {
                    choose(sound) {
                        scope.launch {
                            StoreApplier(context).applyAchievementSound(sound.id, sound.name)
                            val _ = runCatching { RetroAchievementsBridge.nativePreviewSound(sound.content.absolutePath) }
                        }
                    }
                },
                colors = premiumFilterChipColors(),
                label = { Text(sound.name) }
            )
        }
        item {
            FilterChip(
                shape = neonChipShape(),
                selected = currentName == null,
                onClick = onSelectDefault,
                colors = premiumFilterChipColors(),
                label = { Text(stringResource(R.string.settings_ra_unlock_sound_default)) }
            )
        }
    }
}

/** One picture in the home background row. */
@Composable
internal fun HomeBackgroundCard(label: String, selected: Boolean, onClick: () -> Unit, picture: @Composable () -> Unit) {
    Surface(
        modifier = Modifier
            .width(156.dp)
            .aspectRatio(16f / 9f)
            .tvChosen(selected)
            .focusFrame(neonShape(14.dp), outlined = selected)
            .clickable(onClick = onClick),
        shape = neonShape(14.dp),
        color = MaterialTheme.colorScheme.surfaceVariant,
        border = BorderStroke(
            if (selected) 2.dp else 1.dp,
            if (selected) MaterialTheme.colorScheme.primary
            else MaterialTheme.colorScheme.outlineVariant
        )
    ) {
        Box(modifier = Modifier.fillMaxSize()) {
            picture()
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(
                        Brush.verticalGradient(
                            0.35f to Color.Transparent,
                            1f to Color.Black.copy(alpha = 0.82f)
                        )
                    )
            )
            Text(
                text = label,
                modifier = Modifier
                    .align(Alignment.BottomStart)
                    .padding(horizontal = 10.dp, vertical = 8.dp),
                style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.Bold),
                color = Color.White,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }
}
