// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

internal object EmulationRouteExitPolicy {
    fun shouldStopEmulation(isChangingConfigurations: Boolean): Boolean = !isChangingConfigurations
}

internal data class EmulationLaunchRequest(
    val path: String?,
    val slotToLoad: Int?,
    val bootToBios: Boolean,
    val bootSmokeProbe: Boolean,
    val autotestMode: Boolean,
    val enableEeRecompilerOverride: Boolean?,
    val enableIopRecompilerOverride: Boolean?,
    val enableVu0RecompilerOverride: Boolean?,
    val enableVu1RecompilerOverride: Boolean?,
    val enableFastmemOverride: Boolean?,
    val enableMtvuOverride: Boolean?,
    val enableIopThreadOverride: Boolean? = null,
    val enableVUAotOverride: Boolean? = null,
    val enableGsBackThreadOverride: Boolean? = null,
    val rendererOverride: Int?,
    val gsDumpFrames: Int?,
    val gsDumpDelayMs: Int?,
    val vu0FamilyMaskOverride: Int?,
    val vu1FamilyMaskOverride: Int?,
    val restoredAfterProcessDeath: Boolean
)

/** A recreated route asks for the launch it already has; that must not start the game again. */
internal object EmulationLaunchRetention {
    fun shouldIgnoreRecreatedLaunch(
        current: EmulationLaunchRequest?,
        requested: EmulationLaunchRequest,
        isStarting: Boolean,
        isRunning: Boolean
    ): Boolean = (isStarting || isRunning) && current == requested
}
