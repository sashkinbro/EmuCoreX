package com.sbro.emucorex.ui.onboarding

import android.annotation.SuppressLint
import android.app.Activity
import android.net.Uri
import android.os.Build
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.displayCutoutPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.ArrowForward
import androidx.compose.material.icons.automirrored.rounded.LibraryBooks
import androidx.compose.material.icons.rounded.Block
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Cloud
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Leaderboard
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.RadioButtonChecked
import androidx.compose.material.icons.rounded.RadioButtonUnchecked
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.SmartDisplay
import androidx.compose.material.icons.rounded.Star
import com.sbro.emucorex.ui.common.AppAlertDialog as AlertDialog
import com.sbro.emucorex.ui.theme.style.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import com.sbro.emucorex.ui.theme.style.Surface
import androidx.compose.material3.Text
import com.sbro.emucorex.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.core.BiosArchiveExtractor
import com.sbro.emucorex.core.BiosValidator
import com.sbro.emucorex.core.DocumentPathResolver
import com.sbro.emucorex.core.EmulatorStorage
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.core.PerformanceProfiles
import com.sbro.emucorex.core.TvUiMetrics
import com.sbro.emucorex.core.availableProSupportOffers

import com.sbro.emucorex.ui.common.EmulatorDataLocationDialog
import com.sbro.emucorex.ui.common.GamepadFocusHighlightMode
import com.sbro.emucorex.ui.common.ProSupportOptionsDialog
import com.sbro.emucorex.ui.common.TvStoragePickerHost
import com.sbro.emucorex.ui.common.TvStorageRequest
import com.sbro.emucorex.ui.common.gamepadFocusableCard
import com.sbro.emucorex.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.common.rememberDebouncedClick
import com.sbro.emucorex.ui.common.safeLaunch
import com.sbro.emucorex.ui.common.showNoDocumentPickerMessage
import com.sbro.emucorex.ui.common.fadingVerticalScroll
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.util.Locale
import kotlin.time.Duration.Companion.milliseconds
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonButtonShape

private enum class DeviceChipsetFamily {
    Snapdragon, MediaTek, Exynos, Tensor, Unknown
}

private data class DeviceChipsetInfo(
    val family: DeviceChipsetFamily,
    val manufacturer: String,
    val socModel: String,
    val hardware: String,
    val deviceModel: String
)

@Suppress("unused")
private fun detectDeviceChipsetInfo(): DeviceChipsetInfo {
    val socManufacturer = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        Build.SOC_MANUFACTURER
    } else {
        ""
    }
    val socModel = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        Build.SOC_MODEL
    } else {
        ""
    }
    val hardware = listOf(Build.HARDWARE, Build.BOARD, Build.DEVICE)
        .filterNot { it.isNullOrBlank() }
        .joinToString(" / ")
    val deviceModel = listOf(Build.MANUFACTURER, Build.MODEL)
        .filterNot { it.isNullOrBlank() }
        .joinToString(" ")
    val hints = listOf(socManufacturer, socModel, hardware, deviceModel)
        .joinToString(" ")
        .lowercase(Locale.US)
    val family = when {
        listOf("qualcomm", "qcom", "snapdragon", "adreno").any(hints::contains) -> DeviceChipsetFamily.Snapdragon
        listOf("mediatek", "mtk", "mt").any(hints::contains) -> DeviceChipsetFamily.MediaTek
        listOf("exynos", "samsung").any(hints::contains) -> DeviceChipsetFamily.Exynos
        listOf("tensor", "gs101", "gs201", "gs301").any(hints::contains) -> DeviceChipsetFamily.Tensor
        else -> DeviceChipsetFamily.Unknown
    }
    return DeviceChipsetInfo(
        family = family,
        manufacturer = socManufacturer.ifBlank { Build.MANUFACTURER.orEmpty() },
        socModel = socModel.ifBlank { Build.BOARD.orEmpty() },
        hardware = hardware.ifBlank { Build.HARDWARE.orEmpty() },
        deviceModel = deviceModel
    )
}

