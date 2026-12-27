package io.github.mininxd.midnightclub3remixrecomp

import android.content.Context
import android.text.format.Formatter
import androidx.compose.foundation.background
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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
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
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperBottomSheet
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Refresh
import top.yukonga.miuix.kmp.theme.MiuixTheme
import java.io.File

private sealed interface LibraryPreviewState {
    data object Loading : LibraryPreviewState
    data class Ready(val preview: ModInstaller.Preview) : LibraryPreviewState
    data class Failed(val message: String) : LibraryPreviewState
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
    val context = LocalContext.current
    val appContext = remember(context) { context.applicationContext }
    val client = remember { S3GameDownloader() }
    val libraryCache = remember(appContext) { LibraryCache(appContext) }
    val scope = rememberCoroutineScope()
    var packages by remember { mutableStateOf(emptyList<S3GameDownloader.RemoteObject>()) }
    var hasListing by remember { mutableStateOf(false) }
    var loading by remember { mutableStateOf(true) }
    var error by remember { mutableStateOf<String?>(null) }
    var selected by remember { mutableStateOf<S3GameDownloader.RemoteObject?>(null) }
    var selectedDetailsKey by remember { mutableStateOf<String?>(null) }
    val previews = remember { mutableStateMapOf<String, LibraryPreviewState>() }
    val previewJobs = remember { mutableMapOf<String, Job>() }
    val previewClients = remember { mutableMapOf<String, S3GameDownloader>() }
    val previewTokens = remember { mutableMapOf<String, Any>() }
    val previewSignatures = remember { mutableMapOf<String, String>() }
    val installedByFolder = remember(installedMods) {
        installedMods.associateBy { it.folder.lowercase() }
    }

    fun cancelPreview(key: String) {
        previewClients.remove(key)?.cancel()
        previewJobs.remove(key)?.cancel()
        previewTokens.remove(key)
    }

    fun cancelAllPreviews(clearStates: Boolean) {
        previewClients.values.forEach { it.cancel() }
        previewJobs.values.forEach { it.cancel() }
        previewClients.clear()
        previewJobs.clear()
        previewTokens.clear()
        if (clearStates) {
            previews.clear()
        } else {
            previews.filterValues { it is LibraryPreviewState.Loading }.keys.forEach { previews.remove(it) }
        }
    }

    fun requestPreview(remote: S3GameDownloader.RemoteObject, automatic: Boolean) {
        val key = remote.key
        val current = previews[key]
        if (current is LibraryPreviewState.Ready) return
        if (current is LibraryPreviewState.Loading) return
        if (automatic && current is LibraryPreviewState.Failed) return
        cancelPreview(key)
        previews[key] = LibraryPreviewState.Loading
        val token = Any()
        previewTokens[key] = token
        previewSignatures[key] = libraryCache.identity(remote)
        val previewClient = S3GameDownloader()
        previewClients[key] = previewClient
        val job = scope.launch(start = CoroutineStart.LAZY) {
            try {
                val preview = withContext(Dispatchers.IO) {
                    previewClient.previewModPackage(remote, appContext.cacheDir, automatic, null)
                }
                if (previewTokens[key] === token) {
                    previews[key] = LibraryPreviewState.Ready(preview)
                    withContext(Dispatchers.IO) { libraryCache.savePreview(remote, preview) }
                }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                if (previewTokens[key] === token) {
                    ensureActive()
                    previews[key] = LibraryPreviewState.Failed(
                        e.message?.take(300)?.ifBlank { null } ?: "Could not read this ZIP preview.",
                    )
                }
            } finally {
                previewClient.cancel()
                if (previewTokens[key] === token) {
                    previewTokens.remove(key)
                    previewClients.remove(key)
                    previewJobs.remove(key)
                }
            }
        }
        previewJobs[key] = job
        job.start()
    }

