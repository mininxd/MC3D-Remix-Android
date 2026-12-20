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
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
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
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONObject
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.SmallTopAppBar
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import java.io.File
import java.nio.charset.StandardCharsets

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
    if (ext.exists() || ext.mkdirs()) {
        if (ext.canRead()) return ext
    }
    val sd = File("/sdcard/${MC3DActivity.SHARED}/mods")
    if (sd.exists() || sd.mkdirs()) {
        if (sd.canRead()) return sd
    }
    val own = activity.getExternalFilesDir(null)
    if (own != null) {
        val f = File(own, "mods")
        f.mkdirs()
        return f
    }
    return File(activity.filesDir, "mods").apply { mkdirs() }
}

private fun countRegularFiles(dir: File): Int {
    if (!dir.isDirectory) return 0
    var count = 0
    dir.walkTopDown().forEach { f ->
        if (f.isFile) count++
    }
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

// Dedicated standalone launcher activity ("mc3dr mods") shipped inside the same APK
// with its own icon, label, and taskAffinity so a single install adds both launchers.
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
                        notice.value = ""
                        refreshAccessAndMods()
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
                        notice.value = if (ok) "Deleted \"${mod.modName}\"." else "Failed to delete \"${mod.modName}\"."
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
                val i = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION).apply {
                    data = Uri.parse("package:$packageName")
                }
                startActivity(i)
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
        val intent = Intent(this, MC3DActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
        }
        startActivity(intent)
    }
}

