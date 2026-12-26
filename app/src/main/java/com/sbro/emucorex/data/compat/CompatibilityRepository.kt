// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data.compat

import android.content.Context
import org.json.JSONObject
import java.util.Locale

enum class CompatibilityStatus {
    UNKNOWN,
    NOTHING,
    INTRO,
    IN_GAME,
    PLAYABLE,
    PERFECT
}

data class CompatibilityEntry(
    val serial: String,
    val title: String? = null,
    val region: String? = null,
    val status: CompatibilityStatus = CompatibilityStatus.UNKNOWN,
    val matchedBy: String? = null
)

class CompatibilityRepository(private val context: Context) {

    fun findByIgdbId(igdbId: Long?): CompatibilityEntry? {
        val key = igdbId?.toString() ?: return null
        return loadIgdbIndex()[key]
    }

    fun findBest(serial: String?, title: String?): CompatibilityEntry? {
        return findBySerial(serial) ?: findByTitle(title)
    }

    fun findBySerial(serial: String?): CompatibilityEntry? {
        val normalizedSerial = serial
            ?.trim()
            ?.uppercase(Locale.ROOT)
            ?.takeIf { it.isNotBlank() }
            ?: return null
        return loadIndex()[normalizedSerial]
    }

    fun findByTitle(title: String?): CompatibilityEntry? {
        val normalizedTitle = normalizeTitle(title) ?: return null
        return loadTitleIndex()[normalizedTitle]
    }

    private fun loadIndex(): Map<String, CompatibilityEntry> {
        cachedIndex?.let { return it }
        synchronized(cacheLock) {
            cachedIndex?.let { return it }
            val parsed = applyOverlay(parseSerialIndex().ifEmpty { parseIndex() })
            cachedIndex = parsed
            return parsed
        }
    }

    private fun loadIgdbIndex(): Map<String, CompatibilityEntry> {
        cachedIgdbIndex?.let { return it }
        synchronized(cacheLock) {
            cachedIgdbIndex?.let { return it }
            val parsed = applyOverlay(parseIgdbIndex(), addMissingSerials = false)
            cachedIgdbIndex = parsed
            return parsed
        }
    }

    private fun loadTitleIndex(): Map<String, CompatibilityEntry> {
        cachedTitleIndex?.let { return it }
        synchronized(cacheLock) {
            cachedTitleIndex?.let { return it }
            val parsed = buildTitleIndex(loadIndex().values)
            cachedTitleIndex = parsed
            return parsed
        }
    }

    private fun parseIgdbIndex(): Map<String, CompatibilityEntry> {
        val json = loadPrecomputedJson() ?: return emptyMap()
        val igdbObject = json.optJSONObject("igdb") ?: return emptyMap()
        return buildMap {
            val keys = igdbObject.keys()
            while (keys.hasNext()) {
                val key = keys.next()
                parseJsonEntry(igdbObject.optJSONObject(key))?.let { put(key, it) }
            }
        }
    }

    private fun parseIndex(): Map<String, CompatibilityEntry> {
        val entries = linkedMapOf<String, CompatibilityEntry>()
        context.assets.open(GAME_INDEX_ASSET_PATH).bufferedReader().useLines { lines ->
            var currentSerial: String? = null
            var currentTitle: String? = null
            var currentRegion: String? = null
            var currentStatus = CompatibilityStatus.UNKNOWN

            fun flushCurrent() {
                val serial = currentSerial ?: return
                entries[serial] = CompatibilityEntry(
                    serial = serial,
                    title = currentTitle,
                    region = currentRegion,
                    status = currentStatus
                )
            }

            lines.forEach { rawLine ->
                val line = rawLine.trimEnd()
                if (line.isBlank() || line.trimStart().startsWith("#")) {
                    return@forEach
                }

                val isTopLevel = rawLine.isNotEmpty() && !rawLine.first().isWhitespace()
                if (isTopLevel && line.endsWith(":")) {
                    flushCurrent()
                    currentSerial = line.removeSuffix(":").trim().uppercase(Locale.ROOT)
                    currentTitle = null
                    currentRegion = null
                    currentStatus = CompatibilityStatus.UNKNOWN
                    return@forEach
                }

                if (currentSerial == null) {
                    return@forEach
                }

                val trimmed = line.trim()
                when {
                    trimmed.startsWith("name-en:") -> {
                        currentTitle = parseYamlValue(trimmed.substringAfter(':'))
                    }
                    trimmed.startsWith("name:") && currentTitle == null -> {
                        currentTitle = parseYamlValue(trimmed.substringAfter(':'))
                    }
                    trimmed.startsWith("region:") -> {
                        currentRegion = parseYamlValue(trimmed.substringAfter(':'))
                    }
                    trimmed.startsWith("compat:") -> {
                        currentStatus = trimmed.substringAfter(':')
                            .trim()
                            .toIntOrNull()
                            .toStatus()
                    }
                }
            }

            flushCurrent()
        }
        return entries
    }

