// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import android.net.Uri
import android.util.Log
import com.sbro.emucorex.core.EmulatorStorage
import com.sbro.emucorex.core.BackupSessionGate
import com.sbro.emucorex.data.drive.DriveBackupArchive
import com.sbro.emucorex.data.gamedb.GameDbUserOverrides
import org.json.JSONObject
import java.io.File
import java.io.InputStream
import java.io.OutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream
import kotlinx.coroutines.flow.first

class SettingsBackupRepository(
    private val context: Context,
    private val preferences: AppPreferences,
    private val perGameSettingsRepository: PerGameSettingsRepository,
    private val cheatRepository: CheatRepository
) {
    private val homeBackgroundRepository = HomeBackgroundRepository(context)
    private val customFontRepository = CustomFontRepository(context)
    private val uiSoundRepository = UiSoundRepository(context)

    suspend fun backup(destination: Uri, includeSaveStates: Boolean = false): Boolean {
        return runCatching {
            val output = context.contentResolver.openOutputStream(destination) ?: return@runCatching false
            output.use {
                BackupSessionGate.whileStopped {
                    DriveBackupArchive(context).recoverPending()
                    writeBackup(it, includeSaveStates)
                }
            }
            true
        }.onFailure { error ->
            Log.e(TAG, "Unable to export settings backup", error)
        }.getOrDefault(false)
    }

    suspend fun restore(source: Uri): Boolean {
        return runCatching {
            val input = context.contentResolver.openInputStream(source) ?: return@runCatching false
            input.use {
                BackupSessionGate.whileStopped {
                    DriveBackupArchive(context).recoverPending()
                    restoreBackup(it)
                }
            }
            true
        }.onFailure { error ->
            Log.e(TAG, "Unable to restore settings backup", error)
        }.getOrDefault(false)
    }

    internal suspend fun writeBackup(output: OutputStream, includeSaveStates: Boolean = false) {
        ZipOutputStream(output).use { zip ->
            zip.writeJsonEntry("settings.json", preferences.exportJson())
            zip.writeJsonEntry("per-game-settings.json", perGameSettingsRepository.exportJson())
            zip.writeJsonEntry("gamedb-overrides.json", GameDbUserOverrides(context).exportJson())
            zip.writeJsonEntry("cheats.json", cheatRepository.exportJson())
            zip.writeJsonEntry(INPUT_REMAP_ENTRY, InputRemapRepository(context).exportJson())
            zip.writeFlatDirectory(
                "cheat-files",
                EmulatorStorage.importedCheatsDir(context),
                ::isCheatFile
            )
            zip.writeDirectory("memory-cards", memoryCardsDir())
            if (includeSaveStates) {
                zip.writeFlatDirectory("save-states", saveStatesDir(), ::isQuickSaveState)
            }
            val activeBackgroundType = preferences.homeBackgroundType.first()
            homeBackgroundRepository.existingFile(activeBackgroundType)?.let { file ->
                zip.writeFileEntry(
                    "customization/home-background.${activeBackgroundType.backupExtension}",
                    file
                )
            }
            customFontRepository.installedFile()?.let { file ->
                zip.writeFileEntry(CustomFontRepository.BACKUP_ENTRY, file)
            }
            UiSoundKind.entries.forEach { kind ->
                uiSoundRepository.installedFile(kind)?.let { file ->
                    zip.writeFileEntry(UiSoundRepository.backupEntry(kind), file)
                }
            }
        }
    }

    internal suspend fun restoreBackup(input: InputStream) {
        var restoredBackgroundType: HomeBackgroundType? = null
        var restoredCustomFont = false
        val restoredUiSounds = mutableSetOf<UiSoundKind>()
        ZipInputStream(input).use { zip ->
            generateSequence { zip.nextEntry }.forEach { entry ->
                when (entry.name) {
                    "settings.json" -> preferences.importJson(JSONObject(zip.readBytes().decodeToString()))
                    "per-game-settings.json" -> perGameSettingsRepository.importJson(JSONObject(zip.readBytes().decodeToString()))
                    "gamedb-overrides.json" -> GameDbUserOverrides(context).importJson(JSONObject(zip.readBytes().decodeToString()))
                    "cheats.json" -> cheatRepository.importJson(JSONObject(zip.readBytes().decodeToString()))
                    INPUT_REMAP_ENTRY -> InputRemapRepository(context).importJson(JSONObject(zip.readBytes().decodeToString()))
                    CustomFontRepository.BACKUP_ENTRY -> {
                        val _ = customFontRepository.restoreFromBackup(zip).getOrThrow()
                        restoredCustomFont = true
                    }
                    else -> {
                        val soundKind = UiSoundRepository.kindForBackupEntry(entry.name)
                        val backgroundType = entry.name.toBackgroundBackupType()
                        if (soundKind != null && !entry.isDirectory) {
                            // A bad sound entry must not abort the whole restore; reconcile below
                            // falls back to the default sound for that kind.
                            uiSoundRepository.restoreFromBackup(soundKind, zip)
                                .onSuccess { restoredUiSounds += soundKind }
                                .onFailure { Log.w(TAG, "Skipping invalid sound entry ${entry.name}", it) }
                        } else if (backgroundType != null && !entry.isDirectory) {
                            homeBackgroundRepository.restoreFromBackup(backgroundType, zip).getOrThrow()
                            restoredBackgroundType = backgroundType
                        } else if (entry.name.startsWith("memory-cards/") && !entry.isDirectory) {
                            val relative = entry.name.removePrefix("memory-cards/")
                            val root = memoryCardsDir().canonicalFile
                            val target = File(root, relative).canonicalFile
                            require(target.path.startsWith(root.path + File.separator)) {
                                "Invalid memory-card backup path"
                            }
                            target.parentFile?.mkdirs()
                            target.outputStream().use { output -> zip.copyTo(output) }
                        } else if (entry.name.startsWith("save-states/") && !entry.isDirectory) {
                            val relative = entry.name.removePrefix("save-states/")
                            require(relative == File(relative).name && isQuickSaveState(File(relative))) {
                                "Invalid save-state backup path"
                            }
                            val root = saveStatesDir().canonicalFile
                            val target = File(root, relative).canonicalFile
                            require(target.parentFile == root) {
                                "Invalid save-state backup path"
                            }
                            root.mkdirs()
                            target.outputStream().use { output -> zip.copyTo(output) }
                        } else if (entry.name.startsWith("cheat-files/") && !entry.isDirectory) {
                            val relative = entry.name.removePrefix("cheat-files/")
                            require(relative == File(relative).name && isCheatFile(File(relative))) {
                                "Invalid cheat backup path"
                            }
                            val root = EmulatorStorage.importedCheatsDir(context).canonicalFile
                            val target = File(root, relative).canonicalFile
                            require(target.parentFile == root) { "Invalid cheat backup path" }
                            root.mkdirs()
                            target.outputStream().use { output -> zip.copyTo(output) }
                        }
                    }
                }
                zip.closeEntry()
            }
        }

        // A restored settings.json may name a custom sound whose file is not in the archive.
        // Settings are imported before files, so reconcile: no file means the built-in default.
        val restoredSounds = preferences.uiSoundSettings.first()
        UiSoundKind.entries.forEach { kind ->
            if (restoredSounds[kind].usesCustom) {
                if (kind !in restoredUiSounds) {
                    uiSoundRepository.clear(kind)
                    preferences.clearUiSoundCustom(kind)
                }
            } else {
                // Stale local file from before the restore that the restored settings do not use.
                uiSoundRepository.clear(kind)
            }
        }

        restoredBackgroundType?.let { preferences.setHomeBackgroundType(it) }
        if (restoredCustomFont) {
            preferences.setCustomFontInstalled(
                preferences.customFontName.first() ?: CustomFontRepository.DEFAULT_DISPLAY_NAME
            )
        }
    }

    private fun memoryCardsDir(): File {
        return EmulatorStorage.memoryCardsDir(context, preferences.getEmulatorDataPathSync())
    }

    private fun saveStatesDir(): File {
        return EmulatorStorage.saveStatesDir(context, preferences.getEmulatorDataPathSync())
    }

    private companion object {
        const val TAG = "SettingsBackup"
    }
}

