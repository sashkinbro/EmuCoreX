// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.detail

import com.sbro.emucorex.tv.TvPageStart
import com.sbro.emucorex.ui.common.tvReadable
import com.sbro.emucorex.data.ps2.Ps2CatalogDetails
import androidx.compose.material.icons.rounded.Circle
import com.sbro.emucorex.tv.TvVideoPlayer
import com.sbro.emucorex.tv.TvImageViewer
import com.sbro.emucorex.ui.common.FadingLazyRow
import android.annotation.SuppressLint
import android.app.Activity
import android.content.ContentValues
import android.content.Context
import android.content.ContextWrapper
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Build
import android.provider.MediaStore
import android.view.ViewGroup
import android.widget.Toast
import androidx.compose.animation.animateContentSize
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsIgnoringVisibility
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CalendarToday
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.SmartDisplay
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.VideoLibrary
import com.sbro.emucorex.ui.common.cardOutline
import com.sbro.emucorex.ui.common.focusFrame
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.IconButton
import com.sbro.emucorex.ui.theme.style.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.sbro.emucorex.ui.common.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.window.DialogWindowProvider
import androidx.core.net.toUri
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.viewmodel.compose.viewModel
import com.pierfrancescosoffritti.androidyoutubeplayer.core.player.YouTubePlayer
import com.pierfrancescosoffritti.androidyoutubeplayer.core.player.listeners.AbstractYouTubePlayerListener
import com.pierfrancescosoffritti.androidyoutubeplayer.core.player.options.IFramePlayerOptions
import com.pierfrancescosoffritti.androidyoutubeplayer.core.player.views.YouTubePlayerView
import com.sbro.emucorex.R
import com.sbro.emucorex.core.GamepadManager
import com.sbro.emucorex.core.LocalTvUiEnvironment
import com.sbro.emucorex.core.motionPageFling
import com.sbro.emucorex.data.compat.CompatibilityEntry
import com.sbro.emucorex.data.compat.CompatibilityStatus
import com.sbro.emucorex.ui.common.GameCoverArt
import com.sbro.emucorex.ui.common.ScreenTopBar
import com.sbro.emucorex.ui.common.RequestFocusOnResume
import com.sbro.emucorex.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucorex.ui.common.rememberDebouncedClick
import com.sbro.emucorex.ui.common.shimmer
import com.sbro.emucorex.ui.common.tvFocusGroup
import com.sbro.emucorex.ui.common.appStatusBarTopPadding
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.common.fadingVerticalScroll