@OptIn(ExperimentalFoundationApi::class, ExperimentalLayoutApi::class)
@SuppressLint("ConfigurationScreenWidthHeight")
@Composable
fun OnboardingScreen(
    onComplete: () -> Unit,
    viewModel: OnboardingViewModel = viewModel()
) {
    val uiState by viewModel.uiState.collectAsState()
    val context = LocalContext.current
    var showProSupportOptions by remember { mutableStateOf(false) }
    val supportOffers = if (uiState.isProUnlocked && !uiState.isProPurchaseStatusVerified) {
        emptyList()
    } else {
        availableProSupportOffers(
            offers = uiState.proProducts,
            ownedProductIds = uiState.ownedProProductIds
        )
    }
    LaunchedEffect(showProSupportOptions, supportOffers) {
        if (showProSupportOptions && supportOffers.isEmpty()) {
            showProSupportOptions = false
        }
    }
    val configuration = LocalConfiguration.current
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    // Phones get the compact Pro page so the buy button is on screen without scrolling; tablets keep the full one.
    val tabletLayout = LocalConfiguration.current.smallestScreenWidthDp >= 600

    val isLandscape = configuration.screenWidthDp > configuration.screenHeightDp && configuration.screenWidthDp >= 600
    var isCompleting by remember { mutableStateOf(false) }
    var showEmulatorDataLocationDialog by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()
    val tvSafeHorizontal = if (tvUiEnabled) {
        TvUiMetrics.safeHorizontalDp(configuration.screenWidthDp).dp
    } else {
        0.dp
    }
    val tvSafeVertical = if (tvUiEnabled) {
        TvUiMetrics.safeVerticalDp(configuration.screenHeightDp).dp
    } else {
        0.dp
    }
    val landscapeSetupScrollState = rememberScrollState()
    val landscapeSetupScrollProgress by remember(landscapeSetupScrollState) {
        derivedStateOf {
            if (landscapeSetupScrollState.maxValue > 0) {
                landscapeSetupScrollState.value.toFloat() / landscapeSetupScrollState.maxValue.toFloat()
            } else {
                0f
            }
        }
    }
    
    val pagerState = rememberPagerState(pageCount = { uiState.totalPages })
    val pageContentFocusRequesters = remember(uiState.totalPages) {
        List(uiState.totalPages) { FocusRequester() }
    }
    
    LaunchedEffect(pagerState.currentPage) {
        if (pagerState.currentPage != uiState.currentPage) {
            viewModel.setCurrentPage(pagerState.currentPage)
        }
    }
    
    LaunchedEffect(uiState.currentPage) {
        if (pagerState.currentPage != uiState.currentPage) {
            pagerState.animateScrollToPage(uiState.currentPage)
        }
    }

    val biosPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocumentTree()
    ) { uri: Uri? ->
        uri?.let(viewModel::setBiosPath)
    }

    val gamePicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocumentTree()
    ) { uri: Uri? ->
        uri?.let(viewModel::setGamePath)
    }
    var tvStorageRequest by remember { mutableStateOf<TvStorageRequest?>(null) }
    TvStoragePickerHost(
        request = tvStorageRequest,
        onDismiss = { tvStorageRequest = null },
        onBiosSelected = viewModel::setBiosPath,
        onGameFolderSelected = viewModel::setGamePath
    )
    val launchBiosPicker = rememberDebouncedClick(
        onClick = {
            if (tvUiEnabled) tvStorageRequest = TvStorageRequest.BIOS_FILE
            else biosPicker.safeLaunch(null) { context.showNoDocumentPickerMessage() }
        }
    )
    val launchGamePicker = rememberDebouncedClick(
        onClick = {
            if (tvUiEnabled) tvStorageRequest = TvStorageRequest.GAME_FOLDER
            else gamePicker.safeLaunch(null) { context.showNoDocumentPickerMessage() }
        }
    )
    val openEmulatorDataLocationDialog = rememberDebouncedClick(
        onClick = {
            viewModel.refreshEmulatorDataLocations()
            showEmulatorDataLocationDialog = true
        }
    )

    if (showEmulatorDataLocationDialog) {
        EmulatorDataLocationDialog(
            selectedLocation = EmulatorStorage.selectedStandardLocation(
                uiState.emulatorDataPath,
                uiState.sdCardDataPath
            ),
            sdCardAvailable = uiState.sdCardDataPath != null,
            onSelect = { location ->
                showEmulatorDataLocationDialog = false
                viewModel.setEmulatorDataLocation(location)
            },
            onDismiss = { showEmulatorDataLocationDialog = false }
        )
    }

    val proPurchaseMessage = uiState.proPurchaseMessageResId?.let { stringResource(it) }
    LaunchedEffect(proPurchaseMessage) {
        val message = proPurchaseMessage ?: return@LaunchedEffect
        Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
        viewModel.clearProPurchaseMessage()
    }
    if (showProSupportOptions && supportOffers.isNotEmpty()) {
        ProSupportOptionsDialog(
            offers = supportOffers,
            purchaseInProgress = uiState.isProPurchaseInProgress,
            onPurchase = { tier ->
                showProSupportOptions = false
                (context as? Activity)?.let { activity ->
                    viewModel.purchasePro(activity, tier, "onboarding")
                }
            },
            onDismiss = { showProSupportOptions = false }
        )
    }

    
    val continueClick = rememberDebouncedClick(
        onClick = {
            if (isCompleting || !uiState.canContinue) return@rememberDebouncedClick
            isCompleting = true
            scope.launch {
                delay(280.milliseconds)
                viewModel.completeOnboarding(onComplete)
            }
        }
    )
    
    val goToPage: (Int) -> Unit = { page ->
        val targetPage = page.coerceIn(0, uiState.totalPages - 1)
        scope.launch {
            pagerState.animateScrollToPage(targetPage)
            viewModel.setCurrentPage(targetPage)
        }
    }

    val nextClick = {
        goToPage(pagerState.currentPage + 1)
    }
    
    val previousClick = {
        goToPage(pagerState.currentPage - 1)
    }

    val contentAlpha by animateFloatAsState(
        targetValue = if (isCompleting) 0.34f else 1f,
        animationSpec = tween(durationMillis = 280),
        label = "onboarding-content-alpha"
    )
    val contentOffset by animateFloatAsState(
        targetValue = if (isCompleting) -32f else 0f,
        animationSpec = tween(durationMillis = 320),
        label = "onboarding-content-offset"
    )
    val backgroundMotion = rememberInfiniteTransition(label = "onboarding-background-motion")
    val orbOneOffsetX by backgroundMotion.animateFloat(
        initialValue = -18f,
        targetValue = 42f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 5200),
            repeatMode = RepeatMode.Reverse
        ),
        label = "orb-one-offset-x"
    )
    val orbOneOffsetY by backgroundMotion.animateFloat(
        initialValue = -12f,
        targetValue = 34f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 6100),
            repeatMode = RepeatMode.Reverse
        ),
        label = "orb-one-offset-y"
    )
    val orbTwoOffsetX by backgroundMotion.animateFloat(
        initialValue = 20f,
        targetValue = -56f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 6800),
            repeatMode = RepeatMode.Reverse
        ),
        label = "orb-two-offset-x"
    )
    val orbTwoOffsetY by backgroundMotion.animateFloat(
        initialValue = 0f,
        targetValue = 58f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 5600),
            repeatMode = RepeatMode.Reverse
        ),
        label = "orb-two-offset-y"
    )

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(
                Brush.verticalGradient(
                    colors = listOf(
                        MaterialTheme.colorScheme.primary.copy(alpha = 0.18f),
                        MaterialTheme.colorScheme.background,
                        MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
                    )
                )
            )
    ) {
        Box(
            modifier = Modifier
                .padding(start = 28.dp, top = appScreenTopPadding())
                .size(180.dp)
                .graphicsLayer {
                    translationX = orbOneOffsetX
                    translationY = orbOneOffsetY
                }
                .clip(CircleShape)
                .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.12f))
        )
        Box(
            modifier = Modifier
                .align(Alignment.TopEnd)
                .padding(top = 96.dp + appScreenTopPadding(), end = 20.dp)
                .size(140.dp)
                .graphicsLayer {
                    translationX = orbTwoOffsetX
                    translationY = orbTwoOffsetY
                }
                .clip(CircleShape)
                .background(MaterialTheme.colorScheme.secondary.copy(alpha = 0.1f))
        )

        if (isLandscape) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(horizontalSystemBarPadding)
                    .padding(horizontal = tvSafeHorizontal, vertical = tvSafeVertical)
                    .graphicsLayer {
                        alpha = contentAlpha
                        translationY = contentOffset
                    }
            ) {
                HorizontalPager(
                    state = pagerState,
                    modifier = Modifier.fillMaxSize()
                ) { page ->
                    Row(
                        modifier = Modifier.fillMaxSize(),
                        horizontalArrangement = Arrangement.spacedBy(24.dp)
                    ) {
                        val landscapeScene = when (page) {
                            0 -> OnboardingScene.Welcome
                            1 -> OnboardingScene.Emulation
                            2 -> OnboardingScene.Library
                            4 -> OnboardingScene.Cloud
                            5 -> OnboardingScene.Account
                            6 -> OnboardingScene.Pro
                            7 -> OnboardingScene.Arcade
                            else -> null
                        }
                        if (landscapeScene != null) {
                            // Every animated page shows its picture at the same size and spot: centred on the screen.
                            // Pages whose right column holds cards put their title in the band under the picture.
                            OnboardingLandscapePicture(
                                scene = landscapeScene,
                                title = when (page) {
                                    4 -> stringResource(R.string.onboarding_drive_title)
                                    5 -> stringResource(R.string.onboarding_account_title)
                                    6 -> stringResource(R.string.onboarding_pro_title)
                                    else -> null
                                },
                                modifier = Modifier
                                    .weight(1.25f)
                                    .fillMaxSize()
                                    .displayCutoutPadding()
                                    .padding(start = 24.dp)
                            )
                        } else {
                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxSize()
                                .statusBarsPadding()
                                .displayCutoutPadding()
                                // Same bottom reserve as the right column, so the hero and the text beside it share a centre line.
                                .padding(start = 24.dp, bottom = 106.dp + bottomInset),
                            contentAlignment = Alignment.Center
                        ) {
                            if (page == 3) {
                                OnboardingHeroProfile(
                                    showSubtitle = false,
                                    modifier = Modifier.padding(bottom = 8.dp)
                                )
                            } else {
                                OnboardingHeroSetup(
                                    showSubtitle = false,
                                    modifier = Modifier.padding(bottom = 8.dp)
                                )
                            }
                        }
                        }

                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxSize()
                                .padding(bottom = 106.dp + bottomInset),
                            contentAlignment = Alignment.Center
                        ) {
                            if (page < 3) {
                                val subtitleRes = when (page) {
                                    0 -> R.string.onboarding_page_1_short
                                    1 -> R.string.onboarding_page_2_short
                                    else -> R.string.onboarding_page_3_short
                                }
                                OnboardingLandscapeText(
                                    title = stringResource(when (page) { 0 -> R.string.onboarding_page_1_title; 1 -> R.string.onboarding_page_2_title; else -> R.string.onboarding_page_3_title }),
                                    text = stringResource(subtitleRes)
                                )
                            } else if (page == 3) {
                                Column(
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .fadingVerticalScroll(rememberScrollState())
                                        .statusBarsPadding()
                                        .padding(top = 24.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.Center
                                ) {
                                    OnboardingPerformanceProfileContent(
                                        selectedProfile = uiState.performanceProfile,
                                        onSelectProfile = viewModel::setPerformanceProfile,
                                        requestInitialFocus = tvUiEnabled && pagerState.currentPage == page,
                                        contentFocusRequester = pageContentFocusRequesters[page],
                                        modifier = Modifier.padding(horizontal = 32.dp)
                                    )
                                }
                            } else if (page == 4) {
                                Column(
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .fadingVerticalScroll(rememberScrollState())
                                        .statusBarsPadding()
                                        .padding(top = 24.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.Center
                                ) {
                                    OnboardingDriveContent(modifier = Modifier.padding(horizontal = 32.dp))
                                }
                            } else if (page == 5) {
                                Column(
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .fadingVerticalScroll(rememberScrollState())
                                        .statusBarsPadding()
                                        .padding(top = 24.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.Center
                                ) {
                                    OnboardingAccountContent(modifier = Modifier.padding(horizontal = 32.dp))
                                }
                            } else if (page == 6) {
                                Column(
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .fadingVerticalScroll(rememberScrollState())
                                        .statusBarsPadding()
                                        .padding(top = 24.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.Center
                                ) {
                                    OnboardingProContent(
                                        compact = !tabletLayout,
                                        isProUnlocked = uiState.isProUnlocked,
                                        proPrice = uiState.proPrice,
                                        isProductLoading = uiState.isProProductLoading,
                                        isPurchaseInProgress = uiState.isProPurchaseInProgress,
                                        onPurchase = { (context as? Activity)?.let { viewModel.purchasePro(it, source = "onboarding") } },
                                        onShowSupportOptions = if (supportOffers.isNotEmpty()) {
                                            { showProSupportOptions = true }
                                        } else {
                                            null
                                        },
                                        requestInitialFocus = tvUiEnabled && pagerState.currentPage == page,
                                        contentFocusRequester = pageContentFocusRequesters[page],
                                        modifier = Modifier.padding(horizontal = 32.dp)
                                    )
                                }
                            } else if (page == 7) {
                                OnboardingLandscapeText(
                                    title = stringResource(R.string.namco_guide_title),
                                    text = stringResource(R.string.namco_guide_subtitle)
                                )
                            } else {
                                Box(modifier = Modifier.fillMaxSize()) {
                                    Column(
                                        modifier = Modifier
                                            .fillMaxSize()
                                            .fadingVerticalScroll(landscapeSetupScrollState, edgeAlpha = 0f),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                        verticalArrangement = Arrangement.Top
                                    ) {
                                        Spacer(modifier = Modifier.statusBarsPadding().height(24.dp))
                                        
                                        OnboardingSetupContent(
                                            biosPath = uiState.biosPath,
                                            gamePath = uiState.gamePath,
                                            gamePaths = uiState.gamePaths,
                                            emulatorDataPath = uiState.emulatorDataPath,
                                            sdCardDataPath = uiState.sdCardDataPath,
                                            biosValid = uiState.biosValid,
                                            gamePathValid = uiState.gamePathValid,
                                            launchBiosPicker = launchBiosPicker,
                                            launchGamePicker = launchGamePicker,
                                            onRemoveGamePath = viewModel::removeGamePath,
                                            openEmulatorDataLocationDialog = openEmulatorDataLocationDialog,
                                            endInset = 0.dp,
                                            bottomInset = 0.dp,
                                            reserveScrollHintSpace = true,
                                            requestInitialFocus = tvUiEnabled && pagerState.currentPage == page,
                                            contentFocusRequester = pageContentFocusRequesters[page],
                                            modifier = if (tvUiEnabled) {
                                                Modifier.padding(start = 8.dp, end = 20.dp)
                                            } else {
                                                Modifier.padding(horizontal = 32.dp)
                                            }
                                        )
                                        
                                        Spacer(modifier = Modifier.height(24.dp))
                                    }

                                    OnboardingSetupScrollHint(
                                        visible = landscapeSetupScrollState.canScrollForward,
                                        scrollProgress = landscapeSetupScrollProgress,
                                        modifier = Modifier
                                            .align(Alignment.TopStart)
                                            .statusBarsPadding()
                                            .padding(start = 32.dp, top = 80.dp)
                                            .width(36.dp)
                                    )
                                }
                            }
                        }
                    }
                }

                Row(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .displayCutoutPadding()
                        .padding(bottom = 16.dp + bottomInset),
                    horizontalArrangement = Arrangement.spacedBy(32.dp)
                ) {
                    Spacer(modifier = Modifier.weight(1f))
                    Column(
                        horizontalAlignment = Alignment.CenterHorizontally,
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxWidth()
                    ) {
                        OnboardingPageIndicator(
                            currentPage = pagerState.currentPage,
                            totalPages = uiState.totalPages,
                            modifier = Modifier.padding(bottom = 20.dp)
                        )
                        OnboardingNavigation(
                            currentPage = pagerState.currentPage,
                            totalPages = uiState.totalPages,
                            canContinue = uiState.canContinue,
                            onNext = nextClick,
                            onPrevious = previousClick,
                            onContinue = continueClick,
                            contentFocusRequester = pageContentFocusRequesters
                                .getOrNull(pagerState.currentPage)
                                ?.takeIf { pagerState.currentPage >= 3 },
                            modifier = Modifier
                                .widthIn(max = 420.dp)
                                .padding(horizontal = 32.dp)
                        )
                    }
                }
            }
        } else {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(horizontalSystemBarPadding)
                    .padding(horizontal = tvSafeHorizontal, vertical = tvSafeVertical)
                    .imePadding()
                    .graphicsLayer {
                        alpha = contentAlpha
                        translationY = contentOffset
                    }
            ) {
                // Pages take the space above the navigation, so long pages (setup) scroll and fade out
                // above the buttons instead of sliding underneath them.
                Column(modifier = Modifier.fillMaxSize()) {
                    HorizontalPager(
                        state = pagerState,
                        modifier = Modifier
                            .fillMaxWidth()
                            .weight(1f)
                    ) { page ->
                        Column(
                            modifier = Modifier
                                .fillMaxSize()
                                // The Pro page does not scroll: its picture gives way instead, so the buy button is
                                // always on screen. Everyone else scrolls when it is longer than the screen.
                                .then(if (page == 6 && !tabletLayout) Modifier else Modifier.fadingVerticalScroll(rememberScrollState(), edgeAlpha = 0f))
                                .statusBarsPadding()
                                .padding(
                                    start = 24.dp,
                                    end = 24.dp,
                                    top = 48.dp,
                                    bottom = 16.dp
                                ),
                            verticalArrangement = Arrangement.Center,
                            horizontalAlignment = Alignment.CenterHorizontally
                        ) {
                            when (page) {
                                0, 1, 2 -> OnboardingHero(page = page)
                                3 -> {
                                    OnboardingHeroProfile()
                                    Spacer(modifier = Modifier.height(32.dp))
                                    OnboardingPerformanceProfileContent(
                                        selectedProfile = uiState.performanceProfile,
                                        onSelectProfile = viewModel::setPerformanceProfile,
                                        requestInitialFocus = tvUiEnabled && pagerState.currentPage == page,
                                        contentFocusRequester = pageContentFocusRequesters[page]
                                    )
                                }
                                4 -> {
                                    OnboardingHeroFeature(
                                        icon = Icons.Rounded.Cloud,
                                    scene = OnboardingScene.Cloud,
                                        title = stringResource(R.string.onboarding_drive_title),
                                        subtitle = stringResource(R.string.onboarding_drive_subtitle)
                                    )
                                    Spacer(modifier = Modifier.height(32.dp))
                                    OnboardingDriveContent()
                                }
                                5 -> {
                                    OnboardingHeroFeature(
                                        icon = Icons.Rounded.Person,
                                    scene = OnboardingScene.Account,
                                        title = stringResource(R.string.onboarding_account_title),
                                        subtitle = stringResource(R.string.onboarding_account_subtitle)
                                    )
                                    Spacer(modifier = Modifier.height(32.dp))
                                    OnboardingAccountContent()
                                }
                                6 -> {
                                    if (tabletLayout) {
                                        // Tablets have room for everything: their page stays as it always was.
                                        OnboardingHeroPro()
                                        Spacer(modifier = Modifier.height(32.dp))
                                    } else {
                                        // Not filling: the picture takes only the height it needs, so the whole page stays centred.
                                        OnboardingProPicture(modifier = Modifier.weight(1f, fill = false))
                                        Spacer(modifier = Modifier.height(16.dp))
                                        Text(
                                            text = stringResource(R.string.onboarding_pro_title),
                                            style = MaterialTheme.typography.headlineMedium.copy(fontWeight = FontWeight.Bold),
                                            color = MaterialTheme.colorScheme.onBackground,
                                            textAlign = TextAlign.Center
                                        )
                                        Spacer(modifier = Modifier.height(16.dp))
                                    }
                                    OnboardingProContent(
                                        compact = !tabletLayout,
                                        isProUnlocked = uiState.isProUnlocked,
                                        proPrice = uiState.proPrice,
                                        isProductLoading = uiState.isProProductLoading,
                                        isPurchaseInProgress = uiState.isProPurchaseInProgress,
                                        onPurchase = { (context as? Activity)?.let { viewModel.purchasePro(it, source = "onboarding") } },
                                        onShowSupportOptions = if (supportOffers.isNotEmpty()) {
                                            { showProSupportOptions = true }
                                        } else {
                                            null
                                        },
                                        requestInitialFocus = tvUiEnabled && pagerState.currentPage == page,
                                        contentFocusRequester = pageContentFocusRequesters[page]
                                    )
                                }
                                7 -> OnboardingHeroArcade()
                                8 -> {
                                    OnboardingHeroSetup()
                                    Spacer(modifier = Modifier.height(32.dp))
                                    OnboardingSetupContent(
                                        biosPath = uiState.biosPath,
                                        gamePath = uiState.gamePath,
                                        gamePaths = uiState.gamePaths,
                                        emulatorDataPath = uiState.emulatorDataPath,
                                        sdCardDataPath = uiState.sdCardDataPath,
                                        biosValid = uiState.biosValid,
                                        gamePathValid = uiState.gamePathValid,
                                        launchBiosPicker = launchBiosPicker,
                                        launchGamePicker = launchGamePicker,
                                        onRemoveGamePath = viewModel::removeGamePath,
                                        openEmulatorDataLocationDialog = openEmulatorDataLocationDialog,
                                        endInset = 0.dp,
                                        bottomInset = 0.dp,
                                        requestInitialFocus = tvUiEnabled && pagerState.currentPage == page,
                                        contentFocusRequester = pageContentFocusRequesters[page]
                                    )
                                }
                            }
                        }
                    }

                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(bottom = 24.dp + bottomInset)
                            .padding(horizontal = 24.dp),
                        horizontalAlignment = Alignment.CenterHorizontally
                    ) {
                        OnboardingPageIndicator(
                            currentPage = pagerState.currentPage,
                            totalPages = uiState.totalPages,
                            modifier = Modifier.padding(bottom = 24.dp)
                        )
                        OnboardingNavigation(
                            currentPage = pagerState.currentPage,
                            totalPages = uiState.totalPages,
                            canContinue = uiState.canContinue,
                            onNext = nextClick,
                            onPrevious = previousClick,
                            onContinue = continueClick,
                            contentFocusRequester = pageContentFocusRequesters
                                .getOrNull(pagerState.currentPage)
                                ?.takeIf { pagerState.currentPage >= 3 }
                        )
                    }
                }
            }
        }

        AnimatedVisibility(
            visible = isCompleting,
            modifier = Modifier.align(Alignment.Center),
            enter = fadeIn(tween(180)) + scaleIn(initialScale = 0.96f, animationSpec = tween(220)),
            exit = fadeOut(tween(120)) + scaleOut(targetScale = 1.02f, animationSpec = tween(120))
        ) {
            Surface(
                shape = neonShape(28.dp),
                color = MaterialTheme.colorScheme.surface.copy(alpha = 0.96f),
                tonalElevation = 12.dp
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 22.dp, vertical = 18.dp),
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    CircularProgressIndicator(
                        modifier = Modifier.size(22.dp),
                        strokeWidth = 2.5.dp
                    )
                    Text(
                        text = stringResource(R.string.onboarding_finishing),
                        style = MaterialTheme.typography.titleMedium,
                        color = MaterialTheme.colorScheme.onSurface
                    )
                }
            }
        }
    }
}

