// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.navigation

import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.ui.home.HomeSwipeArea
import com.sbro.emucorex.data.DrawerItemId
import com.sbro.emucorex.data.HomeSwipes
import com.sbro.emucorex.tv.TvUnderPage
import android.net.Uri
import android.util.Log
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.EnterTransition
import androidx.compose.animation.ExitTransition
import androidx.compose.animation.SizeTransform
import androidx.compose.animation.core.EaseIn
import androidx.compose.animation.core.EaseOut
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.toMutableStateList
import androidx.compose.runtime.withFrameNanos
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.navigation.NavDestination.Companion.hasRoute
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.NavBackStackEntry
import androidx.navigation.NavGraphBuilder
import com.sbro.emucorex.tv.TvPage
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import androidx.navigation.toRoute
import com.sbro.emucorex.R
import com.sbro.emucorex.core.AppMotion
import com.sbro.emucorex.core.BiosValidator
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.core.GameLaunchShortcut
import com.sbro.emucorex.core.GpuDriverManager
import com.sbro.emucorex.core.MotionKind
import com.sbro.emucorex.core.SetupValidator
import com.sbro.emucorex.core.StorageAccess
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.PerGameSettingsRepository
import com.sbro.emucorex.data.SaveStateRepository
import com.sbro.emucorex.ui.achievements.AccountUnlockedAchievementsScreen
import com.sbro.emucorex.ui.achievements.AchievementsHubScreen
import com.sbro.emucorex.ui.achievements.GameAchievementsScreen
import com.sbro.emucorex.ui.catalog.CatalogSearchScreen
import com.sbro.emucorex.ui.cheats.CheatManagerScreen
import com.sbro.emucorex.ui.controls.TouchControlCreatorScreen
import com.sbro.emucorex.ui.detail.GameDetailScreen
import com.sbro.emucorex.ui.discord.DiscordScreen
import com.sbro.emucorex.ui.emulation.EmulationScreen
import com.sbro.emucorex.ui.formats.SupportedFormatsScreen
import com.sbro.emucorex.ui.feedback.FeedbackScreen
import com.sbro.emucorex.ui.projects.OurProjectsScreen
import com.sbro.emucorex.ui.store.LocalOpenStore
import com.sbro.emucorex.ui.store.StoreInstalledScreen
import com.sbro.emucorex.ui.store.StoreItemScreen
import com.sbro.emucorex.ui.gamedb.GameDbBrowserScreen
import com.sbro.emucorex.ui.home.HomeScreen
import com.sbro.emucorex.ui.hub.HubScreen
import com.sbro.emucorex.ui.hub.detail.HubDetailScreen
import com.sbro.emucorex.ui.files.FileManagerScreen
import com.sbro.emucorex.ui.memorycards.MemoryCardManagerScreen
import com.sbro.emucorex.ui.memorycards.MemoryCardSavesScreen
import com.sbro.emucorex.ui.onboarding.OnboardingScreen
import com.sbro.emucorex.ui.common.ProReminderHost
import com.sbro.emucorex.ui.profile.ProfileScreen
import com.sbro.emucorex.ui.playtime.PlayTimeFocus
import com.sbro.emucorex.ui.playtime.PlayTimeScreen
import com.sbro.emucorex.ui.saves.SaveManagerScreen
import com.sbro.emucorex.ui.settings.LanguageSettingsScreen
import com.sbro.emucorex.ui.settings.ControlsLayoutEditorHostScreen
import com.sbro.emucorex.ui.settings.PerGameSettingsManagerScreen
import com.sbro.emucorex.ui.settings.SettingsScreen
import com.sbro.emucorex.ui.settings.SettingsViewModel
import com.sbro.emucorex.ui.settings.FrameGenerationScreen
import com.sbro.emucorex.ui.settings.EeOpcodeScreen
import com.sbro.emucorex.ui.settings.IopOpcodeScreen
import com.sbro.emucorex.ui.settings.Vu0OpcodeScreen
import com.sbro.emucorex.ui.settings.Vu1OpcodeScreen
import com.sbro.emucorex.ui.textures.TextureManagerScreen
import com.sbro.emucorex.ui.theme.ThemeManagerScreen
import com.sbro.emucorex.ui.common.PremiumLoadingAnimation
import com.sbro.emucorex.ui.common.ProvideGamepadUiNavigation
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.ui.Alignment
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.serialization.Serializable

@Serializable
object HomeRoute

@Serializable
data class GameDetailRoute(val catalogGameId: Long)

@Serializable
data class EmulationRoute(
    val gamePath: String? = null,
    val saveSlot: Int? = null,
    val bootBios: Boolean = false,
    val bootSmokeProbe: Boolean = false,
    val autotestMode: Boolean = false,
    val enableEeRecompiler: Boolean? = null,
    val enableIopRecompiler: Boolean? = null,
    val enableVu0Recompiler: Boolean? = null,
    val enableVu1Recompiler: Boolean? = null,
    val enableFastmem: Boolean? = null,
    val enableMtvu: Boolean? = null,
    val enableIopThread: Boolean? = null,
    val enableVUAot: Boolean? = null,
    val enableGsBackThread: Boolean? = null,
    val renderer: Int? = null,
    val gsDumpFrames: Int? = null,
    val gsDumpDelayMs: Int? = null,
    val exitAppOnExit: Boolean = false,
    val vu0FamilyMask: Int? = null,
    val vu1FamilyMask: Int? = null
)

internal fun EmulationRoute.isMeaningfulReviewSession(): Boolean =
    !bootBios &&
        !bootSmokeProbe &&
        !autotestMode &&
        !exitAppOnExit &&
        !gamePath.isNullOrBlank()