@OptIn(ExperimentalLayoutApi::class)
@SuppressLint("SetJavaScriptEnabled", "ConfigurationScreenWidthHeight")
@Composable
fun GameDetailScreen(
    catalogGameId: Long,
    onBackClick: () -> Unit,
    viewModel: GameDetailViewModel = viewModel()
) {
    val uiState by viewModel.uiState.collectAsState()
    val configuration = LocalConfiguration.current
    val tv = LocalTvUiEnvironment.current.enabled
    val isLandscape = !tv && configuration.screenWidthDp > configuration.screenHeightDp
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()
    val debouncedBack = rememberDebouncedClick(onClick = onBackClick)
    val selectedScreenshotIndex = rememberSaveable { mutableIntStateOf(-1) }
    val selectedVideoIndex = rememberSaveable { mutableIntStateOf(-1) }
    var showSignInDialog by rememberSaveable { mutableStateOf(false) }
    val horizontalInset = ScreenHorizontalPadding
    val contentMaxWidth = if (isLandscape) 760.dp else Dp.Unspecified
    val heroMaxWidth = if (isLandscape) 240.dp else Dp.Unspecified
    val backFocusRequester = remember { FocusRequester() }
    // On a TV the page starts at its first control, and there is no back button on it.
    val shouldRequestGamepadFocus = !tv && remember { GamepadManager.isGamepadConnected() }

    LaunchedEffect(catalogGameId) {
        viewModel.loadGame(catalogGameId)
    }

    val catalog = uiState.catalogDetails
    val heroImage = catalog?.coverUrl ?: catalog?.heroUrl
    val comments = uiState.comments

    LaunchedEffect(uiState.isLoading, shouldRequestGamepadFocus, catalog?.name) {
        if (!uiState.isLoading && shouldRequestGamepadFocus) {
            backFocusRequester.requestFocus()
        }
    }
    RequestFocusOnResume(
        focusRequester = backFocusRequester,
        enabled = shouldRequestGamepadFocus && !uiState.isLoading
    )

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(horizontalSystemBarPadding)
            .fadingVerticalScroll(rememberScrollState())
    ) {
        Spacer(modifier = Modifier.height(topInset))
        // The same top bar as every other screen, carrying the game's name once it has loaded.
        // On a TV the name stands beside the cover.
        if (tv && (uiState.isLoading || catalog != null)) Spacer(Modifier.height(8.dp)) else ScreenTopBar(
            title = catalog?.name.orEmpty(),
            onBackClick = debouncedBack,
            backButtonModifier = Modifier.focusRequester(backFocusRequester),
            modifier = Modifier
                .widthIn(max = contentMaxWidth)
                .fillMaxWidth()
                .align(Alignment.CenterHorizontally)
                .padding(start = horizontalInset, end = horizontalInset, top = 12.dp, bottom = 12.dp)
        )

        if (uiState.isLoading) {
            DetailSkeleton(
                isInstalledGame = false,
                horizontalInset = horizontalInset
            )
        } else if (catalog == null) {
            EmptyDetailState(
                isCatalogAvailable = uiState.isCatalogAvailable,
                modifier = Modifier.padding(20.dp)
            )
        } else {
            val title = catalog.name

            if (tv) TvGameHead(title, heroImage, catalog) else Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = horizontalInset),
                contentAlignment = Alignment.Center
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth(if (isLandscape) 0.4f else 1f)
                        .widthIn(max = heroMaxWidth)
                        .aspectRatio(2f / 3f)
                        .clip(neonShape(28.dp))
                ) {
                    GameCoverArt(
                        coverPath = heroImage,
                        fallbackTitle = title,
                        modifier = Modifier.fillMaxSize(),
                        contentScale = ContentScale.FillHeight
                    )
                }
            }

            Column(
                modifier = Modifier.padding(vertical = 16.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                if (!tv) Text(
                    text = title,
                    style = MaterialTheme.typography.headlineMedium.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onBackground,
                    modifier = Modifier
                        .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                        .widthIn(max = contentMaxWidth)
                        .padding(horizontal = horizontalInset)
                )

                if (!tv) Box(
                    modifier = Modifier
                        .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                        .widthIn(max = contentMaxWidth)
                        .padding(horizontal = horizontalInset)
                ) {
                    MetaRow(
                        year = catalog.year,
                        rating = catalog.rating,
                        serial = catalog.primarySerial
                    )
                }

                catalog.compatibility?.takeUnless { tv }?.let { compatibility ->
                    Box(
                        modifier = Modifier
                            .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                            .widthIn(max = contentMaxWidth)
                            .padding(horizontal = horizontalInset)
                    ) {
                        CompatibilitySection(compatibility = compatibility)
                    }
                }

                if (!tv && catalog.genres.isNotEmpty()) {
                    Box(
                        modifier = Modifier
                            .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                            .widthIn(max = contentMaxWidth)
                            .padding(horizontal = horizontalInset)
                    ) {
                        FlowRow(
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                            verticalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            catalog.genres.forEach { genre ->
                                GenreChip(text = genre)
                            }
                        }
                    }
                }

                val description = catalog.overviewText()
                if (!tv && !description.isNullOrBlank()) {
                    Box(
                        modifier = Modifier
                            .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                            .widthIn(max = contentMaxWidth)
                            .padding(horizontal = horizontalInset)
                    ) {
                        ExpandableInfoSection(
                            label = stringResource(R.string.detail_overview),
                            value = description
                        )
                    }
                    Box(
                        modifier = Modifier
                            .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                            .widthIn(max = contentMaxWidth)
                            .padding(horizontal = horizontalInset)
                    ) {
                        DetailSourceCard(
                            text = stringResource(R.string.detail_igdb_source_note)
                        )
                    }
                }

                if (catalog.screenshots.isNotEmpty()) {
                    Box(
                        modifier = Modifier
                            .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                            .widthIn(max = contentMaxWidth)
                            .padding(horizontal = horizontalInset)
                    ) {
                        MediaSectionTitle(
                            icon = Icons.Rounded.VideoLibrary,
                            title = stringResource(R.string.detail_screenshots)
                        )
                    }
                    FadingLazyRow(
                        modifier = Modifier.tvFocusGroup(),
                        contentPadding = PaddingValues(horizontal = horizontalInset),
                        horizontalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        itemsIndexed(catalog.screenshots, key = { index, item -> "$index-$item" }) { index, screenshot ->
                            ScreenshotCard(
                                imageUrl = screenshot,
                                title = title,
                                onClick = { selectedScreenshotIndex.intValue = index }
                            )
                        }
                    }
                }

                if (catalog.videos.isNotEmpty()) {
                    Box(
                        modifier = Modifier
                            .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                            .widthIn(max = contentMaxWidth)
                            .padding(horizontal = horizontalInset)
                    ) {
                        MediaSectionTitle(
                            icon = Icons.Rounded.SmartDisplay,
                            title = stringResource(R.string.detail_videos)
                        )
                    }
                    FadingLazyRow(
                        modifier = Modifier.tvFocusGroup(),
                        contentPadding = PaddingValues(horizontal = horizontalInset),
                        horizontalArrangement = Arrangement.spacedBy(12.dp)
                    ) {
                        itemsIndexed(catalog.videos, key = { index, item -> "$index-$item" }) { index, video ->
                            VideoCard(
                                youtubeId = video,
                                title = title,
                                onClick = { selectedVideoIndex.intValue = index }
                            )
                        }
                    }
                }

                Box(
                    modifier = Modifier
                        .then(if (isLandscape) Modifier.align(Alignment.CenterHorizontally) else Modifier)
                        .widthIn(max = contentMaxWidth)
                        .padding(horizontal = horizontalInset)
                ) {
                    GameCommentsSection(
                        comments = comments,
                        ratingSummary = uiState.ratingSummary,
                        isLoading = uiState.isCommentsLoading,
                        loadFailed = uiState.commentsLoadFailed,
                        signedIn = uiState.account != null,
                        isSubmitting = uiState.isCommentSubmitting,
                        submitError = uiState.commentSubmitError,
                        onSubmit = viewModel::submitComment,
                        onClearSubmitError = viewModel::clearCommentSubmitError,
                        onSignInClick = { showSignInDialog = true }
                    )
                }
            }
        }

        Spacer(modifier = Modifier.height(bottomInset))
    }

    if (catalog != null && selectedScreenshotIndex.intValue >= 0) {
        ScreenshotViewerOverlay(
            title = catalog.name,
            screenshots = catalog.screenshots,
            startIndex = selectedScreenshotIndex.intValue,
            onDismiss = { selectedScreenshotIndex.intValue = -1 }
        )
    }

    val authContext = LocalContext.current
    LaunchedEffect(uiState.authMessageRes, uiState.authError) {
        uiState.authMessageRes?.let { Toast.makeText(authContext, it, Toast.LENGTH_SHORT).show() }
        uiState.authError?.let { Toast.makeText(authContext, it, Toast.LENGTH_LONG).show() }
        if (uiState.authMessageRes != null || uiState.authError != null) viewModel.clearAuthMessages()
    }
    LaunchedEffect(uiState.account) {
        if (uiState.account != null) showSignInDialog = false
    }
    if (showSignInDialog && uiState.account == null) {
        CommentSignInDialog(
            isLoading = uiState.isAuthLoading,
            onDismiss = { showSignInDialog = false },
            onSignIn = viewModel::signIn,
            onCreateAccount = viewModel::createAccount,
            onResetPassword = viewModel::sendPasswordReset,
            onGoogleSignIn = viewModel::signInWithGoogle
        )
    }

    if (catalog != null && selectedVideoIndex.intValue >= 0) {
        VideoPlayerOverlay(
            title = catalog.name,
            videoIds = catalog.videos,
            startIndex = selectedVideoIndex.intValue,
            onDismiss = { selectedVideoIndex.intValue = -1 }
        )
    }
}

