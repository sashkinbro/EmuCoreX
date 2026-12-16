package com.sbro.emucorex.navigation

import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.OnBackPressedDispatcher
import androidx.activity.OnBackPressedDispatcherOwner
import androidx.activity.compose.LocalOnBackPressedDispatcherOwner
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.remember
import androidx.lifecycle.Lifecycle

/**
 * Makes the system back (gesture or nav-bar button) inside the app behave exactly like the in-app
 * back buttons.
 *
 * With predictive back, NavHost scrubs its pop transition along the gesture and then finishes it
 * by seeking, while the in-app buttons call popBackStack() and play the transition normally. The
 * transitions are tuned for playback, so the two paths looked different. Here every in-app back
 * handler (NavHost, drawers, BackHandler in screens) sits on a private dispatcher that the
 * activity's dispatcher feeds with a plain, non-predictive back press, so all of them take the
 * same path as a button. When nothing in the app wants back, the activity's callback is disabled
 * and the system keeps its own predictive back-to-home animation.
 */
@Composable
fun UniformInAppBack(activity: ComponentActivity, content: @Composable () -> Unit) {
    val holder = remember(activity) { UniformBackHolder(activity) }
    DisposableEffect(holder) {
        activity.onBackPressedDispatcher.addCallback(activity, holder.forwarder)
        onDispose { holder.forwarder.remove() }
    }
    CompositionLocalProvider(LocalOnBackPressedDispatcherOwner provides holder.owner) {
        content()
    }
}

private class UniformBackHolder(activity: ComponentActivity) {
    val forwarder: OnBackPressedCallback = object : OnBackPressedCallback(false) {
        override fun handleOnBackPressed() {
            inner.onBackPressed()
        }
    }

    val inner: OnBackPressedDispatcher = OnBackPressedDispatcher(
        fallbackOnBackPressed = null,
        onHasEnabledCallbacksChanged = { enabled -> forwarder.isEnabled = enabled }
    )

    val owner = object : OnBackPressedDispatcherOwner {
        override val onBackPressedDispatcher: OnBackPressedDispatcher get() = inner
        override val lifecycle: Lifecycle get() = activity.lifecycle
    }
}
