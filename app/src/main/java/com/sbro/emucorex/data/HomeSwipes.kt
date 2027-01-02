// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

/** What a swipe on the home screen opens, by the way the finger goes; null opens nothing. Off until the user asks for it. */
data class HomeSwipes(
    val on: Boolean = false,
    val left: DrawerItemId? = DrawerItemId.PS2_MODE,
    val right: DrawerItemId? = DrawerItemId.APP_SETTINGS
) {
    companion object {
        /** The places of the side menu a swipe may lead to. */
        val TARGETS = listOf(
            DrawerItemId.APP_SETTINGS, DrawerItemId.PS2_MODE, DrawerItemId.GAME_SETTINGS, DrawerItemId.HUB,
            DrawerItemId.CATALOG_SEARCH, DrawerItemId.ACHIEVEMENTS, DrawerItemId.PLAY_TIME, DrawerItemId.SAVE_STATES,
            DrawerItemId.MEMORY_CARDS, DrawerItemId.TEXTURE_MANAGER, DrawerItemId.CHEAT_MANAGER, DrawerItemId.PROFILE
        )
        const val NOTHING = "NOTHING"

        /** A name from a file of another version may be unknown here: then the usual place. */
        fun target(name: String?, usual: DrawerItemId?): DrawerItemId? =
            if (name == NOTHING) null else TARGETS.firstOrNull { it.name == name } ?: usual
    }
}
