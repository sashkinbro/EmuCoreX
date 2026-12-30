// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.ui.common.tvReadable
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.OpenInNew
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.ErrorOutline
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowUp
import androidx.compose.material.icons.rounded.NewReleases
import androidx.compose.material.icons.rounded.Refresh
import com.sbro.emucorex.ui.theme.style.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.core.AppUpdateRelease
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonButtonShape

/**
 * The Updates tab: the release history as rows of the settings list. A release opens its
 * details (notes, the parallel package, the release page) in place.
 */
internal fun SettingsListBuilder<SettingsTabEnv>.updatesTab() {
    section("updates-history", R.string.settings_updates_history_title) {
        with(env) {
            val update = uiState.appUpdate
            val releases = update.releaseHistory
            row("intro") {
                ReleaseHistoryIntro(
                    state = uiState.appUpdate,
                    onLoad = { force -> viewModel.loadAppReleaseHistory(showErrors = true, force = force) }
                )
            }
            when {
                update.historyLoading && releases.isEmpty() -> row("loading") {
                    Box(modifier = Modifier.padding(horizontal = 16.dp)) {
                        UpdateInfoRow(
                            icon = Icons.Rounded.Refresh,
                            title = stringResource(R.string.settings_updates_history_loading),
                            body = stringResource(R.string.settings_updates_source_body)
                        )
                    }
                }
                update.historyErrorMessage != null && releases.isEmpty() -> row("error") {
                    Box(modifier = Modifier.padding(horizontal = 16.dp)) {
                        UpdateInfoRow(
                            icon = Icons.Rounded.ErrorOutline,
                            title = stringResource(R.string.settings_updates_history_error),
                            body = uiState.appUpdate.historyErrorMessage.orEmpty()
                        )
                    }
                }
                releases.isEmpty() -> row("empty") {
                    Text(
                        text = stringResource(R.string.settings_updates_history_empty),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.padding(horizontal = 16.dp)
                    )
                }
                else -> {
                    releases.forEachIndexed { index, release ->
                        row("release:$index:${release.tagName}", contentType = "settings-release") {
                            ReleaseHistoryItem(release)
                        }
                    }
                    if (update.historyErrorMessage != null) {
                        row("refresh-error") {
                            Text(
                                text = uiState.appUpdate.historyErrorMessage.orEmpty(),
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.error,
                                modifier = Modifier.padding(horizontal = 16.dp)
                            )
                        }
                    }
                }
            }
        }
    }
}

/** What the history is, and the refresh button. Loads the history the first time the tab shows. */
@Composable
private fun ReleaseHistoryIntro(
    state: AppUpdateUiState,
    onLoad: (force: Boolean) -> Unit
) {
    LaunchedEffect(Unit) {
        if (state.releaseHistory.isEmpty() && !state.historyLoading) {
            onLoad(false)
        }
    }
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Text(
            text = stringResource(R.string.settings_updates_history_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.weight(1f)
        )
        OutlinedButton(
            shape = neonButtonShape(),
            onClick = { onLoad(true) },
            enabled = !state.historyLoading
        ) {
            Icon(Icons.Rounded.Refresh, contentDescription = null, modifier = Modifier.size(17.dp))
        }
    }
}

/** A release: its name and summary; a tap opens its details below. */
@Composable
private fun ReleaseHistoryItem(release: AppUpdateRelease) {
    var expanded by rememberSaveable(release.tagName) { mutableStateOf(false) }
    Column(
        modifier = Modifier.padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        ReleaseHistoryRow(
            release = release,
            expanded = expanded,
            onClick = { expanded = !expanded }
        )
        AnimatedVisibility(visible = expanded) {
            ReleaseDetails(release)
        }
    }
}

@Composable
private fun ReleaseHistoryRow(
    release: AppUpdateRelease,
    expanded: Boolean,
    onClick: () -> Unit
) {
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .fillMaxWidth(),
        shape = shape,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.24f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f)),
        onClick = onClick
    ) {
        Row(
            modifier = Modifier.padding(12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(40.dp)
                    .background(
                        color = MaterialTheme.colorScheme.primary.copy(alpha = 0.10f),
                        shape = neonShape(14.dp)
                    ),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.NewReleases,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(21.dp)
                )
            }
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Text(
                    text = release.displayName,
                    style = MaterialTheme.typography.bodyLarge.copy(fontWeight = FontWeight.SemiBold),
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = releaseHistorySummary(release),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
            Icon(
                imageVector = if (expanded) Icons.Rounded.KeyboardArrowUp else Icons.Rounded.KeyboardArrowDown,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary,
                modifier = Modifier.size(24.dp)
            )
        }
    }
}

