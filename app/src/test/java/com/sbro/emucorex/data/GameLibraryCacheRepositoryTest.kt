package com.sbro.emucorex.data

import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** Every screen has to find the library that the home screen has kept, whichever of the folders can be reached. */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class GameLibraryCacheRepositoryTest {
    private val reachable = mutableSetOf("/card", "/internal")
    private val cache = GameLibraryCacheRepository(RuntimeEnvironment.getApplication()) { it in reachable }
    private val folders = listOf("/card", "/internal")

    private fun game(path: String) =
        GameItem(title = "Game", path = path, fileName = path, fileSize = 1L, lastModified = 1L, serial = "SCUS94900")

    /** As the home screen does it. */
    private fun keep(vararg paths: String) =
        cache.save(GameLibraryCacheRepository.libraryKey(folders.filter { it in reachable }), paths.map(::game))

    private fun found() = cache.loadLibrary(folders).map { it.path }

    @Test
    fun `the games of two folders are found`() {
        keep("/card/a.cue", "/internal/b.cue")
        assertEquals(listOf("/card/a.cue", "/internal/b.cue"), found())
    }

    @Test
    fun `with a folder gone the list is the one of the home screen`() {
        keep("/card/a.cue", "/internal/b.cue")
        reachable -= "/card"
        keep("/internal/b.cue")
        assertEquals(listOf("/internal/b.cue"), found())
        reachable += "/card"
        assertEquals(listOf("/card/a.cue", "/internal/b.cue"), found())
    }

    @Test
    fun `a folder that never could be reached hides nothing`() {
        reachable -= "/card"
        keep("/internal/b.cue")
        assertEquals(listOf("/internal/b.cue"), found())
    }

    @Test
    fun `without any folder the last list stays`() {
        keep("/card/a.cue", "/internal/b.cue")
        reachable.clear()
        assertEquals(listOf("/card/a.cue", "/internal/b.cue"), found())
    }

    @Test
    fun `without chosen folders there are no games`() {
        assertEquals(emptyList<GameItem>(), cache.loadLibrary(emptyList()))
    }
}
