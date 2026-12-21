package io.github.mininxd.mc3dr.web

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.ComposeViewport
import io.github.mininxd.mc3dr.web.res.Res
import io.github.mininxd.mc3dr.web.res.logo
import kotlin.js.ExperimentalWasmJsInterop
import kotlinx.browser.window
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.jetbrains.compose.resources.painterResource
import org.w3c.dom.events.Event
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.Switch
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import top.yukonga.miuix.kmp.theme.lightColorScheme

private data class SettingsDestination(
    val id: String,
    val title: String,
    val summary: String,
)

// On narrow screens (phone width), null activeId shows the Android Settings Home menu.
// On wide screens (tablet/desktop >= 820dp), defaults to "overview" side-by-side.
private fun parseHashSection(): String? {
    val raw = window.location.hash.removePrefix("#").trimStart('/').lowercase()
    if (raw.isEmpty() || raw == "home" || raw == "settings") return null
    if (raw == "overview") return "overview"
    if (raw == "about") return "about"
    if (raw == "sdk" || raw == "modding-sdk") return "modding-sdk"
    if (raw.startsWith("docs/")) {
        val candidate = raw.removePrefix("docs/")
        return WebData.DOC_SECTIONS.find { it.id == candidate }?.id ?: "install"
    }
    return WebData.DOC_SECTIONS.find { it.id == raw }?.id
}

private fun syncHash(sectionId: String?) {
    val target = when (sectionId) {
        null -> "#/settings"
        "overview" -> "#/overview"
        "about" -> "#/about"
        else -> "#/docs/$sectionId"
    }
    if (window.location.hash != target) {
        window.location.hash = target
    }
}

@OptIn(ExperimentalComposeUiApi::class, ExperimentalWasmJsInterop::class)
fun main() {
    ComposeViewport("ComposeTarget") {
        Mc3drSettingsApp()
    }
}

