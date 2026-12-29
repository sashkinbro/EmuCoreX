// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.theme.style

import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.material3.LinearProgressIndicator as M3LinearProgressIndicator

/** Material's bars on a track of the accent: its own default is a second colour that nothing else here has. */
@Composable
fun LinearProgressIndicator(
    progress: () -> Float,
    modifier: Modifier = Modifier,
    color: Color = MaterialTheme.colorScheme.primary,
    trackColor: Color = color.copy(alpha = TRACK)
) = M3LinearProgressIndicator(progress = progress, modifier = modifier, color = color, trackColor = trackColor)

@Composable
fun LinearProgressIndicator(
    modifier: Modifier = Modifier,
    color: Color = MaterialTheme.colorScheme.primary,
    trackColor: Color = color.copy(alpha = TRACK)
) = M3LinearProgressIndicator(modifier = modifier, color = color, trackColor = trackColor)

private const val TRACK = 0.2f
