package io.github.mininxd.midnightclub3remixrecomp

import androidx.activity.compose.BackHandler
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.text.NumberFormat
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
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
import top.yukonga.miuix.kmp.basic.Switch
import top.yukonga.miuix.kmp.basic.TabRowWithContour
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.basic.TopAppBar
import top.yukonga.miuix.kmp.basic.rememberPullToRefreshState
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperBottomSheet
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Settings
import top.yukonga.miuix.kmp.theme.MiuixTheme

internal val DestructiveRed = Color(0xFFB32624)
internal val DestructiveTintDark = Color(0xFF3A1A1C)
internal val DestructiveTintLight = Color(0xFFFDECEC)
internal val DestructiveTextDark = Color(0xFFFF7A76)

internal val ModsRefreshInset = 16.dp

@Composable
internal fun ModsMiuixScreen(
    uiStyle: ModsUiStyle = ModsUiStyle.MIUIX,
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
    if (uiStyle == ModsUiStyle.MATERIAL3) {
        ModsMaterialScreen(
            snapshot = snapshot,
            hasStorage = hasStorage,
            isImporting = isImporting,
            pendingChanges = pendingChanges,
            onGrantStorage = onGrantStorage,
            onOptions = onOptions,
            onInstalled = onInstalled,
            onImportZip = onImportZip,
            onRefresh = onRefresh,
            onToggleMod = onToggleMod,
            onSaveSettings = onSaveSettings,
            onPickFolder = onPickFolder,
            onDeleteMod = onDeleteMod,
            onLaunchGame = onLaunchGame,
        )
        return
    }
    val installedScroll = MiuixScrollBehavior()
    val libraryScroll = MiuixScrollBehavior()
    val installedList = rememberLazyListState()
    val libraryList = rememberLazyListState()
    var query by rememberSaveable { mutableStateOf("") }
    val focus = LocalFocusManager.current

    var showLibrary by rememberSaveable { mutableStateOf(false) }
    val scrollBehavior = if (showLibrary) libraryScroll else installedScroll
    var filterIndex by rememberSaveable { mutableIntStateOf(0) }
    var isRefreshing by remember { mutableStateOf(false) }
    var selectedModFolder by remember { mutableStateOf<String?>(null) }
    val showSheet = remember { mutableStateOf(false) }
    val showSettingsSheet = remember { mutableStateOf(false) }
    val showDeleteDialog = remember { mutableStateOf(false) }

    BackHandler(enabled = showLibrary) { showLibrary = false }
    BackHandler(enabled = !showLibrary && query.isNotEmpty() && !showSheet.value && !showDeleteDialog.value) {
        focus.clearFocus()
        query = ""
    }
    LaunchedEffect(snapshot.mods.size) {
        if (snapshot.mods.size < 2) {
            filterIndex = 0
            query = ""
        }
    }

    LaunchedEffect(isRefreshing) {
        if (isRefreshing) {
            onRefresh()
            delay(380)
            isRefreshing = false
        }
    }

    val activeCount = remember(snapshot.mods) { snapshot.mods.count { it.enabled } }
    val filteredMods = remember(snapshot.mods, filterIndex, query) {
        val term = query.trim()
        val visible = when (filterIndex) {
            1 -> snapshot.mods.filter { it.enabled }
            2 -> snapshot.mods.filter { !it.enabled }
            else -> snapshot.mods
        }
        if (term.isEmpty()) visible else visible.filter {
            it.name.contains(term, ignoreCase = true) || it.author.contains(term, ignoreCase = true) ||
                it.folder.contains(term, ignoreCase = true)
        }
    }
    val selectedMod = remember(snapshot.mods, selectedModFolder) {
        selectedModFolder?.let { folder -> snapshot.mods.find { it.folder == folder } }
    }

    Scaffold(
        modifier = Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal)),
        containerColor = MiuixTheme.colorScheme.surface,
        topBar = {
            TopAppBar(
                title = if (showLibrary) "Library" else "Mods",
                color = MiuixTheme.colorScheme.surface,
                scrollBehavior = scrollBehavior,
                actions = {
                    IconButton(onClick = onOptions, modifier = Modifier.size(48.dp)) {
                        Icon(MiuixIcons.Useful.Settings, contentDescription = "Options", tint = MiuixTheme.colorScheme.onSurface)
                    }
                    LaunchTopBarAction(pendingChanges = pendingChanges, onClick = onLaunchGame)
                    Spacer(modifier = Modifier.width(12.dp))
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
                    LibraryNoticeBanner(
                        notice = activeNotice,
                        onLaunch = {
                            LibraryDownloadManager.dismissNotice(activeNotice.id)
                            onLaunchGame()
                        },
                        onDismiss = { LibraryDownloadManager.dismissNotice(activeNotice.id) },
                    )
                }
                ModsNavigation(showLibrary) {
                    focus.clearFocus()
                    showLibrary = it
                }
            }
        },
        floatingActionButton = {
            if (!showLibrary && !isImporting) {
                FloatingActionButton(
                    onClick = {
                        if (hasStorage) onImportZip() else onGrantStorage()
                    },
                ) {
                    Icon(
                        imageVector = ModsIcons.Add,
                        contentDescription = "Import Mod (.zip)",
                        tint = MiuixTheme.colorScheme.onPrimary,
                        modifier = Modifier.size(26.dp),
                    )
                }
            }
        },
    ) { contentPadding ->
        if (showLibrary) {
            ModCatalogScreen(
                listState = libraryList,
                installedMods = snapshot.mods,
                modifier = Modifier.fillMaxSize(),
                contentPadding = contentPadding,
                scrollBehavior = scrollBehavior,
                hasStorage = hasStorage,
                isImporting = isImporting,
                onGrantStorage = onGrantStorage,
                onInstalled = { onInstalled(it) },
            )
            return@Scaffold
        }
        val ptrState = rememberPullToRefreshState()
        PullToRefresh(
            isRefreshing = isRefreshing,
            onRefresh = { isRefreshing = true },
            pullToRefreshState = ptrState,
            contentPadding = PaddingValues(top = contentPadding.calculateTopPadding() + ModsRefreshInset),
            topAppBarScrollBehavior = scrollBehavior,
            modifier = Modifier.fillMaxSize(),
        ) {
            LazyColumn(
                state = installedList,
                modifier = Modifier
                    .fillMaxSize()
                    .nestedScroll(scrollBehavior.nestedScrollConnection),
                contentPadding = PaddingValues(
                    top = contentPadding.calculateTopPadding() + ModsRefreshInset + 8.dp,
                    bottom = contentPadding.calculateBottomPadding() + 92.dp,
                    start = 12.dp,
                    end = 12.dp,
                ),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                if (!hasStorage) {
                    item(key = "storage_perm") {
                        StoragePermissionCard(onGrantStorage = onGrantStorage)
                    }
                }

                if (isImporting) {
                    item(key = "import_progress") {
                        ImportingStatusCard()
                    }
                }

                if (snapshot.mods.isEmpty()) {
                    if (hasStorage && !isImporting) {
                        item(key = "empty_state") {
                            Box(
                                modifier = Modifier.fillParentMaxWidth().padding(vertical = 56.dp),
                                contentAlignment = Alignment.Center,
                            ) {
                                EmptyModsState()
                            }
                        }
                    }
                } else {
                    if (snapshot.mods.size >= 2) {
                        item(key = "search") {
                            ModSearchBar(query, "Search by mod or author") { query = it }
                        }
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

                    if (filteredMods.isEmpty()) {
                        item(key = "no_results") {
                            BasicComponent(
                                title = when {
                                    query.isNotBlank() -> "No matching mods"
                                    filterIndex == 1 -> "No active mods"
                                    else -> "No disabled mods"
                                },
                                summary = if (query.isNotBlank()) "Try another name or clear the search."
                                          else "Select All to see every installed mod.",
                            )
                        }
                    }
                    items(filteredMods, key = { "installed:${it.folder}" }) { mod ->
                        Card(modifier = Modifier.fillMaxWidth()) {
                            ModListItem(
                                mod = mod,
                                onToggle = { onToggleMod(mod.folder, it) },
                                onInspect = {
                                    selectedModFolder = mod.folder
                                    showSheet.value = true
                                },
                            )
                        }
                    }
                }
            }
        }
    }

    ModDetailsSheet(
        mod = selectedMod,
        show = showSheet,
        onToggle = { enabled ->
            selectedMod?.let { onToggleMod(it.folder, enabled) }
        },
        onRequestRemove = {
            showSheet.value = false
            showDeleteDialog.value = true
        },
        onEditSettings = {
            showSheet.value = false
            showSettingsSheet.value = true
        },
    )

    ModSettingsSheet(
        mod = selectedMod,
        show = showSettingsSheet,
        hasStorage = hasStorage,
        onGrantStorage = onGrantStorage,
        onPickFolder = onPickFolder,
        onSaveSettings = onSaveSettings,
    )

    RemoveModDialog(
        mod = selectedMod,
        show = showDeleteDialog,
        onConfirmDelete = { modToDelete ->
            selectedModFolder = null
            onDeleteMod(modToDelete)
        },
    )
}

