// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import java.io.File

/**
 * Remembers which version of a menu tab's files was last loaded (plan B4). The game menu preloads
 * cheats, shader presets and installed drivers when it opens; a load runs again only when [isCurrent]
 * says the files changed since, so opening the menu or a tab does not re-read and re-parse them.
 */
internal class MenuSourceStamp {
    private var loaded: Long? = null

    fun isCurrent(stamp: Long): Boolean = loaded == stamp

    /** Call after a successful load with the stamp taken before it, so a change during the load is seen next time. */
    fun record(stamp: Long) {
        loaded = stamp
    }

    fun forget() {
        loaded = null
    }
}

/**
 * A cheap stamp of [dir] and its direct children: their names and modification times, combined so the
 * listing order does not matter. Adding, removing or replacing an entry changes it; nothing is read.
 */
internal fun directoryStamp(dir: File): Long {
    if (!dir.exists()) return 0L
    var stamp = dir.lastModified()
    dir.listFiles()?.forEach { child ->
        stamp += (child.name.hashCode().toLong() * 31L) xor child.lastModified() xor (child.length() shl 1)
    }
    return stamp
}

/** A cheap stamp of individual files: each one's modification time and size. Missing files count as 0. */
internal fun filesStamp(files: Iterable<File>): Long {
    var stamp = 17L
    files.forEach { file -> stamp = stamp * 31L + file.lastModified() * 7L + file.length() }
    return stamp
}

/**
 * Lets download progress through only when its whole percent (or, with [stage], its stage) changes
 * (plan B7). A copy loop reports every buffer; the menu needs at most a hundred redraws per download.
 */
internal class PercentStep {
    private var last = Int.MIN_VALUE

    fun advanced(fraction: Float?, stage: Int = 0): Boolean {
        val percent = fraction?.let { (it.coerceIn(0f, 1f) * 100f).toInt() } ?: -1
        val key = stage * 1000 + percent
        if (key == last) return false
        last = key
        return true
    }
}
