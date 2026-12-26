// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import android.content.Context
import android.net.Uri
import android.os.Environment
import android.os.ParcelFileDescriptor
import android.provider.OpenableColumns
import android.provider.DocumentsContract
import android.util.Log
import androidx.documentfile.provider.DocumentFile
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.RandomAccessFile
import androidx.core.net.toUri

object DocumentPathResolver {
    private const val TAG = "DocumentPathResolver"
    private const val BIOS_SOURCE_MARKER = ".source-uri"

    data class PreparedBiosSelection(
        val directoryPath: String,
        val fileName: String?
    )

    private val biosImageExtensions = setOf("bin", "rom", "7d", "8g")
    private val biosArtifactExtensions = setOf("mec", "nvm", "elf")
    private val biosNameHints = listOf("scph", "ps2", "bios", "rom", "r27v1602f")
    private const val MAX_IMPORTED_BIOS_BYTES = 8L * 1024L * 1024L
    private const val MAX_IMPORTED_ELF_BYTES = 256L * 1024L * 1024L

    // BIOS archives are downloaded tmp copies; a real BIOS archive is a few megabytes.
    private const val MAX_ARCHIVE_IMPORT_BYTES = 64L * 1024L * 1024L
    private const val MAX_ARCHIVES_PER_SELECTION = 4
    private const val STALE_ARCHIVE_MILLIS = 10 * 60 * 1000L

    fun resolveFilePath(context: Context, rawPath: String): String? {
        if (!rawPath.startsWith("content://")) return rawPath

        val uri = rawPath.toUri()
        val directPath = resolveExternalStoragePath(uri)
        if (directPath != null) return directPath

        val fileName = DocumentFile.fromSingleUri(context, uri)?.name ?: return null
        return findFileInPersistedTree(context, uri, fileName)
    }

    fun resolveDirectoryPath(rawPath: String): String? {
        if (!rawPath.startsWith("content://")) return rawPath
        return resolveExternalStoragePath(rawPath.toUri())
    }

    fun findAccessibleTreeUriForRawPath(context: Context, rawPath: String): Uri? {
        if (rawPath.startsWith("content://")) return rawPath.toUri()

        val normalizedRawPath = File(rawPath).absolutePath.removeSuffix("/")
        val persistedTrees = context.contentResolver.persistedUriPermissions
            .mapNotNull { permission ->
                val treeUri = permission.uri
                val treePath = resolveExternalStoragePath(treeUri)?.removeSuffix("/") ?: return@mapNotNull null
                treeUri to treePath
            }
            .sortedByDescending { (_, treePath) -> treePath.length }

        for ((treeUri, treePath) in persistedTrees) {
            if (normalizedRawPath != treePath && !normalizedRawPath.startsWith("$treePath/")) {
                continue
            }

            if (normalizedRawPath == treePath) {
                return treeUri
            }

            if (!DocumentsContract.isTreeUri(treeUri)) continue
            val root = runCatching { DocumentFile.fromTreeUri(context, treeUri) }.getOrNull() ?: continue
            val relativeSegments = normalizedRawPath
                .removePrefix(treePath)
                .trim('/')
                .split('/')
                .filter { it.isNotBlank() }

            var current = root
            var failed = false
            for (segment in relativeSegments) {
                current = current.findFile(segment) ?: run {
                    failed = true
                    break
                }
            }
            if (!failed) {
                return current.uri
            }
        }

        return null
    }

    fun isScopedStorageExternalPath(rawPath: String): Boolean {
        if (rawPath.startsWith("content://")) return false
        val normalized = File(rawPath).absolutePath
        val primaryExternal = Environment.getExternalStorageDirectory().absolutePath
        return normalized.startsWith(primaryExternal)
    }

    fun prepareBiosDirectory(context: Context, rawPath: String?): String? {
        return prepareBiosSelection(context, rawPath)?.directoryPath
    }

