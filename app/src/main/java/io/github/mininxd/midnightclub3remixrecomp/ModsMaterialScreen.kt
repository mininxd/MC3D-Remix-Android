package io.github.mininxd.midnightclub3remixrecomp

import android.text.format.Formatter
import androidx.activity.compose.BackHandler
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FloatingActionButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun ModsMaterialScreen(
    snapshot: ModLibrarySnapshot,
    hasStorage: Boolean,
    isImporting: Boolean,
    pendingChanges: Boolean,
    onGrantStorage: () -> Unit,
    onOptions: () -> Unit,
    onInstalled: (String) -> Unit,
    onImportZip: () -> Unit,
    onRefresh: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onSaveSettings: (String, SettingSavePayload, (String?) -> Unit) -> Unit,
    onPickFolder: ((String) -> Unit) -> Unit = {},
    onDeleteMod: (InstalledMod) -> Unit,
    onLaunchGame: () -> Unit,
) {
    val cs = MaterialTheme.colorScheme
    val installedList = rememberLazyListState()
    val libraryList = rememberLazyListState()
    var showLibrary by rememberSaveable { mutableStateOf(false) }
    var query by rememberSaveable { mutableStateOf("") }
    var filterIndex by rememberSaveable { mutableIntStateOf(0) }
    var isRefreshing by remember { mutableStateOf(false) }
    var selectedModFolder by remember { mutableStateOf<String?>(null) }
    var showDetailsSheet by remember { mutableStateOf(false) }
    var showSettingsSheet by remember { mutableStateOf(false) }
    var showDeleteDialog by remember { mutableStateOf(false) }
    var selectedLibraryFolder by remember { mutableStateOf<String?>(null) }

    val lib = rememberLibraryState(snapshot.mods, hasStorage, isImporting, onGrantStorage, onInstalled)

    BackHandler(enabled = showLibrary) { showLibrary = false }
    LaunchedEffect(isRefreshing) {
        if (isRefreshing) {
            onRefresh()
            delay(380)
            isRefreshing = false
        }
    }

    val activeCount = remember(snapshot.mods) { snapshot.mods.count { it.enabled } }
    val filteredInstalled = remember(snapshot.mods, filterIndex, query) {
        val term = query.trim()
        val visible = when (filterIndex) {
            1 -> snapshot.mods.filter { it.enabled }
            2 -> snapshot.mods.filter { !it.enabled }
            else -> snapshot.mods
        }
        if (term.isEmpty()) visible else visible.filter {
            it.name.contains(term, ignoreCase = true) ||
                it.author.contains(term, ignoreCase = true) ||
                it.folder.contains(term, ignoreCase = true)
        }
    }
    val selectedMod = remember(snapshot.mods, selectedModFolder) {
        selectedModFolder?.let { folder -> snapshot.mods.find { it.folder == folder } }
    }

    Scaffold(
        modifier = Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal)),
        containerColor = cs.surface,
        topBar = {
            TopAppBar(
                title = {
                    Text(
                        text = if (showLibrary) "Library" else "Mods",
                        fontWeight = FontWeight.SemiBold,
                    )
                },
                colors = TopAppBarDefaults.topAppBarColors(containerColor = cs.surface),
                actions = {
                    IconButton(onClick = onOptions) {
                        Icon(ModsIcons.Settings, contentDescription = "Options", tint = cs.onSurface)
                    }
                    if (pendingChanges) {
                        Button(
                            onClick = onLaunchGame,
                            shape = RoundedCornerShape(50),
                            contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
                            modifier = Modifier.padding(end = 8.dp),
                        ) {
                            Icon(ModsIcons.Play, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Launch", fontWeight = FontWeight.SemiBold)
                        }
                    } else {
                        IconButton(onClick = onLaunchGame, modifier = Modifier.padding(end = 4.dp)) {
                            Icon(ModsIcons.Play, contentDescription = "Launch MC3D Remix", tint = cs.onSurface)
                        }
                    }
                },
            )
        },
        bottomBar = {
            Column(modifier = Modifier.fillMaxWidth()) {
                val activeNotice = LibraryDownloadManager.notice.value
                if (activeNotice != null) {
                    LaunchedEffect(activeNotice.id) {
                        delay(4500)
                        LibraryDownloadManager.dismissNotice(activeNotice.id)
                    }
                    Card(
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 6.dp),
                        shape = RoundedCornerShape(20.dp),
                        colors = CardDefaults.cardColors(containerColor = cs.surfaceContainerHighest),
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth().padding(start = 16.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = activeNotice.message,
                                style = MaterialTheme.typography.bodyMedium,
                                fontWeight = FontWeight.Medium,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.weight(1f),
                            )
                            if (activeNotice.showLaunch) {
                                TextButton(onClick = {
                                    LibraryDownloadManager.dismissNotice(activeNotice.id)
                                    onLaunchGame()
                                }) {
                                    Text("Launch", fontWeight = FontWeight.SemiBold)
                                }
                            }
                            IconButton(onClick = { LibraryDownloadManager.dismissNotice(activeNotice.id) }) {
                                Icon(ModsIcons.Close, contentDescription = "Dismiss", modifier = Modifier.size(16.dp))
                            }
                        }
                    }
                }
                NavigationBar(containerColor = cs.surfaceContainer) {
                    NavigationBarItem(
                        selected = !showLibrary,
                        onClick = { showLibrary = false },
                        icon = { Icon(ModsIcons.Modules, contentDescription = null) },
                        label = { Text("Installed") },
                    )
                    NavigationBarItem(
                        selected = showLibrary,
                        onClick = { showLibrary = true },
                        icon = { Icon(ModsIcons.Archive, contentDescription = null) },
                        label = { Text("Library") },
                    )
                }
            }
        },
        floatingActionButton = {
            if (!showLibrary && !isImporting) {
                FloatingActionButton(
                    onClick = { if (hasStorage) onImportZip() else onGrantStorage() },
                    shape = RoundedCornerShape(18.dp),
                ) {
                    Icon(ModsIcons.Add, contentDescription = "Import Mod (.zip)")
                }
            }
        },
    ) { padding ->
        if (showLibrary) {
            M3LibraryContent(
                lib = lib,
                listState = libraryList,
                contentPadding = padding,
                hasStorage = hasStorage,
                onGrantStorage = onGrantStorage,
                onOpenDetails = { selectedLibraryFolder = it },
            )
        } else {
            PullToRefreshBox(
                isRefreshing = isRefreshing,
                onRefresh = { isRefreshing = true },
                modifier = Modifier.fillMaxSize().padding(padding),
            ) {
                LazyColumn(
                    state = installedList,
                    modifier = Modifier.fillMaxSize(),
                    contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 92.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    if (!hasStorage) {
                        item(key = "storage") { M3StorageBanner(onGrantStorage) }
                    }
                    if (isImporting) {
                        item(key = "importing") {
                            Card(
                                modifier = Modifier.fillMaxWidth(),
                                shape = RoundedCornerShape(22.dp),
                                colors = CardDefaults.cardColors(containerColor = cs.surfaceContainerLow),
                            ) {
                                Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                    Text("Installing mod…", fontWeight = FontWeight.SemiBold)
                                    LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                                }
                            }
                        }
                    }
                    if (snapshot.mods.isEmpty()) {
                        if (hasStorage && !isImporting) {
                            item(key = "empty") {
                                Card(
                                    modifier = Modifier.fillMaxWidth(),
                                    shape = RoundedCornerShape(24.dp),
                                    colors = CardDefaults.cardColors(containerColor = cs.surfaceContainerLow),
                                ) {
                                    Column(
                                        modifier = Modifier.fillMaxWidth().padding(28.dp),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                        verticalArrangement = Arrangement.spacedBy(6.dp),
                                    ) {
                                        Text("No Mods Installed", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                        Text("Tap + to import a ZIP or browse Library.", style = MaterialTheme.typography.bodyMedium, color = cs.onSurfaceVariant)
                                    }
                                }
                            }
                        }
                    } else {
                        if (snapshot.mods.size >= 2) {
                            item(key = "search") {
                                OutlinedTextField(
                                    value = query,
                                    onValueChange = { query = it },
                                    placeholder = { Text("Search installed mods") },
                                    singleLine = true,
                                    shape = RoundedCornerShape(50),
                                    trailingIcon = if (query.isNotEmpty()) {
                                        {
                                            IconButton(onClick = { query = "" }) {
                                                Icon(ModsIcons.Close, contentDescription = "Clear", modifier = Modifier.size(18.dp))
                                            }
                                        }
                                    } else null,
                                    modifier = Modifier.fillMaxWidth(),
                                )
                            }
                            item(key = "filters") {
                                Row(
                                    modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                ) {
                                    listOf(
                                        "All (${snapshot.mods.size})",
                                        "Active ($activeCount)",
                                        "Off (${snapshot.mods.size - activeCount})",
                                    ).forEachIndexed { idx, label ->
                                        FilterChip(
                                            selected = filterIndex == idx,
                                            onClick = { filterIndex = idx },
                                            label = { Text(label) },
                                        )
                                    }
                                }
                            }
                        }
                        items(filteredInstalled, key = { "m3_inst:${it.folder}" }) { mod ->
                            M3InstalledModCard(
                                mod = mod,
                                onToggle = { onToggleMod(mod.folder, it) },
                                onClick = {
                                    selectedModFolder = mod.folder
                                    showDetailsSheet = true
                                },
                            )
                        }
                    }
                }
            }
        }
    }

    if (showDetailsSheet && selectedMod != null) {
        M3InstalledDetailsSheet(
            mod = selectedMod,
            onToggle = { onToggleMod(selectedMod.folder, it) },
            onEditSettings = {
                showDetailsSheet = false
                showSettingsSheet = true
            },
            onRequestRemove = {
                showDetailsSheet = false
                showDeleteDialog = true
            },
            onDismiss = { showDetailsSheet = false },
        )
    }

    if (showSettingsSheet && selectedMod != null) {
        M3SettingsSheet(
            mod = selectedMod,
            hasStorage = hasStorage,
            onGrantStorage = onGrantStorage,
            onPickFolder = onPickFolder,
            onSaveSettings = onSaveSettings,
            onDismiss = { showSettingsSheet = false },
        )
    }

    if (showDeleteDialog && selectedMod != null) {
        AlertDialog(
            onDismissRequest = { showDeleteDialog = false },
            title = { Text("Remove Mod?") },
            text = { Text("Delete \"${selectedMod.name}\" from mc3dr/mods/? This cannot be undone.") },
            dismissButton = {
                TextButton(onClick = { showDeleteDialog = false }) { Text("Cancel") }
            },
            confirmButton = {
                Button(
                    onClick = {
                        val target = selectedMod
                        showDeleteDialog = false
                        selectedModFolder = null
                        onDeleteMod(target)
                    },
                    colors = ButtonDefaults.buttonColors(containerColor = cs.error, contentColor = cs.onError),
                ) {
                    Text("Remove")
                }
            },
        )
    }

    val detailsRemote = selectedLibraryFolder?.let { folder -> lib.remoteMods.find { it.folder == folder } }
    if (detailsRemote != null) {
        M3LibraryDetailsSheet(
            remote = detailsRemote,
            manifest = lib.manifests[detailsRemote.folder],
            iconPath = lib.iconPaths[detailsRemote.folder].orEmpty(),
            installedMod = lib.matchInstalled(detailsRemote),
            downloadState = LibraryDownloadManager.states[detailsRemote.folder],
            hasStorage = hasStorage,
            onDownload = { lib.startDownload(detailsRemote) },
            onCancel = { LibraryDownloadManager.cancel(detailsRemote.folder) },
            onDismiss = { selectedLibraryFolder = null },
        )
    }
}

