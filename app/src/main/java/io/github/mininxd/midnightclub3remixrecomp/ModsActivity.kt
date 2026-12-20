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
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.displayCutoutPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.CardDefaults
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme

private val AppBg = Color(0xFF090B0F)
private val CardSurface = Color(0xFF131720)
private val SurfaceRaised = Color(0xFF1C212E)
private val Hairline = Color(0x18FFFFFF)
private val Crimson = Color(0xFFE53935)
private val CrimsonTint = Color(0xFF391618)
private val Green = Color(0xFF56E39F)
private val GreenTint = Color(0xFF143124)
private val Amber = Color(0xFFFFC857)
private val AmberTint = Color(0xFF3A2B11)
private val Blue = Color(0xFF82B6FF)
private val BlueTint = Color(0xFF172740)
private val Muted = Color(0xFF939DB0)

private enum class AppTab(val title: String, val navLabel: String, val index: Int) {
    LIBRARY("Library", "Library", 0),
    IMPORT("Import Mod", "Import", 1),
    SETTINGS("Settings", "Settings", 2),
}

private enum class LibFilter(val label: String) {
    ALL("All"),
    ENABLED("Active"),
    DISABLED("Disabled"),
}

// Standalone "MC3DR Mods" launcher app (same APK, separate icon & taskAffinity).
// Completely fresh tabbed mobile app UI built with Miuix Compose.
class ModsActivity : ComponentActivity() {

    private val library = mutableStateOf(ModLibrarySnapshot())
    private val hasStorage = mutableStateOf(true)
    private val busyImporting = mutableStateOf(false)
    private val unsaved = mutableStateOf(false)
    private val toastText = mutableStateOf("")
    private val toastOk = mutableStateOf(true)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        reload()

        setContent {
            MiuixTheme(colors = darkColorScheme()) {
                val zipPicker = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri: Uri? ->
                    if (uri == null) {
                        busyImporting.value = false
                        return@rememberLauncherForActivityResult
                    }
                    busyImporting.value = true
                    toastText.value = ""
                    ModInstaller.importFromUri(this, uri) { ok, message ->
                        busyImporting.value = false
                        toastOk.value = ok
                        toastText.value = message
                        if (ok) unsaved.value = true
                        reload()
                    }
                }

                ModsAppShell(
                    snapshot = library.value,
                    hasStorage = hasStorage.value,
                    importing = busyImporting.value,
                    unsaved = unsaved.value,
                    bannerText = toastText.value,
                    bannerOk = toastOk.value,
                    onClearBanner = { toastText.value = "" },
                    onGrantStorage = { openStorageSettings() },
                    onPickZip = {
                        busyImporting.value = true
                        toastText.value = ""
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
                            busyImporting.value = false
                            toastOk.value = false
                            toastText.value = "Could not open file picker: ${t.message}"
                        }
                    },
                    onRescan = {
                        reload()
                        toastOk.value = true
                        toastText.value = "Synced ${library.value.mods.size} mod(s)."
                    },
                    onToggle = { folder, on ->
                        if (ModLibrary.setEnabled(library.value.modsDir, folder, on)) {
                            unsaved.value = true
                        }
                        reload()
                    },
                    onSetAll = { on ->
                        if (ModLibrary.setAllEnabled(library.value, on)) {
                            unsaved.value = true
                            toastOk.value = true
                            toastText.value = if (on) "All mods enabled." else "All mods disabled."
                        }
                        reload()
                    },
                    onDelete = { mod ->
                        val ok = ModLibrary.delete(library.value.modsDir, mod.folder)
                        toastOk.value = ok
                        toastText.value = if (ok) "Removed ${mod.name}." else "Failed to remove ${mod.name}."
                        if (ok) unsaved.value = true
                        reload()
                    },
                    onLaunchGame = {
                        unsaved.value = false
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
        reload()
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
                0x7102,
            )
        }
    }

    private fun reload() {
        hasStorage.value = checkStorage()
        library.value = ModLibrary.scan(this)
    }
}

