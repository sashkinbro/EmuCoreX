// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.memorycards

import android.content.ActivityNotFoundException
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.ManagedActivityResultLauncher
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Checklist
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.SaveAlt
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.SelectAll
import androidx.compose.material.icons.rounded.SortByAlpha
import androidx.compose.material.icons.rounded.Storage
import androidx.compose.material3.Icon
import com.sbro.emucorex.ui.theme.style.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.data.MemoryCardInfo
import com.sbro.emucorex.data.memcard.SaveIcon
import com.sbro.emucorex.ui.common.AppAlertDialog
import com.sbro.emucorex.ui.common.AppMenu
import com.sbro.emucorex.ui.common.AppMenuDivider
import com.sbro.emucorex.ui.common.AppMenuItem
import com.sbro.emucorex.ui.common.FadingLazyVerticalGrid
import com.sbro.emucorex.ui.common.ScreenTopBar
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.common.cardOutline
import com.sbro.emucorex.ui.common.fadingHorizontalScroll
import com.sbro.emucorex.ui.common.focusFrame
import com.sbro.emucorex.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucorex.ui.common.showNoDocumentPickerMessage
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import com.sbro.emucorex.ui.theme.neon.neonButtonShape
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Button
import com.sbro.emucorex.ui.theme.style.CircularProgressIndicator
import com.sbro.emucorex.ui.theme.style.FilledTonalButton
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.TextButton
import java.text.DateFormat
import java.util.Date

