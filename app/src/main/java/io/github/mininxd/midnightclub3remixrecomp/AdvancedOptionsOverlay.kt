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
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.ViewCompositionStrategy
import androidx.compose.ui.text.font.FontWeight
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
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.SmallTopAppBar
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import java.io.File

@Immutable
private data class ModEntryUi(
    val folder: String,
    val modName: String,
    val description: String,
    val author: String,
    val version: String,
    val loadOrder: Int,
    val enabled: Boolean,
    val hasScript: Boolean = false,
    val scriptLoaded: Boolean = false,
    val overrideCount: Int = 0,
    val iconPath: String = "",
    val menuButtonCount: Int = 0,
    val hasCarTweaks: Boolean = false,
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
                    hasScript = m.optBoolean("hasScript", false),
                    scriptLoaded = m.optBoolean("scriptLoaded", false),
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

// Hosts the Miuix Jetpack Compose Advanced Options (Mods) UI directly as a floating overlay
// inside MC3DActivity's SDL layout — no second Activity, no swapchain teardown.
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
    private val modsState: MutableState<ModsStatusUi> = mutableStateOf(ModsStatusUi())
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
        modsState.value = loadModsStatus()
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
                    AdvancedOptionsModsContent(
                        modsStatus = modsState.value,
                        installingMod = installingModState.value,
                        modNotice = modNoticeState.value,
                        modNoticeOk = modNoticeOkState.value,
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
                        onApplyAndRestart = {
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
        installingModState.value = false
    }

    fun onDriverImportFinished() {
        modsState.value = loadModsStatus()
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
private fun AdvancedOptionsModsContent(
    modsStatus: ModsStatusUi,
    installingMod: Boolean,
    modNotice: String,
    modNoticeOk: Boolean,
    onRefreshMods: () -> Unit,
    onPickModZip: () -> Unit,
    onToggleMod: (String, Boolean) -> Unit,
    onApplyAndRestart: () -> Unit,
    onClose: () -> Unit,
) {
    val enabledModCount = modsStatus.mods.count { it.enabled }
    val badgeText = if (enabledModCount > 0) "$enabledModCount Active" else "${modsStatus.mods.size} Installed"
    val badgeBg = if (enabledModCount > 0) Color(0xFF1A3A2A) else Color(0xFF232C3B)
    val badgeFg = if (enabledModCount > 0) Color(0xFF5CE69A) else Color(0xFF8AB8FF)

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
                        title = "Mods",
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
                BoxWithConstraints(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(innerPadding)
                        .padding(horizontal = 16.dp),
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
                                        text = "Tap Install Mod (.zip) to import a mod package containing mod_data.json and main.lua (optional icon.png and override/).",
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
                                                if (mod.hasScript) {
                                                    ModTagChip(
                                                        text = if (mod.scriptLoaded) "Lua" else "Lua (err)",
                                                        bg = if (mod.scriptLoaded) Color(0xFF282454) else Color(0xFF4A1F1F),
                                                        fg = if (mod.scriptLoaded) Color(0xFFA9B4FF) else Color(0xFFFF8A80),
                                                    )
                                                }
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
                                text = "INSTALL & MANAGE",
                                insideMargin = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                            )
                            Card(modifier = Modifier.fillMaxWidth()) {
                                SuperArrow(
                                    title = "Install Mod (.zip)",
                                    summary = if (installingMod) {
                                        "Extracting and validating mod package..."
                                    } else {
                                        "Import a mod .zip with mod_data.json and main.lua (optional icon.png & override/)"
                                    },
                                    rightText = if (installingMod) "Installing..." else "Browse",
                                    enabled = !installingMod,
                                    onClick = onPickModZip,
                                )
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                BasicComponent(
                                    title = "Mods Folder",
                                    summary = "${modsStatus.modsDir}/<mod name>/",
                                )
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                SuperArrow(
                                    title = "Rescan Mods Folder",
                                    summary = "Reloads manifests, Lua scripts, and override index",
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
                                        statusText = "Mods changed — tap Apply & Restart to reload Main Menu buttons and scripts."
                                        statusColor = Color(0xFFFFCA58)
                                    }
                                    else -> {
                                        statusText = "Mods run on startup using the embedded Lua 5.4 SDK. Toggle switches save a .disabled marker."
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
                }
            }
        }
    }
}