    /**
     * Resolves the BIOS folder and the image to boot. [preferredFileName] is the user's pick among several
     * images in that folder; it wins when it still names a valid image there, otherwise the automatic
     * choice of [findPreferredBiosFileName] stands.
     */
    fun prepareBiosSelection(context: Context, rawPath: String?, preferredFileName: String?): PreparedBiosSelection? {
        val selection = prepareBiosSelection(context, rawPath) ?: return null
        val preferred = preferredFileName?.takeIf { it.isNotBlank() && it != selection.fileName } ?: return selection
        val file = File(selection.directoryPath, preferred)
        return if (file.parentFile?.absolutePath == File(selection.directoryPath).absolutePath && isValidPreparedBiosFile(file)) {
            selection.copy(fileName = preferred)
        } else {
            selection
        }
    }

    /**
     * Every bootable BIOS image directly in [directoryPath]. Only top-level files can be picked: the core
     * loads the chosen name from this folder (imported folders are flattened into it already).
     */
    fun listBiosImages(directoryPath: String?): List<File> {
        if (directoryPath.isNullOrBlank()) return emptyList()
        val dir = File(directoryPath)
        if (!dir.isDirectory) return emptyList()
        return dir.walkTopDown()
            .maxDepth(1)
            .filter(::isValidPreparedBiosFile)
            .sortedBy { it.name.lowercase() }
            .toList()
    }

    fun prepareBiosSelection(context: Context, rawPath: String?): PreparedBiosSelection? {
        if (rawPath.isNullOrBlank()) return null
        if (!rawPath.startsWith("content://")) {
            val file = File(rawPath)
            return when {
                file.isFile && BiosValidator.hasUsableBiosFiles(context, rawPath) -> PreparedBiosSelection(
                    directoryPath = file.parentFile?.absolutePath ?: file.absoluteFile.parent.orEmpty(),
                    fileName = file.name
                )
                file.isDirectory -> PreparedBiosSelection(
                    directoryPath = file.absolutePath,
                    fileName = findPreferredBiosFileName(file.absolutePath)
                )
                else -> null
            }
        }

        val uri = rawPath.toUri()
        val targetDir = File(context.getExternalFilesDir(null) ?: context.filesDir, "imported-bios")

        val existing = preparedBiosForSource(targetDir, rawPath)
        if (existing != null) return existing

        if (!targetDir.exists() && !targetDir.mkdirs()) return null
        val stagingDir = File(targetDir.parentFile ?: context.filesDir, "imported-bios-staging")

        val imported = runCatching {
            prepareFlatStagingDirectory(stagingDir)
            if (DocumentsContract.isTreeUri(uri)) {
                val root = DocumentFile.fromTreeUri(context, uri) ?: return@runCatching null
                val archiveUris = mutableListOf<Uri>()
                copyBiosFilesRecursive(context, root, stagingDir, ImportBudget(), archiveUris)
                // A folder that only holds an archive is a supported source as well; unpack it
                // instead of failing the selection outright.
                if (findPreferredBiosFileName(stagingDir.absolutePath) == null) {
                    extractFirstUsableArchive(context, archiveUris, stagingDir)
                }
                val preferred = findPreferredBiosFileName(stagingDir.absolutePath)
                    ?: return@runCatching null
                writeBiosSourceMarker(stagingDir, rawPath)
                if (!replaceImportedBiosDirectory(targetDir, stagingDir)) return@runCatching null
                PreparedBiosSelection(targetDir.absolutePath, preferred)
            } else {
                val single = DocumentFile.fromSingleUri(context, uri) ?: return@runCatching null
                val displayName = runCatching { single.name }.getOrNull().orEmpty().ifBlank {
                    getDisplayName(context, rawPath)
                }
                val importedFileName = if (BiosArchiveExtractor.isArchiveName(displayName)) {
                    importBiosArchive(context, single.uri, displayName, stagingDir)
                } else {
                    copySingleBiosFile(context, single, displayName, stagingDir)?.let { File(it).name }
                }
                val preferred = importedFileName ?: return@runCatching null
                writeBiosSourceMarker(stagingDir, rawPath)
                if (!replaceImportedBiosDirectory(targetDir, stagingDir)) return@runCatching null
                PreparedBiosSelection(targetDir.absolutePath, preferred)
            }
        }.onFailure { error ->
            Log.w(TAG, "Unable to prepare BIOS selection: $uri", error)
        }.getOrNull()

        return imported ?: preparedBiosForSource(targetDir, rawPath)
    }

