// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.core

import android.os.Trace
import com.sbro.emucorex.BuildConfig
import java.util.concurrent.atomic.AtomicLong

/**
 * Perfetto markers for the game menu and the on-screen controls (scripts/ui/measure_menu.py).
 *
 * Only in debug and benchmark builds: [ENABLED] is a compile-time false in release, so every call
 * there folds away to nothing (call sites that would still do work, like a SideEffect, check it
 * too). Where it is on, each call first asks [Trace.isEnabled], one cheap read, so nothing is
 * recorded or allocated while no trace is being captured. Counter names are part of the
 * measuring script: keep them.
 */
object UiTrace {
    const val ENABLED = BuildConfig.UI_TRACE

    const val MENU_VISIBLE = "ui.menu_visible"
    const val SETTINGS_PUBLISHED = "ui.settings_published"
    const val PROFILE_WRITES = "ui.profile_writes"
    const val NATIVE_SET_SETTING = "ui.native_set_setting"
    const val CRASH_CONTEXT = "ui.crash_context"
    const val PAD_INPUT = "ui.pad_input"
    /** Recompositions of the game screen's root and of the game menu (plan B1/B2). */
    const val ROOT_RECOMPOSE = "ui.root_recompose"
    const val MENU_RECOMPOSE = "ui.menu_recompose"
    /** Global settings screen (plan step 10): its root and the open tab's content. */
    const val SETTINGS_ROOT_RECOMPOSE = "ui.settings_root_recompose"
    const val SETTINGS_CONTENT_RECOMPOSE = "ui.settings_content_recompose"
    /** Every settings snapshot built from the preference store. */
    const val SETTINGS_SNAPSHOT = "ui.settings_snapshot"

    /** Only touched behind [ENABLED], so a release build drops it (and every counter) entirely. */
    private object Counters {
        val settingsPublished = AtomicLong()
        val profileWrites = AtomicLong()
        val nativeSetSetting = AtomicLong()
        val crashContext = AtomicLong()
        val padInput = AtomicLong()
        val rootRecompose = AtomicLong()
        val menuRecompose = AtomicLong()
        val settingsRootRecompose = AtomicLong()
        val settingsContentRecompose = AtomicLong()
        val settingsSnapshot = AtomicLong()
    }

    inline fun <T> section(name: String, block: () -> T): T {
        if (!ENABLED || !Trace.isEnabled()) return block()
        Trace.beginSection(name)
        try {
            return block()
        } finally {
            Trace.endSection()
        }
    }

    fun menuVisible(visible: Boolean) {
        if (ENABLED && Trace.isEnabled()) Trace.setCounter(MENU_VISIBLE, if (visible) 1 else 0)
    }

    fun settingsPublished() = bump(SETTINGS_PUBLISHED) { Counters.settingsPublished }
    fun profileWrite() = bump(PROFILE_WRITES) { Counters.profileWrites }
    fun nativeSetSetting() = bump(NATIVE_SET_SETTING) { Counters.nativeSetSetting }
    fun crashContext() = bump(CRASH_CONTEXT) { Counters.crashContext }
    fun padInput() = bump(PAD_INPUT) { Counters.padInput }
    fun rootRecomposed() = bump(ROOT_RECOMPOSE) { Counters.rootRecompose }
    fun menuRecomposed() = bump(MENU_RECOMPOSE) { Counters.menuRecompose }
    fun settingsRootRecomposed() = bump(SETTINGS_ROOT_RECOMPOSE) { Counters.settingsRootRecompose }
    fun settingsContentRecomposed() = bump(SETTINGS_CONTENT_RECOMPOSE) { Counters.settingsContentRecompose }
    fun settingsSnapshotBuilt() = bump(SETTINGS_SNAPSHOT) { Counters.settingsSnapshot }

    private inline fun bump(name: String, counter: () -> AtomicLong) {
        if (ENABLED && Trace.isEnabled()) Trace.setCounter(name, counter().incrementAndGet())
    }
}
