package io.github.mininxd.mc3dr.web

import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.TabRowWithContour
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperDialog
import top.yukonga.miuix.kmp.theme.MiuixTheme

@Composable
fun SectionDetailContent(
    sectionId: String,
    darkTheme: Boolean,
    onNavigateSection: (String) -> Unit,
    onOpenUrl: (String) -> Unit,
    onCopy: (String) -> Unit,
) {
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        when (sectionId) {
            "overview" -> OverviewScreen(
                darkTheme = darkTheme,
                onNavigateSection = onNavigateSection,
                onOpenUrl = onOpenUrl,
                onCopy = onCopy,
            )
            "install" -> InstallSection(onCopy)
            "controls" -> ControlsSection()
            "multiplayer" -> MultiplayerSection(darkTheme)
            "cheats" -> CheatsSection(darkTheme, onCopy)
            "audio-graphics" -> AudioGraphicsSection()
            "modding-sdk" -> ModdingSdkSection(darkTheme, onCopy)
            "build" -> BuildArchitectureSection(onCopy)
            "troubleshooting" -> TroubleshootingSection()
            "about" -> AboutScreen(
                onNavigateDocs = onNavigateSection,
                onOpenUrl = onOpenUrl,
            )
            else -> OverviewScreen(
                darkTheme = darkTheme,
                onNavigateSection = onNavigateSection,
                onOpenUrl = onOpenUrl,
                onCopy = onCopy,
            )
        }
    }
}

@Composable
private fun InstallSection(onCopy: (String) -> Unit) {
    SmallTitle("SYSTEM REQUIREMENTS", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(
                "Android 10+ (API 29 or higher), 64-bit ARM (arm64-v8a) processor.",
                "GPU with Vulkan 1.1 support.",
                "Your own legal original Xbox copy of Midnight Club 3: DUB Edition Remix (.iso or extracted folder).",
                "Physical Xbox or Bluetooth controller recommended; full touch controls are also built in.",
            ).forEachIndexed { idx, line ->
                Text(line, fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurface)
                if (idx < 3) HorizontalDivider()
            }
        }
    }

    SmallTitle("FIRST-LAUNCH SETUP & VERIFY FILES", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            CodeBlockCard(
                code = WebData.GAME_DATA_PATH,
                note = "Allow All files access (Manage External Storage) when prompted so game assets can be stored here.",
                onCopy = onCopy,
            )
            Text(
                "1. Choose Download Data or Import .ISO to pick your .iso / .xiso from anywhere on phone storage. Extraction runs automatically.",
                fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurface,
            )
            HorizontalDivider()
            Text(
                "2. Open Main Menu > Options > Verify Files anytime to repair missing assets without touching your saved game options.",
                fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
    }
}

@Composable
private fun ControlsSection() {
    var tab by remember { mutableIntStateOf(0) }
    TabRowWithContour(
        tabs = listOf("Touchscreen HUD", "Xbox / Bluetooth Gamepad"),
        selectedTabIndex = tab,
        onTabSelected = { tab = it },
        modifier = Modifier.fillMaxWidth(),
    )

    if (tab == 0) {
        BindingsCard("Driving Touch Controls", "Contextual buttons fade out when a physical controller is active.", WebData.TOUCH_DRIVING_CONTROLS)
        BindingsCard("Menus, Garage & Customization", "Tailor touch layouts live via Options > Touchscreen Options.", WebData.TOUCH_CONTEXT_CONTROLS)
    } else {
        BindingsCard("Default Controller Bindings", "Plug-and-play controller support with persistent remapping & deadzones.", WebData.GAMEPAD_CONTROLS)
        SmallTitle("ONLINE QUICK CHAT (RIGHT STICK)", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Flick Right Stick Up or Down online to pick from 4-way preset banks:", fontSize = 13.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary)
                QuickChatBankCard("RS Up (Bank 1/2)", WebData.QUICK_CHAT_BANK_1)
                HorizontalDivider()
                QuickChatBankCard("RS Down (Bank 2/2)", WebData.QUICK_CHAT_BANK_2)
            }
        }
    }
}

