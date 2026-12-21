package io.github.mininxd.mc3dr.web

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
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
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.SmallTitle
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.theme.MiuixTheme

@Composable
fun OverviewScreen(
    darkTheme: Boolean,
    onNavigateSection: (String) -> Unit,
    onOpenUrl: (String) -> Unit,
    onCopy: (String) -> Unit,
) {
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        // HyperOS "My device" emblem card
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(18.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color(0xFF0E1014))
                        .border(1.dp, MiuixTheme.colorScheme.dividerLine, RoundedCornerShape(14.dp))
                        .padding(vertical = 22.dp, horizontal = 18.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    Image(
                        painter = painterResource(Res.drawable.logo),
                        contentDescription = "Midnight Club 3: DUB Edition Remix emblem",
                        contentScale = ContentScale.Fit,
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(104.dp),
                    )
                }

                Column(
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Text(
                        text = "Midnight Club 3: DUB Edition Remix",
                        fontSize = 18.sp,
                        fontWeight = FontWeight.Bold,
                        color = MiuixTheme.colorScheme.onSurface,
                    )
                    Text(
                        text = "Native ARM64 static recompilation of the original Xbox release (XDK 5849) for Android 10+ with Vulkan 1.1, SPSC audio, Lua/TypeScript mods, and Career Cruise rooms.",
                        fontSize = 13.sp,
                        lineHeight = 19.sp,
                        color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                    )
                }

                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    BadgePill("ARM64-v8a", BadgeTone.Accent, darkTheme)
                    BadgePill("Vulkan 1.1", BadgeTone.Green, darkTheme)
                    BadgePill("Android 10+", BadgeTone.Neutral, darkTheme)
                }
            }
        }

        // HyperOS-style 2x2 Hardware & Runtime Spec Grid
        SmallTitle(
            text = "SYSTEM SPECIFICATIONS",
            insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
        )

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            DeviceSpecTile(
                label = "CPU / Runtime",
                value = "ARM64-v8a Native",
                detail = "XDK 5849 · 64 partitions",
                modifier = Modifier.weight(1f),
            )
            DeviceSpecTile(
                label = "Graphics API",
                value = "Vulkan 1.1",
                detail = "Native D3D8 translation",
                modifier = Modifier.weight(1f),
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            DeviceSpecTile(
                label = "Audio Engine",
                value = "OpenSL ES / AAudio",
                detail = "SPSC lock-free ring buffer",
                modifier = Modifier.weight(1f),
            )
            DeviceSpecTile(
                label = "Minimum OS",
                value = "Android 10 (API 29)",
                detail = "Touch + Xbox/BT gamepad",
                modifier = Modifier.weight(1f),
            )
        }

        // Quick Setup steps in grouped Android Settings Card
        SmallTitle(
            text = "QUICK SETUP",
            insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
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
                    note = "Choose Download Data on first launch or tap Import .ISO from anywhere on storage.",
                    onCopy = onCopy,
                )
                HorizontalDivider()
                val steps = listOf(
                    "01" to ("Install MC3D-Remix APK" to "Requires an ARM64-v8a Android 10+ device with Vulkan 1.1 support."),
                    "02" to ("Grant Storage Permission" to "Allow All files access when prompted so the game folder can be initialized."),
                    "03" to ("Download Data or Import .ISO" to "Select Download Data or Import .ISO to extract your legal .iso / .xiso automatically."),
                    "04" to ("Verify, Load Mods & Drive" to "Run Options > Verify Files if needed, drop .zip mods in MC3DR Mods, and launch."),
                )
                steps.forEachIndexed { idx, (num, pair) ->
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(vertical = 3.dp),
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                        verticalAlignment = Alignment.Top,
                    ) {
                        Text(
                            text = num,
                            fontSize = 14.sp,
                            fontWeight = FontWeight.Bold,
                            fontFamily = FontFamily.Monospace,
                            color = MiuixTheme.colorScheme.primary,
                        )
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = pair.first,
                                fontSize = 14.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = MiuixTheme.colorScheme.onSurface,
                            )
                            Text(
                                text = pair.second,
                                fontSize = 12.5.sp,
                                lineHeight = 18.sp,
                                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                            )
                        }
                    }
                    if (idx < steps.lastIndex) HorizontalDivider()
                }
            }
        }

        // Direct Android Settings shortcuts
        SmallTitle(
            text = "COMMON DESTINATIONS",
            insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
        )

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
                SuperArrow(
                    title = "Installation & ISO Setup",
                    summary = "Requirements, first-launch wizard, and Verify Files",
                    onClick = { onNavigateSection("install") },
                )
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                SuperArrow(
                    title = "Online Career Cruise",
                    summary = "Green race rooms, flash headlights hosting & Server Status",
                    onClick = { onNavigateSection("multiplayer") },
                )
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                SuperArrow(
                    title = "Developer Modding SDK",
                    summary = "mc3.* Lua/TypeScript APIs, CLI tools & .obj to .mesh pipeline",
                    onClick = { onNavigateSection("modding-sdk") },
                )
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                SuperArrow(
                    title = "Releases & Downloads",
                    summary = WebData.RELEASES_URL,
                    onClick = { onOpenUrl(WebData.RELEASES_URL) },
                )
            }
        }
    }
}
