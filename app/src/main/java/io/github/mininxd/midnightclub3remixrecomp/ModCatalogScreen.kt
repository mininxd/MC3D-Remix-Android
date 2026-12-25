package io.github.mininxd.midnightclub3remixrecomp

import android.text.format.Formatter
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.LinearProgressIndicator
import top.yukonga.miuix.kmp.basic.PullToRefresh
import top.yukonga.miuix.kmp.basic.ScrollBehavior
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Refresh
import top.yukonga.miuix.kmp.theme.MiuixTheme
import java.io.File

@Composable
internal fun ModCatalogScreen(
    modifier: Modifier,
    contentPadding: PaddingValues,
    scrollBehavior: ScrollBehavior,
    hasStorage: Boolean,
    isImporting: Boolean,
    onGrantStorage: () -> Unit,
    onInstalled: (String) -> Unit,
) {
    val context = LocalContext.current
    val client = remember { S3GameDownloader() }
    var packages by remember { mutableStateOf(emptyList<S3GameDownloader.RemoteObject>()) }
    var loading by remember { mutableStateOf(true) }
    var error by remember { mutableStateOf<String?>(null) }
    var selected by remember { mutableStateOf<S3GameDownloader.RemoteObject?>(null) }
    DisposableEffect(client) { onDispose { client.cancel() } }
    LaunchedEffect(loading) {
        if (!loading) return@LaunchedEffect
        error = null
        try {
            packages = withContext(Dispatchers.IO) { client.listModPackages() }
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
                            error != null && packages.isEmpty() -> "Library unavailable"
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
            } else if (!loading && packages.isEmpty()) {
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
                val filename = remote.key.substringAfterLast('/')
                val folder = remote.key.substringBeforeLast('/', "")
                val size = Formatter.formatShortFileSize(context, remote.size)
                val stacked = LocalConfiguration.current.screenWidthDp / LocalDensity.current.fontScale < 300
                val download: @Composable () -> Unit = {
                    TextButton(
                        text = "Download",
                        onClick = { selected = remote },
                        enabled = hasStorage && !isImporting && !loading,
                        modifier = Modifier.semantics { contentDescription = "Download ${remote.key}" },
                        minHeight = 48.dp,
                    )
                }
                Card(modifier = Modifier.fillMaxWidth()) {
                    BasicComponent(
                        title = filename.dropLast(4),
                        summary = if (folder.isEmpty()) "ZIP · $size" else "$folder · ZIP · $size",
                        rightActions = if (stacked) null else ({ download() }),
                        bottomAction = if (stacked) download else null,
                    )
                }
            }
        }
    }

    selected?.let { remote ->
        key(remote) {
            DownloadModDialog(remote, hasStorage, onDismiss = { selected = null }, onInstalled = onInstalled)
        }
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