@Composable
private fun BindingsCard(title: String, subtitle: String, rows: List<ControlBindingRow>) {
    SmallTitle(title.uppercase(), insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
            Text(
                text = subtitle,
                fontSize = 12.sp,
                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 6.dp),
            )
            rows.forEach { r ->
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                Column(
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp),
                    verticalArrangement = Arrangement.spacedBy(2.dp),
                ) {
                    Text(r.control, fontSize = 12.sp, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.SemiBold, color = MiuixTheme.colorScheme.primary)
                    Text(r.action, fontSize = 14.sp, fontWeight = FontWeight.Medium, color = MiuixTheme.colorScheme.onSurface)
                    if (!r.notes.isNullOrEmpty()) {
                        Text(r.notes, fontSize = 12.sp, lineHeight = 17.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary)
                    }
                }
            }
        }
    }
}

@Composable
private fun QuickChatBankCard(title: String, items: List<Pair<String, String>>) {
    Column(modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp), verticalArrangement = Arrangement.spacedBy(5.dp)) {
        Text(title, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = MiuixTheme.colorScheme.primary)
        items.forEach { (dir, msg) ->
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text(dir, fontSize = 12.sp, fontFamily = FontFamily.Monospace, color = MiuixTheme.colorScheme.onSurfaceVariantActions)
                Text(msg, fontSize = 13.sp, fontWeight = FontWeight.Medium, color = MiuixTheme.colorScheme.onSurface)
            }
        }
    }
}

@Composable
private fun MultiplayerSection(darkTheme: Boolean) {
    SmallTitle("CONNECTING ONLINE", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(
                "Open Options > Networking to enable Online Mode, set your Nickname, and pick a Room Name ('Public' for open lobbies or a shared custom name for private cruise).",
                fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurface,
            )
            Text(
                "In Cruise, nearby players appear live on your radar and city streets with custom visual mods and HUD Quick Chat.",
                fontSize = 13.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
    }

    SmallTitle("HOSTING & JOINING RACE ROOMS", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                BadgePill("Green Map Circle", BadgeTone.Green, darkTheme)
                BadgePill("Gold Arcade Mode", BadgeTone.Gold, darkTheme)
            }
            listOf(
                "1. Create a Room: Drive to any red optional race circle and tap Flash Headlights. Both map circle and 3D flare turn green.",
                "2. Join a Room: Pull up to the green flare and tap Flash Headlights to join.",
                "3. Start the Race: Hold Flash Headlights as host to launch everyone together on staggered road-probed starting grid slots.",
                "4. Synchronized Start & Finish: Racers wait at 'Waiting for players (1/2)' before 3-2-1-GO!, and podium finishes post to HUD chat.",
            ).forEachIndexed { idx, line ->
                Text(line, fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurface)
                if (idx < 3) HorizontalDivider()
            }
        }
    }

    SmallTitle("SERVER STATUS & USER ID", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(
                "Open Options > Networking > Server Status to view live connection status, active room, and city player counts. Tap the center of the screen to copy your User ID.",
                fontSize = 13.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
    }
}

