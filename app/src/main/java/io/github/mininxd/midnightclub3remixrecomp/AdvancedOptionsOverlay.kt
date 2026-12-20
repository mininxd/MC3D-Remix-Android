package io.github.mininxd.midnightclub3remixrecomp

import android.graphics.BitmapFactory
import android.os.Bundle
import android.view.ViewGroup
import androidx.activity.OnBackPressedDispatcher
import androidx.activity.OnBackPressedDispatcherOwner
import androidx.activity.setViewTreeOnBackPressedDispatcherOwner
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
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
import androidx.compose.foundation.layout.heightIn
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
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.ViewCompositionStrategy
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.LifecycleRegistry
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.lifecycle.setViewTreeViewModelStoreOwner
import androidx.savedstate.SavedStateRegistry
import androidx.savedstate.SavedStateRegistryController
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import org.json.JSONArray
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
private data class ModEntryUi(
    val folder: String,
    val modName: String,
    val description: String,
    val author: String,
    val version: String,
    val loadOrder: Int,
    val enabled: Boolean,
    val overrideCount: Int,
    val iconPath: String = "",
    val menuButtonCount: Int,
    val hasCarTweaks: Boolean,
)

@Immutable
private data class ModsStatusUi(
    val modsDir: String = "/storage/emulated/0/mc3dr/mods",
    val pendingRestart: Boolean = false,
    val mods: List<ModEntryUi> = emptyList(),
)

private fun loadModsStatus(): ModsStatusUi {
    return try {
        val raw = MC3DActivity.nativeGetModsJson()
        if (raw.isNullOrBlank()) return ModsStatusUi()
        val o = JSONObject(raw)
        val arr = o.optJSONArray("mods") ?: JSONArray()
        val list = ArrayList<ModEntryUi>(arr.length())
        for (i in 0 until arr.length()) {
            val m = arr.optJSONObject(i) ?: continue
            val folder = m.optString("folder", "")
            if (folder.isBlank()) continue
            list.add(
                ModEntryUi(
                    folder = folder,
                    modName = m.optString("modName", folder).ifBlank { folder },
                    description = m.optString("description", ""),
                    author = m.optString("author", "Unknown").ifBlank { "Unknown" },
                    version = m.optString("version", "1.0.0").ifBlank { "1.0.0" },
                    loadOrder = m.optInt("loadOrder", 100),
                    enabled = m.optBoolean("enabled", true),
                    overrideCount = m.optInt("overrideCount", 0),
                    iconPath = m.optString("iconPath", ""),
                    menuButtonCount = m.optInt("menuButtonCount", 0),
                    hasCarTweaks = m.optBoolean("hasCarTweaks", false),
                ),
            )
        }
        ModsStatusUi(
            modsDir = o.optString("modsDir", "/storage/emulated/0/mc3dr/mods")
                .ifBlank { "/storage/emulated/0/mc3dr/mods" },
            pendingRestart = o.optBoolean("pendingRestart", false),
            mods = list,
        )
    } catch (_: Throwable) {
        ModsStatusUi()
    }
}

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

