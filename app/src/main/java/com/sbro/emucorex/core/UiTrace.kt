package com.sbro.emucorex.core

import android.os.Trace
import java.util.concurrent.atomic.AtomicLong

/**
 * Perfetto markers for the game menu and the on-screen controls (scripts/ui/measure_menu.py).
 *
 * Every call first asks [Trace.isEnabled], one cheap read, so nothing is recorded or allocated
 * while no trace is being captured. Counter names are part of the measuring script: keep them.
 */
object UiTrace {
    const val MENU_VISIBLE = "ui.menu_visible"
    const val SETTINGS_PUBLISHED = "ui.settings_published"
    const val PROFILE_WRITES = "ui.profile_writes"
    const val NATIVE_SET_SETTING = "ui.native_set_setting"
    const val CRASH_CONTEXT = "ui.crash_context"
    const val PAD_INPUT = "ui.pad_input"

    private val settingsPublished = AtomicLong()
    private val profileWrites = AtomicLong()
    private val nativeSetSetting = AtomicLong()
    private val crashContext = AtomicLong()
    private val padInput = AtomicLong()

    inline fun <T> section(name: String, block: () -> T): T {
        if (!Trace.isEnabled()) return block()
        Trace.beginSection(name)
        try {
            return block()
        } finally {
            Trace.endSection()
        }
    }

    fun menuVisible(visible: Boolean) {
        if (Trace.isEnabled()) Trace.setCounter(MENU_VISIBLE, if (visible) 1 else 0)
    }

    fun settingsPublished() = bump(SETTINGS_PUBLISHED, settingsPublished)
    fun profileWrite() = bump(PROFILE_WRITES, profileWrites)
    fun nativeSetSetting() = bump(NATIVE_SET_SETTING, nativeSetSetting)
    fun crashContext() = bump(CRASH_CONTEXT, crashContext)
    fun padInput() = bump(PAD_INPUT, padInput)

    private fun bump(name: String, counter: AtomicLong) {
        if (Trace.isEnabled()) Trace.setCounter(name, counter.incrementAndGet())
    }
}
