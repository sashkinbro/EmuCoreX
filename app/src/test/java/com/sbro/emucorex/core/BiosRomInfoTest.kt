package com.sbro.emucorex.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class BiosRomInfoTest {
    @get:Rule
    val temp = TemporaryFolder()

    @Test
    fun parsesRomverFields() {
        val info = BiosRomInfo.parse("0220EC20060210\n")!!
        assertEquals("2.20", info.version)
        assertEquals(BiosRomInfo.Region.EUROPE, info.region)
        assertEquals("2006-02-10", info.date)
        assertEquals(BiosRomInfo.Region.USA, BiosRomInfo.parse("0160AC20000727")!!.region)
        assertEquals("1.60", BiosRomInfo.parse("0160AC20000727")!!.version)
    }

    @Test
    fun rejectsGarbage() {
        assertNull(BiosRomInfo.parse("short"))
        assertNull(BiosRomInfo.parse("ABCDEC20060210"))
    }

    @Test
    fun readsRomverThroughRomdir() {
        // ROMDIR at 0x10: RESET (size 0x10), ROMDIR (size 0x40), ROMVER (size 0x10); files laid out from 0.
        val image = ByteArray(0x200)
        fun entry(at: Int, name: String, size: Int) {
            name.toByteArray().copyInto(image, at)
            image[at + 12] = size.toByte()
            image[at + 13] = (size shr 8).toByte()
        }
        entry(0x10, "RESET", 0x10)
        entry(0x20, "ROMDIR", 0x40)
        entry(0x30, "ROMVER", 0x0E)
        "0250JC20041209".toByteArray().copyInto(image, 0x50)
        val file = temp.newFile("scph.bin").apply { writeBytes(image) }
        val info = BiosRomInfo.read(file)!!
        assertEquals("2.50", info.version)
        assertEquals(BiosRomInfo.Region.JAPAN, info.region)
        assertEquals("2004-12-09", info.date)
    }
}