@Composable
private fun OnboardingHero(
    page: Int,
    modifier: Modifier = Modifier,
    showSubtitle: Boolean = true,
    showTitle: Boolean = true
) {
    val (titleRes, subtitleRes, scene) = when (page) {
        0 -> Triple(R.string.onboarding_page_1_title, R.string.onboarding_page_1_short, OnboardingScene.Welcome)
        1 -> Triple(R.string.onboarding_page_2_title, R.string.onboarding_page_2_short, OnboardingScene.Emulation)
        else -> Triple(R.string.onboarding_page_3_title, R.string.onboarding_page_3_short, OnboardingScene.Library)
    }
    
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier.widthIn(max = onboardingContentMaxWidth())
    ) {
        OnboardingSceneCard(scene = scene, modifier = Modifier.fillMaxWidth())
        if (showTitle) {
        Spacer(modifier = Modifier.height(28.dp))
        Text(
            text = stringResource(titleRes),
            style = MaterialTheme.typography.displaySmall.copy(
                fontWeight = FontWeight.Bold,
                letterSpacing = (-0.5).sp
            ),
            color = MaterialTheme.colorScheme.onBackground,
            textAlign = TextAlign.Center
        )
        }
        if (showSubtitle) {
            Spacer(modifier = Modifier.height(16.dp))
            Text(
                text = stringResource(subtitleRes),
                style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 24.sp),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(horizontal = 8.dp)
            )
        }
    }
}