@Composable
internal fun ModSearchBar(query: String, placeholder: String, onChange: (String) -> Unit) {
    val colors = MiuixTheme.colorScheme
    val focus = LocalFocusManager.current
    Row(
        Modifier.fillMaxWidth().background(colors.background, RoundedCornerShape(16.dp)),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        BasicTextField(
            value = query,
            onValueChange = onChange,
            modifier = Modifier.weight(1f).semantics { contentDescription = placeholder },
            textStyle = MiuixTheme.textStyles.body2.copy(color = colors.onSurface),
            cursorBrush = SolidColor(colors.primary),
            singleLine = true,
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
            keyboardActions = KeyboardActions(onSearch = { focus.clearFocus() }),
            decorationBox = { input ->
                Box(Modifier.fillMaxWidth().heightIn(min = 48.dp).padding(horizontal = 16.dp),
                    contentAlignment = Alignment.CenterStart) {
                    if (query.isEmpty()) Text(placeholder, color = colors.onBackgroundVariant,
                        fontSize = MiuixTheme.textStyles.body2.fontSize, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    input()
                }
            },
        )
        if (query.isNotEmpty()) {
            TextButton("Clear", onClick = { onChange("") }, minHeight = 48.dp)
        }
    }
}

@Composable
private fun LibraryNoticeBanner(
    notice: LibraryNotice,
    onLaunch: () -> Unit,
    onDismiss: () -> Unit,
) {
    Card(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 12.dp, vertical = 6.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = 16.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = notice.message,
                color = MiuixTheme.colorScheme.onSurface,
                fontSize = 14.sp,
                fontWeight = FontWeight.Medium,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            if (notice.showLaunch) {
                Spacer(Modifier.width(8.dp))
                TextButton(
                    text = "Launch",
                    onClick = onLaunch,
                    colors = ButtonDefaults.textButtonColorsPrimary(),
                    minHeight = 36.dp,
                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
                )
            }
            IconButton(onClick = onDismiss, modifier = Modifier.size(36.dp)) {
                Icon(
                    imageVector = ModsIcons.Close,
                    contentDescription = "Dismiss",
                    tint = MiuixTheme.colorScheme.onBackgroundVariant,
                    modifier = Modifier.size(16.dp),
                )
            }
        }
    }
}

