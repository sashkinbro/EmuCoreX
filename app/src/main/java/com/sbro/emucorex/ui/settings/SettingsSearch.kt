// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import android.content.Context
import android.content.res.Configuration
import android.content.res.Resources
import androidx.annotation.StringRes
import com.sbro.emucorex.R
import java.text.Normalizer
import java.util.Locale

/*
 * The settings search. It reads the tabs themselves (SettingsTabs.kt and friends): a row says
 * there what it can be found by, so an option cannot be on screen and missing from the search.
 * SettingsSearchTest checks that every row with a name says so.
 */

/** What a row is found by: its name, and the other words on it (options, description, help). */
internal class SearchTerms(@param:StringRes val title: Int, val words: IntArray)

internal fun searchAs(@StringRes title: Int, @StringRes vararg words: Int) = SearchTerms(title, words)

/** How the key of a section's title ends. */
internal const val SECTION_TITLE_KEY = ":title"

/** One list item of a tab, in order, as [outlineSettings] reads it. */
internal class SettingsOutlineItem(
    val key: String,
    /** The section's title, or 0 for an item outside a section. */
    @param:StringRes val section: Int,
    /** False for a row its tab leaves out now (an option of a mode that is off). */
    val shown: Boolean,
    /** The key of the item that turns this one on, if one does. */
    val shownBy: String?,
    val terms: List<SearchTerms>
) {
    val isSectionTitle: Boolean get() = key.endsWith(SECTION_TITLE_KEY)
}

/** Everything [tab] can hold, in list order, without composing any of it. */
internal fun outlineSettings(env: SettingsTabEnv, tab: SettingsTab): List<SettingsOutlineItem> =
    SettingsListBuilder.outline(env) { tab(tab) }

/**
 * Where to scroll the list for the item [key]: the item's place among those shown now, and its
 * key. A row that is off gives the row that turns it on.
 */
internal fun settingsJumpTarget(outline: List<SettingsOutlineItem>, key: String): IndexedValue<String>? {
    var target = outline.find { it.key == key }
    while (target != null && !target.shown) target = target.shownBy?.let { by -> outline.find { it.key == by } }
    if (target == null) return null
    return IndexedValue(outline.takeWhile { it !== target }.count { it.shown }, target.key)
}

/** Something the search can open. [key] is null for a whole tab. */
internal class SettingsSearchEntry(
    /** Unique in the index. */
    val id: Int,
    val tab: SettingsTab,
    val key: String?,
    val title: String,
    /** "Tab › Section". */
    val path: String,
    private val englishTitle: String,
    words: List<String>,
    /** The same in every language and version, to be remembered by. */
    val ref: String = ""
) {
    private val foldedTitle = foldSearchText(title)
    private val foldedEnglishTitle = foldSearchText(englishTitle)
    private val foldedPath = foldSearchText(path)
    private val words = words.map { it to foldSearchText(it) }
    private val squeezedTitles = listOf(foldedTitle, foldedEnglishTitle).map { it.replace(" ", "") }

    /** How this entry answers [query], or null if it does not. */
    fun match(query: SettingsSearchQuery): SettingsSearchHit? {
        var score = if (foldedTitle == query.folded) -4 else if (foldedTitle.startsWith(query.folded)) -2 else 0
        var snippet: String? = null
        val marks = ArrayList<IntRange>()
        for (token in query.tokens) {
            val inTitle = foldedTitle.findToken(token)
            if (inTitle >= 0) {
                marks += inTitle until inTitle + token.length
                score += if (foldedTitle.isWordStart(inTitle)) 0 else 2
                continue
            }
            if (foldedEnglishTitle.findToken(token) >= 0) {
                score += 3
                if (snippet == null) snippet = englishTitle
                continue
            }
            if (foldedPath.findToken(token) >= 0) {
                score += 5
                continue
            }
            // Long texts are help: a couple of letters would match nearly all of them.
            val word = words.firstOrNull { (text, folded) ->
                (text.length <= SHORT_TEXT || token.length >= HELP_TOKEN) && folded.findToken(token) >= 0
            }
            if (word != null) {
                score += if (word.first.length <= SHORT_TEXT) 7 else 10
                if (snippet == null) snippet = excerpt(word.first, word.second.findToken(token), token.length)
                continue
            }
            // "fast mem" for "Fastmem", "vsync" for "V-Sync".
            if (query.squeezed.length < HELP_TOKEN || squeezedTitles.none { query.squeezed in it }) return null
            return SettingsSearchHit(this, 4, emptyList(), null)
        }
        return SettingsSearchHit(this, score, marks, snippet)
    }

    /** The same with one typing mistake allowed in each word of the title. */
    fun matchLoosely(query: SettingsSearchQuery): SettingsSearchHit? {
        val titleWords = (foldedTitle.split(' ') + foldedEnglishTitle.split(' ')).distinct()
        val close = query.tokens.all { token ->
            titleWords.any { word -> if (token.length < LOOSE_TOKEN) word.startsWith(token) else isOneMistakeFrom(token, word) }
        }
        return if (close) SettingsSearchHit(this, 0, emptyList(), null) else null
    }

    private fun String.findToken(token: String): Int {
        val word = if (startsWith(token)) 0 else indexOf(" $token").let { if (it >= 0) it + 1 else -1 }
        return if (word >= 0) word else indexOf(token)
    }

    private fun String.isWordStart(index: Int) = index == 0 || this[index - 1] == ' '

    private fun excerpt(text: String, at: Int, length: Int): String {
        val flat = text.replace('\n', ' ')
        if (flat.length <= SHORT_TEXT) return flat
        var from = (at - EXCERPT_BEFORE).coerceAtLeast(0)
        var to = (at + length + EXCERPT_AFTER).coerceAtMost(flat.length)
        if (from > 0) from = flat.indexOf(' ', from).let { if (it in 0..at) it + 1 else from }
        if (to < flat.length) to = flat.lastIndexOf(' ', to).let { if (it > at + length) it else to }
        return (if (from > 0) "…" else "") + flat.substring(from, to).trim() + (if (to < flat.length) "…" else "")
    }

    private companion object {
        const val SHORT_TEXT = 48
        const val HELP_TOKEN = 3
        const val LOOSE_TOKEN = 4
        const val EXCERPT_BEFORE = 24
        const val EXCERPT_AFTER = 48
    }
}

