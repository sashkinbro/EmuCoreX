// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.home

import com.sbro.emucorex.data.GameItem
import com.sbro.emucorex.data.LibraryPlatform
import com.sbro.emucorex.data.LibraryPlatformResolver
import java.text.Normalizer
import java.util.Locale

enum class HomeSortOption {
    TITLE_ASC,
    TITLE_DESC,
    RECENT_DESC,
    RECENT_ASC,
    SIZE_DESC,
    SIZE_ASC,
    PLATFORM;

    companion object {
        fun fromPreferenceValue(value: String?): HomeSortOption =
            entries.firstOrNull { it.name == value } ?: TITLE_ASC
    }
}

data class HomeLibrarySection(val platform: LibraryPlatform?, val games: List<GameItem>)

internal fun buildHomeLibrarySections(
    games: List<GameItem>,
    sortOption: HomeSortOption
): List<HomeLibrarySection> {
    if (games.isEmpty()) return emptyList()
    // Each title is normalized once up front: a comparator that normalizes on every comparison redid it
    // n·log n times on each keystroke of a search.
    val tokens = java.util.IdentityHashMap<GameItem, Array<String>>(games.size)
    games.forEach { tokens[it] = arrayOf(sortToken(it.title), sortToken(it.fileName)) }
    fun titleKey(game: GameItem) = tokens.getValue(game)[0]
    fun fileKey(game: GameItem) = tokens.getValue(game)[1]
    val titleOrder = compareBy<GameItem> { titleKey(it) }
        .thenBy { fileKey(it) }.thenBy { it.path }
    if (sortOption == HomeSortOption.PLATFORM) {
        val byPlatform = games.groupBy(LibraryPlatformResolver::resolve)
        return LibraryPlatform.entries.mapNotNull { platform ->
            byPlatform[platform]?.let { HomeLibrarySection(platform, it.sortedWith(titleOrder)) }
        }
    }
    val comparator = when (sortOption) {
        HomeSortOption.TITLE_ASC -> titleOrder
        HomeSortOption.TITLE_DESC -> compareByDescending<GameItem> { titleKey(it) }
            .thenByDescending { fileKey(it) }.thenBy { it.path }
        HomeSortOption.RECENT_DESC -> compareByDescending<GameItem> { it.lastModified }.then(titleOrder)
        HomeSortOption.RECENT_ASC -> compareBy<GameItem> { it.lastModified }.then(titleOrder)
        HomeSortOption.SIZE_DESC -> compareByDescending<GameItem> { it.fileSize }.then(titleOrder)
        HomeSortOption.SIZE_ASC -> compareBy<GameItem> { it.fileSize }.then(titleOrder)
        HomeSortOption.PLATFORM -> error("Platform sorting is handled above")
    }
    return listOf(HomeLibrarySection(null, games.sortedWith(comparator)))
}

private val COMBINING_MARKS = Regex("\\p{InCombiningDiacriticalMarks}+")

private fun sortToken(value: String): String = Normalizer.normalize(value, Normalizer.Form.NFD)
    .replace(COMBINING_MARKS, "")
    .lowercase(Locale.ROOT).trim()
