// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import android.view.PixelCopy
import android.view.SurfaceView
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.util.Locale
import kotlin.coroutines.resume
import kotlin.math.abs
import kotlin.time.Duration.Companion.milliseconds

/** Folder under Pictures where in-game screenshots go. */
internal const val GAME_SCREENSHOT_FOLDER = "Pictures/EmuCoreX"

private const val LOADED_PICTURE_TIMEOUT_MILLIS = 1200

/**
 * Copies the game frame currently shown on [surface] (only the emulator output, never the touch
 * controls or menus drawn above it) and saves it as a PNG in [GAME_SCREENSHOT_FOLDER].
 * Returns false when there is no frame to copy or saving fails.
 */
internal suspend fun captureGameScreenshot(context: Context, surface: SurfaceView, title: String): Boolean {
    val width = surface.width
    val height = surface.height
    if (width <= 0 || height <= 0 || !surface.holder.surface.isValid) return false
    val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
    // The renderer leaves alpha at 0 in its (opaque) swapchain images. Copying into a premultiplied
    // bitmap would wipe every colour to transparent, so treat the target as opaque and keep RGB as is.
    bitmap.setHasAlpha(false)
    val copied = suspendCancellableCoroutine { continuation ->
        runCatching {
            PixelCopy.request(surface, bitmap, { result ->
                if (continuation.isActive) continuation.resume(result == PixelCopy.SUCCESS)
            }, Handler(Looper.getMainLooper()))
        }.onFailure { if (continuation.isActive) continuation.resume(false) }
    }
    if (!copied) {
        bitmap.recycle()
        return false
    }
    return withContext(Dispatchers.IO) {
        try {
            saveScreenshot(context, bitmap, gameScreenshotFileName(title, System.currentTimeMillis()))
        } finally {
            bitmap.recycle()
        }
    }
}

/**
 * Waits after a state load until the game has drawn a picture of its own: one that differs from the picture on
 * [surface] now and is not one plain colour (the first picture after a load can be all green; a black one is fine).
 * Gives up after [LOADED_PICTURE_TIMEOUT_MILLIS], as a paused game or a still scene brings no new picture.
 */
internal suspend fun awaitPictureAfterLoad(surface: () -> SurfaceView?) {
    val bitmap = Bitmap.createBitmap(48, 27, Bitmap.Config.ARGB_8888)
    bitmap.setHasAlpha(false)
    withTimeoutOrNull(LOADED_PICTURE_TIMEOUT_MILLIS.milliseconds) {
        var before: IntArray? = null
        while (true) {
            val now = surface()?.let { samplePicture(it, bitmap) }
            delay(24.milliseconds)
            if (now == null) continue
            if (before == null) {
                before = now
                continue
            }
            if (!now.contentEquals(before) && !isPlainColour(now)) break
        }
    }
    // Not recycled: a copy cut off by the timeout may still be writing into it.
}

private suspend fun samplePicture(surface: SurfaceView, bitmap: Bitmap): IntArray? {
    if (!surface.holder.surface.isValid) return null
    val copied = suspendCancellableCoroutine { continuation ->
        runCatching {
            PixelCopy.request(surface, bitmap, { result ->
                if (continuation.isActive) continuation.resume(result == PixelCopy.SUCCESS)
            }, Handler(Looper.getMainLooper()))
        }.onFailure { if (continuation.isActive) continuation.resume(false) }
    }
    if (!copied) return null
    return IntArray(bitmap.width * bitmap.height).also {
        bitmap.getPixels(it, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
    }
}

/**
 * One colour fills the picture. The black bars around it do not count, nor do the few pixels where the scaled copy
 * mixes the two, so a mostly black picture is never plain.
 */
internal fun isPlainColour(pixels: IntArray): Boolean {
    fun near(a: Int, b: Int) = (0..16 step 8).all { abs((a shr it and 0xFF) - (b shr it and 0xFF)) < 16 }
    val lit = pixels.filterNot { near(it, 0) }
    if (lit.isEmpty() || lit.size < pixels.size / 4) return false
    val colour = lit[lit.size / 2]
    return lit.count { near(it, colour) } >= lit.size * 4 / 5
}

/** A file name like `emucorex_shadow_of_the_colossus_1765890000000.png`. */
internal fun gameScreenshotFileName(title: String, timeMillis: Long): String {
    val safeTitle = title
        .lowercase(Locale.ROOT)
        .replace(Regex("[^a-z0-9]+"), "_")
        .trim('_')
        .take(60)
        .ifBlank { "screenshot" }
    return "emucorex_${safeTitle}_$timeMillis.png"
}

private fun saveScreenshot(context: Context, bitmap: Bitmap, fileName: String): Boolean {
    val resolver = context.contentResolver
    val values = ContentValues().apply {
        put(MediaStore.Images.Media.DISPLAY_NAME, fileName)
        put(MediaStore.Images.Media.MIME_TYPE, "image/png")
        put(MediaStore.Images.Media.RELATIVE_PATH, GAME_SCREENSHOT_FOLDER)
        put(MediaStore.Images.Media.IS_PENDING, 1)
    }
    val uri = runCatching { resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values) }.getOrNull()
        ?: return false
    val saved = runCatching {
        resolver.openOutputStream(uri, "w")?.use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) } == true
    }.getOrDefault(false)
    if (saved) {
        val _ = runCatching { resolver.update(uri, ContentValues().apply { put(MediaStore.Images.Media.IS_PENDING, 0) }, null, null) }
    } else {
        val _ = runCatching { resolver.delete(uri, null, null) }
    }
    return saved
}
