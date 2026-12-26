// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.tv

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.net.ConnectivityManager
import android.os.Build
import android.os.Environment
import android.os.storage.StorageManager
import java.io.File
import java.net.InetAddress

/** What is being chosen, so the browser can start in the right folder and tell the right files apart. */
enum class TvFilePurpose(val folder: String) {
    BIOS("bios"),
    GAMES("games"),
    OTHER("files")
}

/** A place the browser can open. [root] is as far up as it goes. */
data class TvFileSource(
    val root: File,
    /** The drive's name; null for the TV's own storage. */
    val drive: String?,
    /** The app's own folder there: always open to it, on every Android version. */
    val own: Boolean
)

/**
 * Where files can be on a TV. From Android 11 an app without a system picker sees only its own folder on
 * each drive; on Android 10 the storage permission still opens the whole drives.
 */
object TvFileSources {
    const val FOLDER = "tv"
    val PERMISSION: String = Manifest.permission.READ_EXTERNAL_STORAGE

    fun needsPermission(context: Context): Boolean = Build.VERSION.SDK_INT == Build.VERSION_CODES.Q &&
        context.checkSelfPermission(PERMISSION) != PackageManager.PERMISSION_GRANTED

    private fun opensWholeDrives(context: Context): Boolean = when {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.R -> Environment.isExternalStorageManager()
        else -> !needsPermission(context)
    }

    /** Reads the drives, so not for the main thread. */
    fun find(context: Context): List<TvFileSource> {
        val manager = context.getSystemService(StorageManager::class.java)
        val own = context.getExternalFilesDirs(null).filterNotNull().mapIndexed { index, files ->
            val volume = manager?.getStorageVolume(files)
            val drive = if (index == 0) null else volume?.getDescription(context) ?: files.path.split('/').getOrNull(2)
            TvFileSource(File(files, FOLDER), drive, own = true)
        }
        val whole = if (!opensWholeDrives(context)) emptyList() else own.mapNotNull { source ->
            val root = File(source.root.path.substringBefore("/Android/data/"))
            source.copy(root = root, own = false).takeIf { !root.listFiles().isNullOrEmpty() }
        }
        own.forEach { source ->
            TvFilePurpose.entries.forEach { val _ = runCatching { File(source.root, it.folder).mkdirs() } }
        }
        return whole.sortedBy { it.drive == null } + own.filter { it.root.isDirectory }
    }

    /** The TV's address in the home network (cable or Wi-Fi), null when it has none. */
    fun localAddress(context: Context): InetAddress? {
        val connectivity = context.getSystemService(ConnectivityManager::class.java) ?: return null
        val active = connectivity.activeNetwork?.let(connectivity::getLinkProperties)?.linkAddresses.orEmpty().map { it.address }
        return TvTransferServer.localAddress(active.asSequence())
    }
}
