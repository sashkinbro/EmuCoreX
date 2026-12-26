// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.DeleteForever
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.data.TouchLayoutDocument
import com.sbro.emucorex.data.TouchLayoutPreset
import com.sbro.emucorex.data.TouchLayoutPresetRepository
import com.sbro.emucorex.ui.common.AppAlertDialog
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.TextButton
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.ByteArrayInputStream
import java.text.DateFormat
import java.util.Date
import java.util.zip.ZipInputStream

/**
 * "My layouts": save the current touch layout under a name, switch between saved layouts, and move a
 * layout in or out as a file (the controls.json of a layout-only `.ecxcontrols`, or that package itself).
 */
@Composable
internal fun TouchLayoutsDialog(
    current: () -> TouchLayoutDocument,
    onApply: (TouchLayoutDocument) -> Unit,
    onDismiss: () -> Unit
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val repository = remember(context) { TouchLayoutPresetRepository(context) }
    var presets by remember { mutableStateOf<List<TouchLayoutPreset>?>(null) }
    var name by remember { mutableStateOf("") }
    var pendingDeleteId by remember { mutableStateOf<String?>(null) }
    val savedMessage = stringResource(R.string.controls_editor_layout_saved)
    val appliedMessage = stringResource(R.string.controls_editor_layout_applied)
    val exportedMessage = stringResource(R.string.controls_editor_layout_exported)
    val invalidMessage = stringResource(R.string.controls_editor_layout_invalid)
    val defaultName = stringResource(R.string.controls_editor_layout_default_name, (presets?.size ?: 0) + 1)
    val dateFormat = remember { DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT) }

    LaunchedEffect(repository) { presets = repository.list() }

    fun toast(message: String) = Toast.makeText(context, message, Toast.LENGTH_SHORT).show()

    val exportLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/json")
    ) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        val document = current()
        scope.launch {
            val written = withContext(Dispatchers.IO) {
                runCatching {
                    context.contentResolver.openOutputStream(uri, "wt")?.use {
                        it.write(document.encode().toByteArray(Charsets.UTF_8))
                    } != null
                }.getOrDefault(false)
            }
            toast(if (written) exportedMessage else invalidMessage)
        }
    }

    val importLauncher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            val document = withContext(Dispatchers.IO) { readLayoutDocument(context, uri) }
            if (document == null) {
                toast(invalidMessage)
                return@launch
            }
            onApply(document)
            // Keep the imported layout as a slot too, while there is room for it.
            if ((presets?.size ?: 0) < TouchLayoutPresetRepository.MAX_PRESETS) {
                presets = repository.add(document)
            }
            toast(appliedMessage)
        }
    }

    val list = presets
    val full = (list?.size ?: 0) >= TouchLayoutPresetRepository.MAX_PRESETS

    AppAlertDialog(
        onDismissRequest = onDismiss,
        icon = { Icon(Icons.Rounded.Save, contentDescription = null, tint = MaterialTheme.colorScheme.primary) },
        title = { Text(stringResource(R.string.controls_editor_layouts)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    stringResource(R.string.controls_editor_layouts_hint),
                    style = MaterialTheme.typography.bodyMedium
                )
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OutlinedTextField(
                        value = name,
                        onValueChange = { name = it.take(TouchLayoutDocument.MAX_NAME_LENGTH) },
                        singleLine = true,
                        enabled = !full,
                        placeholder = { Text(defaultName, maxLines = 1) },
                        label = { Text(stringResource(R.string.controls_editor_layout_name)) },
                        shape = neonShape(18.dp),
                        modifier = Modifier.weight(1f).testTag("controls_editor_layout_name")
                    )
                    OutlinedButton(
                        onClick = {
                            val document = current().copy(name = name.trim().ifEmpty { defaultName })
                            scope.launch {
                                presets = repository.add(document)
                                name = ""
                                toast(savedMessage)
                            }
                        },
                        enabled = list != null && !full,
                        shape = neonShape(18.dp),
                        // Same height as the outlined field next to it (56dp + its floating label inset).
                        modifier = Modifier.padding(top = 8.dp).heightIn(min = 56.dp).testTag("controls_editor_layout_save")
                    ) {
                        Text(stringResource(R.string.controls_editor_layout_save))
                    }
                }
                if (full) {
                    Text(
                        stringResource(R.string.controls_editor_layouts_full, TouchLayoutPresetRepository.MAX_PRESETS),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.error
                    )
                }
                when {
                    list == null -> Unit
                    list.isEmpty() -> Text(
                        stringResource(R.string.controls_editor_layouts_empty),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    else -> list.forEach { preset ->
                        val confirmDelete = pendingDeleteId == preset.id
                        Surface(
                            shape = neonShape(14.dp),
                            color = MaterialTheme.colorScheme.surfaceContainerHigh,
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Row(
                                modifier = Modifier.padding(start = 14.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Column(Modifier.weight(1f)) {
                                    Text(
                                        preset.document.name,
                                        style = MaterialTheme.typography.titleSmall,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                    Text(
                                        if (confirmDelete) {
                                            stringResource(R.string.controls_editor_layout_delete_confirm)
                                        } else {
                                            dateFormat.format(Date(preset.createdAtMillis))
                                        },
                                        style = MaterialTheme.typography.bodySmall,
                                        color = if (confirmDelete) {
                                            MaterialTheme.colorScheme.error
                                        } else {
                                            MaterialTheme.colorScheme.onSurfaceVariant
                                        }
                                    )
                                }
                                IconButton(onClick = {
                                    pendingDeleteId = null
                                    onApply(preset.document)
                                    toast(appliedMessage)
                                }) {
                                    Icon(
                                        Icons.Rounded.Check,
                                        contentDescription = stringResource(R.string.controls_editor_layout_apply),
                                        tint = MaterialTheme.colorScheme.primary
                                    )
                                }
                                // Deleting is permanent, so it takes a second tap on the same row.
                                IconButton(onClick = {
                                    if (confirmDelete) {
                                        pendingDeleteId = null
                                        scope.launch { presets = repository.remove(preset.id) }
                                    } else {
                                        pendingDeleteId = preset.id
                                    }
                                }) {
                                    Icon(
                                        if (confirmDelete) Icons.Rounded.DeleteForever else Icons.Rounded.Delete,
                                        contentDescription = stringResource(R.string.controls_editor_layout_delete),
                                        tint = if (confirmDelete) {
                                            MaterialTheme.colorScheme.error
                                        } else {
                                            MaterialTheme.colorScheme.onSurfaceVariant
                                        }
                                    )
                                }
                            }
                        }
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(
                        onClick = { importLauncher.launch(arrayOf("application/json", "application/zip", "application/octet-stream", "text/plain")) },
                        shape = neonShape(14.dp)
                    ) {
                        Icon(Icons.Rounded.FileDownload, contentDescription = null)
                        Text(stringResource(R.string.controls_editor_layout_import), modifier = Modifier.padding(start = 6.dp))
                    }
                    OutlinedButton(
                        onClick = {
                            val fileName = current().name.ifBlank { defaultName }
                                .replace(Regex("[^\\p{L}\\p{N} _-]"), "")
                                .trim()
                                .ifEmpty { "layout" }
                            exportLauncher.launch("$fileName.json")
                        },
                        shape = neonShape(14.dp)
                    ) {
                        Icon(Icons.Rounded.FileUpload, contentDescription = null)
                        Text(stringResource(R.string.controls_editor_layout_export), modifier = Modifier.padding(start = 6.dp))
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) { Text(stringResource(R.string.close)) }
        }
    )
}

/** Reads a layout from a JSON file or from the controls.json inside an `.ecxcontrols` package. */
private fun readLayoutDocument(context: Context, uri: Uri): TouchLayoutDocument? = runCatching {
    val limit = TouchLayoutDocument.MAX_DOCUMENT_BYTES
    val bytes = context.contentResolver.openInputStream(uri)?.use { input ->
        // A Store package carries skin images too, so allow more for the archive itself.
        val buffer = input.readNBytesCompat(limit * 16 + 1)
        if (buffer.size > limit * 16) return null
        buffer
    } ?: return null
    val fallbackName = displayName(context, uri)?.substringBeforeLast('.').orEmpty()
    val isZip = bytes.size > 4 && bytes[0] == 'P'.code.toByte() && bytes[1] == 'K'.code.toByte()
    val json = if (isZip) {
        ZipInputStream(ByteArrayInputStream(bytes)).use { zip ->
            generateSequence { zip.nextEntry }
                .firstOrNull { it.name == "controls.json" }
                ?.let { zip.readNBytesCompat(limit + 1) }
                ?.takeIf { it.size <= limit }
                ?.toString(Charsets.UTF_8)
        }
    } else {
        bytes.takeIf { it.size <= limit }?.toString(Charsets.UTF_8)
    }
    TouchLayoutDocument.decodeOrNull(json, fallbackName)
}.getOrNull()

private fun displayName(context: Context, uri: Uri): String? = runCatching {
    context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
        if (cursor.moveToFirst()) cursor.getString(0) else null
    }
}.getOrNull()

/** InputStream.readNBytes is API 33+; minSdk is 29. */
private fun java.io.InputStream.readNBytesCompat(max: Int): ByteArray {
    val out = java.io.ByteArrayOutputStream()
    val chunk = ByteArray(16 * 1024)
    var total = 0
    while (total < max) {
        val read = read(chunk, 0, minOf(chunk.size, max - total))
        if (read < 0) break
        out.write(chunk, 0, read)
        total += read
    }
    return out.toByteArray()
}
