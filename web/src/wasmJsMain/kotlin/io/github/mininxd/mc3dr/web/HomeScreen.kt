package io.github.mininxd.mc3dr.web

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.mininxd.mc3dr.web.res.Res
import io.github.mininxd.mc3dr.web.res.logo
import org.jetbrains.compose.resources.painterResource
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.theme.MiuixTheme

@Composable
fun HomeScreen(
    darkTheme: Boolean,
    onNavigateDocs: (String) -> Unit,
    onNavigateAbout: () -> Unit,
    onCopy: (String) -> Unit,
) {
    CenteredPageColumn(verticalGap = 14) {
        // Hero Card
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth()) {
                Mc3RedSectionHeader(
                    title = "DUB EDITION REMIX / ANDROID RECOMP",
                    rightTag = "ARM64-v8a",
                )

                BoxWithConstraints(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(18.dp),
                ) {
                    val wide = maxWidth >= 660.dp
                    if (wide) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(20.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            HeroIntroColumn(
                                modifier = Modifier.weight(1.2f),
                                onNavigateDocs = onNavigateDocs,
                                onNavigateAbout = onNavigateAbout,
                            )
                            HeroLogoPanel(modifier = Modifier.weight(0.8f))
                        }
                    } else {
                        Column(
                            modifier = Modifier.fillMaxWidth(),
                            verticalArrangement = Arrangement.spacedBy(16.dp),
                        ) {
                            HeroIntroColumn(
                                modifier = Modifier.fillMaxWidth(),
                                onNavigateDocs = onNavigateDocs,
                                onNavigateAbout = onNavigateAbout,
                            )
                            HeroLogoPanel(modifier = Modifier.fillMaxWidth())
                        }
                    }
                }

                HorizontalDivider()
                SpecSummaryBar()
            }
        }

        // Capabilities Section
        SmallTitle(
            text = "BUILT FOR MOBILE CRUISE, RACING & MODDING",
            insideMargin = PaddingValues(horizontal = 8.dp, vertical = 2.dp),
        )

        BoxWithConstraints(modifier = Modifier.fillMaxWidth()) {
            val wide = maxWidth >= 700.dp
            if (wide) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                    verticalAlignment = Alignment.Top,
                ) {
                    OnlineFeatureCard(
                        modifier = Modifier.weight(1.15f),
                        darkTheme = darkTheme,
                        onOpenGuide = { onNavigateDocs("multiplayer") },
                    )
                    SecondaryFeatureColumn(
                        modifier = Modifier.weight(0.85f),
                        onNavigateDocs = onNavigateDocs,
                    )
                }
            } else {
                Column(
                    modifier = Modifier.fillMaxWidth(),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    OnlineFeatureCard(
                        modifier = Modifier.fillMaxWidth(),
                        darkTheme = darkTheme,
                        onOpenGuide = { onNavigateDocs("multiplayer") },
                    )
                    SecondaryFeatureColumn(
                        modifier = Modifier.fillMaxWidth(),
                        onNavigateDocs = onNavigateDocs,
                    )
                }
            }
        }

        // Quick Setup Section
        SmallTitle(
            text = "QUICK SETUP ON ANDROID",
            insideMargin = PaddingValues(horizontal = 8.dp, vertical = 2.dp),
        )

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(
                    text = "Game Data Directory",
                    fontSize = 13.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                )
                CodeBlockCard(
                    code = WebData.GAME_DATA_PATH,
                    note = "Choose Download Data on first launch or tap Import .ISO anywhere on storage.",
                    onCopy = onCopy,
                )
                HorizontalDivider()
                val steps = listOf(
                    "01" to ("Install MC3D-Remix APK" to "Install on an ARM64-v8a device running Android 10 (API 29) or newer with Vulkan 1.1."),
                    "02" to ("Grant All Files Access" to "Allow Manage External Storage when prompted so the engine can read your game folder."),
                    "03" to ("Download Data or Import .ISO" to "Choose Download Data or tap Import .ISO to pick your .iso / .xiso; extraction runs automatically."),
                    "04" to ("Verify, Load Mods & Launch" to "Open Options > Verify Files if needed, drop .zip mods in MC3DR Mods, connect a controller or touch, and drive."),
                )
                steps.forEachIndexed { idx, (num, pair) ->
                    Row(
                        modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                        verticalAlignment = Alignment.Top,
                    ) {
                        Text(
                            text = num,
                            fontSize = 16.sp,
                            fontWeight = FontWeight.Bold,
                            fontFamily = FontFamily.Monospace,
                            color = Mc3Red,
                        )
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = pair.first,
                                fontSize = 15.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = MiuixTheme.colorScheme.onSurface,
                            )
                            Text(
                                text = pair.second,
                                fontSize = 13.sp,
                                lineHeight = 18.sp,
                                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                            )
                        }
                    }
                    if (idx < steps.lastIndex) HorizontalDivider()
                }
            }
        }
    }
}