@Serializable
data class SettingsRoute(val tab: String = "general")


@Serializable
object EeOpcodeFamiliesRoute

@Serializable
object IopOpcodeFamiliesRoute

@Serializable
object Vu0OpcodeFamiliesRoute

@Serializable
object Vu1OpcodeFamiliesRoute

@Serializable
object LanguageSettingsRoute

@Serializable
object ThemeManagerRoute

@Serializable
object TouchControlCreatorRoute

@Serializable
object OnboardingRoute

@Serializable
object CatalogSearchRoute

@Serializable
data class HubRoute(val tab: String? = null, val storeTab: String? = null)

@Serializable
object SupportedFormatsRoute

@Serializable
object DiscordRoute

@Serializable
data class SaveManagerRoute(
    val gamePath: String? = null,
    val gameTitle: String? = null,
    val gameSerial: String? = null
)

@Serializable
object MemoryCardManagerRoute

@Serializable
data class MemoryCardSavesRoute(val card: String)

@Serializable
object FileManagerRoute

@Serializable
data class GpuDriverSettingsRoute(val gamePath: String? = null)

@Serializable
object FrameGenerationSettingsRoute

@Serializable
data class GameDbBrowserRoute(val query: String? = null)

@Serializable
object TextureManagerRoute

@Serializable
object CheatManagerRoute

@Serializable
object AchievementsRoute

@Serializable
object ProfileRoute

@Serializable
data class PlayTimeRoute(
    val gamePath: String? = null,
    val gameSerial: String? = null,
    val gameTitle: String? = null
)

@Serializable
object FeedbackRoute

@Serializable
object ProjectsRoute

@Serializable
data class StoreItemRoute(val id: String)

@Serializable
object StoreInstalledRoute

@Serializable
object AccountUnlockedAchievementsRoute

@Serializable
data class GameSettingsManagerRoute(val gamePath: String? = null)

@Serializable
data class ControlsLayoutEditorRoute(
    val gamePath: String? = null,
    val gameTitle: String? = null,
    val gameSerial: String? = null
)

@Serializable
data class GameAchievementsRoute(val gamePath: String, val gameTitle: String? = null)

internal enum class StartupDestination {
    HOME,
    ONBOARDING
}

internal fun shouldReleaseStartupSplash(destination: StartupDestination?): Boolean = destination != null

private const val TAG = "AppNavigation"

private fun screenMillis(usual: Int): Int = AppMotion.millis(MotionKind.SCREENS, usual)

private fun appScreenEnterTransition(): EnterTransition = appScreenPopEnterTransition()

private fun appScreenExitTransition(): ExitTransition = ExitTransition.None

private fun appScreenPopEnterTransition(): EnterTransition {
    return fadeIn(animationSpec = tween(screenMillis(260), delayMillis = screenMillis(70), easing = EaseOut)) +
        scaleIn(initialScale = 0.96f, animationSpec = tween(screenMillis(260), delayMillis = screenMillis(70), easing = EaseOut))
}

private fun appScreenPopExitTransition(): ExitTransition {
    return fadeOut(animationSpec = tween(screenMillis(110), easing = EaseIn)) +
        scaleOut(targetScale = 1.0f, animationSpec = tween(screenMillis(110), easing = EaseIn))
}

