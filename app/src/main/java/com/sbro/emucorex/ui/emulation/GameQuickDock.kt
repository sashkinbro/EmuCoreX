package com.sbro.emucorex.ui.emulation

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.text.TextAutoSize
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.FastForward
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Menu
import androidx.compose.material.icons.rounded.Pause
import androidx.compose.material.icons.rounded.PhotoCamera
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material3.Icon
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.material3.rememberTooltipState
import androidx.compose.material3.TooltipDefaults
import androidx.compose.material3.TooltipBox
import androidx.compose.material3.TooltipAnchorPosition
import androidx.compose.material3.Text
import androidx.compose.material3.PlainTooltip
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ripple
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.res.stringResource
import com.sbro.emucorex.R
import com.sbro.emucorex.data.QuickDockActionId
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Surface

/** One button of the quick-actions dock. */
internal data class QuickDockAction(
    val icon: ImageVector,
    val label: String,
    val enabled: Boolean = true,
    val active: Boolean = false,
    val onClick: () -> Unit
)

/**
 * The small panel that slides out of the edge handle on a tap: quick save, quick load, fast-forward,
 * screenshot and the full menu, one thumb-reach away without pausing the game.
 */
@Composable
internal fun GameQuickDock(actions: List<QuickDockAction>, onInteraction: () -> Unit) {
    val scheme = MaterialTheme.colorScheme
    Surface(
        shape = neonShape(26.dp),
        color = scheme.surface.copy(alpha = 0.92f),
        border = BorderStroke(1.dp, scheme.outlineVariant.copy(alpha = 0.55f)),
        shadowElevation = 8.dp
    ) {
        Column(
            modifier = Modifier.padding(5.dp),
            verticalArrangement = Arrangement.spacedBy(QuickDockGap),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            actions.forEach { action -> QuickDockButton(action, onInteraction) }
        }
    }
}

/** Space kept between the dock and the top and bottom of the screen. */
internal val QuickDockScreenMargin = 8.dp

private val QuickDockButtonSize = 40.dp
private val QuickDockGap = 4.dp

/** The icon of a dock button. */
internal fun quickDockIcon(id: QuickDockActionId, paused: Boolean = false): ImageVector = when (id) {
    QuickDockActionId.SAVE -> Icons.Rounded.Save
    QuickDockActionId.LOAD -> Icons.Rounded.Restore
    QuickDockActionId.TURBO -> Icons.Rounded.FastForward
    QuickDockActionId.SCREENSHOT -> Icons.Rounded.PhotoCamera
    QuickDockActionId.PAUSE -> if (paused) Icons.Rounded.PlayArrow else Icons.Rounded.Pause
    QuickDockActionId.CONTROLS -> Icons.Rounded.Gamepad
    QuickDockActionId.MENU -> Icons.Rounded.Menu
}

/** The label of a dock button. */
@Composable
internal fun quickDockLabel(id: QuickDockActionId, paused: Boolean = false): String = when (id) {
    QuickDockActionId.SAVE -> stringResource(R.string.emulation_quick_save)
    QuickDockActionId.LOAD -> stringResource(R.string.emulation_quick_load)
    QuickDockActionId.TURBO -> stringResource(R.string.game_dock_fast_forward)
    QuickDockActionId.SCREENSHOT -> stringResource(R.string.game_screenshot)
    QuickDockActionId.PAUSE -> stringResource(if (paused) R.string.emulation_resume else R.string.emulation_pause)
    QuickDockActionId.CONTROLS -> stringResource(R.string.game_dock_controls)
    QuickDockActionId.MENU -> stringResource(R.string.game_menu_title_short)
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun QuickDockButton(action: QuickDockAction, onInteraction: () -> Unit) {
    val scheme = MaterialTheme.colorScheme
    val haptics = LocalHapticFeedback.current
    val interaction = remember { MutableInteractionSource() }
    // Icons only, so the dock stays a slim strip; the name shows on a long press (and to TalkBack).
    TooltipBox(
        positionProvider = TooltipDefaults.rememberTooltipPositionProvider(TooltipAnchorPosition.Start),
        tooltip = { PlainTooltip { Text(action.label) } },
        state = rememberTooltipState()
    ) {
        Box(
            modifier = Modifier
                .size(QuickDockButtonSize)
                .alpha(if (action.enabled) 1f else 0.38f)
                .clip(CircleShape)
                .background(if (action.active) scheme.primary else scheme.primary.copy(alpha = 0.12f))
                .clickable(
                    interactionSource = interaction,
                    indication = ripple(),
                    enabled = action.enabled,
                    role = Role.Button,
                    onClickLabel = action.label
                ) {
                    onInteraction()
                    haptics.performHapticFeedback(HapticFeedbackType.ContextClick)
                    action.onClick()
                }
                .semantics { contentDescription = action.label },
            contentAlignment = Alignment.Center
        ) {
            Icon(
                imageVector = action.icon,
                contentDescription = null,
                tint = if (action.active) scheme.onPrimary else scheme.primary,
                modifier = Modifier.size(20.dp)
            )
        }
    }
}