/**
 * The left column of a landscape onboarding page: the animated picture centred on the screen, as large as the
 * height allows while leaving a band above and below it, with an optional title centred in the lower band. The
 * band is kept on every page, so the picture has the same size and spot whether or not a title is shown.
 */
@Composable
private fun OnboardingLandscapePicture(scene: OnboardingScene, title: String?, modifier: Modifier = Modifier) {
    androidx.compose.foundation.layout.BoxWithConstraints(modifier = modifier, contentAlignment = Alignment.Center) {
        val band = 88.dp
        val pictureHeight = minOf(maxWidth / 1.6f, maxHeight - band * 2).coerceAtLeast(120.dp)
        OnboardingSceneCard(scene = scene, exactWidth = pictureHeight * 1.6f)
        if (title != null) {
            Box(
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .fillMaxWidth()
                    .height((maxHeight - pictureHeight) / 2),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.headlineSmall.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onBackground,
                    textAlign = TextAlign.Center,
                    maxLines = 2,
                    modifier = Modifier.padding(horizontal = 8.dp)
                )
            }
        }
    }
}

/** Title and text in the right column of a landscape page, beside its animated picture. */
@Composable
private fun OnboardingLandscapeText(title: String, text: String) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = Modifier
            .fillMaxWidth()
            .statusBarsPadding()
            .padding(horizontal = 40.dp)
            .padding(top = 24.dp)
    ) {
        Text(
            text = title,
            style = MaterialTheme.typography.headlineMedium.copy(
                fontWeight = FontWeight.Bold,
                letterSpacing = (-0.3).sp
            ),
            color = MaterialTheme.colorScheme.onBackground,
            textAlign = TextAlign.Center
        )
        Spacer(modifier = Modifier.height(12.dp))
        Text(
            text = text,
            style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 26.sp),
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            textAlign = TextAlign.Center
        )
    }
}

@Composable
private fun OnboardingHeroSetup(
    modifier: Modifier = Modifier,
    showSubtitle: Boolean = true
) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier.widthIn(max = 480.dp)
    ) {
        Text(
            text = stringResource(R.string.onboarding_title),
            style = MaterialTheme.typography.displaySmall.copy(
                fontWeight = FontWeight.Bold,
                letterSpacing = (-0.5).sp
            ),
            color = MaterialTheme.colorScheme.onBackground,
            textAlign = TextAlign.Center
        )
        if (showSubtitle) {
            Spacer(modifier = Modifier.height(12.dp))
            Text(
                text = stringResource(R.string.onboarding_subtitle),
                style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 24.sp),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(horizontal = 8.dp)
            )
        }
    }
}



@Composable
private fun OnboardingHeroProfile(
    modifier: Modifier = Modifier,
    showSubtitle: Boolean = true
) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier.widthIn(max = 480.dp)
    ) {
        Text(
            text = stringResource(R.string.onboarding_profile_title),
            style = MaterialTheme.typography.displaySmall.copy(
                fontWeight = FontWeight.Bold,
                letterSpacing = (-0.5).sp
            ),
            color = MaterialTheme.colorScheme.onBackground,
            textAlign = TextAlign.Center
        )
        if (showSubtitle) {
            Spacer(modifier = Modifier.height(12.dp))
            Text(
                text = stringResource(R.string.onboarding_profile_subtitle),
                style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 24.sp),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(horizontal = 8.dp)
            )
        }
    }
}

/** The offer's text as tablets show it: name, both lines of why, then the price. */
@Composable
private fun OnboardingProDetails(isProUnlocked: Boolean, proPrice: String?, isProductLoading: Boolean) {
    Text(
        text = stringResource(R.string.pro_theme_name),
        style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
        color = MaterialTheme.colorScheme.onSurface
    )
    Text(
        text = stringResource(R.string.pro_feature_theme),
        style = MaterialTheme.typography.bodyMedium,
        color = MaterialTheme.colorScheme.onSurfaceVariant
    )
    Text(
        text = stringResource(R.string.pro_feature_support),
        style = MaterialTheme.typography.bodyMedium,
        color = MaterialTheme.colorScheme.onSurfaceVariant
    )
    Text(
        text = when {
            isProUnlocked -> stringResource(R.string.pro_status_active)
            proPrice != null -> proPrice
            isProductLoading -> stringResource(R.string.pro_price_loading)
            else -> stringResource(R.string.pro_price_unavailable)
        },
        style = MaterialTheme.typography.titleMedium,
        color = MaterialTheme.colorScheme.primary
    )
}

/** The Pro page's hero on tablets: the picture, title and subtitle, unchanged from before the phone layout. */
@Composable
private fun OnboardingHeroPro(
    modifier: Modifier = Modifier,
    showSubtitle: Boolean = true
) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier.widthIn(max = onboardingContentMaxWidth())
    ) {
        OnboardingSceneCard(scene = OnboardingScene.Pro, modifier = Modifier.fillMaxWidth())
        Spacer(modifier = Modifier.height(28.dp))
        Text(
            text = stringResource(R.string.onboarding_pro_title),
            style = MaterialTheme.typography.displaySmall.copy(fontWeight = FontWeight.Bold, letterSpacing = 0.sp),
            color = MaterialTheme.colorScheme.onBackground,
            textAlign = TextAlign.Center
        )
        if (showSubtitle) {
            Spacer(modifier = Modifier.height(12.dp))
            Text(
                text = stringResource(R.string.onboarding_pro_subtitle),
                style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 24.sp),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(horizontal = 8.dp)
            )
        }
    }
}

