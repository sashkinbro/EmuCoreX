// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.relocation.BringIntoViewRequester
import androidx.compose.foundation.relocation.bringIntoViewRequester
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.SearchOff
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.drawOutline
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.ui.common.cardOutline
import com.sbro.emucorex.ui.common.rememberDebouncedClick
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Surface
import kotlinx.coroutines.delay
import com.sbro.emucorex.ui.theme.style.IconButton

/** The search box in the settings top bar: ready to type in as soon as it opens. */
@Composable
internal fun SettingsSearchField(query: String, onQueryChange: (String) -> Unit, modifier: Modifier = Modifier) {
    val focus = remember { FocusRequester() }
    val focusManager = LocalFocusManager.current
    val keyboard = LocalSoftwareKeyboardController.current
    LaunchedEffect(Unit) {
        focus.requestFocus()
        keyboard?.show()
    }
    val colors = MaterialTheme.colorScheme
    OutlinedTextField(
        value = query,
        onValueChange = onQueryChange,
        modifier = modifier
            .fillMaxWidth()
            .focusRequester(focus)
            .onPreviewKeyEvent { event ->
                // One line of text has no use for Down; without this a remote could not leave it.
                event.key == Key.DirectionDown && event.type == KeyEventType.KeyDown && focusManager.moveFocus(FocusDirection.Down)
            },
        singleLine = true,
        shape = neonShape(18.dp),
        placeholder = {
            Text(
                text = stringResource(R.string.settings_search_placeholder),
                color = colors.onSurfaceVariant.copy(alpha = 0.7f),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        },
        leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, tint = colors.primary) },
        trailingIcon = if (query.isEmpty()) null else {
            {
                IconButton(onClick = { onQueryChange(""); focus.requestFocus() }) {
                    Icon(
                        Icons.Rounded.Close,
                        contentDescription = stringResource(R.string.home_search_clear),
                        tint = colors.onSurfaceVariant
                    )
                }
            }
        },
        keyboardOptions = KeyboardOptions(autoCorrectEnabled = false, imeAction = ImeAction.Search),
        keyboardActions = KeyboardActions(onSearch = { keyboard?.hide() }),
        colors = OutlinedTextFieldDefaults.colors(
            focusedBorderColor = colors.primary.copy(alpha = 0.6f),
            unfocusedBorderColor = colors.outlineVariant.copy(alpha = 0.5f),
            focusedContainerColor = colors.surfaceVariant.copy(alpha = 0.25f),
            unfocusedContainerColor = colors.surfaceVariant.copy(alpha = 0.25f)
        )
    )
}

