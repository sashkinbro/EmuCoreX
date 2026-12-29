// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.memorycards

import androidx.compose.foundation.Canvas
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathFillType
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

/** The console's memory card: narrow shoulders at the plug, a label, and grooves for the thumb. */
internal val MemoryCardIcon: ImageVector by lazy {
    ImageVector.Builder("MemoryCard", 24.dp, 24.dp, 24f, 24f).path(fill = SolidColor(Color.Black), pathFillType = PathFillType.EvenOdd) {
        // The body.
        moveTo(7.2f, 2f)
        lineTo(16.8f, 2f)
        curveTo(17.35f, 2f, 17.8f, 2.45f, 17.8f, 3f)
        lineTo(17.8f, 5.2f)
        lineTo(18.7f, 6.1f)
        curveTo(18.9f, 6.3f, 19f, 6.55f, 19f, 6.8f)
        lineTo(19f, 20f)
        curveTo(19f, 21.1f, 18.1f, 22f, 17f, 22f)
        lineTo(7f, 22f)
        curveTo(5.9f, 22f, 5f, 21.1f, 5f, 20f)
        lineTo(5f, 6.8f)
        curveTo(5f, 6.55f, 5.1f, 6.3f, 5.3f, 6.1f)
        lineTo(6.2f, 5.2f)
        lineTo(6.2f, 3f)
        curveTo(6.2f, 2.45f, 6.65f, 2f, 7.2f, 2f)
        close()
        // The contacts.
        for (x in listOf(8.1f, 10.4f, 12.7f, 15f)) {
            moveTo(x, 3.6f)
            lineTo(x + 0.95f, 3.6f)
            lineTo(x + 0.95f, 5.6f)
            lineTo(x, 5.6f)
            close()
        }
        // The label.
        moveTo(8.2f, 8.6f)
        lineTo(15.8f, 8.6f)
        curveTo(16.25f, 8.6f, 16.6f, 8.95f, 16.6f, 9.4f)
        lineTo(16.6f, 14.4f)
        curveTo(16.6f, 14.85f, 16.25f, 15.2f, 15.8f, 15.2f)
        lineTo(8.2f, 15.2f)
        curveTo(7.75f, 15.2f, 7.4f, 14.85f, 7.4f, 14.4f)
        lineTo(7.4f, 9.4f)
        curveTo(7.4f, 8.95f, 7.75f, 8.6f, 8.2f, 8.6f)
        close()
        // The grooves.
        for (y in listOf(17f, 19f)) {
            moveTo(9f, y)
            lineTo(15f, y)
            lineTo(15f, y + 0.9f)
            lineTo(9f, y + 0.9f)
            close()
        }
    }.build()
}

/** The same card in colour. [filled] is how much of it is taken, 0..1, shown on its label; null when that has no meaning. */
@Composable
internal fun MemoryCardArt(modifier: Modifier = Modifier, filled: Float? = null) {
    val colors = MaterialTheme.colorScheme
    val accent = colors.primary
    val dark = colors.surface.red + colors.surface.green + colors.surface.blue < 1.5f
    val top = if (dark) Color(0xFF3B3F4B) else Color(0xFF565B69)
    val bottom = if (dark) Color(0xFF191B22) else Color(0xFF2C2F39)
    Canvas(modifier) {
        val unit = minOf(size.width / 14f, size.height / 20f)
        val left = (size.width - unit * 14) / 2
        val up = (size.height - unit * 20) / 2
        fun x(at: Float) = left + at * unit
        fun y(at: Float) = up + at * unit
        val round = unit * 1.6f
        val body = Path().apply {
            moveTo(x(1.2f), y(0.9f))
            quadraticTo(x(1.2f), y(0f), x(2.1f), y(0f))
            lineTo(x(11.9f), y(0f))
            quadraticTo(x(12.8f), y(0f), x(12.8f), y(0.9f))
            lineTo(x(12.8f), y(3.2f))
            lineTo(x(14f), y(4.4f))
            lineTo(x(14f), y(20f) - round)
            quadraticTo(x(14f), y(20f), x(14f) - round, y(20f))
            lineTo(x(0f) + round, y(20f))
            quadraticTo(x(0f), y(20f), x(0f), y(20f) - round)
            lineTo(x(0f), y(4.4f))
            lineTo(x(1.2f), y(3.2f))
            close()
        }
        drawPath(body, Brush.verticalGradient(listOf(top, bottom), startY = y(0f), endY = y(20f)))
        clipPath(body) {
            // Light that falls from the upper left.
            drawRect(
                Brush.linearGradient(listOf(Color.White.copy(alpha = 0.16f), Color.Transparent), Offset(x(0f), y(0f)), Offset(x(10f), y(9f))),
                Offset(x(0f), y(0f)), Size(unit * 14, unit * 20)
            )
        }
        for (i in 0 until 5) {
            drawRoundRect(
                Brush.verticalGradient(listOf(Color(0xFFF3D58A), Color(0xFFB98A33)), startY = y(1f), endY = y(3f)),
                Offset(x(2.35f + i * 1.95f), y(1f)), Size(unit * 1.5f, unit * 2f), CornerRadius(unit * 0.3f)
            )
        }
        val label = Offset(x(1.8f), y(5.6f))
        val labelSize = Size(unit * 10.4f, unit * 8f)
        drawRoundRect(
            Brush.linearGradient(listOf(lerp(accent, Color.White, 0.18f), lerp(accent, Color.Black, 0.35f)), label, Offset(label.x + labelSize.width, label.y + labelSize.height)),
            label, labelSize, CornerRadius(unit)
        )
        // Four marks in the shapes everybody knows from the controller, kept faint.
        val ink = Color.White.copy(alpha = 0.92f)
        val line = Stroke(unit * 0.42f)
        val middle = y(8.4f)
        val r = unit * 0.85f
        val triangle = Path().apply {
            moveTo(x(3.6f), middle - r)
            lineTo(x(3.6f) + r, middle + r * 0.8f)
            lineTo(x(3.6f) - r, middle + r * 0.8f)
            close()
        }
        drawPath(triangle, ink, style = line)
        drawCircle(ink, r, Offset(x(5.95f), middle), style = line)
        drawLine(ink, Offset(x(8.2f) - r * 0.85f, middle - r * 0.85f), Offset(x(8.2f) + r * 0.85f, middle + r * 0.85f), line.width)
        drawLine(ink, Offset(x(8.2f) + r * 0.85f, middle - r * 0.85f), Offset(x(8.2f) - r * 0.85f, middle + r * 0.85f), line.width)
        drawRect(ink, Offset(x(10.4f) - r * 0.85f, middle - r * 0.85f), Size(r * 1.7f, r * 1.7f), style = line)
        val bar = Offset(x(2.9f), y(11.2f))
        val barSize = Size(unit * 8.2f, unit * 1.1f)
        drawRoundRect(Color.Black.copy(alpha = 0.35f), bar, barSize, CornerRadius(unit * 0.55f))
        if (filled != null && filled > 0f) {
            drawRoundRect(ink, bar, Size((barSize.width * filled.coerceAtMost(1f)).coerceAtLeast(barSize.height), barSize.height), CornerRadius(unit * 0.55f))
        }
        for (i in 0 until 3) {
            drawRoundRect(Color.Black.copy(alpha = 0.45f), Offset(x(3.6f), y(15f + i * 1.35f)), Size(unit * 6.8f, unit * 0.6f), CornerRadius(unit * 0.3f))
        }
        drawPath(body, Color.White.copy(alpha = 0.14f), style = Stroke(unit * 0.25f))
    }
}