/**
 * The Pro page's picture in portrait: it takes the height the title and the offer leave over, so the buy
 * button stays on screen on any phone, without scrolling.
 */
@Composable
private fun OnboardingProPicture(modifier: Modifier = Modifier) {
    androidx.compose.foundation.layout.BoxWithConstraints(
        modifier = modifier.fillMaxWidth(),
        contentAlignment = Alignment.Center
    ) {
        val width = minOf(maxWidth, maxHeight * 1.6f, onboardingContentMaxWidth())
        if (width >= 120.dp) {
            OnboardingSceneCard(scene = OnboardingScene.Pro, exactWidth = width)
        }
    }
}

@Composable
private fun OnboardingHeroArcade(
    modifier: Modifier = Modifier,
    showSubtitle: Boolean = true,
    showTitle: Boolean = true
) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier.widthIn(max = onboardingContentMaxWidth())
    ) {
        OnboardingSceneCard(scene = OnboardingScene.Arcade, modifier = Modifier.fillMaxWidth())
        if (showTitle) {
            Spacer(modifier = Modifier.height(28.dp))
            Text(
                text = stringResource(R.string.namco_guide_title),
                style = MaterialTheme.typography.displaySmall.copy(
                    fontWeight = FontWeight.Bold,
                    letterSpacing = (-0.5).sp
                ),
                color = MaterialTheme.colorScheme.onBackground,
                textAlign = TextAlign.Center
            )
        }
        if (showSubtitle) {
            Spacer(modifier = Modifier.height(12.dp))
            Text(
                text = stringResource(R.string.namco_guide_subtitle),
                style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 24.sp),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(horizontal = 8.dp)
            )
        }
    }
}

@Composable
private fun OnboardingProContent(
    /** Phones: name and price on one line and one line of why, so the button fits without scrolling. */
    compact: Boolean,
    isProUnlocked: Boolean,
    proPrice: String?,
    isProductLoading: Boolean,
    isPurchaseInProgress: Boolean,
    onPurchase: () -> Unit,
    onShowSupportOptions: (() -> Unit)?,
    requestInitialFocus: Boolean = false,
    contentFocusRequester: FocusRequester? = null,
    modifier: Modifier = Modifier
) {
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val fallbackFocusRequester = remember { FocusRequester() }
    val purchaseFocusRequester = contentFocusRequester ?: fallbackFocusRequester
    val purchaseInteractionSource = remember { MutableInteractionSource() }
    LaunchedEffect(requestInitialFocus, isProUnlocked, isPurchaseInProgress, isProductLoading) {
        if (requestInitialFocus && !isProUnlocked && !isPurchaseInProgress && !isProductLoading) {
            delay(100.milliseconds)
            val _ = runCatching { purchaseFocusRequester.requestFocus() }
        }
    }
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .widthIn(max = onboardingContentMaxWidth()),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.94f),
        tonalElevation = 4.dp
    ) {
        Column(
            modifier = Modifier.padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            if (!compact) {
                OnboardingProDetails(isProUnlocked, proPrice, isProductLoading)
            } else {
            // Kept short on purpose: name and price on one line, one line of why, then the button, so the button
            // fits on a phone screen in every orientation without scrolling.
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    text = stringResource(R.string.pro_theme_name),
                    style = MaterialTheme.typography.titleLarge.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onSurface,
                    modifier = Modifier.weight(1f)
                )
                Spacer(modifier = Modifier.width(12.dp))
                Text(
                    text = when {
                        isProUnlocked -> stringResource(R.string.pro_status_active)
                        proPrice != null -> proPrice
                        isProductLoading -> stringResource(R.string.pro_price_loading)
                        else -> stringResource(R.string.pro_price_unavailable)
                    },
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.primary,
                    textAlign = TextAlign.End
                )
            }
            Text(
                text = stringResource(R.string.pro_feature_support),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            }
            if (!isProUnlocked) {
                Button(
                    shape = neonButtonShape(),
                    onClick = onPurchase,
                    enabled = !isPurchaseInProgress && !isProductLoading,
                    modifier = Modifier
                        .fillMaxWidth()
                        .focusRequester(purchaseFocusRequester)
                        .gamepadFocusableCard(
                            enabled = tvUiEnabled && !isPurchaseInProgress && !isProductLoading,
                            shape = neonShape(16.dp),
                            interactionSource = purchaseInteractionSource,
                            addFocusTarget = false,
                            focusHighlightMode = GamepadFocusHighlightMode.Always
                        ),
                    interactionSource = purchaseInteractionSource
                ) {
                    Text(
                        text = if (isPurchaseInProgress) {
                            stringResource(R.string.pro_purchase_busy)
                        } else {
                            stringResource(R.string.settings_pro_buy)
                        }
                    )
                }
            }
            if (onShowSupportOptions != null) {
                TextButton(
                    onClick = onShowSupportOptions,
                    enabled = !isPurchaseInProgress && !isProductLoading,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Star,
                        contentDescription = null,
                        modifier = Modifier.size(18.dp)
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(text = stringResource(R.string.settings_pro_support_more))
                }
            }
        }
    }
}
@Composable
private fun OnboardingPageIndicator(
    currentPage: Int,
    totalPages: Int,
    modifier: Modifier = Modifier
) {
    Row(
        modifier = modifier,
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically
    ) {
        for (page in 0 until totalPages) {
            val isSelected = page == currentPage
            val width by animateFloatAsState(
                targetValue = if (isSelected) 22f else 8f,
                animationSpec = tween(300),
                label = "indicator-width"
            )
            
            Box(
                modifier = Modifier
                    .padding(horizontal = 4.dp)
                    .height(8.dp)
                    .width(width.dp)
                    .clip(CircleShape)
                    .background(
                        if (isSelected) {
                            MaterialTheme.colorScheme.primary
                        } else {
                            MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.25f)
                        }
                    )
            )
        }
    }
}