@Composable
private fun ModsChip(text: String, bg: Color, fg: Color) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(6.dp))
            .background(bg)
            .padding(horizontal = 8.dp, vertical = 3.dp),
    ) {
        Text(
            text = text,
            color = fg,
            fontSize = 11.sp,
            fontWeight = FontWeight.Medium,
            maxLines = 1,
        )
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
    onGrantStorage: () -> Unit,
    onImportZip: () -> Unit,
    onRefresh: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onDeleteMod: (InstalledModUi) -> Unit,
    onLaunchGame: () -> Unit,
) {
    val deleteTarget = remember { mutableStateOf<InstalledModUi?>(null) }
    val showDeleteDialog = remember { mutableStateOf(false) }

    val enabledCount = managerState.mods.count { it.enabled }
    val hasMods = managerState.mods.isNotEmpty()
    val badgeText = when {
        !storageAllowed -> "No Access"
        !hasMods -> "Empty"
        enabledCount > 0 -> "$enabledCount Active"
        else -> "${managerState.mods.size} Installed"
    }
    val badgeBg = when {
        !storageAllowed -> Color(0xFF4A1F1F)
        enabledCount > 0 -> Color(0xFF1A3A2A)
        else -> Color(0xFF232C3B)
    }
    val badgeFg = when {
        !storageAllowed -> Color(0xFFFF8A80)
        enabledCount > 0 -> Color(0xFF5CE69A)
        else -> Color(0xFF8AB8FF)
    }

    Scaffold(
        modifier = Modifier
            .fillMaxSize()
            .background(MiuixTheme.colorScheme.background)
            .systemBarsPadding()
            .displayCutoutPadding(),
        contentWindowInsets = WindowInsets(0, 0, 0, 0),
        topBar = {
            SmallTopAppBar(
                title = "mc3dr mods",
                defaultWindowInsetsPadding = false,
                horizontalPadding = 20.dp,
                actions = {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(50))
                            .background(badgeBg)
                            .padding(horizontal = 12.dp, vertical = 6.dp),
                    ) {
                        Text(
                            text = badgeText,
                            color = badgeFg,
                            fontSize = 13.sp,
                            fontWeight = FontWeight.SemiBold,
                            maxLines = 1,
                        )
                    }
                    Spacer(modifier = Modifier.width(12.dp))
                },
            )
        },
    ) { innerPadding ->
        if (!storageAllowed) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(innerPadding)
                    .padding(24.dp),
                contentAlignment = Alignment.Center,
            ) {
                Card(
                    modifier = Modifier
                        .fillMaxWidth()
                        .widthIn(max = 460.dp),
                    insideMargin = PaddingValues(24.dp),
                ) {
                    Column(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Text(
                            text = "Storage Access Required",
                            color = MiuixTheme.colorScheme.onSurface,
                            fontSize = 21.sp,
                            fontWeight = FontWeight.Bold,
                            textAlign = TextAlign.Center,
                        )
                        Spacer(modifier = Modifier.height(10.dp))
                        Text(
                            text = "Allow All Files Access so mc3dr mods can read and install mods inside /storage/emulated/0/mc3dr/mods/.",
                            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                            fontSize = 14.sp,
                            lineHeight = 20.sp,
                            textAlign = TextAlign.Center,
                        )
                        Spacer(modifier = Modifier.height(20.dp))
                        TextButton(
                            text = "Grant Storage Access",
                            onClick = onGrantStorage,
                            modifier = Modifier.fillMaxWidth(),
                            minHeight = 50.dp,
                            colors = ButtonDefaults.textButtonColorsPrimary(),
                        )
                    }
                }
            }
            return@Scaffold
        }

        if (!hasMods) {
            // Single-page centered import view when no mods are installed
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(innerPadding)
                    .padding(horizontal = 24.dp, vertical = 16.dp),
                contentAlignment = Alignment.Center,
            ) {
                Card(
                    modifier = Modifier
                        .fillMaxWidth()
                        .widthIn(max = 460.dp),
                    insideMargin = PaddingValues(24.dp),
                ) {
                    Column(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Text(
                            text = "No Mods Installed",
                            color = MiuixTheme.colorScheme.onSurface,
                            fontSize = 22.sp,
                            fontWeight = FontWeight.Bold,
                            textAlign = TextAlign.Center,
                        )
                        Spacer(modifier = Modifier.height(10.dp))
                        Text(
                            text = "Import a mod .zip package containing metadata.json and main.lua (optional icon.png and override/).",
                            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                            fontSize = 14.sp,
                            lineHeight = 21.sp,
                            textAlign = TextAlign.Center,
                        )
                        Spacer(modifier = Modifier.height(6.dp))
                        Text(
                            text = managerState.modsDir,
                            color = Color(0xFF8AB8FF),
                            fontSize = 12.sp,
                            textAlign = TextAlign.Center,
                        )
                        if (notice.isNotBlank()) {
                            Spacer(modifier = Modifier.height(12.dp))
                            Text(
                                text = notice,
                                color = if (noticeOk) Color(0xFF5CE69A) else Color(0xFFFF8A80),
                                fontSize = 13.sp,
                                lineHeight = 19.sp,
                                textAlign = TextAlign.Center,
                            )
                        }
                        Spacer(modifier = Modifier.height(20.dp))
                        TextButton(
                            text = if (installing) "Importing..." else "Import Mod (.zip)",
                            onClick = onImportZip,
                            modifier = Modifier.fillMaxWidth(),
                            enabled = !installing,
                            minHeight = 50.dp,
                            colors = ButtonDefaults.textButtonColorsPrimary(),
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
            return@Scaffold
        }

        val actionsPanel: @Composable (Modifier) -> Unit = { panelModifier ->
            Column(modifier = panelModifier) {
                SmallTitle(
                    text = "ACTIONS",
                    insideMargin = PaddingValues(horizontal = 8.dp, vertical = 8.dp),
                )
                Card(
                    modifier = Modifier.fillMaxWidth(),
                    insideMargin = PaddingValues(14.dp),
                ) {
                    TextButton(
                        text = if (installing) "Importing..." else "Import Mod (.zip)",
                        onClick = onImportZip,
                        modifier = Modifier.fillMaxWidth(),
                        enabled = !installing,
                        minHeight = 48.dp,
                        colors = ButtonDefaults.textButtonColorsPrimary(),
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
                                color = Color(0xFF4B3712),
                                textColor = Color(0xFFFFCA58),
                            )
                        } else {
                            ButtonDefaults.textButtonColors()
                        },
                    )
                    Spacer(modifier = Modifier.height(10.dp))
                    TextButton(
                        text = "Rescan",
                        onClick = onRefresh,
                        modifier = Modifier.fillMaxWidth(),
                        enabled = !installing,
                        minHeight = 42.dp,
                    )

                    if (notice.isNotBlank() || pendingChanges) {
                        Spacer(modifier = Modifier.height(12.dp))
                        val msgText = if (notice.isNotBlank()) notice else "Changes saved — launch game to apply."
                        val msgColor = when {
                            notice.isNotBlank() && !noticeOk -> Color(0xFFFF8A80)
                            notice.isNotBlank() -> Color(0xFF5CE69A)
                            else -> Color(0xFFFFCA58)
                        }
                        Text(
                            text = msgText,
                            color = msgColor,
                            fontSize = 12.sp,
                            lineHeight = 17.sp,
                        )
                    }
                }
                Spacer(modifier = Modifier.height(10.dp))
                Text(
                    text = managerState.modsDir,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                    fontSize = 11.sp,
                    lineHeight = 15.sp,
                    modifier = Modifier.padding(horizontal = 8.dp),
                )
                Spacer(modifier = Modifier.height(16.dp))
            }
        }

        val modsListPanel: @Composable (Modifier) -> Unit = { panelModifier ->
            Column(modifier = panelModifier) {
                SmallTitle(
                    text = "INSTALLED MODS (${managerState.mods.size})",
                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                )
                Card(modifier = Modifier.fillMaxWidth()) {
                    managerState.mods.forEachIndexed { idx, mod ->
                        if (idx > 0) {
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        }
                        val iconBitmap = remember(mod.iconPath) { loadModIcon(mod.iconPath) }
                        Column(modifier = Modifier.fillMaxWidth()) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                if (iconBitmap != null) {
                                    Image(
                                        bitmap = iconBitmap,
                                        contentDescription = "${mod.modName} icon",
                                        contentScale = ContentScale.Crop,
                                        modifier = Modifier
                                            .padding(start = 16.dp)
                                            .size(50.dp)
                                            .clip(RoundedCornerShape(10.dp))
                                            .border(
                                                1.dp,
                                                Color.White.copy(alpha = 0.12f),
                                                RoundedCornerShape(10.dp),
                                            ),
                                    )
                                }
                                Box(modifier = Modifier.weight(1f)) {
                                    SuperSwitch(
                                        checked = mod.enabled,
                                        onCheckedChange = { enabled -> onToggleMod(mod.folder, enabled) },
                                        title = "${mod.modName}  v${mod.version}",
                                        summary = buildString {
                                            append("by ").append(mod.author)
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
                                    .padding(start = 16.dp, end = 16.dp, bottom = 12.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.SpaceBetween,
                            ) {
                                Row(
                                    modifier = Modifier
                                        .weight(1f)
                                        .horizontalScroll(rememberScrollState()),
                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                ) {
                                    ModsChip(
                                        text = mod.folder,
                                        bg = Color.White.copy(alpha = 0.08f),
                                        fg = Color(0xFFD0D6E2),
                                    )
                                    if (mod.hasScript) {
                                        ModsChip(
                                            text = "Lua",
                                            bg = Color(0xFF282454),
                                            fg = Color(0xFFA9B4FF),
                                        )
                                    }
                                    if (mod.overrideCount > 0) {
                                        val lbl = if (mod.overrideCount == 1) "1 override" else "${mod.overrideCount} overrides"
                                        ModsChip(
                                            text = lbl,
                                            bg = Color(0xFF1A3A2A),
                                            fg = Color(0xFF5CE69A),
                                        )
                                    }
                                }
                                Spacer(modifier = Modifier.width(8.dp))
                                TextButton(
                                    text = "Delete",
                                    onClick = {
                                        deleteTarget.value = mod
                                        showDeleteDialog.value = true
                                    },
                                    minWidth = 68.dp,
                                    minHeight = 32.dp,
                                    insideMargin = PaddingValues(horizontal = 10.dp, vertical = 4.dp),
                                    colors = ButtonDefaults.textButtonColors(
                                        color = Color(0xFF3A1A1A),
                                        textColor = Color(0xFFFF8A80),
                                    ),
                                )
                            }
                        }
                    }
                }
                Spacer(modifier = Modifier.height(16.dp))
            }
        }

        BoxWithConstraints(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPadding)
                .padding(horizontal = 16.dp),
        ) {
            if (maxWidth >= 600.dp) {
                // Landscape: Left 30% actions, Right 70% installed mods
                Row(
                    modifier = Modifier.fillMaxSize(),
                    horizontalArrangement = Arrangement.spacedBy(16.dp),
                ) {
                    actionsPanel(
                        Modifier
                            .weight(0.30f)
                            .fillMaxHeight()
                            .verticalScroll(rememberScrollState()),
                    )
                    modsListPanel(
                        Modifier
                            .weight(0.70f)
                            .fillMaxHeight()
                            .verticalScroll(rememberScrollState()),
                    )
                }
            } else {
                // Portrait: clean vertical stack
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .verticalScroll(rememberScrollState()),
                ) {
                    actionsPanel(Modifier.fillMaxWidth())
                    modsListPanel(Modifier.fillMaxWidth())
                }
            }
        }

        val target = deleteTarget.value
        SuperDialog(
            show = showDeleteDialog,
            title = "Delete Mod?",
            summary = if (target != null) {
                "Remove \"${target.modName}\" (${target.folder}) from mc3dr/mods/?"
            } else {
                ""
            },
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
                    text = "Delete",
                    onClick = {
                        showDeleteDialog.value = false
                        val m = deleteTarget.value
                        if (m != null) onDeleteMod(m)
                    },
                    modifier = Modifier.weight(1f),
                    colors = ButtonDefaults.textButtonColors(
                        color = Color(0xFF4A1F1F),
                        textColor = Color(0xFFFF8A80),
                    ),
                )
            }
        }
    }
}