@Composable
private fun ModsNavigation(showLibrary: Boolean, onSelect: (Boolean) -> Unit) {
    val colors = MiuixTheme.colorScheme
    Row(
        modifier = Modifier.fillMaxWidth().background(colors.background)
            .navigationBarsPadding().selectableGroup(),
    ) {
        listOf("Installed" to ModsIcons.Modules, "Library" to ModsIcons.Archive).forEachIndexed { index, (label, icon) ->
            val selected = showLibrary == (index == 1)
            val tint = if (selected) colors.primary else colors.onBackgroundVariant
            Column(
                modifier = Modifier.weight(1f).selectable(
                    selected = selected,
                    role = Role.Tab,
                    onClick = { onSelect(index == 1) },
                ).heightIn(min = 64.dp).padding(vertical = 8.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.Center,
            ) {
                Icon(imageVector = icon, contentDescription = null, modifier = Modifier.size(24.dp), tint = tint)
                Spacer(Modifier.height(3.dp))
                Text(
                    text = label,
                    fontWeight = if (selected) FontWeight.Bold else FontWeight.Normal,
                    fontSize = 13.sp,
                    color = tint,
                )
            }
        }
    }
}

@Composable
private fun LaunchTopBarAction(
    pendingChanges: Boolean,
    onClick: () -> Unit,
) {
    if (pendingChanges) {
        Row(
            modifier = Modifier
                .heightIn(min = 48.dp)
                .clip(RoundedCornerShape(50))
                .background(MiuixTheme.colorScheme.primary)
                .clickable(role = Role.Button, onClick = onClick)
                .padding(horizontal = 12.dp, vertical = 7.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Icon(
                imageVector = ModsIcons.Play,
                contentDescription = "Launch with updated mods",
                tint = MiuixTheme.colorScheme.onPrimary,
                modifier = Modifier.size(16.dp),
            )
            Spacer(modifier = Modifier.width(5.dp))
            Text(
                text = "Launch",
                color = MiuixTheme.colorScheme.onPrimary,
                fontSize = 13.sp,
                fontWeight = FontWeight.SemiBold,
                maxLines = 1,
            )
        }
    } else {
        IconButton(onClick = onClick, modifier = Modifier.size(48.dp)) {
            Icon(
                imageVector = ModsIcons.Play,
                contentDescription = "Launch MC3D Remix",
                tint = MiuixTheme.colorScheme.onSurface,
            )
        }
    }
}

@Composable
internal fun StoragePermissionCard(onGrantStorage: () -> Unit) {
    Card(modifier = Modifier.fillMaxWidth()) {
        SuperArrow(
            title = "Storage Access Required",
            summary = "Allow access to read and install mods in mc3dr/mods/",
            leftAction = {
                Box(
                    modifier = Modifier
                        .padding(end = 12.dp)
                        .size(38.dp)
                        .clip(RoundedCornerShape(10.dp))
                        .background(MiuixTheme.colorScheme.surfaceContainerHigh),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = ModsIcons.Shield,
                        contentDescription = null,
                        tint = MiuixTheme.colorScheme.primary,
                        modifier = Modifier.size(20.dp),
                    )
                }
            },
            rightActions = {
                Text(
                    text = "Grant",
                    color = MiuixTheme.colorScheme.primary,
                    fontSize = MiuixTheme.textStyles.body2.fontSize,
                    fontWeight = FontWeight.Medium,
                    modifier = Modifier.padding(end = 6.dp),
                )
            },
            onClick = onGrantStorage,
        )
    }
}

@Composable
private fun ImportingStatusCard() {
    Card(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(
                modifier = Modifier
                    .size(40.dp)
                    .clip(RoundedCornerShape(11.dp))
                    .background(MiuixTheme.colorScheme.surfaceContainerHigh),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = ModsIcons.Archive,
                    contentDescription = null,
                    tint = MiuixTheme.colorScheme.primary,
                    modifier = Modifier.size(20.dp),
                )
            }
            Spacer(modifier = Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = "Importing mod…",
                    color = MiuixTheme.colorScheme.onSurface,
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                )
                Spacer(modifier = Modifier.height(2.dp))
                Text(
                    text = "Extracting archive into mc3dr/mods/",
                    color = MiuixTheme.colorScheme.onBackgroundVariant,
                    fontSize = 13.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}

@Composable
private fun EmptyModsState() {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 32.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Box(
            modifier = Modifier
                .size(64.dp)
                .clip(RoundedCornerShape(18.dp))
                .background(MiuixTheme.colorScheme.surfaceContainerHigh),
            contentAlignment = Alignment.Center,
        ) {
            Icon(
                imageVector = ModsIcons.Modules,
                contentDescription = null,
                tint = MiuixTheme.colorScheme.onBackgroundVariant,
                modifier = Modifier.size(28.dp),
            )
        }
        Spacer(modifier = Modifier.height(16.dp))
        Text(
            text = "No mods installed",
            color = MiuixTheme.colorScheme.onSurface,
            fontSize = 17.sp,
            fontWeight = FontWeight.Medium,
            textAlign = TextAlign.Center,
        )
        Spacer(modifier = Modifier.height(6.dp))
        Text(
            text = "Choose a mod in Library or tap + to import a ZIP.",
            color = MiuixTheme.colorScheme.onBackgroundVariant,
            fontSize = 13.sp,
            textAlign = TextAlign.Center,
        )
    }
}

@Composable
internal fun ModBadgeTag(
    text: String,
    modifier: Modifier = Modifier,
    highlighted: Boolean = false,
) {
    val colors = MiuixTheme.colorScheme
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(6.dp))
            .background(
                if (highlighted) colors.primary.copy(alpha = 0.12f)
                else colors.surfaceContainerHigh,
            )
            .padding(horizontal = 5.dp, vertical = 2.dp),
    ) {
        Text(
            text = text,
            color = if (highlighted) colors.primary else colors.onBackgroundVariant,
            fontSize = 10.sp,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
    }
}

