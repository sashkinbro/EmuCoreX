// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.data

import java.io.File
import java.io.OutputStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING

/** Publishes a complete file in one rename while readers see the previous file or the new one. */
internal fun File.replaceAtomically(write: (OutputStream) -> Unit) {
    val staged = File.createTempFile(".emucorex-", ".tmp", checkNotNull(parentFile))
    try {
        staged.outputStream().use { output ->
            write(output)
            output.fd.sync()
        }
        Files.move(staged.toPath(), toPath(), ATOMIC_MOVE, REPLACE_EXISTING)
    } finally {
        staged.delete()
    }
}
