// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex

import com.sbro.emucorex.core.GameSurfaceScale
import com.sbro.emucorex.ui.theme.isDark
import com.sbro.emucorex.data.theme.ThemePackageRepository
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.ActivityInfo
import android.content.res.Configuration
import android.graphics.Color
import android.os.Bundle
import android.util.Log
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.core.splashscreen.SplashScreen.Companion.installSplashScreen
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import com.sbro.emucorex.core.AppLocaleManager
import com.sbro.emucorex.core.AppMotion
import com.sbro.emucorex.core.InterfaceScale
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.KeyboardMouseManager
import com.sbro.emucorex.core.NativeApp
import com.sbro.emucorex.core.PlayInAppReviewManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.core.TvInterfaceMode
import com.sbro.emucorex.core.TvUiPolicy
import com.sbro.emucorex.core.UiSoundManager
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.AppFontChoice
import com.sbro.emucorex.data.CustomFontRepository
import com.sbro.emucorex.data.CustomThemeConfig
import com.sbro.emucorex.navigation.AppNavigation
import com.sbro.emucorex.ps2ui.Ps2ShellHost
import com.sbro.emucorex.ui.common.GamepadUiInputRouter
import com.sbro.emucorex.ui.common.LocalGameCoverAspectRatio
import com.sbro.emucorex.ui.theme.EmuCoreXTheme
import com.sbro.emucorex.ui.theme.ThemeMode
import kotlinx.coroutines.delay
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlin.time.Duration.Companion.milliseconds

private const val TAG = "MainActivity"
private const val IN_APP_REVIEW_HOME_SETTLE_DELAY_MS = 750L

open class MainActivity : ComponentActivity() {
    protected open val launchedFromTv: Boolean = false
    private var appliedLanguageTag: String? = null
    @Volatile
    private var keepSplashVisible = true
    private var launchIntentVersion by mutableIntStateOf(0)
    private var restoredFromSavedState = false
    private var reviewRequestInFlight = false
    private var reviewRetryAfterResumeScheduled = false
    private var appliedDarkTheme = true
    private var tvUiEnabled = false
    /** The window as Android describes it, without [InterfaceScale]. */
    private var windowConfiguration = Configuration()
    private var currentOrientationLock: Int = AppPreferences.ORIENTATION_LOCK_AUTO
    private val orientationOverrides = LinkedHashMap<String, Int>()
    private val pendingOrientationClears = HashMap<String, Runnable>()
    private var lastAppliedOrientation: Int = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
    // Matches android:screenOrientation="landscape" of TvActivity in the manifest.
    private val tvBaseOrientation: Int = ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE

    override fun attachBaseContext(newBase: Context) {
        windowConfiguration = Configuration(newBase.resources.configuration)
        super.attachBaseContext(InterfaceScale.wrap(AppLocaleManager.wrap(newBase), AppPreferences(newBase).getInterfaceScaleSync()))
    }

    private fun resolveAndApplyOrientation() {
        val override = orientationOverrides.values.lastOrNull()
        if (launchedFromTv) {
            // TV keeps its manifest orientation unless a screen (emulation) explicitly asks.
            val target = override ?: tvBaseOrientation
            requestedOrientation = target
            lastAppliedOrientation = target
            return
        }
        val target = override ?: when (currentOrientationLock) {
            AppPreferences.ORIENTATION_LOCK_PORTRAIT -> ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
            AppPreferences.ORIENTATION_LOCK_LANDSCAPE -> ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
            else -> ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        }
        requestedOrientation = target
        lastAppliedOrientation = target
    }

    private fun applyOrientationLock(lock: Int) {
        currentOrientationLock = lock
        resolveAndApplyOrientation()
    }

    fun setOrientationOverride(token: String, orientation: Int) {
        pendingOrientationClears.remove(token)?.let { window.decorView.removeCallbacks(it) }
        orientationOverrides[token] = orientation
        resolveAndApplyOrientation()
    }