@Composable
private fun ModListItem(
    mod: InstalledMod,
    onToggle: (Boolean) -> Unit,
    onInspect: () -> Unit,
) {
    val colors = MiuixTheme.colorScheme
    val contentAlpha by animateFloatAsState(
        targetValue = if (mod.enabled) 1f else 0.50f,
        animationSpec = tween(durationMillis = 200),
        label = "modContentAlpha",
    )

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(role = Role.Button, onClickLabel = "View mod details", onClick = onInspect)
            .padding(horizontal = 16.dp, vertical = 14.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            ModSquircleIcon(
                iconPath = mod.iconPath,
                contentDescription = mod.name,
                size = 50.dp,
                cornerRadius = 12.dp,
                modifier = Modifier.alpha(contentAlpha),
            )

            Column(modifier = Modifier.weight(1f).alpha(contentAlpha)) {
                Text(
                    text = mod.name,
                    color = colors.onSurface,
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Spacer(modifier = Modifier.height(2.dp))
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Text(
                        text = "Version: ${mod.version}",
                        color = colors.onBackgroundVariant,
                        fontSize = 12.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f, fill = false),
                    )
                    ModBadgeTag(
                        text = if (mod.hasScript) "Lua" else "Assets",
                        highlighted = mod.enabled && mod.hasScript,
                    )
                    val catBadge = formatCategoryBadge(mod.category, mod.subCategory)
                    if (catBadge.isNotEmpty()) {
                        ModBadgeTag(text = catBadge)
                    }
                    val compat = mod.compatibility
                    if (compat.hasRequirements) {
                        ModBadgeTag(
                            text = compat.shortBadge(),
                            highlighted = compat.isCompatible,
                        )
                    }
                }
            }

            Switch(
                checked = mod.enabled,
                onCheckedChange = onToggle,
                modifier = Modifier.semantics { contentDescription = mod.name },
            )
        }

        if (mod.description.isNotBlank()) {
            Spacer(modifier = Modifier.height(10.dp))
            Text(
                text = mod.description,
                color = colors.onBackgroundVariant,
                fontSize = 14.sp,
                lineHeight = 20.sp,
                maxLines = 3,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.alpha(contentAlpha),
            )
        }

        Spacer(modifier = Modifier.height(10.dp))
        HorizontalDivider(modifier = Modifier.fillMaxWidth().alpha(0.55f))
        Spacer(modifier = Modifier.height(8.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Text(
                text = mod.author.ifBlank { "Unknown author" },
                color = colors.onBackgroundVariant,
                fontSize = 12.sp,
                fontWeight = FontWeight.Medium,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f).alpha(contentAlpha),
            )
            if (mod.overrideCount > 0) {
                ModBadgeTag(
                    text = if (mod.overrideCount == 1) "1 override" else "${mod.overrideCount} overrides",
                )
            }
            ModBadgeTag(
                text = if (mod.enabled) "Active" else "Off",
                highlighted = mod.enabled,
            )
        }
    }
}