@OptIn(ExperimentalWasmJsInterop::class)
@Composable
private fun Mc3drSettingsApp() {
    val systemDark = isSystemInDarkTheme()
    var darkOverride by remember { mutableStateOf<Boolean?>(null) }
    val darkTheme = darkOverride ?: systemDark
    val colors = remember(darkTheme) {
        if (darkTheme) darkColorScheme() else lightColorScheme()
    }

    var mobileActiveId by remember { mutableStateOf(parseHashSection()) }
    var desktopSelectedId by remember { mutableStateOf(parseHashSection() ?: "overview") }
    val showSearch = remember { mutableStateOf(false) }
    var toastMsg by remember { mutableStateOf<String?>(null) }

    val listScroll = rememberScrollState()
    val detailScroll = rememberScrollState()
    val scope = rememberCoroutineScope()

    DisposableEffect(Unit) {
        val listener: (Event) -> Unit = {
            val parsed = parseHashSection()
            mobileActiveId = parsed
            if (parsed != null) desktopSelectedId = parsed
        }
        window.addEventListener("hashchange", listener)
        onDispose { window.removeEventListener("hashchange", listener) }
    }

    fun selectSection(id: String) {
        desktopSelectedId = id
        mobileActiveId = id
        syncHash(id)
        scope.launch { detailScroll.scrollTo(0) }
    }

    fun navigateBackToSettingsList() {
        mobileActiveId = null
        syncHash(null)
    }

    fun copyToClipboard(text: String) {
        runCatching {
            window.navigator.clipboard.writeText(text)
        }
        toastMsg = "Copied to clipboard"
    }

    LaunchedEffect(toastMsg) {
        if (toastMsg != null) {
            delay(1800)
            toastMsg = null
        }
    }

    MiuixTheme(colors = colors) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(MiuixTheme.colorScheme.surface),
        ) {
            BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
                val twoPane = maxWidth >= 820.dp

                if (twoPane) {
                    Row(modifier = Modifier.fillMaxSize()) {
                        // Left Master Pane — Android / HyperOS Settings Menu
                        Column(
                            modifier = Modifier
                                .width(348.dp)
                                .fillMaxHeight()
                                .background(MiuixTheme.colorScheme.surface),
                        ) {
                            SettingsListTopBar(
                                onOpenSearch = { showSearch.value = true },
                                darkTheme = darkTheme,
                                onToggleTheme = { darkOverride = !darkTheme },
                            )
                            Column(
                                modifier = Modifier
                                    .weight(1f)
                                    .verticalScroll(listScroll)
                                    .padding(horizontal = 14.dp, vertical = 8.dp),
                                verticalArrangement = Arrangement.spacedBy(12.dp),
                            ) {
                                SettingsMenuContent(
                                    selectedId = desktopSelectedId,
                                    darkTheme = darkTheme,
                                    onToggleDark = { darkOverride = it },
                                    onSelect = ::selectSection,
                                    onOpenSearch = { showSearch.value = true },
                                )
                                Spacer(modifier = Modifier.height(16.dp))
                            }
                        }

                        // Subtle Android Settings Pane Divider
                        Box(
                            modifier = Modifier
                                .width(1.dp)
                                .fillMaxHeight()
                                .background(MiuixTheme.colorScheme.dividerLine),
                        )

                        // Right Detail Pane — Active Subpage
                        val meta = WebData.DOC_SECTIONS.find { it.id == desktopSelectedId }
                            ?: WebData.DOC_SECTIONS.first()
                        Column(
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxHeight(),
                        ) {
                            SettingsDetailTopBar(
                                title = meta.title,
                                subtitle = meta.summary,
                                showBack = false,
                                onBack = {},
                                onOpenSearch = { showSearch.value = true },
                            )
                            HorizontalDivider()
                            Box(
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxWidth()
                                    .verticalScroll(detailScroll),
                                contentAlignment = Alignment.TopCenter,
                            ) {
                                Box(
                                    modifier = Modifier
                                        .widthIn(max = 820.dp)
                                        .fillMaxWidth()
                                        .padding(horizontal = 24.dp, vertical = 18.dp),
                                ) {
                                    SectionDetailContent(
                                        sectionId = desktopSelectedId,
                                        darkTheme = darkTheme,
                                        onNavigateSection = ::selectSection,
                                        onOpenUrl = { url -> window.open(url, "_blank") },
                                        onCopy = ::copyToClipboard,
                                    )
                                }
                            }
                        }
                    }
                } else {
                    // Phone Viewport — Single Pane Android Settings + Drill-down Subpage
                    val activeId = mobileActiveId
                    if (activeId == null) {
                        Column(modifier = Modifier.fillMaxSize()) {
                            SettingsListTopBar(
                                onOpenSearch = { showSearch.value = true },
                                darkTheme = darkTheme,
                                onToggleTheme = { darkOverride = !darkTheme },
                            )
                            Column(
                                modifier = Modifier
                                    .weight(1f)
                                    .verticalScroll(listScroll)
                                    .padding(horizontal = 14.dp, vertical = 8.dp),
                                verticalArrangement = Arrangement.spacedBy(12.dp),
                            ) {
                                SettingsMenuContent(
                                    selectedId = null,
                                    darkTheme = darkTheme,
                                    onToggleDark = { darkOverride = it },
                                    onSelect = ::selectSection,
                                    onOpenSearch = { showSearch.value = true },
                                )
                                Spacer(modifier = Modifier.height(24.dp))
                            }
                        }
                    } else {
                        val meta = WebData.DOC_SECTIONS.find { it.id == activeId }
                            ?: WebData.DOC_SECTIONS.first()
                        Column(modifier = Modifier.fillMaxSize()) {
                            SettingsDetailTopBar(
                                title = meta.title,
                                subtitle = null,
                                showBack = true,
                                onBack = ::navigateBackToSettingsList,
                                onOpenSearch = { showSearch.value = true },
                            )
                            HorizontalDivider()
                            Column(
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxWidth()
                                    .verticalScroll(detailScroll)
                                    .padding(horizontal = 14.dp, vertical = 14.dp),
                            ) {
                                SectionDetailContent(
                                    sectionId = activeId,
                                    darkTheme = darkTheme,
                                    onNavigateSection = ::selectSection,
                                    onOpenUrl = { url -> window.open(url, "_blank") },
                                    onCopy = ::copyToClipboard,
                                )
                                Spacer(modifier = Modifier.height(28.dp))
                            }
                        }
                    }
                }
            }

            AnimatedVisibility(
                visible = toastMsg != null,
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .padding(bottom = 22.dp),
            ) {
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(20.dp))
                        .background(MiuixTheme.colorScheme.primary)
                        .padding(horizontal = 16.dp, vertical = 10.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Icon(
                        imageVector = WebIcons.Check,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(16.dp),
                    )
                    Text(
                        text = toastMsg ?: "",
                        color = Color.White,
                        fontSize = 13.sp,
                        fontWeight = FontWeight.SemiBold,
                    )
                }
            }

            SearchDialogModal(
                show = showSearch,
                onSelectSection = ::selectSection,
            )
        }
    }
}

