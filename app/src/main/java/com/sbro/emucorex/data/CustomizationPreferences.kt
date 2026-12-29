// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

enum class AppFontChoice(val preferenceValue: Int) {
    SYSTEM(0),
    RUBIK(1),
    EXO_2(2),
    CUSTOM(3);

    companion object {
        fun fromPreference(value: Int?): AppFontChoice =
            entries.firstOrNull { it.preferenceValue == value } ?: SYSTEM
    }
}

enum class HomeBackgroundType(val preferenceValue: Int) {
    NONE(0),
    IMAGE(1),
    GIF(2),
    VIDEO(3),
    BUILT_IN(4);

    companion object {
        fun fromPreference(value: Int?): HomeBackgroundType =
            entries.firstOrNull { it.preferenceValue == value } ?: NONE
    }
}

/** Bundled artwork choices. Values are persisted, so append new entries instead of reordering. */
enum class HomeBackgroundPreset(val preferenceValue: Int) {
    OLYMPUS(0),
    NEON_RACING(1),
    TROPICAL_RUINS(2),
    COLOSSUS_VALLEY(3),
    STEALTH_JUNGLE(4),
    GOTHIC_CITY(5),
    WEST_COAST(6),
    SAMURAI_NIGHT(7),
    CRYSTAL_PILGRIMAGE(8);

    companion object {
        fun fromPreference(value: Int?): HomeBackgroundPreset =
            entries.firstOrNull { it.preferenceValue == value } ?: OLYMPUS
    }
}

/** Artwork rendered only in the unused side gutters around an aspect-correct game frame. */
enum class EmulationSideArtwork(val preferenceValue: Int) {
    NONE(0),
    OLYMPUS(1),
    NIGHT_RACING(2),
    JUNGLE(3),
    COLOSSUS(4),
    CUSTOM(5),
    GOTHIC(6),
    STEALTH(7),
    SAMURAI(8),
    WEST_COAST(9),
    CRYSTAL(10);

    companion object {
        fun fromPreference(value: Int?): EmulationSideArtwork =
            entries.firstOrNull { it.preferenceValue == value } ?: NONE
    }
}

/** Visual treatment only; controller geometry and input hit targets never depend on this value. */
enum class TouchControlVisualStyle(val preferenceValue: Int) {
    CLASSIC(0),
    LEGACY(1),
    MODERN(2),
    ARCADE(3),
    MINIMAL(4);

    companion object {
        fun fromPreference(value: Int?): TouchControlVisualStyle =
            entries.firstOrNull { it.preferenceValue == value } ?: CLASSIC
    }
}

/** Visual feedback only; input hit targets and controller geometry never depend on this value. */
enum class TouchControlPressEffect(val preferenceValue: Int) {
    GROW(0),
    SHRINK(1),
    SPRING(2),
    GLOW(3);

    companion object {
        fun fromPreference(value: Int?): TouchControlPressEffect =
            entries.firstOrNull { it.preferenceValue == value } ?: GROW
    }
}

/** Changes the structure of the in-game menu without changing its actions or saved content order. */
enum class GameMenuLayoutStyle(val preferenceValue: Int) {
    SIDEBAR(0),
    DASHBOARD(1),
    COMMAND_CENTER(2),
    COMPACT(3);

    companion object {
        fun fromPreference(value: Int?): GameMenuLayoutStyle =
            entries.firstOrNull { it.preferenceValue == value } ?: SIDEBAR
    }
}

/** Visual and density treatment for the application navigation drawer. */
enum class DrawerVisualStyle(val preferenceValue: Int) {
    CLASSIC(0),
    COMPACT(1),
    GLASS(2),
    CONSOLE(3);

    companion object {
        fun fromPreference(value: Int?): DrawerVisualStyle =
            entries.firstOrNull { it.preferenceValue == value } ?: CLASSIC
    }
}

enum class GameMenuTabId {
    SESSION,
    CONTROLS,
    EMULATION,
    CHEATS,
    SHADERS,
    DRIVERS,
    GRAPHICS,
    FIXES,
    ACHIEVEMENTS
}

enum class DrawerItemId(val required: Boolean = false) {
    LIBRARY(required = true),
    CATALOG_SEARCH,
    HUB,
    ACHIEVEMENTS,
    PROFILE,
    PLAY_TIME,
    LAUNCH_GAME,
    LAUNCH_BIOS,
    PS2_MODE,
    GAME_SETTINGS,
    DATA_TRANSFER,
    RESET_SETTINGS,
    MEMORY_CARDS,
    TEXTURE_MANAGER,
    CHEAT_MANAGER,
    SAVE_STATES,
    APP_SETTINGS(required = true),
    SUPPORTED_FORMATS,
    FEEDBACK,
    DISCORD,
    PROJECTS(required = true)
}

/** The parts of the drawer, with their items in the order they have until the user changes it. */
enum class DrawerGroupId(val items: List<DrawerItemId>) {
    QUICK(
        listOf(
            DrawerItemId.LIBRARY, DrawerItemId.CATALOG_SEARCH, DrawerItemId.HUB, DrawerItemId.ACHIEVEMENTS,
            DrawerItemId.PROFILE, DrawerItemId.PLAY_TIME, DrawerItemId.DISCORD
        )
    ),
    LAUNCH(listOf(DrawerItemId.LAUNCH_GAME, DrawerItemId.LAUNCH_BIOS, DrawerItemId.PS2_MODE)),
    TOOLS(
        listOf(
            DrawerItemId.MEMORY_CARDS, DrawerItemId.GAME_SETTINGS, DrawerItemId.TEXTURE_MANAGER,
            DrawerItemId.CHEAT_MANAGER, DrawerItemId.SAVE_STATES
        )
    ),
    APP(
        listOf(
            DrawerItemId.APP_SETTINGS, DrawerItemId.SUPPORTED_FORMATS, DrawerItemId.DATA_TRANSFER,
            DrawerItemId.PROJECTS, DrawerItemId.FEEDBACK, DrawerItemId.RESET_SETTINGS
        )
    );