@Composable
private fun DetailSkeleton(
    isInstalledGame: Boolean,
    horizontalInset: Dp
) {
    if (LocalTvUiEnvironment.current.enabled) return TvDetailSkeleton()
    Column(
        modifier = Modifier.padding(vertical = 10.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        SkeletonBlock(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = horizontalInset)
                .aspectRatio(2f / 3f)
                .clip(neonShape(28.dp))
        )
        SkeletonBlock(
            modifier = Modifier
                .padding(horizontal = horizontalInset)
                .fillMaxWidth(0.72f)
                .height(34.dp)
                .clip(neonShape(14.dp))
        )
        Row(
            modifier = Modifier.padding(horizontal = horizontalInset),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            repeat(3) {
                SkeletonBlock(
                    modifier = Modifier
                        .height(36.dp)
                        .width(if (it == 2) 132.dp else 72.dp)
                        .clip(neonShape(999.dp))
                )
            }
        }
        SkeletonBlock(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = horizontalInset)
                .height(58.dp)
                .clip(neonShape(18.dp))
        )

        if (isInstalledGame) {
            repeat(2) {
                SkeletonBlock(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = horizontalInset)
                        .height(74.dp)
                        .clip(neonShape(16.dp))
                )
            }
            SkeletonBlock(
                modifier = Modifier
                    .padding(horizontal = horizontalInset)
                    .width(128.dp)
                    .height(24.dp)
                    .clip(neonShape(10.dp))
            )
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = horizontalInset),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                repeat(5) {
                    SkeletonBlock(
                        modifier = Modifier
                            .weight(1f)
                            .height(72.dp)
                            .clip(neonShape(14.dp))
                    )
                }
            }
        }

        SkeletonBlock(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = horizontalInset)
                .height(144.dp)
                .clip(neonShape(16.dp))
        )
        SkeletonBlock(
            modifier = Modifier
                .padding(horizontal = horizontalInset)
                .width(156.dp)
                .height(24.dp)
                .clip(neonShape(10.dp))
        )
        FadingLazyRow(
            contentPadding = PaddingValues(horizontal = horizontalInset),
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            items(3) {
                SkeletonBlock(
                    modifier = Modifier
                        .width(220.dp)
                        .height(130.dp)
                        .clip(neonShape(18.dp))
                )
            }
        }
    }
}

@Composable
private fun SkeletonBlock(modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.4f))
            .shimmer()
    )
}