@Composable
private fun SettingsListTopBar(
    onOpenSearch: () -> Unit,
    darkTheme: Boolean,
    onToggleTheme: () -> Unit,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = 18.dp, end = 10.dp, top = 16.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Column {
            Text(
                text = "Settings",
                fontSize = 26.sp,
                fontWeight = FontWeight.Bold,
                color = MiuixTheme.colorScheme.onSurface,
            )
            Text(
                text = "MC3D Remix Android",
                fontSize = 12.sp,
                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onOpenSearch) {
                Icon(
                    imageVector = WebIcons.Search,
                    contentDescription = "Search settings",
                    tint = MiuixTheme.colorScheme.onSurface,
                    modifier = Modifier.size(20.dp),
                )
            }
            IconButton(onClick = onToggleTheme) {
                Icon(
                    imageVector = if (darkTheme) WebIcons.Sun else WebIcons.Moon,
                    contentDescription = "Toggle theme",
                    tint = MiuixTheme.colorScheme.onSurface,
                    modifier = Modifier.size(20.dp),
                )
            }
        }
    }
}

@Composable
private fun SettingsDetailTopBar(
    title: String,
    subtitle: String?,
    showBack: Boolean,
    onBack: () -> Unit,
    onOpenSearch: () -> Unit,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(MiuixTheme.colorScheme.surface)
            .padding(
                start = if (showBack) 6.dp else 24.dp,
                end = 14.dp,
                top = 14.dp,
                bottom = 12.dp,
            ),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (showBack) {
            IconButton(onClick = onBack) {
                Icon(
                    imageVector = WebIcons.ArrowBack,
                    contentDescription = "Back to Settings",
                    tint = MiuixTheme.colorScheme.onSurface,
                    modifier = Modifier.size(22.dp),
                )
            }
            Spacer(modifier = Modifier.width(4.dp))
        }
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = title,
                fontSize = if (showBack) 19.sp else 21.sp,
                fontWeight = FontWeight.Bold,
                color = MiuixTheme.colorScheme.onSurface,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            if (!subtitle.isNullOrEmpty()) {
                Text(
                    text = subtitle,
                    fontSize = 12.sp,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        IconButton(onClick = onOpenSearch) {
            Icon(
                imageVector = WebIcons.Search,
                contentDescription = "Search",
                tint = MiuixTheme.colorScheme.onSurfaceVariantActions,
                modifier = Modifier.size(20.dp),
            )
        }
    }
}

@Composable
private fun SettingsMenuContent(
    selectedId: String?,
    darkTheme: Boolean,
    onToggleDark: (Boolean) -> Unit,
    onSelect: (String) -> Unit,
    onOpenSearch: () -> Unit,
) {
    SettingsSearchPill(
        placeholder = "Search settings, cheats & APIs",
        onClick = onOpenSearch,
    )

    // HyperOS "My device" style top app identity card
    Card(modifier = Modifier.fillMaxWidth()) {
        val deviceSelected = selectedId == "overview"
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(
                    if (deviceSelected) MiuixTheme.colorScheme.primary.copy(alpha = 0.12f)
                    else Color.Transparent,
                )
                .clickable { onSelect("overview") }
                .padding(horizontal = 14.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(
                modifier = Modifier
                    .size(44.dp)
                    .clip(RoundedCornerShape(11.dp))
                    .background(Color(0xFF0E1014))
                    .padding(6.dp),
                contentAlignment = Alignment.Center,
            ) {
                Image(
                    painter = painterResource(Res.drawable.logo),
                    contentDescription = "MC3D Remix",
                    contentScale = ContentScale.Fit,
                    modifier = Modifier.fillMaxSize(),
                )
            }
            Spacer(modifier = Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = "MC3D Remix",
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Bold,
                    color = if (deviceSelected) MiuixTheme.colorScheme.primary else MiuixTheme.colorScheme.onSurface,
                )
                Text(
                    text = "Android 10+ · ARM64-v8a · Vulkan 1.1",
                    fontSize = 12.sp,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Icon(
                imageVector = WebIcons.ChevronRight,
                contentDescription = null,
                tint = if (deviceSelected) MiuixTheme.colorScheme.primary else MiuixTheme.colorScheme.onSurfaceVariantActions,
                modifier = Modifier.size(16.dp),
            )
        }
    }

    SmallTitle(
        text = "SETUP & CONNECTIVITY",
        insideMargin = PaddingValues(horizontal = 6.dp, vertical = 0.dp),
    )
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth()) {
            SettingsMenuRow(
                title = "Installation & ISO Setup",
                summary = "Requirements, Import .ISO & Verify Files",
                icon = WebIcons.Download,
                iconBg = SquircleBlue,
                selected = selectedId == "install",
                onClick = { onSelect("install") },
            )
            SettingsDivider()
            SettingsMenuRow(
                title = "Online Career Cruise",
                summary = "Green race rooms, flares & Server Status",
                icon = WebIcons.Globe,
                iconBg = SquircleGreen,
                selected = selectedId == "multiplayer",
                onClick = { onSelect("multiplayer") },
            )
            SettingsDivider()
            SettingsMenuRow(
                title = "Controls & Quick Chat",
                summary = "Touch HUD, Xbox controller & RS banks",
                icon = WebIcons.Gamepad,
                iconBg = SquircleTeal,
                selected = selectedId == "controls",
                onClick = { onSelect("controls") },
            )
        }
    }

    SmallTitle(
        text = "TUNING & GAMEPLAY",
        insideMargin = PaddingValues(horizontal = 6.dp, vertical = 0.dp),
    )
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth()) {
            SettingsMenuRow(
                title = "Display & Audio",
                summary = "Render Scale, OpenSL ES & AAudio",
                icon = WebIcons.Sliders,
                iconBg = SquirclePurple,
                selected = selectedId == "audio-graphics",
                onClick = { onSelect("audio-graphics") },
            )
            SettingsDivider()
            SettingsMenuRow(
                title = "Cheats & Fair Play",
                summary = "20 cheat codes & PublicCheat lock",
                icon = WebIcons.Bolt,
                iconBg = SquircleAmber,
                selected = selectedId == "cheats",
                onClick = { onSelect("cheats") },
            )
        }
    }

    SmallTitle(
        text = "DEVELOPER & SYSTEM",
        insideMargin = PaddingValues(horizontal = 6.dp, vertical = 0.dp),
    )
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth()) {
            SettingsMenuRow(
                title = "Modding SDK",
                summary = "Lua 5.4, TypeScript, .mesh & mc3.* APIs",
                icon = WebIcons.Code,
                iconBg = SquircleIndigo,
                selected = selectedId == "modding-sdk",
                onClick = { onSelect("modding-sdk") },
            )
            SettingsDivider()
            SettingsMenuRow(
                title = "System & Architecture",
                summary = "XDK 5849 recomp & Gradle build",
                icon = WebIcons.Cpu,
                iconBg = SquircleSlate,
                selected = selectedId == "build",
                onClick = { onSelect("build") },
            )
            SettingsDivider()
            SettingsMenuRow(
                title = "Troubleshooting",
                summary = "Storage, audio stutter & MP room help",
                icon = WebIcons.HelpCircle,
                iconBg = SquircleOrange,
                selected = selectedId == "troubleshooting",
                onClick = { onSelect("troubleshooting") },
            )
            SettingsDivider()
            SettingsMenuRow(
                title = "About & Legal",
                summary = "Engine stack, milestones & license",
                icon = WebIcons.Info,
                iconBg = SquircleDarkGray,
                selected = selectedId == "about",
                onClick = { onSelect("about") },
            )
        }
    }

    SmallTitle(
        text = "APPEARANCE",
        insideMargin = PaddingValues(horizontal = 6.dp, vertical = 0.dp),
    )
    Card(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clickable { onToggleDark(!darkTheme) }
                .padding(horizontal = 14.dp, vertical = 11.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            SettingsSquircleIcon(
                icon = if (darkTheme) WebIcons.Moon else WebIcons.Sun,
                backgroundColor = SquircleDarkGray,
            )
            Spacer(modifier = Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = "Dark mode",
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Medium,
                    color = MiuixTheme.colorScheme.onSurface,
                )
                Text(
                    text = if (darkTheme) "On" else "Off",
                    fontSize = 12.sp,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                )
            }
            Switch(
                checked = darkTheme,
                onCheckedChange = onToggleDark,
            )
        }
    }
}