@Composable
private fun OnboardingNavigation(
    currentPage: Int,
    totalPages: Int,
    canContinue: Boolean,
    onNext: () -> Unit,
    onPrevious: () -> Unit,
    onContinue: () -> Unit,
    contentFocusRequester: FocusRequester? = null,
    modifier: Modifier = Modifier
) {
    val tvUiEnabled = LocalTvUiEnvironment.current.enabled
    val actionShape = neonShape(12.dp)
    val backActionFocusRequester = remember { FocusRequester() }
    val primaryActionFocusRequester = remember { FocusRequester() }
    val backActionInteractionSource = remember { MutableInteractionSource() }
    val primaryActionInteractionSource = remember { MutableInteractionSource() }
    LaunchedEffect(tvUiEnabled, currentPage, totalPages, canContinue) {
        val primaryActionEnabled = currentPage < totalPages - 1 || canContinue
        val introductionPage = currentPage < 3
        if (tvUiEnabled && introductionPage && primaryActionEnabled) {
            delay(80.milliseconds)
            val _ = runCatching { primaryActionFocusRequester.requestFocus() }
        }
    }
    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 8.dp)
            .then(if (tvUiEnabled) Modifier.focusGroup() else Modifier)
            .onPreviewKeyEvent { event ->
                if (!tvUiEnabled || event.type != KeyEventType.KeyDown) {
                    return@onPreviewKeyEvent false
                }
                when (event.key) {
                    Key.DirectionLeft -> {
                        if (currentPage > 0) {
                            val _ = runCatching { backActionFocusRequester.requestFocus() }
                            true
                        } else {
                            false
                        }
                    }
                    Key.DirectionRight -> {
                        val primaryActionEnabled = currentPage < totalPages - 1 || canContinue
                        if (primaryActionEnabled) {
                            val _ = runCatching { primaryActionFocusRequester.requestFocus() }
                            true
                        } else {
                            false
                        }
                    }
                    Key.DirectionUp -> {
                        if (contentFocusRequester != null) {
                            runCatching { contentFocusRequester.requestFocus() }
                                .getOrDefault(false)
                        } else {
                            false
                        }
                    }
                    else -> false
                }
            },
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(modifier = Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
            if (currentPage > 0) {
                OutlinedButton(
                    onClick = onPrevious,
                    modifier = Modifier
                        .height(44.dp)
                        .focusRequester(backActionFocusRequester)
                        .gamepadFocusableCard(
                            enabled = tvUiEnabled,
                            shape = actionShape,
                            interactionSource = backActionInteractionSource,
                            addFocusTarget = false,
                            focusHighlightMode = GamepadFocusHighlightMode.Always
                        ),
                    shape = actionShape,
                    interactionSource = backActionInteractionSource,
                    border = androidx.compose.foundation.BorderStroke(
                        1.dp, 
                        MaterialTheme.colorScheme.outline.copy(alpha = 0.2f)
                    ),
                    contentPadding = androidx.compose.foundation.layout.PaddingValues(horizontal = 16.dp)
                ) {
                    Icon(
                        imageVector = Icons.AutoMirrored.Rounded.ArrowBack,
                        contentDescription = null,
                        modifier = Modifier.size(16.dp)
                    )
                    Spacer(modifier = Modifier.width(6.dp))
                    Text(
                        text = stringResource(R.string.onboarding_back),
                        style = MaterialTheme.typography.labelLarge.copy(
                            fontWeight = FontWeight.Medium,
                            letterSpacing = 0.sp
                        )
                    )
                }
            }
        }
        
        Spacer(modifier = Modifier.width(12.dp))

        Box(modifier = Modifier.weight(1f), contentAlignment = Alignment.CenterEnd) {
            if (currentPage < totalPages - 1) {
                Button(
                    onClick = onNext,
                    modifier = Modifier
                        .height(52.dp)
                        .focusRequester(primaryActionFocusRequester)
                        .gamepadFocusableCard(
                            enabled = tvUiEnabled,
                            shape = actionShape,
                            interactionSource = primaryActionInteractionSource,
                            addFocusTarget = false,
                            focusHighlightMode = GamepadFocusHighlightMode.Always
                        ),
                    shape = actionShape,
                    interactionSource = primaryActionInteractionSource,
                    elevation = androidx.compose.material3.ButtonDefaults.buttonElevation(
                        defaultElevation = 0.dp
                    ),
                    contentPadding = androidx.compose.foundation.layout.PaddingValues(horizontal = 16.dp)
                ) {
                    Text(
                        text = stringResource(R.string.onboarding_next),
                        style = MaterialTheme.typography.labelLarge.copy(
                            fontWeight = FontWeight.Medium,
                            letterSpacing = 0.sp
                        )
                    )
                    Spacer(modifier = Modifier.width(6.dp))
                    Icon(
                        imageVector = Icons.AutoMirrored.Rounded.ArrowForward,
                        contentDescription = null,
                        modifier = Modifier.size(16.dp)
                    )
                }
            } else {
                Button(
                    onClick = onContinue,
                    enabled = canContinue,
                    modifier = Modifier
                        .height(52.dp)
                        .focusRequester(primaryActionFocusRequester)
                        .gamepadFocusableCard(
                            enabled = tvUiEnabled && canContinue,
                            shape = actionShape,
                            interactionSource = primaryActionInteractionSource,
                            addFocusTarget = false,
                            focusHighlightMode = GamepadFocusHighlightMode.Always
                        ),
                    shape = actionShape,
                    interactionSource = primaryActionInteractionSource,
                    colors = androidx.compose.material3.ButtonDefaults.buttonColors(
                        containerColor = MaterialTheme.colorScheme.primary,
                        contentColor = MaterialTheme.colorScheme.onPrimary
                    ),
                    contentPadding = androidx.compose.foundation.layout.PaddingValues(horizontal = 20.dp)
                ) {
                    Text(
                        text = stringResource(R.string.onboarding_get_started),
                        style = MaterialTheme.typography.labelLarge.copy(
                            fontWeight = FontWeight.Bold,
                            letterSpacing = 0.sp
                        )
                    )
                    Spacer(modifier = Modifier.width(8.dp))
                    Icon(
                        imageVector = Icons.AutoMirrored.Rounded.ArrowForward,
                        contentDescription = null,
                        modifier = Modifier.size(18.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun OnboardingSetupContent(
    biosPath: String?,
    gamePath: String?,
    gamePaths: List<String>,
    emulatorDataPath: String?,
    sdCardDataPath: String?,
    biosValid: Boolean,
    gamePathValid: Boolean,
    launchBiosPicker: () -> Unit,
    launchGamePicker: () -> Unit,
    onRemoveGamePath: (String) -> Unit,
    openEmulatorDataLocationDialog: () -> Unit,
    endInset: androidx.compose.ui.unit.Dp,
    modifier: Modifier = Modifier,
    bottomInset: androidx.compose.ui.unit.Dp = 0.dp,
    reserveScrollHintSpace: Boolean = false,
    requestInitialFocus: Boolean = false,
    contentFocusRequester: FocusRequester? = null,
) {
    val fallbackFocusRequester = remember { FocusRequester() }
    val firstSetupFocusRequester = contentFocusRequester ?: fallbackFocusRequester
    LaunchedEffect(requestInitialFocus) {
        if (requestInitialFocus) {
            delay(100.milliseconds)
            val _ = runCatching { firstSetupFocusRequester.requestFocus() }
        }
    }
    val completionProgress = listOf(biosValid, gamePathValid).count { it }
    Row(
        modifier = modifier.padding(end = endInset),
        verticalAlignment = Alignment.Top
    ) {
        if (reserveScrollHintSpace) {
            Spacer(modifier = Modifier.width(36.dp))
        }

        Column(
            modifier = if (reserveScrollHintSpace) Modifier.weight(1f) else Modifier.fillMaxWidth(),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            SetupCard(
                icon = Icons.Rounded.Memory,
                title = stringResource(R.string.onboarding_bios_title),
                description = if (biosPath == null) {
                    stringResource(R.string.onboarding_bios_desc)
                } else {
                    DocumentPathResolver.getFallbackDisplayName(biosPath)
                },
                status = when {
                    biosPath == null -> stringResource(R.string.onboarding_status_required)
                    biosValid -> stringResource(R.string.onboarding_status_ready)
                    else -> stringResource(R.string.onboarding_status_invalid_bios)
                },
                statusColor = when {
                    biosPath == null -> MaterialTheme.colorScheme.tertiary
                    biosValid -> Color(0xFF1B8A5A)
                    else -> MaterialTheme.colorScheme.error
                },
                onClick = launchBiosPicker,
                modifier = Modifier.focusRequester(firstSetupFocusRequester),
                caption = listOf(
                    stringResource(R.string.bios_formats_label, BiosValidator.displayImageFormats),
                    stringResource(R.string.bios_archives_label, BiosArchiveExtractor.displayArchiveFormats)
                )
            )

            Spacer(modifier = Modifier.height(8.dp))

            SetupCard(
                icon = Icons.Rounded.FolderOpen,
                title = stringResource(R.string.onboarding_games_title),
                description = if (gamePaths.isEmpty()) {
                    stringResource(R.string.onboarding_games_desc)
                } else {
                    stringResource(R.string.onboarding_games_selected_count, gamePaths.size)
                },
                status = when {
                    gamePath == null -> stringResource(R.string.onboarding_status_required)
                    gamePathValid -> stringResource(R.string.onboarding_status_ready)
                    else -> stringResource(R.string.onboarding_status_invalid_folder)
                },
                statusColor = when {
                    gamePath == null -> MaterialTheme.colorScheme.tertiary
                    gamePathValid -> Color(0xFF1B8A5A)
                    else -> MaterialTheme.colorScheme.error
                },
                onClick = launchGamePicker
            )

            Spacer(modifier = Modifier.height(8.dp))
            SupportedConsolesCard()
            gamePaths.forEach { path ->
                Surface(
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 3.dp),
                    shape = neonShape(18.dp),
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.72f)
                ) {
                    Row(
                        modifier = Modifier.padding(start = 14.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = DocumentPathResolver.getFallbackDisplayName(path),
                            modifier = Modifier.weight(1f),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                        IconButton(onClick = { onRemoveGamePath(path) }) {
                            Icon(
                                imageVector = Icons.Rounded.DeleteOutline,
                                contentDescription = stringResource(R.string.game_folders_remove)
                            )
                        }
                    }
                }
            }

            Spacer(modifier = Modifier.height(8.dp))

            SetupCard(
                icon = Icons.Rounded.FolderOpen,
                title = stringResource(R.string.emulator_data_location_title),
                description = when {
                    emulatorDataPath.isNullOrBlank() -> stringResource(
                        R.string.emulator_data_location_internal_description
                    )
                    sdCardDataPath != null && emulatorDataPath == sdCardDataPath -> stringResource(
                        R.string.emulator_data_location_sd_card_description
                    )
                    else -> DocumentPathResolver.getFallbackDisplayName(emulatorDataPath)
                },
                status = when {
                    emulatorDataPath.isNullOrBlank() -> stringResource(R.string.emulator_data_location_internal)
                    sdCardDataPath != null && emulatorDataPath == sdCardDataPath -> stringResource(
                        R.string.emulator_data_location_sd_card
                    )
                    else -> stringResource(R.string.onboarding_status_custom_folder)
                },
                statusColor = Color(0xFF1B8A5A),
                onClick = openEmulatorDataLocationDialog
            )

            Spacer(modifier = Modifier.height(10.dp))

            Surface(
                shape = neonShape(24.dp),
                color = MaterialTheme.colorScheme.surface.copy(alpha = 0.92f),
                tonalElevation = 4.dp
            ) {
                Column(modifier = Modifier.padding(20.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            imageVector = Icons.Rounded.CheckCircle,
                            contentDescription = null,
                            tint = MaterialTheme.colorScheme.primary
                        )
                        Spacer(modifier = Modifier.width(10.dp))
                        Text(
                            text = stringResource(R.string.onboarding_hint_title),
                            style = MaterialTheme.typography.titleMedium,
                            color = MaterialTheme.colorScheme.onSurface
                        )
                    }
                    Spacer(modifier = Modifier.height(10.dp))
                    Text(
                        text = stringResource(R.string.onboarding_hint_body, completionProgress, 2),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }

            Spacer(modifier = Modifier.height(10.dp))
            Spacer(modifier = Modifier.height(bottomInset))
        }
    }
}

/** Crisp chevron that fills its bounds, unlike the tiny Material keyboard-arrow glyphs. */
@Composable
private fun NeonChevron(
    expanded: Boolean,
    modifier: Modifier = Modifier,
    color: Color = MaterialTheme.colorScheme.primary
) {
    val rotation by animateFloatAsState(
        targetValue = if (expanded) 180f else 0f,
        animationSpec = tween(durationMillis = 200),
        label = "neon-chevron-rotation"
    )
    Canvas(modifier = modifier.rotate(rotation)) {
        val strokeWidth = size.minDimension * 0.18f
        val topY = size.height * 0.32f
        val bottomY = size.height * 0.68f
        drawLine(
            color = color,
            start = Offset(size.width * 0.16f, topY),
            end = Offset(size.width * 0.5f, bottomY),
            strokeWidth = strokeWidth,
            cap = StrokeCap.Round
        )
        drawLine(
            color = color,
            start = Offset(size.width * 0.5f, bottomY),
            end = Offset(size.width * 0.84f, topY),
            strokeWidth = strokeWidth,
            cap = StrokeCap.Round
        )
    }
}

@Composable
private fun OnboardingSetupScrollHint(
    visible: Boolean,
    scrollProgress: Float,
    modifier: Modifier = Modifier
) {
    val density = LocalDensity.current
    val scrollTravelPx = with(density) { 112.dp.toPx() }
    val clampedScrollProgress = scrollProgress.coerceIn(0f, 1f)
    val bottomFade = (1f - ((clampedScrollProgress - 0.7f) / 0.3f).coerceIn(0f, 1f))
    val hintMotion = rememberInfiniteTransition(label = "onboarding-setup-scroll-hint")
    val arrowOffsetY by hintMotion.animateFloat(
        initialValue = 0f,
        targetValue = 10f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 680),
            repeatMode = RepeatMode.Reverse
        ),
        label = "onboarding-setup-scroll-hint-offset"
    )
    val arrowAlpha by hintMotion.animateFloat(
        initialValue = 0.54f,
        targetValue = 0.92f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 680),
            repeatMode = RepeatMode.Reverse
        ),
        label = "onboarding-setup-scroll-hint-alpha"
    )

    Box(
        modifier = modifier,
        contentAlignment = Alignment.TopCenter
    ) {
        AnimatedVisibility(
            visible = visible,
            enter = fadeIn(tween(180)) + scaleIn(initialScale = 0.9f, animationSpec = tween(180)),
            exit = fadeOut(tween(120)) + scaleOut(targetScale = 0.9f, animationSpec = tween(120))
        ) {
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                modifier = Modifier.graphicsLayer {
                    translationY = clampedScrollProgress * scrollTravelPx + arrowOffsetY
                    alpha = arrowAlpha * bottomFade
                }
            ) {
                Box(
                    modifier = Modifier
                        .width(3.dp)
                        .height(58.dp)
                        .clip(neonShape(2.dp))
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.5f))
                )
                NeonChevron(
                    expanded = false,
                    modifier = Modifier.size(26.dp)
                )
            }
        }
    }
}