@Composable
private fun ModsAppShell(
    snapshot: ModLibrarySnapshot,
    hasStorage: Boolean,
    importing: Boolean,
    unsaved: Boolean,
    bannerText: String,
    bannerOk: Boolean,
    onClearBanner: () -> Unit,
    onGrantStorage: () -> Unit,
    onPickZip: () -> Unit,
    onRescan: () -> Unit,
    onToggle: (String, Boolean) -> Unit,
    onSetAll: (Boolean) -> Unit,
    onDelete: (InstalledMod) -> Unit,
    onLaunchGame: () -> Unit,
) {
    var activeTab by remember { mutableStateOf(AppTab.LIBRARY) }
    var filter by remember { mutableStateOf(LibFilter.ALL) }
    var selectedMod by remember { mutableStateOf<InstalledMod?>(null) }
    val showDetailDialog = remember { mutableStateOf(false) }
    val showDeleteDialog = remember { mutableStateOf(false) }

    val activeCount = snapshot.mods.count { it.enabled }
    val disabledCount = snapshot.mods.size - activeCount
    val totalOverrides = snapshot.mods.filter { it.enabled }.sumOf { it.overrideCount }

    val filtered = remember(snapshot.mods, filter) {
        when (filter) {
            LibFilter.ALL -> snapshot.mods
            LibFilter.ENABLED -> snapshot.mods.filter { it.enabled }
            LibFilter.DISABLED -> snapshot.mods.filter { !it.enabled }
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(Brush.verticalGradient(listOf(Color(0xFF170E12), AppBg, Color(0xFF07090D))))
            .systemBarsPadding()
            .displayCutoutPadding(),
    ) {
        // Sleek App Header Bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 18.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Image(
                    painter = painterResource(id = R.drawable.mods_brand_icon),
                    contentDescription = "MC3DR Mods",
                    modifier = Modifier.size(36.dp),
                    contentScale = ContentScale.Fit,
                )
                Spacer(modifier = Modifier.width(12.dp))
                Column {
                    Text(
                        text = activeTab.title,
                        color = Color.White,
                        fontSize = 20.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                    )
                    Text(
                        text = "MC3DR Mods",
                        color = Muted,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Medium,
                        maxLines = 1,
                    )
                }
            }

            // Dynamic Play / Save & Play pill accessible from EVERY tab
            val playBg by animateColorAsState(
                targetValue = if (unsaved) Amber else Crimson,
                animationSpec = tween(220),
                label = "playBg",
            )
            val playFg = if (unsaved) Color(0xFF1D1405) else Color.White
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(50))
                    .background(playBg)
                    .clickable(enabled = !importing, onClick = onLaunchGame)
                    .padding(horizontal = 16.dp, vertical = 8.dp),
            ) {
                Text(
                    text = if (unsaved) "Save & Play" else "Play",
                    color = playFg,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Bold,
                    maxLines = 1,
                )
            }
        }

        // Slide-in Storage Warning Banner (never hides the real app!)
        AnimatedVisibility(
            visible = !hasStorage,
            enter = fadeIn(tween(200)) + expandVertically(tween(220)),
            exit = fadeOut(tween(180)) + shrinkVertically(tween(200)),
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 4.dp)
                    .clip(RoundedCornerShape(14.dp))
                    .background(CrimsonTint)
                    .border(1.dp, Crimson.copy(alpha = 0.45f), RoundedCornerShape(14.dp))
                    .clickable(onClick = onGrantStorage)
                    .padding(horizontal = 14.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Storage Access Required", color = Color(0xFFFFA5A2), fontSize = 13.sp, fontWeight = FontWeight.Bold)
                    Text("Tap to allow reading mc3dr/mods/", color = Color(0xFFFFC5C3), fontSize = 12.sp)
                }
                Spacer(modifier = Modifier.width(8.dp))
                Text("Grant ›", color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold)
            }
        }

        // Slide-in Toast Feedback Banner
        AnimatedVisibility(
            visible = bannerText.isNotBlank(),
            enter = fadeIn(tween(200)) + expandVertically(tween(220)),
            exit = fadeOut(tween(160)) + shrinkVertically(tween(200)),
        ) {
            val fg = if (bannerOk) Green else Color(0xFFFF8E8B)
            val bg = if (bannerOk) GreenTint else CrimsonTint
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 4.dp)
                    .clip(RoundedCornerShape(14.dp))
                    .background(bg)
                    .border(1.dp, fg.copy(alpha = 0.30f), RoundedCornerShape(14.dp))
                    .clickable(onClick = onClearBanner)
                    .padding(horizontal = 14.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(bannerText, color = fg, fontSize = 13.sp, lineHeight = 18.sp, modifier = Modifier.weight(1f))
                Spacer(modifier = Modifier.width(10.dp))
                Text("OK", color = fg, fontSize = 12.sp, fontWeight = FontWeight.Bold)
            }
        }

        // Horizontally sliding Main Content Area
        AnimatedContent(
            targetState = activeTab,
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f),
            transitionSpec = {
                val forward = targetState.index >= initialState.index
                val enterSlide = slideInHorizontally(tween(240, easing = FastOutSlowInEasing)) {
                    if (forward) it / 5 else -it / 5
                } + fadeIn(tween(220))
                val exitSlide = slideOutHorizontally(tween(180, easing = FastOutSlowInEasing)) {
                    if (forward) -it / 6 else it / 6
                } + fadeOut(tween(160))
                enterSlide togetherWith exitSlide
            },
            label = "tabSwitch",
        ) { tab ->
            when (tab) {
                AppTab.LIBRARY -> LibraryTabContent(
                    snapshot = snapshot,
                    filtered = filtered,
                    activeFilter = filter,
                    activeCount = activeCount,
                    disabledCount = disabledCount,
                    totalOverrides = totalOverrides,
                    importing = importing,
                    onFilterChange = { filter = it },
                    onGoImport = { activeTab = AppTab.IMPORT },
                    onPickZip = onPickZip,
                    onRescan = onRescan,
                    onToggle = onToggle,
                    onInspect = {
                        selectedMod = it
                        showDetailDialog.value = true
                    },
                )

                AppTab.IMPORT -> ImportTabContent(
                    modsDir = snapshot.modsDir,
                    importing = importing,
                    hasStorage = hasStorage,
                    onGrantStorage = onGrantStorage,
                    onPickZip = onPickZip,
                    onRescan = onRescan,
                )

                AppTab.SETTINGS -> SettingsTabContent(
                    snapshot = snapshot,
                    hasStorage = hasStorage,
                    activeCount = activeCount,
                    totalOverrides = totalOverrides,
                    onGrantStorage = onGrantStorage,
                    onRescan = onRescan,
                    onEnableAll = { onSetAll(true) },
                    onDisableAll = { onSetAll(false) },
                    onLaunchGame = onLaunchGame,
                )
            }
        }

        // Modern Floating Bottom Navigation Dock (always visible, thumb-first)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 10.dp)
                .clip(RoundedCornerShape(22.dp))
                .background(CardSurface)
                .border(1.dp, Hairline, RoundedCornerShape(22.dp))
                .padding(6.dp),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            AppTab.entries.forEach { tab ->
                val selected = activeTab == tab
                val bg by animateColorAsState(
                    targetValue = if (selected) CrimsonTint else Color.Transparent,
                    animationSpec = tween(220),
                    label = "navBg_${tab.name}",
                )
                val fg by animateColorAsState(
                    targetValue = if (selected) Color(0xFFFF6B68) else Muted,
                    animationSpec = tween(220),
                    label = "navFg_${tab.name}",
                )
                val badge = if (tab == AppTab.LIBRARY && snapshot.mods.isNotEmpty()) {
                    " ${snapshot.mods.size}"
                } else {
                    ""
                }
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(16.dp))
                        .background(bg)
                        .clickable { activeTab = tab }
                        .padding(vertical = 12.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(
                        text = "${tab.navLabel}$badge",
                        color = fg,
                        fontSize = 14.sp,
                        fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
                        maxLines = 1,
                    )
                }
            }
        }
    }

    // Mod Inspector Dialog
    val detail = selectedMod
    SuperDialog(
        show = showDetailDialog,
        title = detail?.name ?: "Mod Info",
        summary = if (detail != null) "v${detail.version}  •  ${detail.author}" else "",
        onDismissRequest = { showDetailDialog.value = false },
    ) {
        if (detail != null) {
            Column(modifier = Modifier.fillMaxWidth()) {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    colors = CardDefaults.defaultColors(color = AppBg),
                ) {
                    if (detail.description.isNotBlank()) {
                        BasicComponent(title = "About", summary = detail.description)
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    }
                    BasicComponent(title = "Folder", summary = detail.folder)
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    BasicComponent(title = "Entry Script", summary = if (detail.hasScript) detail.entry else "None")
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    BasicComponent(
                        title = "Load Priority",
                        summary = "Order ${detail.loadOrder}  •  ${detail.overrideCount} override file(s)",
                    )
                }
                Spacer(modifier = Modifier.height(14.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    TextButton(
                        text = "Delete",
                        onClick = {
                            showDetailDialog.value = false
                            showDeleteDialog.value = true
                        },
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColors(color = CrimsonTint, textColor = Color(0xFFFF8E8B)),
                    )
                    TextButton(
                        text = "Close",
                        onClick = { showDetailDialog.value = false },
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColors(color = Crimson, textColor = Color.White),
                    )
                }
            }
        }
    }

    // Confirm Delete Dialog
    SuperDialog(
        show = showDeleteDialog,
        title = "Delete Mod?",
        summary = if (detail != null) "Permanently remove \"${detail.name}\" from mc3dr/mods/?" else "",
        onDismissRequest = { showDeleteDialog.value = false },
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            TextButton(
                text = "Cancel",
                onClick = { showDeleteDialog.value = false },
                modifier = Modifier.weight(1f),
            )
            TextButton(
                text = "Delete",
                onClick = {
                    showDeleteDialog.value = false
                    selectedMod?.let(onDelete)
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.textButtonColors(color = CrimsonTint, textColor = Color(0xFFFF8E8B)),
            )
        }
    }
}

