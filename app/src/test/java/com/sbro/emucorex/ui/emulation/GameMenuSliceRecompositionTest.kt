package com.sbro.emucorex.ui.emulation

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composer
import androidx.compose.runtime.CompositionTracer
import androidx.compose.runtime.InternalComposeTracingApi
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalContext
import android.hardware.display.DisplayManager
import android.view.Display
import androidx.activity.compose.LocalActivityResultRegistryOwner
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.hasContentDescription
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.performClick
import androidx.test.core.app.ApplicationProvider
import com.sbro.emucorex.R
import com.sbro.emucorex.core.utils.RetroAchievementsLiveUiState
import com.sbro.emucorex.data.OverlayLayoutSnapshot
import com.sbro.emucorex.data.SettingsSnapshot
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.lang.reflect.Proxy

/**
 * Plan B2: the game menu reads its state in slices. A setting changed on one tab re-runs only that
 * tab's rows; a change the open tab does not show re-runs nothing; the menu frame (its ~30 locals,
 * rail and layout) never re-runs for a tab setting. Counted with Compose's own tracing hook.
 */
@OptIn(InternalComposeTracingApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "w900dp-h480dp-land-mdpi")
class GameMenuSliceRecompositionTest {
    @get:Rule val compose = createComposeRule()

    private val ran = mutableListOf<String>()
    private val tracer = object : CompositionTracer {
        override fun traceEventStart(key: Int, dirty1: Int, dirty2: Int, info: String) {
            ran += info.substringBefore(' ').substringBefore('(').substringAfterLast('.')
        }
        override fun traceEventEnd() = Unit
        override fun isTraceInProgress() = true
    }

    @Before fun trace() = Composer.setTracer(tracer)
    @After fun untrace() = Composer.setTracer(null)

    private val calls = mutableListOf<String>()
    private val actions = Proxy.newProxyInstance(
        MenuActions::class.java.classLoader,
        arrayOf(MenuActions::class.java)
    ) { proxy, method, args ->
        when (method.name) {
            "equals" -> proxy === args?.get(0)
            "hashCode" -> System.identityHashCode(proxy)
            "toString" -> "MenuActions(test)"
            else -> { calls += method.name; null }
        }
    } as MenuActions

    private lateinit var state: MutableState<EmulationUiState>

    private fun bodiesRunDuring(block: () -> Unit): Map<String, Int> {
        compose.waitForIdle()
        ran.clear()
        block()
        compose.waitForIdle()
        return ran.groupingBy { it }.eachCount()
    }

    private fun showMenu(initial: EmulationUiState = EmulationUiState(renderer = 12)) {
        state = mutableStateOf(initial)
        compose.setContent {
            // Robolectric's test activity has no display; the menu looks for a second one.
            val base = LocalContext.current
            val displayContext = remember {
                @Suppress("DEPRECATION")
                base.applicationContext.createDisplayContext(
                    (base.applicationContext.getSystemService(android.content.Context.WINDOW_SERVICE) as android.view.WindowManager).defaultDisplay
                )
            }
            val registryOwner = checkNotNull(LocalActivityResultRegistryOwner.current)
            CompositionLocalProvider(
                LocalContext provides displayContext,
                LocalActivityResultRegistryOwner provides registryOwner
            ) {
            MaterialTheme {
                Box(Modifier.fillMaxSize()) {
                    EmulationSidebarMenu(
                        secondDisplaySession = SecondaryDisplaySession(),
                        uiStateHolder = state,
                        maxUpscaleMultiplier = mutableStateOf(8),
                        actions = actions,
                        activePlayTimeMsFlow = MutableStateFlow(0L),
                        saveSlotMetadata = mutableStateOf(SaveSlotMetadata()),
                        gamepadConnected = false,
                        currentGamePath = null,
                        retroState = RetroAchievementsLiveUiState(),
                        globalDefaults = SettingsSnapshot(),
                        overlayDefaults = OverlayLayoutSnapshot(),
                        onClose = {},
                        onPauseToggle = {},
                        onSwapDisc = {},
                        onQuickSave = {},
                        onQuickLoad = {},
                        onLoadAutoSave = {},
                        onToggleControls = {},
                        onOpenControlsEditor = {},
                        onOpenGamepadMapping = {},
                        onOpenKeyboardMouseSettings = {},
                        cheatPackBrowser = mutableStateOf(CheatPackBrowserState()),
                        shaderBrowser = mutableStateOf(ShaderBrowserState()),
                        driverBrowser = mutableStateOf(GpuDriverBrowserState()),
                        onExit = {}
                    )
                }
            }
            }
        }
        compose.waitForIdle()
    }