@Composable
private fun EmptyDetailState(
    isCatalogAvailable: Boolean,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(22.dp),
        color = MaterialTheme.colorScheme.surface
    ) {
        Column(
            modifier = Modifier.padding(20.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Text(
                text = stringResource(R.string.detail_no_data_title),
                style = MaterialTheme.typography.titleLarge,
                color = MaterialTheme.colorScheme.onSurface,
                fontWeight = FontWeight.Bold
            )
            Text(
                text = stringResource(
                    if (isCatalogAvailable) R.string.detail_no_data_body
                    else R.string.detail_catalog_missing_body
                ),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

private fun Ps2CatalogDetails.overviewText(): String? =
    storyline?.takeIf { it.isNotBlank() } ?: summary?.takeIf { it.isNotBlank() }

/** The top of the page on a TV: the cover, and beside it all there is to read. */
@Composable
private fun TvGameHead(title: String, cover: String?, catalog: Ps2CatalogDetails) {
    val overviewFocus = remember { FocusRequester() }
    TvPageStart { overviewFocus.requestFocus() }
    Row(Modifier.fillMaxWidth().padding(horizontal = ScreenHorizontalPadding), horizontalArrangement = Arrangement.spacedBy(32.dp)) {
        GameCoverArt(
            coverPath = cover,
            fallbackTitle = title,
            modifier = Modifier.width(TV_COVER_WIDTH).aspectRatio(2f / 3f).clip(neonShape(24.dp)),
            contentScale = ContentScale.Crop
        )
        Column(Modifier.weight(1f).padding(top = 4.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            Text(
                text = title,
                style = MaterialTheme.typography.headlineLarge.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onBackground
            )
            MetaRow(year = catalog.year, rating = catalog.rating, serial = catalog.primarySerial) {
                catalog.compatibility?.let { compatibility ->
                    MetaChip(
                        icon = Icons.Rounded.Circle,
                        text = listOfNotNull(
                            stringResource(detailCompatibilityStatusRes(compatibility.status)),
                            compatibility.region?.takeIf { it.isNotBlank() }
                        ).joinToString(" · "),
                        tint = compatibilityStatusColor(compatibility.status)
                    )
                }
            }
            if (catalog.genres.isNotEmpty()) {
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    catalog.genres.forEach { GenreChip(text = it) }
                }
            }
            catalog.overviewText()?.let {
                Box(Modifier.focusRequester(overviewFocus)) {
                    ExpandableInfoSection(label = stringResource(R.string.detail_overview), value = it, collapsedMaxChars = 420)
                }
                Text(
                    text = stringResource(R.string.detail_igdb_source_note),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
    }
}

@Composable
private fun TvDetailSkeleton() {
    Row(Modifier.fillMaxWidth().padding(horizontal = ScreenHorizontalPadding), horizontalArrangement = Arrangement.spacedBy(32.dp)) {
        SkeletonBlock(Modifier.width(TV_COVER_WIDTH).aspectRatio(2f / 3f).clip(neonShape(24.dp)))
        Column(Modifier.weight(1f).padding(top = 4.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
            SkeletonBlock(Modifier.fillMaxWidth(0.6f).height(36.dp).clip(neonShape(14.dp)))
            SkeletonBlock(Modifier.fillMaxWidth(0.4f).height(32.dp).clip(neonShape(999.dp)))
            SkeletonBlock(Modifier.fillMaxWidth().height(150.dp).clip(neonShape(18.dp)))
        }
    }
}

private val TV_COVER_WIDTH = 216.dp

@Composable
private fun MetaRow(
    year: Int?,
    rating: Double?,
    serial: String?,
    more: @Composable () -> Unit = {}
) {
    FlowRow(
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        year?.let {
            MetaChip(
                icon = Icons.Rounded.CalendarToday,
                text = it.toString()
            )
        }
        rating?.let {
            MetaChip(
                icon = Icons.Rounded.Star,
                text = String.format(Locale.US, "%.1f", it / 10.0)
            )
        }
        serial?.takeIf { it.isNotBlank() }?.let {
            MetaChip(
                icon = Icons.Rounded.Save,
                text = it
            )
        }
        more()
    }
}

@Composable
private fun MetaChip(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    text: String,
    tint: Color = MaterialTheme.colorScheme.primary
) {
    Surface(
        shape = neonShape(999.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.5f)
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = tint,
                modifier = Modifier.size(16.dp)
            )
            Text(
                text = text,
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.onSurface
            )
        }
    }
}

@Composable
private fun GenreChip(text: String) {
    Surface(
        shape = neonShape(999.dp),
        color = MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
    ) {
        Text(
            text = text,
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
            style = MaterialTheme.typography.labelLarge,
            color = MaterialTheme.colorScheme.primary
        )
    }
}

@Composable
private fun CompatibilitySection(
    compatibility: CompatibilityEntry
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 1.dp
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = stringResource(R.string.core_compatibility_title),
                style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface
            )
            CompatibilityInfoRow(
                label = stringResource(R.string.core_compatibility_status),
                value = stringResource(detailCompatibilityStatusRes(compatibility.status)),
                accent = compatibilityStatusColor(compatibility.status)
            )
            compatibility.region?.takeIf { it.isNotBlank() }?.let { region ->
                CompatibilityInfoRow(
                    label = stringResource(R.string.core_compatibility_region),
                    value = region
                )
            }
        }
    }
}

@Composable
private fun CompatibilityInfoRow(
    label: String,
    value: String,
    accent: Color = MaterialTheme.colorScheme.primary
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(
            modifier = Modifier
                .size(10.dp)
                .clip(CircleShape)
                .background(accent)
        )
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Text(
                text = value,
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurface
            )
        }
    }
}

@Composable
private fun compatibilityStatusColor(status: CompatibilityStatus): Color {
    return when (status) {
        CompatibilityStatus.PERFECT -> Color(0xFF2E7D32)
        CompatibilityStatus.PLAYABLE -> Color(0xFF1B5E20)
        CompatibilityStatus.IN_GAME -> Color(0xFFEF6C00)
        CompatibilityStatus.INTRO -> Color(0xFF8E24AA)
        CompatibilityStatus.NOTHING -> Color(0xFFC62828)
        CompatibilityStatus.UNKNOWN -> MaterialTheme.colorScheme.primary
    }
}

private fun detailCompatibilityStatusRes(status: CompatibilityStatus): Int {
    return when (status) {
        CompatibilityStatus.UNKNOWN -> R.string.core_compatibility_unknown
        CompatibilityStatus.NOTHING -> R.string.core_compatibility_nothing
        CompatibilityStatus.INTRO -> R.string.core_compatibility_intro
        CompatibilityStatus.IN_GAME -> R.string.core_compatibility_in_game
        CompatibilityStatus.PLAYABLE -> R.string.core_compatibility_playable
        CompatibilityStatus.PERFECT -> R.string.core_compatibility_perfect
    }
}

@Composable
private fun ExpandableInfoSection(
    label: String,
    value: String,
    collapsedMaxChars: Int = 200
) {
    var expanded by remember(value) { mutableStateOf(false) }
    val trimmedValue = value.trim()
    val canExpand = trimmedValue.length > collapsedMaxChars
    val displayValue = when {
        expanded || !canExpand -> trimmedValue
        else -> trimmedValue.take(collapsedMaxChars).trimEnd() + "..."
    }
    val interactionSource = remember { MutableInteractionSource() }
    val shape = neonShape(16.dp)

    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .then(
                if (canExpand) {
                    Modifier
                        .focusFrame(shape)
                        .clickable(
                            interactionSource = interactionSource,
                            indication = null,
                            onClick = { expanded = !expanded }
                        )
                } else {
                    Modifier.tvReadable(shape)
                }
            )
            .animateContentSize(
                animationSpec = spring(
                    dampingRatio = Spring.DampingRatioNoBouncy,
                    stiffness = Spring.StiffnessLow
                )
            ),
        shape = shape,
        color = MaterialTheme.colorScheme.surface,
        tonalElevation = 1.dp
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Text(
                text = displayValue,
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurface
            )
            if (canExpand) {
                Text(
                    text = stringResource(
                        if (expanded) R.string.detail_show_less
                        else R.string.detail_show_more
                    ),
                    style = MaterialTheme.typography.labelLarge,
                    color = MaterialTheme.colorScheme.primary
                )
            }
        }
    }
}

