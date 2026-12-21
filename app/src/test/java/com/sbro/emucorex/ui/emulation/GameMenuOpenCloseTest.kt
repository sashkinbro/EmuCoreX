package com.sbro.emucorex.ui.emulation

import android.app.Application
import android.os.Looper
import com.google.firebase.FirebaseApp
import com.google.firebase.FirebaseOptions
import com.sbro.emucorex.core.utils.RetroAchievementsLiveStateManager
import org.junit.After
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

/**
 * Plan F1/F2: outside Hardcore the menu opens in the frame of the tap, with no hop to a worker
 * thread and back. In Hardcore the pause limit is still asked before the game pauses.
 */
@RunWith(RobolectricTestRunner::class)
@Config(manifest = Config.NONE, sdk = [35])
class GameMenuOpenCloseTest {
    private lateinit var vm: EmulationViewModel

    @Before fun setUp() {
        val app: Application = RuntimeEnvironment.getApplication()
        if (FirebaseApp.getApps(app).isEmpty()) {
            FirebaseApp.initializeApp(app, FirebaseOptions.Builder()
                .setApplicationId("1:1:android:1").setProjectId("emucorex-test").setApiKey("test-key").build())
        }
        RetroAchievementsLiveStateManager.onHardcoreModeChanged(false)
        vm = EmulationViewModel(app)
        settle()
    }

    @After fun tearDown() {
        RetroAchievementsLiveStateManager.onHardcoreModeChanged(false)
    }

    @Test fun outsideHardcoreTheMenuOpensInTheSameFrame() {
        assertFalse(vm.uiState.value.showMenu)
        assertFalse(vm.uiState.value.isPaused)

        vm.toggleMenu()

        // No looper turn: the panel can start animating in this very frame.
        assertTrue(vm.uiState.value.showMenu)
        assertTrue(vm.uiState.value.isPaused)
    }

    @Test fun outsideHardcorePauseIsImmediateToo() {
        vm.togglePause()
        assertTrue(vm.uiState.value.isPaused)
    }

    @Test fun inHardcoreThePauseLimitIsAskedFirst() {
        RetroAchievementsLiveStateManager.onHardcoreModeChanged(true)

        vm.toggleMenu()

        // The limit is asked off the main thread: nothing opens before the answer.
        assertFalse(vm.uiState.value.showMenu)
        val deadline = System.currentTimeMillis() + 5_000
        while (!vm.uiState.value.showMenu && System.currentTimeMillis() < deadline) settle()
        // No core is running here, so the answer is "may pause".
        assertTrue(vm.uiState.value.showMenu)
    }

    @Test fun closingKeepsTheMenuStateImmediate() {
        vm.toggleMenu()
        vm.toggleMenu()
        // The menu leaves at once; only the core's resume waits for the exit animation.
        assertFalse(vm.uiState.value.showMenu)
        assertFalse(vm.uiState.value.isPaused)
    }

    private fun settle() {
        repeat(20) {
            shadowOf(Looper.getMainLooper()).idle()
            Thread.sleep(5)
        }
    }
}