// Hosts the Miuix Jetpack Compose Advanced Options UI directly as a floating overlay inside
// MC3DActivity's SDL layout (mLayout) — no second Activity/Intent, no game pause/swapchain teardown.
class AdvancedOptionsOverlay(private val activity: MC3DActivity) :
    LifecycleOwner,
    SavedStateRegistryOwner,
    ViewModelStoreOwner,
    OnBackPressedDispatcherOwner {

    private val lifecycleRegistry = LifecycleRegistry(this)
    private val savedStateController = SavedStateRegistryController.create(this)
    private val store = ViewModelStore()
    private val backDispatcher = OnBackPressedDispatcher { dismiss() }

    private var composeView: ComposeView? = null
    private val statusState: MutableState<DriverStatusUi> = mutableStateOf(DriverStatusUi())
    private val modsState: MutableState<ModsStatusUi> = mutableStateOf(ModsStatusUi())
    private val importingState: MutableState<Boolean> = mutableStateOf(false)
    private val installingModState: MutableState<Boolean> = mutableStateOf(false)
    private val modNoticeState: MutableState<String> = mutableStateOf("")
    private val modNoticeOkState: MutableState<Boolean> = mutableStateOf(true)
    private var attached = false

    override val lifecycle: Lifecycle get() = lifecycleRegistry
    override val savedStateRegistry: SavedStateRegistry get() = savedStateController.savedStateRegistry
    override val viewModelStore: ViewModelStore get() = store
    override val onBackPressedDispatcher: OnBackPressedDispatcher get() = backDispatcher

    fun onCreate(savedInstanceState: Bundle?) {
        if (attached) return
        attached = true
        savedStateController.performAttach()
        savedStateController.performRestore(savedInstanceState)
        val decor = activity.window?.decorView
        if (decor != null) {
            decor.setViewTreeLifecycleOwner(this)
            decor.setViewTreeSavedStateRegistryOwner(this)
            decor.setViewTreeViewModelStoreOwner(this)
            decor.setViewTreeOnBackPressedDispatcherOwner(this)
        }
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_CREATE)
    }

    fun onStart() {
        if (!attached) return
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_START)
    }

    fun onResume() {
        if (!attached) return
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_RESUME)
        if (composeView != null) {
            statusState.value = loadDriverStatus()
            modsState.value = loadModsStatus()
        }
    }

    fun onPause() {
        if (!attached) return
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_PAUSE)
    }

    fun onStop() {
        if (!attached) return
        lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_STOP)
    }

    fun onDestroy() {
        dismiss()
        if (attached) {
            lifecycleRegistry.handleLifecycleEvent(Lifecycle.Event.ON_DESTROY)
            store.clear()
            attached = false
        }
    }

    fun isOpen(): Boolean = composeView != null

    fun show(container: ViewGroup) {
        if (!attached) onCreate(null)
        statusState.value = loadDriverStatus()
        modsState.value = loadModsStatus()
        importingState.value = false
        installingModState.value = false
        modNoticeState.value = ""

        val existing = composeView
        if (existing != null) {
            existing.bringToFront()
            return
        }

        val view = ComposeView(activity).apply {
            setViewCompositionStrategy(ViewCompositionStrategy.DisposeOnDetachedFromWindow)
            isClickable = true
            isFocusable = true
            isFocusableInTouchMode = true
            setViewTreeLifecycleOwner(this@AdvancedOptionsOverlay)
            setViewTreeSavedStateRegistryOwner(this@AdvancedOptionsOverlay)
            setViewTreeViewModelStoreOwner(this@AdvancedOptionsOverlay)
            setViewTreeOnBackPressedDispatcherOwner(this@AdvancedOptionsOverlay)
            setContent {
                MiuixTheme(colors = darkColorScheme()) {
                    AdvancedOptionsOverlayContent(
                        status = statusState.value,
                        modsStatus = modsState.value,
                        importing = importingState.value,
                        installingMod = installingModState.value,
                        modNotice = modNoticeState.value,
                        modNoticeOk = modNoticeOkState.value,
                        onRefresh = { statusState.value = loadDriverStatus() },
                        onRefreshMods = {
                            MC3DActivity.nativeReloadMods()
                            modsState.value = loadModsStatus()
                            modNoticeState.value = ""
                        },
                        onPickModZip = {
                            installingModState.value = true
                            modNoticeState.value = ""
                            activity.pickModZip()
                        },
                        onToggleMod = { folder, enabled ->
                            MC3DActivity.nativeSetModEnabled(folder, enabled)
                            modsState.value = loadModsStatus()
                        },
                        onPickZip = {
                            importingState.value = true
                            activity.pickCustomDriverZip()
                        },
                        onApplyAndRestart = {
                            MC3DActivity.nativeSavePendingDriverConfig()
                            MC3DActivity.triggerAppRestart(activity)
                        },
                        onClose = { dismiss() },
                    )
                }
            }
        }

        container.addView(
            view,
            ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT,
            ),
        )
        view.bringToFront()
        view.requestFocus()
        composeView = view
    }

    fun dismiss() {
        val view = composeView ?: return
        composeView = null
        val parent = view.parent as? ViewGroup
        parent?.removeView(view)
        activity.onAdvancedOptionsOverlayDismissed()
    }

    fun handleBackPressed(): Boolean {
        if (composeView == null) return false
        backDispatcher.onBackPressed()
        return true
    }

    fun onPickZipCanceled() {
        importingState.value = false
    }

    fun onDriverImportFinished() {
        importingState.value = false
        statusState.value = loadDriverStatus()
    }

    fun onModPickCanceled() {
        installingModState.value = false
    }

    fun onModInstallFinished(ok: Boolean, message: String) {
        installingModState.value = false
        modNoticeOkState.value = ok
        modNoticeState.value = message
        modsState.value = loadModsStatus()
    }
}

