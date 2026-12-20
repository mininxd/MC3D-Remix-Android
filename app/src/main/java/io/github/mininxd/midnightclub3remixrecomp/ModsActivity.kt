package io.github.mininxd.midnightclub3remixrecomp

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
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
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.chrisbanes.haze.HazeDefaults
import dev.chrisbanes.haze.hazeEffect
import dev.chrisbanes.haze.hazeSource
import dev.chrisbanes.haze.rememberHazeState
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.FloatingActionButton
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.MiuixScrollBehavior
import top.yukonga.miuix.kmp.basic.NavigationBar
import top.yukonga.miuix.kmp.basic.NavigationItem
import top.yukonga.miuix.kmp.basic.PullToRefresh
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.TabRowWithContour
import top.yukonga.miuix.kmp.basic.Text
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

// Pure vector icons styled to match HyperOS / Miuix line weight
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

    val Settings: ImageVector by lazy {
        ImageVector.Builder(
            name = "Settings",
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
                moveTo(12f, 8.5f)
                curveTo(10.07f, 8.5f, 8.5f, 10.07f, 8.5f, 12f)
                curveTo(8.5f, 13.93f, 10.07f, 15.5f, 12f, 15.5f)
                curveTo(13.93f, 15.5f, 15.5f, 13.93f, 15.5f, 12f)
                curveTo(15.5f, 10.07f, 13.93f, 8.5f, 12f, 8.5f)
                close()
                moveTo(12f, 3f); lineTo(12f, 5.2f)
                moveTo(12f, 18.8f); lineTo(12f, 21f)
                moveTo(3f, 12f); lineTo(5.2f, 12f)
                moveTo(18.8f, 12f); lineTo(21f, 12f)
                moveTo(5.6f, 5.6f); lineTo(7.2f, 7.2f)
                moveTo(16.8f, 16.8f); lineTo(18.4f, 18.4f)
                moveTo(18.4f, 5.6f); lineTo(16.8f, 7.2f)
                moveTo(7.2f, 16.8f); lineTo(5.6f, 18.4f)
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

    val Refresh: ImageVector by lazy {
        ImageVector.Builder(
            name = "Refresh",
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
                moveTo(20f, 11f)
                arcTo(8f, 8f, 0f, false, false, 6.3f, 6.3f)
                lineTo(4f, 8.6f)
                moveTo(4f, 4f); lineTo(4f, 8.6f); lineTo(8.6f, 8.6f)
                moveTo(4f, 13f)
                arcTo(8f, 8f, 0f, false, false, 17.7f, 17.7f)
                lineTo(20f, 15.4f)
                moveTo(20f, 20f); lineTo(20f, 15.4f); lineTo(15.4f, 15.4f)
            }
        }.build()
    }
}

// Standalone "MC3DR Mods" launcher app (same APK, separate icon & taskAffinity).
// Built strictly with native Miuix 0.7.2 + Haze glass blur (LSPosed Manager style — zero gradients).
class ModsActivity : ComponentActivity() {