    DisposableEffect(Unit) {
        onDispose {
            client.cancel()
            cancelAllPreviews(clearStates = false)
        }
    }
    LaunchedEffect(loading) {
        if (!loading) return@LaunchedEffect
        error = null
        cancelAllPreviews(clearStates = false)
        try {
            if (packages.isEmpty()) {
                val cached = withContext(Dispatchers.IO) { libraryCache.loadListing() }
                if (cached != null) {
                    packages = cached
                    hasListing = true
                    val cachedPreviews = withContext(Dispatchers.IO) {
                        cached.map { remote -> remote to libraryCache.loadPreview(remote) }
                    }
                    for ((remote, preview) in cachedPreviews) {
                        previewSignatures[remote.key] = libraryCache.identity(remote)
                        if (preview != null) previews[remote.key] = LibraryPreviewState.Ready(preview)
                    }
                }
            }
            val listed = withContext(Dispatchers.IO) { client.listModPackages() }
            val cachedPreviews = withContext(Dispatchers.IO) {
                listed.map { remote -> remote to libraryCache.loadPreview(remote) }
            }
            packages = listed
            hasListing = true
            val listedKeys = listed.map { it.key }.toSet()
            previews.keys.filter { it !in listedKeys }.forEach { previews.remove(it) }
            previewSignatures.keys.filter { it !in listedKeys }.forEach { previewSignatures.remove(it) }
            withContext(Dispatchers.IO) {
                libraryCache.saveListing(listed)
                libraryCache.prunePreviews(listed)
            }
            for ((remote, cachedPreview) in cachedPreviews) {
                val identity = libraryCache.identity(remote)
                val identityChanged = previewSignatures[remote.key] != identity
                if (identityChanged) {
                    cancelPreview(remote.key)
                    previews.remove(remote.key)
                }
                previewSignatures[remote.key] = identity
                if (cachedPreview != null) {
                    previews[remote.key] = LibraryPreviewState.Ready(cachedPreview)
                } else if (identityChanged) {
                    previews.remove(remote.key)
                }
                if (cachedPreview == null && remote.size <= ModInstaller.MAX_AUTO_PREVIEW_BYTES) {
                    requestPreview(remote, automatic = true)
                }
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            error = e.message?.take(300) ?: "Check your connection and try again."
        } finally {
            loading = false
        }
    }

    PullToRefresh(
        modifier = modifier,
        isRefreshing = loading,
        onRefresh = { loading = true },
        contentPadding = PaddingValues(top = contentPadding.calculateTopPadding() + ModsRefreshInset),
        topAppBarScrollBehavior = scrollBehavior,
    ) {
        LazyColumn(
            state = listState,
            modifier = Modifier.fillMaxSize().nestedScroll(scrollBehavior.nestedScrollConnection),
            contentPadding = PaddingValues(
                top = contentPadding.calculateTopPadding() + ModsRefreshInset + 8.dp,
                bottom = contentPadding.calculateBottomPadding() + 16.dp,
                start = 12.dp, end = 12.dp,
            ),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            if (!hasStorage) item { StoragePermissionCard(onGrantStorage) }
            item {
                Row(modifier = Modifier.heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) {
                    SmallTitle(
                        text = when {
                            loading -> "Loading Library…"
                            error != null && packages.isEmpty() && !hasListing -> "Library unavailable"
                            else -> "Available mods (${packages.size})"
                        },
                        modifier = Modifier.weight(1f).semantics { liveRegion = LiveRegionMode.Polite },
                        insideMargin = PaddingValues(horizontal = 12.dp),
                    )
                    if (!loading && error == null) {
                        IconButton(onClick = { loading = true }, modifier = Modifier.size(48.dp)) {
                            Icon(MiuixIcons.Useful.Refresh, "Refresh Library", tint = MiuixTheme.colorScheme.onSurface)
                        }
                    }
                }
            }
            if (error != null) {
                item {
                    Card(modifier = Modifier.fillMaxWidth()) {
                        BasicComponent(
                            title = "Couldn’t refresh Library",
                            summary = error,
                            bottomAction = {
                                TextButton("Retry", onClick = { loading = true }, minHeight = 48.dp)
                            },
                        )
                    }
                }
            }
            if (!loading && packages.isEmpty() && (error == null || hasListing)) {
                item {
                    Card(modifier = Modifier.fillMaxWidth()) {
                        BasicComponent(
                            title = "No mods available yet",
                            summary = "You can still import a ZIP from the Installed tab.",
                        )
                    }
                }
            }
            items(packages, key = { it.key }) { remote ->
                val preview = (previews[remote.key] as? LibraryPreviewState.Ready)?.preview
                val installedMatch = preview?.let { installedByFolder[it.folder.lowercase()] }
                LibraryModRow(
                    remote = remote,
                    state = previews[remote.key],
                    installedMod = installedMatch,
                    hasStorage = hasStorage,
                    isImporting = isImporting,
                    actionsEnabled = !loading,
                    onOpenDetails = { selectedDetailsKey = remote.key },
                    onDownload = { selected = remote },
                )
            }
        }
    }

    val detailsRemote = selectedDetailsKey?.let { key -> packages.find { it.key == key } }
    if (detailsRemote != null) {
        key(detailsRemote.key) {
            LibraryDetailsSheet(
                remote = detailsRemote,
                state = previews[detailsRemote.key],
                hasStorage = hasStorage,
                isImporting = isImporting,
                onRequestPreview = { requestPreview(detailsRemote, automatic = false) },
                onDownload = {
                    selectedDetailsKey = null
                    selected = detailsRemote
                },
                onDismiss = { selectedDetailsKey = null },
            )
        }
    }

    selected?.let { remote ->
        key(remote) {
            DownloadModDialog(remote, hasStorage, onDismiss = { selected = null }, onInstalled = onInstalled)
        }
    }
}

@Composable
private fun LibraryModRow(
    remote: S3GameDownloader.RemoteObject,
    state: LibraryPreviewState?,
    installedMod: InstalledMod?,
    hasStorage: Boolean,
    isImporting: Boolean,
    actionsEnabled: Boolean,
    onOpenDetails: () -> Unit,
    onDownload: () -> Unit,
) {
    val context = LocalContext.current
    val colors = MiuixTheme.colorScheme
    val preview = (state as? LibraryPreviewState.Ready)?.preview
    val filename = remote.key.substringAfterLast('/')
    val fallbackTitle = filename.dropLast(4)
    val title = preview?.name?.ifBlank { fallbackTitle } ?: fallbackTitle
    val downloadSize = Formatter.formatShortFileSize(context, remote.size)
    val hasUpdate = installedMod != null && preview != null &&
        installedMod.version.trim() != preview.version.trim()
    val subtitle = when {
        preview != null -> {
            val author = preview.author.ifBlank { "Unknown author" }
            "$author · v${preview.version}"
        }
        state is LibraryPreviewState.Loading -> "Reading preview…"
        state is LibraryPreviewState.Failed -> "Preview unavailable"
        else -> "ZIP archive · Open Details to inspect"
    }
    val footerMeta = when {
        hasUpdate && installedMod != null -> "Installed v${installedMod.version} · ZIP $downloadSize"
        preview != null -> {
            val files = if (preview.files.size == 1) "1 file" else "${preview.files.size} files"
            "ZIP $downloadSize · $files"
        }
        else -> "ZIP $downloadSize"
    }
    val actionLabel = when {
        hasUpdate -> "Update"
        installedMod != null -> "Reinstall"
        else -> "Download"
    }

    Card(modifier = Modifier.fillMaxWidth(), onClick = onOpenDetails) {
        Column(modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 14.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Box(
                    modifier = Modifier
                        .size(44.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(colors.surfaceContainerHigh),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = ModsIcons.Archive,
                        contentDescription = null,
                        tint = colors.primary,
                        modifier = Modifier.size(22.dp),
                    )
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = title,
                        color = colors.onSurface,
                        fontSize = 17.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = subtitle,
                        color = colors.onBackgroundVariant,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Medium,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                when {
                    hasUpdate -> ModBadgeTag(text = "Update", highlighted = true)
                    installedMod != null -> ModBadgeTag(text = "Installed", highlighted = true)
                    preview != null -> ModBadgeTag(text = "v${preview.version}")
                }
            }

            if (preview != null && preview.description.isNotBlank()) {
                Spacer(Modifier.height(8.dp))
                Text(
                    text = preview.description,
                    color = colors.onBackgroundVariant,
                    fontSize = 14.sp,
                    lineHeight = 20.sp,
                    maxLines = 4,
                    overflow = TextOverflow.Ellipsis,
                )
            } else if (state is LibraryPreviewState.Loading) {
                Spacer(Modifier.height(10.dp))
                LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
            } else if (state is LibraryPreviewState.Failed) {
                Spacer(Modifier.height(8.dp))
                Text(
                    text = "Tap Details to inspect or retry.",
                    color = colors.onBackgroundVariant,
                    fontSize = 13.sp,
                )
            }

            Spacer(Modifier.height(8.dp))
            HorizontalDivider(modifier = Modifier.fillMaxWidth().alpha(0.55f))
            Spacer(Modifier.height(6.dp))

            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Text(
                    text = footerMeta,
                    color = colors.onBackgroundVariant,
                    fontSize = 12.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                TextButton(
                    text = "Details",
                    onClick = onOpenDetails,
                    enabled = actionsEnabled,
                    minHeight = 40.dp,
                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
                    modifier = Modifier.semantics { contentDescription = "Details for ${remote.key}" },
                )
                TextButton(
                    text = actionLabel,
                    onClick = onDownload,
                    enabled = actionsEnabled && hasStorage && !isImporting,
                    minHeight = 40.dp,
                    colors = ButtonDefaults.textButtonColorsPrimary(),
                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
                    modifier = Modifier.semantics { contentDescription = "$actionLabel ${remote.key}" },
                )
            }
        }
    }
}

@Composable
private fun LibraryDetailsSheet(
    remote: S3GameDownloader.RemoteObject,
    state: LibraryPreviewState?,
    hasStorage: Boolean,
    isImporting: Boolean,
    onRequestPreview: () -> Unit,
    onDownload: () -> Unit,
    onDismiss: () -> Unit,
) {
    val show = remember { mutableStateOf(true) }
    var manualAttempted by remember(remote.key) { mutableStateOf(false) }
    var showRaw by remember(remote.key) { mutableStateOf(false) }
    val context = LocalContext.current
    val filename = remote.key.substringAfterLast('/')
    val preview = (state as? LibraryPreviewState.Ready)?.preview
    val downloadSize = Formatter.formatShortFileSize(context, remote.size)
    val unpackedSize = preview?.let { Formatter.formatShortFileSize(context, it.unpackedBytes) } ?: ""

    LaunchedEffect(remote.key, state) {
        if (state is LibraryPreviewState.Ready || state is LibraryPreviewState.Loading) return@LaunchedEffect
        if (!manualAttempted) {
            manualAttempted = true
            onRequestPreview()
        }
    }

    SuperBottomSheet(
        show = show,
        title = preview?.name?.ifBlank { filename.dropLast(4) } ?: filename.dropLast(4),
        onDismissRequest = {
            show.value = false
            onDismiss()
        },
    ) {
        Column(
            modifier = Modifier.fillMaxWidth(),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            when {
                preview != null -> {
                    LazyColumn(
                        modifier = Modifier.fillMaxWidth().heightIn(max = 340.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        item(key = "summary") { LibraryPreviewSummary(preview) }
                        item(key = "info") {
                            Card(modifier = Modifier.fillMaxWidth()) {
                                DetailInfoRow(label = "Folder", value = preview.folder)
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                DetailInfoRow(label = "Package", value = filename)
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                DetailInfoRow(label = "Download", value = downloadSize)
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                DetailInfoRow(label = "Unpacked", value = unpackedSize)
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                DetailInfoRow(
                                    label = "Files",
                                    value = if (preview.files.size == 1) "1 file" else "${preview.files.size} files",
                                )
                            }
                        }
                        item(key = "metadata_header") {
                            Row(
                                modifier = Modifier.fillMaxWidth().padding(horizontal = 4.dp),
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                SmallTitle(
                                    text = "METADATA.JSON",
                                    modifier = Modifier.weight(1f),
                                    insideMargin = PaddingValues(horizontal = 8.dp),
                                )
                                TextButton(
                                    text = if (showRaw) "Formatted" else "Raw",
                                    onClick = { showRaw = !showRaw },
                                    minHeight = 40.dp,
                                    insideMargin = PaddingValues(horizontal = 10.dp, vertical = 4.dp),
                                )
                            }
                        }
                        item(key = "metadata") {
                            Card(modifier = Modifier.fillMaxWidth()) {
                                Text(
                                    text = if (showRaw) preview.manifest else prettyMetadata(preview.manifest),
                                    modifier = Modifier.fillMaxWidth().padding(16.dp),
                                    color = MiuixTheme.colorScheme.onSurface,
                                    fontSize = 12.sp,
                                    lineHeight = 18.sp,
                                    fontFamily = FontFamily.Monospace,
                                )
                            }
                        }
                        item(key = "files_header") {
                            SmallTitle(
                                text = "FILES (${preview.files.size}) · $unpackedSize",
                                insideMargin = PaddingValues(horizontal = 12.dp),
                            )
                        }
                        if (preview.files.isEmpty()) {
                            item(key = "no_files") {
                                Card(modifier = Modifier.fillMaxWidth()) {
                                    BasicComponent(
                                        title = "No files in archive",
                                        summary = "Only metadata.json was found.",
                                    )
                                }
                            }
                        } else {
                            items(preview.files, key = { it.path }) { file ->
                                ArchiveFileRow(file, context)
                            }
                        }
                    }
                }
                state is LibraryPreviewState.Failed && manualAttempted -> {
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        insideMargin = PaddingValues(16.dp),
                    ) {
                        Text(
                            text = "Couldn’t inspect this ZIP",
                            color = MiuixTheme.colorScheme.onSurface,
                            fontSize = 17.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Spacer(Modifier.height(4.dp))
                        Text(
                            text = state.message,
                            color = MiuixTheme.colorScheme.onSurfaceSecondary,
                            fontSize = 14.sp,
                            lineHeight = 20.sp,
                        )
                        Spacer(Modifier.height(12.dp))
                        TextButton(
                            text = "Try Again",
                            onClick = {
                                manualAttempted = true
                                onRequestPreview()
                            },
                            modifier = Modifier.fillMaxWidth(),
                            colors = ButtonDefaults.textButtonColorsPrimary(),
                            minHeight = 48.dp,
                        )
                    }
                }
                else -> {
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        insideMargin = PaddingValues(16.dp),
                    ) {
                        Text(
                            text = "Loading preview…",
                            color = MiuixTheme.colorScheme.onSurface,
                            fontSize = 17.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Spacer(Modifier.height(6.dp))
                        Text(
                            text = "Reading $filename ($downloadSize). Nothing is added to mods/ until you choose Install in the download review.",
                            color = MiuixTheme.colorScheme.onSurfaceSecondary,
                            fontSize = 14.sp,
                            lineHeight = 20.sp,
                        )
                        Spacer(Modifier.height(14.dp))
                        LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                    }
                }
            }
            if (preview != null) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    TextButton(
                        text = "Download",
                        onClick = onDownload,
                        enabled = hasStorage && !isImporting,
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
            } else {
                TextButton(
                    text = "Close",
                    onClick = {
                        show.value = false
                        onDismiss()
                    },
                    modifier = Modifier.fillMaxWidth(),
                    minHeight = 48.dp,
                )
            }
            Spacer(Modifier.height(4.dp))
        }
    }
}

@Composable
private fun LibraryPreviewSummary(preview: ModInstaller.Preview) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        insideMargin = PaddingValues(16.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(
                modifier = Modifier
                    .size(44.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(MiuixTheme.colorScheme.surfaceContainerHigh),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = ModsIcons.Archive,
                    contentDescription = null,
                    tint = MiuixTheme.colorScheme.primary,
                    modifier = Modifier.size(22.dp),
                )
            }
            Spacer(Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = preview.name,
                    color = MiuixTheme.colorScheme.onSurface,
                    fontSize = 17.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = "v${preview.version} · ${preview.author.ifBlank { "Unknown author" }}",
                    color = MiuixTheme.colorScheme.onBackgroundVariant,
                    fontSize = 13.sp,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        if (preview.description.isNotBlank()) {
            Spacer(Modifier.height(12.dp))
            Text(
                text = preview.description,
                color = MiuixTheme.colorScheme.onSurface,
                fontSize = 14.sp,
                lineHeight = 20.sp,
            )
        }
    }
}

@Composable
private fun ArchiveFileRow(file: ModInstaller.ArchiveFile, context: Context) {
    Card(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 11.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = file.path,
                modifier = Modifier.weight(1f),
                color = MiuixTheme.colorScheme.onSurface,
                fontSize = 14.sp,
                lineHeight = 19.sp,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
            Spacer(Modifier.width(12.dp))
            Text(
                text = Formatter.formatShortFileSize(context, file.size),
                color = MiuixTheme.colorScheme.onBackgroundVariant,
                fontSize = 12.sp,
                maxLines = 1,
            )
        }
    }
}

private fun prettyMetadata(raw: String): String {
    return try {
        JSONObject(raw).toString(2)
    } catch (_: Throwable) {
        raw
    }
}

@Composable
private fun DownloadModDialog(
    remote: S3GameDownloader.RemoteObject,
    hasStorage: Boolean,
    onDismiss: () -> Unit,
    onInstalled: (String) -> Unit,
) {
    val context = LocalContext.current.applicationContext
    val client = remember { S3GameDownloader() }
    val approved = remember { CompletableDeferred<Unit>() }
    var percent by remember { mutableIntStateOf(0) }
    var review by remember { mutableStateOf<ModInstaller.PreparedMod?>(null) }
    var installing by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf<String?>(null) }
    DisposableEffect(client) { onDispose { client.cancel() } }
    LaunchedEffect(remote) {
        try {
            val message = withContext(Dispatchers.IO) {
                val zip = File.createTempFile("library-", ".zip", context.cacheDir)
                val prepared = try {
                    client.downloadModPackage(remote, zip) { bytes ->
                        percent = (bytes * 100 / remote.size).toInt()
                    }
                    ensureActive()
                    zip.inputStream().use { stream ->
                        ModInstaller.prepare(ModLibrary.resolveModsDir(context), stream, remote.key.substringAfterLast('/'))
                    }
                } finally {
                    zip.delete()
                }
                // Keep the exact files the player reviewed and discard them on cancellation.
                prepared.use { mod ->
                    withContext(Dispatchers.Main) { review = mod }
                    approved.await()
                    mod.install()
                    mod.successMessage()
                }
            }
            onInstalled(message)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            error = e.message?.take(300) ?: "Check your connection and available storage."
            installing = false
        }
    }

