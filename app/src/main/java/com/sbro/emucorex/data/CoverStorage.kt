// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import android.content.Context
import android.util.Log
import java.io.File

/**
 * Downloaded artwork lives in app-private persistent storage, not [Context.getCacheDir]:
 * Android and OEM cleaners wipe the cache directory at will (low storage, cache quota,
 * "device care"), which made covers disappear offline and re-download on every reconnect.
 * Only the in-app "clear cover cache" action removes these files.
 */
internal object CoverStorage {
    private const val TAG = "CoverStorage"
    private const val COVERS_DIR = "game-covers"
    private const val REMOTE_IMAGES_DIR = "remote-image-cache"

    private val migrationLock = Any()
    @Volatile private var migratedRoot: String? = null

    fun coverRoot(context: Context): File = File(context.filesDir, COVERS_DIR).also { migrate(context) }

    fun remoteImageRoot(context: Context): File = File(context.filesDir, REMOTE_IMAGES_DIR).also { migrate(context) }

    fun embeddedAssetDirectory(context: Context): File = File(coverRoot(context), "embedded")

    /** Pre-migration locations; still recognised so stale library paths are remapped, not shown blank. */
    fun legacyRoots(context: Context): List<File> = listOf(
        File(context.cacheDir, COVERS_DIR),
        File(context.cacheDir, REMOTE_IMAGES_DIR)
    )

    private fun migrate(context: Context) {
        val filesRoot = context.filesDir.absolutePath
        if (migratedRoot == filesRoot) return
        synchronized(migrationLock) {
            if (migratedRoot == filesRoot) return
            moveDirectory(File(context.cacheDir, COVERS_DIR), File(context.filesDir, COVERS_DIR))
            moveDirectory(File(context.cacheDir, REMOTE_IMAGES_DIR), File(context.filesDir, REMOTE_IMAGES_DIR))
            migratedRoot = filesRoot
        }
    }

    private fun moveDirectory(source: File, target: File) {
        runCatching {
            if (!source.isDirectory) return
            if (source.canonicalFile == target.canonicalFile) return
            target.parentFile?.mkdirs()
            if (!target.exists() && source.renameTo(target)) {
                Log.i(TAG, "Moved ${source.name} to persistent storage")
                return
            }
            source.walkTopDown().filter(File::isFile).forEach { file ->
                val destination = File(target, file.relativeTo(source).path)
                if (!destination.exists()) {
                    destination.parentFile?.mkdirs()
                    if (!file.renameTo(destination)) file.copyTo(destination, overwrite = false)
                }
            }
            source.deleteRecursively()
        }.onFailure { Log.w(TAG, "Unable to migrate ${source.absolutePath}", it) }
    }
}