    private val library = mutableStateOf(ModLibrarySnapshot())
    private val hasStorage = mutableStateOf(true)
    private val importing = mutableStateOf(false)
    private val pendingChanges = mutableStateOf(false)
    private val statusNotice = mutableStateOf("")
    private val statusOk = mutableStateOf(true)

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
                    if (uri == null) {
                        importing.value = false
                        return@rememberLauncherForActivityResult
                    }
                    importing.value = true
                    statusNotice.value = ""
                    ModInstaller.importFromUri(this, uri) { ok, message ->
                        importing.value = false
                        statusOk.value = ok
                        statusNotice.value = message
                        if (ok) pendingChanges.value = true
                        refresh()
                    }
                }

                ModsMiuixApp(
                    snapshot = library.value,
                    hasStorage = hasStorage.value,
                    importing = importing.value,
                    pendingChanges = pendingChanges.value,
                    notice = statusNotice.value,
                    noticeOk = statusOk.value,
                    onClearNotice = { statusNotice.value = "" },
                    onGrantStorage = { openStorageSettings() },
                    onImportZip = {
                        importing.value = true
                        statusNotice.value = ""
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
                            importing.value = false
                            statusOk.value = false
                            statusNotice.value = "Could not open file picker: ${t.message}"
                        }
                    },
                    onRefresh = { refresh() },
                    onToggleMod = { folder, on ->
                        if (ModLibrary.setEnabled(library.value.modsDir, folder, on)) {
                            pendingChanges.value = true
                        }
                        refresh()
                    },
                    onSetAll = { on ->
                        if (ModLibrary.setAllEnabled(library.value, on)) {
                            pendingChanges.value = true
                            statusOk.value = true
                            statusNotice.value = if (on) "Enabled all mods." else "Disabled all mods."
                        }
                        refresh()
                    },
                    onDeleteMod = { mod ->
                        val ok = ModLibrary.delete(library.value.modsDir, mod.folder)
                        statusOk.value = ok
                        statusNotice.value = if (ok) "Removed \"${mod.name}\"." else "Failed to remove \"${mod.name}\"."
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
private fun ModsMiuixApp(
    snapshot: ModLibrarySnapshot,
    hasStorage: Boolean,
    importing: Boolean,
    pendingChanges: Boolean,
    notice: String,
    noticeOk: Boolean,
    onClearNotice: () -> Unit,
    onGrantStorage: () -> Unit,
    onImportZip: () -> Unit,
    onRefresh: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onSetAll: (Boolean) -> Unit,
    onDeleteMod: (InstalledMod) -> Unit,
    onLaunchGame: () -> Unit,
) {
    val navItems = remember {
        listOf(
            NavigationItem("Mods", ModsIcons.Modules),
            NavigationItem("Settings", ModsIcons.Settings),
        )
    }
    val pagerState = rememberPagerState(initialPage = 0, pageCount = { navItems.size })
    val scope = rememberCoroutineScope()
    val hazeState = rememberHazeState()
    val modsScrollBehavior = MiuixScrollBehavior()
    val settingsScrollBehavior = MiuixScrollBehavior()
    val currentScrollBehavior = if (pagerState.currentPage == 0) modsScrollBehavior else settingsScrollBehavior
    val barColor = MiuixTheme.colorScheme.surface
    val hazeStyle = remember(barColor) {
        HazeDefaults.style(backgroundColor = barColor)
    }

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
    val totalOverrides = snapshot.mods.filter { it.enabled }.sumOf { it.overrideCount }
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
                title = navItems[pagerState.currentPage].label,
                largeTitle = if (pagerState.currentPage == 0) "MC3DR Mods" else "Settings",
                color = Color.Transparent,
                scrollBehavior = currentScrollBehavior,
                modifier = Modifier.hazeEffect(state = hazeState, style = hazeStyle),
                actions = {
                    IconButton(onClick = onRefresh) {
                        Icon(
                            imageVector = ModsIcons.Refresh,
                            contentDescription = "Refresh",
                            tint = MiuixTheme.colorScheme.onSurface,
                        )
                    }
                    Spacer(modifier = Modifier.width(4.dp))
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
        bottomBar = {
            NavigationBar(
                items = navItems,
                selected = pagerState.currentPage,
                color = Color.Transparent,
                showDivider = false,
                modifier = Modifier.hazeEffect(state = hazeState, style = hazeStyle),
                onClick = { index ->
                    scope.launch { pagerState.animateScrollToPage(index) }
                },
            )
        },
        floatingActionButton = {
            if (pagerState.currentPage == 0) {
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
            }
        },
    ) { contentPadding ->
        HorizontalPager(
            state = pagerState,
            modifier = Modifier
                .fillMaxSize()
                .hazeSource(state = hazeState),
        ) { page ->
            if (page == 0) {
                val ptrState = rememberPullToRefreshState()
                PullToRefresh(
                    isRefreshing = isRefreshing,
                    onRefresh = { isRefreshing = true },
                    pullToRefreshState = ptrState,
                    contentPadding = contentPadding,
                    topAppBarScrollBehavior = modsScrollBehavior,
                    modifier = Modifier.fillMaxSize(),
                ) {
                    LazyColumn(
                        modifier = Modifier
                            .fillMaxSize()
                            .nestedScroll(modsScrollBehavior.nestedScrollConnection),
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
                                        summary = "Grant All Files Access to read and install mods in mc3dr/mods/",
                                        rightActions = {
                                            Text(
                                                text = "Grant",
                                                color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                                                fontSize = MiuixTheme.textStyles.body2.fontSize,
                                                modifier = Modifier.padding(end = 8.dp),
                                            )
                                        },
                                        onClick = onGrantStorage,
                                    )
                                }
                            }
                        }

                        if (notice.isNotBlank()) {
                            item(key = "notice") {
                                AnimatedVisibility(
                                    visible = notice.isNotBlank(),
                                    enter = fadeIn() + expandVertically(),
                                    exit = fadeOut() + shrinkVertically(),
                                ) {
                                    Card(modifier = Modifier.fillMaxWidth()) {
                                        SuperArrow(
                                            title = if (noticeOk) "Done" else "Error",
                                            summary = notice,
                                            rightActions = {
                                                Text(
                                                    text = "Dismiss",
                                                    color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                                                    fontSize = MiuixTheme.textStyles.body2.fontSize,
                                                    modifier = Modifier.padding(end = 8.dp),
                                                )
                                            },
                                            onClick = onClearNotice,
                                        )
                                    }
                                }
                            }
                        }

                        if (pendingChanges) {
                            item(key = "pending_bar") {
                                Card(modifier = Modifier.fillMaxWidth()) {
                                    SuperArrow(
                                        title = "Changes Saved",
                                        summary = "Launch MC3D Remix to load updated mods",
                                        rightActions = {
                                            Text(
                                                text = "Launch",
                                                color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                                                fontSize = MiuixTheme.textStyles.body2.fontSize,
                                                modifier = Modifier.padding(end = 8.dp),
                                            )
                                        },
                                        onClick = onLaunchGame,
                                    )
                                }
                            }
                        }

                        if (snapshot.mods.isEmpty()) {
                            item(key = "empty_overview") {
                                SmallTitle(
                                    text = "MODS",
                                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
                                )
                                Card(modifier = Modifier.fillMaxWidth()) {
                                    SuperArrow(
                                        title = if (importing) "Importing Mod..." else "Import Mod (.zip)",
                                        summary = "Install a mod package into mc3dr/mods/",
                                        enabled = !importing,
                                        onClick = { if (hasStorage) onImportZip() else onGrantStorage() },
                                    )
                                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                    BasicComponent(
                                        title = "Installed",
                                        summary = "0 mods installed in ${snapshot.modsDir}",
                                    )
                                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                    BasicComponent(
                                        title = "Package Format",
                                        summary = "metadata.json + main.lua (optional icon.png & override/)",
                                    )
                                }
                            }
                        } else {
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
            } else {
                LazyColumn(
                    modifier = Modifier
                        .fillMaxSize()
                        .nestedScroll(settingsScrollBehavior.nestedScrollConnection),
                    contentPadding = PaddingValues(
                        top = contentPadding.calculateTopPadding() + 8.dp,
                        bottom = contentPadding.calculateBottomPadding() + 28.dp,
                        start = 12.dp,
                        end = 12.dp,
                    ),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    item(key = "actions_group") {
                        SmallTitle(
                            text = "ACTIONS",
                            insideMargin = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
                        )
                        Card(modifier = Modifier.fillMaxWidth()) {
                            SuperArrow(
                                title = if (importing) "Importing Mod..." else "Import Mod (.zip)",
                                summary = "Install from device storage",
                                enabled = !importing,
                                onClick = { if (hasStorage) onImportZip() else onGrantStorage() },
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            SuperArrow(
                                title = "Launch MC3D Remix",
                                summary = if (pendingChanges) "Applies pending mod changes" else "Start the game",
                                onClick = onLaunchGame,
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            SuperArrow(
                                title = "Enable All Mods",
                                summary = "$activeCount of ${snapshot.mods.size} enabled",
                                enabled = snapshot.mods.isNotEmpty(),
                                onClick = { onSetAll(true) },
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            SuperArrow(
                                title = "Disable All Mods",
                                summary = "Marks installed mods with .disabled",
                                enabled = snapshot.mods.isNotEmpty(),
                                onClick = { onSetAll(false) },
                            )
                        }
                    }

                    item(key = "storage_group") {
                        SmallTitle(
                            text = "STORAGE & RUNTIME",
                            insideMargin = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
                        )
                        Card(modifier = Modifier.fillMaxWidth()) {
                            SuperArrow(
                                title = "All Files Access",
                                summary = if (hasStorage) "Granted" else "Required to manage mods",
                                rightActions = {
                                    Text(
                                        text = if (hasStorage) "OK" else "Grant",
                                        color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                                        fontSize = MiuixTheme.textStyles.body2.fontSize,
                                        modifier = Modifier.padding(end = 8.dp),
                                    )
                                },
                                onClick = onGrantStorage,
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            BasicComponent(
                                title = "Mods Folder",
                                summary = snapshot.modsDir,
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            BasicComponent(
                                title = "Active Asset Overrides",
                                summary = "$totalOverrides file(s)",
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            BasicComponent(
                                title = "Mod Runtime",
                                summary = "Lua 5.4.7 Sandbox (metadata.json + main.lua)",
                            )
                        }
                    }
                }
            }
        }
    }

    // Native Miuix HyperOS spring bottom sheet for mod details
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
