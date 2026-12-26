// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import java.io.File
import java.io.RandomAccessFile

/**
 * Version, region and date of a PS2 BIOS image, read from its ROMVER entry.
 *
 * The image starts with a ROMDIR table (found by its "RESET" entry); each 16-byte entry is
 * name[10], extInfoSize u16, size u32, and the files follow one another, 16-byte aligned. ROMVER
 * holds "VVVVRTYYYYMMDD": version 0220 = 2.20, region letter, console type, build date.
 */
data class BiosRomInfo(
    val version: String,
    val region: Region,
    val regionCode: Char,
    /** ISO date (YYYY-MM-DD), or null when the field is not a date. */
    val date: String?
) {
    enum class Region { JAPAN, USA, EUROPE, ASIA, CHINA, OTHER }

    companion object {
        private const val ENTRY_SIZE = 16
        /** ROMDIR sits within the first few KB of every retail image; do not scan whole dumps. */
        private const val SCAN_LIMIT = 64 * 1024

        fun read(file: File): BiosRomInfo? = runCatching {
            RandomAccessFile(file, "r").use { raf ->
                val head = ByteArray(minOf(SCAN_LIMIT.toLong(), raf.length()).toInt())
                raf.readFully(head)
                val dir = findRomDir(head) ?: return null
                var offset = 0L
                var index = dir
                while (index + ENTRY_SIZE <= head.size) {
                    val name = String(head, index, 10, Charsets.US_ASCII).trimEnd('\u0000')
                    if (name.isEmpty()) return null
                    val size = (head[index + 12].toLong() and 0xFF) or
                        ((head[index + 13].toLong() and 0xFF) shl 8) or
                        ((head[index + 14].toLong() and 0xFF) shl 16) or
                        ((head[index + 15].toLong() and 0xFF) shl 24)
                    if (name == "ROMVER") {
                        if (offset + 14 > raf.length()) return null
                        val text = ByteArray(14)
                        raf.seek(offset)
                        raf.readFully(text)
                        return parse(String(text, Charsets.US_ASCII))
                    }
                    offset += (size + 15) and 0xFFFFFFF0L
                    index += ENTRY_SIZE
                }
                null
            }
        }.getOrNull()

        private fun findRomDir(head: ByteArray): Int? {
            val reset = "RESET".toByteArray(Charsets.US_ASCII)
            var i = 0
            while (i + ENTRY_SIZE <= head.size) {
                if ((0 until reset.size).all { head[i + it] == reset[it] } && head[i + 5] == 0.toByte()) return i
                i += ENTRY_SIZE
            }
            return null
        }

        internal fun parse(romver: String): BiosRomInfo? {
            if (romver.length < 14) return null
            val digits = romver.substring(0, 4)
            if (!digits.all(Char::isDigit)) return null
            val version = "${digits.substring(0, 2).toInt()}.${digits.substring(2, 4)}"
            val code = romver[4]
            val region = when (code) {
                'J' -> Region.JAPAN
                'A' -> Region.USA
                'E' -> Region.EUROPE
                'H' -> Region.ASIA
                'C' -> Region.CHINA
                else -> Region.OTHER
            }
            val rawDate = romver.substring(6, 14)
            val date = rawDate.takeIf { it.all(Char::isDigit) }
                ?.let { "${it.substring(0, 4)}-${it.substring(4, 6)}-${it.substring(6, 8)}" }
            return BiosRomInfo(version, region, code, date)
        }
    }
}
