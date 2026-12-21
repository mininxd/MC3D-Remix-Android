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
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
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
fun AboutScreen(
    onNavigateDocs: (String) -> Unit,
    onOpenUrl: (String) -> Unit,
) {
    CenteredPageColumn(verticalGap = 14) {
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth()) {
                Mc3RedSectionHeader(
                    title = "ABOUT MC3D REMIX ANDROID",
                    subtitle = "Native static recompilation — no emulator JIT overhead",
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
                            AboutSummaryColumn(modifier = Modifier.weight(1.25f))
                            AboutLogoBox(modifier = Modifier.weight(0.75f))
                        }
                    } else {
                        Column(
                            modifier = Modifier.fillMaxWidth(),
                            verticalArrangement = Arrangement.spacedBy(14.dp),
                        ) {
                            AboutSummaryColumn(modifier = Modifier.fillMaxWidth())
                            AboutLogoBox(modifier = Modifier.fillMaxWidth())
                        }
                    }
                }
            }
        }

        SmallTitle(
            text = "ENGINE & RUNTIME STACK",
            insideMargin = PaddingValues(horizontal = 8.dp, vertical = 2.dp),
        )

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth()) {
                WebData.SYSTEM_STACK.forEachIndexed { idx, row ->
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 16.dp, vertical = 12.dp),
                        verticalArrangement = Arrangement.spacedBy(3.dp),
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = row.layer.uppercase(),
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold,
                                color = Mc3Red,
                            )
                            Text(
                                text = row.tech,
                                fontSize = 12.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.SemiBold,
                                color = MiuixTheme.colorScheme.onSurface,
                            )
                        }
                        Text(
                            text = row.role,
                            fontSize = 13.sp,
                            lineHeight = 18.sp,
                            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                        )
                    }
                    if (idx < WebData.SYSTEM_STACK.lastIndex) HorizontalDivider()
                }
            }
        }

        SmallTitle(
            text = "RECENT PORT ENGINEERING & LINKS",
            insideMargin = PaddingValues(horizontal = 8.dp, vertical = 2.dp),
        )

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                WebData.RECENT_MILESTONES.forEach { item ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                        verticalAlignment = Alignment.Top,
                    ) {
                        Box(
                            modifier = Modifier
                                .padding(top = 7.dp)
                                .size(6.dp)
                                .background(Mc3Red),
                        )
                        Text(
                            text = item,
                            fontSize = 13.sp,
                            lineHeight = 19.sp,
                            color = MiuixTheme.colorScheme.onSurface,
                            modifier = Modifier.weight(1f),
                        )
                    }
                }
            }
        }

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Text(
                    text = "Legal & Asset Notice",
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Bold,
                    color = MiuixTheme.colorScheme.onSurface,
                )
                Text(
                    text = "This project contains NO copyrighted game binaries (.xbe), disc images (.iso), or archives. You must provide your own legal copy of Midnight Club 3: DUB Edition Remix. Trademarks belong to Rockstar Games / Take-Two Interactive.",
                    fontSize = 13.sp,
                    lineHeight = 19.sp,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                )
            }
        }

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp)) {
                SuperArrow(
                    title = "GitHub Repository",
                    summary = WebData.REPO_URL,
                    onClick = { onOpenUrl(WebData.REPO_URL) },
                )
                HorizontalDivider()
                SuperArrow(
                    title = "Releases & Downloads",
                    summary = WebData.RELEASES_URL,
                    onClick = { onOpenUrl(WebData.RELEASES_URL) },
                )
                HorizontalDivider()
                SuperArrow(
                    title = "Built with compose-miuix-ui/miuix (Wasm)",
                    summary = WebData.MIUIX_URL,
                    onClick = { onOpenUrl(WebData.MIUIX_URL) },
                )
                HorizontalDivider()
                SuperArrow(
                    title = "Go to Installation Guide",
                    summary = "Open Setup & Verify Files documentation",
                    onClick = { onNavigateDocs("install") },
                )
            }
        }
    }
}

@Composable
private fun AboutSummaryColumn(modifier: Modifier) {
    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Text(
            text = "Native Static Recompilation, Not Emulation",
            fontSize = 20.sp,
            fontWeight = FontWeight.Bold,
            color = MiuixTheme.colorScheme.onSurface,
        )
        Text(
            text = "MC3D Remix Android is an unofficial ARM64-v8a port of the original Xbox version of Midnight Club 3: DUB Edition Remix. Using the XboxXBERecomp SDK, default.xbe (XDK 5849) is statically lifted ahead of time into 64 C++ partitions compiled natively into libmain.so.",
            fontSize = 13.sp,
            lineHeight = 19.sp,
            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
        )
        Text(
            text = "Because game logic runs natively on ARM64 over Vulkan 1.1, SDL3, and SPSC OpenSL ES audio, it supports live online Career Cruise, green optional race rooms, Lua/TS mods, and native .mesh objects.",
            fontSize = 13.sp,
            lineHeight = 19.sp,
            color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
        )
    }
}

@Composable
private fun AboutLogoBox(modifier: Modifier) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(14.dp))
            .background(Color(0xFF0E0E11))
            .border(1.dp, MiuixTheme.colorScheme.dividerLine, RoundedCornerShape(14.dp))
            .padding(16.dp),
        contentAlignment = Alignment.Center,
    ) {
        Image(
            painter = painterResource(Res.drawable.logo),
            contentDescription = "Midnight Club 3: DUB Edition Remix emblem",
            contentScale = ContentScale.Fit,
            modifier = Modifier
                .fillMaxWidth()
                .height(110.dp),
        )
    }
}