@Composable
fun AppNavigation(
    launchIntentVersion: Int = 0,
    restoredFromSavedState: Boolean = false,
    onStartupReady: () -> Unit = {},
    onEmulationSessionCompleted: (activePlayTimeMs: Long) -> Unit = {},
    onEmulationActiveChanged: (Boolean) -> Unit = {}
) {
    val context = LocalContext.current
    val activity = context as? ComponentActivity
    val preferences = remember(context) { AppPreferences(context) }
    val saveStateRepository = SaveStateRepository(context)
    val startupDestination by produceState<StartupDestination?>(
        initialValue = null,
        key1 = preferences,
        key2 = launchIntentVersion
    ) {
        val launchRequest = GameLaunchShortcut.parseLaunchRequest(activity?.intent)
        if (launchRequest?.autotestMode == true) {
            Log.i(TAG, "Startup destination forced HOME for autotest launch path=${launchRequest.gamePath}")
            value = StartupDestination.HOME
            return@produceState
        }
        value = combine(
            preferences.onboardingCompleted,
            preferences.biosPath,
            preferences.gamePaths
        ) { onboardingCompleted, biosPath, gamePaths ->
            val (hasUsableBios, hasGameFolder) = withContext(Dispatchers.IO) {
                BiosValidator.hasUsableBiosFiles(context, biosPath) to
                    SetupValidator.isAnyGameFolderPresentForStartup(context, gamePaths)
            }
            // Completed setups always land on Home. Removable/FUSE storage can
            // be briefly unavailable while the device is still booting, and
            // relaunching onboarding in that window makes a configured BIOS or
            // library look lost. Home already has targeted recovery cards for
            // missing/inaccessible paths.
            val shouldOpenHome = onboardingCompleted
            Log.i(
                TAG,
                "Startup destination onboarding=$onboardingCompleted bios=$hasUsableBios gameFolder=$hasGameFolder launch=${launchRequest != null}"
            )
            if (shouldOpenHome) StartupDestination.HOME else StartupDestination.ONBOARDING
        }.first()
    }
    if (startupDestination == null) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(MaterialTheme.colorScheme.background),
            contentAlignment = Alignment.Center
        )
        {
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(24.dp)
            ) {
                PremiumLoadingAnimation(size = 80.dp)
            }
        }
        return
    }

    LaunchedEffect(startupDestination) {
        if (!shouldReleaseStartupSplash(startupDestination)) return@LaunchedEffect
        // Keep the platform splash above the first fully composed destination frame.
        withFrameNanos { }
        withFrameNanos { }
        onStartupReady()
    }

    val navController = rememberNavController()
    val currentBackStackEntry by navController.currentBackStackEntryAsState()
    LaunchedEffect(currentBackStackEntry?.destination) {
        onEmulationActiveChanged(currentBackStackEntry?.destination?.hasRoute<EmulationRoute>() == true)
    }
    val settingsViewModel: SettingsViewModel = viewModel()
    val settingsUiState by settingsViewModel.uiState.collectAsState()
    val scope = rememberCoroutineScope()
    var homeDrawerEnabled by remember { mutableStateOf(true) }
    var blockRestoredEmulationRoute by remember(restoredFromSavedState) {
        mutableStateOf(restoredFromSavedState)
    }
    val unsupportedGameImageMessage = stringResource(R.string.shell_launch_game_unsupported)
    val continueUnavailableMessage = stringResource(R.string.home_game_menu_continue_unavailable)
    LaunchedEffect(currentBackStackEntry?.destination, restoredFromSavedState) {
        if (!restoredFromSavedState) return@LaunchedEffect
        val destination = currentBackStackEntry?.destination ?: return@LaunchedEffect
        if (!destination.hasRoute<EmulationRoute>()) {
            blockRestoredEmulationRoute = false
        }
    }
    val launchGamePicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            val rawPath = uri.toString()
            val displayName = withContext(Dispatchers.IO) {
                StorageAccess.takePersistableReadPermission(context, uri)
                DocumentPathResolver.getDisplayName(context, rawPath)
            }
            if (!isSupportedGameImage(displayName)) {
                Toast.makeText(context, unsupportedGameImageMessage, Toast.LENGTH_SHORT).show()
                return@launch
            }
            navController.navigate(EmulationRoute(gamePath = rawPath)) {
                launchSingleTop = true
            }
        }
    }
    val startDestination = when (startupDestination) {
        StartupDestination.ONBOARDING -> OnboardingRoute
        StartupDestination.HOME -> HomeRoute
        else -> {}
    }
    val navigateGameSettingsManager: () -> Unit = {
        navController.navigate(GameSettingsManagerRoute()) {
            launchSingleTop = true
        }
    }
    val navigateDataTransfer: () -> Unit = {
        navController.navigate(SettingsRoute(tab = "data_transfer")) {
            launchSingleTop = true
        }
    }
    val navigateMemoryCardManager: () -> Unit = {
        navController.navigate(MemoryCardManagerRoute) {
            launchSingleTop = true
        }
    }
    val navigateFileManager: () -> Unit = {
        navController.navigate(FileManagerRoute) {
            launchSingleTop = true
        }
    }
    val navigateTextureManager: () -> Unit = {
        navController.navigate(TextureManagerRoute) {
            launchSingleTop = true
        }
    }
    val navigateCheatManager: () -> Unit = {
        navController.navigate(CheatManagerRoute) {
            launchSingleTop = true
        }
    }
    val navigateProfile: () -> Unit = {
        navController.navigate(ProfileRoute) {
            launchSingleTop = true
        }
    }
    val navigatePlayTime: () -> Unit = {
        navController.navigate(PlayTimeRoute()) {
            launchSingleTop = true
        }
    }
    val navigateDiscord: () -> Unit = {
        navController.navigate(DiscordRoute) {
            launchSingleTop = true
        }
    }
    val navigateFeedback: () -> Unit = {
        navController.navigate(FeedbackRoute) {
            launchSingleTop = true
        }
    }
    val navigateProjects: () -> Unit = {
        navController.navigate(ProjectsRoute) {
            launchSingleTop = true
        }
    }
    val navigateHub: () -> Unit = {
        navController.navigate(HubRoute()) {
            launchSingleTop = true
        }
    }
    // The drawer\'s PS2 mode: the library as the 3D cover carousel, shown at once.
    val openPs2Mode: () -> Unit = {
        scope.launch { preferences.setHomeLibraryViewMode(AppPreferences.HOME_LIBRARY_VIEW_MODE_SHELL) }
        navController.navigate(HomeRoute) {
            launchSingleTop = true
            popUpTo(HomeRoute) { inclusive = false }
        }
    }
    val launchGamePickerAction: () -> Unit = {
        launchGamePicker.launch(arrayOf("*/*"))
    }
    // Setup survives the reset (see AppPreferences.resetAllSettings), so the library is the right place to land.
    val resetAllSettingsAndOpenOnboarding: () -> Unit = {
        scope.launch {
            preferences.resetAllSettings()
            navController.navigate(HomeRoute) {
                launchSingleTop = true
                popUpTo(navController.graph.id) { inclusive = true }
            }
        }
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
    ) {
        val backDispatcher = activity?.onBackPressedDispatcher
        ProvideGamepadUiNavigation(
            enabled = true,
            // The same as the system back button, so an open article, panel or section closes first.
            onBack = {
                backDispatcher?.onBackPressed()
                backDispatcher != null
            }
        )
        ProReminderHost(
            isHomeVisible = currentBackStackEntry?.destination?.hasRoute<HomeRoute>() == true
        )
        NavHost(
            navController = navController,
            startDestination = startDestination,
            modifier = Modifier
                .fillMaxSize()
                .background(MaterialTheme.colorScheme.background),
            enterTransition = { appScreenEnterTransition() },
            exitTransition = { appScreenExitTransition() },
            popEnterTransition = { appScreenPopEnterTransition() },
            popExitTransition = { appScreenPopExitTransition() },
            sizeTransform = { SizeTransform(clip = false) }
        ) {
            composable<OnboardingRoute> {
                OnboardingScreen(
                    onComplete = {
                        navController.navigate(HomeRoute) {
                            popUpTo(OnboardingRoute) { inclusive = true }
                        }
                    }
                )
            }

            composable<HomeRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Home,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    drawerEnabled = homeDrawerEnabled,
                    onNavigateHome = { },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                        onNavigateProfile = navigateProfile,
                        onNavigatePlayTime = navigatePlayTime,
                        onNavigateDiscord = navigateDiscord,
                        onNavigateFeedback = navigateFeedback,
                        onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onLaunchGame = launchGamePickerAction,
                    onLaunchBios = {
                        navController.navigate(EmulationRoute(bootBios = true)) {
                            launchSingleTop = true
                        }
                    },
                    onOpenPs2Mode = openPs2Mode
                ) { openDrawer ->
                    val swipes by remember(preferences) { preferences.homeSwipes }.collectAsState(initial = HomeSwipes())
                    val tvUi = LocalTvUiEnvironment.current.enabled
                    val swiped = { target: DrawerItemId? ->
                        when (target) {
                            DrawerItemId.APP_SETTINGS -> ({ navController.navigate(SettingsRoute()) { launchSingleTop = true } })
                            DrawerItemId.PS2_MODE -> openPs2Mode
                            DrawerItemId.GAME_SETTINGS -> navigateGameSettingsManager
                            DrawerItemId.HUB -> navigateHub
                            DrawerItemId.CATALOG_SEARCH -> ({ navController.navigate(CatalogSearchRoute) { launchSingleTop = true } })
                            DrawerItemId.ACHIEVEMENTS -> ({ navController.navigate(AchievementsRoute) { launchSingleTop = true } })
                            DrawerItemId.PLAY_TIME -> navigatePlayTime
                            DrawerItemId.SAVE_STATES -> ({ navController.navigate(SaveManagerRoute()) { launchSingleTop = true } })
                            DrawerItemId.MEMORY_CARDS -> navigateMemoryCardManager
                            DrawerItemId.TEXTURE_MANAGER -> navigateTextureManager
                            DrawerItemId.CHEAT_MANAGER -> navigateCheatManager
                            DrawerItemId.PROFILE -> navigateProfile
                            else -> null
                        }.takeIf { swipes.on && homeDrawerEnabled && !tvUi }
                    }
                    HomeSwipeArea(onLeft = swiped(swipes.left), onRight = swiped(swipes.right), drawer = openDrawer != null) {
                        HomeScreen(
                            onGameClick = { game ->
                                navController.navigate(EmulationRoute(gamePath = game.path)) {
                                    launchSingleTop = true
                                }
                            },
                            onContinueGame = { game ->
                                val saveSlot = saveStateRepository.findLatestSlot(game.path, game.serial)
                                if (saveSlot == null) {
                                    Toast.makeText(context, continueUnavailableMessage, Toast.LENGTH_SHORT).show()
                                    return@HomeScreen
                                }
                                navController.navigate(EmulationRoute(gamePath = game.path, saveSlot = saveSlot)) {
                                    launchSingleTop = true
                                }
                            },
                            onLoadSaveClick = { game ->
                                navController.navigate(
                                    SaveManagerRoute(
                                        gamePath = game.path,
                                        gameTitle = game.title,
                                        gameSerial = game.serial
                                    )
                                ) {
                                    launchSingleTop = true
                                }
                            },
                            onManageGameClick = { game ->
                                navController.navigate(GameSettingsManagerRoute(gamePath = game.path)) {
                                    launchSingleTop = true
                                }
                            },
                            onCreateShortcutClick = { game ->
                                GameLaunchShortcut.requestPinnedShortcut(context, game)
                            },
                            onOpenGameDbClick = { game ->
                                navController.navigate(
                                    GameDbBrowserRoute(query = game.serial?.takeIf { it.isNotBlank() } ?: game.title)
                                ) {
                                    launchSingleTop = true
                                }
                            },
                            onOpenPlayTimeClick = { game ->
                                navController.navigate(
                                    PlayTimeRoute(gamePath = game.path, gameSerial = game.serial, gameTitle = game.title)
                                ) {
                                    launchSingleTop = true
                                }
                            },
                            onGamePathClick = { gamePath ->
                                navController.navigate(EmulationRoute(gamePath = gamePath)) {
                                    launchSingleTop = true
                                }
                            },
                            onSaveSelected = { gamePath, saveSlot ->
                                navController.navigate(EmulationRoute(gamePath = gamePath, saveSlot = saveSlot)) {
                                    launchSingleTop = true
                                }
                            },
                            onMenuClick = openDrawer,
                            onOpenProSettings = {
                                navController.navigate(SettingsRoute(tab = "pro")) {
                                    launchSingleTop = true
                                }
                            },
                            onShelfModeChanged = { isShelfMode ->
                                homeDrawerEnabled = !isShelfMode
                            }
                        )
                    }
                }
            }

            page<GameDetailRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<GameDetailRoute>()
                GameDetailScreen(
                    catalogGameId = route.catalogGameId,
                    onBackClick = { navController.popBackStack() }
                )
            }

            composable<CatalogSearchRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Search,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = { },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    CatalogSearchScreen(
                        onGameClick = { igdbId ->
                            navController.navigate(GameDetailRoute(catalogGameId = igdbId)) {
                                launchSingleTop = true
                            }
                        },
                        onBackClick = { navController.popBackStack() }
                    )
                }
            }

            composable<HubRoute> { hubBackStackEntry ->
                val hubRoute = hubBackStackEntry.toRoute<HubRoute>()
                val detailBackStack = rememberSaveable(
                    saver = listSaver(
                        save = { it.toList() },
                        restore = { it.toMutableStateList() }
                    )
                ) {
                    mutableStateListOf<String>()
                }
                val closeDetail = {
                    if (detailBackStack.isNotEmpty()) detailBackStack.removeAt(detailBackStack.lastIndex)
                }
                val openDetail: (String) -> Unit = { contentId ->
                    if (detailBackStack.lastOrNull() != contentId) detailBackStack.add(contentId)
                }

                BackHandler(enabled = detailBackStack.isNotEmpty(), onBack = closeDetail)

                Box(modifier = Modifier.fillMaxSize()) {
                    TvUnderPage(covered = detailBackStack.isNotEmpty()) {
                    AdaptiveShell(
                        selected = PrimaryDestination.Hub,
                        isProUnlocked = settingsUiState.isProUnlocked,
                        onNavigateHome = {
                            navController.navigate(HomeRoute) {
                                launchSingleTop = true
                                popUpTo(HomeRoute) { inclusive = false }
                            }
                        },
                        onNavigateSearch = {
                            navController.navigate(CatalogSearchRoute) {
                                launchSingleTop = true
                            }
                        },
                        onNavigateHub = { },
                        onNavigateFormats = {
                            navController.navigate(SupportedFormatsRoute) {
                                launchSingleTop = true
                            }
                        },
                        onNavigateSettings = {
                            navController.navigate(SettingsRoute()) {
                                launchSingleTop = true
                            }
                        },
                        onNavigateAchievements = {
                            navController.navigate(AchievementsRoute) {
                                launchSingleTop = true
                            }
                        },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                        onNavigateGameSettingsManager = navigateGameSettingsManager,
                        onNavigateDataTransfer = navigateDataTransfer,
                        onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                        onNavigateSaveManager = {
                            navController.navigate(SaveManagerRoute()) {
                                launchSingleTop = true
                            }
                        },
                        onNavigateMemoryCardManager = navigateMemoryCardManager,
                        onNavigateTextureManager = navigateTextureManager,
                        onNavigateCheatManager = navigateCheatManager,
                        onBackClick = { navController.popBackStack() },
                        onLaunchGame = launchGamePickerAction,
                        onLaunchBios = {
                            navController.navigate(EmulationRoute(bootBios = true)) {
                                launchSingleTop = true
                            }
                        },
                        onOpenPs2Mode = openPs2Mode
                    ) {
                        HubScreen(
                            onBackClick = { navController.popBackStack() },
                            onOpenArticle = openDetail,
                            onOpenStoreItem = { id ->
                                navController.navigate(StoreItemRoute(id)) {
                                    launchSingleTop = true
                                }
                            },
                            onOpenInstalled = {
                                navController.navigate(StoreInstalledRoute) {
                                    launchSingleTop = true
                                }
                            },
                            initialTab = hubRoute.tab,
                            initialStoreTab = hubRoute.storeTab,
                            backEnabled = detailBackStack.isEmpty()
                        )
                    }
                    }

                    AnimatedVisibility(
                        visible = detailBackStack.isNotEmpty(),
                        enter = slideInHorizontally(
                            animationSpec = tween(screenMillis(260), easing = EaseOut),
                            initialOffsetX = { it / 5 }
                        ) + fadeIn(animationSpec = tween(screenMillis(180))),
                        exit = slideOutHorizontally(
                            animationSpec = tween(screenMillis(220), easing = EaseIn),
                            targetOffsetX = { it / 5 }
                        ) + fadeOut(animationSpec = tween(screenMillis(180)))
                    ) {
                        detailBackStack.lastOrNull()?.let { contentId ->
                            TvPage {
                                HubDetailScreen(
                                    contentId = contentId,
                                    onBackClick = closeDetail,
                                    onOpenArticle = openDetail
                                )
                            }
                        }
                    }
                }
            }

            composable<EmulationRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<EmulationRoute>()
                EmulationScreen(
                    gamePath = route.gamePath,
                    bootToBios = route.bootBios,
                    bootSmokeProbe = route.bootSmokeProbe,
                    saveSlot = route.saveSlot,
                    autotestMode = route.autotestMode,
                    enableEeRecompilerOverride = route.enableEeRecompiler,
                    enableIopRecompilerOverride = route.enableIopRecompiler,
                    enableVu0RecompilerOverride = route.enableVu0Recompiler,
                    enableVu1RecompilerOverride = route.enableVu1Recompiler,
                    enableFastmemOverride = route.enableFastmem,
                    enableMtvuOverride = route.enableMtvu,
                    enableIopThreadOverride = route.enableIopThread,
                    enableVUAotOverride = route.enableVUAot,
                    enableGsBackThreadOverride = route.enableGsBackThread,
                    rendererOverride = route.renderer,
                    gsDumpFrames = route.gsDumpFrames,
                    gsDumpDelayMs = route.gsDumpDelayMs,
                    vu0FamilyMaskOverride = route.vu0FamilyMask,
                    vu1FamilyMaskOverride = route.vu1FamilyMask,
                    restoredAfterProcessDeath = blockRestoredEmulationRoute,
                    onExit = { activePlayTimeMs ->
                        if (route.exitAppOnExit) {
                            activity?.finishAndRemoveTask()
                        } else {
                            if (!navController.popBackStack(HomeRoute, inclusive = false)) {
                                navController.navigate(HomeRoute) {
                                    launchSingleTop = true
                                    popUpTo(navController.graph.startDestinationId) { inclusive = false }
                                }
                            }
                            if (route.isMeaningfulReviewSession()) {
                                onEmulationSessionCompleted(activePlayTimeMs)
                            }
                        }
                    }
                )
            }

            composable<SupportedFormatsRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Formats,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = { },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    SupportedFormatsScreen(
                        onBackClick = { navController.popBackStack() }
                    )
                }
            }

            composable<DiscordRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Discord,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) { launchSingleTop = true }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) { launchSingleTop = true }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) { launchSingleTop = true }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) { launchSingleTop = true }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = { },
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    DiscordScreen(onBackClick = { navController.popBackStack() })
                }
            }

            composable<SettingsRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<SettingsRoute>()
                AdaptiveShell(
                    selected = PrimaryDestination.Settings,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = { },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    CompositionLocalProvider(
                        LocalOpenStore provides { tab ->
                            navController.navigate(HubRoute(tab = "store", storeTab = tab)) {
                                launchSingleTop = true
                            }
                        }
                    ) {
                    SettingsScreen(
                        initialTab = route.tab,
                        onBackClick = { navController.popBackStack() },
                        onOpenMemoryCardManager = navigateMemoryCardManager,
                        onOpenFileManager = navigateFileManager,
                        onOpenLanguageScreen = {
                            navController.navigate(LanguageSettingsRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenGpuDriverManager = {
                            navController.navigate(GpuDriverSettingsRoute()) {
                                launchSingleTop = true
                            }
                        },
                        onOpenFrameGeneration = {
                            navController.navigate(FrameGenerationSettingsRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenGameDbBrowser = {
                            navController.navigate(GameDbBrowserRoute()) {
                                launchSingleTop = true
                            }
                        },
                        onOpenControlsLayoutEditor = {
                            navController.navigate(ControlsLayoutEditorRoute()) {
                                launchSingleTop = true
                            }
                        },
                        onOpenThemeManager = {
                            navController.navigate(ThemeManagerRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenTouchControlCreator = {
                            navController.navigate(TouchControlCreatorRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenEeOpcodeFamilies = {
                            navController.navigate(EeOpcodeFamiliesRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenIopOpcodeFamilies = {
                            navController.navigate(IopOpcodeFamiliesRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenVu0OpcodeFamilies = {
                            navController.navigate(Vu0OpcodeFamiliesRoute) {
                                launchSingleTop = true
                            }
                        },
                        onOpenVu1OpcodeFamilies = {
                            navController.navigate(Vu1OpcodeFamiliesRoute) {
                                launchSingleTop = true
                            }
                        },
                        viewModel = settingsViewModel
                    )
                    }
                }
            }

            page<EeOpcodeFamiliesRoute> {
                EeOpcodeScreen(
                    onBackClick = { navController.popBackStack() },
                    viewModel = settingsViewModel
                )
            }

            page<IopOpcodeFamiliesRoute> {
                IopOpcodeScreen(
                    onBackClick = { navController.popBackStack() },
                    viewModel = settingsViewModel
                )
            }

            page<Vu0OpcodeFamiliesRoute> {
                Vu0OpcodeScreen(
                    onBackClick = { navController.popBackStack() },
                    viewModel = settingsViewModel
                )
            }

            page<Vu1OpcodeFamiliesRoute> {
                Vu1OpcodeScreen(
                    onBackClick = { navController.popBackStack() },
                    viewModel = settingsViewModel
                )
            }

            page<LanguageSettingsRoute> {
                LanguageSettingsScreen(
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<ThemeManagerRoute> {
                if (!settingsUiState.isLoaded) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .background(MaterialTheme.colorScheme.background),
                        contentAlignment = Alignment.Center
                    ) {
                        PremiumLoadingAnimation()
                    }
                } else {
                    ThemeManagerScreen(
                        initialLibrary = settingsUiState.customThemeLibrary,
                        isProUnlocked = settingsUiState.isProUnlocked,
                        onPurchasePro = {
                            (context as? ComponentActivity)?.let(settingsViewModel::purchasePro)
                        },
                        onSave = { library ->
                            settingsViewModel.saveCustomThemeLibrary(library, activate = false)
                        },
                        onApply = { library ->
                            settingsViewModel.saveCustomThemeLibrary(library, activate = true)
                        },
                        onBackClick = { navController.popBackStack() }
                    )
                }
            }

            page<TouchControlCreatorRoute> {
                if (!settingsUiState.isLoaded) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .background(MaterialTheme.colorScheme.background),
                        contentAlignment = Alignment.Center
                    ) {
                        PremiumLoadingAnimation()
                    }
                } else {
                    TouchControlCreatorScreen(
                        initialLibrary = settingsUiState.customTouchControls,
                        isProUnlocked = settingsUiState.isProUnlocked,
                        onPurchasePro = {
                            (context as? ComponentActivity)?.let(settingsViewModel::purchasePro)
                        },
                        onSave = settingsViewModel::saveCustomTouchControls,
                        onBackClick = { navController.popBackStack() }
                    )
                }
            }

            page<GpuDriverSettingsRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<GpuDriverSettingsRoute>()
                val context = LocalContext.current
                val perGameRepository = remember(context) { PerGameSettingsRepository(context) }
                val gpuDriverManager = remember(context) { GpuDriverManager(context) }
                val perGameProfile = remember(route.gamePath) {
                    route.gamePath?.let(perGameRepository::get)
                }
                var perGameDriverPath by remember(route.gamePath) {
                    mutableStateOf(
                        perGameProfile
                            ?.takeIf { it.gpuDriverType == 1 }
                            ?.customDriverPath
                    )
                }
                com.sbro.emucorex.ui.settings.GpuDriverScreen(
                    onBackClick = { navController.popBackStack() },
                    selectedDriverPathOverride = perGameDriverPath,
                    rendererOverride = perGameProfile?.renderer,
                    onSelectDriverForGame = route.gamePath?.let { gamePath ->
                        { driverName ->
                            scope.launch {
                                val (saved, driverPath) = withContext(Dispatchers.IO) {
                                    val resolvedPath = driverName?.let(gpuDriverManager::readMainLibraryPath)
                                    perGameRepository.setGpuDriverOverride(gamePath, resolvedPath) to resolvedPath
                                }
                                if (saved) {
                                    perGameDriverPath = driverPath
                                }
                            }
                        }
                    },
                    viewModel = settingsViewModel
                )
            }

            page<FrameGenerationSettingsRoute> {
                FrameGenerationScreen(onBackClick = { navController.popBackStack() })
            }

            page<GameDbBrowserRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<GameDbBrowserRoute>()
                GameDbBrowserScreen(
                    initialQuery = route.query,
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<GameSettingsManagerRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<GameSettingsManagerRoute>()
                PerGameSettingsManagerScreen(
                    initialGamePath = route.gamePath,
                    onOpenGpuDriverManager = { gamePath ->
                        navController.navigate(GpuDriverSettingsRoute(gamePath = gamePath)) {
                            launchSingleTop = true
                        }
                    },
                    onOpenControlsLayoutEditor = { game ->
                        navController.navigate(
                            ControlsLayoutEditorRoute(
                                gamePath = game.path,
                                gameTitle = game.title,
                                gameSerial = game.serial
                            )
                        ) {
                            launchSingleTop = true
                        }
                    },
                    onBackClick = { navController.popBackStack() }
                )
            }

            composable<ControlsLayoutEditorRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<ControlsLayoutEditorRoute>()
                ControlsLayoutEditorHostScreen(
                    gamePath = route.gamePath,
                    gameTitle = route.gameTitle,
                    gameSerial = route.gameSerial,
                    onBackClick = { navController.popBackStack() }
                )
            }

            composable<AchievementsRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Achievements,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = { },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    AchievementsHubScreen(
                        onOpenGameAchievements = { path, title ->
                            navController.navigate(GameAchievementsRoute(gamePath = path, gameTitle = title)) {
                                launchSingleTop = true
                            }
                        },
                        onOpenUnlockedAchievements = {
                            navController.navigate(AccountUnlockedAchievementsRoute) {
                                launchSingleTop = true
                            }
                        },
                        onBackClick = { navController.popBackStack() }
                    )
                }
            }

            composable<ProfileRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Profile,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = { },
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    ProfileScreen(
                        onBackClick = { navController.popBackStack() },
                        onOpenProSettings = {
                            navController.navigate(SettingsRoute(tab = "pro")) {
                                launchSingleTop = true
                            }
                        },
                        onOpenGameDetails = { catalogGameId ->
                            navController.navigate(GameDetailRoute(catalogGameId = catalogGameId)) {
                                launchSingleTop = true
                            }
                        }
                    )
                }
            }

            composable<PlayTimeRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<PlayTimeRoute>()
                AdaptiveShell(
                    selected = PrimaryDestination.PlayTime,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = { },
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    PlayTimeScreen(
                        focus = route.gamePath?.takeIf { it.isNotBlank() }?.let { path ->
                            PlayTimeFocus(gamePath = path, serial = route.gameSerial, title = route.gameTitle)
                        },
                        onBackClick = { navController.popBackStack() }
                    )
                }
            }

            page<AccountUnlockedAchievementsRoute> {
                AccountUnlockedAchievementsScreen(
                    onOpenGameAchievements = { path, title ->
                        navController.navigate(GameAchievementsRoute(gamePath = path, gameTitle = title)) {
                            launchSingleTop = true
                        }
                    },
                    onBackClick = { navController.popBackStack() }
                )
            }

            composable<FeedbackRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Feedback,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = { },
                    onNavigateProjects = navigateProjects,
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    FeedbackScreen(onBackClick = { navController.popBackStack() })
                }
            }

            composable<ProjectsRoute> {
                AdaptiveShell(
                    selected = PrimaryDestination.Projects,
                    isProUnlocked = settingsUiState.isProUnlocked,
                    onNavigateHub = navigateHub,
                    onNavigateHome = {
                        navController.navigate(HomeRoute) {
                            launchSingleTop = true
                            popUpTo(HomeRoute) { inclusive = false }
                        }
                    },
                    onNavigateSearch = {
                        navController.navigate(CatalogSearchRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateFormats = {
                        navController.navigate(SupportedFormatsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateSettings = {
                        navController.navigate(SettingsRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateAchievements = {
                        navController.navigate(AchievementsRoute) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateProfile = navigateProfile,
                    onNavigatePlayTime = navigatePlayTime,
                    onNavigateDiscord = navigateDiscord,
                    onNavigateFeedback = navigateFeedback,
                    onNavigateProjects = { },
                    onNavigateGameSettingsManager = navigateGameSettingsManager,
                    onNavigateDataTransfer = navigateDataTransfer,
                    onResetAllSettings = resetAllSettingsAndOpenOnboarding,
                    onNavigateSaveManager = {
                        navController.navigate(SaveManagerRoute()) {
                            launchSingleTop = true
                        }
                    },
                    onNavigateMemoryCardManager = navigateMemoryCardManager,
                    onNavigateTextureManager = navigateTextureManager,
                    onNavigateCheatManager = navigateCheatManager,
                    onBackClick = { navController.popBackStack() },
                    onLaunchGame = launchGamePickerAction
                ) {
                    OurProjectsScreen(onBackClick = { navController.popBackStack() })
                }
            }

            page<StoreInstalledRoute> {
                StoreInstalledScreen(
                    onBackClick = { navController.popBackStack() },
                    onOpenItem = { id ->
                        navController.navigate(StoreItemRoute(id)) {
                            launchSingleTop = true
                        }
                    }
                )
            }

            page<StoreItemRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<StoreItemRoute>()
                StoreItemScreen(
                    itemId = route.id,
                    onBackClick = { navController.popBackStack() },
                    onOpenItem = { id -> navController.navigate(StoreItemRoute(id)) }
                )
            }

            page<GameAchievementsRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<GameAchievementsRoute>()
                GameAchievementsScreen(
                    gamePath = route.gamePath,
                    gameTitle = route.gameTitle,
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<SaveManagerRoute> { backStackEntry ->
                val route = backStackEntry.toRoute<SaveManagerRoute>()
                SaveManagerScreen(
                    gamePath = route.gamePath,
                    gameTitle = route.gameTitle,
                    gameSerial = route.gameSerial,
                    onLoadClick = { path, slot ->
                        navController.navigate(EmulationRoute(gamePath = path, saveSlot = slot)) {
                            launchSingleTop = true
                        }
                    },
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<MemoryCardManagerRoute> {
                MemoryCardManagerScreen(
                    onBackClick = { navController.popBackStack() },
                    onOpenSaves = { card ->
                        navController.navigate(MemoryCardSavesRoute(card)) {
                            launchSingleTop = true
                        }
                    }
                )
            }

            page<MemoryCardSavesRoute> { backStackEntry ->
                MemoryCardSavesScreen(
                    cardName = backStackEntry.toRoute<MemoryCardSavesRoute>().card,
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<FileManagerRoute> {
                FileManagerScreen(
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<TextureManagerRoute> {
                TextureManagerScreen(
                    onBackClick = { navController.popBackStack() }
                )
            }

            page<CheatManagerRoute> {
                CheatManagerScreen(
                    onBackClick = { navController.popBackStack() }
                )
            }
        }

        LaunchedEffect(navController, startupDestination, launchIntentVersion) {
            val launchRequest = GameLaunchShortcut.parseLaunchRequest(activity?.intent) ?: return@LaunchedEffect
            Log.i(
                TAG,
                "Handling launch request destination=$startupDestination path=${launchRequest.gamePath} bios=${launchRequest.bootBios} autotest=${launchRequest.autotestMode}"
            )
            if (startupDestination != StartupDestination.HOME) return@LaunchedEffect
            val runningEntry = navController.currentBackStackEntry
            val runningRoute = if (runningEntry?.destination?.hasRoute<EmulationRoute>() == true) {
                runningEntry.toRoute<EmulationRoute>()
            } else null
            if (runningRoute != null &&
                !launchRequest.bootBios && !runningRoute.bootBios &&
                runningRoute.gamePath == launchRequest.gamePath
            ) {
                // Same game is already running: just return to it.
                GameLaunchShortcut.clearLaunchRequest(activity?.intent)
                return@LaunchedEffect
            }
            if (runningRoute != null) {
                // A different game is running: leave it first (exit work runs in the VM exit scope) and wait until
                // its screen is fully gone, so the old surface is not destroyed after the new one was created.
                navController.popBackStack(HomeRoute, inclusive = false)
                withTimeoutOrNull(3000) {
                    navController.visibleEntries.first { entries ->
                        entries.none { it.destination.hasRoute<EmulationRoute>() }
                    }
                }
            }
            navController.navigate(
                EmulationRoute(
                    gamePath = launchRequest.gamePath,
                    saveSlot = launchRequest.saveSlot,
                    bootBios = launchRequest.bootBios,
                    bootSmokeProbe = launchRequest.bootSmokeProbe,
                    autotestMode = launchRequest.autotestMode,
                    enableEeRecompiler = launchRequest.enableEeRecompiler,
                    enableIopRecompiler = launchRequest.enableIopRecompiler,
                    enableVu0Recompiler = launchRequest.enableVu0Recompiler,
                    enableVu1Recompiler = launchRequest.enableVu1Recompiler,
                    enableFastmem = launchRequest.enableFastmem,
                    enableMtvu = launchRequest.enableMtvu,
                    enableIopThread = launchRequest.enableIopThread,
                    enableVUAot = launchRequest.enableVUAot,
                    enableGsBackThread = launchRequest.enableGsBackThread,
                    renderer = launchRequest.renderer,
                    gsDumpFrames = launchRequest.gsDumpFrames,
                    gsDumpDelayMs = launchRequest.gsDumpDelayMs,
                    vu0FamilyMask = launchRequest.vu0FamilyMask,
                    vu1FamilyMask = launchRequest.vu1FamilyMask,
                    exitAppOnExit = true
                )
            ) {
                launchSingleTop = true
            }
            GameLaunchShortcut.clearLaunchRequest(activity?.intent)
        }

    }
}

private fun isSupportedGameImage(fileName: String): Boolean {
    val extension = fileName.substringAfterLast('.', "").lowercase()
    return extension in setOf("iso", "bin", "img", "mdf", "gz", "cso", "zso", "chd", "elf")
}

/** A route that opens over the whole screen, without the menu beside it. */
private inline fun <reified T : Any> NavGraphBuilder.page(
    noinline content: @Composable (NavBackStackEntry) -> Unit
) = composable<T> { entry -> TvPage { content(entry) } }