@Composable
private fun LibraryTabContent(
    snapshot: ModLibrarySnapshot,
    filtered: List<InstalledMod>,
    activeFilter: LibFilter,
    activeCount: Int,
    disabledCount: Int,
    totalOverrides: Int,
    importing: Boolean,
    onFilterChange: (LibFilter) -> Unit,
    onGoImport: () -> Unit,
    onPickZip: () -> Unit,
    onRescan: () -> Unit,
    onToggle: (String, Boolean) -> Unit,
    onInspect: (InstalledMod) -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        // Top-anchored Gradient Hero Banner (NEVER a stuck centered empty box!)
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(22.dp))
                .background(
                    Brush.linearGradient(
                        listOf(Color(0xFF471519), Color(0xFF1A1523), CardSurface),
                    ),
                )
                .border(1.dp, Color(0x28FF5A5F), RoundedCornerShape(22.dp))
                .padding(18.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = if (snapshot.mods.isEmpty()) "Ready for Mods" else "$activeCount Active • $totalOverrides Overrides",
                        color = Color.White,
                        fontSize = 18.sp,
                        fontWeight = FontWeight.Bold,
                    )
                    Spacer(modifier = Modifier.height(4.dp))
                    Text(
                        text = if (snapshot.mods.isEmpty()) {
                            "Import Lua 5.4 mods and asset packs as .zip files."
                        } else {
                            "${snapshot.mods.size} installed in mc3dr/mods/"
                        },
                        color = Color(0xFFD5DBE8),
                        fontSize = 13.sp,
                        lineHeight = 18.sp,
                    )
                    Spacer(modifier = Modifier.height(12.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(50))
                                .background(Crimson)
                                .clickable(enabled = !importing, onClick = onPickZip)
                                .padding(horizontal = 16.dp, vertical = 9.dp),
                        ) {
                            Text(
                                text = if (importing) "Importing..." else "+ Import .zip",
                                color = Color.White,
                                fontSize = 13.sp,
                                fontWeight = FontWeight.Bold,
                            )
                        }
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(50))
                                .background(Color(0x26FFFFFF))
                                .clickable(onClick = onRescan)
                                .padding(horizontal = 14.dp, vertical = 9.dp),
                        ) {
                            Text("Rescan", color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Medium)
                        }
                    }
                }
                Spacer(modifier = Modifier.width(12.dp))
                Image(
                    painter = painterResource(id = R.drawable.mods_brand_icon),
                    contentDescription = "MC3DR Mods emblem",
                    modifier = Modifier.size(72.dp),
                    contentScale = ContentScale.Fit,
                )
            }
        }

        if (snapshot.mods.isEmpty()) {
            // Clean top-to-bottom onboarding feed instead of a lonely centered card
            SmallTitle(text = "GETTING STARTED", insideMargin = PaddingValues(horizontal = 4.dp, vertical = 2.dp))
            Card(
                modifier = Modifier.fillMaxWidth(),
                colors = CardDefaults.defaultColors(color = CardSurface),
            ) {
                StepRow("1", "Prepare a mod .zip", "Must contain metadata.json plus main.lua (optional icon.png & override/).")
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                StepRow("2", "Import into library", "Tap + Import .zip above or open the Import tab to extract safely.")
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                StepRow("3", "Enable & Play", "Toggle mods anytime and tap Play in the top-right corner.")
            }

            SmallTitle(text = "QUICK ACTIONS", insideMargin = PaddingValues(horizontal = 4.dp, vertical = 2.dp))
            Card(
                modifier = Modifier.fillMaxWidth(),
                colors = CardDefaults.defaultColors(color = CardSurface),
            ) {
                SuperArrow(
                    title = "Open Import Guide",
                    summary = "View supported zip layouts and folder structure",
                    onClick = onGoImport,
                )
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                SuperArrow(
                    title = "Rescan Mods Folder",
                    summary = snapshot.modsDir,
                    onClick = onRescan,
                )
            }
        } else {
            // Filter Strip
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                FilterChipItem("All (${snapshot.mods.size})", activeFilter == LibFilter.ALL) {
                    onFilterChange(LibFilter.ALL)
                }
                FilterChipItem("Active ($activeCount)", activeFilter == LibFilter.ENABLED) {
                    onFilterChange(LibFilter.ENABLED)
                }
                FilterChipItem("Disabled ($disabledCount)", activeFilter == LibFilter.DISABLED) {
                    onFilterChange(LibFilter.DISABLED)
                }
            }

            // Full-width Installed Mod Feed
            if (filtered.isEmpty()) {
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    colors = CardDefaults.defaultColors(color = CardSurface),
                    insideMargin = PaddingValues(20.dp),
                ) {
                    Text("No mods in this filter.", color = Muted, fontSize = 14.sp)
                }
            } else {
                filtered.forEach { mod ->
                    InstalledModFeedCard(
                        mod = mod,
                        onToggle = { onToggle(mod.folder, it) },
                        onClick = { onInspect(mod) },
                    )
                }
            }
        }
        Spacer(modifier = Modifier.height(8.dp))
    }
}