@Composable
internal fun ModSquircleIcon(
    iconPath: String,
    contentDescription: String,
    size: Dp,
    cornerRadius: Dp,
    modifier: Modifier = Modifier,
) {
    val icon by produceState<ImageBitmap?>(initialValue = null, key1 = iconPath) {
        value = if (iconPath.isBlank()) {
            null
        } else {
            withContext(Dispatchers.IO) {
                ModLibrary.decodeIcon(iconPath)
            }
        }
    }

    Box(
        modifier = modifier
            .size(size)
            .clip(RoundedCornerShape(cornerRadius))
            .background(MiuixTheme.colorScheme.surfaceContainerHigh),
        contentAlignment = Alignment.Center,
    ) {
        val loaded = icon
        if (loaded != null) {
            Image(
                bitmap = loaded,
                contentDescription = contentDescription,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize(),
            )
        } else {
            Icon(
                imageVector = ModsIcons.Modules,
                contentDescription = null,
                tint = MiuixTheme.colorScheme.onBackgroundVariant,
                modifier = Modifier.size(size * 0.48f),
            )
        }
    }
}

@Composable
private fun ModDetailsSheet(
    mod: InstalledMod?,
    show: androidx.compose.runtime.MutableState<Boolean>,
    onToggle: (Boolean) -> Unit,
    onRequestRemove: () -> Unit,
    onEditSettings: () -> Unit,
) {
    val isDark = MiuixTheme.colorScheme.surface.luminance() < 0.5f
    val destructiveBg = if (isDark) DestructiveTintDark else DestructiveTintLight
    val destructiveFg = if (isDark) DestructiveTextDark else DestructiveRed

    SuperBottomSheet(
        show = show,
        title = "Mod Details",
        onDismissRequest = { show.value = false },
    ) {
        if (mod != null) {
            Column(
                modifier = Modifier.fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    insideMargin = PaddingValues(16.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        ModSquircleIcon(
                            iconPath = mod.iconPath,
                            contentDescription = mod.name,
                            size = 48.dp,
                            cornerRadius = 13.dp,
                        )
                        Spacer(modifier = Modifier.width(12.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = mod.name,
                                color = MiuixTheme.colorScheme.onSurface,
                                fontSize = 17.sp,
                                fontWeight = FontWeight.SemiBold,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Spacer(modifier = Modifier.height(2.dp))
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Text(
                                    text = "v${mod.version} · ${mod.author}",
                                    color = MiuixTheme.colorScheme.onBackgroundVariant,
                                    fontSize = 13.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                    modifier = Modifier.weight(1f, fill = false),
                                )
                                Spacer(modifier = Modifier.width(6.dp))
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(6.dp))
                                        .background(
                                            if (mod.enabled) {
                                                MiuixTheme.colorScheme.primary.copy(alpha = 0.14f)
                                            } else {
                                                MiuixTheme.colorScheme.surfaceContainerHigh
                                            },
                                        )
                                        .padding(horizontal = 7.dp, vertical = 2.dp),
                                ) {
                                    Text(
                                        text = if (mod.enabled) "Active" else "Disabled",
                                        color = if (mod.enabled) {
                                            MiuixTheme.colorScheme.primary
                                        } else {
                                            MiuixTheme.colorScheme.onBackgroundVariant
                                        },
                                        fontSize = 11.sp,
                                        fontWeight = FontWeight.SemiBold,
                                        maxLines = 1,
                                    )
                                }
                            }
                        }
                        Spacer(modifier = Modifier.width(12.dp))
                        Switch(
                            checked = mod.enabled,
                            onCheckedChange = onToggle,
                            modifier = Modifier.semantics { contentDescription = mod.name },
                        )
                    }
                    if (mod.description.isNotBlank()) {
                        Spacer(modifier = Modifier.height(12.dp))
                        Text(
                            text = mod.description,
                            color = MiuixTheme.colorScheme.onSurface,
                            fontSize = 14.sp,
                            lineHeight = 20.sp,
                        )
                    }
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
                        modifier = Modifier.fillMaxWidth(),
                        colors = top.yukonga.miuix.kmp.basic.CardDefaults.defaultColors(
                            color = MiuixTheme.colorScheme.primary.copy(alpha = if (isDark) 0.18f else 0.10f),
                        ),
                    ) {
                        SuperArrow(
                            title = actionLabel,
                            summary = actionSummary,
                            leftAction = {
                                Box(
                                    modifier = Modifier
                                        .padding(end = 12.dp)
                                        .size(36.dp)
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(MiuixTheme.colorScheme.primary.copy(alpha = 0.18f)),
                                    contentAlignment = Alignment.Center,
                                ) {
                                    Icon(
                                        imageVector = ModsIcons.Tune,
                                        contentDescription = null,
                                        tint = MiuixTheme.colorScheme.primary,
                                        modifier = Modifier.size(18.dp),
                                    )
                                }
                            },
                            onClick = onEditSettings,
                        )
                    }
                }

                Card(modifier = Modifier.fillMaxWidth()) {
                    DetailInfoRow(label = "Folder", value = mod.folder)
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    DetailInfoRow(
                        label = "Entry Script",
                        value = if (mod.hasScript) mod.entry else "None (assets only)",
                    )
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    DetailInfoRow(
                        label = "Asset Overrides",
                        value = if (mod.overrideCount == 1) "1 file" else "${mod.overrideCount} files",
                    )
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    DetailInfoRow(label = "Load Order", value = "#${mod.loadOrder}")
                    val compat = mod.compatibility
                    if (compat.hasRequirements) {
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        DetailInfoRow(label = "Compatibility", value = compat.summary())
                    }
                }
                val compatWarning = mod.compatibility
                if (!compatWarning.isCompatible) {
                    Text(
                        text = compatWarning.summary() + " — update the app to use all features of this mod.",
                        color = DestructiveRed,
                        fontSize = 12.sp,
                        modifier = Modifier.padding(horizontal = 4.dp),
                    )
                }

                Spacer(modifier = Modifier.height(4.dp))

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    TextButton(
                        text = "Remove",
                        onClick = onRequestRemove,
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColors(
                            color = destructiveBg,
                            textColor = destructiveFg,
                        ),
                    )
                    TextButton(
                        text = "Done",
                        onClick = { show.value = false },
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColorsPrimary(),
                    )
                }
                Spacer(modifier = Modifier.height(12.dp))
            }
        }
    }
}

