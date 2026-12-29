// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.memcard

import java.io.ByteArrayOutputStream
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.charset.Charset
import java.util.Calendar
import java.util.TimeZone

/** The record of a file or a folder, byte for byte as a memory card keeps it. */
class CardRecord(val raw: ByteArray) {
    private val bytes = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN)

    init {
        require(raw.size == SIZE)
    }

    var mode by int(0x00)

    /** Bytes of a file, records of a folder. */
    var length by int(0x04)
    var cluster by int(0x10)

    /** Of a folder's "." only: the number of the folder's own record among those above it. */
    var place by int(0x14)
    val attributes by int(0x20)

    val isUsed get() = mode and USED != 0
    val isFolder get() = mode and FOLDER != 0
    val isFile get() = mode and FILE != 0

    val name: String
        get() {
            var end = NAME
            while (end < NAME + NAME_SIZE && raw[end] != 0.toByte()) end++
            return String(raw, NAME, end - NAME, Charsets.ISO_8859_1)
        }

    val created: CardTime get() = CardTime.of(raw, 0x08)
    val modified: CardTime get() = CardTime.of(raw, 0x18)

    fun copy() = CardRecord(raw.copyOf())

    private fun int(at: Int) = object : kotlin.properties.ReadWriteProperty<CardRecord, Int> {
        override fun getValue(thisRef: CardRecord, property: kotlin.reflect.KProperty<*>) = bytes.getInt(at)
        override fun setValue(thisRef: CardRecord, property: kotlin.reflect.KProperty<*>, value: Int) {
            bytes.putInt(at, value)
        }
    }

    companion object {
        const val SIZE = 512
        const val FILE = 0x0010
        const val FOLDER = 0x0020
        const val USED = 0x8000
        const val FOLDER_MODE = 0x8427
        const val FILE_MODE = 0x8497
        private const val NAME = 0x40
        const val NAME_SIZE = 32

        fun of(name: String, mode: Int, length: Int, created: CardTime, modified: CardTime): CardRecord {
            val record = CardRecord(ByteArray(SIZE))
            record.mode = mode
            record.length = length
            created.write(record.raw, 0x08)
            modified.write(record.raw, 0x18)
            val text = name.toByteArray(Charsets.ISO_8859_1)
            text.copyInto(record.raw, NAME, 0, minOf(text.size, NAME_SIZE - 1))
            return record
        }
    }
}

/** A date as the console wrote it. Its clock always shows the time of Japan, whatever zone is set in the BIOS. */
data class CardTime(val year: Int, val month: Int, val day: Int, val hour: Int, val minute: Int, val second: Int) : Comparable<CardTime> {
    val isKnown get() = year in 1995..2200 && month in 1..12 && day in 1..31

    /** The clock reading taken as if it were UTC, which is how the core keeps it in a folder card. */
    val seconds: Long
        get() = if (!isKnown) 0 else calendar().apply { clear(); set(year, month - 1, day, hour, minute, second) }.timeInMillis / 1000

    /** In milliseconds, as the device counts them; 0 for a date that is not there. */
    val moment: Long get() = if (isKnown) (seconds - JAPAN) * 1000 else 0

    internal fun write(raw: ByteArray, at: Int) {
        raw[at] = 0
        raw[at + 1] = second.toByte()
        raw[at + 2] = minute.toByte()
        raw[at + 3] = hour.toByte()
        raw[at + 4] = day.toByte()
        raw[at + 5] = month.toByte()
        raw[at + 6] = year.toByte()
        raw[at + 7] = (year shr 8).toByte()
    }

    override fun compareTo(other: CardTime) =
        compareValuesBy(this, other, { it.year }, { it.month }, { it.day }, { it.hour }, { it.minute }, { it.second })

    companion object {
        private fun calendar() = Calendar.getInstance(TimeZone.getTimeZone("UTC"))

        internal fun of(raw: ByteArray, at: Int): CardTime {
            fun byte(i: Int) = raw[at + i].toInt() and 0xFF
            return CardTime(byte(6) or (byte(7) shl 8), byte(5), byte(4), byte(3), byte(2), byte(1))
        }

        private const val JAPAN = 9 * 60 * 60L

        fun now(): CardTime = ofMoment(System.currentTimeMillis())
        fun ofMoment(millis: Long): CardTime = of(millis / 1000 + JAPAN)

        fun of(seconds: Long): CardTime = calendar().run {
            timeInMillis = seconds * 1000
            CardTime(
                get(Calendar.YEAR), get(Calendar.MONTH) + 1, get(Calendar.DAY_OF_MONTH),
                get(Calendar.HOUR_OF_DAY), get(Calendar.MINUTE), get(Calendar.SECOND)
            )
        }
    }
}

class CardFile(val record: CardRecord, val data: ByteArray) {
    val name: String get() = record.name
}

/** A whole save: the folder a game made on the card and all files in it, in their order. */
class CardSave(val folder: CardRecord, val files: List<CardFile>) {
    val name: String get() = folder.name

    fun file(name: String): ByteArray? = files.firstOrNull { it.name.equals(name, ignoreCase = true) }?.data

