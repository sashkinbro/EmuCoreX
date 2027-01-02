// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.home

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The PS2 mode has no side menu, so it must not be on while the screen only says that there are no games. */
class HomeShelfShownTest {
    private val ready = HomeUiState(
        isBootstrapping = false, isLoading = false, gameFolderSet = true, biosValid = true, libraryViewMode = HomeLibraryViewMode.SHELF
    )

    @Test fun onlyWithGamesAndABios() {
        assertTrue(ready.showsShelf)
        assertFalse(ready.copy(gameFolderSet = false).showsShelf)
        assertFalse(ready.copy(biosValid = false).showsShelf)
        assertFalse(ready.copy(libraryViewMode = HomeLibraryViewMode.GRID).showsShelf)
    }

    @Test fun whileTheLibraryIsReadItStaysAsItWas() {
        assertTrue(ready.copy(gameFolderSet = false, isLoading = true).showsShelf)
        assertTrue(ready.copy(biosValid = false, isBootstrapping = true).showsShelf)
    }
}