@Composable
private fun CheatsSection(darkTheme: Boolean, onCopy: (String) -> Unit) {
    var catTab by remember { mutableIntStateOf(0) }
    var search by remember { mutableStateOf("") }
    val showArcadeTip = remember { mutableStateOf(false) }

    val filtered = remember(catTab, search) {
        val sq = search.trim().lowercase()
        WebData.CHEAT_LIST.filter { c ->
            val catOk = when (catTab) {
                1 -> c.category == "port"
                2 -> c.category == "native"
                else -> true
            }
            val textOk = sq.isEmpty() ||
                c.code.lowercase().contains(sq) ||
                c.effect.lowercase().contains(sq) ||
                c.aliases.any { it.lowercase().contains(sq) }
            catOk && textOk
        }
    }

    SmallTitle("PUBLIC ROOM FAIR-PLAY RULES", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(
                "Enabling gameplay cheats routes Career Cruise sessions to PublicCheat (or custom room names). Arcade Mode is allowed inside Public when enabled by the host; Zone specials auto-disable in multiplayer races.",
                fontSize = 13.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
            SuperArrow(
                title = "Multiplayer Arcade Mode Rules",
                summary = "Tap to view how host Arcade power-ups work online",
                onClick = { showArcadeTip.value = true },
            )
        }
    }

    TabRowWithContour(
        tabs = listOf(
            "All (${WebData.CHEAT_LIST.size})",
            "Port (${WebData.CHEAT_LIST.count { it.category == "port" }})",
            "Native (${WebData.CHEAT_LIST.count { it.category == "native" }})",
        ),
        selectedTabIndex = catTab,
        onTabSelected = { catTab = it },
        modifier = Modifier.fillMaxWidth(),
    )

    Mc3SearchInput(
        value = search,
        onValueChange = { search = it },
        placeholder = "Filter cheat code or effect...",
    )

    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth()) {
            filtered.forEachIndexed { idx, cheat ->
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clickable { onCopy(cheat.code) }
                        .padding(horizontal = 16.dp, vertical = 12.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        SelectionContainer {
                            Text(
                                text = cheat.code,
                                fontFamily = FontFamily.Monospace,
                                fontSize = 15.sp,
                                fontWeight = FontWeight.Bold,
                                color = MiuixTheme.colorScheme.onSurface,
                            )
                        }
                        BadgePill(
                            label = if (cheat.category == "port") "Android Port" else "Native MC3",
                            tone = if (cheat.category == "port") BadgeTone.Accent else BadgeTone.Neutral,
                            darkTheme = darkTheme,
                        )
                    }
                    if (cheat.aliases.isNotEmpty()) {
                        Text("Alias: ${cheat.aliases.joinToString(", ")}", fontSize = 12.sp, fontFamily = FontFamily.Monospace, color = MiuixTheme.colorScheme.onSurfaceVariantActions)
                    }
                    Text(cheat.effect, fontSize = 13.sp, lineHeight = 18.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary)
                }
                if (idx < filtered.lastIndex) HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
            }
        }
    }

    SuperDialog(
        show = showArcadeTip,
        title = "Multiplayer Arcade Mode",
        summary = WebData.CHEAT_LIST.firstOrNull { it.arcadeTooltip != null }?.arcadeTooltip ?: "",
        onDismissRequest = { showArcadeTip.value = false },
    ) {
        TextButton(
            text = "OK",
            onClick = { showArcadeTip.value = false },
            modifier = Modifier.fillMaxWidth(),
            colors = ButtonDefaults.textButtonColorsPrimary(),
        )
    }
}

