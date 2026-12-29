// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.memcard

import java.io.Closeable
import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import java.nio.file.StandardCopyOption

class CardFullException : IOException("No room on the card")
class SaveExistsException : IOException("The save is already on the card")

/** The saves of one PS2 memory card. Not for use while a game runs with the card in it. */
interface Ps2Card {
    /** Null on a folder card, which has as much room as the device. */
    val freeBytes: Long?
    val totalBytes: Long?

    /** The folders of the saves, in the order of the card. */
    fun folders(): List<CardRecord>
    fun read(name: String): CardSave

    /** Only the named files of a save; what is not there is left out. */
    fun readFiles(folder: String, wanted: (CardRecord) -> Boolean): CardSave

    /** Puts the saves on the card. On a card that is one file it is all of them or, when one does not fit, none. */
    fun write(saves: Sequence<CardSave>, replace: Boolean = false)
    fun write(save: CardSave, replace: Boolean = false) = write(sequenceOf(save), replace)
    fun delete(names: Collection<String>)
    fun delete(name: String) = delete(listOf(name))

    companion object {
        fun open(path: File): Ps2Card = if (path.isDirectory) FolderCard(path) else ImageCard(path)

        /** Whether nothing was ever written on the card: the console formats such a card before the first save. */
        fun isNew(path: File): Boolean {
            if (path.isDirectory) return !File(path, FolderCard.SUPERBLOCK).exists()
            val start = ByteArray(4096)
            RandomAccessFile(path, "r").use { if (it.length() < start.size) return false else it.readFully(start) }
            return start.all { it == (-1).toByte() } || start.all { it == 0.toByte() }
        }

        /** Makes a new card ready for saves, as the console does before the first save. Everything on it is lost. */
        fun format(path: File) {
            if (path.isDirectory) {
                val head = cardHead(FOLDER_CARD_CLUSTERS)
                File(path, FolderCard.SUPERBLOCK).writeBytes(ByteArray(FolderCard.SUPERBLOCK_SIZE) { head.getOrElse(it) { -1 } })
            } else {
                ImageCard.format(path)
            }
        }

        private const val FOLDER_CARD_CLUSTERS = 8192
    }
}

/** A card kept as one file, a copy of the console's own card. */
class ImageCard(private val path: File) : Ps2Card {
    override val freeBytes: Long
    override val totalBytes: Long

    init {
        Image(path, write = false).use {
            totalBytes = it.usable.toLong() * it.clusterSize
            freeBytes = it.freeClusters().toLong() * it.clusterSize
        }
    }

    override fun folders() = Image(path, write = false).use { image ->
        image.records(image.root).filter { it.isUsed && it.isFolder && it.name.trim('.').isNotEmpty() }
    }

    override fun read(name: String) = readFiles(name) { true }

    override fun readFiles(folder: String, wanted: (CardRecord) -> Boolean) = Image(path, write = false).use { image ->
        val record = image.find(folder)?.second ?: throw IOException("No such save")
        CardSave(record, image.files(record).filter(wanted).map { CardFile(it, image.data(it)) })
    }

    override fun write(saves: Sequence<CardSave>, replace: Boolean) = change { image ->
        for (save in saves) {
            if (image.find(save.name) != null) {
                if (!replace) throw SaveExistsException()
                image.delete(save.name)
            }
            image.add(save)
        }
    }

    override fun delete(names: Collection<String>) = change { image -> names.forEach(image::delete) }

