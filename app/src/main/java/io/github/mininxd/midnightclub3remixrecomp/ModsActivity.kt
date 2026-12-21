package io.github.mininxd.midnightclub3remixrecomp

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.dp
import dev.chrisbanes.haze.HazeDefaults
import dev.chrisbanes.haze.hazeEffect
import dev.chrisbanes.haze.hazeSource
import dev.chrisbanes.haze.rememberHazeState
import kotlinx.coroutines.delay
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.FloatingActionButton
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.MiuixScrollBehavior
import top.yukonga.miuix.kmp.basic.PullToRefresh
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.TabRowWithContour
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.basic.TopAppBar
import top.yukonga.miuix.kmp.basic.rememberPullToRefreshState
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperBottomSheet
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import top.yukonga.miuix.kmp.theme.lightColorScheme

private object ModsIcons {
    val Modules: ImageVector by lazy {
        ImageVector.Builder(
            name = "Modules",
            defaultWidth = 24.dp,
            defaultHeight = 24.dp,
            viewportWidth = 24f,
            viewportHeight = 24f,
        ).apply {
            path(
                fill = null,
                stroke = SolidColor(Color.Black),
                strokeLineWidth = 1.9f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(10f, 4f); lineTo(10f, 10f); lineTo(4f, 10f); close()
                moveTo(14f, 4f); lineTo(20f, 4f); lineTo(20f, 10f); lineTo(14f, 10f); close()
                moveTo(4f, 14f); lineTo(10f, 14f); lineTo(10f, 20f); lineTo(4f, 20f); close()
                moveTo(14f, 14f); lineTo(20f, 14f); lineTo(20f, 20f); lineTo(14f, 20f); close()
            }
        }.build()
    }

    val Add: ImageVector by lazy {
        ImageVector.Builder(
            name = "Add",
            defaultWidth = 24.dp,
            defaultHeight = 24.dp,
            viewportWidth = 24f,
            viewportHeight = 24f,
        ).apply {
            path(
                fill = null,
                stroke = SolidColor(Color.Black),
                strokeLineWidth = 2.2f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(12f, 5f); lineTo(12f, 19f)
                moveTo(5f, 12f); lineTo(19f, 12f)
            }
        }.build()
    }

    val Play: ImageVector by lazy {
        ImageVector.Builder(
            name = "Play",
            defaultWidth = 24.dp,
            defaultHeight = 24.dp,
            viewportWidth = 24f,
            viewportHeight = 24f,
        ).apply {
            path(
                fill = SolidColor(Color.Black),
                stroke = null,
            ) {
                moveTo(8f, 5.5f)
                lineTo(19f, 12f)
                lineTo(8f, 18.5f)
                close()
            }
        }.build()
    }
}

// Standalone "MC3DR Mods" launcher app (same APK, separate icon & taskAffinity).
// Minimal native Miuix 0.7.2 + Haze 1.6.10 UI: blank when empty, FAB + to import, Toast notifications.
class ModsActivity : ComponentActivity() {

    private val library = mutableStateOf(ModLibrarySnapshot())
    private val hasStorage = mutableStateOf(true)
    private val pendingChanges = mutableStateOf(false)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        refresh()

        setContent {
            val colors = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme()
            MiuixTheme(colors = colors) {
                val zipPicker = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri: Uri? ->
                    if (uri == null) return@rememberLauncherForActivityResult
                    ModInstaller.importFromUri(this, uri) { ok, _ ->
                        if (ok) pendingChanges.value = true
                        refresh()
                    }
                }

                ModsMiuixScreen(
                    snapshot = library.value,
                    hasStorage = hasStorage.value,
                    pendingChanges = pendingChanges.value,
                    onGrantStorage = { openStorageSettings() },
                    onImportZip = {
                        try {
                            zipPicker.launch(
                                arrayOf(
                                    "application/zip",
                                    "application/x-zip-compressed",
                                    "application/octet-stream",
                                    "*/*",
                                ),
                            )
                        } catch (t: Throwable) {
                            Toast.makeText(this, "Could not open file picker: ${t.message}", Toast.LENGTH_LONG).show()
                        }
                    },
                    onRefresh = { refresh() },
                    onToggleMod = { folder, on ->
                        if (ModLibrary.setEnabled(library.value.modsDir, folder, on)) {
                            pendingChanges.value = true
                        }
                        refresh()
                    },
                    onDeleteMod = { mod ->
                        val ok = ModLibrary.delete(library.value.modsDir, mod.folder)
                        Toast.makeText(
                            this,
                            if (ok) "Removed \"${mod.name}\"." else "Failed to remove \"${mod.name}\".",
                            Toast.LENGTH_SHORT,
                        ).show()
                        if (ok) pendingChanges.value = true
                        refresh()
                    },
                    onLaunchGame = {
                        pendingChanges.value = false
                        startActivity(
                            Intent(this, MC3DActivity::class.java).apply {
                                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
                            },
                        )
                    },
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        refresh()
    }

    private fun checkStorage(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Environment.isExternalStorageManager()
        } else {
            checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
        }
    }