private val HomeBackgroundType.backupExtension: String
    get() = when (this) {
        HomeBackgroundType.IMAGE -> "image"
        HomeBackgroundType.GIF -> "gif"
        HomeBackgroundType.VIDEO -> "video"
        HomeBackgroundType.NONE,
        HomeBackgroundType.BUILT_IN -> error("Bundled background has no backup file")
    }

private fun String.toBackgroundBackupType(): HomeBackgroundType? = when (this) {
    "customization/home-background.image" -> HomeBackgroundType.IMAGE
    "customization/home-background.gif" -> HomeBackgroundType.GIF
    "customization/home-background.video" -> HomeBackgroundType.VIDEO
    else -> null
}

private fun ZipOutputStream.writeJsonEntry(name: String, json: JSONObject) {
    putNextEntry(ZipEntry(name))
    write(json.toString(2).toByteArray())
    closeEntry()
}

private fun isQuickSaveState(file: File): Boolean {
    return file.name.endsWith(".p2s", ignoreCase = true) &&
        !file.name.contains(".resume.", ignoreCase = true)
}

private fun isCheatFile(file: File): Boolean {
    return file.extension.equals("pnach", ignoreCase = true)
}

private fun ZipOutputStream.writeDirectory(
    prefix: String,
    directory: File,
    include: (File) -> Boolean = { true }
) {
    directory.listFiles().orEmpty().forEach { file ->
        if (file.isDirectory) {
            writeDirectory("$prefix/${file.name}", file, include)
        } else if (include(file)) {
            putNextEntry(ZipEntry("$prefix/${file.name}"))
            file.inputStream().use { it.copyTo(this) }
            closeEntry()
        }
    }
}

private fun ZipOutputStream.writeFlatDirectory(
    prefix: String,
    directory: File,
    include: (File) -> Boolean
) {
    directory.listFiles().orEmpty()
        .filter { it.isFile && include(it) }
        .forEach { file ->
            putNextEntry(ZipEntry("$prefix/${file.name}"))
            file.inputStream().use { it.copyTo(this) }
            closeEntry()
        }
}

private fun ZipOutputStream.writeFileEntry(name: String, file: File) {
    putNextEntry(ZipEntry(name))
    file.inputStream().use { it.copyTo(this) }
    closeEntry()
}

/** Button remapping (global and per game) and per-game stick feel; absent in older backups. */
private const val INPUT_REMAP_ENTRY = "input-remap.json"