@Composable
private fun ImportTabContent(
    modsDir: String,
    importing: Boolean,
    hasStorage: Boolean,
    onGrantStorage: () -> Unit,
    onPickZip: () -> Unit,
    onRescan: () -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        // Big Tactile Package Drop-Zone Card
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(22.dp))
                .background(CardSurface)
                .border(1.5.dp, Crimson.copy(alpha = 0.40f), RoundedCornerShape(22.dp))
                .clickable(enabled = !importing) {
                    if (hasStorage) onPickZip() else onGrantStorage()
                }
                .padding(24.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Box(
                modifier = Modifier
                    .size(58.dp)
                    .clip(CircleShape)
                    .background(CrimsonTint),
                contentAlignment = Alignment.Center,
            ) {
                Text("+", color = Color(0xFFFF6B68), fontSize = 30.sp, fontWeight = FontWeight.Bold)
            }
            Spacer(modifier = Modifier.height(14.dp))
            Text(
                text = if (importing) "Extracting Mod Package..." else "Select Mod Package (.zip)",
                color = Color.White,
                fontSize = 18.sp,
                fontWeight = FontWeight.Bold,
            )
            Spacer(modifier = Modifier.height(6.dp))
            Text(
                text = "Tap to browse storage and install automatically",
                color = Muted,
                fontSize = 13.sp,
            )
            Spacer(modifier = Modifier.height(16.dp))
            TextButton(
                text = if (!hasStorage) "Grant Access First" else if (importing) "Installing..." else "Browse .zip File",
                onClick = { if (hasStorage) onPickZip() else onGrantStorage() },
                modifier = Modifier.fillMaxWidth(),
                enabled = !importing,
                minHeight = 48.dp,
                colors = ButtonDefaults.textButtonColors(color = Crimson, textColor = Color.White),
            )
        }

        SmallTitle(text = "SUPPORTED PACKAGE FORMAT", insideMargin = PaddingValues(horizontal = 4.dp, vertical = 2.dp))
        Card(
            modifier = Modifier.fillMaxWidth(),
            colors = CardDefaults.defaultColors(color = CardSurface),
        ) {
            BasicComponent(title = "metadata.json (Required)", summary = "mod_name, description, author, version")
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            BasicComponent(title = "main.lua (Script Entry)", summary = "Runs in sandboxed Lua 5.4 (TypeScript compiles to main.lua)")
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            BasicComponent(title = "icon.png (Optional)", summary = "Displayed as the mod thumbnail in your library")
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            BasicComponent(title = "override/ (Optional)", summary = "Replaces disc assets on D:\\ without editing the ISO")
        }

        SmallTitle(text = "DESTINATION", insideMargin = PaddingValues(horizontal = 4.dp, vertical = 2.dp))
        Card(
            modifier = Modifier.fillMaxWidth(),
            colors = CardDefaults.defaultColors(color = CardSurface),
        ) {
            SuperArrow(
                title = "Mods Storage Folder",
                summary = "$modsDir\nTap to rescan after copying manually.",
                rightText = "Rescan",
                onClick = onRescan,
            )
        }
        Spacer(modifier = Modifier.height(8.dp))
    }
}

