package com.sbro.emucorex.ui.settings

import android.app.Application
import androidx.compose.foundation.lazy.LazyItemScope
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.runtime.Composable
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import com.sbro.emucorex.network.InternetLinkState

/** The settings tabs' environment without the screen around it. */
internal fun settingsTestEnv(
    app: Application,
    viewModel: SettingsViewModel,
    ui: SettingsUiState,
    link: InternetLinkState = InternetLinkState(),
    absentRows: Set<String> = emptySet()
): SettingsTabEnv {
    return SettingsTabEnv(
        absentRows = absentRows,
        viewModel = viewModel,
        context = app,
        callbacks = SettingsTabCallbacks(),
        state = mutableStateOf(ui),
        secondaryDisplayState = mutableStateOf(null),
        gamepadDeviceAssignmentsState = mutableStateOf(emptyMap()),
        ignoredGamepadDevicesState = mutableStateOf(emptySet()),
        floatingQuickActionsEnabledState = mutableStateOf(false),
        showPatchMessagesState = mutableStateOf(false),
        gyroStickTargetState = mutableStateOf(0),
        lightGunAimState = mutableStateOf(0),
        lightGunCursorEnabledState = mutableStateOf(false),
        orientationLockState = mutableStateOf(0),
        homeSwipesState = mutableStateOf(com.sbro.emucorex.data.HomeSwipes()),
        emulationAllowsBothOrientationsState = mutableStateOf(false),
        gameSerialEditingEnabledState = mutableStateOf(false),
        touchscreenLeftStickState = mutableStateOf(false),
        touchscreenLeftStickSensitivityState = mutableStateOf(0),
        selectedGamepadPadIndexState = mutableIntStateOf(0),
        customGpuDriversSupportedState = mutableStateOf(true),
        internetLinkState = mutableStateOf(link)
    )
}

/** Records the keys a tab adds; the item content is never run. */
internal class RecordingScope : LazyListScope {
    val keys = ArrayList<Any>()

    override fun item(key: Any?, contentType: Any?, content: @Composable LazyItemScope.() -> Unit) {
        keys += requireNotNull(key) { "every settings item needs a key" }
    }

    override fun items(
        count: Int,
        key: ((index: Int) -> Any)?,
        contentType: (index: Int) -> Any?,
        itemContent: @Composable LazyItemScope.(index: Int) -> Unit
    ) {
        requireNotNull(key) { "every settings item needs a key" }
        repeat(count) { keys += key(it) }
    }
}