    private fun applyOverlay(
        base: Map<String, CompatibilityEntry>,
        addMissingSerials: Boolean = true
    ): Map<String, CompatibilityEntry> {
        val overlays = GameIndexOverlay.load(context)
        val effective = base.mapValuesTo(linkedMapOf()) { (_, existing) ->
            val overlay = overlays[existing.serial] ?: return@mapValuesTo existing
            val title = overlay.scalars["name-en"] ?: overlay.scalars["name"] ?: existing.title
            val region = overlay.scalars["region"] ?: existing.region
            val status = overlay.scalars["compat"]?.toStatus() ?: existing.status
            CompatibilityEntry(
                serial = overlay.serial,
                title = title,
                region = region,
                status = status,
                matchedBy = existing.matchedBy
            )
        }
        if (addMissingSerials) {
            overlays.values.forEach { overlay ->
                val hasCompatibilityMetadata = overlay.scalars.keys.any {
                    it == "name" || it == "name-en" || it == "region" || it == "compat"
                }
                if (overlay.serial !in effective && hasCompatibilityMetadata) {
                    effective[overlay.serial] = CompatibilityEntry(
                        serial = overlay.serial,
                        title = overlay.scalars["name-en"] ?: overlay.scalars["name"],
                        region = overlay.scalars["region"],
                        status = overlay.scalars["compat"]?.toStatus() ?: CompatibilityStatus.UNKNOWN
                    )
                }
            }
        }
        return effective
    }

    private fun parseSerialIndex(): Map<String, CompatibilityEntry> {
        val json = loadPrecomputedJson() ?: return emptyMap()
        val serialObject = json.optJSONObject("serial") ?: return emptyMap()
        return buildMap {
            val keys = serialObject.keys()
            while (keys.hasNext()) {
                val key = keys.next()
                parseJsonEntry(serialObject.optJSONObject(key))?.let { put(key.uppercase(Locale.ROOT), it) }
            }
        }
    }

    private fun loadPrecomputedJson(): JSONObject? {
        cachedJson?.let { return it }
        synchronized(cacheLock) {
            cachedJson?.let { return it }
            val loaded = runCatching {
                val text = context.assets.open(PRECOMPUTED_INDEX_ASSET_PATH)
                    .bufferedReader()
                    .use { it.readText() }
                JSONObject(text)
            }.getOrNull()
            cachedJson = loaded
            return loaded
        }
    }

    private fun parseJsonEntry(json: JSONObject?): CompatibilityEntry? {
        json ?: return null
        val serial = json.optString("serial").takeIf { it.isNotBlank() } ?: return null
        return CompatibilityEntry(
            serial = serial,
            title = json.optString("title").takeIf { it.isNotBlank() },
            region = json.optString("region").takeIf { it.isNotBlank() },
            status = json.optString("status").toStatus(),
            matchedBy = json.optString("matched_by").takeIf { it.isNotBlank() }
        )
    }

    private fun buildTitleIndex(entries: Collection<CompatibilityEntry>): Map<String, CompatibilityEntry> {
        val out = linkedMapOf<String, CompatibilityEntry>()
        entries.forEach { entry ->
            val normalizedTitle = normalizeTitle(entry.title) ?: return@forEach
            val existing = out[normalizedTitle]
            if (existing == null || entry.status.ordinal > existing.status.ordinal) {
                out[normalizedTitle] = entry
            }
        }
        return out
    }

    private fun parseYamlValue(rawValue: String): String {
        val value = rawValue.trim()
        return value.removeSurrounding("\"").removeSurrounding("'")
    }

    private fun normalizeTitle(value: String?): String? {
        return value
            ?.trim()
            ?.lowercase(Locale.ROOT)
            ?.replace(Regex("""[^\p{L}\p{N}]+"""), " ")
            ?.replace(Regex("""\s+"""), " ")
            ?.trim()
            ?.takeIf { it.isNotBlank() }
    }

    private fun Int?.toStatus(): CompatibilityStatus {
        return when (this) {
            1 -> CompatibilityStatus.NOTHING
            2 -> CompatibilityStatus.INTRO
            3 -> CompatibilityStatus.IN_GAME
            4 -> CompatibilityStatus.PLAYABLE
            5 -> CompatibilityStatus.PERFECT
            else -> CompatibilityStatus.UNKNOWN
        }
    }

    private fun String?.toStatus(): CompatibilityStatus {
        this?.toIntOrNull()?.let { return it.toStatus() }
        return when (this?.uppercase(Locale.ROOT)) {
            "NOTHING" -> CompatibilityStatus.NOTHING
            "INTRO" -> CompatibilityStatus.INTRO
            "IN_GAME" -> CompatibilityStatus.IN_GAME
            "PLAYABLE" -> CompatibilityStatus.PLAYABLE
            "PERFECT" -> CompatibilityStatus.PERFECT
            else -> CompatibilityStatus.UNKNOWN
        }
    }

    private companion object {
        private const val GAME_INDEX_ASSET_PATH = "resources/GameIndex.yaml"
        private const val PRECOMPUTED_INDEX_ASSET_PATH = "catalog/compat_index.json"
        private val cacheLock = Any()

        @Volatile
        private var cachedIndex: Map<String, CompatibilityEntry>? = null

        @Volatile
        private var cachedTitleIndex: Map<String, CompatibilityEntry>? = null

        @Volatile
        private var cachedIgdbIndex: Map<String, CompatibilityEntry>? = null

        @Volatile
        private var cachedJson: JSONObject? = null
    }
}