@Composable
private fun OnboardingHeroFeature(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    title: String,
    subtitle: String,
    modifier: Modifier = Modifier,
    scene: OnboardingScene? = null,
    showSubtitle: Boolean = true
) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier.widthIn(max = onboardingContentMaxWidth())
    ) {
        if (scene != null) {
            OnboardingSceneCard(scene = scene, modifier = Modifier.fillMaxWidth())
        } else {
            Box(
                modifier = Modifier
                    .size(112.dp)
                    .clip(neonShape(32.dp))
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.14f)),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(56.dp)
                )
            }
        }
        Spacer(modifier = Modifier.height(28.dp))
        Text(
            text = title,
            style = MaterialTheme.typography.displaySmall.copy(
                fontWeight = FontWeight.Bold,
                letterSpacing = (-0.5).sp
            ),
            color = MaterialTheme.colorScheme.onBackground,
            textAlign = TextAlign.Center
        )
        if (showSubtitle) {
            Spacer(modifier = Modifier.height(12.dp))
            Text(
                text = subtitle,
                style = MaterialTheme.typography.bodyLarge.copy(lineHeight = 24.sp),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(horizontal = 8.dp)
            )
        }
    }
}

private data class OnboardingFact(
    val icon: androidx.compose.ui.graphics.vector.ImageVector,
    val text: String
)

