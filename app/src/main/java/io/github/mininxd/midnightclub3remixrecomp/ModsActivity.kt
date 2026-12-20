package io.github.mininxd.midnightclub3remixrecomp

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.BitmapFactory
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
import androidx.compose.animation.scaleIn
import androidx.compose.animation.shrinkVertically
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.displayCutoutPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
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
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONObject
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.CardDefaults
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import java.io.File
import java.nio.charset.StandardCharsets

private val BgObsidian = Color(0xFF0A0C11)
private val SurfaceElevated = Color(0xFF141821)
private val SurfaceSubtle = Color(0xFF1B202C)
private val BorderSubtle = Color(0x1AFFFFFF)
private val AccentCrimson = Color(0xFFE53935)
private val AccentCrimsonSoft = Color(0xFF3A1618)
private val AccentEmerald = Color(0xFF5CE69A)
private val AccentEmeraldSoft = Color(0xFF163526)
private val AccentAmber = Color(0xFFFFCA58)
private val AccentAmberSoft = Color(0xFF3B2B10)
private val AccentBlue = Color(0xFF8AB8FF)
private val AccentBlueSoft = Color(0xFF1A2B45)
private val TextMuted = Color(0xFF9AA3B5)

private enum class ModsFilter(val label: String) {
    ALL("All"),
    ACTIVE("Active"),
    OFF("Off"),
}

private enum class ScreenMode {
    PERMISSION,
    EMPTY,
    LIBRARY,
}

@Immutable
private data class InstalledModUi(
    val folder: String,
    val path: String,
    val modName: String,
    val description: String,
    val author: String,
    val version: String,
    val entry: String,
    val loadOrder: Int,
    val enabled: Boolean,
    val hasScript: Boolean,
    val overrideCount: Int,
    val iconPath: String,
)

@Immutable
private data class ModsManagerState(
    val modsDir: String = "/storage/emulated/0/mc3dr/mods",
    val mods: List<InstalledModUi> = emptyList(),
)

private fun resolveModsDirectory(activity: ComponentActivity): File {
    val ext = File(Environment.getExternalStorageDirectory(), "${MC3DActivity.SHARED}/mods")
    if ((ext.exists() || ext.mkdirs()) && ext.canRead()) return ext
    val sd = File("/sdcard/${MC3DActivity.SHARED}/mods")
    if ((sd.exists() || sd.mkdirs()) && sd.canRead()) return sd
    val own = activity.getExternalFilesDir(null)
    if (own != null) return File(own, "mods").apply { mkdirs() }
    return File(activity.filesDir, "mods").apply { mkdirs() }
}

private fun countRegularFiles(dir: File): Int {
    if (!dir.isDirectory) return 0
    var count = 0
    dir.walkTopDown().forEach { if (it.isFile) count++ }
    return count
}

private fun scanInstalledMods(activity: ComponentActivity): ModsManagerState {
    val root = resolveModsDirectory(activity)
    if (!root.exists()) root.mkdirs()
    val items = ArrayList<InstalledModUi>()
    val dirs = root.listFiles()?.filter { it.isDirectory && !it.name.startsWith(".") } ?: emptyList()

    for (dir in dirs) {
        val manifest = File(dir, "metadata.json")
        if (!manifest.isFile || manifest.length() <= 0L || manifest.length() > 256 * 1024L) continue
        val obj = try {
            JSONObject(manifest.readText(StandardCharsets.UTF_8))
        } catch (_: Throwable) {
            continue
        }

        val entryRaw = obj.optString("entry", "main.lua").ifBlank { "main.lua" }
        val entrySafe = if (!entryRaw.contains("..") && !entryRaw.startsWith("/") && !entryRaw.contains(":")) {
            entryRaw
        } else {
            "main.lua"
        }
        val iconFile = File(dir, "icon.png")
        val scriptFile = File(dir, entrySafe)
        val disabledFile = File(dir, ".disabled")
        val overrideDir = File(dir, "override")

        items.add(
            InstalledModUi(
                folder = dir.name,
                path = dir.absolutePath,
                modName = obj.optString("mod_name", dir.name).ifBlank { dir.name },
                description = obj.optString("description", ""),
                author = obj.optString("author", "Unknown").ifBlank { "Unknown" },
                version = obj.optString("version", "1.0.0").ifBlank { "1.0.0" },
                entry = entrySafe,
                loadOrder = obj.optInt("load_order", 100),
                enabled = !disabledFile.exists(),
                hasScript = scriptFile.isFile,
                overrideCount = countRegularFiles(overrideDir),
                iconPath = if (iconFile.isFile) iconFile.absolutePath else "",
            ),
        )
    }

    items.sortWith(compareBy<InstalledModUi> { it.loadOrder }.thenBy { it.modName.lowercase() })
    return ModsManagerState(modsDir = root.absolutePath, mods = items)
}