@Composable
private fun DetailSourceCard(
    text: String,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.42f),
        tonalElevation = 0.dp,
        shadowElevation = 0.dp
    ) {
        Text(
            text = text,
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp)
        )
    }
}

@Composable
private fun MediaSectionTitle(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    title: String
) {
    Row(
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Icon(
            imageVector = icon,
            contentDescription = null,
            tint = MaterialTheme.colorScheme.primary,
            modifier = Modifier.size(18.dp)
        )
        Text(
            text = title,
            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
            color = MaterialTheme.colorScheme.onSurface
        )
    }
}

@Composable
private fun ScreenshotCard(
    imageUrl: String,
    title: String,
    onClick: () -> Unit
) {
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .width(220.dp),
        shape = shape,
        border = cardOutline(),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f),
        onClick = onClick
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(130.dp)
                .clip(neonShape(18.dp))
        ) {
            GameCoverArt(
                coverPath = imageUrl,
                fallbackTitle = title,
                modifier = Modifier.fillMaxSize(),
                contentScale = ContentScale.Crop
            )
        }
    }
}

@Composable
private fun VideoCard(
    youtubeId: String,
    title: String,
    onClick: () -> Unit
) {
    val shape = neonShape(18.dp)
    Surface(
        modifier = Modifier
            .width(232.dp),
        shape = shape,
        border = cardOutline(),
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.28f),
        onClick = onClick
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .aspectRatio(16f / 9f)
                .clip(neonShape(18.dp))
                .background(MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.5f))
        ) {
            GameCoverArt(
                coverPath = youtubeThumbnailUrl(youtubeId),
                fallbackTitle = title,
                modifier = Modifier.fillMaxSize(),
                contentScale = ContentScale.Crop
            )
            Box(
                modifier = Modifier
                    .matchParentSize()
                    .background(
                        Brush.verticalGradient(
                            colors = listOf(
                                Color.Transparent,
                                Color.Transparent,
                                Color.Black.copy(alpha = 0.22f)
                            )
                        )
                    )
            )
            Box(
                modifier = Modifier
                    .align(Alignment.Center)
                    .clip(CircleShape)
                    .background(Color.Black.copy(alpha = 0.55f))
                    .padding(14.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.PlayArrow,
                    contentDescription = null,
                    tint = Color.White,
                    modifier = Modifier.size(24.dp)
                )
            }
            Surface(
                modifier = Modifier
                    .align(Alignment.BottomStart)
                    .padding(10.dp),
                shape = neonShape(999.dp),
                color = Color.Black.copy(alpha = 0.48f)
            ) {
                Text(
                    text = stringResource(R.string.detail_videos),
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
                    style = MaterialTheme.typography.labelMedium,
                    color = Color.White
                )
            }
        }
    }
}

