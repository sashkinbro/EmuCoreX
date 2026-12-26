// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import android.content.Context
import android.os.Build
import android.util.Log
import java.io.File
import java.io.FileWriter
import java.io.PrintWriter
import java.io.StringWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.Semaphore

/**
 * App log (crash.log). Callers never touch the disk: an entry is queued and a background thread
 * appends queued entries in one write. A crash context value equal to the last one logged for its
 * key is dropped (the game menu sets ~40 keys on every change, almost all unchanged), so the log
 * reads the same while the main thread does no file I/O. On an uncaught exception the queue is
 * written synchronously before the crash entry, so nothing logged before the crash is lost.
 */
object CrashLogger {

    private const val TAG = "CrashLogger"
    private const val LOG_DIR = "logs"
    private const val LOG_FILE = "crash.log"
    private const val MAX_LOG_SIZE_BYTES = 5 * 1024 * 1024L  // 5 MB
    private const val KEEP_BYTES_AFTER_ROTATION = 4 * 1024 * 1024  // keep last 4 MB

    private class Entry(val timeMs: Long, val level: String, val body: String)

    @Volatile
    private var logFile: File? = null

    @Volatile
    private var previousHandler: Thread.UncaughtExceptionHandler? = null

    /** Entries leave this queue only under [fileLock], so the file keeps their order. */
    private val queue = ConcurrentLinkedQueue<Entry>()

    /** Wakes the writer thread; it never takes entries itself, it only signals "write now". */
    private val pendingSignal = Semaphore(0)
    private val lastContext = ConcurrentHashMap<String, String>()
    private val fileLock = Any()

    /** Only used under [fileLock]. */
    private val dateFmt = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US)

    @Volatile
    private var writerStarted = false

    fun init(context: Context) {
        logFile = resolveLogFile(context)
        installUncaughtExceptionHandler()
        writeStartupLine(context)
    }

    fun logError(tag: String, message: String, throwable: Throwable? = null) {
        val body = buildString {
            append("[$tag] $message")
            if (throwable != null) {
                append("\n")
                append(throwable.stackTraceString())
            }
        }
        enqueue("ERROR", body)
    }

    fun logInfo(tag: String, message: String) {
        enqueue("INFO", "[$tag] $message")
    }

    fun logContext(key: String, value: Any?) {
        // Before init nothing is written, so nothing may be remembered as written either.
        if (logFile == null) return
        val text = value.toString()
        if (lastContext.put(key, text) == text) return
        UiTrace.crashContext()
        enqueue("CTX", "$key = $text")
    }

    /** Writes everything queued so far. Blocking: tests and the crash path only. */
    internal fun flush() {
        synchronized(fileLock) { writePending() }
    }

    /** Tests only: forget context values so the next ones are logged again. */
    internal fun resetForTest(file: File?) {
        synchronized(fileLock) {
            queue.clear()
            lastContext.clear()
            logFile = file
        }
    }

    // ─── Private helpers ──────────────────────────────────────────────────────

    private fun enqueue(level: String, body: String) {
        if (logFile == null) return
        queue.add(Entry(System.currentTimeMillis(), level, body))
        pendingSignal.release()
        startWriter()
    }

    private fun startWriter() {
        if (writerStarted) return
        synchronized(this) {
            if (writerStarted) return
            writerStarted = true
            Thread({
                while (true) {
                    try {
                        pendingSignal.acquire()
                        pendingSignal.drainPermits()
                        synchronized(fileLock) { writePending() }
                    } catch (_: InterruptedException) {
                        return@Thread
                    } catch (error: Throwable) {
                        Log.e(TAG, "Log writer failed", error)
                    }
                }
            }, "CrashLogger").apply {
                isDaemon = true
                // Not lowest: a native crash kills the process without a Java handler, so the
                // last entries must not sit behind the emulator's busy threads.
                priority = Thread.NORM_PRIORITY
                start()
            }
        }
    }

    /** Appends everything queued with one open of the file. Call under [fileLock]. */
    private fun writePending() {
        val file = logFile
        val text = StringBuilder()
        while (true) {
            val next = queue.poll() ?: break
            text.appendEntry(next)
        }
        if (file == null || text.isEmpty()) return
        try {
            rotateIfNeeded(file)
            FileWriter(file, /* append = */ true).use { it.write(text.toString()) }
        } catch (e: Exception) {
            Log.e(TAG, "Failed to write log entry", e)
        }
    }

    private fun StringBuilder.appendEntry(entry: Entry) {
        append('[').append(dateFmt.format(Date(entry.timeMs))).append("] ")
            .append(entry.level).append(": ").append(entry.body).append('\n')
    }

    private fun resolveLogFile(context: Context): File? {
        return try {
            val dir = File(context.getExternalFilesDir(null) ?: context.filesDir, LOG_DIR)
            if (!dir.exists()) dir.mkdirs()
            File(dir, LOG_FILE)
        } catch (e: Exception) {
            Log.e(TAG, "Failed to resolve log file", e)
            null
        }
    }

    private fun writeStartupLine(context: Context) {
        val appVersion = runCatching {
            context.packageManager.getPackageInfo(context.packageName, 0).versionName
        }.getOrDefault("?")

        val device = "${Build.MANUFACTURER} ${Build.MODEL}"
        val androidVer = Build.VERSION.RELEASE
        val abi = Build.SUPPORTED_ABIS.firstOrNull() ?: "?"

        enqueue("START", "APP START — v$appVersion | Android $androidVer | $device | $abi")
    }

    private fun installUncaughtExceptionHandler() {
        previousHandler = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, throwable ->
            try {
                // Synchronously: the process is about to die and the writer thread with it.
                queue.add(Entry(System.currentTimeMillis(), "CRASH", "Thread: ${thread.name}\n${throwable.stackTraceString()}"))
                flush()
            } catch (_: Throwable) {
                // Don't let logger crash prevent the original crash from propagating
            }
            previousHandler?.uncaughtException(thread, throwable)
        }
    }

    private fun rotateIfNeeded(file: File) {
        if (!file.exists() || file.length() < MAX_LOG_SIZE_BYTES) return
        try {
            val content = file.readBytes()
            // Keep only the last KEEP_BYTES_AFTER_ROTATION bytes to avoid trimming mid-line chaos
            val trimStart = (content.size - KEEP_BYTES_AFTER_ROTATION).coerceAtLeast(0)
            // Find the next newline after trimStart so we start on a clean line
            var safeStart = trimStart
            while (safeStart < content.size && content[safeStart] != '\n'.code.toByte()) safeStart++
            safeStart++ // skip the newline itself

            val rotationHeader = "=== LOG ROTATED at ${dateFmt.format(Date())} (old entries trimmed) ===\n"
            file.writeBytes(rotationHeader.toByteArray() + content.copyOfRange(safeStart.coerceAtMost(content.size), content.size))
        } catch (e: Exception) {
            Log.e(TAG, "Failed to rotate log", e)
        }
    }

    private fun Throwable.stackTraceString(): String {
        val sw = StringWriter()
        printStackTrace(PrintWriter(sw))
        return sw.toString().trimEnd()
    }
}