private fun toggleModEnabled(modsDir: String, folder: String, enabled: Boolean): Boolean {
    if (folder.isBlank() || folder.contains("/") || folder.contains("\\") || folder == "." || folder == "..") {
        return false
    }
    val dir = File(modsDir, folder)
    if (!dir.isDirectory) return false
    val marker = File(dir, ".disabled")
    return try {
        if (enabled) {
            if (marker.exists()) marker.delete() else true
        } else {
            marker.writeText("disabled\n", StandardCharsets.UTF_8)
            true
        }
    } catch (_: Throwable) {
        false
    }
}

private fun deleteModDirectory(modsDir: String, folder: String): Boolean {
    if (folder.isBlank() || folder.contains("/") || folder.contains("\\") || folder == "." || folder == "..") {
        return false
    }
    val dir = File(modsDir, folder)
    return if (dir.isDirectory) dir.deleteRecursively() else false
}

private fun loadModIcon(path: String): ImageBitmap? {
    if (path.isBlank()) return null
    return try {
        val f = File(path)
        if (!f.isFile || !f.canRead() || f.length() <= 0L) return null
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(f.absolutePath, bounds)
        val maxDim = maxOf(bounds.outWidth, bounds.outHeight)
        if (maxDim <= 0) return null
        var sample = 1
        while (maxDim / sample > 192) sample *= 2
        val opts = BitmapFactory.Options().apply { inSampleSize = sample }
        BitmapFactory.decodeFile(f.absolutePath, opts)?.asImageBitmap()
    } catch (_: Throwable) {
        null
    }
}

private fun monogramFor(name: String): String {
    val parts = name.trim().split(Regex("\\s+")).filter { it.isNotEmpty() }
    return when {
        parts.isEmpty() -> "M"
        parts.size == 1 -> parts[0].take(2).uppercase()
        else -> "${parts[0].first()}${parts[1].first()}".uppercase()
    }
}

// Dedicated standalone launcher activity ("MC3DR Mods") shipped inside the same APK
// with its own transparent emblem icon, label, and taskAffinity.
class ModsActivity : ComponentActivity() {

    private val state = mutableStateOf(ModsManagerState())
    private val hasAccess = mutableStateOf(true)
    private val installing = mutableStateOf(false)
    private val pendingChanges = mutableStateOf(false)
    private val notice = mutableStateOf("")
    private val noticeOk = mutableStateOf(true)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        refreshAccessAndMods()

        setContent {
            MiuixTheme(colors = darkColorScheme()) {
                val pickZipLauncher = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri: Uri? ->
                    if (uri == null) {
                        installing.value = false
                        return@rememberLauncherForActivityResult
                    }
                    installing.value = true
                    notice.value = ""
                    ModInstaller.importFromUri(this, uri) { ok, message ->
                        installing.value = false
                        noticeOk.value = ok
                        notice.value = message
                        if (ok) pendingChanges.value = true
                        refreshAccessAndMods()
                    }
                }

                ModsManagerScreen(
                    managerState = state.value,
                    storageAllowed = hasAccess.value,
                    installing = installing.value,
                    pendingChanges = pendingChanges.value,
                    notice = notice.value,
                    noticeOk = noticeOk.value,
                    onDismissNotice = { notice.value = "" },
                    onGrantStorage = { requestStorageAccess() },
                    onImportZip = {
                        installing.value = true
                        notice.value = ""
                        try {
                            pickZipLauncher.launch(
                                arrayOf(
                                    "application/zip",
                                    "application/x-zip-compressed",
                                    "application/octet-stream",
                                    "*/*",
                                ),
                            )
                        } catch (t: Throwable) {
                            installing.value = false
                            noticeOk.value = false
                            notice.value = "Could not open file picker: ${t.message}"
                        }
                    },
                    onRefresh = {
                        refreshAccessAndMods()
                        noticeOk.value = true
                        notice.value = "Library synced (${state.value.mods.size} mod${if (state.value.mods.size == 1) "" else "s"})."
                    },
                    onToggleMod = { folder, enabled ->
                        if (toggleModEnabled(state.value.modsDir, folder, enabled)) {
                            pendingChanges.value = true
                        }
                        refreshAccessAndMods()
                    },
                    onDeleteMod = { mod ->
                        val ok = deleteModDirectory(state.value.modsDir, mod.folder)
                        noticeOk.value = ok
                        notice.value = if (ok) "Removed \"${mod.modName}\"." else "Could not remove \"${mod.modName}\"."
                        if (ok) pendingChanges.value = true
                        refreshAccessAndMods()
                    },
                    onLaunchGame = {
                        pendingChanges.value = false
                        launchMainGame()
                    },
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        refreshAccessAndMods()
    }

    private fun checkStorageAccess(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Environment.isExternalStorageManager()
        } else {
            checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
        }
    }

