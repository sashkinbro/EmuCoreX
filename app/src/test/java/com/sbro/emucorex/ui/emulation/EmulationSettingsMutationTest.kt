package com.sbro.emucorex.ui.emulation

import android.app.Application
import android.os.Looper
import com.google.firebase.FirebaseApp
import com.google.firebase.FirebaseOptions
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.ColorPreset
import com.sbro.emucorex.data.PerGameSettingsRepository
import java.util.concurrent.CountDownLatch
import kotlin.concurrent.thread
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.GlobalScope
import kotlinx.coroutines.async
import kotlinx.coroutines.launch
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import org.junit.After
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

/**
 * Plan A1/A2: a menu change is on screen at once, and two quick changes never roll each other back,
 * neither on screen nor in the saved profile.
 */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class EmulationSettingsMutationTest {
    private lateinit var app: Application
    private lateinit var vm: EmulationViewModel
    private val gameKey = "TEST-GAME-KEY"

    @Before fun setUp() {
        app = RuntimeEnvironment.getApplication()
        if (FirebaseApp.getApps(app).isEmpty()) {
            FirebaseApp.initializeApp(app, FirebaseOptions.Builder()
                .setApplicationId("1:1:android:1").setProjectId("emucorex-test").setApiKey("test-key").build())
        }
        PerGameSettingsRepository(app).deleteAll()
        vm = EmulationViewModel(app)
        settle()
    }

    @After fun tearDown() {
        // Nothing of this test may still be writing when the next one starts.
        awaitSettingsWork()
        PerGameSettingsRepository(app).deleteAll()
    }

    @Test fun changeIsPublishedBeforeAnythingIsSaved() {
        vm.attachPerGameKeyForTest(gameKey)
        val fxaa = !vm.uiState.value.enableFxaa

        vm.setEnableFxaa(fxaa)

        // No looper turn yet: nothing reached the disk, but the switch already shows the value.
        assertEquals(fxaa, vm.uiState.value.enableFxaa)
        assertTrue(vm.uiState.value.gameSettingsProfileActive)
        awaitSettingsWork()
        assertEquals(fxaa, PerGameSettingsRepository(app).get(gameKey)?.enableFxaa)
    }

    @Test fun twoQuickRuntimeChangesBothSurvive() {
        vm.attachPerGameKeyForTest(gameKey)
        val fxaa = !vm.uiState.value.enableFxaa
        val blending = if (vm.uiState.value.blendingAccuracy == 3) 4 else 3

        // Second click before the first one was written: the old code rebuilt state from the
        // first click's snapshot and the later write dropped the earlier value.
        vm.setEnableFxaa(fxaa)
        vm.setBlendingAccuracy(blending)

        assertEquals(fxaa, vm.uiState.value.enableFxaa)
        assertEquals(blending, vm.uiState.value.blendingAccuracy)
        awaitSettingsWork()
        assertEquals(fxaa, vm.uiState.value.enableFxaa)
        assertEquals(blending, vm.uiState.value.blendingAccuracy)
        val saved = requireNotNull(PerGameSettingsRepository(app).get(gameKey))
        assertEquals(fxaa, saved.enableFxaa)
        assertEquals(blending, saved.blendingAccuracy)
    }

    @Test fun manyQuickChangesEndOnTheLastValue() {
        vm.attachPerGameKeyForTest(gameKey)
        val start = vm.uiState.value.enableFxaa
        repeat(11) { vm.setEnableFxaa(!vm.uiState.value.enableFxaa) }

        awaitSettingsWork()
        assertEquals(!start, vm.uiState.value.enableFxaa)
        assertEquals(!start, PerGameSettingsRepository(app).get(gameKey)?.enableFxaa)
    }

    @Test fun runtimeAndInterfaceChangesTogetherBothSurvive() {
        vm.attachPerGameKeyForTest(gameKey)
        val opacity = if (vm.uiState.value.overlayOpacity == 40) 45 else 40
        val autoSave = !vm.uiState.value.autoSaveEnabled
        val fxaa = !vm.uiState.value.enableFxaa

        vm.setOverlayOpacity(opacity)
        vm.setEnableFxaa(fxaa)
        vm.setAutoSaveEnabled(autoSave)

        assertEquals(opacity, vm.uiState.value.overlayOpacity)
        assertEquals(fxaa, vm.uiState.value.enableFxaa)
        assertEquals(autoSave, vm.uiState.value.autoSaveEnabled)
        awaitSettingsWork()
        val saved = requireNotNull(PerGameSettingsRepository(app).get(gameKey))
        assertEquals(fxaa, saved.enableFxaa)
        assertEquals(opacity, saved.interfaceSettings?.overlayOpacity)
        assertEquals(autoSave, saved.interfaceSettings?.autoSaveEnabled)
    }

    @Test fun shadeBoostSwitchFollowsTheNewestSlider() {
        vm.attachPerGameKeyForTest(gameKey)
        vm.setShadeBoostBrightness(80)
        assertTrue(vm.uiState.value.shadeBoostEnabled)
        awaitSettingsWork()
        val saved = requireNotNull(PerGameSettingsRepository(app).get(gameKey))
        assertEquals(80, saved.shadeBoostBrightness)
        assertTrue(saved.shadeBoostEnabled)
    }

    @Test fun colorPresetOfAGameSetsAllSlidersAtOnce() {
        vm.attachPerGameKeyForTest(gameKey)
        vm.setColorPreset(ColorPreset.VIVID.id)
        awaitSettingsWork()
        val saved = requireNotNull(PerGameSettingsRepository(app).get(gameKey))
        val expected = ColorPreset.VIVID.colors
        assertEquals(
            listOf(expected.brightness, expected.contrast, expected.saturation, expected.gamma),
            vm.uiState.value.run { listOf(shadeBoostBrightness, shadeBoostContrast, shadeBoostSaturation, shadeBoostGamma) }
        )
        assertEquals(expected.saturation, saved.shadeBoostSaturation)
        vm.setColorPreset(ColorPreset.ORIGINAL.id)
        assertFalse(vm.uiState.value.shadeBoostEnabled)
    }

    @Test fun oneSliderLeavesTheOtherColorsOfThePreset() {
        val preferences = AppPreferences(app)
        vm.setColorPreset(ColorPreset.PS2.id)
        vm.setShadeBoostGamma(70)
        awaitSettingsWork()
        assertEquals(ColorPreset.PS2.colors.copy(gamma = 70), runBlocking { preferences.pictureColors.first() })
        vm.setColorPreset(ColorPreset.PS2.id)
        awaitSettingsWork()
    }

    @Test fun withoutGameTheGlobalSettingIsWritten() {
        val preferences = AppPreferences(app)
        val fxaa = !runBlocking { preferences.enableFxaa.first() }

        vm.setEnableFxaa(fxaa)

        assertEquals(fxaa, vm.uiState.value.enableFxaa)
        awaitSettingsWork()
        assertEquals(fxaa, runBlocking { preferences.enableFxaa.first() })
        runBlocking { preferences.setEnableFxaa(!fxaa) }
    }

    // ─── Review of steps 1–2 ──────────────────────────────────────────────────────

    @Test fun aChangeIsSavedEvenWhenTheCoreCallFails() {
        vm.attachPerGameKeyForTest(gameKey)
        val fxaa = !vm.uiState.value.enableFxaa

        // Saved first, then the core, as before: a core call that throws (or takes the process
        // down) must not lose the setting.
        vm.mutateRuntimeSettings(apply = { error("core rejected the value") }) { it.copy(enableFxaa = fxaa) }

        awaitSettingsWork()
        assertEquals(fxaa, PerGameSettingsRepository(app).get(gameKey)?.enableFxaa)
    }

    @Test fun theSavedGlobalValueNeverFlicksTheSwitchBack() {
        val preferences = AppPreferences(app)
        val start = runBlocking { preferences.enableFxaa.first() }
        val seen = mutableListOf<Boolean>()
        val watcher = GlobalScope.launch(Dispatchers.Main, start = CoroutineStart.UNDISPATCHED) {
            vm.uiState.collect { seen += it.enableFxaa }
        }
        repeat(6) { vm.setEnableFxaa(!vm.uiState.value.enableFxaa) }
        val clicked = seen.size
        awaitSettingsWork()
        settle()
        watcher.cancel()

        // Six clicks end where they started; the preference writes of the earlier clicks land
        // afterwards and must not show up as a flick of the switch.
        assertEquals(listOf(start), seen.drop(clicked).distinct().ifEmpty { listOf(start) })
        assertEquals(start, vm.uiState.value.enableFxaa)
        assertEquals(start, runBlocking { preferences.enableFxaa.first() })
    }

    @Test fun aClickJustBeforeExitIsOnDiskWhenTheExitFinishes() {
        vm.attachPerGameKeyForTest(gameKey)
        val fxaa = !vm.uiState.value.enableFxaa
        vm.setEnableFxaa(fxaa)
        vm.stopEmulation()

        awaitExit()
        assertFalse("still waiting for the write-behind timer", PerGameSettingsRepository.hasPendingWrites)
        assertEquals(fxaa, PerGameSettingsRepository(app).get(gameKey)?.enableFxaa)
    }

    @Test fun aClickJustBeforeTheScreenGoesAwayIsSaved() {
        val store = ViewModelStore()
        val screenVm = ViewModelProvider(store, ViewModelProvider.AndroidViewModelFactory.getInstance(app))[EmulationViewModel::class.java]
        settle()
        screenVm.attachPerGameKeyForTest(gameKey)
        val fxaa = !screenVm.uiState.value.enableFxaa
        screenVm.setEnableFxaa(fxaa)
        // The ViewModel is cleared before its queue ran: the change must still be saved.
        store.clear()

        awaitExit()
        assertFalse(PerGameSettingsRepository.hasPendingWrites)
        assertEquals(fxaa, PerGameSettingsRepository(app).get(gameKey)?.enableFxaa)
    }

    @Test fun aMenuChangeMadeWhileBindingsAreSavedIsKept() {
        vm.attachPerGameKeyForTest(gameKey)
        val fxaa = !vm.uiState.value.enableFxaa
        val bindings = mapOf(0 to mapOf("cross" to 96))

        // The bindings save waits for the profile file; the click lands meanwhile. The old code
        // then published its snapshot from before the click and the click disappeared.
        vm.setGamepadBindingsByPad(bindings)
        vm.setEnableFxaa(fxaa)

        awaitSettingsWork()
        val deadline = System.currentTimeMillis() + 5_000
        while (vm.uiState.value.gamepadBindingsByPad != bindings && System.currentTimeMillis() < deadline) settle()
        assertEquals(bindings, vm.uiState.value.gamepadBindingsByPad)
        assertEquals(fxaa, vm.uiState.value.enableFxaa)
        awaitSettingsWork()
        val saved = requireNotNull(PerGameSettingsRepository(app).get(gameKey))
        assertEquals(fxaa, saved.enableFxaa)
    }

    @Test fun anInterfaceChangeUndoneBeforeItIsSavedLeavesNoProfile() {
        vm.attachPerGameKeyForTest(gameKey)
        // The disk is busy, so nothing can be saved between the two clicks however slow this machine is.
        val busy = CountDownLatch(1)
        val free = CountDownLatch(1)
        val disk = thread { runBlocking { PerGameSettingsRepository(app).transaction { busy.countDown(); free.await() } } }
        busy.await()
        vm.toggleControlsVisibility()
        vm.toggleControlsVisibility()
        free.countDown()
        disk.join()

        awaitSettingsWork()
        assertFalse(vm.uiState.value.gameSettingsProfileActive)
        assertNull(PerGameSettingsRepository(app).get(gameKey))
    }

    /** Waits for the exit job (process scope) while running the main looper it may need. */
    private fun awaitExit() {
        val deadline = System.currentTimeMillis() + 15_000
        while (System.currentTimeMillis() < deadline) {
            shadowOf(Looper.getMainLooper()).idle()
            val job = EmulationExitCoordinator.inFlight
            if (job == null || job.isCompleted) break
            Thread.sleep(5)
        }
        val job = EmulationExitCoordinator.inFlight
        assertTrue("exit did not finish", job == null || job.isCompleted)
    }

    /** Runs the main looper (the ViewModel's dispatcher) until all settings work is done. */
    @Test fun turningWidescreenPatchesOffInGameNeedsNoRestart() {
        // The core now puts back what the patches wrote; the old "restart the game" toast is gone.
        vm.attachPerGameKeyForTest(gameKey)
        vm.markRunningForTest()
        vm.setEnableWidescreenPatches(true)
        awaitSettingsWork()
        assertEquals(true, PerGameSettingsRepository(app).get(gameKey)?.enableWidescreenPatches)

        vm.setEnableWidescreenPatches(false)
        awaitSettingsWork()

        assertFalse(vm.uiState.value.widescreenPatches)
        assertNull(vm.uiState.value.toastMessage)
        assertTrue(PerGameSettingsRepository(app).get(gameKey)?.enableWidescreenPatches != true)
    }

    private fun awaitSettingsWork() {
        val done = GlobalScope.async(Dispatchers.Main, start = CoroutineStart.UNDISPATCHED) { vm.awaitSettingsWork() }
        val deadline = System.currentTimeMillis() + 10_000
        while (!done.isCompleted && System.currentTimeMillis() < deadline) {
            shadowOf(Looper.getMainLooper()).idle()
            Thread.sleep(5)
        }
        assertTrue("settings work did not finish", done.isCompleted)
        settle()
    }

    private fun settle() {
        repeat(20) {
            shadowOf(Looper.getMainLooper()).idle()
            Thread.sleep(5)
        }
    }
}
