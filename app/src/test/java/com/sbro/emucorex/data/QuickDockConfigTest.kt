package com.sbro.emucorex.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class QuickDockConfigTest {
    private val ids = QuickDockActionId.entries

    @Test
    fun blankOrMissingValueGivesDefaults() {
        assertEquals(QuickDockConfig.DEFAULT, QuickDockConfig.parse(null))
        assertEquals(QuickDockConfig.DEFAULT, QuickDockConfig.parse(""))
    }

    @Test
    fun roundTripKeepsOrderAndFlags() {
        val custom = QuickDockConfig.move(QuickDockConfig.setEnabled(QuickDockConfig.DEFAULT, QuickDockActionId.PAUSE, true), 4, -4)
        assertEquals(custom, QuickDockConfig.parse(QuickDockConfig.serialize(custom)))
        assertEquals(QuickDockActionId.PAUSE, custom.first().id)
    }

    @Test
    fun unknownKeysAreDroppedAndNewButtonsAppended() {
        val parsed = QuickDockConfig.parse("menu:1,laser:1,save:0,menu:0")
        assertEquals(ids.size, parsed.size)
        assertEquals(QuickDockEntry(QuickDockActionId.MENU, true), parsed[0])
        assertEquals(QuickDockEntry(QuickDockActionId.SAVE, false), parsed[1])
        assertEquals(ids.toSet(), parsed.map { it.id }.toSet())
    }

    @Test
    fun allHiddenFallsBackToDefaults() {
        assertEquals(QuickDockConfig.DEFAULT, QuickDockConfig.parse(ids.joinToString(",") { "${it.key}:0" }))
    }

    @Test
    fun lastShownButtonCannotBeHidden() {
        val onlySave = ids.map { QuickDockEntry(it, it == QuickDockActionId.SAVE) }
        assertEquals(onlySave, QuickDockConfig.setEnabled(onlySave, QuickDockActionId.SAVE, false))
    }

    @Test
    fun menuIsAddedWhenTheDockIsTheOnlyWayToIt() {
        val noMenu = QuickDockConfig.setEnabled(QuickDockConfig.DEFAULT, QuickDockActionId.MENU, false)
        assertTrue(QuickDockActionId.MENU !in QuickDockConfig.visible(noMenu, menuReachableOtherwise = true))
        assertEquals(QuickDockActionId.MENU, QuickDockConfig.visible(noMenu, menuReachableOtherwise = false).last())
    }

    @Test
    fun moveIgnoresOutOfRange() {
        assertEquals(QuickDockConfig.DEFAULT, QuickDockConfig.move(QuickDockConfig.DEFAULT, 0, -1))
        assertEquals(QuickDockConfig.DEFAULT, QuickDockConfig.move(QuickDockConfig.DEFAULT, ids.lastIndex, 1))
    }

    @Test
    fun atMostFiveButtonsAreShown() {
        val all = QuickDockConfig.parse(ids.joinToString(",") { "${it.key}:1" })
        assertEquals(QuickDockConfig.MAX_VISIBLE, all.count { it.enabled })
        assertEquals(all, QuickDockConfig.setEnabled(all, all.first { !it.enabled }.id, true))
        val noMenu = QuickDockConfig.parse("save:1,load:1,turbo:1,screenshot:1,pause:1,menu:0")
        val visible = QuickDockConfig.visible(noMenu, menuReachableOtherwise = false)
        assertEquals(QuickDockConfig.MAX_VISIBLE, visible.size)
        assertEquals(QuickDockActionId.MENU, visible.last())
    }
}