    private fun requestStorageAccess() {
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
                0x7101,
            )
        }
    }

    private fun refreshAccessAndMods() {
        hasAccess.value = checkStorageAccess()
        state.value = scanInstalledMods(this)
    }

    private fun launchMainGame() {
        startActivity(
            Intent(this, MC3DActivity::class.java).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
            },
        )
    }
}

@Composable
private fun StatTile(
    label: String,
    value: String,
    accent: Color,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(14.dp))
            .background(SurfaceSubtle)
            .border(1.dp, BorderSubtle, RoundedCornerShape(14.dp))
            .padding(horizontal = 12.dp, vertical = 10.dp),
        horizontalAlignment = Alignment.Start,
    ) {
        Text(
            text = value,
            color = accent,
            fontSize = 20.sp,
            fontWeight = FontWeight.Bold,
            maxLines = 1,
        )
        Spacer(modifier = Modifier.height(2.dp))
        Text(
            text = label,
            color = TextMuted,
            fontSize = 11.sp,
            fontWeight = FontWeight.Medium,
            maxLines = 1,
        )
    }
}

@Composable
private fun ModBadge(text: String, bg: Color, fg: Color) {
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
        )
    }
}

@Composable
private fun FilterPill(
    label: String,
    count: Int,
    selected: Boolean,
    onClick: () -> Unit,
) {
    val bg by animateColorAsState(
        targetValue = if (selected) AccentCrimson else SurfaceSubtle,
        animationSpec = tween(220, easing = FastOutSlowInEasing),
        label = "filterBg",
    )
    val fg by animateColorAsState(
        targetValue = if (selected) Color.White else TextMuted,
        animationSpec = tween(220, easing = FastOutSlowInEasing),
        label = "filterFg",
    )
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(50))
            .background(bg)
            .border(1.dp, if (selected) Color.Transparent else BorderSubtle, RoundedCornerShape(50))
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 7.dp),
    ) {
        Text(
            text = "$label ($count)",
            color = fg,
            fontSize = 12.sp,
            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
            maxLines = 1,
        )
    }
}

@Composable
private fun ModAvatar(mod: InstalledModUi, enabledAlpha: Float) {
    val iconBitmap = remember(mod.iconPath) { loadModIcon(mod.iconPath) }
    Box(
        modifier = Modifier
            .size(52.dp)
            .alpha(enabledAlpha)
            .clip(RoundedCornerShape(14.dp))
            .background(
                Brush.linearGradient(
                    listOf(Color(0xFF281920), Color(0xFF172236)),
                ),
            )
            .border(1.dp, BorderSubtle, RoundedCornerShape(14.dp)),
        contentAlignment = Alignment.Center,
    ) {
        if (iconBitmap != null) {
            Image(
                bitmap = iconBitmap,
                contentDescription = "${mod.modName} icon",
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize(),
            )
        } else {
            Text(
                text = monogramFor(mod.modName),
                color = Color(0xFFE6ECF7),
                fontSize = 17.sp,
                fontWeight = FontWeight.Bold,
            )
        }
    }
}

