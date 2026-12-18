package com.sbro.emucorex.ui.cheats

import android.provider.OpenableColumns
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.animation.togetherWith
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.ArrowForward
import androidx.compose.material.icons.automirrored.rounded.OpenInNew
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Search
import com.sbro.emucorex.ui.theme.style.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import com.sbro.emucorex.ui.theme.style.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import com.sbro.emucorex.ui.theme.style.Surface
import com.sbro.emucorex.ui.theme.style.Switch
import androidx.compose.material3.Text
import com.sbro.emucorex.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.sbro.emucorex.R
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.data.CheatBlock
import com.sbro.emucorex.data.CheatGameConfig
import com.sbro.emucorex.data.CheatRepository
import com.sbro.emucorex.data.ContentLibraryRepository
import com.sbro.emucorex.data.GameItem
import com.sbro.emucorex.data.InstalledCheatPack
import com.sbro.emucorex.data.RemoteCheatPack
import com.sbro.emucorex.data.RemoteContentCatalogRepository
import com.sbro.emucorex.data.SelectedGameIdentity
import com.sbro.emucorex.ui.common.AppAlertDialog
import com.sbro.emucorex.ui.common.ManagerGameSelector
import com.sbro.emucorex.ui.common.ScreenTopBar
import com.sbro.emucorex.ui.common.appScreenTopPadding
import com.sbro.emucorex.ui.common.cheatCatalogGameTitleKey
import com.sbro.emucorex.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucorex.ui.common.shimmer
import com.sbro.emucorex.ui.theme.ScreenHorizontalPadding
import java.util.Locale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.neon.neonButtonShape
import com.sbro.emucorex.ui.common.FadingLazyColumn

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun CheatManagerScreen(onBackClick: () -> Unit) {
    val context = LocalContext.current
    val uriHandler = LocalUriHandler.current
    val scope = rememberCoroutineScope()
    val preferences = remember(context) { AppPreferences(context) }
    val cheatRepository = remember(context) { CheatRepository(context) }
    val catalogRepository = remember(context) { RemoteContentCatalogRepository(context) }
    val libraryRepository = remember(context) { ContentLibraryRepository(context) }
    val cheatWriteMutex = remember { Mutex() }
    val cheatsEnabled by preferences.enableCheats.collectAsState(initial = false)
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()

    var games by remember { mutableStateOf<List<GameItem>>(emptyList()) }
    var selectedPath by remember { mutableStateOf<String?>(null) }
    var identity by remember { mutableStateOf<SelectedGameIdentity?>(null) }
    var identityPath by remember { mutableStateOf<String?>(null) }
    var catalog by remember { mutableStateOf<List<RemoteCheatPack>>(emptyList()) }
    var config by remember { mutableStateOf<CheatGameConfig?>(null) }
    var installedPacks by remember { mutableStateOf<List<InstalledCheatPack>>(emptyList()) }
    var removingPackId by remember { mutableStateOf<String?>(null) }
    var loading by remember { mutableStateOf(true) }
    var resolvingIdentity by remember { mutableStateOf(false) }
    var catalogCached by remember { mutableStateOf(false) }
    var catalogFailed by remember { mutableStateOf(false) }
    var workingId by remember { mutableStateOf<String?>(null) }
    var pendingDelete by remember { mutableStateOf<CheatGameConfig?>(null) }
    var pendingPackRemoval by remember { mutableStateOf<InstalledCheatPack?>(null) }
    var selectedCheatCategory by remember { mutableStateOf<CheatCategory?>(null) }
    var cheatSearchVisible by remember { mutableStateOf(false) }
    var cheatSearchQuery by remember { mutableStateOf("") }
    var catalogIndex by remember { mutableStateOf<IndexedRemoteCheatCatalog?>(null) }
    var onlineContentState by remember {
        mutableStateOf(
            CheatOnlineContentState(
                phase = CheatOnlinePhase.LOADING,
                gamePath = null,
                compatiblePacks = emptyList(),
                otherVersionPacks = emptyList()
            )
        )
    }

    val importSuccess = stringResource(R.string.cheat_manager_import_success)
    val importFailure = stringResource(R.string.cheat_manager_import_failed)
    val downloadSuccess = stringResource(R.string.cheat_manager_download_success)
    val downloadFailure = stringResource(R.string.cheat_manager_download_failed)
    val deleteSuccess = stringResource(R.string.cheat_manager_delete_success)
    val packRemoveFailed = stringResource(R.string.cheat_manager_pack_remove_failed)

    suspend fun loadConfig(selectedIdentity: SelectedGameIdentity?): CheatGameConfig? = withContext(Dispatchers.IO) {
        val serial = selectedIdentity?.serial.orEmpty()
        val crc = selectedIdentity?.crc
        val keys = buildList {
            if (serial.isNotBlank() && !crc.isNullOrBlank()) add("${serial}_$crc")
            if (!crc.isNullOrBlank()) add(crc)
            if (serial.isNotBlank()) add(serial)
        }
        cheatRepository.getGameConfig(keys, serial, crc)
    }

    suspend fun loadInstalledPacks(gameConfig: CheatGameConfig?): List<InstalledCheatPack> =
        withContext(Dispatchers.IO) {
            gameConfig?.let { cheatRepository.getInstalledCheatPacks(it.gameKey) }.orEmpty()
        }

    fun installedPackTitle(pack: InstalledCheatPack): String =
        pack.title.ifBlank {
            catalog.firstOrNull { it.id == pack.id }?.title.orEmpty()
        }.ifBlank { pack.id }

    LaunchedEffect(Unit) {
        val loaded = withContext(Dispatchers.IO) {
            val libraryGames = libraryRepository.loadGames()
            val remote = catalogRepository.loadCheatCatalog()
            Triple(libraryGames, remote.entries, remote)
        }
        games = loaded.first
        catalog = loaded.second
        catalogCached = loaded.third.fromCache
        catalogFailed = loaded.third.entries.isEmpty()
        selectedPath = games.firstOrNull()?.path
        loading = false
        if (loaded.third.cacheHit) {
            val refreshed = withContext(Dispatchers.IO) {
                catalogRepository.loadCheatCatalog(forceRefresh = true)
            }
            if (refreshed.entries.isNotEmpty()) {
                catalog = refreshed.entries
                catalogCached = refreshed.fromCache
                catalogFailed = false
            }
        }
    }

    LaunchedEffect(catalog) {
        // Clear the previous index while the new catalog is indexed: a stale
        // index matched against the fresh catalog briefly flashes the empty
        // "no cheats for this game" state.
        catalogIndex = null
        catalogIndex = withContext(Dispatchers.Default) {
            indexRemoteCheatCatalog(catalog)
        }
    }

    val selectedGame = games.firstOrNull { it.path == selectedPath }
    LaunchedEffect(selectedPath) {
        val game = selectedGame
        if (game == null) {
            identity = null
            identityPath = null
            config = null
            return@LaunchedEffect
        }
        identity = null
        identityPath = null
        resolvingIdentity = true
        val resolved = withContext(Dispatchers.IO) { libraryRepository.resolveIdentity(game) }
        if (selectedPath != game.path) return@LaunchedEffect
        identity = resolved
        identityPath = game.path
        config = loadConfig(resolved)
        resolvingIdentity = false
    }

    LaunchedEffect(config?.gameKey) {
        selectedCheatCategory = null
        cheatSearchVisible = false
        cheatSearchQuery = ""
        installedPacks = loadInstalledPacks(config)
    }

    val installedBlocks = config?.blocks.orEmpty()
    val categoryGroups = remember(installedBlocks) { groupCheatBlocks(installedBlocks) }
    val visibleInstalledBlocks = remember(installedBlocks, categoryGroups, selectedCheatCategory, cheatSearchQuery) {
        when {
            cheatSearchQuery.isNotBlank() -> installedBlocks.filter { block ->
                block.title.contains(cheatSearchQuery.trim(), ignoreCase = true)
            }
            selectedCheatCategory != null -> categoryGroups
                .firstOrNull { it.first == selectedCheatCategory }
                ?.second
                .orEmpty()
            else -> emptyList()
        }
    }

    LaunchedEffect(
        catalogIndex,
        loading,
        resolvingIdentity,
        catalogFailed,
        identity,
        identityPath,
        selectedPath,
        selectedGame?.path
    ) {
        val game = selectedGame
        val loadingState = CheatOnlineContentState(
            phase = CheatOnlinePhase.LOADING,
            gamePath = game?.path,
            compatiblePacks = emptyList(),
            otherVersionPacks = emptyList()
        )
        if (loading || resolvingIdentity || catalogIndex == null ||
            (game != null && (identity == null || identityPath != selectedPath))
        ) {
            if (onlineContentState.gamePath != game?.path) {
                onlineContentState = loadingState
            }
            return@LaunchedEffect
        }
        if (catalogFailed) {
            onlineContentState = loadingState.copy(phase = CheatOnlinePhase.ERROR)
            return@LaunchedEffect
        }
        if (game == null) {
            onlineContentState = loadingState.copy(phase = CheatOnlinePhase.EMPTY)
            return@LaunchedEffect
        }
        val selected = withContext(Dispatchers.Default) {
            selectRemoteCheatPacks(
                index = requireNotNull(catalogIndex),
                serial = identity?.serial ?: game.serial,
                crc = identity?.crc,
                gameTitle = game.title
            )
        }
        if (selectedPath != game.path || identityPath != game.path) return@LaunchedEffect
        onlineContentState = CheatOnlineContentState(
            phase = if (selected.compatible.isEmpty() && selected.otherVersions.isEmpty()) {
                CheatOnlinePhase.EMPTY
            } else {
                CheatOnlinePhase.CONTENT
            },
            gamePath = game.path,
            compatiblePacks = selected.compatible,
            otherVersionPacks = selected.otherVersions
        )
    }

    val importLauncher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        uri ?: return@rememberLauncherForActivityResult
        scope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    val text = context.contentResolver.openInputStream(uri)?.use { it.readBytes().decodeToString() }
                        ?: return@runCatching 0
                    val fallbackName = runCatching {
                        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
                            ?.use { cursor ->
                                if (cursor.moveToFirst()) cursor.getString(0) else null
                            }
                    }.getOrNull()?.substringBeforeLast('.')
                    val gameKey = identity?.let { resolved ->
                        if (!resolved.serial.isNullOrBlank() && !resolved.crc.isNullOrBlank()) {
                            "${resolved.serial}_${resolved.crc}"
                        } else resolved.crc ?: resolved.serial
                    } ?: fallbackName ?: "cheat_${System.currentTimeMillis()}"
                    cheatRepository.importCheatFile(gameKey, text, enableAllByDefault = false)
                }.getOrDefault(0)
            }
            if (result > 0) {
                preferences.setEnableCheats(true)
                val updatedConfig = loadConfig(identity)
                config = updatedConfig
                installedPacks = loadInstalledPacks(updatedConfig)
            }
            Toast.makeText(context, if (result > 0) importSuccess else importFailure, Toast.LENGTH_LONG).show()
        }
    }

    fun removeInstalledPack(pack: InstalledCheatPack) {
        val current = config ?: return
        if (removingPackId != null || workingId != null) return
        removingPackId = pack.id
        scope.launch {
            val removed = withContext(Dispatchers.IO) {
                // Older records have no PNACH text; the catalog copy is only a
                // fallback so an offline removal never guesses at blocks.
                val fallbackContents = catalog.firstOrNull { it.id == pack.id }
                    ?.let { remote -> runCatching { catalogRepository.downloadCheatText(remote) }.getOrNull() }
                cheatRepository.removeInstalledCheatPack(current.gameKey, pack.id, fallbackContents)
            }
            val updatedConfig = loadConfig(identity)
            config = updatedConfig
            installedPacks = loadInstalledPacks(updatedConfig)
            if (!removed) {
                Toast.makeText(context, packRemoveFailed, Toast.LENGTH_LONG).show()
            }
            removingPackId = null
        }
    }

    Surface(
        modifier = Modifier.fillMaxSize(),
        color = MaterialTheme.colorScheme.background,
        contentColor = MaterialTheme.colorScheme.onBackground
    ) {
        FadingLazyColumn(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontalSystemBarPadding),
            contentPadding = PaddingValues(
                start = ScreenHorizontalPadding,
                end = ScreenHorizontalPadding,
                bottom = 24.dp + bottomInset
            ),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            item {
                ScreenTopBar(
                    title = stringResource(R.string.cheat_manager_title),
                    onBackClick = onBackClick,
                    modifier = Modifier.padding(top = topInset)
                )
            }
            item {
                Surface(
                    modifier = Modifier.fillMaxWidth(),
                    shape = neonShape(22.dp),
                    color = MaterialTheme.colorScheme.surface,
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant)
                ) {
                    Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(16.dp)
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(
                                    stringResource(R.string.cheat_manager_enable),
                                    style = MaterialTheme.typography.titleMedium,
                                    fontWeight = FontWeight.SemiBold
                                )
                                Text(
                                    stringResource(R.string.cheat_manager_enable_desc),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant
                                )
                            }
                            Switch(
                                checked = cheatsEnabled,
                                onCheckedChange = { enabled -> scope.launch { preferences.setEnableCheats(enabled) } }
                            )
                        }
                        OutlinedButton(
                            shape = neonButtonShape(),onClick = { importLauncher.launch(arrayOf("*/*")) }) {
                            Icon(Icons.Rounded.FolderOpen, contentDescription = null)
                            Spacer(Modifier.width(8.dp))
                            Text(stringResource(R.string.cheat_manager_import_pnach))
                        }
                    }
                }
            }
            item {
                ManagerGameSelector(
                    games = games,
                    selectedPath = selectedPath,
                    onSelected = { game ->
                        if (game.path != selectedPath) {
                            identity = null
                            identityPath = null
                            config = null
                            resolvingIdentity = true
                            onlineContentState = CheatOnlineContentState(
                                phase = CheatOnlinePhase.LOADING,
                                gamePath = game.path,
                                compatiblePacks = emptyList(),
                                otherVersionPacks = emptyList()
                            )
                            selectedPath = game.path
                        }
                    },
                    horizontalContentPadding = ScreenHorizontalPadding,
                    fullBleedPadding = ScreenHorizontalPadding
                )
            }
            if (selectedGame != null) {
                item {
                    Surface(
                        modifier = Modifier.fillMaxWidth(),
                        shape = neonShape(18.dp),
                        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.4f),
                        contentColor = MaterialTheme.colorScheme.onSurface
                    ) {
                        val serial = identity?.serial ?: selectedGame.serial
                        val crc = identity?.crc
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(14.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            if (resolvingIdentity) {
                                CircularProgressIndicator(modifier = Modifier.size(20.dp), strokeWidth = 2.dp)
                            }
                            Text(
                                text = when {
                                    resolvingIdentity -> serial ?: stringResource(R.string.content_serial_unknown)
                                    crc != null -> stringResource(
                                        R.string.cheat_manager_detected_identity,
                                        serial.orEmpty(),
                                        crc
                                    )
                                    else -> stringResource(
                                        R.string.cheat_manager_crc_unavailable,
                                        serial.orEmpty()
                                    )
                                },
                                style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                        }
                    }
                }
            }
            item {
                Text(
                    text = stringResource(R.string.cheat_manager_available),
                    style = MaterialTheme.typography.titleLarge,
                    fontWeight = FontWeight.Bold
                )
            }
            item(key = "online-cheat-content") {
                AnimatedContent(
                    targetState = onlineContentState,
                    transitionSpec = {
                        (fadeIn(tween(240)) + slideInVertically(tween(240)) { height -> height / 12 }) togetherWith
                            (fadeOut(tween(150)) + slideOutVertically(tween(150)) { height -> -height / 16 })
                    },
                    contentKey = { state ->
                        if (state.phase == CheatOnlinePhase.LOADING) {
                            CheatOnlinePhase.LOADING
                        } else {
                            state.gamePath to state.phase
                        }
                    },
                    label = "onlineCheatContent"
                ) { state ->
                    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        when (state.phase) {
                            CheatOnlinePhase.LOADING -> CheatCatalogLoadingSkeleton()
                            CheatOnlinePhase.ERROR -> Text(
                                stringResource(R.string.content_catalog_failed),
                                color = MaterialTheme.colorScheme.error
                            )
                            CheatOnlinePhase.EMPTY -> CheatCatalogEmptyState()
                            CheatOnlinePhase.CONTENT -> {
                                if (state.compatiblePacks.isNotEmpty()) {
                                    CheatCatalogSectionTitle(
                                        text = stringResource(R.string.content_compatible_game_version_section)
                                    )
                                    state.compatiblePacks.forEach { pack ->
                                        CheatCatalogCard(
                                            pack = pack,
                                            compatible = true,
                                            working = workingId == pack.id,
                                            installed = installedPacks.any { it.id == pack.id },
                                            onSource = { val _ = runCatching { uriHandler.openUri(pack.sourceUrl) } },
                                            onDownload = {
                                                if (workingId == null) {
                                                    val capturedIdentity = identity
                                                    val capturedPath = selectedPath
                                                    scope.launch {
                                                        workingId = pack.id
                                                        val installedConfig = withContext(Dispatchers.IO) {
                                                            runCatching {
                                                                val text = catalogRepository.downloadCheatText(pack)
                                                                val serial = capturedIdentity?.serial
                                                                val gameKey = if (!serial.isNullOrBlank()) {
                                                                    "${serial}_${pack.crc}"
                                                                } else {
                                                                    pack.crc
                                                                }
                                                                val count = cheatRepository.importCheatFile(
                                                                    gameKey,
                                                                    text,
                                                                    enableAllByDefault = false,
                                                                    mergeWithExisting = true,
                                                                    installedPack = InstalledCheatPack(
                                                                        id = pack.id,
                                                                        title = pack.title,
                                                                        crc = pack.crc,
                                                                        blockCount = pack.blockCount
                                                                    )
                                                                )
                                                                if (count <= 0) return@runCatching null
                                                                cheatRepository.getGameConfig(
                                                                    gameKey,
                                                                    serial.orEmpty(),
                                                                    pack.crc
                                                                )
                                                            }.getOrNull()
                                                        }
                                                        if (installedConfig != null) {
                                                            preferences.setEnableCheats(true)
                                                        }
                                                        if (installedConfig != null && selectedPath == capturedPath) {
                                                            config = installedConfig
                                                            installedPacks = loadInstalledPacks(installedConfig)
                                                        }
                                                        Toast.makeText(
                                                            context,
                                                            if (installedConfig != null) downloadSuccess else downloadFailure,
                                                            Toast.LENGTH_LONG
                                                        ).show()
                                                        workingId = null
                                                    }
                                                }
                                            }
                                        )
                                    }
                                }
                                if (state.otherVersionPacks.isNotEmpty()) {
                                    CheatCatalogSectionTitle(
                                        text = stringResource(R.string.content_other_game_versions_section)
                                    )
                                    state.otherVersionPacks.forEach { pack ->
                                        CheatCatalogCard(
                                            pack = pack,
                                            compatible = false,
                                            working = false,
                                            onSource = { val _ = runCatching { uriHandler.openUri(pack.sourceUrl) } },
                                            onDownload = {}
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (catalogCached) {
                item {
                    Text(
                        stringResource(R.string.content_catalog_cached),
                        style = MaterialTheme.typography.labelMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
            config?.let { current ->
                item(key = "installed-cheats-header") {
                    Row(
                        modifier = Modifier
                            .animateItem(
                                fadeInSpec = tween(220),
                                placementSpec = tween(220),
                                fadeOutSpec = tween(140)
                            )
                            .fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = stringResource(R.string.cheat_manager_installed),
                            modifier = Modifier.weight(1f),
                            style = MaterialTheme.typography.titleLarge,
                            fontWeight = FontWeight.Bold
                        )
                        IconButton(
                            onClick = {
                                cheatSearchVisible = !cheatSearchVisible
                                selectedCheatCategory = null
                                if (!cheatSearchVisible) cheatSearchQuery = ""
                            }
                        ) {
                            Icon(
                                imageVector = if (cheatSearchVisible) Icons.Rounded.Close else Icons.Rounded.Search,
                                contentDescription = stringResource(R.string.cheat_manager_search)
                            )
                        }
                    }
                }
                if (cheatSearchVisible) {
                    item(key = "cheat-search-field") {
                        OutlinedTextField(
                            value = cheatSearchQuery,
                            onValueChange = { cheatSearchQuery = it },
                            modifier = Modifier
                                .animateItem(
                                    fadeInSpec = tween(220),
                                    placementSpec = tween(220),
                                    fadeOutSpec = tween(140)
                                )
                                .fillMaxWidth(),
                            placeholder = { Text(stringResource(R.string.cheat_manager_search)) },
                            leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null) },
                            trailingIcon = if (cheatSearchQuery.isNotEmpty()) {
                                {
                                    IconButton(onClick = { cheatSearchQuery = "" }) {
                                        Icon(
                                            Icons.Rounded.Close,
                                            contentDescription = stringResource(R.string.home_search_clear)
                                        )
                                    }
                                }
                            } else null,
                            singleLine = true,
                            shape = neonShape(18.dp)
                        )
                    }
                }
                if (installedPacks.isNotEmpty() && !cheatSearchVisible && selectedCheatCategory == null) {
                    item(key = "installed-cheat-packs") {
                        InstalledCheatPacksRow(
                            packs = installedPacks,
                            removingPackId = removingPackId,
                            titleFor = { pack -> installedPackTitle(pack) },
                            onRemove = { pack -> pendingPackRemoval = pack },
                            modifier = Modifier.animateItem(
                                fadeInSpec = tween(220),
                                placementSpec = tween(220),
                                fadeOutSpec = tween(140)
                            )
                        )
                    }
                }
                if (!cheatSearchVisible) {
                    item(key = "cheat-folder-header") {
                        CheatCategoryBrowserHeader(
                            selectedCategory = selectedCheatCategory,
                            count = if (selectedCheatCategory == null) {
                                categoryGroups.sumOf { it.second.size }
                            } else {
                                visibleInstalledBlocks.size
                            },
                            onBack = { selectedCheatCategory = null },
                            modifier = Modifier.animateItem(
                                fadeInSpec = tween(220),
                                placementSpec = tween(220),
                                fadeOutSpec = tween(140)
                            )
                        )
                    }
                } else {
                    item(key = "cheat-search-header") {
                        Row(
                            modifier = Modifier
                                .animateItem(
                                    fadeInSpec = tween(220),
                                    placementSpec = tween(220),
                                    fadeOutSpec = tween(140)
                                )
                                .fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(
                                text = stringResource(R.string.cheat_manager_search),
                                modifier = Modifier.weight(1f),
                                style = MaterialTheme.typography.titleMedium,
                                fontWeight = FontWeight.SemiBold
                            )
                            Text(
                                text = stringResource(
                                    R.string.cheat_manager_category_count,
                                    visibleInstalledBlocks.size
                                ),
                                style = MaterialTheme.typography.labelLarge,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                    }
                }
                if (!cheatSearchVisible && selectedCheatCategory == null) {
                    items(categoryGroups, key = { item -> "cheat-category-${item.first.name}" }) { (category, blocks) ->
                        CheatCategoryCard(
                            category = category,
                            count = blocks.size,
                            onClick = { selectedCheatCategory = category },
                            modifier = Modifier.animateItem(
                                fadeInSpec = tween(220),
                                placementSpec = tween(220),
                                fadeOutSpec = tween(140)
                            )
                        )
                    }
                } else {
                    if (visibleInstalledBlocks.isEmpty()) {
                        item(key = "cheat-search-empty") {
                            CheatSearchEmptyState(
                                modifier = Modifier.animateItem(
                                    fadeInSpec = tween(220),
                                    placementSpec = tween(220),
                                    fadeOutSpec = tween(140)
                                )
                            )
                        }
                    } else {
                        items(visibleInstalledBlocks, key = { block -> "cheat-block-${block.id}" }) { block ->
                            CheatToggleCard(
                                block = block,
                                onEnabledChange = { enabled ->
                                    val latest = config ?: current
                                    val updatedBlocks = latest.blocks.map { item ->
                                        if (item.id == block.id) item.copy(enabled = enabled) else item
                                    }
                                    config = latest.copy(blocks = updatedBlocks)
                                    scope.launch(Dispatchers.IO) {
                                        cheatWriteMutex.withLock {
                                            // Toggle a single ID so changes made in the
                                            // in-game menu cannot be overwritten by a
                                            // stale copy of the enabled set.
                                            cheatRepository.setBlockEnabled(latest.gameKey, block.id, enabled)
                                        }
                                        if (enabled) {
                                            preferences.setEnableCheats(true)
                                        }
                                    }
                                },
                                modifier = Modifier.animateItem(
                                    fadeInSpec = tween(220),
                                    placementSpec = tween(220),
                                    fadeOutSpec = tween(140)
                                )
                            )
                        }
                    }
                }
                item(key = "cheat-delete") {
                    OutlinedButton(
                        shape = neonButtonShape(),
                        onClick = { pendingDelete = current },
                        modifier = Modifier.animateItem(
                            fadeInSpec = tween(220),
                            placementSpec = tween(220),
                            fadeOutSpec = tween(140)
                        )
                    ) {
                        Icon(Icons.Rounded.DeleteOutline, contentDescription = null)
                        Spacer(Modifier.width(8.dp))
                        Text(stringResource(R.string.cheat_manager_delete))
                    }
                }
            }
        }
    }

    pendingDelete?.let { current ->
        AppAlertDialog(
            onDismissRequest = { pendingDelete = null },
            title = { Text(stringResource(R.string.cheat_manager_delete_title)) },
            text = { Text(stringResource(R.string.cheat_manager_delete_confirm)) },
            confirmButton = {
                TextButton(onClick = {
                    cheatRepository.deleteImportedCheats(current.gameKey, current.serial, current.crc)
                    config = null
                    installedPacks = emptyList()
                    pendingDelete = null
                    Toast.makeText(context, deleteSuccess, Toast.LENGTH_SHORT).show()
                }) { Text(stringResource(R.string.delete)) }
            },
            dismissButton = {
                TextButton(onClick = { pendingDelete = null }) { Text(stringResource(R.string.cancel)) }
            }
        )
    }

    pendingPackRemoval?.let { pack ->
        val packTitle = installedPackTitle(pack)
        AppAlertDialog(
            onDismissRequest = { pendingPackRemoval = null },
            title = { Text(stringResource(R.string.cheat_manager_remove_pack_title, packTitle)) },
            text = { Text(stringResource(R.string.cheat_manager_remove_pack_body)) },
            confirmButton = {
                TextButton(onClick = {
                    pendingPackRemoval = null
                    removeInstalledPack(pack)
                }) { Text(stringResource(R.string.delete)) }
            },
            dismissButton = {
                TextButton(onClick = { pendingPackRemoval = null }) { Text(stringResource(R.string.cancel)) }
            }
        )
    }
}

@Composable
private fun CheatCategoryBrowserHeader(
    selectedCategory: CheatCategory?,
    count: Int,
    onBack: () -> Unit,
    modifier: Modifier = Modifier
) {
    Row(
        modifier = modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (selectedCategory == null) {
            Icon(
                imageVector = Icons.Rounded.Folder,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
            Spacer(Modifier.width(9.dp))
            Text(
                text = stringResource(R.string.cheat_manager_categories),
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.SemiBold
            )
        } else {
            TextButton(onClick = onBack, modifier = Modifier.weight(1f)) {
                Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = null)
                Spacer(Modifier.width(7.dp))
                Icon(Icons.Rounded.FolderOpen, contentDescription = null)
                Spacer(Modifier.width(7.dp))
                Text(
                    text = stringResource(selectedCategory.titleRes),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
        Text(
            text = stringResource(R.string.cheat_manager_category_count, count),
            style = MaterialTheme.typography.labelLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
    }
}

@Composable
private fun CheatCategoryCard(
    category: CheatCategory,
    count: Int,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    Surface(
        onClick = onClick,
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        contentColor = MaterialTheme.colorScheme.onSurface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 15.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Surface(
                shape = neonShape(13.dp),
                color = MaterialTheme.colorScheme.primaryContainer,
                contentColor = MaterialTheme.colorScheme.onPrimaryContainer
            ) {
                Icon(
                    imageVector = Icons.Rounded.Folder,
                    contentDescription = null,
                    modifier = Modifier.padding(10.dp).size(21.dp)
                )
            }
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = stringResource(category.titleRes),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold
                )
                Text(
                    text = stringResource(R.string.cheat_manager_category_count, count),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
            Icon(
                imageVector = Icons.AutoMirrored.Rounded.ArrowForward,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.primary
            )
        }
    }
}

@Composable
private fun CheatToggleCard(
    block: CheatBlock,
    onEnabledChange: (Boolean) -> Unit,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(16.dp),
        color = MaterialTheme.colorScheme.surface,
        contentColor = MaterialTheme.colorScheme.onSurface
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                text = block.title,
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.bodyLarge
            )
            Switch(
                checked = block.enabled,
                onCheckedChange = onEnabledChange
            )
        }
    }
}

@Composable
private fun CheatSearchEmptyState(modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        contentColor = MaterialTheme.colorScheme.onSurfaceVariant
    ) {
        Text(
            text = stringResource(R.string.cheat_manager_search_empty),
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 18.dp),
            style = MaterialTheme.typography.bodyLarge
        )
    }
}

@Composable
internal fun CheatCatalogEmptyState() {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        contentColor = MaterialTheme.colorScheme.onSurface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f))
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 18.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Surface(
                shape = neonShape(14.dp),
                color = MaterialTheme.colorScheme.primaryContainer,
                contentColor = MaterialTheme.colorScheme.onPrimaryContainer
            ) {
                Icon(
                    imageVector = Icons.Rounded.Info,
                    contentDescription = null,
                    modifier = Modifier.padding(11.dp).size(22.dp)
                )
            }
            Text(
                text = stringResource(R.string.cheat_manager_no_cheats),
                modifier = Modifier.weight(1f),
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }
    }
}

@Composable
private fun CheatCatalogLoadingSkeleton() {
    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
        Box(
            modifier = Modifier
                .fillMaxWidth(0.58f)
                .height(24.dp)
                .clip(neonShape(8.dp))
                .shimmer()
        )
        repeat(2) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(248.dp)
                    .clip(neonShape(18.dp))
                    .shimmer()
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    CheatSkeletonLine(0.72f, 22.dp)
                    CheatSkeletonLine(0.42f, 15.dp)
                    CheatSkeletonLine(0.34f, 28.dp)
                    CheatSkeletonLine(0.63f, 15.dp)
                    CheatSkeletonLine(1f, 38.dp)
                    Spacer(Modifier.weight(1f))
                    CheatSkeletonLine(1f, 42.dp)
                }
            }
        }
    }
}