    /**
     * Releases an orientation override a moment later instead of immediately, so a screen that
     * hands over to another landscape screen (e.g. the PS2 shell starting a game) does not flash
     * through portrait/auto in between. Re-setting the same token cancels the pending release.
     */
    fun clearOrientationOverrideDeferred(token: String, delayMs: Long = 800L) {
        if (!orientationOverrides.containsKey(token)) return
        pendingOrientationClears.remove(token)?.let { window.decorView.removeCallbacks(it) }
        val release = Runnable {
            pendingOrientationClears.remove(token)
            if (orientationOverrides.remove(token) != null) {
                // If another screen (e.g. emulation) has taken over requestedOrientation meanwhile,
                // leave it alone; otherwise fall back to the normal lock/override.
                if (requestedOrientation == lastAppliedOrientation) {
                    resolveAndApplyOrientation()
                }
            }
        }
        pendingOrientationClears[token] = release
        window.decorView.postDelayed(release, delayMs)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        val preferences = AppPreferences(this)
        if (preferences.getProUnlockedSync()) {
            setTheme(R.style.Theme_EmuCoreX_Splash_Pro)
        }
        installSplashScreen().setKeepOnScreenCondition { keepSplashVisible }
        applyEdgeToEdge()
        super.onCreate(savedInstanceState)
        restoredFromSavedState = savedInstanceState != null

        GamepadManager.ensureInitialized(this)
        KeyboardMouseManager.ensureInitialized(this)
        KeyboardMouseManager.setPointerCaptureListener { enabled ->
            runOnUiThread { updatePointerCapture(enabled) }
        }
        window.decorView.setOnCapturedPointerListener { _, event ->
            if (event.actionMasked == MotionEvent.ACTION_SCROLL) {
                NativeApp.onHostMouseWheel(
                    event.getAxisValue(MotionEvent.AXIS_HSCROLL),
                    event.getAxisValue(MotionEvent.AXIS_VSCROLL)
                )
            }
            KeyboardMouseManager.handleCapturedPointerEvent(event)
        }
        appliedLanguageTag = preferences.getStoredLanguageTagSync()

        lifecycleScope.launch {
            preferences.languageTag
                .drop(1)
                .distinctUntilChanged()
                .collect { languageTag ->
                    if (languageTag != appliedLanguageTag) {
                        appliedLanguageTag = languageTag
                        recreate()
                    }
                }
        }

        lifecycleScope.launch {
            preferences.interfaceScale.collect { scale ->
                preferences.rememberInterfaceScale(scale)
                InterfaceScale.apply(this@MainActivity, windowConfiguration, scale)
            }
        }

        AppMotion.applyToDialogs(this)
        lifecycleScope.launch {
            preferences.animationSpeeds.collect { speeds ->
                preferences.rememberAnimationSpeeds(speeds)
                AppMotion.apply(speeds)
                AppMotion.applyToDialogs(this@MainActivity)
            }
        }

        UiSoundManager.init(applicationContext)
        lifecycleScope.launch {
            // Unrelated DataStore writes re-emit this flow; only real sound changes may re-request audio focus.
            preferences.uiSoundSettings.distinctUntilChanged().collect { UiSoundManager.applySettings(it) }
        }

        lifecycleScope.launch {
            preferences.orientationLock
                .distinctUntilChanged()
                .collect { lock ->
                    if (!launchedFromTv) {
                        applyOrientationLock(lock)
                    }
                }
        }

        lifecycleScope.launch {
            com.sbro.emucorex.core.AgeSignalsController.publishStored(preferences)
            // Once per process, after the first frames, only while resumed (Play may show a consent prompt).
            repeatOnLifecycle(Lifecycle.State.RESUMED) {
                delay(1500.milliseconds)
                com.sbro.emucorex.core.AgeSignalsController.run(
                    this@MainActivity, preferences, BuildConfig.DEBUG
                )
            }
        }

        setContent {
            val customFontRepository = remember { CustomFontRepository(applicationContext) }
            val themeMode by preferences.themeMode.collectAsState(initial = ThemeMode.SYSTEM)
            val coverStyle by preferences.coverArtStyle.collectAsState(initial = preferences.getCoverArtStyleSync())
            val customTheme by preferences.customTheme.collectAsState(initial = CustomThemeConfig.Default)
            val themePackageRepository = remember { ThemePackageRepository.getInstance(applicationContext) }
            val themePackageId by preferences.themePackageId.collectAsState(initial = null)
            val installedThemePackages by themePackageRepository.installed.collectAsState(
                initial = themePackageRepository.installedSync()
            )
            // A Store "Try on" shows an installed package for a moment without saving it.
            val tryOnPackageId by com.sbro.emucorex.ui.store.ThemeTryOn.packageId.collectAsState()
            val tryOnPackage = remember(tryOnPackageId, installedThemePackages) {
                tryOnPackageId?.let { id -> installedThemePackages.firstOrNull { it.id == id } }
            }
            val savedThemePackage = remember(themePackageId, installedThemePackages) {
                installedThemePackages.firstOrNull { it.id == themePackageId }
            }
            val themePackage = tryOnPackage ?: savedThemePackage
            val effectiveThemeMode = if (tryOnPackage != null) ThemeMode.PACKAGE else themeMode
            val fontChoice by preferences.appFontChoice.collectAsState(initial = AppFontChoice.SYSTEM)
            val appFontScale by preferences.appFontScale.collectAsState(initial = 1f)
            val customFontRevision by preferences.customFontRevision.collectAsState(initial = 0)
            val tvInterfaceMode by preferences.tvInterfaceMode.collectAsState(initial = TvInterfaceMode.AUTO)
            val tvUiEnvironment = remember(tvInterfaceMode, launchedFromTv) {
                TvUiPolicy.resolve(
                    context = applicationContext,
                    mode = tvInterfaceMode,
                    launchedFromTv = launchedFromTv
                )
            }
            var isEmulationActive by remember { mutableStateOf(false) }
            val systemDarkTheme = isSystemInDarkTheme()
            val darkTheme = effectiveThemeMode.isDark(systemDarkTheme, customTheme, themePackage)

            SideEffect {
                appliedDarkTheme = darkTheme
                applySystemBarTheme(darkTheme)
                tvUiEnabled = tvUiEnvironment.enabled
            }

            CompositionLocalProvider(
                LocalTvUiEnvironment provides tvUiEnvironment,
                LocalGameCoverAspectRatio provides
                    if (coverStyle == AppPreferences.COVER_ART_STYLE_DEFAULT) 3f / 4f else 2f / 3f
            ) {
                EmuCoreXTheme(
                    themeMode = effectiveThemeMode,
                    customTheme = customTheme,
                    themePackage = themePackage,
                    fontChoice = fontChoice,
                    fontScale = appFontScale,
                    customFontFile = customFontRepository.installedFile(),
                    customFontRevision = customFontRevision,
                    enableCrtOverlay = !isEmulationActive
                ) {
                    com.sbro.emucorex.navigation.UniformInAppBack(this@MainActivity) {
                        com.sbro.emucorex.tv.TvSupport {
                        AppNavigation(
                            launchIntentVersion = launchIntentVersion,
                            restoredFromSavedState = restoredFromSavedState,
                            onStartupReady = {
                                keepSplashVisible = false
                            },
                            onEmulationActiveChanged = {
                                isEmulationActive = it
                                UiSoundManager.setEmulationActive(it)
                            },
                            onEmulationSessionCompleted = { activePlayTimeMs ->
                                recordCompletedEmulationSession(preferences, activePlayTimeMs)
                            }
                        )
                        }
                    }
                }
            }
        }
    }