@Composable
private fun ModSettingsSheet(
    mod: InstalledMod?,
    show: androidx.compose.runtime.MutableState<Boolean>,
    hasStorage: Boolean,
    onGrantStorage: () -> Unit,
    onPickFolder: ((String) -> Unit) -> Unit,
    onSaveSettings: (String, SettingSavePayload, (String?) -> Unit) -> Unit,
) {
    val entries = mod?.settingsEntries.orEmpty()
    val single = entries.singleOrNull()
    var intDrafts by remember(mod?.folder, mod?.settingsEntries) {
        mutableStateOf(entries.filter { it.type == SettingType.INT }.associate { it.key to it.value.toString() })
    }
    var boolDrafts by remember(mod?.folder, mod?.settingsEntries) {
        mutableStateOf(entries.filter { it.type == SettingType.BOOL }.associate { it.key to it.boolValue })
    }
    var stringDrafts by remember(mod?.folder, mod?.settingsEntries) {
        mutableStateOf(entries.filter { it.type == SettingType.FOLDER }.associate { it.key to it.stringValue })
    }
    var saving by remember(mod?.folder) { mutableStateOf(false) }
    var saveError by remember(mod?.folder) { mutableStateOf<String?>(null) }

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
        mod == null -> "Adjust Mod"
        mod.settingsButton.isNotBlank() -> mod.settingsButton
        single != null && single.structured -> single.label
        else -> "Adjust ${mod.name}"
    }

    SuperBottomSheet(
        show = show,
        title = sheetTitle,
        onDismissRequest = { show.value = false },
    ) {
        Column(
            modifier = Modifier.fillMaxWidth().verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            when {
                mod == null -> Text(
                    text = "Select a mod to adjust.",
                    color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                    fontSize = 14.sp,
                )
                mod.settingsError != null -> Text(
                    text = mod.settingsError,
                    color = DestructiveRed,
                    fontSize = 14.sp,
                    lineHeight = 20.sp,
                )
                entries.isEmpty() -> Text(
                    text = "No editable options found.",
                    color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                    fontSize = 14.sp,
                    lineHeight = 20.sp,
                )
                else -> {
                    entries.forEach { entry ->
                        when (entry.type) {
                            SettingType.FOLDER -> {
                                val folderPath = stringDrafts[entry.key].orEmpty()
                                val trackCount = remember(folderPath) { ModLibrary.countAudioFiles(folderPath) }
                                Card(modifier = Modifier.fillMaxWidth(), insideMargin = PaddingValues(16.dp)) {
                                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                                        Row(
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                                        ) {
                                            Icon(
                                                imageVector = ModsIcons.Folder,
                                                contentDescription = null,
                                                tint = MiuixTheme.colorScheme.primary,
                                                modifier = Modifier.size(20.dp),
                                            )
                                            Text(
                                                text = entry.label,
                                                color = MiuixTheme.colorScheme.onSurface,
                                                fontSize = 15.sp,
                                                fontWeight = FontWeight.SemiBold,
                                            )
                                        }
                                        if (entry.description.isNotBlank()) {
                                            Text(
                                                text = entry.description,
                                                color = MiuixTheme.colorScheme.onBackgroundVariant,
                                                fontSize = 13.sp,
                                            )
                                        }
                                        Box(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .clip(RoundedCornerShape(12.dp))
                                                .background(MiuixTheme.colorScheme.surfaceContainerHigh)
                                                .padding(horizontal = 14.dp, vertical = 12.dp),
                                        ) {
                                            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                                Text(
                                                    text = if (folderPath.isBlank()) "No folder selected" else folderPath,
                                                    color = if (folderPath.isBlank()) MiuixTheme.colorScheme.onBackgroundVariant else MiuixTheme.colorScheme.onSurface,
                                                    fontSize = 13.sp,
                                                    fontWeight = if (folderPath.isBlank()) FontWeight.Normal else FontWeight.Medium,
                                                )
                                                if (folderPath.isNotBlank()) {
                                                    Text(
                                                        text = if (trackCount > 0) {
                                                            "$trackCount audio track${if (trackCount == 1) "" else "s"} ready (.mp3, .m4a, .aac, .ogg, .opus, .flac, .wav)"
                                                        } else {
                                                            "No supported audio files found in this folder."
                                                        },
                                                        color = if (trackCount > 0) MiuixTheme.colorScheme.primary else MiuixTheme.colorScheme.onBackgroundVariant,
                                                        fontSize = 12.sp,
                                                    )
                                                }
                                            }
                                        }
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                                        ) {
                                            TextButton(
                                                text = when {
                                                    !hasStorage -> "Grant File Access"
                                                    folderPath.isBlank() -> "Choose Folder"
                                                    else -> "Change Folder"
                                                },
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
                                                colors = ButtonDefaults.textButtonColorsPrimary(),
                                                minHeight = 44.dp,
                                            )
                                            if (folderPath.isNotBlank()) {
                                                TextButton(
                                                    text = "Clear",
                                                    onClick = {
                                                        stringDrafts = stringDrafts + (entry.key to "")
                                                        saveError = null
                                                    },
                                                    minHeight = 44.dp,
                                                )
                                            }
                                        }
                                    }
                                }
                            }
                            SettingType.BOOL -> {
                                val checked = boolDrafts[entry.key] ?: entry.boolValue
                                Card(modifier = Modifier.fillMaxWidth(), insideMargin = PaddingValues(16.dp)) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                                    ) {
                                        Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                            Text(
                                                text = entry.label,
                                                color = MiuixTheme.colorScheme.onSurface,
                                                fontSize = 15.sp,
                                                fontWeight = FontWeight.SemiBold,
                                            )
                                            if (entry.description.isNotBlank()) {
                                                Text(
                                                    text = entry.description,
                                                    color = MiuixTheme.colorScheme.onBackgroundVariant,
                                                    fontSize = 13.sp,
                                                )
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
                                val numericVal = text.toLongOrNull()
                                val isInvalid = text.isEmpty() || numericVal == null || numericVal !in entry.min..entry.max

                                Card(modifier = Modifier.fillMaxWidth(), insideMargin = PaddingValues(16.dp)) {
                                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                        Text(
                                            text = entry.label,
                                            color = MiuixTheme.colorScheme.onSurface,
                                            fontSize = 15.sp,
                                            fontWeight = FontWeight.SemiBold,
                                        )
                                        if (entry.description.isNotBlank()) {
                                            Text(
                                                text = entry.description,
                                                color = MiuixTheme.colorScheme.onBackgroundVariant,
                                                fontSize = 13.sp,
                                            )
                                        }
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .clip(RoundedCornerShape(12.dp))
                                                .background(MiuixTheme.colorScheme.surfaceContainerHigh)
                                                .padding(start = 14.dp, end = 6.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                        ) {
                                            BasicTextField(
                                                value = text,
                                                onValueChange = { raw ->
                                                    val digits = raw.filter(Char::isDigit).take(12)
                                                    intDrafts = intDrafts + (entry.key to digits)
                                                    saveError = null
                                                },
                                                modifier = Modifier
                                                    .weight(1f)
                                                    .padding(vertical = 13.dp)
                                                    .semantics { contentDescription = "${entry.label} value" },
                                                textStyle = MiuixTheme.textStyles.body2.copy(
                                                    color = MiuixTheme.colorScheme.onSurface,
                                                    fontWeight = FontWeight.Medium,
                                                ),
                                                cursorBrush = SolidColor(MiuixTheme.colorScheme.primary),
                                                singleLine = true,
                                                keyboardOptions = KeyboardOptions(
                                                    keyboardType = KeyboardType.Number,
                                                    imeAction = ImeAction.Done,
                                                ),
                                            )
                                            if (text.isNotEmpty()) {
                                                IconButton(
                                                    onClick = {
                                                        intDrafts = intDrafts + (entry.key to "")
                                                        saveError = null
                                                    },
                                                    modifier = Modifier.size(36.dp),
                                                ) {
                                                    Icon(
                                                        imageVector = ModsIcons.Close,
                                                        contentDescription = "Clear ${entry.label}",
                                                        tint = MiuixTheme.colorScheme.onBackgroundVariant,
                                                        modifier = Modifier.size(16.dp),
                                                    )
                                                }
                                            }
                                        }
                                        Text(
                                            text = if (isInvalid) {
                                                "Enter ${formatSettingValue(entry.min, entry.currency)} – ${formatSettingValue(entry.max, entry.currency)}"
                                            } else {
                                                "${formatSettingValue(numericVal!!, entry.currency)}  ·  Range ${formatSettingValue(entry.min, false)} – ${formatSettingValue(entry.max, false)}"
                                            },
                                            color = if (isInvalid) DestructiveRed else MiuixTheme.colorScheme.onBackgroundVariant,
                                            fontSize = 12.sp,
                                        )
                                        if (entry.templates.isNotEmpty()) {
                                            Row(
                                                modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                            ) {
                                                entry.templates.forEach { (tplLabel, tplValue) ->
                                                    val selected = numericVal == tplValue
                                                    Box(
                                                        modifier = Modifier
                                                            .clip(RoundedCornerShape(50))
                                                            .background(
                                                                if (selected) MiuixTheme.colorScheme.primary.copy(alpha = 0.16f)
                                                                else MiuixTheme.colorScheme.surfaceContainerHigh,
                                                            )
                                                            .clickable {
                                                                intDrafts = intDrafts + (entry.key to tplValue.toString())
                                                                saveError = null
                                                            }
                                                            .padding(horizontal = 12.dp, vertical = 7.dp),
                                                    ) {
                                                        Text(
                                                            text = tplLabel,
                                                            color = if (selected) MiuixTheme.colorScheme.primary else MiuixTheme.colorScheme.onSurface,
                                                            fontSize = 12.sp,
                                                            fontWeight = FontWeight.SemiBold,
                                                        )
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Text(
                        text = "Changes apply next time you launch the game.",
                        color = MiuixTheme.colorScheme.onBackgroundVariant,
                        fontSize = 12.sp,
                    )
                    saveError?.let { message ->
                        Text(text = message, color = DestructiveRed, fontSize = 13.sp)
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        TextButton(
                            text = "Reset",
                            onClick = {
                                intDrafts = entries.filter { it.type == SettingType.INT }.associate { it.key to it.value.toString() }
                                boolDrafts = entries.filter { it.type == SettingType.BOOL }.associate { it.key to it.boolValue }
                                stringDrafts = entries.filter { it.type == SettingType.FOLDER }.associate { it.key to it.stringValue }
                                saveError = null
                            },
                            enabled = hasChanges && !saving,
                            modifier = Modifier.weight(1f),
                            minHeight = 48.dp,
                        )
                        TextButton(
                            text = if (saving) "Saving…" else "Save",
                            onClick = {
                                if (!canSave) return@TextButton
                                val payload = SettingSavePayload(
                                    intValues = parsedInts.mapValues { it.value!! },
                                    boolValues = boolDrafts,
                                    stringValues = stringDrafts,
                                )
                                saving = true
                                saveError = null
                                onSaveSettings(mod.folder, payload) { error ->
                                    saving = false
                                    if (error == null) show.value = false else saveError = error
                                }
                            },
                            enabled = canSave,
                            modifier = Modifier.weight(1f),
                            colors = ButtonDefaults.textButtonColorsPrimary(),
                            minHeight = 48.dp,
                        )
                    }
                }
            }
            Spacer(modifier = Modifier.height(8.dp))
        }
    }
}

internal fun settingLabel(key: String): String {
    val spaced = key.replace('_', ' ').replace(Regex("([a-z0-9])([A-Z])"), "\$1 \$2")
    return spaced.replaceFirstChar { if (it.isLowerCase()) it.titlecase() else it.toString() }
}

internal fun formatSettingValue(value: Long, currency: Boolean): String {
    val formatted = NumberFormat.getIntegerInstance().format(value)
    return if (currency) "$$formatted" else formatted
}

@Composable
internal fun DetailInfoRow(
    label: String,
    value: String,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(
            text = label,
            color = MiuixTheme.colorScheme.onSurface,
            fontSize = 15.sp,
            fontWeight = FontWeight.Medium,
            maxLines = 1,
        )
        Spacer(modifier = Modifier.width(16.dp))
        Box(
            modifier = Modifier.weight(1f),
            contentAlignment = Alignment.CenterEnd,
        ) {
            Text(
                text = value,
                color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                fontSize = 14.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

@Composable
private fun RemoveModDialog(
    mod: InstalledMod?,
    show: androidx.compose.runtime.MutableState<Boolean>,
    onConfirmDelete: (InstalledMod) -> Unit,
) {
    SuperDialog(
        show = show,
        title = "Remove Mod?",
        summary = if (mod != null) "Delete \"${mod.name}\" from mc3dr/mods/? This cannot be undone." else "",
        onDismissRequest = { show.value = false },
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            TextButton(
                text = "Cancel",
                onClick = { show.value = false },
                modifier = Modifier.weight(1f),
            )
            TextButton(
                text = "Remove",
                onClick = {
                    show.value = false
                    mod?.let(onConfirmDelete)
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.textButtonColors(
                    color = DestructiveRed,
                    textColor = Color.White,
                ),
            )
        }
    }
}
