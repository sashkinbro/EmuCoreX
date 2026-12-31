// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import com.sbro.emucorex.core.EmulatorStorage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.UUID

/**
 * A touch layout as a portable document: the standard overlay plus the custom button library.
 *
 * The JSON is the `controls.json` shape of a layout-only Store `.ecxcontrols` package
 * (`{formatVersion, id, version, name, layout: {overlay, custom}}`), so a layout exported here can be
 * shipped in the Hub unchanged and a Store package's controls.json can be imported as a file.
 */
data class TouchLayoutDocument(
    val name: String,
    val controlLayouts: Map<String, OverlayControlLayout>,
    val customControls: CustomTouchControlLibrary
) {
    fun encode(): String = JSONObject().apply {
        put("formatVersion", FORMAT_VERSION)
        put("id", "user-layout")
        put("version", 1)
        put("name", name.take(MAX_NAME_LENGTH))
        put("layout", JSONObject().apply {
            AppPreferences.encodeControlLayouts(controlLayouts)?.let { put("overlay", JSONObject(it)) }
            val custom = customControls.sanitized()
            if (custom.controls.isNotEmpty()) put("custom", JSONObject(custom.encode()))
        })
    }.toString(2)

    companion object {
        const val FORMAT_VERSION = 1
        const val MAX_NAME_LENGTH = 40
        /** Files above this are not layouts; refuse them before parsing. */
        const val MAX_DOCUMENT_BYTES = 512 * 1024

        /** Null when [raw] holds neither an overlay layout nor custom buttons. */
        fun decodeOrNull(raw: String?, fallbackName: String = ""): TouchLayoutDocument? {
            if (raw.isNullOrBlank() || raw.length > MAX_DOCUMENT_BYTES) return null
            return runCatching {
                val json = JSONObject(raw)
                val layout = json.optJSONObject("layout") ?: return null
                val overlay = layout.optJSONObject("overlay")
                    ?.let { AppPreferences.decodeControlLayouts(it.toString()) }
                    .orEmpty()
                val custom = layout.optJSONObject("custom")
                    ?.let { CustomTouchControlLibrary.decodeOrNull(it.toString()) }
                    ?.sanitized()
                    ?: CustomTouchControlLibrary.Empty
                if (overlay.isEmpty() && custom.controls.isEmpty()) return null
                TouchLayoutDocument(
                    name = json.optString("name").trim().ifEmpty { fallbackName }.take(MAX_NAME_LENGTH),
                    controlLayouts = overlay,
                    customControls = custom
                )
            }.getOrNull()
        }
    }
}

data class TouchLayoutPreset(
    val id: String,
    val createdAtMillis: Long,
    val document: TouchLayoutDocument
)

/** The user's saved touch layouts ("slots"), kept in one small JSON file next to the per-game settings. */
class TouchLayoutPresetRepository(context: Context) {
    private val file = File(EmulatorStorage.appStateDir(context), "touch-layout-presets.json")

    suspend fun list(): List<TouchLayoutPreset> = lock.withLock { withContext(Dispatchers.IO) { read() } }

    suspend fun add(document: TouchLayoutDocument): List<TouchLayoutPreset> = lock.withLock {
        withContext(Dispatchers.IO) {
            val preset = TouchLayoutPreset(UUID.randomUUID().toString(), System.currentTimeMillis(), document)
            val updated = (listOf(preset) + read()).take(MAX_PRESETS)
            write(updated)
            updated
        }
    }

    suspend fun remove(id: String): List<TouchLayoutPreset> = lock.withLock {
        withContext(Dispatchers.IO) {
            val updated = read().filterNot { it.id == id }
            write(updated)
            updated
        }
    }

    suspend fun exportJson(): JSONArray = encode(list())

    /** Puts back saved layouts from a copy. Those saved since then stay, after them. */
    suspend fun importJson(array: JSONArray) = lock.withLock {
        withContext(Dispatchers.IO) {
            val incoming = decode(array)
            val ids = incoming.mapTo(HashSet()) { it.id }
            write((incoming + read().filterNot { it.id in ids }).take(MAX_PRESETS))
        }
    }

    private fun read(): List<TouchLayoutPreset> {
        if (!file.isFile) return emptyList()
        return runCatching { decode(JSONArray(file.readText())) }.getOrDefault(emptyList())
    }

    private fun decode(array: JSONArray): List<TouchLayoutPreset> =
        (0 until array.length()).mapNotNull { index ->
            val item = array.optJSONObject(index) ?: return@mapNotNull null
            val document = TouchLayoutDocument.decodeOrNull(item.optJSONObject("document")?.toString())
                ?: return@mapNotNull null
            TouchLayoutPreset(
                id = item.optString("id").ifBlank { UUID.randomUUID().toString() },
                createdAtMillis = item.optLong("createdAt"),
                document = document
            )
        }

    private fun encode(presets: List<TouchLayoutPreset>): JSONArray = JSONArray().also { array ->
        presets.forEach { preset ->
            array.put(JSONObject().apply {
                put("id", preset.id)
                put("createdAt", preset.createdAtMillis)
                put("document", JSONObject(preset.document.encode()))
            })
        }
    }

    private fun write(presets: List<TouchLayoutPreset>) {
        val array = encode(presets)
        file.replaceAtomically { it.write(array.toString().toByteArray(Charsets.UTF_8)) }
    }

    companion object {
        const val MAX_PRESETS = 20
        private val lock = Mutex()
    }
}