@Composable
private fun HeroIntroColumn(
    modifier: Modifier,
    onNavigateDocs: (String) -> Unit,
    onNavigateAbout: () -> Unit,
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text(
            text = "Midnight Club 3 on Android, recompiled natively.",
            fontSize = 24.sp,
            fontWeight = FontWeight.Bold,
            lineHeight = 30.sp,
            color = MiuixTheme.colorScheme.onSurface,
        )
        Text(
            text = "Ahead-of-time static recompilation of the original Xbox release (XDK 5849) built for Android 10+ with Vulkan 1.1 rendering, SPSC OpenSL ES audio, Lua/TypeScript Modding SDK, and online Career Cruise rooms.",
            fontSize = 14.sp,
            lineHeight = 20.sp,
            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
        )
        PrimaryActionRow(
            primaryText = "Documentation",
            onPrimary = { onNavigateDocs("install") },
            secondaryText = "Modding SDK",
            onSecondary = { onNavigateDocs("modding-sdk") },
            tertiaryText = "About",
            onTertiary = onNavigateAbout,
        )
    }
}

@Composable
private fun HeroLogoPanel(modifier: Modifier) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(14.dp))
            .background(Color(0xFF0E0E11))
            .border(1.dp, MiuixTheme.colorScheme.dividerLine, RoundedCornerShape(14.dp))
            .padding(18.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Image(
            painter = painterResource(Res.drawable.logo),
            contentDescription = "Midnight Club 3: DUB Edition Remix emblem",
            contentScale = ContentScale.Fit,
            modifier = Modifier
                .fillMaxWidth()
                .height(128.dp),
        )
        Text(
            text = "XboxXBERecomp + SDL3 + Vulkan 1.1 + Miuix",
            fontSize = 11.sp,
            fontFamily = FontFamily.Monospace,
            color = Color(0xFFD4D4D8),
        )
    }
}

@Composable
private fun SpecSummaryBar() {
    val specs = listOf(
        "Target ABI" to "ARM64-v8a",
        "Minimum OS" to "Android 10+",
        "Graphics" to "Vulkan 1.1",
        "Web UI" to "Miuix Wasm",
    )
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 12.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        specs.forEach { (label, value) ->
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = label.uppercase(),
                    fontSize = 10.sp,
                    fontWeight = FontWeight.Medium,
                    color = MiuixTheme.colorScheme.onSurfaceVariantActions,
                )
                Text(
                    text = value,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Bold,
                    color = MiuixTheme.colorScheme.onSurface,
                )
            }
        }
    }
}

@Composable
private fun OnlineFeatureCard(
    modifier: Modifier,
    darkTheme: Boolean,
    onOpenGuide: () -> Unit,
) {
    Card(modifier = modifier) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                BadgePill("Green Circle Room", BadgeTone.Green, darkTheme)
                BadgePill("Arcade Mode", BadgeTone.Gold, darkTheme)
            }
            Text(
                text = "Online Career Cruise & Race Rooms",
                fontSize = 18.sp,
                fontWeight = FontWeight.Bold,
                color = MiuixTheme.colorScheme.onSurface,
            )
            Text(
                text = "Drive up to any optional race (red circle) and tap Flash Headlights to open a room. The circle and 3D smoke flare turn green for everyone in the city.",
                fontSize = 13.sp,
                lineHeight = 19.sp,
                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(MiuixTheme.colorScheme.secondaryContainer.copy(alpha = 0.45f))
                    .padding(12.dp),
            ) {
                Text(
                    text = "Synchronized starts: guests take road-probed starting grid slots and sync on MC3's 'Waiting for players (1/2)' overlay before 3-2-1-GO!",
                    fontSize = 13.sp,
                    lineHeight = 18.sp,
                    color = MiuixTheme.colorScheme.onSurface,
                )
            }
            HorizontalDivider()
            SuperArrow(
                title = "Open Online Multiplayer Guide",
                summary = "Creating, joining, hosting, and PublicCheat fair-play rules",
                onClick = onOpenGuide,
            )
        }
    }
}

@Composable
private fun SecondaryFeatureColumn(
    modifier: Modifier,
    onNavigateDocs: (String) -> Unit,
) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp)) {
                SuperArrow(
                    title = "Touch & Gamepad Quick Chat",
                    summary = "Customizable touch HUD + Right Stick radial chat banks",
                    onClick = { onNavigateDocs("controls") },
                )
                HorizontalDivider()
                SuperArrow(
                    title = "SPSC OpenSL ES & Vulkan 1.1",
                    summary = "Render Scale, LOD bumper fix & Display Logs",
                    onClick = { onNavigateDocs("audio-graphics") },
                )
                HorizontalDivider()
                SuperArrow(
                    title = "Lua / TypeScript Modding SDK",
                    summary = "mc3.* APIs, .obj -> native .mesh converter & Modloader",
                    onClick = { onNavigateDocs("modding-sdk") },
                )
            }
        }
    }
}