@Composable
private fun ScreenshotViewerOverlay(
    title: String,
    screenshots: List<String>,
    startIndex: Int,
    onDismiss: () -> Unit
) {
    if (screenshots.isEmpty()) return
    if (LocalTvUiEnvironment.current.enabled) {
        TvImageViewer(title, screenshots.size, startIndex, onDismiss) { page ->
            GameCoverArt(screenshots[page], title, Modifier.fillMaxSize(), ContentScale.Fit)
        }
        return
    }
    val start = startIndex.coerceIn(0, screenshots.lastIndex)
    val pagerState = rememberPagerState(initialPage = start, pageCount = { screenshots.size })
    val context = LocalContext.current
    val activity = remember(context) { context.findActivity() }
    val coroutineScope = rememberCoroutineScope()
    val screenshotSavedMessage = stringResource(R.string.detail_screenshot_saved)
    val screenshotSaveFailedMessage = stringResource(R.string.detail_screenshot_save_failed)

    androidx.compose.runtime.DisposableEffect(activity) {
        val window = activity?.window
        val controller = window?.let { WindowInsetsControllerCompat(it, it.decorView) }
        controller?.hide(WindowInsetsCompat.Type.systemBars())
        controller?.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        onDispose {
            controller?.show(WindowInsetsCompat.Type.navigationBars())
            controller?.hide(WindowInsetsCompat.Type.statusBars())
        }
    }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(
            usePlatformDefaultWidth = false,
            decorFitsSystemWindows = false
        )
    ) {
        val dialogView = LocalView.current
        val dialogWindow = (dialogView.parent as? DialogWindowProvider)?.window

        androidx.compose.runtime.DisposableEffect(dialogWindow) {
            if (dialogWindow != null) {
                WindowCompat.setDecorFitsSystemWindows(dialogWindow, false)
                dialogWindow.setLayout(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
                )
            }
            onDispose { }
        }

        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Color.Black)
                .pointerInput(Unit) {
                    detectTapGestures(onTap = { })
                }
        ) {
            HorizontalPager(
                state = pagerState,
                flingBehavior = motionPageFling(pagerState),
                modifier = Modifier.fillMaxSize()
            ) { page ->
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(vertical = 64.dp),
                    contentAlignment = Alignment.Center
                ) {
                    GameCoverArt(
                        coverPath = screenshots[page],
                        fallbackTitle = title,
                        modifier = Modifier.fillMaxSize(),
                        contentScale = ContentScale.FillWidth
                    )
                }
            }

            ViewerTopBar(
                title = title,
                counter = "${pagerState.currentPage + 1}/${screenshots.size}",
                onSave = {
                    coroutineScope.launch {
                        val saved = saveScreenshotToGallery(
                            context = context,
                            imageUrl = screenshots[pagerState.currentPage],
                            title = title
                        )
                        Toast.makeText(
                            context,
                            if (saved) screenshotSavedMessage else screenshotSaveFailedMessage,
                            Toast.LENGTH_SHORT
                        ).show()
                    }
                },
                onDismiss = onDismiss,
                compact = true,
                respectStatusBar = false,
                fillWidthBackground = true,
                closeAtEnd = true,
                extraTopPadding = 24.dp
            )
        }
    }
}

@SuppressLint("ConfigurationScreenWidthHeight")
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun VideoPlayerOverlay(
    title: String,
    videoIds: List<String>,
    startIndex: Int,
    onDismiss: () -> Unit
) {
    if (videoIds.isEmpty()) return
    val normalizedIds = remember(videoIds) { videoIds.map(::normalizeYoutubeId) }
    if (LocalTvUiEnvironment.current.enabled) return TvVideoPlayer(title, normalizedIds, startIndex, onDismiss)
    val start = startIndex.coerceIn(0, normalizedIds.lastIndex)
    val pagerState = rememberPagerState(initialPage = start, pageCount = { normalizedIds.size })
    val lifecycleOwner = LocalLifecycleOwner.current
    val configuration = LocalConfiguration.current
    val context = LocalContext.current
    val activity = remember(context) { context.findActivity() }
    val isLandscape = configuration.screenWidthDp > configuration.screenHeightDp

    androidx.compose.runtime.DisposableEffect(activity) {
        val window = activity?.window
        val controller = window?.let { WindowInsetsControllerCompat(it, it.decorView) }
        controller?.hide(WindowInsetsCompat.Type.systemBars())
        controller?.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        onDispose {
            controller?.show(WindowInsetsCompat.Type.navigationBars())
            controller?.hide(WindowInsetsCompat.Type.statusBars())
        }
    }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(
            usePlatformDefaultWidth = false,
            decorFitsSystemWindows = false
        )
    ) {
        val dialogView = LocalView.current
        val dialogWindow = (dialogView.parent as? DialogWindowProvider)?.window

        androidx.compose.runtime.DisposableEffect(dialogWindow) {
            if (dialogWindow != null) {
                WindowCompat.setDecorFitsSystemWindows(dialogWindow, false)
                dialogWindow.setLayout(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
                )
                val controller = WindowInsetsControllerCompat(dialogWindow, dialogWindow.decorView)
                controller.hide(WindowInsetsCompat.Type.systemBars())
                controller.systemBarsBehavior =
                    WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
            onDispose { }
        }

        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Color.Black)
        ) {
            HorizontalPager(
                state = pagerState,
                flingBehavior = motionPageFling(pagerState),
                modifier = Modifier.fillMaxSize()
            ) { page ->
                BoxWithConstraints(
                    modifier = Modifier.fillMaxSize(),
                    contentAlignment = Alignment.Center
                ) {
                    val videoRatio = 16f / 9f
                    val screenRatio = maxWidth / maxHeight

                    val (videoWidth, videoHeight) = if (screenRatio > videoRatio) {
                        (maxHeight * videoRatio) to maxHeight
                    } else {
                        maxWidth to (maxWidth / videoRatio)
                    }

                    Box(
                        modifier = Modifier
                            .size(width = videoWidth, height = videoHeight)
                            .background(Color.Black)
                    ) {
                        YouTubePlayerBlock(
                            youtubeId = normalizedIds[page],
                            lifecycleOwner = lifecycleOwner,
                            modifier = Modifier.fillMaxSize()
                        )
                    }
                }
            }

            if (isLandscape) {
                LandscapeVideoTopBar(
                    counter = "${pagerState.currentPage + 1}/${normalizedIds.size}",
                    onDismiss = onDismiss
                )
            } else {
                ViewerTopBar(
                    title = title,
                    counter = "${pagerState.currentPage + 1}/${normalizedIds.size}",
                    onDismiss = onDismiss,
                    compact = false,
                    respectStatusBar = true,
                    fillWidthBackground = true
                )
            }
        }
    }
}