    fun hasPreparedBiosForSource(context: Context, rawPath: String?): Boolean {
        if (rawPath.isNullOrBlank()) return false
        val targetDir = File(context.getExternalFilesDir(null) ?: context.filesDir, "imported-bios")
        return preparedBiosForSource(targetDir, rawPath) != null
    }

    fun findPreferredBiosFileName(directoryPath: String?): String? {
        if (directoryPath.isNullOrBlank()) return null
        val dir = File(directoryPath)
        if (!dir.isDirectory) return null

        return dir.walkTopDown()
            .maxDepth(2)
            .filter(::isValidPreparedBiosFile)
            .sortedWith(
                compareBy<File> {
                    when (it.name.lowercase()) {
                        "r27v1602f.7d" -> 1
                        "r27v1602f.8g" -> 2
                        else -> 0
                    }
                }.thenBy { it.name.lowercase() }
            )
            .firstOrNull()
            ?.name
    }

    fun getDisplayName(context: Context, rawPath: String): String {
        if (!rawPath.startsWith("content://")) return normalizeDisplayName(rawPath)

        val uri = rawPath.toUri()
        val fromResolver = runCatching {
            context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
                ?.use { cursor ->
                    if (cursor.moveToFirst()) {
                        cursor.getString(0)
                    } else {
                        null
                    }
                }
        }.getOrNull()
        if (!fromResolver.isNullOrBlank()) return normalizeDisplayName(fromResolver, uri)

        val fromSingle = runCatching { DocumentFile.fromSingleUri(context, uri)?.name }.getOrNull()
        if (!fromSingle.isNullOrBlank()) return normalizeDisplayName(fromSingle, uri)

        val fromTree = runCatching {
            if (DocumentsContract.isTreeUri(uri)) DocumentFile.fromTreeUri(context, uri)?.name else null
        }.getOrNull()
        if (!fromTree.isNullOrBlank()) return normalizeDisplayName(fromTree, uri)

        return normalizeDisplayName(rawPath, uri)
    }

    /**
     * Produces a useful label from a persisted path without querying a DocumentsProvider.
     * Safe for Compose and other main-thread UI code where a provider query can block Binder.
     */
    fun getFallbackDisplayName(rawPath: String): String {
        if (!rawPath.startsWith("content://")) return normalizeDisplayName(rawPath)
        return normalizeDisplayName(rawPath, rawPath.toUri())
    }

    fun prepareElfLaunchPath(context: Context, rawPath: String): String? {
        if (rawPath.isBlank()) return null
        if (!rawPath.startsWith("content://")) return File(rawPath).takeIf(::isReadableLocalFile)?.absolutePath ?: rawPath

        val uri = rawPath.toUri()
        val single = DocumentFile.fromSingleUri(context, uri)
        val displayName = single?.name ?: getDisplayName(context, rawPath)
        if (!displayName.substringAfterLast('.', "").equals("elf", ignoreCase = true)) {
            return rawPath
        }

        val directPath = resolveFilePath(context, rawPath)
            ?.let(::File)
            ?.takeIf(::isReadableLocalFile)
            ?.absolutePath
        if (!directPath.isNullOrBlank()) return directPath

        // EELOAD boots an ELF through the virtual "host:" device, which cannot carry a SAF
        // document URI. Stage a local copy (arcade ELFs are staged for the same reason).
        return stageElfForLaunch(context, rawPath, uri, displayName) ?: uri.toString()
    }