    private fun openStorageSettings() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                startActivity(
                    Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION).apply {
                        data = Uri.parse("package:$packageName")
                    },
                )
                return
            } catch (_: Throwable) {
            }
            try {
                startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
            } catch (_: Throwable) {
            }
        } else {
            requestPermissions(
                arrayOf(
                    Manifest.permission.READ_EXTERNAL_STORAGE,
                    Manifest.permission.WRITE_EXTERNAL_STORAGE,
                ),
                0x7103,
            )
        }
    }

    private fun refresh() {
        hasStorage.value = checkStorage()
        library.value = ModLibrary.scan(this)
    }
}

@Composable
private fun ModsMiuixScreen(
    snapshot: ModLibrarySnapshot,
    hasStorage: Boolean,
    pendingChanges: Boolean,
    onGrantStorage: () -> Unit,
    onImportZip: () -> Unit,
    onRefresh: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onDeleteMod: (InstalledMod) -> Unit,
    onLaunchGame: () -> Unit,
) {
    val hazeState = rememberHazeState()
    val scrollBehavior = MiuixScrollBehavior()
    val barColor = MiuixTheme.colorScheme.surface
    val hazeStyle = remember(barColor) { HazeDefaults.style(backgroundColor = barColor) }

    var filterIndex by remember { mutableIntStateOf(0) }
    var isRefreshing by remember { mutableStateOf(false) }
    val selectedMod = remember { mutableStateOf<InstalledMod?>(null) }
    val showSheet = remember { mutableStateOf(false) }
    val showDeleteDialog = remember { mutableStateOf(false) }

    LaunchedEffect(isRefreshing) {
        if (isRefreshing) {
            onRefresh()
            delay(380)
            isRefreshing = false
        }
    }

    val activeCount = snapshot.mods.count { it.enabled }
    val filteredMods = remember(snapshot.mods, filterIndex) {
        when (filterIndex) {
            1 -> snapshot.mods.filter { it.enabled }
            2 -> snapshot.mods.filter { !it.enabled }
            else -> snapshot.mods
        }
    }

    Scaffold(
        modifier = Modifier.fillMaxSize(),
        containerColor = MiuixTheme.colorScheme.surface,
        topBar = {
            TopAppBar(
                title = "Mods",
                largeTitle = "MC3DR Mods",
                color = Color.Transparent,
                scrollBehavior = scrollBehavior,
                modifier = Modifier.hazeEffect(state = hazeState, style = hazeStyle),
                actions = {
                    IconButton(onClick = onLaunchGame) {
                        Icon(
                            imageVector = ModsIcons.Play,
                            contentDescription = if (pendingChanges) "Save & Launch" else "Launch MC3D Remix",
                            tint = if (pendingChanges) MiuixTheme.colorScheme.primary else MiuixTheme.colorScheme.onSurface,
                        )
                    }
                    Spacer(modifier = Modifier.width(10.dp))
                },
            )
        },
        floatingActionButton = {
            FloatingActionButton(
                onClick = { if (hasStorage) onImportZip() else onGrantStorage() },
            ) {
                Icon(
                    imageVector = ModsIcons.Add,
                    contentDescription = "Import Mod (.zip)",
                    tint = Color.White,
                    modifier = Modifier.size(26.dp),
                )
            }
        },
    ) { contentPadding ->
        val ptrState = rememberPullToRefreshState()
        PullToRefresh(
            isRefreshing = isRefreshing,
            onRefresh = { isRefreshing = true },
            pullToRefreshState = ptrState,
            contentPadding = contentPadding,
            topAppBarScrollBehavior = scrollBehavior,
            modifier = Modifier
                .fillMaxSize()
                .hazeSource(state = hazeState),
        ) {
            LazyColumn(
                modifier = Modifier
                    .fillMaxSize()
                    .nestedScroll(scrollBehavior.nestedScrollConnection),
                contentPadding = PaddingValues(
                    top = contentPadding.calculateTopPadding() + 8.dp,
                    bottom = contentPadding.calculateBottomPadding() + 92.dp,
                    start = 12.dp,
                    end = 12.dp,
                ),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                if (!hasStorage) {
                    item(key = "storage_perm") {
                        Card(modifier = Modifier.fillMaxWidth()) {
                            SuperArrow(
                                title = "Storage Access Required",
                                summary = "Allow access to read and install mods in mc3dr/mods/",
                                onClick = onGrantStorage,
                            )
                        }
                    }
                }

                // Completely blank when no mods are installed
                if (snapshot.mods.isNotEmpty()) {
                    if (snapshot.mods.size >= 2) {
                        item(key = "filter") {
                            TabRowWithContour(
                                tabs = listOf(
                                    "All (${snapshot.mods.size})",
                                    "Active ($activeCount)",
                                    "Off (${snapshot.mods.size - activeCount})",
                                ),
                                selectedTabIndex = filterIndex,
                                onTabSelected = { filterIndex = it },
                                modifier = Modifier.fillMaxWidth(),
                            )
                        }
                    }

                    item(key = "mods_section_header") {
                        SmallTitle(
                            text = "INSTALLED (${filteredMods.size})",
                            insideMargin = PaddingValues(horizontal = 12.dp, vertical = 0.dp),
                        )
                    }

                    item(key = "mods_group_card") {
                        Card(modifier = Modifier.fillMaxWidth()) {
                            if (filteredMods.isEmpty()) {
                                BasicComponent(
                                    title = "No matching mods",
                                    summary = "Switch filter above to view other mods",
                                )
                            } else {
                                filteredMods.forEachIndexed { idx, mod ->
                                    if (idx > 0) {
                                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                    }
                                    val icon = remember(mod.iconPath) { ModLibrary.decodeIcon(mod.iconPath) }
                                    SuperSwitch(
                                        checked = mod.enabled,
                                        onCheckedChange = { onToggleMod(mod.folder, it) },
                                        title = mod.name,
                                        summary = buildString {
                                            append("v").append(mod.version).append(" · ").append(mod.author)
                                            if (mod.overrideCount > 0) {
                                                append(" · ").append(mod.overrideCount).append(" override")
                                                if (mod.overrideCount != 1) append('s')
                                            }
                                            if (mod.description.isNotBlank()) {
                                                append('\n').append(mod.description)
                                            }
                                        },
                                        leftAction = {
                                            Box(
                                                modifier = Modifier
                                                    .padding(end = 12.dp)
                                                    .size(40.dp)
                                                    .clip(RoundedCornerShape(10.dp))
                                                    .background(MiuixTheme.colorScheme.surfaceContainerHigh),
                                                contentAlignment = Alignment.Center,
                                            ) {
                                                if (icon != null) {
                                                    Image(
                                                        bitmap = icon,
                                                        contentDescription = mod.name,
                                                        contentScale = ContentScale.Crop,
                                                        modifier = Modifier.fillMaxSize(),
                                                    )
                                                } else {
                                                    Icon(
                                                        imageVector = ModsIcons.Modules,
                                                        contentDescription = null,
                                                        tint = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                                                        modifier = Modifier.size(20.dp),
                                                    )
                                                }
                                            }
                                        },
                                        onClick = {
                                            selectedMod.value = mod
                                            showSheet.value = true
                                        },
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    val mod = selectedMod.value
    SuperBottomSheet(
        show = showSheet,
        title = mod?.name ?: "Mod",
        onDismissRequest = { showSheet.value = false },
    ) {
        if (mod != null) {
            Column(modifier = Modifier.fillMaxWidth()) {
                Card(modifier = Modifier.fillMaxWidth()) {
                    BasicComponent(title = "Version & Author", summary = "v${mod.version} · ${mod.author}")
                    if (mod.description.isNotBlank()) {
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        BasicComponent(title = "Description", summary = mod.description)
                    }
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    BasicComponent(title = "Folder", summary = mod.folder)
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    BasicComponent(
                        title = "Entry Script",
                        summary = if (mod.hasScript) mod.entry else "None (assets only)",
                    )
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    BasicComponent(
                        title = "Load Order & Overrides",
                        summary = "Order ${mod.loadOrder} · ${mod.overrideCount} override file(s)",
                    )
                }
                Spacer(modifier = Modifier.height(16.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    TextButton(
                        text = "Remove",
                        onClick = {
                            showSheet.value = false
                            showDeleteDialog.value = true
                        },
                        modifier = Modifier.weight(1f),
                    )
                    TextButton(
                        text = "Done",
                        onClick = { showSheet.value = false },
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColorsPrimary(),
                    )
                }
                Spacer(modifier = Modifier.height(12.dp))
            }
        }
    }

    SuperDialog(
        show = showDeleteDialog,
        title = "Remove Mod?",
        summary = if (mod != null) "Delete \"${mod.name}\" from mc3dr/mods/?" else "",
        onDismissRequest = { showDeleteDialog.value = false },
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            TextButton(
                text = "Cancel",
                onClick = { showDeleteDialog.value = false },
                modifier = Modifier.weight(1f),
            )
            TextButton(
                text = "Remove",
                onClick = {
                    showDeleteDialog.value = false
                    selectedMod.value?.let(onDeleteMod)
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.textButtonColorsPrimary(),
            )
        }
    }
}