/** The saves on one memory card, looked at and looked after as in the browser of the console. */
@Composable
fun MemoryCardSavesScreen(cardName: String, onBackClick: () -> Unit) {
    val viewModel: MemoryCardSavesViewModel = viewModel()
    val state by viewModel.state.collectAsState()
    val context = LocalContext.current
    var opened by rememberSaveable { mutableStateOf<String?>(null) }
    var copying by remember { mutableStateOf<List<String>?>(null) }
    var deleting by remember { mutableStateOf<List<String>?>(null) }
    // Kept with the page, for the system picker may outlive it.
    var exporting by rememberSaveable { mutableStateOf<List<String>>(emptyList()) }

    LaunchedEffect(cardName) { viewModel.open(cardName) }
    LaunchedEffect(viewModel) {
        viewModel.messages.collect { Toast.makeText(context, it, Toast.LENGTH_LONG).show() }
    }

    val importer = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { viewModel.import(it) }
    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        val names = exporting
        exporting = emptyList()
        if (uri != null && names.isNotEmpty()) viewModel.export(names, uri)
    }
    fun <T> ManagedActivityResultLauncher<T, *>.open(input: T) = try {
        launch(input)
    } catch (_: ActivityNotFoundException) {
        context.showNoDocumentPickerMessage()
    }
    val import = { importer.open(arrayOf("*/*")) }
    fun export(names: List<String>) {
        exporting = names
        val single = names.singleOrNull()
        exporter.open(
            if (single != null) "${MemoryCardSavesViewModel.fileName(single)}.psu"
            else "${MemoryCardSavesViewModel.fileName(cardName.removeSuffix(".ps2"))}-saves.zip"
        )
    }

    val marked = state.marked
    BackHandler(enabled = marked != null) { viewModel.stopMarking() }

    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    FadingLazyVerticalGrid(
        columns = GridCells.Adaptive(152.dp),
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(navigationBarsHorizontalPaddingValues()),
        contentPadding = PaddingValues(
            start = ScreenHorizontalPadding, end = ScreenHorizontalPadding, top = appScreenTopPadding(), bottom = 24.dp + bottomInset
        ),
        verticalArrangement = Arrangement.spacedBy(12.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        val whole: androidx.compose.foundation.lazy.grid.LazyGridItemSpanScope.() -> GridItemSpan = { GridItemSpan(maxLineSpan) }
        item(key = "top", span = whole) {
            ScreenTopBar(
                title = stringResource(R.string.card_saves_title),
                subtitle = cardName.removeSuffix(".ps2"),
                onBackClick = { if (marked != null) viewModel.stopMarking() else onBackClick() }
            ) {
                if (state.working) CircularProgressIndicator(Modifier.padding(end = 8.dp).size(20.dp), strokeWidth = 2.dp)
                SavesMenu(state, viewModel, import)
            }
        }
        item(key = "card", span = whole) { CardPanel(state, cardName) }
        if (state.saves.isNotEmpty()) {
            item(key = "actions", span = whole) {
                Row(
                    modifier = Modifier.fillMaxWidth().fadingHorizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    if (marked == null) {
                        ActionButton(Icons.Rounded.FileDownload, R.string.card_saves_import, enabled = !state.working, onClick = import)
                        ActionButton(Icons.Rounded.Checklist, R.string.files_mark) { viewModel.startMarking() }
                    } else {
                        val names = marked.toList()
                        val ready = names.isNotEmpty() && !state.working
                        ActionButton(Icons.Rounded.SelectAll, R.string.files_mark_all) { viewModel.markAll() }
                        ActionButton(Icons.Rounded.ContentCopy, R.string.card_saves_copy, enabled = ready) { copying = names }
                        ActionButton(Icons.Rounded.SaveAlt, R.string.memory_card_export_action, enabled = ready) { export(names) }
                        ActionButton(Icons.Rounded.DeleteOutline, R.string.delete, enabled = ready) { deleting = names }
                        ActionButton(Icons.Rounded.Close, R.string.cancel) { viewModel.stopMarking() }
                    }
                }
            }
        }
        when {
            state.loading && state.saves.isEmpty() -> item(key = "loading", span = whole) {
                Box(Modifier.fillMaxWidth().padding(48.dp), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
            }
            state.saves.isEmpty() -> item(key = "empty", span = whole) {
                EmptyCard(state, onImport = import, onFormat = viewModel::format)
            }
        }
        items(state.saves, key = { it.name }) { row ->
            SaveTile(
                row = row,
                marked = marked?.contains(row.name),
                onClick = { if (marked != null) viewModel.toggle(row.name) else opened = row.name },
                onLongClick = { if (marked != null) viewModel.toggle(row.name) else viewModel.startMarking(row.name) },
                modifier = Modifier.animateItem()
            )
        }
    }

    state.saves.firstOrNull { it.name == opened }?.let { row ->
        SaveDialog(
            row = row,
            working = state.working,
            onDismiss = { opened = null },
            onCopy = { copying = listOf(row.name) },
            onExport = { export(listOf(row.name)) },
            onDelete = { deleting = listOf(row.name) }
        )
    }
    copying?.let { names ->
        CopyDialog(
            cards = state.otherCards,
            onDismiss = { copying = null },
            onChosen = { card ->
                copying = null
                opened = null
                viewModel.copy(names, card)
            }
        )
    }
    deleting?.let { names ->
        DeleteDialog(
            rows = state.saves.filter { it.name in names },
            iconOf = viewModel::deleteIcon,
            onDismiss = { deleting = null },
            onDelete = {
                deleting = null
                opened = null
                viewModel.delete(names)
            }
        )
    }
    state.question?.let { question ->
        AppAlertDialog(
            onDismissRequest = viewModel::dropQuestion,
            icon = { Icon(Icons.Rounded.ContentCopy, contentDescription = null) },
            title = { Text(stringResource(R.string.card_saves_taken_title)) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(
                        text = question.taken.take(NAMES_SHOWN).joinToString("\n") + if (question.taken.size > NAMES_SHOWN) "\n…" else "",
                        fontWeight = FontWeight.SemiBold,
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Text(stringResource(R.string.card_saves_taken_message))
                }
            },
            dismissButton = { TextButton(onClick = viewModel::dropQuestion) { Text(stringResource(R.string.cancel)) } },
            confirmButton = {
                FilledTonalButton(shape = neonButtonShape(), onClick = question.replace) { Text(stringResource(R.string.files_replace)) }
            }
        )
    }
}

private const val NAMES_SHOWN = 4

@Composable
private fun SavesMenu(state: CardSavesState, viewModel: MemoryCardSavesViewModel, onImport: () -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        IconButton(onClick = { open = true }) {
            Icon(
                Icons.Rounded.MoreVert,
                contentDescription = stringResource(R.string.settings_more_options),
                tint = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
        AppMenu(expanded = open, onDismissRequest = { open = false }) {
            fun act(action: () -> Unit): () -> Unit = { open = false; action() }
            AppMenuItem(
                text = stringResource(R.string.card_saves_import), icon = Icons.Rounded.FileDownload,
                enabled = !state.working && state.problem != CardProblem.UNREADABLE, onClick = act(onImport)
            )
            AppMenuItem(
                text = stringResource(R.string.files_mark), icon = Icons.Rounded.Checklist,
                enabled = state.saves.isNotEmpty(), onClick = act { viewModel.startMarking() }
            )
            AppMenuDivider()
            for ((sort, label, icon) in listOf(
                Triple(SaveSort.DATE, R.string.home_sort_recent_desc, Icons.Rounded.Schedule),
                Triple(SaveSort.NAME, R.string.home_sort_title_asc, Icons.Rounded.SortByAlpha),
                Triple(SaveSort.SIZE, R.string.home_sort_size_desc, Icons.Rounded.Storage)
            )) {
                AppMenuItem(
                    text = stringResource(label), icon = icon, selected = state.sort == sort, emphasized = state.sort == sort,
                    onClick = act { viewModel.sort(sort) }
                )
            }
        }
    }
}

@Composable
private fun ActionButton(icon: ImageVector, label: Int, enabled: Boolean = true, onClick: () -> Unit) {
    OutlinedButton(onClick = onClick, enabled = enabled, shape = neonButtonShape()) {
        Icon(icon, contentDescription = null, modifier = Modifier.size(18.dp))
        Spacer(Modifier.width(8.dp))
        Text(stringResource(label), maxLines = 1)
    }
}

/** What card this is and how much room is left on it. */
@Composable
private fun CardPanel(state: CardSavesState, name: String) {
    val context = LocalContext.current
    val colors = MaterialTheme.colorScheme
    val total = state.totalBytes
    val free = state.freeBytes
    val taken = if (total != null && free != null) total - free else state.saves.sumOf { it.bytes }
    val filled = if (total != null && total > 0) taken.toFloat() / total else null
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(24.dp),
        color = colors.surface,
        tonalElevation = 1.dp,
        border = cardOutline()
    ) {
        Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            MemoryCardArt(Modifier.size(width = 50.dp, height = 70.dp), filled = filled)
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(
                    name.removeSuffix(".ps2"),
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                    color = colors.onSurface, maxLines = 1, overflow = TextOverflow.Ellipsis
                )
                if (!state.loading || state.saves.isNotEmpty()) {
                    Text(
                        state.marked?.let { stringResource(R.string.files_marked, it.size) }
                            ?: stringResource(R.string.card_saves_count, state.saves.size),
                        style = MaterialTheme.typography.bodyMedium, color = colors.onSurfaceVariant
                    )
                    if (state.problem == null) {
                        if (filled != null) {
                            LinearProgressIndicator(progress = { filled }, modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp))
                            Text(
                                stringResource(
                                    R.string.card_saves_room,
                                    cardSizeText(free ?: 0), cardSizeText(total ?: 0)
                                ),
                                style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant
                            )
                        } else {
                            Text(
                                stringResource(R.string.card_saves_folder_room, cardSizeText(taken)),
                                style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun SaveTile(row: SaveRow, marked: Boolean?, onClick: () -> Unit, onLongClick: () -> Unit, modifier: Modifier = Modifier) {
    val colors = MaterialTheme.colorScheme
    val context = LocalContext.current
    val shape = neonShape(20.dp)
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .focusFrame(shape, outlined = marked == true)
            .clip(shape)
            .combinedClickable(role = Role.Button, onLongClick = onLongClick, onClick = onClick)
            .semantics { if (marked != null) selected = marked },
        shape = shape,
        color = if (marked == true) colors.primaryContainer.copy(alpha = 0.42f) else colors.surface,
        tonalElevation = 1.dp,
        border = if (marked == true) BorderStroke(2.dp, colors.primary) else cardOutline()
    ) {
        Column {
            Box {
                SaveStage(row, row.icon, Modifier.fillMaxWidth().aspectRatio(1.3f))
                if (marked != null) {
                    Box(
                        Modifier
                            .align(Alignment.TopEnd)
                            .padding(10.dp)
                            .size(26.dp)
                            .background(if (marked) colors.primary else colors.surface.copy(alpha = 0.7f), CircleShape),
                        contentAlignment = Alignment.Center
                    ) {
                        if (marked) Icon(Icons.Rounded.Check, contentDescription = null, tint = colors.onPrimary, modifier = Modifier.size(17.dp))
                    }
                }
            }
            Column(Modifier.padding(horizontal = 12.dp, vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Text(
                    row.label,
                    style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.SemiBold),
                    color = colors.onSurface, minLines = 2, maxLines = 2, overflow = TextOverflow.Ellipsis
                )
                Text(
                    listOfNotNull(cardSizeText(row.bytes), row.changed.takeIf { it > 0 }?.let { DateFormat.getDateInstance(DateFormat.SHORT).format(Date(it)) })
                        .joinToString(" • "),
                    style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis
                )
            }
        }
    }
}

/** The icon on the colours its save asks for. */
@Composable
private fun SaveStage(row: SaveRow, icon: SaveIcon?, modifier: Modifier = Modifier, turn: (() -> Float)? = null) {
    val colors = MaterialTheme.colorScheme
    Box(
        modifier = modifier
            .background(colors.surfaceVariant.copy(alpha = 0.45f))
            .then(remember(row.title) { Modifier.saveBackground(row.title, alpha = 0.85f) }),
        contentAlignment = Alignment.Center
    ) {
        if (icon != null) {
            SaveIconView(icon, row.title, Modifier.fillMaxSize().padding(8.dp), seed = row.name.hashCode(), turn = turn)
        } else {
            Icon(MemoryCardIcon, contentDescription = null, tint = colors.onSurfaceVariant.copy(alpha = 0.45f), modifier = Modifier.size(40.dp))
        }
    }
}

@Composable
private fun SaveDialog(row: SaveRow, working: Boolean, onDismiss: () -> Unit, onCopy: () -> Unit, onExport: () -> Unit, onDelete: () -> Unit) {
    val context = LocalContext.current
    val colors = MaterialTheme.colorScheme
    // Turns by itself, as the chosen save on the console does, and a finger turns it further.
    var dragged by remember { mutableFloatStateOf(0f) }
    val opened = remember { System.nanoTime() }
    AppAlertDialog(
        onDismissRequest = onDismiss,
        showEyebrow = false,
        icon = { Icon(MemoryCardIcon, contentDescription = null) },
        title = { Text(row.label) },
        text = {
            BoxWithConstraints(Modifier.fillMaxWidth()) {
                val stage: @Composable (Modifier) -> Unit = { modifier ->
                    SaveStage(
                        row, row.icon,
                        modifier
                            .clip(neonShape(20.dp))
                            .pointerInput(Unit) { detectHorizontalDragGestures { _, amount -> dragged += amount / size.width * 3.5f } },
                        turn = { dragged + (System.nanoTime() - opened) / 1e9f * 0.8f }
                    )
                }
                val facts: @Composable (Modifier) -> Unit = { modifier ->
                    Column(modifier, verticalArrangement = Arrangement.spacedBy(12.dp)) {
                        row.game?.let { Fact(R.string.card_saves_game, it.title) }
                        if (row.changed > 0) {
                            Fact(R.string.card_saves_changed, DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(row.changed)))
                        }
                        Fact(
                            R.string.card_saves_size,
                            cardSizeText(row.bytes) + " • " + stringResource(R.string.card_saves_files, row.files)
                        )
                        Fact(R.string.card_saves_folder, row.name)
                        Row(
                            Modifier.fillMaxWidth().fadingHorizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            ActionButton(Icons.Rounded.ContentCopy, R.string.card_saves_copy, enabled = !working, onClick = onCopy)
                            ActionButton(Icons.Rounded.SaveAlt, R.string.memory_card_export_action, enabled = !working, onClick = onExport)
                            ActionButton(Icons.Rounded.DeleteOutline, R.string.delete, enabled = !working, onClick = onDelete)
                        }
                    }
                }
                if (maxWidth > 560.dp) {
                    Row(horizontalArrangement = Arrangement.spacedBy(18.dp), verticalAlignment = Alignment.CenterVertically) {
                        stage(Modifier.width(220.dp).aspectRatio(1f))
                        facts(Modifier.weight(1f))
                    }
                } else {
                    Column(verticalArrangement = Arrangement.spacedBy(16.dp)) {
                        stage(Modifier.fillMaxWidth().aspectRatio(1.35f))
                        facts(Modifier.fillMaxWidth())
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.close), color = colors.primary) } }
    )
}

@Composable
private fun Fact(label: Int, value: String) {
    Column {
        Text(stringResource(label), style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(value, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurface)
    }
}

@Composable
private fun CopyDialog(cards: List<MemoryCardInfo>, onDismiss: () -> Unit, onChosen: (MemoryCardInfo) -> Unit) {
    val colors = MaterialTheme.colorScheme
    val context = LocalContext.current
    AppAlertDialog(
        onDismissRequest = onDismiss,
        icon = { Icon(Icons.Rounded.ContentCopy, contentDescription = null) },
        title = { Text(stringResource(R.string.card_saves_copy_title)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (cards.isEmpty()) Text(stringResource(R.string.card_saves_no_other))
                for (card in cards) {
                    val shape = neonShape(18.dp)
                    Surface(
                        onClick = { onChosen(card) },
                        modifier = Modifier.fillMaxWidth(),
                        shape = shape,
                        color = colors.surfaceVariant.copy(alpha = 0.42f),
                        border = cardOutline()
                    ) {
                        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                            MemoryCardArt(Modifier.size(width = 30.dp, height = 42.dp))
                            Column(Modifier.weight(1f)) {
                                Text(
                                    card.name.removeSuffix(".ps2"), style = MaterialTheme.typography.titleSmall,
                                    color = colors.onSurface, maxLines = 1, overflow = TextOverflow.Ellipsis
                                )
                                Text(
                                    if (card.isFolder) stringResource(R.string.memory_card_type_folder_title) else cardSizeText(card.sizeBytes, ofFile = true),
                                    style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant
                                )
                            }
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } }
    )
}

@Composable
private fun DeleteDialog(rows: List<SaveRow>, iconOf: suspend (SaveRow) -> SaveIcon?, onDismiss: () -> Unit, onDelete: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    val single = rows.singleOrNull()
    val icon by produceState(single?.icon, single?.name) { value = single?.let { iconOf(it) } }
    AppAlertDialog(
        onDismissRequest = onDismiss,
        iconContainerColor = colors.errorContainer,
        icon = { Icon(Icons.Rounded.DeleteOutline, contentDescription = null, tint = colors.onErrorContainer) },
        title = { Text(stringResource(R.string.files_delete_title)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(14.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                if (single != null && icon != null) {
                    SaveStage(single, icon, Modifier.size(150.dp).clip(neonShape(20.dp)))
                }
                Text(
                    if (single != null) stringResource(R.string.files_delete_one, single.label) else stringResource(R.string.files_delete_many, rows.size),
                    modifier = Modifier.fillMaxWidth()
                )
            }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
        confirmButton = {
            Button(
                onClick = onDelete,
                colors = androidx.compose.material3.ButtonDefaults.buttonColors(containerColor = colors.error, contentColor = colors.onError)
            ) { Text(stringResource(R.string.delete)) }
        }
    )
}

@Composable
private fun EmptyCard(state: CardSavesState, onImport: () -> Unit, onFormat: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    val (title, text) = when (state.problem) {
        CardProblem.NEW -> R.string.card_saves_new_title to R.string.card_saves_new_text
        CardProblem.UNREADABLE -> R.string.card_saves_unreadable_title to R.string.card_saves_unreadable_text
        null -> R.string.card_saves_empty_title to R.string.card_saves_empty_text
    }
    Surface(modifier = Modifier.fillMaxWidth(), shape = neonShape(24.dp), color = colors.surface, tonalElevation = 1.dp, border = cardOutline()) {
        Column(
            Modifier.fillMaxWidth().padding(horizontal = 24.dp, vertical = 28.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Box(
                Modifier.padding(bottom = 8.dp).size(88.dp).background(colors.primary.copy(alpha = 0.1f), CircleShape),
                contentAlignment = Alignment.Center
            ) { Icon(MemoryCardIcon, contentDescription = null, tint = colors.primary, modifier = Modifier.size(42.dp)) }
            Text(
                stringResource(title), style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                color = colors.onSurface, textAlign = TextAlign.Center
            )
            Text(
                stringResource(text), style = MaterialTheme.typography.bodyMedium, color = colors.onSurfaceVariant,
                textAlign = TextAlign.Center, modifier = Modifier.widthIn(max = 460.dp)
            )
            if (state.problem != CardProblem.UNREADABLE) {
                Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    if (state.problem == CardProblem.NEW) {
                        FilledTonalButton(shape = neonButtonShape(), enabled = !state.working, onClick = onFormat) { Text(stringResource(R.string.card_saves_format)) }
                    }
                    ActionButton(Icons.Rounded.FileDownload, R.string.card_saves_import, enabled = !state.working, onClick = onImport)
                }
            }
        }
    }
}
