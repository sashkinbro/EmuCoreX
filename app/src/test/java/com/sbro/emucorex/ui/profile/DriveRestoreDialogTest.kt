// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.profile

import android.app.Application
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.hasClickAction
import androidx.compose.ui.test.hasTextExactly
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.test.core.app.ApplicationProvider
import com.sbro.emucorex.R
import com.sbro.emucorex.data.drive.DriveBackupArchive
import com.sbro.emucorex.data.drive.DriveBackupEntry
import com.sbro.emucorex.ui.common.fadingVerticalScroll
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The window that asks what to restore closed the app: it scrolled inside a dialog that scrolls by itself. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = Application::class)
class DriveRestoreDialogTest {
    @get:Rule val rule = createComposeRule()

    @Test fun theWindowOpensAndGivesWhatIsChosen() {
        var chosen: Set<String>? = null
        val copy = DriveBackupEntry("id", "copy.zip", "Phone", "device", 1_700_000_000_000, 1024, "another core", "")
        rule.setContent { MaterialTheme { DriveRestoreDialog(copy, onRestore = { chosen = it }, onDismiss = {}) } }
        val restore = ApplicationProvider.getApplicationContext<Application>().getString(R.string.drive_restore)
        rule.onNode(hasTextExactly(restore) and hasClickAction()).performScrollTo().performClick()
        rule.runOnIdle { assertEquals(DriveBackupArchive.ALL_CATEGORIES, chosen) }
    }

    @Test fun aListThatScrollsInsideOneThatScrollsIsShownWhole() {
        rule.setContent {
            MaterialTheme {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    Column(Modifier.fadingVerticalScroll(rememberScrollState())) { repeat(200) { Text("line $it") } }
                }
            }
        }
        rule.onNodeWithText("line 199").performScrollTo().assertExists()
    }
}