    /** Its items as [order] has them. */
    fun ordered(order: List<DrawerItemId>): List<DrawerItemId> = items.sortedBy(order::indexOf)
}

val DefaultDrawerItemOrder: List<DrawerItemId> = DrawerGroupId.entries.flatMap(DrawerGroupId::items)

enum class GameMenuSectionId(val tab: GameMenuTabId) {
    SAVE_STATES(GameMenuTabId.SESSION),
    AUTO_SAVE(GameMenuTabId.SESSION),
    QUICK_ACTIONS(GameMenuTabId.SESSION),
    AUTOMATION(GameMenuTabId.SESSION),
    GAME_PROFILE(GameMenuTabId.SESSION),
    CONTROLS_GENERAL(GameMenuTabId.CONTROLS),
    CONTROLS_TOUCH(GameMenuTabId.CONTROLS),
    CONTROLS_GAMEPAD(GameMenuTabId.CONTROLS),
    EMULATION_PERFORMANCE(GameMenuTabId.EMULATION),
    EMULATION_SPEED(GameMenuTabId.EMULATION),
    EMULATION_CHEATS(GameMenuTabId.CHEATS),
    SHADERS_LIBRARY(GameMenuTabId.SHADERS),
    DRIVERS_LIBRARY(GameMenuTabId.DRIVERS),
    GRAPHICS_DISPLAY(GameMenuTabId.GRAPHICS),
    GRAPHICS_RENDERING(GameMenuTabId.GRAPHICS),
    GRAPHICS_SCREEN(GameMenuTabId.GRAPHICS),
    FIXES_PATCHES(GameMenuTabId.FIXES),
    FIXES_HARDWARE(GameMenuTabId.FIXES),
    FIXES_UPSCALING(GameMenuTabId.FIXES),
    ACHIEVEMENTS_PROGRESS(GameMenuTabId.ACHIEVEMENTS)
}

val DefaultGameMenuTabOrder: List<GameMenuTabId> = GameMenuTabId.entries.toList()
val DefaultGameMenuSectionOrder: List<GameMenuSectionId> = GameMenuSectionId.entries.toList()

fun gameMenuSectionsForTab(
    tab: GameMenuTabId,
    order: List<GameMenuSectionId> = DefaultGameMenuSectionOrder
): List<GameMenuSectionId> = order.filter { it.tab == tab }

fun sanitizeGameMenuTabOrder(raw: String?): List<GameMenuTabId> {
    val stored = raw.orEmpty()
        .split(',')
        .mapNotNull { token ->
            GameMenuTabId.entries.firstOrNull { it.name == token.trim().uppercase() }
        }
        .distinct()
    return (stored + DefaultGameMenuTabOrder).distinct()
}

fun sanitizeHiddenGameMenuTabs(raw: String?): Set<GameMenuTabId> = raw.orEmpty()
    .split(',')
    .mapNotNull { token ->
        GameMenuTabId.entries.firstOrNull { it.name == token.trim().uppercase() }
    }
    .filterNot { it == GameMenuTabId.SESSION }
    .toSet()

fun sanitizeHiddenDrawerItems(raw: String?): Set<DrawerItemId> = raw.orEmpty()
    .split(',')
    .mapNotNull { token ->
        DrawerItemId.entries.firstOrNull { it.name == token.trim().uppercase() }
    }
    .filterNot(DrawerItemId::required)
    .toSet()

/** Every item once; one that the stored order does not know yet stands after the one it follows by default. */
fun sanitizeDrawerItemOrder(raw: String?): List<DrawerItemId> {
    val order = raw.orEmpty()
        .split(',')
        .mapNotNull { token -> DrawerItemId.entries.firstOrNull { it.name == token.trim().uppercase() } }
        .distinct()
        .toMutableList()
    DefaultDrawerItemOrder.forEachIndexed { index, item ->
        if (item !in order) order.add(if (index == 0) 0 else order.indexOf(DefaultDrawerItemOrder[index - 1]) + 1, item)
    }
    return order
}

fun sanitizeGameMenuSectionOrder(raw: String?): List<GameMenuSectionId> {
    val stored = raw.orEmpty()
        .split(',')
        .mapNotNull { token ->
            GameMenuSectionId.entries.firstOrNull { it.name == token.trim().uppercase() }
        }
        .distinct()
    return GameMenuTabId.entries.flatMap { tab ->
        val storedForTab = stored.filter { it.tab == tab }
        val defaultsForTab = DefaultGameMenuSectionOrder.filter { it.tab == tab }
        (storedForTab + defaultsForTab).distinct()
    }
}

fun sanitizeHiddenGameMenuSections(raw: String?): Set<GameMenuSectionId> = raw.orEmpty()
    .split(',')
    .mapNotNull { token ->
        GameMenuSectionId.entries.firstOrNull { it.name == token.trim().uppercase() }
    }
    .toSet()