    fun prepareGameLaunchPath(context: Context, rawPath: String): String? {
        if (rawPath.isBlank()) return null
        if (!rawPath.startsWith("content://")) {
            val direct = File(rawPath)
            if (isReadableLocalFile(direct)) return direct.absolutePath

            val uri = findAccessibleTreeUriForRawPath(context, rawPath)
                ?: return if (isScopedStorageExternalPath(rawPath)) null else rawPath
            return prepareUriGameLaunchPath(context, uri)
        }

        val uri = rawPath.toUri()
        val directPath = resolveFilePath(context, rawPath)
            ?.let(::File)
            ?.takeIf(::isReadableLocalFile)
            ?.absolutePath
        if (!directPath.isNullOrBlank()) return directPath

        return prepareUriGameLaunchPath(context, uri)
    }

    fun releasePreparedLaunchHandles() {
    }

    private fun prepareUriGameLaunchPath(context: Context, uri: Uri): String {
        val resolvedDirect = resolveFilePath(context, uri.toString())
            ?.let(::File)
            ?.takeIf(::isReadableLocalFile)
            ?.absolutePath
        if (!resolvedDirect.isNullOrBlank()) {
            Log.i(TAG, "Resolved content URI to direct filesystem game path: $resolvedDirect")
            return resolvedDirect
        }

        return uri.toString()
    }

    /**
     * A plain path is only usable when the process can actually open it. `canRead()` can
     * report true for locations that the kernel later rejects (stale SAF grant, removable
     * volume remounted read-only), which previously surfaced as a generic launch failure.
     */
    internal fun isReadableLocalFile(file: File): Boolean {
        if (!file.isFile) return false
        return runCatching { RandomAccessFile(file, "r").use { true } }.getOrDefault(false)
    }

    private fun stageElfForLaunch(context: Context, rawPath: String, uri: Uri, displayName: String): String? {
        val target = File(
            File(context.getExternalFilesDir(null) ?: context.filesDir, "imported-elf"),
            "${Integer.toHexString(rawPath.hashCode())}-${sanitizeFileName(displayName).ifBlank { "boot.elf" }}"
        )
        return runCatching {
            val directory = target.parentFile ?: return@runCatching null
            if (!directory.exists() && !directory.mkdirs()) return@runCatching null
            val descriptor = context.contentResolver.openFileDescriptor(uri, "r") ?: return@runCatching null
            ParcelFileDescriptor.AutoCloseInputStream(descriptor).use { input ->
                FileOutputStream(target).use { output ->
                    val buffer = ByteArray(DEFAULT_BUFFER_SIZE)
                    var copied = 0L
                    while (true) {
                        val read = input.read(buffer)
                        if (read < 0) break
                        copied += read
                        if (copied > MAX_IMPORTED_ELF_BYTES) {
                            throw IOException("ELF import exceeds $MAX_IMPORTED_ELF_BYTES bytes")
                        }
                        output.write(buffer, 0, read)
                    }
                }
            }
            target.absolutePath
        }.onFailure { error ->
            target.delete()
            Log.w(TAG, "Unable to stage ELF $uri", error)
        }.getOrNull()
    }

    private fun resolveExternalStoragePath(uri: Uri): String? {
        val documentId = runCatching { DocumentsContract.getDocumentId(uri) }.getOrNull()
            ?: runCatching { DocumentsContract.getTreeDocumentId(uri) }.getOrNull()
            ?: return null

        val parts = Uri.decode(documentId).split(':', limit = 2)
        if (parts.isEmpty()) return null

        val volume = parts[0]
        val relativePath = parts.getOrNull(1).orEmpty()

        return when {
            volume.equals("primary", ignoreCase = true) -> {
                val base = Environment.getExternalStorageDirectory()
                if (relativePath.isBlank()) base.absolutePath
                else File(base, relativePath).absolutePath
            }
            volume.equals("home", ignoreCase = true) -> {
                val base = File(Environment.getExternalStorageDirectory(), "Documents")
                if (relativePath.isBlank()) base.absolutePath
                else File(base, relativePath).absolutePath
            }
            volume.equals("raw", ignoreCase = true) && relativePath.startsWith("/") -> relativePath
            volume.startsWith("/") -> volume
            else -> {
                val base = File("/storage", volume)
                if (relativePath.isBlank()) base.absolutePath
                else File(base, relativePath).absolutePath
            }
        }
    }