    private fun recordCompletedEmulationSession(
        preferences: AppPreferences,
        activePlayTimeMs: Long
    ) {
        val app = application as EmuCoreXApp
        app.applicationScope.launch {
            preferences.recordInAppReviewSession(activePlayTimeMs)
            withContext(Dispatchers.Main.immediate) {
                if (lifecycle.currentState == Lifecycle.State.DESTROYED) return@withContext
                lifecycleScope.launch {
                    delay(IN_APP_REVIEW_HOME_SETTLE_DELAY_MS.milliseconds)
                    awaitResumedAndAttemptInAppReview(preferences)
                }
            }
        }
    }

    private suspend fun awaitResumedAndAttemptInAppReview(preferences: AppPreferences) {
        val state = lifecycle.currentStateFlow.first { currentState ->
            currentState == Lifecycle.State.DESTROYED ||
                currentState.isAtLeast(Lifecycle.State.RESUMED)
        }
        if (state == Lifecycle.State.DESTROYED) return
        attemptInAppReview(preferences)
    }

    private suspend fun attemptInAppReview(preferences: AppPreferences) {
        if (reviewRequestInFlight) return
        if (!lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) return
        if (!PlayInAppReviewManager.canRequest(this)) return

        reviewRequestInFlight = true
        val claimedAtMs = preferences.claimInAppReviewAttempt()
        if (claimedAtMs == null) {
            reviewRequestInFlight = false
            return
        }
        if (!lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
            reviewRequestInFlight = false
            releaseReviewAttemptAndRetryWhenResumed(preferences, claimedAtMs)
            return
        }

        PlayInAppReviewManager.request(this) { result ->
            reviewRequestInFlight = false
            when (result) {
                PlayInAppReviewManager.Result.COMPLETED -> {
                    (application as EmuCoreXApp).applicationScope.launch {
                        preferences.markInAppReviewRequested(claimedAtMs)
                    }
                }
                PlayInAppReviewManager.Result.ACTIVITY_NOT_READY -> {
                    releaseReviewAttemptAndRetryWhenResumed(preferences, claimedAtMs)
                }
                PlayInAppReviewManager.Result.RETRYABLE_FAILURE -> {
                    Log.w(TAG, "In-app review failed; retry remains available after cooldown")
                }
            }
        }
    }