private fun loadModIconBitmap(path: String): ImageBitmap? {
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

@Composable
private fun ModTagChip(text: String, bg: Color, fg: Color) {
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
private fun AdvancedOptionsOverlayContent(
    status: DriverStatusUi,
    modsStatus: ModsStatusUi,
    importing: Boolean,
    installingMod: Boolean,
    modNotice: String,
    modNoticeOk: Boolean,
    onRefresh: () -> Unit,
    onRefreshMods: () -> Unit,
    onPickModZip: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onPickZip: () -> Unit,
    onApplyAndRestart: () -> Unit,
    onClose: () -> Unit,
) {
    var activeTab by remember { mutableStateOf("mods") }
    val showDeleteDialog = remember { mutableStateOf(false) }
    val showLogDialog = remember { mutableStateOf(false) }
    var logContent by remember { mutableStateOf("") }

    val enabledModCount = modsStatus.mods.count { it.enabled }
    val badgeText: String
    val badgeBg: Color
    val badgeFg: Color
    if (activeTab == "mods") {
        if (enabledModCount > 0) {
            badgeText = "$enabledModCount Active"
            badgeBg = Color(0xFF1A3A2A)
            badgeFg = Color(0xFF5CE69A)
        } else {
            badgeText = "${modsStatus.mods.size} Installed"
            badgeBg = Color(0xFF232C3B)
            badgeFg = Color(0xFF8AB8FF)
        }
    } else {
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
    }

    // Translucent dimmed backdrop directly over the live Vulkan game view (tap outside to close)
    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(Color.Black.copy(alpha = 0.65f))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose,
            )
            .systemBarsPadding()
            .displayCutoutPadding()
            .padding(horizontal = 16.dp, vertical = 12.dp),
        contentAlignment = Alignment.Center,
    ) {
        val windowShape = RoundedCornerShape(24.dp)
        // Centered floating Miuix window card
        Box(
            modifier = Modifier
                .fillMaxWidth(0.95f)
                .widthIn(max = 900.dp)
                .fillMaxHeight(0.94f)
                .heightIn(max = 580.dp)
                .clip(windowShape)
                .background(MiuixTheme.colorScheme.background)
                .border(1.dp, Color.White.copy(alpha = 0.10f), windowShape)
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {},
                ),
        ) {
            Scaffold(
                contentWindowInsets = WindowInsets(0, 0, 0, 0),
                topBar = {
                    SmallTopAppBar(
                        title = "Advanced Options",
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
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(innerPadding)
                        .padding(horizontal = 16.dp),
                ) {
                    // Clean 2-tab segmented switcher: Mods (default) | Vulkan Driver
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(top = 4.dp, bottom = 10.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(Color.White.copy(alpha = 0.06f))
                            .padding(4.dp),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        val tabs = listOf(
                            "mods" to "Mods",
                            "driver" to "Vulkan Driver",
                        )
                        tabs.forEach { (id, label) ->
                            val selected = activeTab == id
                            Box(
                                modifier = Modifier
                                    .weight(1f)
                                    .clip(RoundedCornerShape(10.dp))
                                    .background(
                                        if (selected) MiuixTheme.colorScheme.primary else Color.Transparent,
                                    )
                                    .clickable { activeTab = id }
                                    .padding(vertical = 10.dp),
                                contentAlignment = Alignment.Center,
                            ) {
                                Text(
                                    text = label,
                                    color = if (selected) Color.White else MiuixTheme.colorScheme.onSurfaceVariantSummary,
                                    fontSize = 14.sp,
                                    fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
                                    maxLines = 1,
                                )
                            }
                        }
                    }

                    BoxWithConstraints(
                        modifier = Modifier
                            .fillMaxWidth()
                            .weight(1f),
                    ) {
                        val twoColumn = maxWidth >= 600.dp

                        val modsListColumn: @Composable (Modifier) -> Unit = { colModifier ->
                            Column(modifier = colModifier) {
                                SmallTitle(
                                    text = "INSTALLED MODS (${modsStatus.mods.size})",
                                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                                )
                                if (modsStatus.mods.isEmpty()) {
                                    Card(
                                        modifier = Modifier.fillMaxWidth(),
                                        insideMargin = PaddingValues(18.dp),
                                    ) {
                                        Text(
                                            text = "No mods installed",
                                            color = MiuixTheme.colorScheme.onSurface,
                                            fontSize = 16.sp,
                                            fontWeight = FontWeight.SemiBold,
                                        )
                                        Spacer(modifier = Modifier.height(6.dp))
                                        Text(
                                            text = "Tap Install Mod (.zip) to import a mod package, or place a folder containing mod_data.json inside:\n${modsStatus.modsDir}/<mod name>/",
                                            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                                            fontSize = 14.sp,
                                            lineHeight = 20.sp,
                                        )
                                        Spacer(modifier = Modifier.height(14.dp))
                                        TextButton(
                                            text = if (installingMod) "Installing..." else "Install Mod (.zip)",
                                            onClick = onPickModZip,
                                            modifier = Modifier.fillMaxWidth(),
                                            enabled = !installingMod,
                                            minHeight = 46.dp,
                                            colors = ButtonDefaults.textButtonColorsPrimary(),
                                        )
                                    }
                                } else {
                                    Card(modifier = Modifier.fillMaxWidth()) {
                                        modsStatus.mods.forEachIndexed { idx, mod ->
                                            if (idx > 0) {
                                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                            }
                                            val iconBitmap = remember(mod.iconPath) { loadModIconBitmap(mod.iconPath) }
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
                                                                .size(46.dp)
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
                                                            onCheckedChange = { enabled ->
                                                                onToggleMod(mod.folder, enabled)
                                                            },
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
                                                        .horizontalScroll(rememberScrollState())
                                                        .padding(start = 16.dp, end = 16.dp, bottom = 12.dp),
                                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                                ) {
                                                    ModTagChip(
                                                        text = mod.folder,
                                                        bg = Color.White.copy(alpha = 0.08f),
                                                        fg = Color(0xFFD0D6E2),
                                                    )
                                                    if (mod.menuButtonCount > 0) {
                                                        ModTagChip(
                                                            text = "Main Menu",
                                                            bg = Color(0xFF1D3554),
                                                            fg = Color(0xFF8AB8FF),
                                                        )
                                                    }
                                                    if (mod.overrideCount > 0) {
                                                        val label = if (mod.overrideCount == 1) "1 override" else "${mod.overrideCount} overrides"
                                                        ModTagChip(
                                                            text = label,
                                                            bg = Color(0xFF1A3A2A),
                                                            fg = Color(0xFF5CE69A),
                                                        )
                                                    }
                                                    if (mod.hasCarTweaks) {
                                                        ModTagChip(
                                                            text = "Car Tweaks",
                                                            bg = Color(0xFF3E2D12),
                                                            fg = Color(0xFFFFCA58),
                                                        )
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                Spacer(modifier = Modifier.height(16.dp))
                            }
                        }

                        val modsInfoColumn: @Composable (Modifier) -> Unit = { colModifier ->
                            Column(modifier = colModifier) {
                                SmallTitle(
                                    text = "MODS FOLDER & ACTIONS",
                                    insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                                )
                                Card(modifier = Modifier.fillMaxWidth()) {
                                    SuperArrow(
                                        title = "Install Mod (.zip)",
                                        summary = if (installingMod) {
                                            "Extracting and validating mod package..."
                                        } else {
                                            "Import a mod .zip containing mod_data.json (optional icon.png and override/)"
                                        },
                                        rightText = if (installingMod) "Installing..." else "Browse",
                                        enabled = !installingMod,
                                        onClick = onPickModZip,
                                    )
                                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                    BasicComponent(
                                        title = "Install Path",
                                        summary = "${modsStatus.modsDir}/<mod name>/mod_data.json",
                                    )
                                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                    SuperArrow(
                                        title = "Rescan Mods Folder",
                                        summary = "Reloads mod_data.json manifests and override index from storage",
                                        rightText = "Refresh",
                                        onClick = onRefreshMods,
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
                                    val statusText: String
                                    val statusColor: Color
                                    when {
                                        modNotice.isNotBlank() && !modNoticeOk -> {
                                            statusText = modNotice
                                            statusColor = Color(0xFFFF8A80)
                                        }
                                        modNotice.isNotBlank() -> {
                                            statusText = modNotice
                                            statusColor = Color(0xFF5CE69A)
                                        }
                                        modsStatus.pendingRestart -> {
                                            statusText = "Mod state changed — tap Apply & Restart to reload Main Menu buttons and asset overrides."
                                            statusColor = Color(0xFFFFCA58)
                                        }
                                        else -> {
                                            statusText = "Main Menu buttons and car overrides load cleanly on startup. Toggling a mod saves a .disabled marker inside its folder."
                                            statusColor = MiuixTheme.colorScheme.onSurfaceVariantSummary
                                        }
                                    }
                                    Text(
                                        text = statusText,
                                        color = statusColor,
                                        fontSize = 14.sp,
                                        lineHeight = 20.sp,
                                    )
                                    Spacer(modifier = Modifier.height(14.dp))
                                    TextButton(
                                        text = if (modsStatus.pendingRestart) "Apply & Restart *" else "Apply & Restart",
                                        onClick = onApplyAndRestart,
                                        modifier = Modifier.fillMaxWidth(),
                                        enabled = !installingMod,
                                        minHeight = 48.dp,
                                        colors = if (modsStatus.pendingRestart) {
                                            ButtonDefaults.textButtonColorsPrimary()
                                        } else {
                                            ButtonDefaults.textButtonColors()
                                        },
                                    )
                                }
                                Spacer(modifier = Modifier.height(16.dp))
                            }
                        }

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
                                            onPickZip()
                                        } else {
                                            MC3DActivity.nativeSetPendingUseCustom(enabled)
                                            onRefresh()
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
                                    onClick = onPickZip,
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
                                    onClick = onApplyAndRestart,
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

                        if (activeTab == "mods") {
                            if (twoColumn) {
                                Row(
                                    modifier = Modifier.fillMaxSize(),
                                    horizontalArrangement = Arrangement.spacedBy(16.dp),
                                ) {
                                    modsListColumn(
                                        Modifier
                                            .weight(1.1f)
                                            .verticalScroll(rememberScrollState()),
                                    )
                                    modsInfoColumn(
                                        Modifier
                                            .weight(0.9f)
                                            .verticalScroll(rememberScrollState()),
                                    )
                                }
                            } else {
                                Column(
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .verticalScroll(rememberScrollState()),
                                ) {
                                    modsListColumn(Modifier.fillMaxWidth())
                                    modsInfoColumn(Modifier.fillMaxWidth())
                                }
                            }
                        } else {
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
                                onRefresh()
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
    }
}