    private fun findFileInPersistedTree(context: Context, targetUri: Uri, fileName: String): String? {
        // persistedUriPermissions also holds single-document grants (file picker). fromTreeUri
        // throws IllegalArgumentException on those instead of returning null, which crashed game
        // launch (Vitals: getTreeDocumentId). Only tree URIs may go through, and the provider
        // itself may be gone, so stay defensive on both checks.
        val persistedTrees = context.contentResolver.persistedUriPermissions
            .mapNotNull { permission ->
                val treeUri = permission.uri
                if (!DocumentsContract.isTreeUri(treeUri)) return@mapNotNull null
                runCatching { DocumentFile.fromTreeUri(context, treeUri) }.getOrNull()
            }

        for (tree in persistedTrees) {
            val resolved = findFileRecursive(tree, targetUri, fileName)
            if (resolved != null) return resolved
        }

        return null
    }

    private fun findFileRecursive(root: DocumentFile, targetUri: Uri, fileName: String): String? {
        for (child in root.listFiles()) {
            if (child.uri == targetUri) {
                return resolveExternalStoragePath(child.uri)
            }

            if (child.isDirectory) {
                val nested = findFileRecursive(child, targetUri, fileName)
                if (nested != null) return nested
            } else if (child.name == fileName) {
                val direct = resolveExternalStoragePath(child.uri)
                if (direct != null) return direct
            }
        }

        return null
    }

    fun normalizeDisplayName(rawName: String): String {
        return normalizeDisplayName(rawName, null)
    }

    private fun normalizeDisplayName(rawName: String, uri: Uri?): String {
        val candidates = buildList {
            add(rawName)
            if (uri != null) {
                runCatching { DocumentsContract.getDocumentId(uri) }.getOrNull()?.let(::add)
                runCatching { DocumentsContract.getTreeDocumentId(uri) }.getOrNull()?.let(::add)
                uri.lastPathSegment?.let(::add)
            }
        }

        for (candidate in candidates) {
            val name = extractDisplayLeaf(candidate)
            if (name.isNotBlank()) return name
        }

        return rawName
    }

    private fun extractDisplayLeaf(candidate: String): String {
        val decoded = Uri.decode(candidate).orEmpty().trim()
        if (decoded.isBlank()) return ""

        val withoutRawPrefix = decoded.removePrefix("raw:")
        val documentPart = withoutRawPrefix.substringAfter("/document/", withoutRawPrefix)
        val treePart = documentPart.substringAfter("/tree/", documentPart)
        val storagePart = when {
            treePart.startsWith("primary:", ignoreCase = true) -> treePart.substringAfter(':')
            treePart.startsWith("home:", ignoreCase = true) -> treePart.substringAfter(':')
            treePart.indexOf(':') > 0 && treePart.substringAfter(':').contains('/') -> treePart.substringAfter(':')
            else -> treePart
        }
        return storagePart.substringAfterLast('/').trim()
    }