    /** Works on a copy that takes the card's place only when all of it is written: nothing can leave half a card. */
    private fun change(work: (Image) -> Unit) {
        val copy = File(path.parentFile, "${path.name}.edit")
        try {
            path.copyTo(copy, overwrite = true)
            Image(copy, write = true).use {
                work(it)
                it.sync()
            }
            Files.move(copy.toPath(), path.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
        } finally {
            copy.delete()
        }
    }

    private class Image(path: File, write: Boolean) : Closeable {
        private val file = RandomAccessFile(path, if (write) "rw" else "r")
        private val pageSize: Int
        private val pagesInCluster: Int

        /** With the 16 bytes of checks a real card keeps after every page, or without. */
        private val stride: Int
        private val clusters: Int
        private val dataStart: Int
        private val dataEnd: Int
        private val tables: IntArray
        val root: Int
        val clusterSize: Int

        /** The console leaves the end of the card alone, and so must we. */
        val usable: Int
        private val chain: IntArray

        init {
            try {
                val head = ByteArray(0x154)
                if (file.length() < 0x2000) throw IOException("Not a card")
                file.readFully(head)
                if (String(head, 0, 28, Charsets.ISO_8859_1) != "Sony PS2 Memory Card Format ") throw IOException("The card is not formatted")
                val data = ByteBuffer.wrap(head).order(ByteOrder.LITTLE_ENDIAN)
                pageSize = data.getShort(0x28).toInt()
                pagesInCluster = data.getShort(0x2A).toInt()
                clusters = data.getInt(0x30)
                dataStart = data.getInt(0x34)
                dataEnd = data.getInt(0x38)
                root = data.getInt(0x3C)
                clusterSize = pageSize * pagesInCluster
                if (pageSize != 512 || pagesInCluster !in 1..16 || clusters !in 1..(1 shl 20) || dataStart !in 1 until clusters ||
                    dataEnd !in 1..(clusters - dataStart) || root !in 0 until dataEnd
                ) throw IOException("The card is damaged")
                stride = if (file.length() >= clusters.toLong() * pagesInCluster * (pageSize + CHECKS)) pageSize + CHECKS else pageSize
                usable = if (dataEnd >= 1000) dataEnd / 1000 * 1000 - 1 else dataEnd
                val perCluster = clusterSize / 4
                val lists = IntArray(32) { data.getInt(0x50 + it * 4) }
                tables = IntArray((dataEnd + perCluster - 1) / perCluster) { i ->
                    val list = lists.getOrElse(i / perCluster) { 0 }
                    if (list !in 1 until clusters) throw IOException("The card is damaged")
                    ints(cluster(list))[i % perCluster].also { if (it !in 1 until clusters) throw IOException("The card is damaged") }
                }
                chain = IntArray(dataEnd)
                tables.forEachIndexed { i, table ->
                    val part = ints(cluster(table))
                    part.copyInto(chain, i * perCluster, 0, minOf(perCluster, dataEnd - i * perCluster))
                }
            } catch (e: Exception) {
                file.close()
                throw if (e is IOException) e else IOException("The card is damaged", e)
            }
        }

        private fun ints(bytes: ByteArray) = IntArray(bytes.size / 4).also {
            ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer().get(it)
        }

        private fun cluster(number: Int): ByteArray {
            val out = ByteArray(clusterSize)
            for (page in 0 until pagesInCluster) {
                file.seek((number.toLong() * pagesInCluster + page) * stride)
                file.readFully(out, page * pageSize, pageSize)
            }
            return out
        }

        private fun writePage(cluster: Int, page: Int, bytes: ByteArray, from: Int) {
            file.seek((cluster.toLong() * pagesInCluster + page) * stride)
            file.write(bytes, from, pageSize)
            if (stride > pageSize) file.write(checksOfPage(bytes, from))
        }

        private fun writeCluster(number: Int, bytes: ByteArray) {
            for (page in 0 until pagesInCluster) writePage(number, page, bytes, page * pageSize)
        }

        private fun chainOf(start: Int): List<Int> {
            val out = ArrayList<Int>()
            var at = start
            while (at in 0 until dataEnd) {
                if (chain[at] >= 0 || out.size > dataEnd) throw IOException("The card is damaged")
                out += at
                val next = chain[at]
                if (next == LAST) break
                at = next and Int.MAX_VALUE
            }
            return out
        }

        private val changedTables = sortedSetOf<Int>()

        private fun link(cluster: Int, to: Int) {
            chain[cluster] = to
            changedTables += cluster / (clusterSize / 4)
        }

        fun freeClusters() = (0 until usable).count { chain[it] >= 0 }

        private fun take(count: Int): List<Int> {
            val out = ArrayList<Int>(count)
            var at = 0
            while (out.size < count) {
                if (at >= usable) throw CardFullException()
                if (chain[at] >= 0) out += at
                at++
            }
            out.forEachIndexed { i, cluster -> link(cluster, if (i == count - 1) LAST else out[i + 1] or Int.MIN_VALUE) }
            return out
        }

        /** All records of the folder that starts at [start], also those of deleted files. */
        fun records(start: Int, count: Int? = null): List<CardRecord> {
            val all = chainOf(start)
            if (all.isEmpty()) throw IOException("The card is damaged")
            val out = ArrayList<CardRecord>()
            for (cluster in all) {
                val bytes = cluster(dataStart + cluster)
                for (at in bytes.indices step CardRecord.SIZE) out += CardRecord(bytes.copyOfRange(at, at + CardRecord.SIZE))
            }
            return out.take((count ?: out[0].length).coerceIn(0, out.size))
        }

        fun find(name: String): Pair<Int, CardRecord>? =
            records(root).withIndex().firstOrNull { (i, it) -> i >= 2 && it.isUsed && it.isFolder && it.name == name }?.toPair()

        private fun IndexedValue<CardRecord>.toPair() = index to value

        fun files(folder: CardRecord) = records(folder.cluster, folder.length).filter { it.isUsed && it.isFile }

        fun data(record: CardRecord): ByteArray {
            if (record.length == 0) return ByteArray(0)
            val all = chainOf(record.cluster)
            if (record.length < 0 || record.length > all.size.toLong() * clusterSize) throw IOException("The save is damaged")
            val out = ByteArray(record.length)
            all.forEachIndexed { i, cluster ->
                val at = i * clusterSize
                if (at < out.size) cluster(dataStart + cluster).copyInto(out, at, 0, minOf(clusterSize, out.size - at))
            }
            return out
        }

        private fun writeRecord(folder: Int, index: Int, record: CardRecord) {
            val place = chainOf(folder)[index * CardRecord.SIZE / clusterSize]
            writePage(dataStart + place, index * CardRecord.SIZE % clusterSize / pageSize, record.raw, 0)
        }

        private fun free(start: Int) = chainOf(start).forEach { link(it, FREE) }

        fun delete(name: String) {
            val (index, folder) = find(name) ?: throw IOException("No such save")
            for (record in records(folder.cluster, folder.length).drop(2)) {
                if (record.isUsed && record.length > 0) free(record.cluster)
            }
            free(folder.cluster)
            writeRecord(root, index, folder.copy().apply { mode = mode and CardRecord.USED.inv() })
        }

        fun add(save: CardSave) {
            val top = records(root)
            val index = (2 until top.size).firstOrNull { !top[it].isUsed } ?: top.size
            val perCluster = clusterSize / CardRecord.SIZE
            if (index >= chainOf(root).size * perCluster) {
                val more = take(1).single()
                writeCluster(dataStart + more, ByteArray(clusterSize))
                link(chainOf(root).last(), more or Int.MIN_VALUE)
            }
            val records = ArrayList<CardRecord>()
            records += CardRecord.of(".", CardRecord.FOLDER_MODE, 0, save.folder.created, save.folder.modified).apply {
                cluster = root
                place = index
            }
            records += CardRecord.of("..", CardRecord.FOLDER_MODE, 0, save.folder.created, save.folder.modified)
            for (file in save.files) {
                val clusters = take((file.data.size + clusterSize - 1) / clusterSize)
                clusters.forEachIndexed { i, cluster ->
                    val part = ByteArray(clusterSize)
                    file.data.copyInto(part, 0, i * clusterSize, minOf(file.data.size, (i + 1) * clusterSize))
                    writeCluster(dataStart + cluster, part)
                }
                records += file.record.copy().apply {
                    mode = mode or CardRecord.USED
                    length = file.data.size
                    cluster = clusters.firstOrNull() ?: -1
                    place = 0
                }
            }
            val folder = take((records.size + perCluster - 1) / perCluster)
            folder.forEachIndexed { i, cluster ->
                val part = ByteArray(clusterSize)
                for (j in 0 until perCluster) records.getOrNull(i * perCluster + j)?.raw?.copyInto(part, j * CardRecord.SIZE)
                writeCluster(dataStart + cluster, part)
            }
            writeRecord(root, index, save.folder.copy().apply {
                mode = mode or CardRecord.USED
                length = records.size
                cluster = folder.first()
                place = 0
            })
            if (index >= top.size) writeRecord(root, 0, top[0].copy().apply { length = index + 1 })
        }

        fun sync() {
            val perCluster = clusterSize / 4
            for (i in changedTables) {
                val bytes = cluster(tables[i])
                val out = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer()
                for (j in 0 until minOf(perCluster, dataEnd - i * perCluster)) out.put(j, chain[i * perCluster + j])
                writeCluster(tables[i], bytes)
            }
            file.fd.sync()
        }

        override fun close() = file.close()
    }

    internal companion object {
        private const val CHECKS = 16
        private const val LAST = -1
        private const val FREE = Int.MAX_VALUE
        private const val CLUSTER = 1024

        fun format(path: File) {
            val raw = path.length()
            val stride = if (raw % (512 + CHECKS) == 0L) 512 + CHECKS else 512
            val clusters = (raw / stride / 2).toInt()
            if (raw % (stride * 2) != 0L || clusters !in 1024..(1 shl 18) || clusters % 256 != 0) throw IOException("Not a card")
            val tables = clusters / 256
            val lists = (tables + 255) / 256
            val start = FIRST_LIST + lists + tables
            val end = clusters - 16 - start
            val copy = File(path.parentFile, "${path.name}.edit")
            try {
                copy.outputStream().buffered(1 shl 16).use { out ->
                    val empty = ByteArray(CLUSTER) { -1 }
                    for (number in 0 until clusters) {
                        val cluster = when (number) {
                            0 -> cardHead(clusters)
                            in FIRST_LIST until FIRST_LIST + lists -> words { i ->
                                val table = (number - FIRST_LIST) * 256 + i
                                if (table < tables) FIRST_LIST + lists + table else -1
                            }
                            in FIRST_LIST + lists until start -> words { i ->
                                val place = (number - FIRST_LIST - lists) * 256 + i
                                if (place == 0 || place >= end) LAST else FREE
                            }
                            start -> CardTime.now().let { now ->
                                CardRecord.of(".", CardRecord.FOLDER_MODE, 2, now, now).raw + CardRecord.of("..", ABOVE_ROOT, 0, now, now).raw
                            }
                            else -> empty
                        }
                        for (page in 0 until 2) {
                            out.write(cluster, page * 512, 512)
                            // The console leaves erased pages wholly erased, their checks too.
                            if (stride > 512) out.write(if (cluster === empty) ByteArray(CHECKS) { -1 } else checksOfPage(cluster, page * 512))
                        }
                    }
                }
                Files.move(copy.toPath(), path.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
            } finally {
                copy.delete()
            }
        }

        private fun words(value: (Int) -> Int) =
            ByteBuffer.allocate(CLUSTER).order(ByteOrder.LITTLE_ENDIAN).apply { repeat(CLUSTER / 4) { putInt(value(it)) } }.array()

        private const val ABOVE_ROOT = 0xA426
    }
}

private const val FIRST_LIST = 8

/** The first cluster of a formatted card of so many clusters, the same as the console writes. */
internal fun cardHead(clusters: Int): ByteArray {
    val tables = clusters / 256
    val lists = (tables + 255) / 256
    val start = FIRST_LIST + lists + tables
    val end = clusters - 16 - start
    val out = ByteBuffer.wrap(ByteArray(1024) { -1 }).order(ByteOrder.LITTLE_ENDIAN)
    out.put(ByteArray(0x50)).position(0)
    out.put("Sony PS2 Memory Card Format 1.2.0.0".toByteArray(Charsets.ISO_8859_1))
    out.putShort(0x28, 512).putShort(0x2A, 2).putShort(0x2C, 16).putShort(0x2E, 0xFF00.toShort())
    out.putInt(0x30, clusters).putInt(0x34, start).putInt(0x38, end).putInt(0x3C, 0)
    out.putInt(0x40, clusters / 8 - 1).putInt(0x44, clusters / 8 - 2)
    for (i in 0 until 32) out.putInt(0x50 + i * 4, if (i < lists) FIRST_LIST + i else 0)
    out.put(0x150, 2).put(0x151, 0x2B).putShort(0x152, 0)
    out.putInt(0x154, 1024).putInt(0x158, 256).putInt(0x15C, 8)
    for (at in 0x164 until 0x17C step 4) out.putInt(at, 0)
    out.putInt(0x170, end / 1000 * 1000 + 1).putInt(0x180, 0)
    return out.array()
}

/** The bytes a real card keeps after a page: three for every 128 bytes, so that a wrong bit can be put right. */
internal fun checksOfPage(bytes: ByteArray, from: Int): ByteArray {
    val out = ByteArray(16)
    for (part in 0 until 4) {
        var columns = 0x77
        var lines = 0x7F
        var linesBack = 0x7F
        for (i in 0 until 128) {
            val value = bytes[from + part * 128 + i].toInt() and 0xFF
            fun odd(mask: Int) = Integer.bitCount(value and mask) and 1
            columns = columns xor (odd(0x55) or (odd(0x33) shl 1) or (odd(0x0F) shl 2) or
                (odd(0xAA) shl 4) or (odd(0xCC) shl 5) or (odd(0xF0) shl 6))
            if (odd(0xFF) != 0) {
                lines = lines xor (i.inv() and 0x7F)
                linesBack = linesBack xor i
            }
        }
        out[part * 3] = columns.toByte()
        out[part * 3 + 1] = lines.toByte()
        out[part * 3 + 2] = linesBack.toByte()
    }
    return out
}

/** A card kept as a folder of plain files; the core notes what files cannot say in files of its own beside them. */
class FolderCard(private val path: File) : Ps2Card {
    override val freeBytes: Long? = null
    override val totalBytes: Long? = null

    private fun File.isOurs() = !name.startsWith(CORE)

    private fun saveFolder(name: String): File? =
        path.listFiles { file -> file.isDirectory && file.isOurs() }?.firstOrNull { recordOf(it).name == name }

    private fun recordOf(folder: File): CardRecord {
        val order = Order.of(folder)
        val times = order.of(ROOT)
        val files = folder.listFiles { file -> file.isFile && file.isOurs() }.orEmpty()
        return stored(File(folder, FOLDER_RECORD)) ?: CardRecord.of(
            folder.name, CardRecord.FOLDER_MODE, files.size + 2,
            times?.created?.let(CardTime::of) ?: CardTime.ofMoment(folder.lastModified()),
            times?.modified?.let(CardTime::of) ?: CardTime.ofMoment(folder.lastModified())
        )
    }

    private fun stored(file: File): CardRecord? =
        if (!file.isFile || file.length() != CardRecord.SIZE.toLong()) null
        else runCatching { CardRecord(file.readBytes()) }.getOrNull()?.takeIf { it.name.isCardName() }

    override fun folders() = path.listFiles { file -> file.isDirectory && file.isOurs() }.orEmpty().sortedBy { it.name }.map(::recordOf)

    override fun read(name: String) = readFiles(name) { true }

    override fun readFiles(folder: String, wanted: (CardRecord) -> Boolean): CardSave {
        val place = saveFolder(folder) ?: throw IOException("No such save")
        val order = Order.of(place)
        val files = place.listFiles { file -> file.isFile && file.isOurs() }.orEmpty()
            .sortedWith(compareBy({ order.of(it.name)?.place ?: Long.MAX_VALUE }, { it.name }))
        return CardSave(recordOf(place), files.mapNotNull { file ->
            val times = order.of(file.name)
            val record = (stored(File(File(place, FILE_RECORDS), file.name)) ?: CardRecord.of(
                file.name, CardRecord.FILE_MODE, 0,
                times?.created?.let(CardTime::of) ?: CardTime.ofMoment(file.lastModified()),
                times?.modified?.let(CardTime::of) ?: CardTime.ofMoment(file.lastModified())
            )).apply { length = file.length().toInt() }
            if (!wanted(record)) null else CardFile(record, file.readBytes())
        })
    }

    override fun write(saves: Sequence<CardSave>, replace: Boolean) = saves.forEach { put(it, replace) }

    private fun put(save: CardSave, replace: Boolean) {
        val old = saveFolder(save.name)
        val target = File(path, plainName(save.name))
        if ((old != null || target.exists()) && !replace) throw SaveExistsException()
        val fresh = File(path, "${CORE}new_${target.name}")
        val away = File(path, "${CORE}old_${target.name}")
        try {
            fresh.deleteRecursively()
            away.deleteRecursively()
            if (!fresh.mkdirs()) throw IOException("The card could not be written")
            if (plainName(save.name) != save.name || save.folder.mode != CardRecord.FOLDER_MODE || save.folder.attributes != 0) {
                File(fresh, FOLDER_RECORD).writeBytes(save.folder.raw)
            }
            val index = StringBuilder("\$ROOT: {timeCreated: ${save.folder.created.seconds}, timeModified: ${save.folder.modified.seconds}}\n")
            save.files.forEachIndexed { i, file ->
                val name = plainName(file.name)
                val place = File(fresh, name)
                if (place.exists()) throw IOException("Two files of the save would have one name")
                place.writeBytes(file.data)
                if (name != file.name || file.record.mode != CardRecord.FILE_MODE || file.record.attributes != 0) {
                    File(fresh, FILE_RECORDS).mkdirs()
                    File(File(fresh, FILE_RECORDS), name).writeBytes(file.record.raw)
                }
                index.append("\"$name\": {order: ${i + 1}, timeCreated: ${file.record.created.seconds}, timeModified: ${file.record.modified.seconds}}\n")
            }
            File(fresh, ORDER).writeText(index.toString(), Charsets.ISO_8859_1)
            val before = old ?: target.takeIf { it.exists() }
            if (before != null && !before.renameTo(away)) throw IOException("The card could not be written")
            if (!fresh.renameTo(target)) {
                if (before != null) away.renameTo(before)
                throw IOException("The card could not be written")
            }
        } finally {
            fresh.deleteRecursively()
            if (target.exists() || old?.exists() == true) away.deleteRecursively()
        }
    }

    override fun delete(names: Collection<String>) = names.forEach(::remove)

    private fun remove(name: String) {
        val folder = saveFolder(name) ?: throw IOException("No such save")
        val away = File(path, "${CORE}old_${folder.name}")
        away.deleteRecursively()
        if (!folder.renameTo(away) || !away.deleteRecursively()) throw IOException("The save could not be deleted")
    }

    /** Names a card allows and a device may not, changed as the core changes them. */
    private fun plainName(name: String): String {
        val clean = name.map { if (it in "\\%:|\"<>") '_' else it }.joinToString("")
        val end = clean.trimEnd(' ', '.')
        return end + "_".repeat(clean.length - end.length)
    }

    /** The core's list of the files of a save: their order, which some games need, and their dates. */
    private class Order(private val lines: Map<String, Line>) {
        class Line(val place: Long?, val created: Long?, val modified: Long?)

        fun of(name: String): Line? = lines[name]

        companion object {
            fun of(folder: File): Order {
                val text = runCatching { File(folder, ORDER).readText(Charsets.ISO_8859_1) }.getOrDefault("")
                val lines = HashMap<String, Line>()
                var name: String? = null
                val values = HashMap<String, Long>()
                fun finish() {
                    name?.let { lines[if (it == "%ROOT") ROOT else it] = Line(values["order"], values["timeCreated"], values["timeModified"]) }
                    values.clear()
                }
                // Both ways the core and its likes write it: a name with its values below it, or in braces after it.
                for (line in text.lines()) {
                    val entry = Regex("^(\\s*)(\"[^\"]*\"|'[^']*'|[^:]+):\\s*(.*)$").find(line) ?: continue
                    val (space, key, rest) = entry.destructured
                    if (space.isEmpty()) {
                        finish()
                        name = key.trim('"', '\'')
                        Regex("(\\w+):\\s*(-?\\d+)").findAll(rest).forEach { values[it.groupValues[1]] = it.groupValues[2].toLong() }
                    } else {
                        rest.trim().trim('"', '\'').toLongOrNull()?.let { values[key.trim('"', '\'')] = it }
                    }
                }
                finish()
                return Order(lines)
            }
        }
    }

    internal companion object {
        const val SUPERBLOCK = "_pcsx2_superblock"
        const val SUPERBLOCK_SIZE = 0x2000
        private const val CORE = "_pcsx2_"
        private const val ORDER = "_pcsx2_index"
        private const val FOLDER_RECORD = "_pcsx2_meta_directory"
        private const val FILE_RECORDS = "_pcsx2_meta"
        private const val ROOT = "\$ROOT"
    }
}