@Composable
private fun CheatSkeletonLine(widthFraction: Float, height: androidx.compose.ui.unit.Dp) {
    Box(
        modifier = Modifier
            .fillMaxWidth(widthFraction)
            .height(height)
            .clip(neonShape(8.dp))
            .background(MaterialTheme.colorScheme.surface.copy(alpha = 0.44f))
    )
}

@Composable
private fun CheatCatalogCard(
    pack: RemoteCheatPack,
    compatible: Boolean,
    working: Boolean,
    installed: Boolean = false,
    onSource: () -> Unit,
    onDownload: () -> Unit
) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = neonShape(18.dp),
        color = MaterialTheme.colorScheme.surface,
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f))
    ) {
        Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Text(
                    text = pack.title,
                    modifier = Modifier.weight(1f),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold
                )
                if (compatible && installed) {
                    InstalledStatusLabel()
                }
            }
            Text(
                stringResource(R.string.cheat_manager_pack_meta, pack.crc, pack.blockCount),
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            ContentCompatibilityBadge(compatible = compatible)
            Text(
                text = stringResource(
                    R.string.content_supported_serials,
                    pack.serials.joinToString().ifBlank {
                        stringResource(R.string.content_serial_unknown)
                    }
                ),
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            if (pack.description.isNotBlank()) {
                Text(
                    pack.description,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 3,
                    overflow = TextOverflow.Ellipsis
                )
            }
            Text(
                stringResource(R.string.content_authors, pack.authors.joinToString()),
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (compatible) {
                    Button(
                        shape = neonButtonShape(),
                        onClick = onDownload,
                        enabled = !working,
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        if (working) {
                            CircularProgressIndicator(modifier = Modifier.size(18.dp), strokeWidth = 2.dp)
                        } else {
                            Icon(
                                imageVector = if (installed) Icons.Rounded.Refresh else Icons.Rounded.CloudDownload,
                                contentDescription = null
                            )
                        }
                        Spacer(Modifier.width(7.dp))
                        Text(
                            text = stringResource(
                                if (installed) R.string.content_reinstall else R.string.content_download_install
                            ),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
                OutlinedButton(
                    shape = neonButtonShape(),
                    onClick = onSource,
                    enabled = !working,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(Icons.AutoMirrored.Rounded.OpenInNew, contentDescription = null)
                    Spacer(Modifier.width(7.dp))
                    Text(
                        text = stringResource(R.string.content_source),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
    }
}

@Composable
private fun CheatCatalogSectionTitle(text: String) {
    Text(text = text, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
}

@Composable
internal fun ContentCompatibilityBadge(compatible: Boolean) {
    Surface(
        shape = neonShape(10.dp),
        color = if (compatible) Color(0xFF1B6B3A) else MaterialTheme.colorScheme.errorContainer,
        contentColor = if (compatible) Color.White else MaterialTheme.colorScheme.onErrorContainer
    ) {
        Text(
            text = stringResource(
                if (compatible) R.string.content_compatible else R.string.content_not_compatible
            ),
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
            style = MaterialTheme.typography.labelMedium,
            fontWeight = FontWeight.SemiBold
        )
    }
}

internal data class IndexedRemoteCheatCatalog(
    val byCrc: Map<String, List<RemoteCheatPack>>,
    val bySerial: Map<String, List<RemoteCheatPack>>,
    val byTitle: Map<String, List<RemoteCheatPack>>
)

internal data class RemoteCheatSelection(
    val compatible: List<RemoteCheatPack>,
    val otherVersions: List<RemoteCheatPack>
)

internal fun indexRemoteCheatCatalog(entries: List<RemoteCheatPack>): IndexedRemoteCheatCatalog {
    val byCrc = mutableMapOf<String, MutableList<RemoteCheatPack>>()
    val bySerial = mutableMapOf<String, MutableList<RemoteCheatPack>>()
    val byTitle = mutableMapOf<String, MutableList<RemoteCheatPack>>()
    entries.forEach { entry ->
        byCrc.getOrPut(entry.crc.uppercase(Locale.US), ::mutableListOf).add(entry)
        entry.serials.forEach { serial ->
            bySerial.getOrPut(serial.uppercase(Locale.US), ::mutableListOf).add(entry)
        }
        val titleKey = entry.title.cheatCatalogGameTitleKey()
        if (titleKey.isNotEmpty()) byTitle.getOrPut(titleKey, ::mutableListOf).add(entry)
    }
    return IndexedRemoteCheatCatalog(
        byCrc = byCrc,
        bySerial = bySerial,
        byTitle = byTitle
    )
}

internal fun selectRemoteCheatPacks(
    index: IndexedRemoteCheatCatalog,
    serial: String?,
    crc: String?,
    gameTitle: String
): RemoteCheatSelection {
    val normalizedSerial = serial?.takeIf(String::isNotBlank)?.uppercase(Locale.US)
    val normalizedCrc = crc?.takeIf(String::isNotBlank)?.uppercase(Locale.US)
    val titleKey = gameTitle.cheatCatalogGameTitleKey()
    val compatibleById = linkedMapOf<String, RemoteCheatPack>()
    when {
        normalizedCrc != null -> index.byCrc[normalizedCrc].orEmpty()
            .filter { entry ->
                entry.serials.isEmpty() || normalizedSerial == null ||
                    entry.serials.any { it.equals(normalizedSerial, ignoreCase = true) }
            }
            .forEach { compatibleById[it.id] = it }
        normalizedSerial != null -> {
            index.bySerial[normalizedSerial].orEmpty().forEach { compatibleById[it.id] = it }
            index.byTitle[titleKey].orEmpty()
                .filter { it.serials.isEmpty() }
                .forEach { compatibleById[it.id] = it }
        }
        titleKey.isNotEmpty() -> index.byTitle[titleKey].orEmpty()
            .forEach { compatibleById[it.id] = it }
    }
    val compatible = compatibleById.values.sortedWith(
        compareByDescending<RemoteCheatPack> { it.crc.equals(normalizedCrc, ignoreCase = true) }
            .thenBy(RemoteCheatPack::title)
    )
    val compatibleIds = compatibleById.keys
    val otherVersions = if (titleKey.isEmpty()) {
        emptyList()
    } else {
        index.byTitle[titleKey].orEmpty()
            .filterNot { it.id in compatibleIds }
            .sortedWith(compareBy<RemoteCheatPack> { it.title }.thenBy { it.crc })
    }
    return RemoteCheatSelection(compatible = compatible, otherVersions = otherVersions)
}

private enum class CheatOnlinePhase {
    LOADING,
    ERROR,
    EMPTY,
    CONTENT
}

private data class CheatOnlineContentState(
    val phase: CheatOnlinePhase,
    val gamePath: String?,
    val compatiblePacks: List<RemoteCheatPack>,
    val otherVersionPacks: List<RemoteCheatPack>
)