@Composable
private fun SettingsTabContent(
    snapshot: ModLibrarySnapshot,
    hasStorage: Boolean,
    activeCount: Int,
    totalOverrides: Int,
    onGrantStorage: () -> Unit,
    onRescan: () -> Unit,
    onEnableAll: () -> Unit,
    onDisableAll: () -> Unit,
    onLaunchGame: () -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        SmallTitle(text = "BULK ACTIONS", insideMargin = PaddingValues(horizontal = 4.dp, vertical = 2.dp))
        Card(
            modifier = Modifier.fillMaxWidth(),
            colors = CardDefaults.defaultColors(color = CardSurface),
        ) {
            SuperArrow(
                title = "Enable All Mods",
                summary = "$activeCount of ${snapshot.mods.size} currently active",
                enabled = snapshot.mods.isNotEmpty(),
                onClick = onEnableAll,
            )
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            SuperArrow(
                title = "Disable All Mods",
                summary = "Marks all installed mods with .disabled",
                enabled = snapshot.mods.isNotEmpty(),
                onClick = onDisableAll,
            )
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            SuperArrow(
                title = "Rescan Library",
                summary = "Reload metadata.json, icons, and override counts",
                onClick = onRescan,
            )
        }

        SmallTitle(text = "STORAGE & RUNTIME", insideMargin = PaddingValues(horizontal = 4.dp, vertical = 2.dp))
        Card(
            modifier = Modifier.fillMaxWidth(),
            colors = CardDefaults.defaultColors(color = CardSurface),
        ) {
            SuperArrow(
                title = "All Files Access",
                summary = if (hasStorage) "Granted — full access to mc3dr/mods/" else "Required to manage mods",
                rightText = if (hasStorage) "OK" else "Grant",
                onClick = onGrantStorage,
            )
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            BasicComponent(title = "Mods Directory", summary = snapshot.modsDir)
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            BasicComponent(title = "Active Asset Overrides", summary = "$totalOverrides file(s) mapped to D:\\")
            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            BasicComponent(title = "Scripting Runtime", summary = "Lua 5.4.7 Sandbox (TypeScript compiles AOT via mc3dr CLI)")
        }

        TextButton(
            text = "Launch MC3D Remix",
            onClick = onLaunchGame,
            modifier = Modifier.fillMaxWidth(),
            minHeight = 50.dp,
            colors = ButtonDefaults.textButtonColors(color = Crimson, textColor = Color.White),
        )
        Spacer(modifier = Modifier.height(8.dp))
    }
}