/** One found option: its name with the match marked, where it is, and what else matched. */
@Composable
internal fun SettingsSearchResult(hit: SettingsSearchHit, onOpen: (SettingsSearchEntry) -> Unit) {
    val entry = hit.entry
    val shape = neonShape(18.dp)
    val colors = MaterialTheme.colorScheme
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp),
        shape = shape,
        border = cardOutline(),
        color = colors.surfaceVariant.copy(alpha = 0.3f),
        onClick = rememberDebouncedClick { onOpen(entry) }
    ) {
        Row(
            modifier = Modifier.padding(14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .clip(neonShape(12.dp))
                    .background(colors.primary.copy(alpha = 0.1f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(entry.tab.icon(), contentDescription = null, tint = colors.primary, modifier = Modifier.size(20.dp))
            }
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = markMatches(entry.title, hit.marks, SpanStyle(color = colors.primary, fontWeight = FontWeight.Bold)),
                    style = MaterialTheme.typography.bodyLarge,
                    color = colors.onSurface
                )
                Text(
                    text = entry.path,
                    style = MaterialTheme.typography.bodySmall,
                    color = colors.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                if (hit.snippet != null) {
                    Text(
                        text = hit.snippet,
                        style = MaterialTheme.typography.bodySmall,
                        color = colors.primary.copy(alpha = 0.85f),
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
    }
}

internal fun markMatches(text: String, marks: List<IntRange>, style: SpanStyle): AnnotatedString = buildAnnotatedString {
    append(text)
    for (mark in marks) addStyle(style, mark.first, mark.last + 1)
}

@Composable
internal fun SettingsSearchEmpty() {
    Column(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 24.dp, vertical = 28.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Icon(
            Icons.Rounded.SearchOff,
            contentDescription = null,
            tint = MaterialTheme.colorScheme.primary.copy(alpha = 0.7f),
            modifier = Modifier.size(44.dp)
        )
        Text(
            text = stringResource(R.string.settings_search_no_results),
            style = MaterialTheme.typography.titleMedium,
            color = MaterialTheme.colorScheme.onSurface,
            textAlign = TextAlign.Center
        )
        Text(
            text = stringResource(R.string.settings_search_no_results_hint),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            textAlign = TextAlign.Center
        )
    }
}

/**
 * The option a search result leads to, until it has been pointed out. The option named [title]
 * shows itself; if none does (an option that is off leads to another), the row [key] is shown.
 */
@Stable
internal class SettingsJump(val tab: SettingsTab, val key: String?, val title: String) {
    var active by mutableStateOf(true)
        private set
    var taken = false
        private set

    /** Only the first option named [title] is pointed out. */
    fun take(): Boolean = !taken.also { taken = true }

    fun done() {
        active = false
    }
}

internal val LocalSettingsJump = compositionLocalOf<SettingsJump?> { null }

/** Points the row [key] out when a search result leads to it and no option in it does so itself. */
@Composable
internal fun Modifier.settingsJumpRow(key: String): Modifier {
    val jump = LocalSettingsJump.current
    if (jump == null || jump.key != key || !jump.active) return this
    return settingsJumpHighlight(jump, neonShape(18.dp), inset = 8.dp, isRow = true)
}

/**
 * Points this option out when a search result leads to its [title], and scrolls to it inside a
 * long item. [inset] keeps the frame off the card's edge where the option spans all of it.
 */
@Composable
internal fun Modifier.settingsJumpAnchor(title: String, inset: Dp = 0.dp): Modifier {
    val jump = LocalSettingsJump.current
    if (jump == null || jump.title != title || !jump.active) return this
    if (!remember(jump) { jump.take() }) return this
    val requester = remember(jump) { BringIntoViewRequester() }
    LaunchedEffect(jump) { requester.bringIntoView() }
    return bringIntoViewRequester(requester).settingsJumpHighlight(jump, neonShape(18.dp), inset)
}

/** Two soft pulses over the option, and the focus on it for a gamepad or a keyboard. */
@Composable
private fun Modifier.settingsJumpHighlight(jump: SettingsJump, shape: Shape, inset: Dp, isRow: Boolean = false): Modifier {
    val glow = remember(jump) { Animatable(0f) }
    val focus = remember(jump) { FocusRequester() }
    val inputMode = LocalInputModeManager.current
    LaunchedEffect(jump) {
        withFrameNanos {}
        if (isRow && jump.taken) return@LaunchedEffect
        // With touch only a text field could take it, and the keyboard would open.
        if (inputMode.inputMode != InputMode.Touch) focus.requestFocus()
        glow.animateTo(1f, tween(220))
        glow.animateTo(0.35f, tween(260))
        glow.animateTo(1f, tween(260))
        delay(450)
        glow.animateTo(0f, tween(600))
        jump.done()
    }
    val color = MaterialTheme.colorScheme.primary
    return focusRequester(focus).drawWithContent {
        drawContent()
        val strength = glow.value
        if (strength == 0f) return@drawWithContent
        val side = inset.toPx()
        val outline = shape.createOutline(Size(size.width - 2 * side, size.height), layoutDirection, this)
        translate(left = side) {
            drawOutline(outline, color, alpha = 0.14f * strength)
            drawOutline(outline, color, alpha = 0.9f * strength, style = Stroke(2.dp.toPx()))
        }
    }
}
