// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.memcard

import java.io.File
import java.io.IOException
import java.util.Random
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class Ps2CardTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val time = CardTime(2024, 2, 29, 23, 59, 58)
    private lateinit var image: File
    private lateinit var plain: File

    @Before
    fun makeCards() {
        image = folder.newFile("card.ps2").apply { writeBytes(ByteArray(8 * 1024 * 1024 / 512 * 528) { -1 }) }
        plain = folder.newFolder("folder.ps2")
        Ps2Card.format(image)
        Ps2Card.format(plain)
    }

    private fun save(name: String, vararg files: Pair<String, Int>) = CardSave(
        CardRecord.of(name, CardRecord.FOLDER_MODE, files.size + 2, time, time),
        files.map { (file, size) ->
            CardFile(CardRecord.of(file, CardRecord.FILE_MODE, size, time, time), ByteArray(size).also { Random(size.toLong()).nextBytes(it) })
        }
    )

    private fun assertSame(expected: CardSave, actual: CardSave) {
        assertEquals(expected.name, actual.name)
        assertEquals(expected.files.map { it.name }, actual.files.map { it.name })
        expected.files.zip(actual.files).forEach { (a, b) ->
            assertArrayEquals(a.data, b.data)
            assertEquals(a.record.modified, b.record.modified)
            assertEquals(a.record.mode, b.record.mode)
        }
    }

    @Test
    fun checksAreThoseOfARealCard() {
        // The first page of any card the console formatted.
        val page = cardHead(8192).copyOf(512)
        assertEquals("07344b777f7f25710e777f7f00000000", checksOfPage(page, 0).joinToString("") { "%02x".format(it) })
    }

    @Test
    fun aFormattedCardIsEmpty() {
        for (card in listOf(Ps2Card.open(image), Ps2Card.open(plain))) assertTrue(card.folders().isEmpty())
        assertEquals(7998L * 1024, Ps2Card.open(image).freeBytes)
        assertEquals(8L * 1024 * 1024 / 512 * 528, image.length())
    }

    @Test
    fun aCardNotFormattedIsToldFromADamagedOne() {
        val fresh = folder.newFile("new.ps2").apply { writeBytes(ByteArray(1 shl 20) { -1 }) }
        assertThrows(IOException::class.java) { Ps2Card.open(fresh) }
    }

    @Test
    fun savesComeBackAsTheyWere() {
        val saves = listOf(
            save("BESLES-50330SAVE", "BESLES-50330SAVE" to 5000, "icon.sys" to 964, "view.icn" to 49528, "empty" to 0),
            save("BASLUS-20312", "b" to 1024, "a" to 1025, "c" to 1),
            save("Many", *Array(9) { "file$it" to it * 700 })
        )
        for (path in listOf(image, plain)) {
            saves.forEach { Ps2Card.open(path).write(it) }
            val card = Ps2Card.open(path)
            assertEquals(saves.map { it.name }.sorted(), card.folders().map { it.name }.sorted())
            saves.forEach { assertSame(it, card.read(it.name)) }
        }
    }

    @Test
    fun deletingGivesTheRoomBack() {
        val before = Ps2Card.open(image).freeBytes!!
        Ps2Card.open(image).write(save("One", "a" to 100_000))
        val one = Ps2Card.open(image).freeBytes!!
        assertTrue(one < before)
        Ps2Card.open(image).write(save("Two", "a" to 70_000, "b" to 5))
        Ps2Card.open(image).delete("One")
        assertEquals(listOf("Two"), Ps2Card.open(image).folders().map { it.name })
        assertSame(save("Two", "a" to 70_000, "b" to 5), Ps2Card.open(image).read("Two"))
        Ps2Card.open(image).delete("Two")
        // One more cluster of records may stay with the root folder; the saves themselves are gone.
        assertTrue(before - Ps2Card.open(image).freeBytes!! <= 1024)
        Ps2Card.open(plain).write(save("One", "a" to 10))
        Ps2Card.open(plain).delete("One")
        assertTrue(Ps2Card.open(plain).folders().isEmpty())
        assertEquals(listOf(FolderCard.SUPERBLOCK), plain.list()!!.toList())
    }

    @Test
    fun aSaveThatDoesNotFitLeavesTheCardAsItWas() {
        Ps2Card.open(image).write(save("One", "a" to 3_000_000))
        val before = image.readBytes()
        assertThrows(CardFullException::class.java) { Ps2Card.open(image).write(save("Two", "a" to 6_000_000)) }
        assertThrows(SaveExistsException::class.java) { Ps2Card.open(image).write(save("One", "a" to 1)) }
        assertArrayEquals(before, image.readBytes())
        assertEquals(setOf("card.ps2", "folder.ps2"), folder.root.list()!!.toSet())
    }

    @Test
    fun aSaveIsReplacedOnlyWhenAsked() {
        for (path in listOf(image, plain)) {
            Ps2Card.open(path).write(save("One", "a" to 3000, "b" to 2))
            assertThrows(SaveExistsException::class.java) { Ps2Card.open(path).write(save("One", "c" to 7)) }
            Ps2Card.open(path).write(save("One", "c" to 7), replace = true)
            assertSame(save("One", "c" to 7), Ps2Card.open(path).read("One"))
            assertEquals(1, Ps2Card.open(path).folders().size)
        }
    }

    @Test
    fun manySavesFillTheListOfTheCard() {
        repeat(41) { Ps2Card.open(image).write(save("Save$it", "a" to it * 100 + 1)) }
        Ps2Card.open(image).delete("Save7")
        Ps2Card.open(image).write(save("Again", "a" to 12))
        val card = Ps2Card.open(image)
        assertEquals(41, card.folders().size)
        assertEquals("Again", card.folders()[7].name)
        assertSame(save("Save40", "a" to 4001), card.read("Save40"))
    }

    @Test
    fun namesADeviceMayNotTakeComeBack() {
        val odd = save("BISLPS-25050<A>", "a|b" to 10, "plain" to 3)
        Ps2Card.open(plain).write(odd)
        assertSame(odd, Ps2Card.open(plain).read("BISLPS-25050<A>"))
        Ps2Card.open(plain).delete("BISLPS-25050<A>")
        assertTrue(Ps2Card.open(plain).folders().isEmpty())
    }

    @Test
    fun savesAreCarriedInFiles() {
        val save = save("BESLES-50330SAVE", "a" to 5000, "icon.sys" to 1024, "none" to 0)
        val bytes = save.toPsu()
        assertEquals(0, bytes.size % 512)
        assertSame(save, CardSave.fromPsu(bytes))
        assertThrows(IOException::class.java) { CardSave.fromPsu(bytes.copyOf(3000)) }
        assertThrows(IOException::class.java) { CardSave.fromPsu(ByteArray(2000)) }
        val out = save("../../etc", "a" to 1).toPsu()
        assertThrows(IOException::class.java) { CardSave.fromPsu(out) }
    }

    @Test
    fun theListOfTheCoreGivesOrderAndDates() {
        val save = File(plain, "BESLES-50330SAVE").apply { mkdirs() }
        File(save, "second").writeText("2")
        File(save, "first").writeText("1")
        File(save, "_pcsx2_index").writeText(
            "\$ROOT:\n  timeCreated: 1709251198\n  timeModified: 1709251198\n" +
                "second:\n  order: 2\n  timeCreated: 1709251198\n  timeModified: 1709251198\n" +
                "first: {order: 1,timeCreated: 1709251198,timeModified: 1709251198}\n"
        )
        val read = Ps2Card.open(plain).read("BESLES-50330SAVE")
        assertEquals(listOf("first", "second"), read.files.map { it.name })
        assertEquals(time, read.files[1].record.modified)
        assertEquals(time, read.folder.modified)
    }

    @Test
    fun theGameOfASaveIsKnownByItsName() {
        assertEquals("SLES-50330", serialOfSave("BESLES-50330SAVE"))
        assertEquals("SLUS-20312", serialOfSave("BASLUS-2031200000"))
        assertNull(serialOfSave("OPL"))
        assertFalse("..".isCardName())
    }

    @Test
    fun anIconMovesBetweenItsShapes() {
        // One triangle that is small in the first shape and big in the second, with keys that pass from one to the other.
        val out = java.nio.ByteBuffer.allocate(20 + 3 * 32 + 20 + 2 * 24).order(java.nio.ByteOrder.LITTLE_ENDIAN)
        listOf(0x10000, 2, 0, 0x3F800000, 3).forEach(out::putInt)
        for ((x, y) in listOf(-1 to -1, 1 to -1, 0 to 1)) {
            for (size in listOf(1024, 4096)) listOf(x * size, y * size, 0, 0).forEach { out.putShort(it.toShort()) }
            listOf(0, 0, -4096, 0, 0, 0).forEach { out.putShort(it.toShort()) }
            out.putInt(0x80808080.toInt())
        }
        listOf(1, 60).forEach(out::putInt)
        out.putFloat(1f).putInt(0).putInt(2)
        for (shape in 0..1) {
            out.putInt(shape).putInt(2)
            out.putFloat(0f).putFloat(1f - shape).putFloat(60f).putFloat(shape.toFloat())
        }
        val icon = SaveIcon.of(out.array())!!
        assertTrue(icon.moves)
        val painter = icon.Painter(64)
        fun covered(seconds: Float): Int {
            painter.draw(seconds, 0f, null)
            return painter.pixels.count { it != 0 }
        }
        val sizes = listOf(0f, 0.25f, 0.5f, 0.75f, 0.95f).map(::covered)
        assertTrue(sizes.toString(), sizes.zipWithNext().all { (a, b) -> b > a * 1.1f })
    }
}