@Composable
private fun AudioGraphicsSection() {
    SmallTitle("VULKAN 1.1 RENDERING", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(
                "Render Scale scales 3D resolution, geometry detail, and reflections while keeping 2D menus, HUD gauges, and minimap razor-sharp at native resolution.",
                fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurface,
            )
            HorizontalDivider()
            Text(
                "Direct3D 8 draws translate natively to Vulkan 1.1 on a dedicated render thread with full car modifications and front/rear bumper preservation.",
                fontSize = 13.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
    }

    SmallTitle("AUDIO ENGINE & LOGGING", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(
                "Audio Engine sits at the top of Options > Audio Options. Auto prioritizes SPSC OpenSL ES for low-latency stability, and you can also select OpenSL ES or AAudio manually.",
                fontSize = 13.5.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurface,
            )
            HorizontalDivider()
            Text(
                "Detailed debug logs remain disabled by default for speed and only emit when Display Logs is set to Debug.",
                fontSize = 13.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
    }
}

@Composable
private fun ModdingSdkSection(darkTheme: Boolean, onCopy: (String) -> Unit) {
    var codeTab by remember { mutableIntStateOf(0) }
    var apiCatTab by remember { mutableIntStateOf(0) }
    var apiQuery by remember { mutableStateOf("") }

    SmallTitle("CLI QUICKSTART (MODSDK/)", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                BadgePill("Lua 5.4 Sandbox", BadgeTone.Accent, darkTheme)
                BadgePill("TypeScript (tstl)", BadgeTone.Neutral, darkTheme)
                BadgePill("Native .mesh Engine", BadgeTone.Green, darkTheme)
            }
            Text(
                "Install mc3dr globally with ./install_sdk.sh, write mods in Lua 5.4 or TypeScript, convert .obj + .mtl into native .mesh assets, and package into a .zip for MC3DR Mods.",
                fontSize = 13.sp, lineHeight = 19.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
            WebData.SDK_CLI_COMMANDS.forEach { cli ->
                CodeBlockCard(code = cli.cmd, note = cli.note, onCopy = onCopy)
            }
        }
    }

    SmallTitle("STARTER PATTERNS & NATIVE .MESH", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    TabRowWithContour(
        tabs = listOf("Lua 5.4 (.mesh)", "TypeScript (main.ts)", "metadata.json"),
        selectedTabIndex = codeTab,
        onTabSelected = { codeTab = it },
        modifier = Modifier.fillMaxWidth(),
    )
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp)) {
            when (codeTab) {
                0 -> CodeBlockCard(
                    code = WebData.LUA_3D_SAMPLE,
                    note = "Place collectibles.mesh (or .obj + .mtl) alongside main.lua; rendered natively via modModel::Draw & modShader.",
                    onCopy = onCopy,
                )
                1 -> CodeBlockCard(
                    code = WebData.TS_MOD_SAMPLE,
                    note = "mc3.d.ts provides full TypeScript autocomplete; mc3dr build compiles main.ts directly to Lua 5.4 main.lua.",
                    onCopy = onCopy,
                )
                else -> CodeBlockCard(
                    code = WebData.MANIFEST_SAMPLE,
                    note = "Wavefront .obj + .mtl materials (Ka, Kd, Ks, Ns) are auto-converted into MC3 ASCII version: 1.10 .mesh packets per material.",
                    onCopy = onCopy,
                )
            }
        }
    }

    SmallTitle("MC3.* RUNTIME API REFERENCE", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .horizontalScroll(rememberScrollState()),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        WebData.SDK_API_CATEGORIES.forEachIndexed { idx, (_, label) ->
            val selected = apiCatTab == idx
            TextButton(
                text = label,
                onClick = { apiCatTab = idx },
                colors = if (selected) {
                    ButtonDefaults.textButtonColorsPrimary()
                } else {
                    ButtonDefaults.textButtonColors()
                },
            )
        }
    }
    Mc3SearchInput(
        value = apiQuery,
        onValueChange = { apiQuery = it },
        placeholder = "Filter API symbol (e.g. load_mesh, set_bike_nos_bonus, read_u32)...",
    )

    val activeCat = WebData.SDK_API_CATEGORIES.getOrNull(apiCatTab)?.first ?: "all"
    val sq = apiQuery.trim().lowercase()
    val filteredApis = remember(activeCat, sq) {
        WebData.SDK_API_METHODS.filter { api ->
            (activeCat == "all" || api.category == activeCat) &&
                (sq.isEmpty() || api.name.lowercase().contains(sq) || api.signature.lowercase().contains(sq) || api.description.lowercase().contains(sq))
        }
    }

    if (filteredApis.isEmpty()) {
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(20.dp), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text("No matching SDK API symbols", fontSize = 14.sp, fontWeight = FontWeight.SemiBold, color = MiuixTheme.colorScheme.onSurface)
                TextButton(text = "Reset Filter", onClick = { apiCatTab = 0; apiQuery = "" })
            }
        }
    } else {
        filteredApis.forEach { api ->
            Card(modifier = Modifier.fillMaxWidth()) {
                Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                        SelectionContainer(modifier = Modifier.weight(1f)) {
                            Text(api.name, fontFamily = FontFamily.Monospace, fontSize = 14.sp, fontWeight = FontWeight.Bold, color = MiuixTheme.colorScheme.onSurface)
                        }
                        BadgePill(api.returns, BadgeTone.Neutral, darkTheme)
                    }
                    CodeBlockCard(code = api.signature, onCopy = onCopy)
                    Text(api.description, fontSize = 13.sp, lineHeight = 18.sp, color = MiuixTheme.colorScheme.onSurfaceVariantSummary)
                }
            }
        }
    }
}

@Composable
private fun BuildArchitectureSection(onCopy: (String) -> Unit) {
    SmallTitle("REPOSITORY STRUCTURE", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp)) {
            CodeBlockCard(code = WebData.REPO_TREE, onCopy = onCopy)
        }
    }

    SmallTitle("BUILDING ANDROID APK & MODS", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            CodeBlockCard(
                code = "./gradlew assembleRelease",
                note = "Builds the ARM64 Android Release APK with NDK 28 and CMake 3.31.",
                onCopy = onCopy,
            )
            CodeBlockCard(
                code = "./install_sdk.sh && mc3dr build \"my-mod\" -o dist/my-mod.zip",
                note = "Installs the global mc3dr CLI tool and packages Lua/TypeScript + .mesh mods.",
                onCopy = onCopy,
            )
        }
    }
}

@Composable
private fun TroubleshootingSection() {
    SmallTitle("FREQUENTLY ASKED ISSUES", insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp))
    Column(modifier = Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        WebData.TROUBLESHOOTING_ITEMS.forEach { item ->
            ExpandableFaqCard(item)
        }
    }
}
