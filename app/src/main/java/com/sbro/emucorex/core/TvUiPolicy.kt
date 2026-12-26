// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import android.app.UiModeManager
import android.content.Context
import android.content.pm.PackageManager
import android.content.res.Configuration
import androidx.compose.runtime.staticCompositionLocalOf
import kotlin.math.roundToInt

enum class TvInterfaceMode(val preferenceValue: Int) {
    AUTO(0),
    STANDARD(1),
    TV(2);

    companion object {
        fun fromPreference(value: Int?): TvInterfaceMode {
            return entries.firstOrNull { it.preferenceValue == value } ?: AUTO
        }
    }
}

data class TvUiEnvironment(
    val mode: TvInterfaceMode = TvInterfaceMode.AUTO,
    val systemTelevision: Boolean = false,
    val launchedFromTv: Boolean = false,
    val enabled: Boolean = false
)

object TvUiPolicy {
    fun resolve(
        context: Context,
        mode: TvInterfaceMode,
        launchedFromTv: Boolean = false
    ): TvUiEnvironment {
        val systemTelevision = isSystemTelevision(context)
        return TvUiEnvironment(
            mode = mode,
            systemTelevision = systemTelevision,
            launchedFromTv = launchedFromTv,
            enabled = shouldUseTvInterface(mode, systemTelevision, launchedFromTv)
        )
    }

    fun isSystemTelevision(context: Context): Boolean {
        val hasLeanback = context.packageManager.hasSystemFeature(PackageManager.FEATURE_LEANBACK)
        val uiModeManager = context.getSystemService(UiModeManager::class.java)
        val televisionUiMode = uiModeManager?.currentModeType == Configuration.UI_MODE_TYPE_TELEVISION
        return hasLeanback || televisionUiMode
    }

    internal fun shouldUseTvInterface(
        mode: TvInterfaceMode,
        systemTelevision: Boolean,
        launchedFromTv: Boolean
    ): Boolean {
        return when (mode) {
            TvInterfaceMode.AUTO -> systemTelevision || launchedFromTv
            TvInterfaceMode.STANDARD -> false
            TvInterfaceMode.TV -> true
        }
    }
}

/** TV layout dimensions. */
object TvUiMetrics {
    /** Kept free at the sides: some TVs still cut the edges of the picture. */
    fun safeHorizontalDp(screenWidthDp: Int): Int =
        (screenWidthDp.coerceAtLeast(1) * 0.03f).roundToInt().coerceIn(16, 48)

    fun safeVerticalDp(screenHeightDp: Int): Int =
        (screenHeightDp.coerceAtLeast(1) * 0.03f).roundToInt().coerceIn(10, 27)

    /** The strip of icons beside a page. */
    @Suppress("UNUSED_PARAMETER")
    fun navigationWidthDp(screenWidthDp: Int): Int = 76

    /** The menu the strip opens into, over the page. */
    fun navigationExpandedWidthDp(screenWidthDp: Int): Int =
        (screenWidthDp.coerceAtLeast(1) * 0.32f).roundToInt().coerceIn(260, 380)

    fun contentReservedWidthDp(screenWidthDp: Int): Int =
        safeHorizontalDp(screenWidthDp) + navigationWidthDp(screenWidthDp)
}

val LocalTvUiEnvironment = staticCompositionLocalOf { TvUiEnvironment() }