@Composable
private fun StepRow(number: String, title: String, subtitle: String) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            modifier = Modifier
                .size(30.dp)
                .clip(CircleShape)
                .background(CrimsonTint),
            contentAlignment = Alignment.Center,
        ) {
            Text(number, color = Color(0xFFFF7A77), fontSize = 13.sp, fontWeight = FontWeight.Bold)
        }
        Spacer(modifier = Modifier.width(12.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(title, color = Color.White, fontSize = 15.sp, fontWeight = FontWeight.SemiBold)
            Spacer(modifier = Modifier.height(2.dp))
            Text(subtitle, color = Muted, fontSize = 12.sp, lineHeight = 17.sp)
        }
    }
}

@Composable
private fun FilterChipItem(text: String, selected: Boolean, onClick: () -> Unit) {
    val bg by animateColorAsState(if (selected) Crimson else SurfaceRaised, tween(200), label = "chipBg")
    val fg by animateColorAsState(if (selected) Color.White else Muted, tween(200), label = "chipFg")
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(50))
            .background(bg)
            .border(1.dp, if (selected) Color.Transparent else Hairline, RoundedCornerShape(50))
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 7.dp),
    ) {
        Text(text, color = fg, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
    }
}

@Composable
private fun InstalledModFeedCard(
    mod: InstalledMod,
    onToggle: (Boolean) -> Unit,
    onClick: () -> Unit,
) {
    val alpha by animateFloatAsState(if (mod.enabled) 1f else 0.55f, tween(220), label = "cardAlpha")
    val iconBitmap = remember(mod.iconPath) { ModLibrary.decodeIcon(mod.iconPath) }
    val monogram = remember(mod.name) {
        val parts = mod.name.trim().split(Regex("\\s+")).filter { it.isNotEmpty() }
        when {
            parts.isEmpty() -> "M"
            parts.size == 1 -> parts[0].take(2).uppercase()
            else -> "${parts[0].first()}${parts[1].first()}".uppercase()
        }
    }

    Card(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick),
        colors = CardDefaults.defaultColors(color = CardSurface),
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 14.dp, top = 12.dp, end = 4.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(
                    modifier = Modifier
                        .size(52.dp)
                        .alpha(alpha)
                        .clip(RoundedCornerShape(14.dp))
                        .background(Brush.linearGradient(listOf(Color(0xFF33181C), SurfaceRaised)))
                        .border(1.dp, Hairline, RoundedCornerShape(14.dp)),
                    contentAlignment = Alignment.Center,
                ) {
                    if (iconBitmap != null) {
                        Image(
                            bitmap = iconBitmap,
                            contentDescription = "${mod.name} icon",
                            contentScale = ContentScale.Crop,
                            modifier = Modifier.fillMaxSize(),
                        )
                    } else {
                        Text(monogram, color = Color.White, fontSize = 17.sp, fontWeight = FontWeight.Bold)
                    }
                }
                Spacer(modifier = Modifier.width(12.dp))
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .alpha(alpha),
                ) {
                    SuperSwitch(
                        checked = mod.enabled,
                        onCheckedChange = onToggle,
                        title = mod.name,
                        summary = buildString {
                            append("v").append(mod.version).append("  •  ").append(mod.author)
                            if (mod.description.isNotBlank()) append('\n').append(mod.description)
                        },
                    )
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 14.dp, end = 14.dp, bottom = 12.dp)
                    .alpha(alpha),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(
                    modifier = Modifier
                        .weight(1f)
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    if (mod.hasScript) TagPill("Lua", Color(0xFF24204A), Color(0xFFAAB4FF))
                    if (mod.overrideCount > 0) {
                        val txt = if (mod.overrideCount == 1) "1 override" else "${mod.overrideCount} overrides"
                        TagPill(txt, GreenTint, Green)
                    }
                    TagPill("Order ${mod.loadOrder}", BlueTint, Blue)
                }
                Spacer(modifier = Modifier.width(8.dp))
                Text("Details ›", color = Muted, fontSize = 12.sp, fontWeight = FontWeight.Medium, maxLines = 1)
            }
        }
    }
}

@Composable
private fun TagPill(text: String, bg: Color, fg: Color) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(50))
            .background(bg)
            .padding(horizontal = 9.dp, vertical = 3.dp),
    ) {
        Text(
            text = text,
            color = fg,
            fontSize = 11.sp,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
    }
}