    /** As a .psu file, which other emulators and the tools of the console itself read. */
    fun toPsu(): ByteArray {
        val out = ByteArrayOutputStream()
        out.write(folder.copy().apply { length = files.size + 2; cluster = 0 }.raw)
        for (name in listOf(".", "..")) {
            out.write(CardRecord.of(name, CardRecord.FOLDER_MODE, 0, folder.created, folder.modified).raw)
        }
        for (file in files) {
            out.write(file.record.copy().apply { length = file.data.size; cluster = 0 }.raw)
            out.write(file.data)
            val over = file.data.size % PSU_BLOCK
            if (over != 0) out.write(ByteArray(PSU_BLOCK - over) { -1 })
        }
        return out.toByteArray()
    }

    companion object {
        private const val PSU_BLOCK = 1024

        fun fromPsu(bytes: ByteArray): CardSave {
            var at = 0
            fun record(): CardRecord {
                if (at + CardRecord.SIZE > bytes.size) throw IOException("The save file is cut short")
                return CardRecord(bytes.copyOfRange(at, at + CardRecord.SIZE)).also { at += CardRecord.SIZE }
            }
            val folder = record()
            val count = folder.length - 2
            if (!folder.isFolder || !folder.isUsed || count !in 0..MOST_FILES || !folder.name.isCardName()) throw IOException("Not a save file")
            repeat(2) { if (record().name.trim('.').isNotEmpty()) throw IOException("Not a save file") }
            val files = List(count) {
                val record = record()
                if (!record.isFile || record.length < 0 || record.length > bytes.size - at || !record.name.isCardName()) {
                    throw IOException("The save file is damaged")
                }
                val data = bytes.copyOfRange(at, at + record.length)
                at += (record.length + PSU_BLOCK - 1) / PSU_BLOCK * PSU_BLOCK
                CardFile(record, data)
            }
            if (files.map { it.name }.toSet().size != files.size) throw IOException("The save file is damaged")
            return CardSave(folder, files)
        }
    }
}

/** What a save says about itself in its icon.sys. */
class SaveTitle(
    val firstLine: String,
    val secondLine: String,
    val iconFile: String,
    val copyIconFile: String,
    val deleteIconFile: String,
    /** Behind the icon, 0..1: upper left, upper right, lower left, lower right, three parts each. */
    val background: FloatArray,
    /** Three lights: direction and colour, three parts each. */
    val lightDirections: FloatArray,
    val lightColours: FloatArray,
    val ambient: FloatArray
) {
    val text: String get() = if (secondLine.isBlank()) firstLine else "$firstLine $secondLine"

    companion object {
        const val FILE = "icon.sys"
        private val SHIFT_JIS: Charset = runCatching { Charset.forName("Shift_JIS") }.getOrDefault(Charsets.ISO_8859_1)

        fun of(bytes: ByteArray?): SaveTitle? {
            if (bytes == null || bytes.size < 0x1C4 || String(bytes, 0, 4, Charsets.ISO_8859_1) != "PS2D") return null
            val data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            fun line(from: Int, to: Int): String {
                var end = from
                while (end < to && bytes[end] != 0.toByte()) end++
                return readable(String(bytes, from, end - from, SHIFT_JIS))
            }
            fun name(at: Int): String {
                var end = at
                while (end < at + 64 && bytes[end] != 0.toByte()) end++
                return String(bytes, at, end - at, Charsets.ISO_8859_1)
            }
            fun floats(at: Int, rows: Int) = FloatArray(rows * 3) { i ->
                data.getFloat(at + i / 3 * 16 + i % 3 * 4).let { if (it.isFinite()) it.coerceIn(-4f, 4f) else 0f }
            }
            val title = 0xC0
            val split = (data.getShort(0x06).toInt() and 0xFFFF).takeIf { it in 1 until 68 }
            return SaveTitle(
                firstLine = line(title, title + (split ?: 68)),
                secondLine = if (split == null) "" else line(title + split, title + 68),
                iconFile = name(0x104),
                copyIconFile = name(0x144),
                deleteIconFile = name(0x184),
                background = FloatArray(12) { i -> data.getInt(0x10 + i / 3 * 16 + i % 3 * 4).coerceIn(0, 255) / 255f },
                lightDirections = floats(0x50, 3),
                lightColours = floats(0x80, 3),
                ambient = floats(0xB0, 1)
            )
        }

        /** Titles are written in letters of double width; plain ones read better. */
        private fun readable(text: String): String = buildString {
            for (c in text) when (c) {
                '\u3000' -> append(' ')
                in '\uFF01'..'\uFF5E' -> append((c.code - 0xFEE0).toChar())
                '\u301C' -> append('~')
                else -> if (c.code >= 0x20) append(c)
            }
        }.replace(Regex("\\s+"), " ").trim()
    }
}

/** The number of the game a save belongs to, as the library writes it: "BESLES-50330SAVE" is of SLES-50330. */
fun serialOfSave(folder: String): String? =
    Regex("^B[A-Z]([A-Z]{4})-?(\\d{5})").find(folder.uppercase())?.let { "${it.groupValues[1]}-${it.groupValues[2]}" }

internal const val MOST_FILES = 1024

/** What the console itself allows, and what cannot lead out of a folder. */
internal fun String.isCardName() =
    isNotEmpty() && length < CardRecord.NAME_SIZE && trim('.').isNotEmpty() && none { it == '/' || it == '\u0000' || it == '?' || it == '*' }
