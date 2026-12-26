// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.DeveloperBoard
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
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.BiosRomInfo
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.ui.common.AppAlertDialog
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.TextButton
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private data class BiosImageOption(val fileName: String, val info: BiosRomInfo?)

private data class BiosImageState(val options: List<BiosImageOption>, val bootFileName: String?)

/**
 * "BIOS image" setting: shown when the BIOS folder holds more than one image, so the user can choose
 * which one boots instead of getting the automatic (alphabetical) pick.
 */
@Composable
internal fun BiosImagePickerItem(biosPath: String?) {
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val preferred by preferences.biosFileName.collectAsState(initial = null)
    val scope = rememberCoroutineScope()
    var state by remember { mutableStateOf<BiosImageState?>(null) }
    var showDialog by remember { mutableStateOf(false) }

    LaunchedEffect(biosPath, preferred) {
        state = withContext(Dispatchers.IO) {
            runCatching {
                val selection = DocumentPathResolver.prepareBiosSelection(context, biosPath, preferred)
                    ?: return@runCatching null
                val options = DocumentPathResolver.listBiosImages(selection.directoryPath)
                    .map { BiosImageOption(it.name, BiosRomInfo.read(it)) }
                BiosImageState(options, selection.fileName)
            }.getOrNull()
        }
    }

    val current = state ?: return
    if (current.options.size < 2) return
    val automatic = preferred == null || current.options.none { it.fileName == preferred }
    val bootOption = current.options.firstOrNull { it.fileName == current.bootFileName }
    val value = when {
        bootOption == null -> stringResource(R.string.settings_bios_image_auto)
        automatic -> stringResource(R.string.settings_bios_image_auto_value, biosOptionTitle(bootOption))
        else -> biosOptionTitle(bootOption)
    }

    SettingsItem(
        icon = Icons.Rounded.DeveloperBoard,
        label = stringResource(R.string.settings_bios_image),
        value = value,
        onClick = { showDialog = true },
        helpText = stringResource(R.string.settings_help_bios_image)
    )

    if (showDialog) {
        fun choose(fileName: String?) {
            showDialog = false
            scope.launch { preferences.setBiosFileName(fileName) }
        }
        AppAlertDialog(
            onDismissRequest = { showDialog = false },
            icon = { Icon(Icons.Rounded.DeveloperBoard, contentDescription = null, tint = MaterialTheme.colorScheme.primary) },
            title = { Text(stringResource(R.string.settings_bios_image)) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(stringResource(R.string.settings_bios_image_desc), style = MaterialTheme.typography.bodyMedium)
                    BiosOptionRow(
                        title = stringResource(R.string.settings_bios_image_auto),
                        subtitle = stringResource(R.string.settings_bios_image_auto_desc),
                        selected = automatic,
                        onClick = { choose(null) }
                    )
                    current.options.forEach { option ->
                        BiosOptionRow(
                            title = biosOptionTitle(option),
                            subtitle = option.fileName,
                            selected = !automatic && option.fileName == preferred,
                            onClick = { choose(option.fileName) }
                        )
                    }
                }
            },
            confirmButton = {
                TextButton(onClick = { showDialog = false }) { Text(stringResource(R.string.close)) }
            }
        )
    }
}

@Composable
private fun biosOptionTitle(option: BiosImageOption): String {
    val info = option.info ?: return option.fileName
    val region = when (info.region) {
        BiosRomInfo.Region.JAPAN -> stringResource(R.string.settings_bios_region_japan)
        BiosRomInfo.Region.USA -> stringResource(R.string.settings_bios_region_usa)
        BiosRomInfo.Region.EUROPE -> stringResource(R.string.settings_bios_region_europe)
        BiosRomInfo.Region.ASIA -> stringResource(R.string.settings_bios_region_asia)
        BiosRomInfo.Region.CHINA -> stringResource(R.string.settings_bios_region_china)
        BiosRomInfo.Region.OTHER -> info.regionCode.toString()
    }
    return listOfNotNull("v${info.version}", region, info.date).joinToString(" · ")
}

@Composable
private fun BiosOptionRow(title: String, subtitle: String, selected: Boolean, onClick: () -> Unit) {
    Surface(
        selected = selected,
        onClick = onClick,
        shape = neonShape(14.dp),
        color = if (selected) MaterialTheme.colorScheme.primaryContainer else MaterialTheme.colorScheme.surfaceContainerHigh,
        modifier = Modifier.fillMaxWidth()
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Column(Modifier.weight(1f)) {
                Text(
                    title,
                    style = MaterialTheme.typography.titleSmall,
                    color = if (selected) MaterialTheme.colorScheme.onPrimaryContainer else MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = if (selected) {
                        MaterialTheme.colorScheme.onPrimaryContainer.copy(alpha = 0.8f)
                    } else {
                        MaterialTheme.colorScheme.onSurfaceVariant
                    },
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis
                )
            }
            if (selected) {
                Icon(
                    Icons.Rounded.CheckCircle,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.onPrimaryContainer,
                    modifier = Modifier.size(22.dp)
                )
            }
        }
    }
}
