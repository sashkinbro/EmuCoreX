package com.sbro.emucorex.ui.common

import androidx.compose.foundation.focusGroup
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.graphics.asAndroidPath
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.addOutline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ClipOp
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.sbro.emucorex.core.LocalTvUiEnvironment

/** Keeps D-pad traversal inside a horizontal/vertical control group on TV. */
fun Modifier.tvFocusGroup(): Modifier = composed {
    if (LocalTvUiEnvironment.current.enabled) focusGroup() else this
}

@Composable
fun RequestFocusOnResume(
    focusRequester: FocusRequester,
    enabled: Boolean = true
) {
    val lifecycleOwner = LocalLifecycleOwner.current

    ProvideGamepadFirstFocus(focusRequester, enabled)
    DisposableEffect(lifecycleOwner, focusRequester, enabled) {
        if (!enabled) {
            onDispose { }
        } else {
            val observer = LifecycleEventObserver { _, event ->
                if (event == Lifecycle.Event.ON_RESUME) {
                    focusRequester.requestFocus()
                }
            }
            lifecycleOwner.lifecycle.addObserver(observer)
            onDispose {
                lifecycleOwner.lifecycle.removeObserver(observer)
            }
        }
    }
}

/**
 * A soft shadow drawn only outside [shape], about as deep as an [elevation] shadow. An elevation shadow is
 * drawn under the whole panel, so on a translucent panel (light, glass and OSD styles) it showed through
 * as a grey fill with a pale band across the middle. This one never reaches inside the shape.
 */
internal fun Modifier.outsideShadow(shape: Shape, elevation: androidx.compose.ui.unit.Dp = 14.dp): Modifier = drawWithCache {
    val outline = shape.createOutline(size, layoutDirection, this)
    val path = Path().apply { addOutline(outline) }
    val depth = elevation.toPx()
    val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply {
        // Opaque, so the shadow keeps its own alpha; the fill is inside the shape and clipped away.
        color = android.graphics.Color.BLACK
        setShadowLayer(depth * 0.85f, 0f, depth * 0.22f, Color.Black.copy(alpha = 0.22f).toArgb())
    }
    onDrawBehind {
        clipPath(path, clipOp = ClipOp.Difference) {
            drawIntoCanvas { it.nativeCanvas.drawPath(path.asAndroidPath(), paint) }
        }
    }
}
