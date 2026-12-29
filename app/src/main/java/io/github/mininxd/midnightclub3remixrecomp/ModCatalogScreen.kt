package io.github.mininxd.midnightclub3remixrecomp

import android.content.Context
import android.text.format.Formatter
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext
import org.json.JSONObject
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.LinearProgressIndicator
import top.yukonga.miuix.kmp.basic.PullToRefresh
import top.yukonga.miuix.kmp.basic.ScrollBehavior
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.TabRowWithContour
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperBottomSheet
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Refresh
import top.yukonga.miuix.kmp.theme.MiuixTheme
import java.text.NumberFormat

internal fun formatCategoryLabel(raw: String): String = when (raw.lowercase()) {
    "vehicle" -> "Vehicles"
    "cars" -> "Cars"
    "bike" -> "Bikes"
    "others" -> "Others"
    "" -> ""
    else -> raw.replace('_', ' ').replace('-', ' ').replaceFirstChar { it.uppercase() }
}

internal fun formatCategoryBadge(category: String, subCategory: String): String = when {
    subCategory.equals("cars", ignoreCase = true) -> "Car"
    subCategory.equals("bike", ignoreCase = true) -> "Bike"
    subCategory.isNotBlank() -> formatCategoryLabel(subCategory)
    category.equals("vehicle", ignoreCase = true) -> "Vehicle"
    category.isNotBlank() -> formatCategoryLabel(category)
    else -> ""
}

internal class LibraryState(
    val remoteMods: List<S3GameDownloader.RemoteMod>,
    val hasListing: Boolean,
    val loading: Boolean,
    val error: String?,
    val query: String,
    val selectedCategory: String,
    val selectedSubCategory: String,
    val categories: List<String>,
    val subCategories: List<String>,
    val filteredMods: List<S3GameDownloader.RemoteMod>,
    val manifests: Map<String, S3GameDownloader.ModManifest>,
    val iconPaths: Map<String, String>,
    val onQueryChange: (String) -> Unit,
    val onSelectCategory: (String) -> Unit,
    val onSelectSubCategory: (String) -> Unit,
    val onRefresh: () -> Unit,
    val matchInstalled: (S3GameDownloader.RemoteMod) -> InstalledMod?,
    val startDownload: (S3GameDownloader.RemoteMod) -> Unit,
)

