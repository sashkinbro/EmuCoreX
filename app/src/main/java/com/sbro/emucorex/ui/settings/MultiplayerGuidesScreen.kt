// SPDX-FileCopyrightText: 2026 EmuCoreX contributors
// SPDX-License-Identifier: GPL-3.0+

package com.sbro.emucorex.ui.settings

import androidx.annotation.StringRes
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.Public
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.ui.theme.neon.neonShape
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.getValue
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.animation.AnimatedVisibility

internal enum class MultiplayerGuideId { Online, LocalLink, InternetLink }

/**
 * A multiplayer guide in the Network tab: its name and summary; a tap opens the guide (what it
 * is for, what it needs, the steps, the limits) in place.
 */
@Composable
internal fun MultiplayerGuideItem(guide: MultiplayerGuideId) {
    var expanded by rememberSaveable(guide) { mutableStateOf(false) }
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        SettingsItem(
            icon = multiplayerGuideIcon(guide),
            label = stringResource(multiplayerGuideTitle(guide)),
            value = stringResource(multiplayerGuideSummary(guide)),
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.68f)),
            onClick = { expanded = !expanded }
        )
        AnimatedVisibility(visible = expanded) {
            Column(
                modifier = Modifier.padding(horizontal = 16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                GuidePart(R.string.network_guide_purpose, multiplayerGuidePurpose(guide))
                GuidePart(R.string.network_guide_requirements, multiplayerGuideRequirements(guide))
                GuidePart(R.string.network_guide_steps, multiplayerGuideSteps(guide))
                GuidePart(R.string.network_guide_limits, multiplayerGuideLimits(guide))
            }
        }
    }
}

@Composable
private fun GuidePart(@StringRes title: Int, @StringRes body: Int) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(22.dp),
        colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surface),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.68f))
    ) {
        Column(
            modifier = Modifier.padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Text(stringResource(title), style = MaterialTheme.typography.titleLarge)
            Text(
                text = stringResource(body),
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

private fun multiplayerGuideIcon(guide: MultiplayerGuideId): ImageVector = when (guide) {
    MultiplayerGuideId.Online -> Icons.Rounded.Public
    MultiplayerGuideId.LocalLink -> Icons.Rounded.Link
    MultiplayerGuideId.InternetLink -> Icons.Rounded.Public
}

/** What the settings search finds a guide by. */
internal fun multiplayerGuideTerms(guide: MultiplayerGuideId) = searchAs(
    multiplayerGuideTitle(guide), R.string.network_guides_title, multiplayerGuideSummary(guide), multiplayerGuidePurpose(guide)
)

@StringRes
private fun multiplayerGuideTitle(guide: MultiplayerGuideId): Int = when (guide) {
    MultiplayerGuideId.Online -> R.string.network_online_title
    MultiplayerGuideId.LocalLink -> R.string.network_local_link_title
    MultiplayerGuideId.InternetLink -> R.string.network_internet_link_title
}

@StringRes
private fun multiplayerGuideSummary(guide: MultiplayerGuideId): Int = when (guide) {
    MultiplayerGuideId.Online -> R.string.network_online_desc
    MultiplayerGuideId.LocalLink -> R.string.network_local_link_desc
    MultiplayerGuideId.InternetLink -> R.string.network_internet_link_desc
}

@StringRes
private fun multiplayerGuidePurpose(guide: MultiplayerGuideId): Int = when (guide) {
    MultiplayerGuideId.Online -> R.string.network_guide_online_purpose
    MultiplayerGuideId.LocalLink -> R.string.network_guide_local_purpose
    MultiplayerGuideId.InternetLink -> R.string.network_guide_internet_purpose
}

@StringRes
private fun multiplayerGuideRequirements(guide: MultiplayerGuideId): Int = when (guide) {
    MultiplayerGuideId.Online -> R.string.network_guide_online_requirements
    MultiplayerGuideId.LocalLink -> R.string.network_guide_local_requirements
    MultiplayerGuideId.InternetLink -> R.string.network_guide_internet_requirements
}

@StringRes
private fun multiplayerGuideSteps(guide: MultiplayerGuideId): Int = when (guide) {
    MultiplayerGuideId.Online -> R.string.network_guide_online_steps
    MultiplayerGuideId.LocalLink -> R.string.network_guide_local_steps
    MultiplayerGuideId.InternetLink -> R.string.network_guide_internet_steps
}

@StringRes
private fun multiplayerGuideLimits(guide: MultiplayerGuideId): Int = when (guide) {
    MultiplayerGuideId.Online -> R.string.network_guide_online_limits
    MultiplayerGuideId.LocalLink -> R.string.network_guide_local_limits
    MultiplayerGuideId.InternetLink -> R.string.network_guide_internet_limits
}