/** What the release dialog used to show: version, date, notes, the parallel package, the page. */
@Composable
private fun ReleaseDetails(release: AppUpdateRelease) {
    val uriHandler = LocalUriHandler.current
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            UpdateMetric(
                label = stringResource(R.string.settings_updates_version_label),
                value = release.tagName.ifBlank { release.displayName },
                modifier = Modifier.weight(1f)
            )
            UpdateMetric(
                label = stringResource(R.string.settings_updates_published_label),
                value = formatReleaseDate(release.publishedAt),
                modifier = Modifier.weight(1f)
            )
        }

        UpdateDetailCard(
            title = stringResource(R.string.settings_updates_release_notes_title),
            modifier = Modifier.tvReadable(neonShape(18.dp))
        ) {
            Text(
                text = displayReleaseNotes(release.body)
                    .ifBlank { stringResource(R.string.settings_updates_release_notes_empty) },
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }

        UpdateDetailCard(title = stringResource(R.string.settings_updates_parallel_title)) {
            UpdateInfoRow(
                icon = Icons.Rounded.CloudDownload,
                title = if (release.hasParallelApk) {
                    stringResource(R.string.settings_updates_parallel_package)
                } else {
                    stringResource(R.string.settings_updates_parallel_unavailable)
                },
                body = if (release.hasParallelApk) {
                    formatBytes(release.parallelApkSizeBytes)
                } else {
                    stringResource(R.string.settings_updates_parallel_body)
                }
            )
            Button(
                shape = neonButtonShape(),
                onClick = {
                    release.parallelApkDownloadUrl
                        ?.takeIf(String::isNotBlank)
                        ?.let(uriHandler::openUri)
                },
                enabled = release.hasParallelApk,
                modifier = Modifier.fillMaxWidth()
            ) {
                Icon(
                    imageVector = Icons.Rounded.CloudDownload,
                    contentDescription = null,
                    modifier = Modifier.size(18.dp)
                )
                Text(
                    text = stringResource(R.string.settings_updates_parallel_download),
                    modifier = Modifier.padding(start = 8.dp)
                )
            }
        }

        if (!release.apkDownloadUrl.isNullOrBlank()) {
            UpdateDetailCard(title = stringResource(R.string.settings_updates_regular_title)) {
                UpdateInfoRow(
                    icon = Icons.Rounded.CloudDownload,
                    title = stringResource(R.string.settings_updates_regular_package),
                    body = formatBytes(release.apkSizeBytes) + "\n" +
                        stringResource(R.string.settings_updates_regular_hint)
                )
                Button(
                    shape = neonButtonShape(),
                    onClick = { uriHandler.openUri(release.apkDownloadUrl) },
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(
                        imageVector = Icons.Rounded.CloudDownload,
                        contentDescription = null,
                        modifier = Modifier.size(18.dp)
                    )
                    Text(
                        text = stringResource(R.string.settings_updates_parallel_download),
                        modifier = Modifier.padding(start = 8.dp)
                    )
                }
            }
        }

        Button(
            shape = neonButtonShape(),
            onClick = { release.htmlUrl.takeIf(String::isNotBlank)?.let(uriHandler::openUri) },
            modifier = Modifier.fillMaxWidth()
        ) {
            Icon(Icons.AutoMirrored.Rounded.OpenInNew, contentDescription = null, modifier = Modifier.size(18.dp))
            Text(
                text = stringResource(R.string.settings_updates_open_release),
                modifier = Modifier.padding(start = 8.dp)
            )
        }
    }
}

@Composable
private fun UpdateMetric(label: String, value: String, modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier,
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.24f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f))
    ) {
        Column(modifier = Modifier.padding(12.dp)) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Text(
                text = value,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface
            )
        }
    }
}

@Composable
private fun UpdateInfoRow(icon: ImageVector, title: String, body: String) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.Top
    ) {
        Icon(
            imageVector = icon,
            contentDescription = null,
            tint = MaterialTheme.colorScheme.primary,
            modifier = Modifier
                .padding(top = 2.dp)
                .size(22.dp)
        )
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyLarge.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface
            )
            Text(
                text = body,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

/** A titled panel inside a release's details. */
@Composable
private fun UpdateDetailCard(
    title: String,
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.24f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.62f))
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurface
            )
            content()
        }
    }
}

private fun formatBytes(bytes: Long?): String {
    bytes ?: return "-"
    if (bytes < 1024L) return "$bytes B"
    val units = listOf("KB", "MB", "GB")
    var value = bytes.toDouble() / 1024.0
    var unitIndex = 0
    while (value >= 1024.0 && unitIndex < units.lastIndex) {
        value /= 1024.0
        unitIndex++
    }
    return String.format(Locale.US, "%.1f %s", value, units[unitIndex])
}

private fun releaseHistorySummary(release: AppUpdateRelease): String {
    return listOfNotNull(
        release.tagName.takeIf { it.isNotBlank() },
        formatReleaseDate(release.publishedAt).takeIf { it != "-" },
        formatBytes(release.apkSizeBytes).takeIf { it != "-" }
    ).joinToString(" • ")
}

private fun formatReleaseDate(value: String): String {
    if (value.isBlank()) return "-"
    return runCatching {
        Instant.parse(value)
            .atZone(ZoneId.systemDefault())
            .format(DateTimeFormatter.ofPattern("MMM d, yyyy", Locale.US))
    }.getOrDefault(value.substringBefore('T').ifBlank { "-" })
}

private fun displayReleaseNotes(body: String): String {
    return body
        .replace("\r\n", "\n")
        .lines()
        .dropWhile { line ->
            val trimmed = line.trim()
            trimmed.isBlank() ||
                trimmed.contains("Full Changelog", ignoreCase = true) ||
                (trimmed.contains("github.com/", ignoreCase = true) && trimmed.contains("/compare/", ignoreCase = true))
        }
        .joinToString("\n")
        .replace("**", "")
        .trim()
}
