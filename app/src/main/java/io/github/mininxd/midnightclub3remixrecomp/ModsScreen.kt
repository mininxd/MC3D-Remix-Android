package io.github.mininxd.midnightclub3remixrecomp

import androidx.activity.compose.BackHandler
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.chrisbanes.haze.HazeDefaults
import dev.chrisbanes.haze.hazeEffect
import dev.chrisbanes.haze.hazeSource
import dev.chrisbanes.haze.rememberHazeState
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
import top.yukonga.miuix.kmp.basic.SmallTitle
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

private val DestructiveRed = Color(0xFFB32624)
private val DestructiveTintDark = Color(0xFF3A1A1C)
private val DestructiveTintLight = Color(0xFFFDECEC)
private val DestructiveTextDark = Color(0xFFFF7A76)

internal val ModsRefreshInset = 16.dp

@Composable
internal fun ModsMiuixScreen(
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
    onDeleteMod: (InstalledMod) -> Unit,
    onLaunchGame: () -> Unit,
) {
    val hazeState = rememberHazeState()
    val scrollBehavior = MiuixScrollBehavior()
    val barColor = MiuixTheme.colorScheme.surface
    val hazeStyle = remember(barColor) { HazeDefaults.style(backgroundColor = barColor) }

    var showLibrary by rememberSaveable { mutableStateOf(false) }
    var filterIndex by remember { mutableIntStateOf(0) }
    var isRefreshing by remember { mutableStateOf(false) }
    var selectedModFolder by remember { mutableStateOf<String?>(null) }
    val showSheet = remember { mutableStateOf(false) }
    val showDeleteDialog = remember { mutableStateOf(false) }

    BackHandler(enabled = showLibrary) { showLibrary = false }
    LaunchedEffect(snapshot.mods.size) {
        if (snapshot.mods.size < 2) filterIndex = 0
    }

    LaunchedEffect(isRefreshing) {
        if (isRefreshing) {
            onRefresh()
            delay(380)
            isRefreshing = false
        }
    }

    val activeCount = remember(snapshot.mods) { snapshot.mods.count { it.enabled } }
    val filteredMods = remember(snapshot.mods, filterIndex) {
        when (filterIndex) {
            1 -> snapshot.mods.filter { it.enabled }
            2 -> snapshot.mods.filter { !it.enabled }
            else -> snapshot.mods
        }
    }
    val selectedMod = remember(snapshot.mods, selectedModFolder) {
        selectedModFolder?.let { folder -> snapshot.mods.find { it.folder == folder } }
    }

    Scaffold(
        modifier = Modifier.fillMaxSize(),
        containerColor = MiuixTheme.colorScheme.surface,
        topBar = {
            Column(modifier = Modifier.hazeEffect(state = hazeState, style = hazeStyle)) {
                TopAppBar(
                    title = "ModLoader",
                    color = Color.Transparent,
                    scrollBehavior = scrollBehavior,
                    actions = {
                        IconButton(onClick = onOptions, modifier = Modifier.size(48.dp)) {
                            Icon(
                                imageVector = MiuixIcons.Useful.Settings,
                                contentDescription = "Options",
                                tint = MiuixTheme.colorScheme.onSurface,
                            )
                        }
                        Spacer(modifier = Modifier.width(4.dp))
                        LaunchTopBarAction(pendingChanges = pendingChanges, onClick = onLaunchGame)
                        Spacer(modifier = Modifier.width(12.dp))
                    },
                )
                ModsTabs(showLibrary) { showLibrary = it }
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
                modifier = Modifier.fillMaxSize().hazeSource(state = hazeState),
                contentPadding = contentPadding,
                scrollBehavior = scrollBehavior,
                hasStorage = hasStorage,
                isImporting = isImporting,
                onGrantStorage = onGrantStorage,
                onInstalled = {
                    filterIndex = 0
                    showLibrary = false
                    onInstalled(it)
                },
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
            modifier = Modifier
                .fillMaxSize()
                .hazeSource(state = hazeState),
        ) {
            LazyColumn(
                modifier = Modifier
                    .fillMaxSize()
                    .nestedScroll(scrollBehavior.nestedScrollConnection),
                contentPadding = PaddingValues(
                    top = contentPadding.calculateTopPadding() + ModsRefreshInset + 8.dp,
                    bottom = contentPadding.calculateBottomPadding() + 92.dp,
                    start = 12.dp,
                    end = 12.dp,
                ),
                verticalArrangement = Arrangement.spacedBy(12.dp),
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
                        val sectionLabel = when (filterIndex) {
                            1 -> "ACTIVE (${filteredMods.size})"
                            2 -> "DISABLED (${filteredMods.size})"
                            else -> "INSTALLED (${filteredMods.size})"
                        }
                        SmallTitle(
                            text = sectionLabel,
                            insideMargin = PaddingValues(horizontal = 12.dp, vertical = 0.dp),
                        )
                    }

                    item(key = "mods_group_card") {
                        Card(modifier = Modifier.fillMaxWidth()) {
                            if (filteredMods.isEmpty()) {
                                BasicComponent(
                                    title = if (filterIndex == 1) "No active mods" else "No disabled mods",
                                    summary = "Switch filter above to view other mods",
                                )
                            } else {
                                filteredMods.forEachIndexed { idx, mod ->
                                    if (idx > 0) {
                                        HorizontalDivider(
                                            modifier = Modifier.padding(start = 72.dp, end = 16.dp),
                                        )
                                    }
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
private fun ModsTabs(showLibrary: Boolean, onSelect: (Boolean) -> Unit) {
    Row(modifier = Modifier.fillMaxWidth().padding(horizontal = 12.dp).selectableGroup()) {
        listOf("Installed", "Library").forEachIndexed { index, title ->
            val library = index == 1
            val selected = library == showLibrary
            Column(
                modifier = Modifier.weight(1f).selectable(
                    selected = selected,
                    role = Role.Tab,
                    onClick = { onSelect(library) },
                ),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Box(modifier = Modifier.heightIn(min = 48.dp), contentAlignment = Alignment.Center) {
                    Text(
                        text = title,
                        fontSize = 16.sp,
                        fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                        color = if (selected) MiuixTheme.colorScheme.primary else MiuixTheme.colorScheme.onSurface,
                    )
                }
                Box(
                    modifier = Modifier.fillMaxWidth().height(2.dp).background(
                        if (selected) MiuixTheme.colorScheme.primary else Color.Transparent,
                    ),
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
                    text = "Importing Mod Package...",
                    color = MiuixTheme.colorScheme.onSurface,
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                )
                Spacer(modifier = Modifier.height(2.dp))
                Text(
                    text = "Extracting archive into mc3dr/mods/",
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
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
                tint = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                modifier = Modifier.size(28.dp),
            )
        }
        Spacer(modifier = Modifier.height(16.dp))
        Text(
            text = "No Mods Installed",
            color = MiuixTheme.colorScheme.onSurface,
            fontSize = 17.sp,
            fontWeight = FontWeight.Medium,
            textAlign = TextAlign.Center,
        )
        Spacer(modifier = Modifier.height(6.dp))
        Text(
            text = "Choose a mod in Library or tap + to import a ZIP.",
            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            fontSize = 13.sp,
            textAlign = TextAlign.Center,
        )
    }
}

@Composable
private fun ModListItem(
    mod: InstalledMod,
    onToggle: (Boolean) -> Unit,
    onInspect: () -> Unit,
) {
    val contentAlpha by animateFloatAsState(
        targetValue = if (mod.enabled) 1f else 0.50f,
        animationSpec = tween(durationMillis = 200),
        label = "modContentAlpha",
    )

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onInspect)
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        ModSquircleIcon(
            iconPath = mod.iconPath,
            contentDescription = mod.name,
            size = 44.dp,
            cornerRadius = 12.dp,
            modifier = Modifier.alpha(contentAlpha),
        )

        Spacer(modifier = Modifier.width(12.dp))

        Column(modifier = Modifier.weight(1f)) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = mod.name,
                    color = MiuixTheme.colorScheme.onSurface,
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f, fill = false),
                )
                Spacer(modifier = Modifier.width(6.dp))
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(6.dp))
                        .background(MiuixTheme.colorScheme.surfaceContainerHigh)
                        .padding(horizontal = 6.dp, vertical = 2.dp),
                ) {
                    Text(
                        text = "v${mod.version}",
                        color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                        fontSize = 10.sp,
                        fontWeight = FontWeight.Medium,
                        maxLines = 1,
                    )
                }
            }

            Spacer(modifier = Modifier.height(2.dp))

            val metaLine = buildString {
                append(mod.author)
                append(if (mod.hasScript) " · Lua" else " · Assets")
                if (mod.overrideCount > 0) {
                    append(" · ").append(mod.overrideCount).append(" override")
                    if (mod.overrideCount != 1) append('s')
                }
            }
            Text(
                text = metaLine,
                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                fontSize = 12.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )

            if (mod.description.isNotBlank()) {
                Spacer(modifier = Modifier.height(3.dp))
                Text(
                    text = mod.description,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                    fontSize = 13.sp,
                    lineHeight = 18.sp,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }

        Spacer(modifier = Modifier.width(12.dp))

        Switch(
            checked = mod.enabled,
            onCheckedChange = onToggle,
            modifier = Modifier.semantics { contentDescription = mod.name },
        )
    }
}

@Composable
private fun ModSquircleIcon(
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
                tint = MiuixTheme.colorScheme.onSurfaceVariantSummary,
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
                                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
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
                                            MiuixTheme.colorScheme.onSurfaceVariantSummary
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