    Dialog(onDismissRequest = { if (!installing) onDismiss() }) {
        Card(modifier = Modifier.fillMaxWidth().onPreviewKeyEvent {
            if (it.key == Key.Escape && it.type == KeyEventType.KeyUp && !installing) {
                onDismiss()
                true
            } else false
        }) {
            Column(
                modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                val mod = review
                Text(
                    text = when {
                        error != null -> "Couldn’t install mod"
                        installing -> "Installing mod…"
                        mod != null -> if (mod.replacing) "Replace mod?" else "Install mod?"
                        percent == 100 -> "Checking ZIP…"
                        else -> "Downloading $percent%"
                    },
                    color = MiuixTheme.colorScheme.onSurface,
                    fontSize = 19.sp,
                    fontWeight = FontWeight.SemiBold,
                )
                when {
                    error != null -> Text(error.orEmpty(), color = MiuixTheme.colorScheme.onSurface)
                    mod == null -> {
                        Text(remote.key, color = MiuixTheme.colorScheme.onSurface)
                        LinearProgressIndicator(progress = percent / 100f, modifier = Modifier.fillMaxWidth())
                    }
                    else -> {
                        val author = if (mod.author.isBlank()) "" else " · ${mod.author}"
                        Text("${mod.name} v${mod.version}$author", color = MiuixTheme.colorScheme.onSurface)
                        if (mod.description.isNotBlank()) {
                            Text(mod.description, color = MiuixTheme.colorScheme.onSurfaceSecondary)
                        }
                        Text(
                            text = when {
                                !hasStorage -> "Allow storage access before installing."
                                mod.replacing -> "Replace the files in mods/${mod.folder}/? Your save.dat and on/off setting will stay the same."
                                else -> "Installs in mods/${mod.folder}/. Only install mods you trust."
                            },
                            color = MiuixTheme.colorScheme.onSurfaceSecondary,
                        )
                        if (!installing && hasStorage) {
                            TextButton(
                                text = if (mod.replacing) "Replace" else "Install",
                                onClick = {
                                    installing = true
                                    approved.complete(Unit)
                                },
                                modifier = Modifier.fillMaxWidth(),
                                colors = ButtonDefaults.textButtonColorsPrimary(),
                                minHeight = 48.dp,
                            )
                        }
                    }
                }
                if (!installing) {
                    TextButton(
                        text = if (error != null) "Close" else "Cancel",
                        onClick = onDismiss,
                        modifier = Modifier.fillMaxWidth(),
                        minHeight = 48.dp,
                    )
                }
            }
        }
    }
}