    private fun openTab(labelRes: Int) {
        val label = ApplicationProvider.getApplicationContext<android.content.Context>().getString(labelRes)
        compose.onAllNodes(hasContentDescription(label) or hasText(label)).onFirst().performClick()
        compose.waitForIdle()
    }

    @Test
    fun aGraphicsSettingRerunsGraphicsRowsButNotTheMenuFrame() {
        showMenu()
        openTab(R.string.settings_graphics_tab)
        val ran = bodiesRunDuring { state.value = state.value.copy(renderer = 14) }
        assertEquals("menu frame must not re-run for a tab setting: $ran", null, ran["EmulationSidebarMenu"])
        assertEquals("layout host must not re-run: $ran", null, ran["GameMenuLayoutHost"])
        assertTrue("the renderer row shows the new value, so it must re-run: $ran", (ran["LiveSelectionRow"] ?: 0) >= 1)
    }

    @Test
    fun aChangeNoMenuPartShowsRerunsNothing() {
        showMenu()
        openTab(R.string.settings_graphics_tab)
        val ran = bodiesRunDuring {
            state.value = state.value.copy(statusMessage = "status_running", toastMessage = "anything")
        }
        assertEquals("nothing in the menu shows these fields: $ran", emptyMap<String, Int>(), ran)
    }

    /** Every tab: a change that no menu part shows re-runs nothing, whichever tab is open. */
    @Test
    fun onEveryTabAChangeNoMenuPartShowsRerunsNothing() {
        showMenu()
        val tabs = listOf(
            R.string.emulation_session_tab, R.string.settings_controls_tab, R.string.settings_emulation_tab,
            R.string.emulation_cheats_title, R.string.emulation_shaders_tab, R.string.settings_graphics_tab,
            R.string.settings_fixes_tab, R.string.emulation_achievements_tab
        )
        var round = 0
        for (tab in tabs) {
            openTab(tab)
            val ran = bodiesRunDuring {
                round++
                state.value = state.value.copy(statusMessage = "status_$round", toastMessage = "toast_$round")
            }
            val name = ApplicationProvider.getApplicationContext<android.content.Context>().getString(tab)
            assertEquals("tab $name: nothing in the menu shows these fields: $ran", emptyMap<String, Int>(), ran)
        }
    }

    @Test
    fun aSessionSettingDoesNotReachTheOpenGraphicsTab() {
        showMenu()
        openTab(R.string.settings_graphics_tab)
        val ran = bodiesRunDuring { state.value = state.value.copy(currentSlot = state.value.currentSlot + 1) }
        assertEquals("the Session tab's slot is not shown on Graphics: $ran", emptyMap<String, Int>(), ran)
    }

    @Test
    fun aFixesSettingDoesNotReachTheOpenGraphicsTab() {
        showMenu()
        openTab(R.string.settings_graphics_tab)
        val ran = bodiesRunDuring {
            state.value = state.value.copy(disablePartialInvalidation = !state.value.disablePartialInvalidation)
        }
        assertEquals("a Fixes setting is not shown on Graphics: $ran", emptyMap<String, Int>(), ran)
    }

    @Test
    fun theOpenTabStillShowsEveryChangeOfItsOwnFields() {
        showMenu()
        openTab(R.string.settings_fixes_tab)
        // The widescreen toggle is the Fixes tab's first row, so it is on screen.
        val before = state.value.widescreenPatches
        val ran = bodiesRunDuring { state.value = state.value.copy(widescreenPatches = !before) }
        assertEquals("menu frame must not re-run: $ran", null, ran["EmulationSidebarMenu"])
        assertEquals("exactly the changed toggle redraws; its neighbours skip: $ran", 1, ran["SettingsToggle"])
        assertEquals("the game header is not part of the tab: $ran", null, ran["GameCoverArt"])
    }

    /** Positive control: the counting does see a re-run when the frame's own fields change. */
    @Test
    fun aFrameFieldRerunsTheFrame() {
        showMenu()
        val ran = bodiesRunDuring { state.value = state.value.copy(compactControls = !state.value.compactControls) }
        assertTrue("the frame reads compactControls, so it re-runs: $ran", (ran["EmulationSidebarMenu"] ?: 0) >= 1)
    }
}
