package com.sbro.emucorex.data

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CoreVersionTest {
    private val cmake = listOf("src/main/cpp/ARM_ANDROID/CMakeLists.txt", "app/src/main/cpp/ARM_ANDROID/CMakeLists.txt")
        .map(::File).first(File::isFile).readText()

    @Test fun appAndCoreNameTheSameVersion() {
        val version = Regex("""GIT_TAG \\"v([0-9.]+)\\"""").find(cmake)!!.groupValues[1]
        assertEquals(ProfileDeviceInfoProvider.CORE_VERSION, version)
        assertEquals(version, Regex("""GIT_REV \\"v([0-9.]+)\\"""").find(cmake)!!.groupValues[1])
        assertEquals(version.substringAfter('.'), Regex("GIT_TAG_MID ([0-9]+)").find(cmake)!!.groupValues[1])
    }

    @Test fun backupsOfEarlierVersionsFit() {
        listOf(ProfileDeviceInfoProvider.CORE_VERSION, "0.4", "2.8.0").forEach { assertTrue(it, ProfileDeviceInfoProvider.isSameCore(it)) }
        listOf("", "0.3", "2.6.3", "0.55").forEach { assertFalse(it, ProfileDeviceInfoProvider.isSameCore(it)) }
    }
}
