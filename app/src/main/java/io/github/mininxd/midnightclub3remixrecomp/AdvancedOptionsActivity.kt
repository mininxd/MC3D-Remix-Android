package io.github.mininxd.midnightclub3remixrecomp

import android.content.pm.ActivityInfo
import android.net.Uri
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONObject
import top.yukonga.miuix.kmp.basic.BasicComponent
import top.yukonga.miuix.kmp.basic.BasicComponentDefaults
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.CardDefaults
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.SmallTopAppBar
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import java.io.File
import java.io.RandomAccessFile
import java.nio.charset.StandardCharsets

@Immutable
private data class DriverStatusUi(
    val activeIsCustom: Boolean = false,
    val customLoadFailed: Boolean = false,
    val autoFallbackCrashGuard: Boolean = false,
    val pendingRestart: Boolean = false,
    val activeLoaderMode: String = "System (Stock)",
    val activeDriverLabel: String = "System Vulkan Driver",
    val lastError: String = "",
    val lastImportNotice: String = "",
    val gpuName: String = "Unknown GPU",
    val vkApiStr: String = "Vulkan",
    val vkDriverName: String = "",
    val vkDriverInfo: String = "",
    val driverLogPath: String = "/storage/emulated/0/mc3dr/driver_log.txt",
    val userDriversDir: String = "/storage/emulated/0/mc3dr/drivers",
    val pendingUseCustom: Boolean = false,
    val hasPackage: Boolean = false,
    val pendingDriverName: String = "",
    val pendingDriverVersion: String = "",
    val pendingDriverAuthor: String = "",
    val pendingDescription: String = "",
    val pendingLibraryName: String = "",
    val pendingZipName: String = "",
    val pendingLayerNames: String = "",
    val pendingNramvLib: String = "",
    val pendingSourceDir: String = "",
)

private fun loadDriverStatus(): DriverStatusUi {
    return try {
        val raw = MC3DActivity.nativeGetDriverStatusJson()
        if (raw.isNullOrBlank()) return DriverStatusUi()
        val o = JSONObject(raw)
        DriverStatusUi(
            activeIsCustom = o.optBoolean("activeIsCustom", false),
            customLoadFailed = o.optBoolean("customLoadFailed", false),
            autoFallbackCrashGuard = o.optBoolean("autoFallbackCrashGuard", false),
            pendingRestart = o.optBoolean("pendingRestart", false),
            activeLoaderMode = o.optString("activeLoaderMode", "System (Stock)").ifBlank { "System (Stock)" },
            activeDriverLabel = o.optString("activeDriverLabel", "System Vulkan Driver").ifBlank { "System Vulkan Driver" },
            lastError = o.optString("lastError", ""),
            lastImportNotice = o.optString("lastImportNotice", ""),
            gpuName = o.optString("gpuName", "Detecting GPU...").ifBlank { "Detecting GPU..." },
            vkApiStr = o.optString("vkApiStr", "Vulkan").ifBlank { "Vulkan" },
            vkDriverName = o.optString("vkDriverName", ""),
            vkDriverInfo = o.optString("vkDriverInfo", ""),
            driverLogPath = o.optString("driverLogPath", "/storage/emulated/0/mc3dr/driver_log.txt")
                .ifBlank { "/storage/emulated/0/mc3dr/driver_log.txt" },
            userDriversDir = o.optString("userDriversDir", "/storage/emulated/0/mc3dr/drivers")
                .ifBlank { "/storage/emulated/0/mc3dr/drivers" },
            pendingUseCustom = o.optBoolean("pendingUseCustom", false),
            hasPackage = o.optBoolean("hasPackage", false),
            pendingDriverName = o.optString("pendingDriverName", ""),
            pendingDriverVersion = o.optString("pendingDriverVersion", ""),
            pendingDriverAuthor = o.optString("pendingDriverAuthor", ""),
            pendingDescription = o.optString("pendingDescription", ""),
            pendingLibraryName = o.optString("pendingLibraryName", ""),
            pendingZipName = o.optString("pendingZipName", ""),
            pendingLayerNames = o.optString("pendingLayerNames", ""),
            pendingNramvLib = o.optString("pendingNramvLib", ""),
            pendingSourceDir = o.optString("pendingSourceDir", ""),
        )
    } catch (_: Throwable) {
        DriverStatusUi()
    }
}