@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun LandscapeVideoTopBar(
    counter: String,
    onDismiss: () -> Unit
) {
    val layoutDirection = LocalLayoutDirection.current
    val statusInsets = WindowInsets.statusBarsIgnoringVisibility.asPaddingValues()
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(
                start = statusInsets.calculateLeftPadding(layoutDirection),
                top = appStatusBarTopPadding(),
                end = statusInsets.calculateRightPadding(layoutDirection)
            )
            .padding(horizontal = 16.dp, vertical = 10.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Surface(
            shape = neonShape(999.dp),
            color = Color.Black.copy(alpha = 0.42f)
        ) {
            Text(
                text = counter,
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
                color = Color.White.copy(alpha = 0.88f),
                style = MaterialTheme.typography.labelLarge
            )
        }

        Surface(
            shape = CircleShape,
            color = Color.Black.copy(alpha = 0.42f),
            onClick = onDismiss
        ) {
            Box(
                modifier = Modifier.size(42.dp),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.Close,
                    contentDescription = stringResource(R.string.back),
                    tint = Color.White
                )
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ViewerTopBar(
    title: String,
    counter: String,
    onSave: (() -> Unit)? = null,
    onDismiss: () -> Unit,
    compact: Boolean = false,
    respectStatusBar: Boolean = true,
    fillWidthBackground: Boolean = true,
    closeAtEnd: Boolean = false,
    extraTopPadding: Dp = 0.dp
) {
    val layoutDirection = LocalLayoutDirection.current
    val statusInsets = WindowInsets.statusBarsIgnoringVisibility.asPaddingValues()
    val topSafePadding = if (respectStatusBar) {
        appStatusBarTopPadding()
    } else {
        0.dp
    }
    val startSafePadding = statusInsets.calculateLeftPadding(layoutDirection)
    val endSafePadding = statusInsets.calculateRightPadding(layoutDirection)
    val horizontalPadding = if (compact) 12.dp else 8.dp
    val topPadding = topSafePadding + extraTopPadding + if (compact) 8.dp else 12.dp
    val bottomPadding = if (compact) 10.dp else 16.dp
    val rowModifier = if (fillWidthBackground) {
        Modifier
            .fillMaxWidth()
            .background(
                Brush.verticalGradient(
                    colors = listOf(
                        Color.Black.copy(alpha = 0.48f),
                        Color.Black.copy(alpha = 0.18f),
                        Color.Transparent
                    )
                )
            )
    } else {
        Modifier
            .padding(top = 4.dp)
            .clip(neonShape(22.dp))
            .background(Color.Black.copy(alpha = 0.44f))
    }

    Row(
        modifier = rowModifier
            .padding(
                start = startSafePadding + horizontalPadding,
                end = endSafePadding + horizontalPadding,
                top = topPadding,
                bottom = bottomPadding
            ),
        verticalAlignment = Alignment.CenterVertically
    ) {
        val closeButton: @Composable () -> Unit = {
            IconButton(onClick = onDismiss) {
                Icon(
                    imageVector = Icons.Rounded.Close,
                    contentDescription = stringResource(R.string.back),
                    tint = Color.White
                )
            }
        }
        val saveButton: @Composable (() -> Unit)? = onSave?.let { saveAction ->
            {
                IconButton(onClick = saveAction) {
                    Icon(
                        imageVector = Icons.Rounded.Save,
                        contentDescription = stringResource(R.string.detail_save_screenshot),
                        tint = Color.White
                    )
                }
            }
        }

        val textBlock: @Composable (Modifier) -> Unit = { modifier ->
            Column(modifier = modifier) {
                if (!compact || fillWidthBackground) {
                    Text(
                        text = title,
                        color = Color.White,
                        style = MaterialTheme.typography.titleMedium,
                        maxLines = 1
                    )
                }
                Text(
                    text = counter,
                    color = Color.White.copy(alpha = 0.74f),
                    style = if (compact) {
                        MaterialTheme.typography.labelMedium
                    } else {
                        MaterialTheme.typography.bodySmall
                    }
                )
            }
        }

        if (closeAtEnd) {
            textBlock(
                Modifier
                    .weight(1f)
                    .padding(start = 12.dp, end = 8.dp)
            )
            saveButton?.invoke()
            closeButton()
        } else {
            closeButton()
            saveButton?.invoke()
            textBlock(Modifier.padding(start = 4.dp, end = if (compact) 2.dp else 8.dp))
        }
    }
}

@SuppressLint("ObsoleteSdkInt")
private suspend fun saveScreenshotToGallery(
    context: Context,
    imageUrl: String,
    title: String
): Boolean = withContext(Dispatchers.IO) {
    val bitmap = loadBitmapForSaving(context, imageUrl) ?: return@withContext false
    val resolver = context.contentResolver
    val fileName = buildScreenshotFileName(title)
    val contentValues = ContentValues().apply {
        put(MediaStore.Images.Media.DISPLAY_NAME, fileName)
        put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg")
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            put(MediaStore.Images.Media.RELATIVE_PATH, "Pictures/EmuCoreX")
            put(MediaStore.Images.Media.IS_PENDING, 1)
        }
    }

    val imageUri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, contentValues)
        ?: return@withContext false

    val saved = runCatching {
        resolver.openOutputStream(imageUri, "w")?.use { output ->
            bitmap.compress(Bitmap.CompressFormat.JPEG, 95, output)
        } == true
    }.getOrElse { false }

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
        val finalizedValues = ContentValues().apply {
            put(MediaStore.Images.Media.IS_PENDING, 0)
        }
        resolver.update(imageUri, finalizedValues, null, null)
    }

    if (!saved) {
        resolver.delete(imageUri, null, null)
    }

    saved
}

