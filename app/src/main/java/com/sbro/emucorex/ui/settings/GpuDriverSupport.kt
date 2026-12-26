// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import androidx.compose.runtime.Composable
import androidx.compose.runtime.State
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalContext
import com.sbro.emucorex.core.DeviceGpuInfoProvider
import com.sbro.emucorex.core.GpuDriverCompatibility
import com.sbro.emucorex.core.MobileSocNameMapper

/** Re-evaluate visibility when the background GL probe completes on an unknown SoC. */
@Composable
internal fun customGpuDriversSupported(): Boolean = rememberCustomGpuDriversSupported().value

/** The same, as state: worked out again only when the GL probe reports, read by whoever needs it. */
@Composable
internal fun rememberCustomGpuDriversSupported(): State<Boolean> {
    val context = LocalContext.current
    val initial = remember(context) { DeviceGpuInfoProvider.get(context) }
    val snapshot = DeviceGpuInfoProvider.snapshot.collectAsState()
    return remember(initial) {
        derivedStateOf {
            GpuDriverCompatibility.resolveDeviceVendor(
                GpuDriverCompatibility.currentDeviceInfo(),
                MobileSocNameMapper.currentDeviceName(),
                snapshot.value ?: initial
            ).supportsCustomDrivers
        }
    }
}
