package com.sbro.emucorex.data

import com.sbro.emucorex.core.EmulatorStorage
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * A PNACH `[section]` is one cheat, as in PCSX2: `//` lines inside it are
 * comments, so per-slot cheats never collapse into a toggle that writes both
 * teams' addresses.
 */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [29])
class CheatPnachSectionParsingTest {
    private val context = RuntimeEnvironment.getApplication()
    private val gameKey = "SLUS-20130_TEST"

    @Test
    fun `comment lines inside a section do not rename or merge it`() {
        val blocks = importAndRead(
            """
            [P1-1 Attack State Modifier]
            author=Hacc
            description=0000 - Super Cancel Limit On
            // EFFF - ?
            patch=1,EE,10C1D3C8,extended,00000000

            [P2-1 Attack State Modifier]
            author=Hacc
            description=0000 - Super Cancel Limit On
            // EFFF - ?
            patch=1,EE,10C23F28,extended,00000000
            """.trimIndent()
        )

        assertEquals(
            listOf(
                "P1-1 Attack State Modifier" to listOf("patch=1,EE,10C1D3C8,extended,00000000"),
                "P2-1 Attack State Modifier" to listOf("patch=1,EE,10C23F28,extended,00000000")
            ),
            blocks
        )
    }

    @Test
    fun `repeated section names become separate toggles`() {
        val blocks = importAndRead(
            """
            [Super Codes\Infinite Super]
            patch=1,EE,10C1D400,extended,00000960

            [Super Codes\Infinite Super]
            patch=1,EE,10C209B0,extended,00000960
            """.trimIndent()
        )

        assertEquals(
            listOf(
                "Super Codes\\Infinite Super" to listOf("patch=1,EE,10C1D400,extended,00000960"),
                "Super Codes\\Infinite Super (2)" to listOf("patch=1,EE,10C209B0,extended,00000960")
            ),
            blocks
        )
    }

    @Test
    fun `files without sections still use comment titles and merge repeats`() {
        val blocks = importAndRead(
            """
            // Infinite Health
            patch=1,EE,00100000,word,00000064
            // Max Money
            patch=1,EE,00200000,word,000F423F
            // Infinite Health
            patch=1,EE,00100004,word,00000064
            """.trimIndent()
        )

        assertEquals(
            listOf(
                "Infinite Health" to listOf(
                    "patch=1,EE,00100000,word,00000064",
                    "patch=1,EE,00100004,word,00000064"
                ),
                "Max Money" to listOf("patch=1,EE,00200000,word,000F423F")
            ),
            blocks
        )
    }

    @Test
    fun legacyHeaderAndSectionWithSameNameStaySeparate() {
        val blocks = importAndRead(
            """
            // Infinite Health
            patch=1,EE,00100000,word,00000064
            [Infinite Health]
            comment=Health for the second slot
            patch=1,EE,00200000,word,00000064
            """.trimIndent()
        )

        assertEquals(
            listOf(
                "Infinite Health" to listOf("patch=1,EE,00100000,word,00000064"),
                "Infinite Health (2)" to listOf("patch=1,EE,00200000,word,00000064")
            ),
            blocks
        )
    }

    @Test
    fun savedLegacyIdDoesNotEnableOtherCodesAfterUpgrade() {
        val contents = """
            [First slot]
            patch=1,EE,00100000,word,00000064
            // Second slot
            patch=1,EE,00100004,word,00000064
            [Second slot]
            patch=1,EE,00200000,word,00000064
        """.trimIndent()
        val repository = CheatRepository(context)
        try {
            repository.importCheatFile(gameKey, contents)
            repository.setEnabledBlocks(gameKey, setOf("second_slot_2"))
            val config = requireNotNull(repository.getGameConfig(gameKey, "SLUS-20130", null))
            assertEquals(listOf("First slot", "Second slot"), config.blocks.map { it.title })
            assertEquals(listOf(false, false), config.blocks.map { it.enabled })
        } finally {
            repository.deleteImportedCheats(gameKey, "SLUS-20130", null)
        }
    }

    private fun importAndRead(contents: String): List<Pair<String, List<String>>> {
        val repository = CheatRepository(context)
        try {
            repository.importCheatFile(gameKey, contents)
            val config = requireNotNull(repository.getGameConfig(gameKey, "SLUS-20130", null))
            return config.blocks.map { it.title to it.lines }
        } finally {
            File(EmulatorStorage.importedCheatsDir(context), "$gameKey.pnach").delete()
            repository.setEnabledBlocks(gameKey, emptySet())
        }
    }
}