    private fun copyBiosFilesRecursive(
        context: Context,
        root: DocumentFile,
        targetDir: File,
        budget: ImportBudget,
        archiveUris: MutableList<Uri>
    ) {
        if (!budget.tryEnterDirectory()) return
        for (child in runCatching { root.listFiles() }.getOrDefault(emptyArray())) {
            val mimeType = runCatching { child.type }.getOrNull()
            val displayName = runCatching { child.name }.getOrNull().orEmpty().ifBlank {
                getDisplayName(context, child.uri.toString())
            }
            if (mimeType == DocumentsContract.Document.MIME_TYPE_DIR) {
                copyBiosFilesRecursive(context, child, targetDir, budget, archiveUris)
            } else if (isLikelyImportedBiosName(displayName)) {
                if (!budget.tryCopyFile()) return
                val targetFile = File(targetDir, sanitizeFileName(displayName))
                copyUriToFile(context, child.uri, targetFile)
            } else if (BiosArchiveExtractor.isArchiveName(displayName)) {
                // Collected first, unpacked only when the folder has no plain BIOS image.
                if (archiveUris.size < MAX_ARCHIVES_PER_SELECTION) archiveUris += child.uri
            } else if (mimeType == null) {
                copyBiosFilesRecursive(context, child, targetDir, budget, archiveUris)
            }
        }
    }

    /**
     * Packs the selection's archive into the staging directory and returns the preferred BIOS file
     * name, or null when the archive holds nothing usable. Everything else stays untouched, so a
     * failed archive import leaves the previous BIOS selection intact.
     */
    private fun importBiosArchive(
        context: Context,
        uri: Uri,
        displayName: String,
        stagingDir: File
    ): String? {
        val archiveCopy = copyArchiveToCache(context, uri, displayName) ?: return null
        return try {
            BiosArchiveExtractor.extractBiosFiles(archiveCopy, stagingDir)
            findPreferredBiosFileName(stagingDir.absolutePath)
        } finally {
            archiveCopy.delete()
        }
    }

    private fun extractFirstUsableArchive(
        context: Context,
        archiveUris: List<Uri>,
        stagingDir: File
    ) {
        for (archiveUri in archiveUris) {
            val displayName = getDisplayName(context, archiveUri.toString())
            val archiveCopy = copyArchiveToCache(context, archiveUri, displayName) ?: continue
            try {
                BiosArchiveExtractor.extractBiosFiles(archiveCopy, stagingDir)
            } finally {
                archiveCopy.delete()
            }
            if (findPreferredBiosFileName(stagingDir.absolutePath) != null) return
        }
    }

    private fun copyArchiveToCache(context: Context, uri: Uri, displayName: String): File? {
        val cacheDir = File(context.cacheDir, "bios-archive-import")
        if (!cacheDir.exists() && !cacheDir.mkdirs()) return null
        // Drop copies left behind by a killed process, but never a copy another import is using.
        val staleCutoff = System.currentTimeMillis() - STALE_ARCHIVE_MILLIS
        cacheDir.listFiles().orEmpty().forEach { stale ->
            if (stale.lastModified() < staleCutoff) stale.delete()
        }

        val target = File(cacheDir, sanitizeFileName(displayName).ifBlank { "bios-archive" })
        return copyUriToFile(context, uri, target, MAX_ARCHIVE_IMPORT_BYTES)?.let(::File)
    }

    private fun copySingleBiosFile(
        context: Context,
        file: DocumentFile,
        displayName: String,
        targetDir: File
    ): String? {
        if (displayName.substringAfterLast('.', "").lowercase() !in biosImageExtensions) return null

        val targetFile = File(targetDir, sanitizeFileName(displayName))
        val copiedPath = copyUriToFile(context, file.uri, targetFile) ?: return null
        if (!isValidPreparedBiosFile(targetFile)) {
            targetFile.delete()
            return null
        }
        return copiedPath
    }

    private fun copyUriToFile(
        context: Context,
        uri: Uri,
        targetFile: File,
        maxBytes: Long = MAX_IMPORTED_BIOS_BYTES
    ): String? {
        return runCatching {
            targetFile.parentFile?.mkdirs()
            val descriptor = context.contentResolver.openFileDescriptor(uri, "r") ?: return null
            ParcelFileDescriptor.AutoCloseInputStream(descriptor).use { input ->
                FileOutputStream(targetFile).use { output ->
                    val buffer = ByteArray(DEFAULT_BUFFER_SIZE)
                    var copied = 0L
                    while (true) {
                        val read = input.read(buffer)
                        if (read < 0) break
                        copied += read
                        if (copied > maxBytes) {
                            throw IOException("BIOS import exceeds $maxBytes bytes")
                        }
                        output.write(buffer, 0, read)
                    }
                }
            }
            targetFile.absolutePath
        }.onFailure { error ->
            targetFile.delete()
            Log.w(TAG, "Failed to copy $uri to ${targetFile.absolutePath}", error)
        }.getOrNull()
    }

