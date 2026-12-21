package io.github.mininxd.mc3dr.web

import androidx.compose.animation.AnimatedVisibility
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
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.ComposeViewport
import kotlin.js.ExperimentalWasmJsInterop
import kotlinx.browser.window
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.w3c.dom.events.Event
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.MiuixScrollBehavior
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.TabRowWithContour
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TopAppBar
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import top.yukonga.miuix.kmp.theme.lightColorScheme

private enum class PageRoute {
    Home,
    Docs,
    About,
}

private data class NavRoute(
    val page: PageRoute,
    val section: String,
)

private fun parseLocationHash(): NavRoute {
    val raw = window.location.hash.removePrefix("#").trimStart('/')
    if (raw.isEmpty() || raw == "home") return NavRoute(PageRoute.Home, "install")
    if (raw == "about") return NavRoute(PageRoute.About, "install")
    if (raw == "sdk" || raw == "modding-sdk") return NavRoute(PageRoute.Docs, "modding-sdk")
    if (raw.startsWith("docs")) {
        val parts = raw.split("/")
        val candidate = parts.getOrNull(1) ?: "install"
        val valid = WebData.DOC_SECTIONS.any { it.id == candidate }
        return NavRoute(PageRoute.Docs, if (valid) candidate else "install")
    }
    return NavRoute(PageRoute.Home, "install")
}

private fun syncHash(route: NavRoute) {
    val nextHash = when (route.page) {
        PageRoute.Home -> "#/home"
        PageRoute.Docs -> "#/docs/${route.section}"
        PageRoute.About -> "#/about"
    }
    if (window.location.hash != nextHash) {
        window.location.hash = nextHash
    }
}

@OptIn(ExperimentalComposeUiApi::class, ExperimentalWasmJsInterop::class)
fun main() {
    ComposeViewport("ComposeTarget") {
        Mc3drWebApp()
    }
}

@OptIn(ExperimentalWasmJsInterop::class)
@Composable
private fun Mc3drWebApp() {
    val systemDark = isSystemInDarkTheme()
    var darkOverride by remember { mutableStateOf<Boolean?>(null) }
    val darkTheme = darkOverride ?: systemDark
    val colors = remember(darkTheme) {
        if (darkTheme) darkColorScheme() else lightColorScheme()
    }

    var route by remember { mutableStateOf(parseLocationHash()) }
    val showSearch = remember { mutableStateOf(false) }
    var toastMsg by remember { mutableStateOf<String?>(null) }
    val scrollState = rememberScrollState()
    val scope = rememberCoroutineScope()

    DisposableEffect(Unit) {
        val listener: (Event) -> Unit = {
            route = parseLocationHash()
        }
        window.addEventListener("hashchange", listener)
        onDispose { window.removeEventListener("hashchange", listener) }
    }

    fun navigate(page: PageRoute, section: String = route.section) {
        val next = NavRoute(page, section)
        route = next
        syncHash(next)
        scope.launch { scrollState.scrollTo(0) }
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

    val topTabIndex = when {
        route.page == PageRoute.Home -> 0
        route.page == PageRoute.Docs && route.section == "modding-sdk" -> 2
        route.page == PageRoute.Docs -> 1
        else -> 3
    }

    MiuixTheme(colors = colors) {
        val scrollBehavior = MiuixScrollBehavior()
        Scaffold(
            modifier = Modifier.fillMaxSize(),
            containerColor = MiuixTheme.colorScheme.surface,
            topBar = {
                TopAppBar(
                    title = "MC3D Remix",
                    largeTitle = "MC3D Remix Docs",
                    scrollBehavior = scrollBehavior,
                    actions = {
                        IconButton(onClick = { showSearch.value = true }) {
                            Icon(
                                imageVector = WebIcons.Search,
                                contentDescription = "Search docs & SDK",
                                tint = MiuixTheme.colorScheme.onSurface,
                                modifier = Modifier.size(21.dp),
                            )
                        }
                        IconButton(onClick = { darkOverride = !darkTheme }) {
                            Icon(
                                imageVector = if (darkTheme) WebIcons.Sun else WebIcons.Moon,
                                contentDescription = "Toggle theme",
                                tint = MiuixTheme.colorScheme.onSurface,
                                modifier = Modifier.size(21.dp),
                            )
                        }
                        Spacer(modifier = Modifier.width(6.dp))
                    },
                )
            },
        ) { contentPadding ->
            Box(modifier = Modifier.fillMaxSize()) {
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(top = contentPadding.calculateTopPadding())
                        .verticalScroll(scrollState),
                ) {
                    CenteredPageColumn(verticalGap = 0) {
                        TabRowWithContour(
                            tabs = listOf("Home", "Docs", "Modding SDK", "About"),
                            selectedTabIndex = topTabIndex,
                            onTabSelected = { idx ->
                                when (idx) {
                                    0 -> navigate(PageRoute.Home)
                                    1 -> navigate(
                                        PageRoute.Docs,
                                        if (route.section == "modding-sdk") "install" else route.section,
                                    )
                                    2 -> navigate(PageRoute.Docs, "modding-sdk")
                                    else -> navigate(PageRoute.About)
                                }
                            },
                            modifier = Modifier.fillMaxWidth(),
                        )
                    }

                    when (route.page) {
                        PageRoute.Home -> HomeScreen(
                            darkTheme = darkTheme,
                            onNavigateDocs = { sec -> navigate(PageRoute.Docs, sec) },
                            onNavigateAbout = { navigate(PageRoute.About) },
                            onCopy = ::copyToClipboard,
                        )
                        PageRoute.Docs -> DocsScreen(
                            activeSection = route.section,
                            darkTheme = darkTheme,
                            onSelectSection = { sec -> navigate(PageRoute.Docs, sec) },
                            onCopy = ::copyToClipboard,
                        )
                        PageRoute.About -> AboutScreen(
                            onNavigateDocs = { sec -> navigate(PageRoute.Docs, sec) },
                            onOpenUrl = { url -> window.open(url, "_blank") },
                        )
                    }

                    Spacer(modifier = Modifier.padding(bottom = 28.dp))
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
                            .background(Mc3Red)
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
            }

            SearchDialogModal(
                show = showSearch,
                onSelectSection = { sec -> navigate(PageRoute.Docs, sec) },
            )
        }
    }
}
