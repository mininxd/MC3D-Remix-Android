package io.github.mininxd.mc3dr.web

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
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
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(18.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color(0xFF0E1014))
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
                            .height(92.dp),
                    )
                }
                Text(
                    text = "Native Static Recompilation, Not Emulation",
                    fontSize = 18.sp,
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
                    text = "Because game logic runs natively on ARM64 over Vulkan 1.1, SDL3, and SPSC OpenSL ES audio, it supports live online Career Cruise, green optional race rooms, Lua/TypeScript mods, and native .mesh objects.",
                    fontSize = 13.sp,
                    lineHeight = 19.sp,
                    color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                )
            }
        }

        SmallTitle(
            text = "ENGINE & RUNTIME STACK",
            insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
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
                                color = MiuixTheme.colorScheme.primary,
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
                    if (idx < WebData.SYSTEM_STACK.lastIndex) HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                }
            }
        }

        SmallTitle(
            text = "PORT ENGINEERING MILESTONES",
            insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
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
                                .background(MiuixTheme.colorScheme.primary),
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

        SmallTitle(
            text = "LEGAL NOTICE & PROJECT LINKS",
            insideMargin = PaddingValues(horizontal = 6.dp, vertical = 2.dp),
        )

        Card(modifier = Modifier.fillMaxWidth()) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Text(
                    text = "Legal & Asset Notice",
                    fontSize = 15.sp,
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
            Column(modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
                SuperArrow(
                    title = "GitHub Repository",
                    summary = WebData.REPO_URL,
                    onClick = { onOpenUrl(WebData.REPO_URL) },
                )
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                SuperArrow(
                    title = "Releases & APK Downloads",
                    summary = WebData.RELEASES_URL,
                    onClick = { onOpenUrl(WebData.RELEASES_URL) },
                )
                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                SuperArrow(
                    title = "Installation & Setup",
                    summary = "Open Setup, Import .ISO & Verify Files guide",
                    onClick = { onNavigateDocs("install") },
                )
            }
        }
    }
}