    private fun isLikelyImportedBiosName(name: String?): Boolean {
        val fileName = name?.lowercase() ?: return false
        val ext = fileName.substringAfterLast('.', "")
        return ext in biosImageExtensions ||
            (ext in biosArtifactExtensions && biosNameHints.any(fileName::contains))
    }

    private fun isLikelyMainBiosName(name: String?): Boolean {
        val fileName = name?.lowercase() ?: return false
        val ext = fileName.substringAfterLast('.', "")
        return ext in biosImageExtensions && biosNameHints.any(fileName::contains)
    }

    private fun isValidPreparedBiosFile(file: File): Boolean {
        if (!file.isFile || file.extension.lowercase() !in biosImageExtensions) return false
        if (file.length() <= 0L || file.length() > MAX_IMPORTED_BIOS_BYTES) return false
        return if (NativeApp.hasNativeCore) {
            runCatching { NativeApp.isBiosPath(file.absolutePath) }.getOrDefault(false) ||
                isLikelyMainBiosName(file.name)
        } else {
            isLikelyMainBiosName(file.name)
        }
    }

    private fun prepareFlatStagingDirectory(stagingDir: File) {
        if (!stagingDir.exists() && !stagingDir.mkdirs()) {
            throw IOException("Unable to create BIOS staging directory")
        }
        stagingDir.listFiles().orEmpty().forEach { file ->
            if (file.isFile) file.delete()
        }
    }

    private fun writeBiosSourceMarker(directory: File, rawPath: String) {
        File(directory, BIOS_SOURCE_MARKER).writeText(rawPath)
    }

    private fun preparedBiosForSource(targetDir: File, rawPath: String): PreparedBiosSelection? {
        val markerMatches = runCatching {
            File(targetDir, BIOS_SOURCE_MARKER).readText() == rawPath
        }.getOrDefault(false)
        if (!markerMatches) return null
        val preferred = findPreferredBiosFileName(targetDir.absolutePath) ?: return null
        return PreparedBiosSelection(targetDir.absolutePath, preferred)
    }

    internal fun replaceImportedBiosDirectory(targetDir: File, stagingDir: File): Boolean {
        val parent = targetDir.parentFile ?: return false
        val backupDir = File(parent, "imported-bios-backup")
        prepareFlatStagingDirectory(backupDir)
        backupDir.delete()

        val hadTarget = targetDir.exists()
        if (hadTarget && !targetDir.renameTo(backupDir)) return false
        if (!stagingDir.renameTo(targetDir)) {
            if (hadTarget) backupDir.renameTo(targetDir)
            return false
        }

        val preserveExtensions = setOf("nvm", "mec")
        backupDir.listFiles().orEmpty().forEach { file ->
            if (file.isFile) {
                if (file.extension.lowercase() in preserveExtensions) {
                    val targetFile = File(targetDir, file.name)
                    if (!targetFile.exists()) file.copyTo(targetFile, overwrite = false)
                }
                file.delete()
            }
        }
        backupDir.delete()
        return true
    }

    private class ImportBudget {
        private var files = 0
        private var directories = 0

        fun tryCopyFile(): Boolean = files++ < 24
        fun tryEnterDirectory(): Boolean = directories++ < 96
    }

    private fun sanitizeFileName(name: String): String {
        return buildString(name.length) {
            name.forEach { ch ->
                append(
                    when {
                        ch.isLetterOrDigit() || ch == '.' || ch == '-' || ch == '_' -> ch
                        else -> '_'
                    }
                )
            }
        }
    }
}