@Composable
private fun OnboardingInfoCard(
    facts: List<OnboardingFact>,
    note: String,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier
            .widthIn(max = 520.dp)
            .fillMaxWidth(),
        shape = neonShape(24.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.94f),
        tonalElevation = 4.dp
    ) {
        Column(
            modifier = Modifier.padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            facts.forEach { fact ->
                Row(
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                    verticalAlignment = Alignment.Top
                ) {
                    Icon(
                        imageVector = fact.icon,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(20.dp)
                    )
                    Text(
                        text = fact.text,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            Text(
                text = note,
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.8f)
            )
        }
    }
}

/**
 * [selectedProfile] is derived from the effective settings values, so it is
 * [PerformanceProfiles.CUSTOM] (no card selected) when they match no preset.
 */
@Composable
private fun OnboardingPerformanceProfileContent(
    selectedProfile: Int,
    onSelectProfile: (Int) -> Unit,
    requestInitialFocus: Boolean = false,
    contentFocusRequester: FocusRequester? = null,
    modifier: Modifier = Modifier
) {
    val fallbackFocusRequester = remember { FocusRequester() }
    val firstProfileFocusRequester = contentFocusRequester ?: fallbackFocusRequester
    LaunchedEffect(requestInitialFocus) {
        if (requestInitialFocus) {
            delay(100.milliseconds)
            val _ = runCatching { firstProfileFocusRequester.requestFocus() }
        }
    }
    Column(
        modifier = modifier,
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        ProfileCard(
            title = stringResource(R.string.onboarding_profile_safe_title),
            description = stringResource(R.string.onboarding_profile_safe_desc),
            selected = selectedProfile == PerformanceProfiles.SAFE,
            onClick = { onSelectProfile(PerformanceProfiles.SAFE) },
            modifier = Modifier.focusRequester(firstProfileFocusRequester)
        )
        Spacer(modifier = Modifier.height(12.dp))
        ProfileCard(
            title = stringResource(R.string.onboarding_profile_fast_title),
            description = stringResource(R.string.onboarding_profile_fast_desc),
            selected = selectedProfile == PerformanceProfiles.FAST,
            onClick = { onSelectProfile(PerformanceProfiles.FAST) }
        )
        Spacer(modifier = Modifier.height(12.dp))
        ProfileCard(
            title = stringResource(R.string.onboarding_profile_ultra_title),
            description = stringResource(R.string.onboarding_profile_ultra_desc),
            selected = selectedProfile == PerformanceProfiles.ULTRA,
            onClick = { onSelectProfile(PerformanceProfiles.ULTRA) }
        )
        if (selectedProfile == PerformanceProfiles.CUSTOM) {
            Spacer(modifier = Modifier.height(12.dp))
            Text(
                text = stringResource(R.string.settings_performance_preset_custom),
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

@Composable
private fun ProfileCard(
    title: String,
    description: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val interactionSource = remember { MutableInteractionSource() }
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .gamepadFocusableCard(
                shape = neonShape(32.dp),
                interactionSource = interactionSource,
                addFocusTarget = false,
                focusHighlightMode = GamepadFocusHighlightMode.Always
            ),
        shape = neonShape(32.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.9f),
        tonalElevation = if (selected) 6.dp else 2.dp,
        border = androidx.compose.foundation.BorderStroke(
            1.dp,
            if (selected) MaterialTheme.colorScheme.primary.copy(alpha = 0.6f)
            else MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.4f)
        ),
        interactionSource = interactionSource,
        onClick = onClick
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 20.dp, vertical = 20.dp),
            horizontalArrangement = Arrangement.spacedBy(16.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                imageVector = if (selected) Icons.Rounded.RadioButtonChecked else Icons.Rounded.RadioButtonUnchecked,
                contentDescription = null,
                tint = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant
            )
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onSurface
                )
                Spacer(modifier = Modifier.height(4.dp))
                Text(
                    text = description,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
    }
}

@Composable
private fun OnboardingDriveContent(modifier: Modifier = Modifier) {
    OnboardingInfoCard(
        facts = listOf(
            OnboardingFact(Icons.Rounded.CheckCircle, stringResource(R.string.onboarding_drive_included)),
            OnboardingFact(Icons.Rounded.Block, stringResource(R.string.onboarding_drive_excluded)),
            OnboardingFact(Icons.Rounded.Schedule, stringResource(R.string.onboarding_drive_schedule))
        ),
        note = stringResource(R.string.onboarding_drive_note),
        modifier = modifier
    )
}

@Composable
private fun OnboardingAccountContent(modifier: Modifier = Modifier) {
    OnboardingInfoCard(
        facts = listOf(
            OnboardingFact(Icons.Rounded.Cloud, stringResource(R.string.onboarding_account_cloud)),
            OnboardingFact(Icons.Rounded.Leaderboard, stringResource(R.string.onboarding_account_community)),
            OnboardingFact(Icons.Rounded.Lock, stringResource(R.string.onboarding_account_privacy))
        ),
        note = stringResource(R.string.onboarding_account_note),
        modifier = modifier
    )
}

@Composable
@Suppress("unused")
private fun ChipsetInfoDialog(
    chipsetInfo: DeviceChipsetInfo,
    onDismiss: () -> Unit
) {
    val familyLabel = when (chipsetInfo.family) {
        DeviceChipsetFamily.Snapdragon -> stringResource(R.string.gpu_chipset_snapdragon_title)
        DeviceChipsetFamily.MediaTek -> stringResource(R.string.gpu_chipset_mediatek_title)
        DeviceChipsetFamily.Exynos -> stringResource(R.string.settings_device_profile_family_exynos)
        DeviceChipsetFamily.Tensor -> stringResource(R.string.settings_device_profile_family_tensor)
        DeviceChipsetFamily.Unknown -> stringResource(R.string.settings_device_profile_family_generic)
    }
    val recommendedProfile = when (chipsetInfo.family) {
        DeviceChipsetFamily.Snapdragon -> "${stringResource(R.string.gpu_chipset_snapdragon_title)} / ${stringResource(R.string.gpu_adreno_title)}"
        DeviceChipsetFamily.MediaTek -> stringResource(
            R.string.onboarding_chipset_dialog_recommend_mediatek,
            stringResource(R.string.gpu_chipset_mediatek_title),
            stringResource(R.string.gpu_mali_title),
            stringResource(R.string.gpu_powervr_title)
        )
        else -> stringResource(R.string.onboarding_chipset_dialog_recommend_manual)
    }

    AlertDialog(
        onDismissRequest = onDismiss,
        icon = {
            Icon(
                imageVector = Icons.Rounded.Info,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        },
        title = {
            Text(text = stringResource(R.string.onboarding_chipset_dialog_title))
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                ChipsetInfoRow(
                    label = stringResource(R.string.onboarding_chipset_dialog_family),
                    value = familyLabel
                )
                ChipsetInfoRow(
                    label = stringResource(R.string.onboarding_chipset_dialog_recommended),
                    value = recommendedProfile
                )
                ChipsetInfoRow(
                    label = stringResource(R.string.onboarding_chipset_dialog_soc),
                    value = chipsetInfo.socModel.ifBlank { stringResource(R.string.settings_not_set) }
                )
                ChipsetInfoRow(
                    label = stringResource(R.string.onboarding_chipset_dialog_hardware),
                    value = chipsetInfo.hardware.ifBlank { stringResource(R.string.settings_not_set) }
                )
                ChipsetInfoRow(
                    label = stringResource(R.string.onboarding_chipset_dialog_device),
                    value = chipsetInfo.deviceModel.ifBlank { stringResource(R.string.settings_not_set) }
                )
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text(text = stringResource(R.string.onboarding_chipset_dialog_ok))
            }
        },
        shape = neonShape(24.dp)
    )
}

@Composable
private fun ChipsetInfoRow(
    label: String,
    value: String
) {
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
            color = MaterialTheme.colorScheme.primary
        )
        Text(
            text = value,
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurface
        )
    }
}






@Composable
private fun SetupCard(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    title: String,
    description: String,
    status: String,
    statusColor: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    caption: List<String> = emptyList()
) {
    val interactionSource = remember { MutableInteractionSource() }
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .padding(vertical = 4.dp)
            .gamepadFocusableCard(
                shape = neonShape(32.dp),
                interactionSource = interactionSource,
                addFocusTarget = false,
                focusHighlightMode = GamepadFocusHighlightMode.Always
            ),
        shape = neonShape(32.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.88f),
        tonalElevation = 2.dp,
        onClick = onClick,
        interactionSource = interactionSource,
        border = androidx.compose.foundation.BorderStroke(
            1.dp, 
            MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.4f)
        )
    ) {
        Column(modifier = Modifier.padding(horizontal = 20.dp, vertical = 20.dp)) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(52.dp)
                        .clip(neonShape(18.dp))
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.08f)),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = icon,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                        modifier = Modifier.size(26.dp)
                    )
                }
                
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = title,
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Spacer(modifier = Modifier.height(2.dp))
                    Text(
                        text = description,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                    caption.forEach { line ->
                        Spacer(modifier = Modifier.height(3.dp))
                        Text(
                            text = line,
                            style = MaterialTheme.typography.labelMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.82f)
                        )
                    }
                }
            }

            Spacer(modifier = Modifier.height(16.dp))

            Surface(
                shape = CircleShape,
                color = statusColor.copy(alpha = 0.12f)
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 6.dp),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Box(
                        modifier = Modifier
                            .size(6.dp)
                            .clip(CircleShape)
                            .background(statusColor)
                    )
                    Text(
                        text = status,
                        style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
                        color = statusColor
                    )
                }
            }
        }
    }
}


@Composable
internal fun SupportedConsolesCard() {
    var showFormats by remember { mutableStateOf(false) }
    Surface(
        modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
        shape = neonShape(32.dp),
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.88f),
        tonalElevation = 2.dp,
        border = androidx.compose.foundation.BorderStroke(
            1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.65f)
        )
    ) {
        Column(modifier = Modifier.padding(horizontal = 20.dp, vertical = 20.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                Box(
                    modifier = Modifier.size(52.dp).clip(neonShape(18.dp))
                        .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.08f)),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(Icons.Rounded.Gamepad, contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(26.dp))
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = stringResource(R.string.onboarding_supported_consoles),
                        style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onSurface
                    )
                    Spacer(modifier = Modifier.height(2.dp))
                    val consoleNames = listOf(
                        stringResource(R.string.home_platform_ps2),
                        stringResource(R.string.home_platform_arcade)
                    )
                    Text(
                        text = consoleNames.joinToString(" · "),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            Spacer(modifier = Modifier.height(12.dp))
            OutlinedButton(
                onClick = { showFormats = !showFormats },
                shape = neonShape(18.dp),
                colors = ButtonDefaults.outlinedButtonColors(
                    contentColor = MaterialTheme.colorScheme.primary,
                    containerColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.10f)
                ),
                border = androidx.compose.foundation.BorderStroke(
                    1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.55f)
                )
            ) {
                Text(
                    text = stringResource(R.string.formats_title),
                    modifier = Modifier.weight(1f, fill = false)
                )
                Spacer(modifier = Modifier.width(8.dp))
                NeonChevron(
                    expanded = showFormats,
                    modifier = Modifier.size(16.dp)
                )
            }
            AnimatedVisibility(visible = showFormats) {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    listOf(
                        R.string.home_platform_ps2 to ".bin  .chd  .cso  .elf  .gz  .img  .iso  .mdf  .zso",
                        R.string.home_platform_arcade to ".acgame"
                    ).forEach { (platform, formats) ->
                        Column {
                            Text(stringResource(platform),
                                style = MaterialTheme.typography.labelLarge,
                                color = MaterialTheme.colorScheme.onSurface)
                            Text(formats, style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                    }
                }
            }
        }
    }
}