private fun readDriverLogTail(path: String, maxBytes: Int = 12 * 1024): String {
    val candidates = listOf(
        path,
        "/storage/emulated/0/mc3dr/driver_log.txt",
        "/sdcard/mc3dr/driver_log.txt",
    ).filter { it.isNotBlank() }.distinct()

    for (p in candidates) {
        val file = File(p)
        if (!file.isFile || !file.canRead()) continue
        return try {
            val len = file.length()
            if (len <= 0L) {
                "(driver_log.txt is empty)"
            } else {
                RandomAccessFile(file, "r").use { raf ->
                    val start = (len - maxBytes).coerceAtLeast(0L)
                    raf.seek(start)
                    val buf = ByteArray((len - start).toInt())
                    raf.readFully(buf)
                    val text = String(buf, StandardCharsets.UTF_8)
                    if (start > 0L) {
                        val nl = text.indexOf('\n')
                        if (nl >= 0 && nl + 1 < text.length) "...\n" + text.substring(nl + 1) else text
                    } else {
                        text
                    }
                }
            }
        } catch (t: Throwable) {
            "Unable to read $p: ${t.message}"
        }
    }
    return "No driver_log.txt found yet."
}

class AdvancedOptionsActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        setContent {
            MiuixTheme(colors = darkColorScheme()) {
                AdvancedOptionsScreen(
                    activity = this,
                    onClose = { finish() },
                )
            }
        }
    }

    override fun onPause() {
        if (isFinishing) {
            try {
                MC3DActivity.nativeOnAdvancedOptionsClosed()
            } catch (_: Throwable) {
            }
        }
        super.onPause()
    }

    override fun onDestroy() {
        try {
            MC3DActivity.nativeOnAdvancedOptionsClosed()
        } catch (_: Throwable) {
        }
        super.onDestroy()
    }
}

