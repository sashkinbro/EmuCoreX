// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import com.sbro.emucorex.core.UPSCALE_MAX
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.mapLatest
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.withContext
import kotlin.math.roundToInt

/**
 * The upscale list's ceiling for the current renderer (plan B5).
 *
 * Asking the driver enumerates adapters, which creates a Vulkan instance: tens of milliseconds. The menu
 * used to ask in composition, on the main thread, every time it opened. Here it is asked off the main
 * thread, once per renderer, again when the game starts running (the GS device has then cached the real
 * value) and after a GPU driver reload (another driver can allow a different texture size).
 */
@OptIn(ExperimentalCoroutinesApi::class)
internal class MaxUpscaleCapability(
    scope: CoroutineScope,
    renderer: Flow<Int>,
    running: Flow<Boolean>,
    worker: CoroutineDispatcher,
    private val query: (renderer: Int) -> Int
) {
    private val driverReloads = MutableStateFlow(0)

    val value: StateFlow<Int> = combine(
        renderer.distinctUntilChanged(),
        running.distinctUntilChanged(),
        driverReloads
    ) { r, _, _ -> r }
        .mapLatest { r -> withContext(worker) { query(r) } }
        .stateIn(scope, SharingStarted.Eagerly, UPSCALE_MAX.roundToInt())

    fun driverReloaded() = driverReloads.update { it + 1 }
}
