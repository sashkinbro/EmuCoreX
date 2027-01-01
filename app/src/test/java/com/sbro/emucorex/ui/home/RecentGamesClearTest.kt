// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.home

import android.app.Application
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.assertCountEquals
import androidx.compose.ui.test.getUnclippedBoundsInRoot
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onAllNodesWithTag
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The row of recent games goes smoothly, and nothing is lost or started by chance on its way. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = Application::class)
class RecentGamesClearTest {
    @get:Rule val rule = createComposeRule()

    private var remembered by mutableStateOf(listOf("a", "b"))
    private var onScreen by mutableStateOf(true)
    private lateinit var clear: RecentGamesClear<String>
    private var cleared = 0
    private var pressed = 0

    private fun show() {
        rule.mainClock.autoAdvance = false
        rule.setContent {
            Box(Modifier.fillMaxSize()) { if (onScreen) {
                clear = rememberRecentGamesClear()
                val games = clear.shown(remembered)
                LazyVerticalGrid(GridCells.Fixed(1)) {
                    if (games.isNotEmpty()) item(key = "recent") {
                        Row(Modifier.fillMaxWidth().height(100.dp).then(clear.row())) {
                            games.forEachIndexed { index, game ->
                                Box(clear.cover { index }.size(50.dp).testTag(game).clickable { pressed++ })
                            }
                        }
                    }
                    item(key = "library") { Box(glidesUp(clear).fillMaxWidth().height(60.dp).testTag("library")) }
                }
            } }
        }
        rule.mainClock.advanceTimeByFrame()
    }

    private fun start(store: () -> Unit = { remembered = emptyList() }) =
        rule.runOnUiThread { clear.start(now = { remembered }, onClear = { cleared++; store() }, onFocusLost = {}) }

    private fun libraryTop() = rule.onNodeWithTag("library").getUnclippedBoundsInRoot().top

    @Test fun theGamesAreForgottenAtOnceAndTheLibraryGlidesUp() {
        show()
        start()
        assertEquals(1, cleared)
        rule.mainClock.advanceTimeBy(300)
        rule.onNodeWithTag("a").assertExists()
        assertEquals(100.dp, libraryTop())
        var between = 0
        repeat(60) {
            rule.mainClock.advanceTimeByFrame()
            if (libraryTop() > 1.dp && libraryTop() < 99.dp) between++
        }
        assertTrue("the library jumped up", between > 5)
        rule.mainClock.advanceTimeBy(1_000)
        rule.onAllNodesWithTag("a").assertCountEquals(0)
        assertEquals(0.dp, libraryTop())
        assertFalse(clear.running)
    }

    @Test fun aCoverOnItsWayOutCannotBePressed() {
        show()
        rule.onNodeWithTag("a").performTouchInput { down(center); up() }
        rule.mainClock.advanceTimeBy(100)
        assertEquals(1, pressed)
        start()
        rule.mainClock.advanceTimeBy(100)
        rule.onNodeWithTag("a").performTouchInput { down(center); up() }
        rule.mainClock.advanceTimeBy(100)
        assertEquals(1, pressed)
    }

    @Test fun aSecondAnswerDoesNothing() {
        show()
        start()
        start()
        assertEquals(1, cleared)
    }

    @Test fun aGameStartedMeanwhileStaysInTheRow() {
        show()
        start()
        rule.mainClock.advanceTimeBy(200)
        rule.runOnUiThread { remembered = listOf("c") }
        rule.mainClock.advanceTimeBy(3_000)
        rule.onNodeWithTag("c").assertExists()
        rule.onAllNodesWithTag("a").assertCountEquals(0)
        assertEquals(1, cleared)
    }

    @Test fun aSlowStorageDoesNotBringTheCoversBack() {
        show()
        start(store = {})
        rule.mainClock.advanceTimeBy(900)
        assertTrue(clear.running)
        rule.runOnUiThread { remembered = emptyList() }
        rule.mainClock.advanceTimeBy(2_000)
        rule.onAllNodesWithTag("a").assertCountEquals(0)
        assertFalse(clear.running)
    }

    @Test fun aScreenLeftInTheMiddleComesBackClean() {
        show()
        start()
        rule.mainClock.advanceTimeBy(200)
        rule.runOnUiThread { onScreen = false }
        rule.mainClock.advanceTimeBy(100)
        rule.onAllNodesWithTag("library").assertCountEquals(0)
        rule.runOnUiThread { onScreen = true }
        rule.mainClock.advanceTimeBy(100)
        rule.waitForIdle()
        rule.mainClock.advanceTimeBy(100)
        rule.onAllNodesWithTag("a").assertCountEquals(0)
        assertEquals(0.dp, libraryTop())
        assertFalse(clear.running)
        assertEquals(1, cleared)
    }
}