@Composable
private fun AdvancedOptionsScreen(
    activity: ComponentActivity,
    onClose: () -> Unit,
) {
    var status by remember { mutableStateOf(loadDriverStatus()) }
    var importing by remember { mutableStateOf(false) }
    val showDeleteDialog = remember { mutableStateOf(false) }
    val showLogDialog = remember { mutableStateOf(false) }
    var logContent by remember { mutableStateOf("") }

    val refreshStatus = {
        status = loadDriverStatus()
    }

    val zipPicker = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) {
            importing = false
            return@rememberLauncherForActivityResult
        }
        importing = true
        CustomDriverManager.importFromUri(activity, uri) {
            importing = false
            refreshStatus()
        }
    }

    DisposableEffect(Unit) {
        refreshStatus()
        onDispose { }
    }

    val badgeText: String
    val badgeBg: Color
    val badgeFg: Color
    when {
        status.activeIsCustom -> {
            badgeText = "Custom Active"
            badgeBg = Color(0xFF1A3A2A)
            badgeFg = Color(0xFF5CE69A)
        }
        status.customLoadFailed || status.autoFallbackCrashGuard -> {
            badgeText = "Fallback Stock"
            badgeBg = Color(0xFF3E2D12)
            badgeFg = Color(0xFFFFCA58)
        }
        else -> {
            badgeText = "System Stock"
            badgeBg = Color(0xFF232C3B)
            badgeFg = Color(0xFF8AB8FF)
        }
    }

    Scaffold(
        topBar = {
            SmallTopAppBar(
                title = "Advanced Options",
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
                    Spacer(modifier = Modifier.width(10.dp))
                    TextButton(
                        text = "Close",
                        onClick = onClose,
                        minWidth = 76.dp,
                        minHeight = 38.dp,
                        insideMargin = PaddingValues(horizontal = 14.dp, vertical = 8.dp),
                    )
                    Spacer(modifier = Modifier.width(12.dp))
                },
            )
        },
    ) { innerPadding ->
        BoxWithConstraints(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPadding)
                .padding(horizontal = 16.dp),
        ) {
            val twoColumn = maxWidth >= 620.dp

            val driverControlsColumn: @Composable (Modifier) -> Unit = { colModifier ->
                Column(modifier = colModifier) {
                    SmallTitle(
                        text = "VULKAN DRIVER",
                        insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                    )
                    Card(modifier = Modifier.fillMaxWidth()) {
                        SuperSwitch(
                            checked = status.pendingUseCustom,
                            onCheckedChange = { enabled ->
                                if (enabled && !status.hasPackage) {
                                    importing = true
                                    zipPicker.launch(
                                        arrayOf(
                                            "application/zip",
                                            "application/x-zip-compressed",
                                            "application/octet-stream",
                                            "*/*",
                                        )
                                    )
                                } else {
                                    MC3DActivity.nativeSetPendingUseCustom(enabled)
                                    refreshStatus()
                                }
                            },
                            title = "Use Custom Vulkan Driver",
                            summary = when {
                                status.pendingUseCustom && status.hasPackage ->
                                    "Custom package selected for next boot (${status.pendingDriverName.ifBlank { status.pendingLibraryName }})"
                                status.hasPackage ->
                                    "Off — System stock Vulkan driver will be used"
                                else ->
                                    "Import a .zip driver package first (Turnip, PanVK, Vortek, Layer)"
                            },
                        )

                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))

                        val pkgSummary = buildString {
                            if (importing) {
                                append("Extracting and validating driver package...")
                            } else if (status.hasPackage) {
                                append(status.pendingDriverName.ifBlank { "Custom Vulkan Package" })
                                if (status.pendingDriverVersion.isNotBlank()) {
                                    append("  v").append(status.pendingDriverVersion)
                                }
                                if (status.pendingDriverAuthor.isNotBlank()) {
                                    append("  •  ").append(status.pendingDriverAuthor)
                                }
                                val parts = mutableListOf<String>()
                                if (status.pendingLibraryName.isNotBlank()) parts.add(status.pendingLibraryName)
                                if (status.pendingLayerNames.isNotBlank()) parts.add("Layers: ${status.pendingLayerNames}")
                                if (status.pendingNramvLib.isNotBlank()) parts.add("NRAMV: ${status.pendingNramvLib}")
                                if (parts.isNotEmpty()) {
                                    append('\n').append(parts.joinToString("  •  "))
                                }
                            } else {
                                append("No custom driver installed. Tap to import a .zip driver package.")
                            }
                        }

                        SuperArrow(
                            title = if (status.hasPackage) "Import / Replace Driver (.zip)" else "Import Custom Driver (.zip)",
                            summary = pkgSummary,
                            rightText = if (importing) "Importing..." else "Browse",
                            enabled = !importing,
                            onClick = {
                                importing = true
                                zipPicker.launch(
                                    arrayOf(
                                        "application/zip",
                                        "application/x-zip-compressed",
                                        "application/octet-stream",
                                        "*/*",
                                    )
                                )
                            },
                        )

                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))

                        SuperArrow(
                            title = "Delete Custom Driver",
                            titleColor = BasicComponentDefaults.titleColor(
                                color = if (status.hasPackage) Color(0xFFFF7B72) else MiuixTheme.colorScheme.disabledOnSecondaryVariant,
                            ),
                            summary = if (status.hasPackage) {
                                "Removes driver from mc3dr/drivers and switches back to System Driver"
                            } else {
                                "No custom driver installed"
                            },
                            enabled = status.hasPackage && !importing,
                            onClick = { showDeleteDialog.value = true },
                        )
                    }

                    Spacer(modifier = Modifier.height(12.dp))

                    SmallTitle(
                        text = "APPLY & RESTART",
                        insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                    )
                    Card(
                        modifier = Modifier.fillMaxWidth(),
                        insideMargin = PaddingValues(16.dp),
                    ) {
                        val noticeText: String
                        val noticeColor: Color
                        when {
                            status.lastError.isNotBlank() -> {
                                noticeText = status.lastError
                                noticeColor = Color(0xFFFF8A80)
                            }
                            status.lastImportNotice.isNotBlank() -> {
                                noticeText = status.lastImportNotice
                                noticeColor = Color(0xFF5CE69A)
                            }
                            status.pendingRestart -> {
                                noticeText = "Pending driver change — tap Apply & Restart to reload Vulkan."
                                noticeColor = Color(0xFFFFCA58)
                            }
                            else -> {
                                noticeText = "Current driver selection matches this session."
                                noticeColor = MiuixTheme.colorScheme.onSurfaceVariantSummary
                            }
                        }

                        Text(
                            text = noticeText,
                            color = noticeColor,
                            fontSize = 14.sp,
                            lineHeight = 20.sp,
                        )
                        Spacer(modifier = Modifier.height(14.dp))
                        TextButton(
                            text = if (status.pendingRestart) "Apply & Restart *" else "Apply & Restart",
                            onClick = {
                                MC3DActivity.nativeSavePendingDriverConfig()
                                MC3DActivity.triggerAppRestart(activity)
                            },
                            modifier = Modifier.fillMaxWidth(),
                            enabled = !importing,
                            minHeight = 48.dp,
                            colors = if (status.pendingRestart) {
                                ButtonDefaults.textButtonColorsPrimary()
                            } else {
                                ButtonDefaults.textButtonColors()
                            },
                        )
                    }

                    Spacer(modifier = Modifier.height(16.dp))
                }
            }

            val diagnosticsColumn: @Composable (Modifier) -> Unit = { colModifier ->
                Column(modifier = colModifier) {
                    SmallTitle(
                        text = "ACTIVE VULKAN RUNTIME",
                        insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                    )
                    Card(modifier = Modifier.fillMaxWidth()) {
                        BasicComponent(
                            title = "Loader Mode",
                            summary = status.activeLoaderMode,
                        )
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        BasicComponent(
                            title = "Active Driver",
                            summary = status.activeDriverLabel,
                        )
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        BasicComponent(
                            title = "GPU & Vulkan API",
                            summary = "${status.gpuName}  •  ${status.vkApiStr}",
                        )
                        if (status.vkDriverName.isNotBlank() || status.vkDriverInfo.isNotBlank()) {
                            HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                            val drvLine = listOf(status.vkDriverName, status.vkDriverInfo)
                                .filter { it.isNotBlank() }
                                .joinToString("  •  ")
                            BasicComponent(
                                title = "Vulkan Driver Build",
                                summary = drvLine,
                            )
                        }
                    }

                    Spacer(modifier = Modifier.height(12.dp))

                    SmallTitle(
                        text = "STORAGE & DIAGNOSTICS",
                        insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                    )
                    Card(modifier = Modifier.fillMaxWidth()) {
                        val activeDir = status.pendingSourceDir.ifBlank { status.userDriversDir }
                        BasicComponent(
                            title = "Driver Folder",
                            summary = "$activeDir\nDeleting this folder reverts to System Driver on next boot.",
                        )
                        HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                        SuperArrow(
                            title = "View driver_log.txt",
                            summary = status.driverLogPath,
                            rightText = "Open",
                            onClick = {
                                logContent = readDriverLogTail(status.driverLogPath)
                                showLogDialog.value = true
                            },
                        )
                    }

                    Spacer(modifier = Modifier.height(16.dp))
                }
            }

            if (twoColumn) {
                Row(
                    modifier = Modifier.fillMaxSize(),
                    horizontalArrangement = Arrangement.spacedBy(16.dp),
                ) {
                    driverControlsColumn(
                        Modifier
                            .weight(1.05f)
                            .verticalScroll(rememberScrollState()),
                    )
                    diagnosticsColumn(
                        Modifier
                            .weight(0.95f)
                            .verticalScroll(rememberScrollState()),
                    )
                }
            } else {
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .verticalScroll(rememberScrollState()),
                ) {
                    driverControlsColumn(Modifier.fillMaxWidth())
                    diagnosticsColumn(Modifier.fillMaxWidth())
                }
            }
        }

        SuperDialog(
            show = showDeleteDialog,
            title = "Delete Custom Driver?",
            summary = "This deletes the extracted custom driver from mc3dr/drivers and switches the pending mode back to System Stock. Tap Apply & Restart afterward to reload.",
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
                        MC3DActivity.nativeClearCustomDriver()
                        refreshStatus()
                    },
                    modifier = Modifier.weight(1f),
                    colors = ButtonDefaults.textButtonColors(
                        color = Color(0xFF4A1F1F),
                        textColor = Color(0xFFFF8A80),
                    ),
                )
            }
        }

        SuperDialog(
            show = showLogDialog,
            title = "driver_log.txt",
            summary = status.driverLogPath,
            onDismissRequest = { showLogDialog.value = false },
        ) {
            Column(modifier = Modifier.fillMaxWidth()) {
                Card(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(min = 120.dp, max = 220.dp),
                    colors = CardDefaults.defaultColors(color = Color(0xFF0E0E10)),
                    insideMargin = PaddingValues(12.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .verticalScroll(rememberScrollState()),
                    ) {
                        Text(
                            text = logContent,
                            color = Color(0xFFD8DCE6),
                            fontSize = 12.sp,
                            lineHeight = 17.sp,
                            fontFamily = FontFamily.Monospace,
                            overflow = TextOverflow.Clip,
                        )
                    }
                }
                Spacer(modifier = Modifier.height(14.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    TextButton(
                        text = "Refresh",
                        onClick = { logContent = readDriverLogTail(status.driverLogPath) },
                        modifier = Modifier.weight(1f),
                    )
                    TextButton(
                        text = "Close",
                        onClick = { showLogDialog.value = false },
                        modifier = Modifier.weight(1f),
                        colors = ButtonDefaults.textButtonColorsPrimary(),
                    )
                }
            }
        }
    }
}