@Composable
private fun M3StorageBanner(onGrantStorage: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    Card(
        modifier = Modifier.fillMaxWidth().clickable(onClick = onGrantStorage),
        shape = RoundedCornerShape(22.dp),
        colors = CardDefaults.cardColors(containerColor = cs.primaryContainer),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth().padding(16.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Icon(ModsIcons.Shield, contentDescription = null, tint = cs.onPrimaryContainer)
            Column(modifier = Modifier.weight(1f)) {
                Text("Storage Access Required", fontWeight = FontWeight.SemiBold, color = cs.onPrimaryContainer)
                Text("Allow access to read and install mods.", style = MaterialTheme.typography.bodySmall, color = cs.onPrimaryContainer)
            }
            Text("Grant", fontWeight = FontWeight.SemiBold, color = cs.onPrimaryContainer)
        }
    }
}

@Composable
private fun M3InstalledModCard(
    mod: InstalledMod,
    onToggle: (Boolean) -> Unit,
    onClick: () -> Unit,
) {
    val cs = MaterialTheme.colorScheme
    val contentAlpha by animateFloatAsState(if (mod.enabled) 1f else 0.52f, tween(200), label = "m3ModAlpha")
    val catBadge = formatCategoryBadge(mod.category, mod.subCategory)
    Card(
        modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(24.dp)).clickable(role = Role.Button, onClick = onClick),
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(containerColor = cs.surfaceContainerLow),
    ) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                ModSquircleIcon(mod.iconPath, mod.name, 50.dp, 14.dp, Modifier.alpha(contentAlpha))
                Column(modifier = Modifier.weight(1f).alpha(contentAlpha)) {
                    Text(mod.name, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(
                        text = buildString {
                            append("v${mod.version} · ${mod.author}")
                            if (catBadge.isNotEmpty()) append(" · $catBadge")
                            val compat = mod.compatibility
                            if (compat.hasRequirements) append(" · ${compat.shortBadge()}")
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = if (mod.compatibility.isCompatible) cs.onSurfaceVariant else cs.error,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                Switch(checked = mod.enabled, onCheckedChange = onToggle)
            }
            if (mod.description.isNotBlank()) {
                Text(
                    text = mod.description,
                    style = MaterialTheme.typography.bodyMedium,
                    color = cs.onSurfaceVariant,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.alpha(contentAlpha),
                )
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun M3LibraryContent(
    lib: LibraryState,
    listState: androidx.compose.foundation.lazy.LazyListState,
    contentPadding: PaddingValues,
    hasStorage: Boolean,
    onGrantStorage: () -> Unit,
    onOpenDetails: (String) -> Unit,
) {
    val cs = MaterialTheme.colorScheme
    PullToRefreshBox(
        isRefreshing = lib.loading,
        onRefresh = lib.onRefresh,
        modifier = Modifier.fillMaxSize().padding(contentPadding),
    ) {
        LazyColumn(
            state = listState,
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            if (!hasStorage) item(key = "storage") { M3StorageBanner(onGrantStorage) }
            if (lib.remoteMods.size >= 2 || lib.query.isNotEmpty()) {
                item(key = "search") {
                    OutlinedTextField(
                        value = lib.query,
                        onValueChange = lib.onQueryChange,
                        placeholder = { Text("Search library mods") },
                        singleLine = true,
                        shape = RoundedCornerShape(50),
                        trailingIcon = if (lib.query.isNotEmpty()) {
                            {
                                IconButton(onClick = { lib.onQueryChange("") }) {
                                    Icon(ModsIcons.Close, contentDescription = "Clear", modifier = Modifier.size(18.dp))
                                }
                            }
                        } else null,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
            if (lib.categories.size >= 2) {
                item(key = "categories") {
                    Row(
                        modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        FilterChip(
                            selected = lib.selectedCategory.isEmpty(),
                            onClick = { lib.onSelectCategory("") },
                            label = { Text("All") },
                        )
                        lib.categories.forEach { cat ->
                            FilterChip(
                                selected = lib.selectedCategory == cat,
                                onClick = { lib.onSelectCategory(cat) },
                                label = { Text(formatCategoryLabel(cat)) },
                            )
                        }
                    }
                }
            }
            if (lib.subCategories.size >= 2) {
                item(key = "subcategories") {
                    Row(
                        modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        FilterChip(
                            selected = lib.selectedSubCategory.isEmpty(),
                            onClick = { lib.onSelectSubCategory("") },
                            label = { Text("All") },
                        )
                        lib.subCategories.forEach { sub ->
                            FilterChip(
                                selected = lib.selectedSubCategory == sub,
                                onClick = { lib.onSelectSubCategory(sub) },
                                label = { Text(formatCategoryLabel(sub)) },
                            )
                        }
                    }
                }
            }
            item(key = "header") {
                Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        text = when {
                            lib.loading && lib.remoteMods.isEmpty() -> "Loading Library…"
                            lib.error != null && lib.remoteMods.isEmpty() && !lib.hasListing -> "Library unavailable"
                            else -> "Available mods (${lib.filteredMods.size})"
                        },
                        style = MaterialTheme.typography.labelLarge,
                        color = cs.primary,
                        modifier = Modifier.weight(1f).padding(start = 4.dp),
                    )
                    if (!lib.loading) {
                        IconButton(onClick = lib.onRefresh) {
                            Icon(ModsIcons.Refresh, contentDescription = "Refresh Library", tint = cs.onSurface)
                        }
                    }
                }
            }
            if (lib.error != null) {
                item(key = "error") {
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(22.dp),
                        colors = CardDefaults.cardColors(containerColor = cs.errorContainer),
                    ) {
                        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            Text("Couldn’t refresh Library", fontWeight = FontWeight.SemiBold, color = cs.onErrorContainer)
                            Text(lib.error, style = MaterialTheme.typography.bodySmall, color = cs.onErrorContainer)
                            TextButton(onClick = lib.onRefresh) { Text("Retry") }
                        }
                    }
                }
            }
            items(lib.filteredMods, key = { "m3_lib:${it.folder}" }) { mod ->
                M3LibraryModCard(
                    remote = mod,
                    manifest = lib.manifests[mod.folder],
                    iconPath = lib.iconPaths[mod.folder].orEmpty(),
                    installedMod = lib.matchInstalled(mod),
                    downloadState = LibraryDownloadManager.states[mod.folder],
                    onOpenDetails = { onOpenDetails(mod.folder) },
                    onDownload = { lib.startDownload(mod) },
                    onCancel = { LibraryDownloadManager.cancel(mod.folder) },
                )
            }
        }
    }
}

@Composable
private fun M3LibraryModCard(
    remote: S3GameDownloader.RemoteMod,
    manifest: S3GameDownloader.ModManifest?,
    iconPath: String,
    installedMod: InstalledMod?,
    downloadState: LibraryDownloadState?,
    onOpenDetails: () -> Unit,
    onDownload: () -> Unit,
    onCancel: () -> Unit,
) {
    val context = LocalContext.current
    val cs = MaterialTheme.colorScheme
    val title = manifest?.name?.ifBlank { remote.folder } ?: remote.folder
    val sizeText = Formatter.formatShortFileSize(context, remote.totalSize)
    val fileCount = if (remote.files.size == 1) "1 file" else "${remote.files.size} files"
    val hasUpdate = installedMod != null && manifest != null && installedMod.version.trim() != manifest.version.trim()
    val catBadge = manifest?.let { formatCategoryBadge(it.category, it.subCategory) }.orEmpty()

    Card(
        modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(24.dp)).clickable(role = Role.Button, onClick = onOpenDetails),
        shape = RoundedCornerShape(24.dp),
        colors = CardDefaults.cardColors(containerColor = cs.surfaceContainerLow),
    ) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                ModSquircleIcon(iconPath, title, 50.dp, 14.dp)
                Column(modifier = Modifier.weight(1f)) {
                    Text(title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(
                        text = if (manifest != null) {
                            buildString {
                                append("${manifest.author.ifBlank { "Unknown" }} · v${manifest.version}")
                                if (catBadge.isNotEmpty()) append(" · $catBadge")
                            }
                        } else "Loading info…",
                        style = MaterialTheme.typography.bodySmall,
                        color = cs.onSurfaceVariant,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                when (downloadState) {
                    is LibraryDownloadState.Downloading -> {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("${(downloadState.progress * 100).toInt()}%", color = cs.primary, style = MaterialTheme.typography.labelLarge)
                            IconButton(onClick = onCancel, modifier = Modifier.size(34.dp)) {
                                Icon(ModsIcons.Close, contentDescription = "Cancel", modifier = Modifier.size(16.dp))
                            }
                        }
                    }
                    is LibraryDownloadState.Installing -> {
                        Surface(shape = RoundedCornerShape(50), color = cs.primaryContainer) {
                            Text("Installing", style = MaterialTheme.typography.labelMedium, color = cs.onPrimaryContainer, modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp))
                        }
                    }
                    is LibraryDownloadState.Failed -> {
                        Button(onClick = onDownload, shape = RoundedCornerShape(50), contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp)) {
                            Text("Retry")
                        }
                    }
                    null -> when {
                        hasUpdate -> {
                            Button(onClick = onDownload, shape = RoundedCornerShape(50), contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp)) {
                                Text("Update")
                            }
                        }
                        installedMod != null -> {
                            Surface(shape = RoundedCornerShape(50), color = cs.secondaryContainer) {
                                Text("Installed", style = MaterialTheme.typography.labelMedium, color = cs.onSecondaryContainer, modifier = Modifier.padding(horizontal = 12.dp, vertical = 6.dp))
                            }
                        }
                        else -> {
                            FilledTonalButton(onClick = onDownload, shape = RoundedCornerShape(50), contentPadding = PaddingValues(horizontal = 16.dp, vertical = 6.dp)) {
                                Text("Get", fontWeight = FontWeight.SemiBold)
                            }
                        }
                    }
                }
            }
            if (manifest != null && manifest.description.isNotBlank()) {
                Text(manifest.description, style = MaterialTheme.typography.bodyMedium, color = cs.onSurfaceVariant, maxLines = 2, overflow = TextOverflow.Ellipsis)
            }
            if (downloadState is LibraryDownloadState.Downloading) {
                LinearProgressIndicator(progress = { downloadState.progress }, modifier = Modifier.fillMaxWidth())
            } else if (downloadState is LibraryDownloadState.Installing) {
                LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
            }
            val footer = when {
                downloadState is LibraryDownloadState.Failed -> downloadState.message
                downloadState is LibraryDownloadState.Downloading -> "${Formatter.formatShortFileSize(context, downloadState.bytesDone)} / $sizeText"
                hasUpdate && installedMod != null -> "Installed v${installedMod.version} · $sizeText · $fileCount"
                else -> "$sizeText · $fileCount"
            }
            Text(footer, style = MaterialTheme.typography.bodySmall, color = if (downloadState is LibraryDownloadState.Failed) cs.error else cs.onSurfaceVariant)
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun M3InstalledDetailsSheet(
    mod: InstalledMod,
    onToggle: (Boolean) -> Unit,
    onEditSettings: () -> Unit,
    onRequestRemove: () -> Unit,
    onDismiss: () -> Unit,
) {
    val cs = MaterialTheme.colorScheme
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
    ) {
        Column(
            modifier = Modifier.fillMaxWidth().padding(horizontal = 20.dp).padding(bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                ModSquircleIcon(mod.iconPath, mod.name, 52.dp, 14.dp)
                Column(modifier = Modifier.weight(1f)) {
                    Text(mod.name, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.SemiBold)
                    Text("v${mod.version} · ${mod.author}", style = MaterialTheme.typography.bodyMedium, color = cs.onSurfaceVariant)
                }
                Switch(checked = mod.enabled, onCheckedChange = onToggle)
            }
            if (mod.description.isNotBlank()) {
                Text(mod.description, style = MaterialTheme.typography.bodyMedium, color = cs.onSurface)
            }
            if (mod.hasSettings) {
                val single = mod.settingsEntries.singleOrNull()
                val actionLabel = when {
                    mod.settingsButton.isNotBlank() -> mod.settingsButton
                    single != null && single.structured -> single.label
                    else -> "Adjust Mod"
                }
                val actionSummary = when {
                    single != null -> ModLibrary.summarizeSingleSetting(single)
                    mod.settingsEntries.isNotEmpty() -> "${mod.settingsEntries.size} options available"
                    else -> mod.settingsError ?: "Customize mod"
                }
                Card(
                    modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(20.dp)).clickable(onClick = onEditSettings),
                    shape = RoundedCornerShape(20.dp),
                    colors = CardDefaults.cardColors(containerColor = cs.primaryContainer),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Box(
                            modifier = Modifier.size(38.dp).clip(RoundedCornerShape(12.dp)).background(cs.primary.copy(alpha = 0.16f)),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(ModsIcons.Tune, contentDescription = null, tint = cs.onPrimaryContainer, modifier = Modifier.size(20.dp))
                        }
                        Column(modifier = Modifier.weight(1f)) {
                            Text(actionLabel, fontWeight = FontWeight.SemiBold, color = cs.onPrimaryContainer)
                            Text(actionSummary, style = MaterialTheme.typography.bodySmall, color = cs.onPrimaryContainer.copy(alpha = 0.8f))
                        }
                        Icon(ModsIcons.ChevronRight, contentDescription = null, tint = cs.onPrimaryContainer, modifier = Modifier.size(20.dp))
                    }
                }
            }
            Card(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(20.dp),
                colors = CardDefaults.cardColors(containerColor = cs.surfaceContainer),
            ) {
                M3InfoRow("Folder", mod.folder)
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                M3InfoRow("Entry Script", if (mod.hasScript) mod.entry else "None")
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                M3InfoRow("Load Order", "#${mod.loadOrder}")
                val compat = mod.compatibility
                if (compat.hasRequirements) {
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                    M3InfoRow("Compatibility", compat.summary())
                }
            }
            if (!mod.compatibility.isCompatible) {
                Text(
                    text = mod.compatibility.summary() + " — update the app to use all features of this mod.",
                    color = cs.error,
                    style = MaterialTheme.typography.bodySmall,
                )
            }
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                OutlinedButton(
                    onClick = onRequestRemove,
                    modifier = Modifier.weight(1f),
                    colors = ButtonDefaults.outlinedButtonColors(contentColor = cs.error),
                ) { Text("Remove") }
                Button(onClick = onDismiss, modifier = Modifier.weight(1f)) { Text("Done") }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun M3LibraryDetailsSheet(
    remote: S3GameDownloader.RemoteMod,
    manifest: S3GameDownloader.ModManifest?,
    iconPath: String,
    installedMod: InstalledMod?,
    downloadState: LibraryDownloadState?,
    hasStorage: Boolean,
    onDownload: () -> Unit,
    onCancel: () -> Unit,
    onDismiss: () -> Unit,
) {
    val context = LocalContext.current
    val cs = MaterialTheme.colorScheme
    var showTechnical by remember(remote.folder) { mutableStateOf(false) }
    val title = manifest?.name?.ifBlank { remote.folder } ?: remote.folder
    val sizeText = Formatter.formatShortFileSize(context, remote.totalSize)
    val fileCountText = if (remote.files.size == 1) "1 file" else "${remote.files.size} files"
    val hasUpdate = installedMod != null && manifest != null && installedMod.version.trim() != manifest.version.trim()
    val categoryDisplay = listOfNotNull(
        manifest?.category?.takeIf { it.isNotBlank() }?.let(::formatCategoryLabel),
        manifest?.subCategory?.takeIf { it.isNotBlank() }?.let(::formatCategoryLabel),
    ).joinToString(" / ")

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
    ) {
        LazyColumn(
            modifier = Modifier.fillMaxWidth().heightIn(max = 520.dp),
            contentPadding = PaddingValues(start = 20.dp, end = 20.dp, bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item(key = "hero") {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    ModSquircleIcon(iconPath, title, 52.dp, 14.dp)
                    Column(modifier = Modifier.weight(1f)) {
                        Text(title, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.SemiBold)
                        Text(
                            text = if (manifest != null) "v${manifest.version} · ${manifest.author.ifBlank { "Unknown" }}" else remote.folder,
                            style = MaterialTheme.typography.bodyMedium,
                            color = cs.onSurfaceVariant,
                        )
                    }
                }
            }
            if (manifest != null && manifest.description.isNotBlank()) {
                item(key = "desc") { Text(manifest.description, style = MaterialTheme.typography.bodyMedium) }
            }
            if (downloadState is LibraryDownloadState.Downloading) {
                item(key = "prog") {
                    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        LinearProgressIndicator(progress = { downloadState.progress }, modifier = Modifier.fillMaxWidth())
                        Text("${(downloadState.progress * 100).toInt()}% · ${Formatter.formatShortFileSize(context, downloadState.bytesDone)} / $sizeText", style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                    }
                }
            } else if (downloadState is LibraryDownloadState.Installing) {
                item(key = "inst") { LinearProgressIndicator(modifier = Modifier.fillMaxWidth()) }
            } else if (downloadState is LibraryDownloadState.Failed) {
                item(key = "err") { Text(downloadState.message, color = cs.error, style = MaterialTheme.typography.bodySmall) }
            }
            item(key = "actions") {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    when (downloadState) {
                        is LibraryDownloadState.Downloading -> {
                            OutlinedButton(onClick = onCancel, modifier = Modifier.weight(1f)) { Text("Cancel Download") }
                        }
                        is LibraryDownloadState.Installing -> {
                            Button(onClick = {}, enabled = false, modifier = Modifier.weight(1f)) { Text("Installing…") }
                        }
                        else -> {
                            Button(onClick = onDownload, modifier = Modifier.weight(1f)) {
                                Text(
                                    when {
                                        !hasStorage -> "Allow Storage"
                                        downloadState is LibraryDownloadState.Failed -> "Retry"
                                        hasUpdate -> "Update"
                                        installedMod != null -> "Reinstall"
                                        else -> "Get"
                                    },
                                )
                            }
                            OutlinedButton(onClick = onDismiss, modifier = Modifier.weight(1f)) { Text("Close") }
                        }
                    }
                }
            }
            item(key = "info") {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(20.dp),
                    colors = CardDefaults.cardColors(containerColor = cs.surfaceContainer),
                ) {
                    if (categoryDisplay.isNotEmpty()) {
                        M3InfoRow("Category", categoryDisplay)
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                    }
                    M3InfoRow("Size", sizeText)
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                    M3InfoRow("Files", fileCountText)
                    if (installedMod != null) {
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                        M3InfoRow("Installed", "v${installedMod.version}")
                    }
                    if (manifest != null) {
                        val compat = ModLibrary.checkCompatibility(manifest.sdkVer, manifest.appVer)
                        if (compat.hasRequirements) {
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                            M3InfoRow("Compatibility", compat.summary())
                        }
                    }
                }
            }
            item(key = "tech_toggle") {
                Card(
                    modifier = Modifier.fillMaxWidth().clip(RoundedCornerShape(20.dp)).clickable { showTechnical = !showTechnical },
                    shape = RoundedCornerShape(20.dp),
                    colors = CardDefaults.cardColors(containerColor = cs.surfaceContainer),
                ) {
                    Row(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text("Technical Info", fontWeight = FontWeight.Medium)
                            Text(if (showTechnical) "Hide ID, files, and manifest" else "Mod ID, files, and metadata.json", style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                        }
                        Icon(ModsIcons.ChevronRight, contentDescription = null, tint = cs.onSurfaceVariant, modifier = Modifier.size(18.dp))
                    }
                }
            }
            if (showTechnical) {
                item(key = "tech_ids") {
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(20.dp),
                        colors = CardDefaults.cardColors(containerColor = cs.surfaceContainer),
                    ) {
                        M3InfoRow("Folder", remote.folder)
                        if (manifest != null && manifest.modId.isNotBlank()) {
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp), color = cs.outlineVariant)
                            M3InfoRow("Mod ID", manifest.modId)
                        }
                    }
                }
                items(remote.files, key = { it.key }) { obj ->
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(16.dp),
                        colors = CardDefaults.cardColors(containerColor = cs.surfaceContainer),
                    ) {
                        Row(modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                            Text(remote.relativePath(obj), modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis)
                            Spacer(Modifier.width(12.dp))
                            Text(Formatter.formatShortFileSize(context, obj.size), style = MaterialTheme.typography.labelSmall, color = cs.onSurfaceVariant)
                        }
                    }
                }
                if (manifest != null) {
                    item(key = "meta") {
                        Card(
                            modifier = Modifier.fillMaxWidth(),
                            shape = RoundedCornerShape(20.dp),
                            colors = CardDefaults.cardColors(containerColor = cs.surfaceContainer),
                        ) {
                            Text(
                                text = prettyMetadata(manifest.rawJson),
                                modifier = Modifier.fillMaxWidth().padding(16.dp),
                                fontSize = 12.sp,
                                lineHeight = 18.sp,
                                fontFamily = FontFamily.Monospace,
                            )
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun M3SettingsSheet(
    mod: InstalledMod,
    hasStorage: Boolean,
    onGrantStorage: () -> Unit,
    onPickFolder: ((String) -> Unit) -> Unit,
    onSaveSettings: (String, SettingSavePayload, (String?) -> Unit) -> Unit,
    onDismiss: () -> Unit,
) {
    val cs = MaterialTheme.colorScheme
    val entries = mod.settingsEntries
    val single = entries.singleOrNull()
    var intDrafts by remember(mod.folder, mod.settingsEntries) {
        mutableStateOf(entries.filter { it.type == SettingType.INT }.associate { it.key to it.value.toString() })
    }
    var boolDrafts by remember(mod.folder, mod.settingsEntries) {
        mutableStateOf(entries.filter { it.type == SettingType.BOOL }.associate { it.key to it.boolValue })
    }
    var stringDrafts by remember(mod.folder, mod.settingsEntries) {
        mutableStateOf(entries.filter { it.type == SettingType.FOLDER }.associate { it.key to it.stringValue })
    }
    var saving by remember(mod.folder) { mutableStateOf(false) }
    var saveError by remember(mod.folder) { mutableStateOf<String?>(null) }

    val parsedInts = entries.filter { it.type == SettingType.INT }.associate { it.key to intDrafts[it.key]?.toLongOrNull() }
    val allValid = entries.isNotEmpty() && entries.all { entry ->
        when (entry.type) {
            SettingType.INT -> {
                val v = parsedInts[entry.key]
                v != null && v in entry.min..entry.max
            }
            SettingType.BOOL -> true
            SettingType.FOLDER -> {
                val p = stringDrafts[entry.key].orEmpty()
                !p.contains("..")
            }
        }
    }
    val hasChanges = entries.any { entry ->
        when (entry.type) {
            SettingType.INT -> parsedInts[entry.key] != entry.value
            SettingType.BOOL -> boolDrafts[entry.key] != entry.boolValue
            SettingType.FOLDER -> (stringDrafts[entry.key] ?: "") != entry.stringValue
        }
    }
    val canSave = !saving && allValid && hasChanges

    val sheetTitle = when {
        mod.settingsButton.isNotBlank() -> mod.settingsButton
        single != null && single.structured -> single.label
        else -> "Adjust ${mod.name}"
    }

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
    ) {
        Column(
            modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(horizontal = 20.dp).padding(bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Text(sheetTitle, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.SemiBold)
            if (mod.settingsError != null) {
                Text(mod.settingsError, color = cs.error)
            } else {
                entries.forEach { entry ->
                    when (entry.type) {
                        SettingType.FOLDER -> {
                            val folderPath = stringDrafts[entry.key].orEmpty()
                            val trackCount = remember(folderPath) { ModLibrary.countAudioFiles(folderPath) }
                            Surface(
                                modifier = Modifier.fillMaxWidth(),
                                shape = RoundedCornerShape(20.dp),
                                color = cs.surfaceContainerHigh,
                            ) {
                                Column(
                                    modifier = Modifier.padding(16.dp),
                                    verticalArrangement = Arrangement.spacedBy(10.dp),
                                ) {
                                    Row(
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    ) {
                                        Icon(ModsIcons.Folder, contentDescription = null, tint = cs.primary, modifier = Modifier.size(20.dp))
                                        Text(entry.label, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                    }
                                    if (entry.description.isNotBlank()) {
                                        Text(entry.description, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                                    }
                                    Surface(
                                        modifier = Modifier.fillMaxWidth(),
                                        shape = RoundedCornerShape(14.dp),
                                        color = cs.surface,
                                    ) {
                                        Column(
                                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
                                            verticalArrangement = Arrangement.spacedBy(4.dp),
                                        ) {
                                            Text(
                                                text = if (folderPath.isBlank()) "No folder selected" else folderPath,
                                                style = MaterialTheme.typography.bodyMedium,
                                                color = if (folderPath.isBlank()) cs.onSurfaceVariant else cs.onSurface,
                                                fontWeight = if (folderPath.isBlank()) FontWeight.Normal else FontWeight.Medium,
                                            )
                                            if (folderPath.isNotBlank()) {
                                                Text(
                                                    text = if (trackCount > 0) {
                                                        "$trackCount audio track${if (trackCount == 1) "" else "s"} ready (.mp3, .m4a, .aac, .ogg, .opus, .flac, .wav)"
                                                    } else {
                                                        "No supported audio files found in this folder."
                                                    },
                                                    style = MaterialTheme.typography.bodySmall,
                                                    color = if (trackCount > 0) cs.primary else cs.onSurfaceVariant,
                                                )
                                            }
                                        }
                                    }
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    ) {
                                        FilledTonalButton(
                                            onClick = {
                                                if (!hasStorage) {
                                                    onGrantStorage()
                                                } else {
                                                    onPickFolder { picked ->
                                                        stringDrafts = stringDrafts + (entry.key to picked)
                                                        saveError = null
                                                    }
                                                }
                                            },
                                            modifier = Modifier.weight(1f),
                                        ) {
                                            Text(
                                                when {
                                                    !hasStorage -> "Grant File Access"
                                                    folderPath.isBlank() -> "Choose Folder"
                                                    else -> "Change Folder"
                                                },
                                            )
                                        }
                                        if (folderPath.isNotBlank()) {
                                            OutlinedButton(
                                                onClick = {
                                                    stringDrafts = stringDrafts + (entry.key to "")
                                                    saveError = null
                                                },
                                            ) { Text("Clear") }
                                        }
                                    }
                                }
                            }
                        }
                        SettingType.BOOL -> {
                            val checked = boolDrafts[entry.key] ?: entry.boolValue
                            Surface(
                                modifier = Modifier.fillMaxWidth(),
                                shape = RoundedCornerShape(18.dp),
                                color = cs.surfaceContainerHigh,
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 14.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                                ) {
                                    Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                        Text(entry.label, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                        if (entry.description.isNotBlank()) {
                                            Text(entry.description, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                                        }
                                    }
                                    Switch(
                                        checked = checked,
                                        onCheckedChange = { on ->
                                            boolDrafts = boolDrafts + (entry.key to on)
                                            saveError = null
                                        },
                                    )
                                }
                            }
                        }
                        SettingType.INT -> {
                            val text = intDrafts[entry.key].orEmpty()
                            val numVal = text.toLongOrNull()
                            val isInvalid = text.isEmpty() || numVal == null || numVal !in entry.min..entry.max

                            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                OutlinedTextField(
                                    value = text,
                                    onValueChange = { raw ->
                                        intDrafts = intDrafts + (entry.key to raw.filter(Char::isDigit).take(12))
                                        saveError = null
                                    },
                                    label = { Text(entry.label) },
                                    isError = isInvalid,
                                    singleLine = true,
                                    shape = RoundedCornerShape(16.dp),
                                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number, imeAction = ImeAction.Done),
                                    trailingIcon = if (text.isNotEmpty()) {
                                        {
                                            IconButton(onClick = { intDrafts = intDrafts + (entry.key to "") }) {
                                                Icon(ModsIcons.Close, contentDescription = "Clear", modifier = Modifier.size(18.dp))
                                            }
                                        }
                                    } else null,
                                    supportingText = {
                                        Text(
                                            if (isInvalid) "Enter ${formatSettingValue(entry.min, entry.currency)} – ${formatSettingValue(entry.max, entry.currency)}"
                                            else "${formatSettingValue(numVal!!, entry.currency)}  ·  Max ${formatSettingValue(entry.max, false)}",
                                        )
                                    },
                                    modifier = Modifier.fillMaxWidth(),
                                )
                                if (entry.description.isNotBlank()) {
                                    Text(entry.description, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                                }
                                if (entry.templates.isNotEmpty()) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    ) {
                                        entry.templates.forEach { (tplLabel, tplValue) ->
                                            FilterChip(
                                                selected = numVal == tplValue,
                                                onClick = {
                                                    intDrafts = intDrafts + (entry.key to tplValue.toString())
                                                    saveError = null
                                                },
                                                label = { Text(tplLabel) },
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Text("Changes apply next time you launch the game.", style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                saveError?.let { Text(it, color = cs.error, style = MaterialTheme.typography.bodySmall) }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    OutlinedButton(
                        onClick = {
                            intDrafts = entries.filter { it.type == SettingType.INT }.associate { it.key to it.value.toString() }
                            boolDrafts = entries.filter { it.type == SettingType.BOOL }.associate { it.key to it.boolValue }
                            stringDrafts = entries.filter { it.type == SettingType.FOLDER }.associate { it.key to it.stringValue }
                            saveError = null
                        },
                        enabled = hasChanges && !saving,
                        modifier = Modifier.weight(1f),
                    ) { Text("Reset") }
                    Button(
                        onClick = {
                            if (!canSave) return@Button
                            val payload = SettingSavePayload(
                                intValues = parsedInts.mapValues { it.value!! },
                                boolValues = boolDrafts,
                                stringValues = stringDrafts,
                            )
                            saving = true
                            saveError = null
                            onSaveSettings(mod.folder, payload) { error ->
                                saving = false
                                if (error == null) onDismiss() else saveError = error
                            }
                        },
                        enabled = canSave,
                        modifier = Modifier.weight(1f),
                    ) { Text(if (saving) "Saving…" else "Save") }
                }
            }
        }
    }
}

@Composable
private fun M3InfoRow(label: String, value: String) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(label, fontWeight = FontWeight.Medium, color = MaterialTheme.colorScheme.onSurface)
        Spacer(Modifier.width(16.dp))
        Text(value, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}
