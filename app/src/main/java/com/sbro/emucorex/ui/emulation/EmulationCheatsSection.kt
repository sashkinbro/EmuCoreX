// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.data.CheatBlock
import com.sbro.emucorex.ui.cheats.CheatCategory
import com.sbro.emucorex.ui.cheats.groupCheatBlocks
import com.sbro.emucorex.ui.theme.neon.neonButtonShape
import com.sbro.emucorex.ui.theme.neon.neonShape

/**
 * In-game cheat list, grouped the same way as the cheat manager. Every cheat is
 * its own card (long titles wrap instead of being clipped) and every group ends
 * with a master card that toggles the whole group. Toggles persist through the
 * shared [com.sbro.emucorex.data.CheatRepository], so the manager stays in sync.
 */
@Composable
internal fun EmulationCheatsSection(
    blocks: List<CheatBlock>,
    onCheatToggle: (String, Boolean) -> Unit,
    onGroupToggle: (List<String>, Boolean) -> Unit,
    onSetAllEnabled: (Boolean) -> Unit,
    modifier: Modifier = Modifier
) {
    if (blocks.isEmpty()) {
        Surface(
            modifier = modifier.fillMaxWidth(),
            shape = neonShape(16.dp),
            color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.35f),
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.05f))
        ) {
            Column(
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Text(
                    text = stringResource(R.string.emulation_cheats_empty),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Text(
                    text = stringResource(R.string.emulation_cheats_empty_hint),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
        return
    }

    val groups = remember(blocks) { groupCheatBlocks(blocks) }
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            CheatBulkActionButton(
                text = stringResource(R.string.emulation_cheats_enable_all),
                onClick = { onSetAllEnabled(true) },
                modifier = Modifier.weight(1f)
            )
            CheatBulkActionButton(
                text = stringResource(R.string.emulation_cheats_disable_all),
                onClick = { onSetAllEnabled(false) },
                modifier = Modifier.weight(1f)
            )
        }
        groups.forEach { (category, categoryBlocks) ->
            CheatGroupSection(
                category = category,
                blocks = categoryBlocks,
                onCheatToggle = onCheatToggle,
                onGroupToggle = onGroupToggle
            )
        }
    }
}

@Composable
private fun CheatBulkActionButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    OutlinedButton(
        onClick = onClick,
        modifier = modifier,
        shape = neonButtonShape(),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.32f)),
        colors = ButtonDefaults.outlinedButtonColors(
            containerColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.06f)
        ),
        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 10.dp)
    ) {
        Text(
            text = text,
            style = MaterialTheme.typography.labelLarge,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

@Composable
private fun CheatGroupSection(
    category: CheatCategory,
    blocks: List<CheatBlock>,
    onCheatToggle: (String, Boolean) -> Unit,
    onGroupToggle: (List<String>, Boolean) -> Unit
) {
    val allEnabled = blocks.all { it.enabled }
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Text(
            text = stringResource(category.titleRes),
            modifier = Modifier.padding(start = 4.dp),
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.ExtraBold),
            color = MaterialTheme.colorScheme.primary
        )
        blocks.forEach { block ->
            CheatOptionCard(
                title = block.title,
                checked = block.enabled,
                onCheckedChange = { enabled -> onCheatToggle(block.id, enabled) }
            )
        }
        CheatOptionCard(
            title = stringResource(R.string.emulation_cheats_group_enable),
            checked = allEnabled,
            onCheckedChange = { enabled -> onGroupToggle(blocks.map { it.id }, enabled) }
        )
    }
}

@Composable
private fun CheatOptionCard(
    title: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.35f),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.05f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = title,
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurface
            )
            Switch(
                checked = checked,
                onCheckedChange = onCheckedChange
            )
        }
    }
}