    private fun releaseReviewAttemptAndRetryWhenResumed(
        preferences: AppPreferences,
        claimedAtMs: Long
    ) {
        val app = application as EmuCoreXApp
        app.applicationScope.launch {
            preferences.releaseInAppReviewAttempt(claimedAtMs)
            withContext(Dispatchers.Main.immediate) {
                scheduleReviewRetryAfterResume(preferences)
            }
        }
    }

    private fun scheduleReviewRetryAfterResume(preferences: AppPreferences) {
        if (reviewRetryAfterResumeScheduled || lifecycle.currentState == Lifecycle.State.DESTROYED) return
        reviewRetryAfterResumeScheduled = true
        lifecycleScope.launch {
            try {
                val state = lifecycle.currentStateFlow.first { currentState ->
                    currentState == Lifecycle.State.DESTROYED ||
                        currentState.isAtLeast(Lifecycle.State.RESUMED)
                }
                if (state == Lifecycle.State.DESTROYED) return@launch
                delay(IN_APP_REVIEW_HOME_SETTLE_DELAY_MS.milliseconds)
                attemptInAppReview(preferences)
            } finally {
                reviewRetryAfterResumeScheduled = false
            }
        }
    }

    private fun applySystemBarTheme(darkTheme: Boolean) {
        applyEdgeToEdge()

        val controller = WindowCompat.getInsetsController(window, window.decorView)
        val useDarkIcons = !darkTheme
        controller.isAppearanceLightStatusBars = useDarkIcons
        controller.isAppearanceLightNavigationBars = useDarkIcons
        controller.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        controller.hide(WindowInsetsCompat.Type.statusBars())
    }