private fun buildScreenshotFileName(title: String): String {
    val safeTitle = title
        .lowercase(Locale.ROOT)
        .replace(Regex("[^a-z0-9]+"), "_")
        .trim('_')
        .ifBlank { "screenshot" }
    return "emucorex_${safeTitle}_${System.currentTimeMillis()}.jpg"
}

private fun loadBitmapForSaving(context: Context, imageUrl: String): Bitmap? = runCatching {
    fun openStream() = when {
        imageUrl.startsWith("content://") -> {
            context.contentResolver.openInputStream(imageUrl.toUri())
        }
        imageUrl.startsWith("http://") || imageUrl.startsWith("https://") -> {
            val connection = URL(imageUrl).openConnection() as HttpURLConnection
            connection.connectTimeout = 8_000
            connection.readTimeout = 12_000
            connection.instanceFollowRedirects = true
            connection.inputStream
        }
        else -> {
            val file = File(imageUrl)
            if (file.exists()) file.inputStream() else null
        }
    }

    openStream()?.use { stream ->
        BitmapFactory.decodeStream(stream)
    }
}.getOrNull()

@Composable
private fun YouTubePlayerBlock(
    youtubeId: String,
    lifecycleOwner: androidx.lifecycle.LifecycleOwner,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val options = remember {
        IFramePlayerOptions.Builder(context)
            .controls(1)
            .build()
    }
    val view = remember {
        YouTubePlayerView(context).apply {
            enableAutomaticInitialization = false
            layoutParams = ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
            )
            clipChildren = false
            clipToPadding = false
        }
    }
    val playerState = remember { mutableStateOf<YouTubePlayer?>(null) }
    var initialized by remember { mutableStateOf(false) }
    var loadedVideoId by remember { mutableStateOf<String?>(null) }

    androidx.compose.runtime.DisposableEffect(lifecycleOwner, view) {
        lifecycleOwner.lifecycle.addObserver(view)
        onDispose {
            lifecycleOwner.lifecycle.removeObserver(view)
            view.release()
        }
    }

    androidx.compose.runtime.DisposableEffect(view) {
        if (!initialized) {
            val listener = object : AbstractYouTubePlayerListener() {
                override fun onReady(youTubePlayer: YouTubePlayer) {
                    playerState.value = youTubePlayer
                }
            }
            view.initialize(listener, options)
            initialized = true
        }
        onDispose { }
    }

    LaunchedEffect(youtubeId, playerState.value) {
        val player = playerState.value ?: return@LaunchedEffect
        if (loadedVideoId != youtubeId) {
            player.loadVideo(youtubeId, 0f)
            loadedVideoId = youtubeId
        }
    }

    AndroidView(
        modifier = modifier,
        factory = { view }
    )
}

private fun youtubeThumbnailUrl(rawId: String): String {
    return "https://img.youtube.com/vi/${normalizeYoutubeId(rawId)}/hqdefault.jpg"
}

private fun normalizeYoutubeId(raw: String): String {
    val value = raw.trim()
    return when {
        value.contains("v=") -> value.substringAfter("v=").substringBefore("&").substringBefore("?")
        value.contains("youtu.be/") -> value.substringAfter("youtu.be/").substringBefore("?").substringBefore("&")
        else -> value.substringBefore("?").substringBefore("&")
    }
}

private fun Context.findActivity(): Activity? {
    var current = this
    while (current is ContextWrapper) {
        if (current is Activity) return current
        current = current.baseContext
    }
    return null
}