@Composable
private fun ModCardRow(
    mod: InstalledModUi,
    onToggle: (Boolean) -> Unit,
    onOpenDetails: () -> Unit,
) {
    val contentAlpha by animateFloatAsState(
        targetValue = if (mod.enabled) 1f else 0.56f,
        animationSpec = tween(220, easing = FastOutSlowInEasing),
        label = "modAlpha",
    )

    Card(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onOpenDetails),
        colors = CardDefaults.defaultColors(color = SurfaceElevated),
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 14.dp, top = 12.dp, end = 4.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                ModAvatar(mod = mod, enabledAlpha = contentAlpha)
                Spacer(modifier = Modifier.width(12.dp))
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .alpha(contentAlpha),
                ) {
                    SuperSwitch(
                        checked = mod.enabled,
                        onCheckedChange = onToggle,
                        title = mod.modName,
                        summary = buildString {
                            append("v").append(mod.version).append("  •  ").append(mod.author)
                            if (mod.description.isNotBlank()) {
                                append('\n').append(mod.description)
                            }
                        },
                    )
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 14.dp, end = 14.dp, bottom = 12.dp)
                    .alpha(contentAlpha),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(
                    modifier = Modifier
                        .weight(1f)
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    if (mod.hasScript) {
                        ModBadge("Lua", Color(0xFF25204D), Color(0xFFAAB4FF))
                    }
                    if (mod.overrideCount > 0) {
                        val lbl = if (mod.overrideCount == 1) "1 override" else "${mod.overrideCount} overrides"
                        ModBadge(lbl, AccentEmeraldSoft, AccentEmerald)
                    }
                    ModBadge(mod.folder, Color(0x14FFFFFF), Color(0xFFC8D0DE))
                }
                Spacer(modifier = Modifier.width(10.dp))
                Text(
                    text = "Details ›",
                    color = TextMuted,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                )
            }
        }
    }
}

