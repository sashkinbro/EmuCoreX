// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import java.security.MessageDigest

/**
 * The per-game key of the player profile (`games` map and activity `gameKeys`): the normalized disc
 * serial, or a hash of the launch path for discs without one. The local play-time log uses the same
 * key so its sessions line up with the profile totals of the same game.
 */
internal fun profilePlayTimeGameKey(serial: String?, gamePath: String): String {
    val serialKey = serial
        ?.trim()
        ?.uppercase()
        ?.replace(Regex("[^A-Z0-9_-]"), "_")
        ?.takeIf { it.isNotBlank() }
    return serialKey ?: "P_${gamePath.sha256Hex().take(32)}"
}

private fun String.sha256Hex(): String {
    val digest = MessageDigest.getInstance("SHA-256")
    return digest.digest(toByteArray()).joinToString("") { "%02x".format(it) }
}