@Composable
internal fun rememberLibraryState(
    installedMods: List<InstalledMod>,
    hasStorage: Boolean,
    isImporting: Boolean,
    onGrantStorage: () -> Unit,
    onInstalled: (String) -> Unit,
): LibraryState {
    val context = LocalContext.current
    val appContext = remember(context) { context.applicationContext }
    val client = remember { S3GameDownloader() }
    val libraryCache = remember(appContext) { LibraryCache(appContext) }
    val scope = rememberCoroutineScope()
    val fetchLimiter = remember { Semaphore(4) }

    var remoteMods by remember { mutableStateOf(emptyList<S3GameDownloader.RemoteMod>()) }
    var hasListing by remember { mutableStateOf(false) }
    var loading by remember { mutableStateOf(true) }
    var error by remember { mutableStateOf<String?>(null) }

    var query by rememberSaveable { mutableStateOf("") }
    var selectedCategory by rememberSaveable { mutableStateOf("") }
    var selectedSubCategory by rememberSaveable { mutableStateOf("") }

    val manifests = remember { mutableStateMapOf<String, S3GameDownloader.ModManifest>() }
    val iconPaths = remember { mutableStateMapOf<String, String>() }

    val installedByModId = remember(installedMods) {
        installedMods.filter { it.modId.isNotBlank() }.associateBy { it.modId.lowercase() }
    }
    val installedByFolder = remember(installedMods) {
        installedMods.associateBy { it.folder.lowercase() }
    }

    fun matchInstalled(mod: S3GameDownloader.RemoteMod): InstalledMod? {
        val manifest = manifests[mod.folder]
        if (manifest != null && manifest.modId.isNotBlank()) {
            installedByModId[manifest.modId.lowercase()]?.let { return it }
        }
        return installedByFolder[mod.folder.lowercase()]
    }

    fun loadManifestAndIcon(mod: S3GameDownloader.RemoteMod) {
        val folder = mod.folder
        if (!manifests.containsKey(folder)) {
            scope.launch {
                try {
                    val fetched = fetchLimiter.withPermit {
                        withContext(Dispatchers.IO) {
                            val metaClient = S3GameDownloader()
                            val parsed = metaClient.fetchModManifest(mod)
                            libraryCache.saveManifest(mod, parsed)
                            parsed
                        }
                    }
                    manifests[folder] = fetched
                } catch (e: CancellationException) {
                    throw e
                } catch (_: Exception) {
                }
            }
        }
        val iconTarget = libraryCache.iconFile(mod)
        if (iconTarget != null && !iconPaths.containsKey(folder)) {
            scope.launch {
                try {
                    val readyPath = fetchLimiter.withPermit {
                        withContext(Dispatchers.IO) {
                            if (iconTarget.isFile && iconTarget.length() > 0L) {
                                iconTarget.absolutePath
                            } else {
                                val iconClient = S3GameDownloader()
                                if (iconClient.downloadModIcon(mod, iconTarget)) iconTarget.absolutePath else ""
                            }
                        }
                    }
                    if (readyPath.isNotEmpty()) {
                        iconPaths[folder] = readyPath
                    }
                } catch (e: CancellationException) {
                    throw e
                } catch (_: Exception) {
                }
            }
        }
    }

    DisposableEffect(Unit) {
        onDispose { client.cancel() }
    }

    LaunchedEffect(loading) {
        if (!loading) return@LaunchedEffect
        error = null
        try {
            if (remoteMods.isEmpty()) {
                val cached = withContext(Dispatchers.IO) { libraryCache.loadListing() }
                if (cached != null) {
                    remoteMods = cached
                    hasListing = true
                    val cachedMeta = withContext(Dispatchers.IO) {
                        cached.map { m ->
                            val ic = libraryCache.iconFile(m)
                            Triple(
                                m.folder,
                                libraryCache.loadManifest(m),
                                if (ic != null && ic.isFile && ic.length() > 0L) ic.absolutePath else "",
                            )
                        }
                    }
                    for ((folder, manifest, iconPath) in cachedMeta) {
                        if (manifest != null) manifests[folder] = manifest
                        if (iconPath.isNotEmpty()) iconPaths[folder] = iconPath
                    }
                }
            }
            val listed = withContext(Dispatchers.IO) { client.listRemoteMods() }
            val loadedMeta = withContext(Dispatchers.IO) {
                libraryCache.saveListing(listed)
                libraryCache.prune(listed)
                listed.map { m ->
                    val ic = libraryCache.iconFile(m)
                    Triple(
                        m.folder,
                        libraryCache.loadManifest(m),
                        if (ic != null && ic.isFile && ic.length() > 0L) ic.absolutePath else "",
                    )
                }
            }
            remoteMods = listed
            hasListing = true
            val validFolders = listed.map { it.folder }.toSet()
            manifests.keys.filter { it !in validFolders }.forEach { manifests.remove(it) }
            iconPaths.keys.filter { it !in validFolders }.forEach { iconPaths.remove(it) }
            for ((folder, manifest, iconPath) in loadedMeta) {
                if (manifest != null) manifests[folder] = manifest
                else manifests.remove(folder)
                if (iconPath.isNotEmpty()) iconPaths[folder] = iconPath
                else iconPaths.remove(folder)
            }
            for (mod in listed) {
                loadManifestAndIcon(mod)
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            error = e.message?.take(240) ?: "Check your connection and try again."
        } finally {
            loading = false
        }
    }

    val manifestMap = manifests.toMap()
    val categories = remember(remoteMods, manifestMap) {
        remoteMods
            .mapNotNull { manifestMap[it.folder]?.category?.takeIf { c -> c.isNotBlank() } }
            .distinct()
            .sortedWith(compareBy<String> { if (it == "vehicle") 0 else if (it == "others") 2 else 1 }.thenBy { it })
    }

    LaunchedEffect(categories) {
        if (selectedCategory.isNotEmpty() && selectedCategory !in categories) {
            selectedCategory = ""
            selectedSubCategory = ""
        }
    }

    val subCategories = remember(remoteMods, manifestMap, selectedCategory) {
        if (selectedCategory.isEmpty()) emptyList()
        else remoteMods
            .mapNotNull { mod ->
                val m = manifestMap[mod.folder]
                if (m?.category == selectedCategory) m.subCategory.takeIf { it.isNotBlank() } else null
            }
            .distinct()
            .sorted()
    }

    LaunchedEffect(subCategories) {
        if (selectedSubCategory.isNotEmpty() && selectedSubCategory !in subCategories) {
            selectedSubCategory = ""
        }
    }

    val filteredMods = remember(remoteMods, manifestMap, query, selectedCategory, selectedSubCategory) {
        val term = query.trim()
        remoteMods.filter { mod ->
            val m = manifestMap[mod.folder]
            val matchesCat = selectedCategory.isEmpty() || m?.category == selectedCategory
            val matchesSub = selectedSubCategory.isEmpty() || m?.subCategory == selectedSubCategory
            val matchesQuery = term.isEmpty() ||
                mod.folder.contains(term, ignoreCase = true) ||
                (m?.name?.contains(term, ignoreCase = true) == true) ||
                (m?.author?.contains(term, ignoreCase = true) == true) ||
                (m?.description?.contains(term, ignoreCase = true) == true) ||
                (m?.category?.contains(term, ignoreCase = true) == true) ||
                (m?.subCategory?.contains(term, ignoreCase = true) == true)
            matchesCat && matchesSub && matchesQuery
        }
    }

    fun startDownload(mod: S3GameDownloader.RemoteMod) {
        if (!hasStorage) {
            onGrantStorage()
            return
        }
        if (isImporting) return
        val installed = matchInstalled(mod)
        LibraryDownloadManager.start(
            context = appContext,
            mod = mod,
            manifest = manifests[mod.folder],
            existingFolder = installed?.folder,
            onInstalled = onInstalled,
        )
    }

    return LibraryState(
        remoteMods = remoteMods,
        hasListing = hasListing,
        loading = loading,
        error = error,
        query = query,
        selectedCategory = selectedCategory,
        selectedSubCategory = selectedSubCategory,
        categories = categories,
        subCategories = subCategories,
        filteredMods = filteredMods,
        manifests = manifestMap,
        iconPaths = iconPaths.toMap(),
        onQueryChange = { query = it },
        onSelectCategory = {
            selectedCategory = it
            selectedSubCategory = ""
        },
        onSelectSubCategory = { selectedSubCategory = it },
        onRefresh = { loading = true },
        matchInstalled = ::matchInstalled,
        startDownload = ::startDownload,
    )
}

@Composable
internal fun ModCatalogScreen(
    listState: androidx.compose.foundation.lazy.LazyListState,
    installedMods: List<InstalledMod>,
    modifier: Modifier,
    contentPadding: PaddingValues,
    scrollBehavior: ScrollBehavior,
    hasStorage: Boolean,
    isImporting: Boolean,
    onGrantStorage: () -> Unit,
    onInstalled: (String) -> Unit,
) {
    val lib = rememberLibraryState(installedMods, hasStorage, isImporting, onGrantStorage, onInstalled)
    var selectedFolder by remember { mutableStateOf<String?>(null) }

    PullToRefresh(
        modifier = modifier,
        isRefreshing = lib.loading,
        onRefresh = lib.onRefresh,
        contentPadding = PaddingValues(top = contentPadding.calculateTopPadding() + ModsRefreshInset),
        topAppBarScrollBehavior = scrollBehavior,
    ) {
        LazyColumn(
            state = listState,
            modifier = Modifier.fillMaxSize().nestedScroll(scrollBehavior.nestedScrollConnection),
            contentPadding = PaddingValues(
                top = contentPadding.calculateTopPadding() + ModsRefreshInset + 8.dp,
                bottom = contentPadding.calculateBottomPadding() + 84.dp,
                start = 12.dp,
                end = 12.dp,
            ),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            if (!hasStorage) {
                item(key = "storage_perm") { StoragePermissionCard(onGrantStorage) }
            }

            if (lib.remoteMods.size >= 2 || lib.query.isNotEmpty()) {
                item(key = "search") {
                    ModSearchBar(lib.query, "Search library mods", lib.onQueryChange)
                }
            }

            if (lib.categories.size >= 2) {
                item(key = "categories") {
                    val tabs = listOf("All") + lib.categories.map(::formatCategoryLabel)
                    val idx = if (lib.selectedCategory.isEmpty()) 0 else (lib.categories.indexOf(lib.selectedCategory) + 1).coerceAtLeast(0)
                    TabRowWithContour(
                        tabs = tabs,
                        selectedTabIndex = idx,
                        onTabSelected = { newIdx ->
                            lib.onSelectCategory(if (newIdx == 0) "" else lib.categories[newIdx - 1])
                        },
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }

            if (lib.subCategories.size >= 2) {
                item(key = "sub_categories") {
                    val tabs = listOf("All") + lib.subCategories.map(::formatCategoryLabel)
                    val idx = if (lib.selectedSubCategory.isEmpty()) 0 else (lib.subCategories.indexOf(lib.selectedSubCategory) + 1).coerceAtLeast(0)
                    TabRowWithContour(
                        tabs = tabs,
                        selectedTabIndex = idx,
                        onTabSelected = { newIdx ->
                            lib.onSelectSubCategory(if (newIdx == 0) "" else lib.subCategories[newIdx - 1])
                        },
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }

            item(key = "header") {
                Row(modifier = Modifier.heightIn(min = 44.dp), verticalAlignment = Alignment.CenterVertically) {
                    SmallTitle(
                        text = when {
                            lib.loading && lib.remoteMods.isEmpty() -> "Loading Library…"
                            lib.error != null && lib.remoteMods.isEmpty() && !lib.hasListing -> "Library unavailable"
                            else -> "Available mods (${lib.filteredMods.size})"
                        },
                        modifier = Modifier.weight(1f).semantics { liveRegion = LiveRegionMode.Polite },
                        insideMargin = PaddingValues(horizontal = 12.dp),
                    )
                    if (!lib.loading) {
                        IconButton(onClick = lib.onRefresh, modifier = Modifier.size(44.dp)) {
                            Icon(MiuixIcons.Useful.Refresh, "Refresh Library", tint = MiuixTheme.colorScheme.onSurface)
                        }
                    }
                }
            }

            if (lib.error != null) {
                item(key = "error") {
                    Card(modifier = Modifier.fillMaxWidth()) {
                        BasicComponent(
                            title = "Couldn’t refresh Library",
                            summary = lib.error,
                            bottomAction = {
                                TextButton("Retry", onClick = lib.onRefresh, minHeight = 44.dp)
                            },
                        )
                    }
                }
            }

            if (!lib.loading && lib.filteredMods.isEmpty() && (lib.error == null || lib.hasListing)) {
                item(key = "empty") {
                    Card(modifier = Modifier.fillMaxWidth()) {
                        BasicComponent(
                            title = if (lib.remoteMods.isEmpty()) "No mods available yet" else "No matching mods",
                            summary = if (lib.remoteMods.isEmpty()) {
                                "You can still import a ZIP from the Installed tab."
                            } else {
                                "Try a different filter or clear the search."
                            },
                        )
                    }
                }
            }

            items(lib.filteredMods, key = { it.folder }) { mod ->
                LibraryModRow(
                    remote = mod,
                    manifest = lib.manifests[mod.folder],
                    iconPath = lib.iconPaths[mod.folder].orEmpty(),
                    installedMod = lib.matchInstalled(mod),
                    downloadState = LibraryDownloadManager.states[mod.folder],
                    onOpenDetails = { selectedFolder = mod.folder },
                    onDownload = { lib.startDownload(mod) },
                    onCancel = { LibraryDownloadManager.cancel(mod.folder) },
                )
            }
        }
    }

    val detailsMod = selectedFolder?.let { folder -> lib.remoteMods.find { it.folder == folder } }
    if (detailsMod != null) {
        key(detailsMod.folder) {
            LibraryDetailsSheet(
                remote = detailsMod,
                manifest = lib.manifests[detailsMod.folder],
                iconPath = lib.iconPaths[detailsMod.folder].orEmpty(),
                installedMod = lib.matchInstalled(detailsMod),
                downloadState = LibraryDownloadManager.states[detailsMod.folder],
                hasStorage = hasStorage,
                onDownload = { lib.startDownload(detailsMod) },
                onCancel = { LibraryDownloadManager.cancel(detailsMod.folder) },
                onDismiss = { selectedFolder = null },
            )
        }
    }
}

@Composable
private fun LibraryModRow(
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
    val colors = MiuixTheme.colorScheme
    val title = manifest?.name?.ifBlank { remote.folder } ?: remote.folder
    val sizeText = Formatter.formatShortFileSize(context, remote.totalSize)
    val fileCount = if (remote.files.size == 1) "1 file" else "${remote.files.size} files"
    val hasUpdate = installedMod != null && manifest != null &&
        installedMod.version.trim() != manifest.version.trim()
    val categoryBadge = manifest?.let { formatCategoryBadge(it.category, it.subCategory) }.orEmpty()
    val subtitle = if (manifest != null) {
        "${manifest.author.ifBlank { "Unknown author" }} · v${manifest.version}"
    } else {
        "Loading info…"
    }

    Card(modifier = Modifier.fillMaxWidth()) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clickable(role = Role.Button, onClick = onOpenDetails)
                .padding(horizontal = 16.dp, vertical = 14.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                ModSquircleIcon(
                    iconPath = iconPath,
                    contentDescription = title,
                    size = 50.dp,
                    cornerRadius = 12.dp,
                )

                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = title,
                        color = colors.onSurface,
                        fontSize = 16.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Spacer(Modifier.height(2.dp))
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Text(
                            text = subtitle,
                            color = colors.onBackgroundVariant,
                            fontSize = 12.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f, fill = false),
                        )
                        if (categoryBadge.isNotEmpty()) {
                            ModBadgeTag(text = categoryBadge)
                        }
                    }
                }

                when (downloadState) {
                    is LibraryDownloadState.Downloading -> {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(
                                text = "${(downloadState.progress * 100).toInt()}%",
                                color = colors.primary,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.SemiBold,
                            )
                            IconButton(onClick = onCancel, modifier = Modifier.size(34.dp)) {
                                Icon(
                                    imageVector = ModsIcons.Close,
                                    contentDescription = "Cancel download",
                                    tint = colors.onBackgroundVariant,
                                    modifier = Modifier.size(16.dp),
                                )
                            }
                        }
                    }
                    is LibraryDownloadState.Installing -> {
                        ModBadgeTag(text = "Installing", highlighted = true)
                    }
                    is LibraryDownloadState.Failed -> {
                        TextButton(
                            text = "Retry",
                            onClick = onDownload,
                            colors = ButtonDefaults.textButtonColorsPrimary(),
                            minHeight = 36.dp,
                            insideMargin = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
                        )
                    }
                    null -> {
                        when {
                            hasUpdate -> {
                                TextButton(
                                    text = "Update",
                                    onClick = onDownload,
                                    colors = ButtonDefaults.textButtonColorsPrimary(),
                                    minHeight = 36.dp,
                                    insideMargin = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
                                )
                            }
                            installedMod != null -> {
                                ModBadgeTag(text = "Installed", highlighted = true)
                            }
                            else -> {
                                TextButton(
                                    text = "Get",
                                    onClick = onDownload,
                                    colors = ButtonDefaults.textButtonColorsPrimary(),
                                    minHeight = 36.dp,
                                    insideMargin = PaddingValues(horizontal = 16.dp, vertical = 6.dp),
                                )
                            }
                        }
                    }
                }
            }

            if (manifest != null && manifest.description.isNotBlank()) {
                Spacer(Modifier.height(8.dp))
                Text(
                    text = manifest.description,
                    color = colors.onBackgroundVariant,
                    fontSize = 14.sp,
                    lineHeight = 20.sp,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
            }

            if (downloadState is LibraryDownloadState.Downloading) {
                Spacer(Modifier.height(10.dp))
                LinearProgressIndicator(
                    progress = downloadState.progress,
                    modifier = Modifier.fillMaxWidth(),
                )
            } else if (downloadState is LibraryDownloadState.Installing) {
                Spacer(Modifier.height(10.dp))
                LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
            }

            Spacer(Modifier.height(8.dp))
            HorizontalDivider(modifier = Modifier.fillMaxWidth().alpha(0.55f))
            Spacer(Modifier.height(6.dp))

            val footerText = when {
                downloadState is LibraryDownloadState.Failed -> downloadState.message
                downloadState is LibraryDownloadState.Downloading -> {
                    val doneText = Formatter.formatShortFileSize(context, downloadState.bytesDone)
                    "$doneText / $sizeText"
                }
                hasUpdate && installedMod != null -> "Installed v${installedMod.version} · $sizeText · $fileCount"
                else -> "$sizeText · $fileCount"
            }
            Text(
                text = footerText,
                color = if (downloadState is LibraryDownloadState.Failed) DestructiveRed else colors.onBackgroundVariant,
                fontSize = 12.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

@Composable
private fun LibraryDetailsSheet(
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
    val show = remember { mutableStateOf(true) }
    var showTechnical by remember(remote.folder) { mutableStateOf(false) }

    val context = LocalContext.current
    val isDark = MiuixTheme.colorScheme.surface.luminance() < 0.5f
    val destructiveFg = if (isDark) DestructiveTextDark else DestructiveRed

    val title = manifest?.name?.ifBlank { remote.folder } ?: remote.folder
    val sizeText = Formatter.formatShortFileSize(context, remote.totalSize)
    val fileCountText = if (remote.files.size == 1) "1 file" else "${remote.files.size} files"
    val hasUpdate = installedMod != null && manifest != null &&
        installedMod.version.trim() != manifest.version.trim()
    val categoryDisplay = listOfNotNull(
        manifest?.category?.takeIf { it.isNotBlank() }?.let(::formatCategoryLabel),
        manifest?.subCategory?.takeIf { it.isNotBlank() }?.let(::formatCategoryLabel),
    ).joinToString(" / ")

    SuperBottomSheet(
        show = show,
        title = title,
        onDismissRequest = {
            show.value = false
            onDismiss()
        },
    ) {
        LazyColumn(
            modifier = Modifier.fillMaxWidth().heightIn(max = 520.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item(key = "hero") {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    insideMargin = PaddingValues(16.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        ModSquircleIcon(
                            iconPath = iconPath,
                            contentDescription = title,
                            size = 52.dp,
                            cornerRadius = 13.dp,
                        )
                        Spacer(Modifier.width(12.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = title,
                                color = MiuixTheme.colorScheme.onSurface,
                                fontSize = 17.sp,
                                fontWeight = FontWeight.SemiBold,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Spacer(Modifier.height(2.dp))
                            Text(
                                text = if (manifest != null) {
                                    "v${manifest.version} · ${manifest.author.ifBlank { "Unknown author" }}"
                                } else {
                                    remote.folder
                                },
                                color = MiuixTheme.colorScheme.onBackgroundVariant,
                                fontSize = 13.sp,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                    if (manifest != null && manifest.description.isNotBlank()) {
                        Spacer(Modifier.height(12.dp))
                        Text(
                            text = manifest.description,
                            color = MiuixTheme.colorScheme.onSurface,
                            fontSize = 14.sp,
                            lineHeight = 20.sp,
                        )
                    }
                    if (downloadState is LibraryDownloadState.Downloading) {
                        Spacer(Modifier.height(12.dp))
                        LinearProgressIndicator(
                            progress = downloadState.progress,
                            modifier = Modifier.fillMaxWidth(),
                        )
                        Spacer(Modifier.height(4.dp))
                        Text(
                            text = "${(downloadState.progress * 100).toInt()}% · ${Formatter.formatShortFileSize(context, downloadState.bytesDone)} / $sizeText",
                            color = MiuixTheme.colorScheme.onBackgroundVariant,
                            fontSize = 12.sp,
                        )
                    } else if (downloadState is LibraryDownloadState.Installing) {
                        Spacer(Modifier.height(12.dp))
                        LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                        Spacer(Modifier.height(4.dp))
                        Text(
                            text = "Installing…",
                            color = MiuixTheme.colorScheme.onBackgroundVariant,
                            fontSize = 12.sp,
                        )
                    } else if (downloadState is LibraryDownloadState.Failed) {
                        Spacer(Modifier.height(10.dp))
                        Text(
                            text = downloadState.message,
                            color = destructiveFg,
                            fontSize = 13.sp,
                        )
                    }
                }
            }

            item(key = "actions") {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    when (downloadState) {
                        is LibraryDownloadState.Downloading -> {
                            TextButton(
                                text = "Cancel Download",
                                onClick = onCancel,
                                modifier = Modifier.weight(1f),
                                minHeight = 48.dp,
                            )
                        }
                        is LibraryDownloadState.Installing -> {
                            TextButton(
                                text = "Installing…",
                                onClick = {},
                                enabled = false,
                                modifier = Modifier.weight(1f),
                                minHeight = 48.dp,
                            )
                        }
                        else -> {
                            when {
                                hasUpdate -> {
                                    TextButton(
                                        text = if (hasStorage) "Update" else "Allow Storage",
                                        onClick = onDownload,
                                        modifier = Modifier.weight(1f),
                                        colors = ButtonDefaults.textButtonColorsPrimary(),
                                        minHeight = 48.dp,
                                    )
                                    TextButton(
                                        text = "Close",
                                        onClick = {
                                            show.value = false
                                            onDismiss()
                                        },
                                        modifier = Modifier.weight(1f),
                                        minHeight = 48.dp,
                                    )
                                }
                                installedMod != null -> {
                                    TextButton(
                                        text = "Reinstall",
                                        onClick = onDownload,
                                        modifier = Modifier.weight(1f),
                                        colors = ButtonDefaults.textButtonColorsPrimary(),
                                        minHeight = 48.dp,
                                    )
                                    TextButton(
                                        text = "Close",
                                        onClick = {
                                            show.value = false
                                            onDismiss()
                                        },
                                        modifier = Modifier.weight(1f),
                                        minHeight = 48.dp,
                                    )
                                }
                                else -> {
                                    TextButton(
                                        text = if (downloadState is LibraryDownloadState.Failed) {
                                            "Retry"
                                        } else if (hasStorage) {
                                            "Get"
                                        } else {
                                            "Allow Storage"
                                        },
                                        onClick = onDownload,
                                        modifier = Modifier.weight(1f),
                                        colors = ButtonDefaults.textButtonColorsPrimary(),
                                        minHeight = 48.dp,
                                    )
                                    TextButton(
                                        text = "Close",
                                        onClick = {
                                            show.value = false
                                            onDismiss()
                                        },
                                        modifier = Modifier.weight(1f),
                                        minHeight = 48.dp,
                                    )
                                }
                            }
                        }
                    }
                }
            }

            item(key = "info") {
                Card(modifier = Modifier.fillMaxWidth()) {
                    if (categoryDisplay.isNotEmpty()) {
                        DetailInfoRow(label = "Category", value = categoryDisplay)
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    }
                    DetailInfoRow(label = "Size", value = sizeText)
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    DetailInfoRow(label = "Files", value = fileCountText)
                    if (installedMod != null) {
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        DetailInfoRow(label = "Installed", value = "v${installedMod.version}")
                    }
                    if (manifest != null) {
                        val compat = ModLibrary.checkCompatibility(manifest.sdkVer, manifest.appVer)
                        if (compat.hasRequirements) {
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            DetailInfoRow(label = "Compatibility", value = compat.summary())
                        }
                    }
                }
            }

            item(key = "tech_toggle") {
                Card(modifier = Modifier.fillMaxWidth()) {
                    SuperArrow(
                        title = "Technical Info",
                        summary = if (showTechnical) "Hide ID, file list, and manifest" else "Mod ID, files, and metadata.json",
                        onClick = { showTechnical = !showTechnical },
                    )
                }
            }

            if (showTechnical) {
                item(key = "tech_ids") {
                    Card(modifier = Modifier.fillMaxWidth()) {
                        DetailInfoRow(label = "Folder", value = remote.folder)
                        if (manifest != null && manifest.modId.isNotBlank()) {
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            DetailInfoRow(label = "Mod ID", value = manifest.modId)
                        }
                    }
                }

                item(key = "files_header") {
                    SmallTitle(
                        text = "FILES (${remote.files.size}) · $sizeText",
                        insideMargin = PaddingValues(horizontal = 12.dp),
                    )
                }

                items(remote.files, key = { it.key }) { obj ->
                    Card(modifier = Modifier.fillMaxWidth()) {
                        Row(
                            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 11.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = remote.relativePath(obj),
                                modifier = Modifier.weight(1f),
                                color = MiuixTheme.colorScheme.onSurface,
                                fontSize = 13.sp,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Spacer(Modifier.width(12.dp))
                            Text(
                                text = Formatter.formatShortFileSize(context, obj.size),
                                color = MiuixTheme.colorScheme.onBackgroundVariant,
                                fontSize = 12.sp,
                                maxLines = 1,
                            )
                        }
                    }
                }

                if (manifest != null) {
                    item(key = "meta_header") {
                        SmallTitle(
                            text = "METADATA.JSON",
                            insideMargin = PaddingValues(horizontal = 12.dp),
                        )
                    }
                    item(key = "meta_body") {
                        Card(modifier = Modifier.fillMaxWidth()) {
                            Text(
                                text = prettyMetadata(manifest.rawJson),
                                modifier = Modifier.fillMaxWidth().padding(16.dp),
                                color = MiuixTheme.colorScheme.onSurface,
                                fontSize = 12.sp,
                                lineHeight = 18.sp,
                                fontFamily = FontFamily.Monospace,
                            )
                        }
                    }
                }
            }

            item(key = "spacer") {
                Spacer(Modifier.height(8.dp))
            }
        }
    }
}

internal fun prettyMetadata(raw: String): String {
    return try {
        JSONObject(raw).toString(2)
    } catch (_: Throwable) {
        raw
    }
}
