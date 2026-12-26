// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.emulation

internal enum class EmulationBackAction {
    OpenGameMenu,
    RequestExit
}

internal fun resolveEmulationBackAction(backButtonExitsGame: Boolean): EmulationBackAction =
    if (backButtonExitsGame) EmulationBackAction.RequestExit else EmulationBackAction.OpenGameMenu
