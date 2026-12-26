// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

/**
 * Coordinates surface change, rebind, and destroy events across the Main thread
 * and the serial emulation dispatcher so native surface destruction cannot
 * interleave with or overtake a native surface-changed call.
 */
internal class SurfaceLifecycleCoordinator<S : Any> {
    internal data class BoundSurface<S>(
        val surface: S,
        val width: Int,
        val height: Int,
        val refreshRate: Float,
        val generation: Long
    )

    internal sealed interface ApplyResult {
        data object Applied : ApplyResult
        data class StaleVersion(val currentVersion: Long) : ApplyResult
        data object InvalidSurface : ApplyResult
    }

    private val lock = Any()
    private var surfaceEventVersion: Long = 0
    private var lastSurface: BoundSurface<S>? = null
    private var nativeSurface: BoundSurface<S>? = null

    fun currentVersion(): Long = synchronized(lock) { surfaceEventVersion }

    fun applySurfaceCreated(
        eventVersion: Long,
        onNativeCreated: () -> Unit
    ): ApplyResult = synchronized(lock) {
        if (surfaceEventVersion != eventVersion) {
            return ApplyResult.StaleVersion(surfaceEventVersion)
        }
        onNativeCreated()
        ApplyResult.Applied
    }

    fun recordSurfaceChanged(
        surface: S,
        width: Int,
        height: Int,
        refreshRate: Float
    ): Long = synchronized(lock) {
        val eventVersion = ++surfaceEventVersion
        lastSurface = BoundSurface(surface, width, height, refreshRate, eventVersion)
        eventVersion
    }

    fun applySurfaceChanged(
        eventVersion: Long,
        surface: S,
        width: Int,
        height: Int,
        refreshRate: Float,
        isValid: (S) -> Boolean,
        onNativeChanged: (S, Int, Int, Float, Long) -> Unit
    ): ApplyResult = synchronized(lock) {
        if (surfaceEventVersion != eventVersion) {
            return ApplyResult.StaleVersion(surfaceEventVersion)
        }
        if (!isValid(surface)) {
            return ApplyResult.InvalidSurface
        }
        onNativeChanged(surface, width, height, refreshRate, eventVersion)
        nativeSurface = lastSurface
        ApplyResult.Applied
    }

    fun onSurfaceDestroyed(surface: S, onNativeDestroyed: (Long) -> Unit): Long? = synchronized(lock) {
        val binding = lastSurface
        if (binding != null && binding.surface !== surface) {
            // A new view has queued an update. Detach the old native window only if it is
            // still in use, without invalidating the new view's queued generation.
            val oldBinding = nativeSurface?.takeIf { it.surface === surface } ?: return null
            nativeSurface = null
            onNativeDestroyed(oldBinding.generation)
            return oldBinding.generation
        }

        val eventVersion = ++surfaceEventVersion
        lastSurface = null
        nativeSurface = null
        onNativeDestroyed(eventVersion)
        eventVersion
    }

    fun rebindSurface(
        isValid: (S) -> Boolean,
        onSkippedInvalid: (BoundSurface<S>) -> Unit = {},
        onBeforeNative: (BoundSurface<S>) -> Unit = {},
        onNativeChanged: (S, Int, Int, Float, Long) -> Unit
    ) {
        synchronized(lock) {
            val binding = lastSurface ?: return
            if (!isValid(binding.surface) || binding.width <= 0 || binding.height <= 0) {
                onSkippedInvalid(binding)
                return
            }
            onBeforeNative(binding)
            onNativeChanged(
                binding.surface,
                binding.width,
                binding.height,
                binding.refreshRate,
                binding.generation
            )
            nativeSurface = binding
        }
    }
}