@Composable
private fun ModsManagerScreen(
    managerState: ModsManagerState,
    storageAllowed: Boolean,
    installing: Boolean,
    pendingChanges: Boolean,
    notice: String,
    noticeOk: Boolean,
    onDismissNotice: () -> Unit,
    onGrantStorage: () -> Unit,
    onImportZip: () -> Unit,
    onRefresh: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onDeleteMod: (InstalledModUi) -> Unit,
    onLaunchGame: () -> Unit,
) {
    var activeFilter by remember { mutableStateOf(ModsFilter.ALL) }
    val detailTarget = remember { mutableStateOf<InstalledModUi?>(null) }
    val showDetailDialog = remember { mutableStateOf(false) }
    val showDeleteDialog = remember { mutableStateOf(false) }

    val totalCount = managerState.mods.size
    val activeCount = managerState.mods.count { it.enabled }
    val offCount = totalCount - activeCount
    val overrideTotal = managerState.mods.filter { it.enabled }.sumOf { it.overrideCount }

    val screenMode = when {
        !storageAllowed -> ScreenMode.PERMISSION
        totalCount == 0 -> ScreenMode.EMPTY
        else -> ScreenMode.LIBRARY
    }

    val filteredMods = remember(managerState.mods, activeFilter) {
        when (activeFilter) {
            ModsFilter.ALL -> managerState.mods
            ModsFilter.ACTIVE -> managerState.mods.filter { it.enabled }
            ModsFilter.OFF -> managerState.mods.filter { !it.enabled }
        }
    }

    val pillBg by animateColorAsState(
        targetValue = when {
            !storageAllowed -> AccentCrimsonSoft
            pendingChanges -> AccentAmberSoft
            activeCount > 0 -> AccentEmeraldSoft
            else -> AccentBlueSoft
        },
        animationSpec = tween(250),
        label = "pillBg",
    )
    val pillFg by animateColorAsState(
        targetValue = when {
            !storageAllowed -> Color(0xFFFF8A80)
            pendingChanges -> AccentAmber
            activeCount > 0 -> AccentEmerald
            else -> AccentBlue
        },
        animationSpec = tween(250),
        label = "pillFg",
    )
    val pillLabel = when {
        !storageAllowed -> "Access Needed"
        pendingChanges -> "Unsaved"
        activeCount > 0 -> "$activeCount Active"
        totalCount > 0 -> "$totalCount Off"
        else -> "Ready"
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(
                Brush.verticalGradient(
                    listOf(Color(0xFF141016), BgObsidian, Color(0xFF090B10)),
                ),
            ),
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .systemBarsPadding()
                .displayCutoutPadding(),
        ) {
            // Custom fluid brand header bar
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 18.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Image(
                        painter = painterResource(id = R.drawable.mods_brand_icon),
                        contentDescription = "MC3DR Mods logo",
                        modifier = Modifier.size(38.dp),
                        contentScale = ContentScale.Fit,
                    )
                    Spacer(modifier = Modifier.width(12.dp))
                    Column {
                        Text(
                            text = "MC3DR Mods",
                            color = Color.White,
                            fontSize = 19.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1,
                        )
                        Text(
                            text = if (totalCount == 0) "Mod Manager" else "$totalCount installed",
                            color = TextMuted,
                            fontSize = 12.sp,
                            maxLines = 1,
                        )
                    }
                }

                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(50))
                            .background(pillBg)
                            .padding(horizontal = 11.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(7.dp)
                                .clip(CircleShape)
                                .background(pillFg),
                        )
                        Text(
                            text = pillLabel,
                            color = pillFg,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.SemiBold,
                            maxLines = 1,
                        )
                    }
                    if (storageAllowed) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(50))
                                .background(SurfaceSubtle)
                                .border(1.dp, BorderSubtle, RoundedCornerShape(50))
                                .clickable(enabled = !installing, onClick = onRefresh)
                                .padding(horizontal = 12.dp, vertical = 6.dp),
                        ) {
                            Text(
                                text = "Sync",
                                color = Color(0xFFDCE3EF),
                                fontSize = 12.sp,
                                fontWeight = FontWeight.Medium,
                                maxLines = 1,
                            )
                        }
                    }
                }
            }

            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f),
            ) {
                // Smooth sliding status banner (import success / error / sync feedback)
                AnimatedVisibility(
                    visible = notice.isNotBlank(),
                    enter = fadeIn(tween(200)) + expandVertically(tween(240)),
                    exit = fadeOut(tween(180)) + shrinkVertically(tween(220)),
                ) {
                    val bannerBg = if (noticeOk) AccentEmeraldSoft else AccentCrimsonSoft
                    val bannerFg = if (noticeOk) AccentEmerald else Color(0xFFFF8A80)
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 16.dp, vertical = 4.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(bannerBg)
                            .border(1.dp, bannerFg.copy(alpha = 0.28f), RoundedCornerShape(14.dp))
                            .clickable(onClick = onDismissNotice)
                            .padding(horizontal = 14.dp, vertical = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = notice,
                            color = bannerFg,
                            fontSize = 13.sp,
                            lineHeight = 18.sp,
                            modifier = Modifier.weight(1f),
                        )
                        Spacer(modifier = Modifier.width(10.dp))
                        Text(
                            text = "Dismiss",
                            color = bannerFg.copy(alpha = 0.8f),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                    }
                }

                AnimatedContent(
                    targetState = screenMode,
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f),
                    transitionSpec = {
                        (fadeIn(tween(260)) + scaleIn(initialScale = 0.97f, animationSpec = tween(260))) togetherWith
                            fadeOut(tween(180))
                    },
                    label = "screenMode",
                ) { mode ->
                    when (mode) {
                        ScreenMode.PERMISSION -> {
                            Box(
                                modifier = Modifier
                                    .fillMaxSize()
                                    .padding(24.dp),
                                contentAlignment = Alignment.Center,
                            ) {
                                Card(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .widthIn(max = 440.dp),
                                    colors = CardDefaults.defaultColors(color = SurfaceElevated),
                                    insideMargin = PaddingValues(26.dp),
                                ) {
                                    Column(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                    ) {
                                        Image(
                                            painter = painterResource(id = R.drawable.mods_brand_icon),
                                            contentDescription = "MC3DR Mods logo",
                                            modifier = Modifier.size(74.dp),
                                            contentScale = ContentScale.Fit,
                                        )
                                        Spacer(modifier = Modifier.height(14.dp))
                                        Text(
                                            text = "Storage Access Needed",
                                            color = Color.White,
                                            fontSize = 21.sp,
                                            fontWeight = FontWeight.Bold,
                                            textAlign = TextAlign.Center,
                                        )
                                        Spacer(modifier = Modifier.height(8.dp))
                                        Text(
                                            text = "Grant All Files Access so MC3DR Mods can install and manage packages inside mc3dr/mods/.",
                                            color = TextMuted,
                                            fontSize = 14.sp,
                                            lineHeight = 20.sp,
                                            textAlign = TextAlign.Center,
                                        )
                                        Spacer(modifier = Modifier.height(22.dp))
                                        TextButton(
                                            text = "Grant Storage Access",
                                            onClick = onGrantStorage,
                                            modifier = Modifier.fillMaxWidth(),
                                            minHeight = 50.dp,
                                            colors = ButtonDefaults.textButtonColors(color = AccentCrimson, textColor = Color.White),
                                        )
                                    }
                                }
                            }
                        }

                        ScreenMode.EMPTY -> {
                            // Single centered hero import view when no mods are installed
                            Box(
                                modifier = Modifier
                                    .fillMaxSize()
                                    .padding(horizontal = 24.dp, vertical = 14.dp),
                                contentAlignment = Alignment.Center,
                            ) {
                                Card(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .widthIn(max = 460.dp),
                                    colors = CardDefaults.defaultColors(color = SurfaceElevated),
                                    insideMargin = PaddingValues(28.dp),
                                ) {
                                    Column(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                    ) {
                                        Image(
                                            painter = painterResource(id = R.drawable.mods_brand_icon),
                                            contentDescription = "MC3DR Mods logo",
                                            modifier = Modifier.size(86.dp),
                                            contentScale = ContentScale.Fit,
                                        )
                                        Spacer(modifier = Modifier.height(14.dp))
                                        Text(
                                            text = "Your Mod Library is Empty",
                                            color = Color.White,
                                            fontSize = 22.sp,
                                            fontWeight = FontWeight.Bold,
                                            textAlign = TextAlign.Center,
                                        )
                                        Spacer(modifier = Modifier.height(8.dp))
                                        Text(
                                            text = "Import a .zip containing metadata.json and main.lua (optional icon.png & override/).",
                                            color = TextMuted,
                                            fontSize = 14.sp,
                                            lineHeight = 21.sp,
                                            textAlign = TextAlign.Center,
                                        )
                                        Spacer(modifier = Modifier.height(10.dp))
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(50))
                                                .background(SurfaceSubtle)
                                                .padding(horizontal = 12.dp, vertical = 5.dp),
                                        ) {
                                            Text(
                                                text = managerState.modsDir,
                                                color = AccentBlue,
                                                fontSize = 11.sp,
                                                maxLines = 1,
                                                overflow = TextOverflow.Ellipsis,
                                            )
                                        }
                                        Spacer(modifier = Modifier.height(22.dp))
                                        TextButton(
                                            text = if (installing) "Importing..." else "Import Mod (.zip)",
                                            onClick = onImportZip,
                                            modifier = Modifier.fillMaxWidth(),
                                            enabled = !installing,
                                            minHeight = 52.dp,
                                            colors = ButtonDefaults.textButtonColors(color = AccentCrimson, textColor = Color.White),
                                        )
                                        Spacer(modifier = Modifier.height(10.dp))
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                                        ) {
                                            TextButton(
                                                text = "Rescan",
                                                onClick = onRefresh,
                                                modifier = Modifier.weight(1f),
                                                enabled = !installing,
                                                minHeight = 44.dp,
                                            )
                                            TextButton(
                                                text = "Launch Game",
                                                onClick = onLaunchGame,
                                                modifier = Modifier.weight(1f),
                                                enabled = !installing,
                                                minHeight = 44.dp,
                                            )
                                        }
                                    }
                                }
                            }
                        }

                        ScreenMode.LIBRARY -> {
                            val railActions: @Composable (Modifier) -> Unit = { railMod ->
                                Column(
                                    modifier = railMod,
                                    verticalArrangement = Arrangement.spacedBy(12.dp),
                                ) {
                                    // Live compact stats row
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    ) {
                                        StatTile("Active", activeCount.toString(), AccentEmerald, Modifier.weight(1f))
                                        StatTile("Off", offCount.toString(), TextMuted, Modifier.weight(1f))
                                        StatTile("Assets", overrideTotal.toString(), AccentBlue, Modifier.weight(1f))
                                    }

                                    Card(
                                        modifier = Modifier.fillMaxWidth(),
                                        colors = CardDefaults.defaultColors(color = SurfaceElevated),
                                        insideMargin = PaddingValues(14.dp),
                                    ) {
                                        TextButton(
                                            text = if (installing) "Importing..." else "Import Mod (.zip)",
                                            onClick = onImportZip,
                                            modifier = Modifier.fillMaxWidth(),
                                            enabled = !installing,
                                            minHeight = 50.dp,
                                            colors = ButtonDefaults.textButtonColors(color = AccentCrimson, textColor = Color.White),
                                        )
                                        Spacer(modifier = Modifier.height(10.dp))
                                        TextButton(
                                            text = if (pendingChanges) "Save & Launch *" else "Launch Game",
                                            onClick = onLaunchGame,
                                            modifier = Modifier.fillMaxWidth(),
                                            enabled = !installing,
                                            minHeight = 48.dp,
                                            colors = if (pendingChanges) {
                                                ButtonDefaults.textButtonColors(
                                                    color = AccentAmberSoft,
                                                    textColor = AccentAmber,
                                                )
                                            } else {
                                                ButtonDefaults.textButtonColors()
                                            },
                                        )
                                        AnimatedVisibility(
                                            visible = pendingChanges,
                                            enter = fadeIn(tween(180)) + expandVertically(tween(200)),
                                            exit = fadeOut(tween(160)) + shrinkVertically(tween(180)),
                                        ) {
                                            Text(
                                                text = "Changes pending — launch game to reload active mods.",
                                                color = AccentAmber,
                                                fontSize = 12.sp,
                                                lineHeight = 16.sp,
                                                modifier = Modifier.padding(top = 10.dp),
                                            )
                                        }
                                    }

                                    Text(
                                        text = managerState.modsDir,
                                        color = TextMuted,
                                        fontSize = 11.sp,
                                        lineHeight = 15.sp,
                                        modifier = Modifier.padding(horizontal = 4.dp),
                                    )
                                }
                            }

                            val libraryList: @Composable (Modifier) -> Unit = { listMod ->
                                Column(
                                    modifier = listMod,
                                    verticalArrangement = Arrangement.spacedBy(10.dp),
                                ) {
                                    // Dynamic filter bar appears smoothly once 2+ mods are installed
                                    AnimatedVisibility(
                                        visible = totalCount >= 2,
                                        enter = fadeIn(tween(220)) + slideInVertically(tween(220)) { -it / 2 },
                                        exit = fadeOut(tween(160)) + slideOutVertically(tween(160)) { -it / 2 },
                                    ) {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .horizontalScroll(rememberScrollState()),
                                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                                        ) {
                                            FilterPill(ModsFilter.ALL.label, totalCount, activeFilter == ModsFilter.ALL) {
                                                activeFilter = ModsFilter.ALL
                                            }
                                            FilterPill(ModsFilter.ACTIVE.label, activeCount, activeFilter == ModsFilter.ACTIVE) {
                                                activeFilter = ModsFilter.ACTIVE
                                            }
                                            FilterPill(ModsFilter.OFF.label, offCount, activeFilter == ModsFilter.OFF) {
                                                activeFilter = ModsFilter.OFF
                                            }
                                        }
                                    }

                                    SmallTitle(
                                        text = "INSTALLED MODS",
                                        insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
                                    )

                                    if (filteredMods.isEmpty()) {
                                        Card(
                                            modifier = Modifier.fillMaxWidth(),
                                            colors = CardDefaults.defaultColors(color = SurfaceElevated),
                                            insideMargin = PaddingValues(20.dp),
                                        ) {
                                            Text(
                                                text = "No mods match this filter.",
                                                color = TextMuted,
                                                fontSize = 14.sp,
                                            )
                                        }
                                    } else {
                                        filteredMods.forEach { mod ->
                                            ModCardRow(
                                                mod = mod,
                                                onToggle = { onToggleMod(mod.folder, it) },
                                                onOpenDetails = {
                                                    detailTarget.value = mod
                                                    showDetailDialog.value = true
                                                },
                                            )
                                        }
                                    }
                                    Spacer(modifier = Modifier.height(12.dp))
                                }
                            }

                            BoxWithConstraints(
                                modifier = Modifier
                                    .fillMaxSize()
                                    .padding(horizontal = 16.dp),
                            ) {
                                if (maxWidth >= 600.dp) {
                                    // Landscape: Left 30% action rail, Right 70% installed mod library
                                    Row(
                                        modifier = Modifier.fillMaxSize(),
                                        horizontalArrangement = Arrangement.spacedBy(16.dp),
                                    ) {
                                        railActions(
                                            Modifier
                                                .weight(0.30f)
                                                .fillMaxHeight()
                                                .verticalScroll(rememberScrollState()),
                                        )
                                        libraryList(
                                            Modifier
                                                .weight(0.70f)
                                                .fillMaxHeight()
                                                .verticalScroll(rememberScrollState()),
                                        )
                                    }
                                } else {
                                    // Portrait: fluid vertical feed with pinned bottom bar
                                    Column(modifier = Modifier.fillMaxSize()) {
                                        Column(
                                            modifier = Modifier
                                                .weight(1f)
                                                .fillMaxWidth()
                                                .verticalScroll(rememberScrollState()),
                                            verticalArrangement = Arrangement.spacedBy(12.dp),
                                        ) {
                                            Row(
                                                modifier = Modifier.fillMaxWidth(),
                                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                            ) {
                                                StatTile("Active", activeCount.toString(), AccentEmerald, Modifier.weight(1f))
                                                StatTile("Off", offCount.toString(), TextMuted, Modifier.weight(1f))
                                                StatTile("Assets", overrideTotal.toString(), AccentBlue, Modifier.weight(1f))
                                            }
                                            libraryList(Modifier.fillMaxWidth())
                                        }

                                        // Crisp pinned bottom dock for effortless one-handed thumb access
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(vertical = 12.dp),
                                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                                        ) {
                                            TextButton(
                                                text = if (installing) "Importing..." else "Import (.zip)",
                                                onClick = onImportZip,
                                                modifier = Modifier.weight(1f),
                                                enabled = !installing,
                                                minHeight = 50.dp,
                                                colors = ButtonDefaults.textButtonColors(color = AccentCrimson, textColor = Color.White),
                                            )
                                            TextButton(
                                                text = if (pendingChanges) "Save & Launch *" else "Launch Game",
                                                onClick = onLaunchGame,
                                                modifier = Modifier.weight(1f),
                                                enabled = !installing,
                                                minHeight = 50.dp,
                                                colors = if (pendingChanges) {
                                                    ButtonDefaults.textButtonColors(
                                                        color = AccentAmberSoft,
                                                        textColor = AccentAmber,
                                                    )
                                                } else {
                                                    ButtonDefaults.textButtonColors()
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

            // Mod Details dialog (opens on tapping any mod card)
            val detail = detailTarget.value
            SuperDialog(
                show = showDetailDialog,
                title = detail?.modName ?: "Mod Details",
                summary = if (detail != null) "v${detail.version}  •  by ${detail.author}" else "",
                onDismissRequest = { showDetailDialog.value = false },
            ) {
                if (detail != null) {
                    Column(modifier = Modifier.fillMaxWidth()) {
                        Card(
                            modifier = Modifier.fillMaxWidth(),
                            colors = CardDefaults.defaultColors(color = BgObsidian),
                        ) {
                            if (detail.description.isNotBlank()) {
                                BasicComponent(title = "Description", summary = detail.description)
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            }
                            BasicComponent(title = "Folder", summary = detail.folder)
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            BasicComponent(
                                title = "Entry Script",
                                summary = if (detail.hasScript) detail.entry else "None (assets only)",
                            )
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            BasicComponent(
                                title = "Load Order & Overrides",
                                summary = "Priority ${detail.loadOrder}  •  ${detail.overrideCount} override file(s)",
                            )
                        }
                        Spacer(modifier = Modifier.height(14.dp))
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            TextButton(
                                text = "Remove Mod",
                                onClick = {
                                    showDetailDialog.value = false
                                    showDeleteDialog.value = true
                                },
                                modifier = Modifier.weight(1f),
                                colors = ButtonDefaults.textButtonColors(
                                    color = AccentCrimsonSoft,
                                    textColor = Color(0xFFFF8A80),
                                ),
                            )
                            TextButton(
                                text = "Done",
                                onClick = { showDetailDialog.value = false },
                                modifier = Modifier.weight(1f),
                                colors = ButtonDefaults.textButtonColors(color = AccentCrimson, textColor = Color.White),
                            )
                        }
                    }
                }
            }

            // Confirm Delete dialog
            SuperDialog(
                show = showDeleteDialog,
                title = "Remove Mod?",
                summary = if (detail != null) {
                    "Delete \"${detail.modName}\" (${detail.folder}) permanently from mc3dr/mods/?"
                } else {
                    ""
                },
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
                            val m = detailTarget.value
                            if (m != null) onDeleteMod(m)
                        },
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColors(
                            color = AccentCrimsonSoft,
                            textColor = Color(0xFFFF8A80),
                        ),
                    )
                }
            }
        }
    }
}