    override fun onStart() {
        super.onStart()
        UiSoundManager.setAppForeground(true)
    }

    override fun onStop() {
        // Keep music running across rotation/recreate (activity is momentarily stopped).
        if (!isChangingConfigurations) UiSoundManager.setAppForeground(false)
        super.onStop()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        windowConfiguration = Configuration(newConfig)
        InterfaceScale.apply(this, windowConfiguration, InterfaceScale.current)
    }

    override fun onResume() {
        super.onResume()
        UiSoundManager.refresh()
        KeyboardMouseManager.refreshConnectionState()
        window.decorView.post {
            applySystemBarTheme(appliedDarkTheme)
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            applySystemBarTheme(appliedDarkTheme)
            KeyboardMouseManager.refreshConnectionState()
            KeyboardMouseManager.refreshPointerCapture()
        } else {
            KeyboardMouseManager.releaseAll()
            updatePointerCapture(false)
        }
    }

    override fun onPause() {
        KeyboardMouseManager.releaseAll()
        updatePointerCapture(false)
        super.onPause()
    }

    override fun onDestroy() {
        KeyboardMouseManager.setPointerCaptureListener(null)
        KeyboardMouseManager.releaseAll()
        super.onDestroy()
    }

    private fun updatePointerCapture(enabled: Boolean) {
        val decorView = window.decorView
        if (enabled && hasWindowFocus()) {
            // Android would light up the whole window while it has the focus, and the game picture with it.
            decorView.defaultFocusHighlightEnabled = false
            decorView.isFocusable = true
            decorView.isFocusableInTouchMode = true
            if (!decorView.hasFocus()) decorView.requestFocus()
            if (!decorView.hasPointerCapture()) {
                decorView.post {
                    if (!isFinishing && hasWindowFocus() && !decorView.hasPointerCapture()) {
                        decorView.requestPointerCapture()
                    }
                }
            }
        } else {
            if (decorView.hasPointerCapture()) {
                decorView.releasePointerCapture()
            }
            decorView.isFocusable = false
            decorView.isFocusableInTouchMode = false
            // A remote has to find the focus where it was when a dialog or another app closes.
            if (!tvUiEnabled || decorView.isFocused) decorView.clearFocus()
        }
    }