/** What was typed, folded and split once for all entries. */
internal class SettingsSearchQuery(text: String) {
    val folded = foldSearchText(text).trim().replace(Regex(" +"), " ")
    val tokens = folded.split(' ').filter { it.isNotEmpty() }
    val squeezed = folded.replace(" ", "")
}

internal class SettingsSearchHit(
    val entry: SettingsSearchEntry,
    /** Lower is better. */
    val score: Int,
    /** The parts of the title that matched. */
    val marks: List<IntRange>,
    /** What matched when it is not in the title: an option of the row, or a piece of its help. */
    val snippet: String?
)

internal class SettingsSearchIndex(val entries: List<SettingsSearchEntry>) {
    fun find(text: String): List<SettingsSearchHit> {
        val query = SettingsSearchQuery(text)
        if (query.tokens.isEmpty()) return emptyList()
        // sortedBy is stable: equal hits keep the order of the tabs.
        return entries.mapNotNull { it.match(query) }.sortedBy { it.score }
            .ifEmpty { entries.mapNotNull { it.matchLoosely(query) } }
    }

    companion object {
        /** Reads [tabs] in the app's language and in English, which most guides use. */
        fun build(context: Context, env: SettingsTabEnv, tabs: List<SettingsTab>): SettingsSearchIndex {
            val local = context.resources
            val english = context.createConfigurationContext(
                Configuration(local.configuration).apply { setLocale(Locale.ENGLISH) }
            ).resources
            val entries = ArrayList<SettingsSearchEntry>()
            for (tab in tabs) {
                val tabName = local.getString(tab.labelRes)
                entries += SettingsSearchEntry(
                    id = entries.size,
                    tab = tab,
                    key = null,
                    title = tabName,
                    path = local.getString(R.string.settings_title),
                    englishTitle = english.getString(tab.labelRes),
                    words = emptyList(),
                    ref = tab.name
                )
                val outline = outlineSettings(env, tab)
                for (item in outline) {
                    val section = if (item.section == 0) "" else local.getString(item.section)
                    val path = if (section.isEmpty() || section == tabName) tabName else "$tabName › $section"
                    item.terms.forEachIndexed { index, terms ->
                        // A section named like the tab or like an option in it would only repeat it.
                        if (item.isSectionTitle && (section == tabName ||
                                outline.any { it !== item && it.terms.any { other -> other.title == terms.title } })
                        ) return@forEachIndexed
                        entries += SettingsSearchEntry(
                            id = entries.size,
                            tab = tab,
                            key = item.key,
                            title = local.getString(terms.title),
                            path = path,
                            englishTitle = english.getString(terms.title),
                            words = terms.words.flatMap { word -> words(word, local, english) },
                            ref = "${tab.name}/${item.key}/$index"
                        )
                    }
                }
            }
            return SettingsSearchIndex(entries)
        }

        private fun words(@StringRes word: Int, local: Resources, english: Resources): List<String> =
            listOf(local.getString(word), english.getString(word)).distinct()
    }
}

/**
 * [text] for comparing: lower case, no accents, anything but letters and digits as a space. One
 * character stays one character, so a place in the result is the same place in [text].
 */
internal fun foldSearchText(text: String): String = buildString(text.length) {
    for (c in text) {
        append(
            when {
                c in 'a'..'z' || c in '0'..'9' -> c
                c in 'A'..'Z' -> c + ('a' - 'A')
                c.code < 128 -> ' '
                c == 'ґ' || c == 'Ґ' -> 'г'
                c == 'ı' -> 'i'
                c.isLetterOrDigit() -> Normalizer.normalize(c.lowercaseChar().toString(), Normalizer.Form.NFD)[0]
                // Vowel signs belong to their word (Hindi, Arabic, Persian).
                Character.getType(c).let {
                    it == Character.NON_SPACING_MARK.toInt() || it == Character.COMBINING_SPACING_MARK.toInt()
                } -> c
                else -> ' '
            }
        )
    }
}

/** True if [typed] is the start of [word] with at most one letter wrong, missing, extra or swapped. */
internal fun isOneMistakeFrom(typed: String, word: String): Boolean {
    var i = 0
    while (i < typed.length && i < word.length && typed[i] == word[i]) i++
    if (i == typed.length) return true
    fun rest(t: Int, w: Int) = t <= typed.length && w <= word.length && word.startsWith(typed.substring(t), w)
    return rest(i + 1, i + 1) || rest(i + 1, i) || rest(i, i + 1) ||
        (i + 1 < typed.length && i + 1 < word.length && typed[i] == word[i + 1] && typed[i + 1] == word[i] && rest(i + 2, i + 2))
}