    private fun applyEdgeToEdge() {
        window.isNavigationBarContrastEnforced = false
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.auto(
                Color.TRANSPARENT,
                Color.TRANSPARENT
            ),
            navigationBarStyle = SystemBarStyle.auto(
                Color.TRANSPARENT,
                Color.TRANSPARENT
            )
        )
    }

    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        launchIntentVersion++
    }

    @SuppressLint("RestrictedApi", "GestureBackNavigation")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val fromController = GamepadManager.isGameController(event.device)
        // The app's own screens know buttons by what is printed on them; the game mapping keeps the raw codes.
        val uiEvent = if (fromController) event.withStandardKeyCode() else event
        if (Ps2ShellHost.handleKeyEvent(uiEvent)) return true
        if (KeyboardMouseManager.handleKeyBindingCapture(event)) return true

        if (!fromController &&
            GamepadManager.isBindableInputDevice(event.device, GamepadManager.physicalKeyCode(event))
        ) {
            // Secondary controller nodes (paddles, M1/M2, Share on a keyboard-class device).
            if (GamepadManager.handleBindingCapture(event)) return true
            if (GamepadManager.isEmulationInputEnabled() && GamepadManager.handleKeyEvent(event)) return true
        }

        if (fromController) {
            if (GamepadManager.handleBindingCapture(event)) return true
            if (GamepadManager.isEmulationInputEnabled()) {
                if (GamepadUiInputRouter.handleEmulationOverlayKeyEvent(uiEvent)) return true
                if (GamepadManager.handleKeyEvent(event)) return true
            } else {
                if (GamepadUiInputRouter.handleKeyEvent(uiEvent)) return true
                if (GamepadUiInputRouter.shouldMapToPrimaryClick(uiEvent)) {
                    return super.dispatchKeyEvent(event.withKeyCode(KeyEvent.KEYCODE_DPAD_CENTER))
                }
            }
        }

        if (GamepadManager.isEmulationInputEnabled() && KeyboardMouseManager.handleKeyEvent(event)) {
            return true
        }

        if (GamepadManager.isEmulationInputEnabled() && shouldRouteHostKeyEvent(event)) {
            when (event.action) {
                KeyEvent.ACTION_DOWN -> NativeApp.onHostKeyEvent(event.keyCode, true)
                KeyEvent.ACTION_UP -> NativeApp.onHostKeyEvent(event.keyCode, false)
            }
            return true
        }

        return super.dispatchKeyEvent(event)
    }

    override fun onGenericMotionEvent(event: MotionEvent?): Boolean {
        if (event != null && Ps2ShellHost.handleMotionEvent(event)) return true
        if (event != null && GamepadManager.isGameController(event.device) && !GamepadManager.isEmulationInputEnabled()) {
            if (GamepadUiInputRouter.handleMotionEvent(event)) return true
        }
        if (event != null && GamepadManager.handleMotionEvent(event)) return true
        return super.onGenericMotionEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (KeyboardMouseManager.handleMouseBindingCapture(event)) return true
        if (GamepadManager.handleMotionBindingCapture(event)) return true
        if (GamepadManager.isEmulationInputEnabled() && handleMouseMotionEvent(event)) return true
        return super.dispatchGenericMotionEvent(event)
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (KeyboardMouseManager.handleMouseBindingCapture(event)) return true
        if (GamepadManager.isEmulationInputEnabled() && handleMouseTouchEvent(event)) return true
        return super.dispatchTouchEvent(event)
    }

    @SuppressLint("GestureBackNavigation")
    private fun shouldRouteHostKeyEvent(event: KeyEvent): Boolean {
        if (isHostPadKeyCode(event.keyCode)) return true

        val device = event.device ?: return false
        return device.supportsSource(android.view.InputDevice.SOURCE_KEYBOARD) && when (event.keyCode) {
            KeyEvent.KEYCODE_BACK,
            KeyEvent.KEYCODE_HOME,
            KeyEvent.KEYCODE_APP_SWITCH,
            KeyEvent.KEYCODE_VOLUME_UP,
            KeyEvent.KEYCODE_VOLUME_DOWN,
            KeyEvent.KEYCODE_VOLUME_MUTE,
            KeyEvent.KEYCODE_POWER -> false
            else -> true
        }
    }

    private fun isHostPadKeyCode(keyCode: Int): Boolean {
        return when (keyCode) {
            KeyEvent.KEYCODE_DPAD_UP,
            KeyEvent.KEYCODE_DPAD_RIGHT,
            KeyEvent.KEYCODE_DPAD_DOWN,
            KeyEvent.KEYCODE_DPAD_LEFT,
            KeyEvent.KEYCODE_BUTTON_Y,
            KeyEvent.KEYCODE_BUTTON_B,
            KeyEvent.KEYCODE_BUTTON_A,
            KeyEvent.KEYCODE_BUTTON_X,
            KeyEvent.KEYCODE_BUTTON_SELECT,
            KeyEvent.KEYCODE_BUTTON_START,
            KeyEvent.KEYCODE_BUTTON_L1,
            KeyEvent.KEYCODE_BUTTON_L2,
            KeyEvent.KEYCODE_BUTTON_R1,
            KeyEvent.KEYCODE_BUTTON_R2,
            KeyEvent.KEYCODE_BUTTON_THUMBL,
            KeyEvent.KEYCODE_BUTTON_THUMBR -> true
            else -> false
        }
    }

    private fun handleMouseTouchEvent(event: MotionEvent): Boolean {
        if (!isMouseEvent(event)) return false

        NativeApp.onHostMousePosition(GameSurfaceScale.toSurfaceX(event.x), GameSurfaceScale.toSurfaceY(event.y))
        val keyboardMouseHandled = KeyboardMouseManager.handleMouseButtonEvent(event) ||
            KeyboardMouseManager.handleMouseMotionEvent(event)

        return when (event.actionMasked) {
            MotionEvent.ACTION_DOWN,
            MotionEvent.ACTION_BUTTON_PRESS -> {
                dispatchPressedMouseButtons(event.buttonState, true)
                true
            }
            MotionEvent.ACTION_UP,
            MotionEvent.ACTION_BUTTON_RELEASE,
            MotionEvent.ACTION_CANCEL -> {
                dispatchPressedMouseButtons(event.buttonState, false)
                true
            }
            MotionEvent.ACTION_MOVE,
            MotionEvent.ACTION_HOVER_MOVE -> true
            else -> keyboardMouseHandled
        }
    }

    private fun handleMouseMotionEvent(event: MotionEvent): Boolean {
        if (!isMouseEvent(event)) return false

        NativeApp.onHostMousePosition(GameSurfaceScale.toSurfaceX(event.x), GameSurfaceScale.toSurfaceY(event.y))
        val keyboardMouseHandled = KeyboardMouseManager.handleMouseButtonEvent(event) ||
            KeyboardMouseManager.handleMouseWheelEvent(event) ||
            KeyboardMouseManager.handleMouseMotionEvent(event)

        if (event.actionMasked == MotionEvent.ACTION_SCROLL) {
            NativeApp.onHostMouseWheel(
                event.getAxisValue(MotionEvent.AXIS_HSCROLL),
                event.getAxisValue(MotionEvent.AXIS_VSCROLL)
            )
            return true
        }

        if (event.actionMasked == MotionEvent.ACTION_BUTTON_PRESS || event.actionMasked == MotionEvent.ACTION_BUTTON_RELEASE) {
            dispatchPressedMouseButtons(event.buttonState, event.actionMasked == MotionEvent.ACTION_BUTTON_PRESS)
            return true
        }

        return keyboardMouseHandled ||
            event.actionMasked == MotionEvent.ACTION_HOVER_MOVE ||
            event.actionMasked == MotionEvent.ACTION_MOVE
    }

    private fun dispatchPressedMouseButtons(buttonState: Int, pressed: Boolean) {
        if ((buttonState and MotionEvent.BUTTON_PRIMARY) != 0) {
            NativeApp.onHostMouseButton(MotionEvent.BUTTON_PRIMARY, pressed)
        }
        if ((buttonState and MotionEvent.BUTTON_SECONDARY) != 0) {
            NativeApp.onHostMouseButton(MotionEvent.BUTTON_SECONDARY, pressed)
        }
        if ((buttonState and MotionEvent.BUTTON_TERTIARY) != 0) {
            NativeApp.onHostMouseButton(MotionEvent.BUTTON_TERTIARY, pressed)
        }
    }

    private fun isMouseEvent(event: MotionEvent): Boolean {
        val source = event.source
        return (source and android.view.InputDevice.SOURCE_MOUSE) ==
            android.view.InputDevice.SOURCE_MOUSE ||
            (source and android.view.InputDevice.SOURCE_MOUSE_RELATIVE) ==
            android.view.InputDevice.SOURCE_MOUSE_RELATIVE
    }

    private fun KeyEvent.withStandardKeyCode(): KeyEvent =
        GamepadManager.standardKeyCode(this).let { if (it == keyCode) this else withKeyCode(it) }

    private fun KeyEvent.withKeyCode(keyCode: Int): KeyEvent {
        return KeyEvent(
            downTime,
            eventTime,
            action,
            keyCode,
            repeatCount,
            metaState,
            deviceId,
            scanCode,
            flags,
            source
        )
    }
}
