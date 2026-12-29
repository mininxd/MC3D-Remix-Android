package io.github.mininxd.midnightclub3remixrecomp

import android.content.ActivityNotFoundException
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog as M3AlertDialog
import androidx.compose.material3.Card as M3Card
import androidx.compose.material3.CardDefaults as M3CardDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider as M3Divider
import androidx.compose.material3.Icon as M3Icon
import androidx.compose.material3.IconButton as M3IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton as M3RadioButton
import androidx.compose.material3.Scaffold as M3Scaffold
import androidx.compose.material3.Text as M3Text
import androidx.compose.material3.TextButton as M3TextButton
import androidx.compose.material3.TopAppBar as M3TopAppBar
import androidx.compose.material3.TopAppBarDefaults as M3TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.Scaffold
import top.yukonga.miuix.kmp.basic.TopAppBar
import top.yukonga.miuix.kmp.extra.SuperArrow
import top.yukonga.miuix.kmp.extra.SuperDropdown
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Back
import top.yukonga.miuix.kmp.theme.MiuixTheme

class ModsOptionsActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            ModsAppearanceProvider { appearance, actions ->
                if (appearance.uiStyle == ModsUiStyle.MATERIAL3) {
                    MaterialOptionsScreen(
                        appearance = appearance,
                        actions = actions,
                        onBack = { finish() },
                        onOpenIssue = ::openIssue,
                    )
                } else {
                    MiuixOptionsScreen(
                        appearance = appearance,
                        actions = actions,
                        onBack = { finish() },
                        onOpenIssue = ::openIssue,
                    )
                }
            }
        }
    }

    private fun openIssue(template: String) {
        val url = Uri.parse("https://github.com/mininxd/MC3D-Remix-Android/issues/new?template=$template")
        try {
            startActivity(Intent(Intent.ACTION_VIEW, url))
        } catch (_: ActivityNotFoundException) {
            Toast.makeText(this, "Install a browser to open GitHub Issues.", Toast.LENGTH_LONG).show()
        }
    }
}

@Composable
private fun MiuixOptionsScreen(
    appearance: ModsAppearanceState,
    actions: ModsAppearanceActions,
    onBack: () -> Unit,
    onOpenIssue: (String) -> Unit,
) {
    Scaffold(
        containerColor = MiuixTheme.colorScheme.surface,
        topBar = {
            TopAppBar(
                title = "Options",
                navigationIcon = {
                    IconButton(onClick = onBack, modifier = Modifier.padding(start = 12.dp).size(48.dp)) {
                        Icon(MiuixIcons.Useful.Back, contentDescription = "Back", tint = MiuixTheme.colorScheme.onSurface)
                    }
                },
            )
        },
    ) { padding ->
        LazyColumn(
            modifier = Modifier.fillMaxSize().padding(padding),
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item {
                Card(modifier = Modifier.fillMaxWidth()) {
                    SuperDropdown(
                        title = "App UI",
                        items = ModsUiStyle.entries.map { it.label },
                        selectedIndex = appearance.uiStyle.ordinal,
                        onSelectedIndexChange = { actions.setUiStyle(ModsUiStyle.entries[it]) },
                    )
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    SuperDropdown(
                        title = "Theme",
                        items = ModsThemeMode.entries.map { it.label },
                        selectedIndex = appearance.themeMode.ordinal,
                        onSelectedIndexChange = { actions.setThemeMode(ModsThemeMode.entries[it]) },
                    )
                }
            }
            item {
                Card(modifier = Modifier.fillMaxWidth()) {
                    SuperArrow(
                        title = "Submit Mods",
                        summary = "Share a mod for Library review on GitHub.",
                        onClick = { onOpenIssue("mod-submission.yml") },
                    )
                    HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                    SuperArrow(
                        title = "Report a Bug",
                        summary = "Open a bug report on GitHub.",
                        onClick = { onOpenIssue("bug-report.yml") },
                    )
                }
            }
            item {
                Spacer(modifier = Modifier.height(4.dp))
                top.yukonga.miuix.kmp.basic.Text(
                    text = "App v${BuildConfig.VERSION_NAME} · SDK v${BuildConfig.MOD_SDK_SHORT_VERSION}",
                    color = MiuixTheme.colorScheme.onBackgroundVariant,
                    fontSize = 12.sp,
                    modifier = Modifier.padding(horizontal = 16.dp),
                )
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun MaterialOptionsScreen(
    appearance: ModsAppearanceState,
    actions: ModsAppearanceActions,
    onBack: () -> Unit,
    onOpenIssue: (String) -> Unit,
) {
    var showUiDialog by remember { mutableStateOf(false) }
    var showThemeDialog by remember { mutableStateOf(false) }
    val palettes = remember { availableM3Palettes() }
    val cs = MaterialTheme.colorScheme

    M3Scaffold(
        containerColor = cs.surface,
        topBar = {
            M3TopAppBar(
                title = { M3Text("Options", fontWeight = FontWeight.SemiBold) },
                navigationIcon = {
                    M3IconButton(onClick = onBack) {
                        M3Icon(ModsIcons.Back, contentDescription = "Back", tint = cs.onSurface)
                    }
                },
                colors = M3TopAppBarDefaults.topAppBarColors(containerColor = cs.surface),
            )
        },
    ) { padding ->
        LazyColumn(
            modifier = Modifier.fillMaxSize().padding(padding),
            contentPadding = PaddingValues(horizontal = 16.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            item {
                M3Text(
                    text = "Appearance",
                    color = cs.primary,
                    style = MaterialTheme.typography.labelLarge,
                    modifier = Modifier.padding(start = 8.dp, bottom = 6.dp),
                )
                M3Card(
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(24.dp),
                    colors = M3CardDefaults.cardColors(containerColor = cs.surfaceContainerLow),
                ) {
                    M3OptionRow(
                        title = "App UI",
                        subtitle = appearance.uiStyle.label,
                        onClick = { showUiDialog = true },
                    )
                    M3Divider(modifier = Modifier.padding(horizontal = 20.dp), color = cs.outlineVariant)
                    M3OptionRow(
                        title = "Theme",
                        subtitle = appearance.themeMode.label,
                        onClick = { showThemeDialog = true },
                    )
                    M3Divider(modifier = Modifier.padding(horizontal = 20.dp), color = cs.outlineVariant)
                    Column(
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 16.dp),
                        verticalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Column {
                            M3Text(
                                text = "Color Theme",
                                style = MaterialTheme.typography.bodyLarge,
                                fontWeight = FontWeight.Medium,
                                color = cs.onSurface,
                            )
                            M3Text(
                                text = appearance.m3Palette.label,
                                style = MaterialTheme.typography.bodyMedium,
                                color = cs.onSurfaceVariant,
                            )
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            palettes.forEach { palette ->
                                val selected = palette == appearance.m3Palette
                                val circleColor = palette.swatch ?: cs.primary
                                Box(
                                    modifier = Modifier
                                        .size(44.dp)
                                        .clip(CircleShape)
                                        .background(circleColor.copy(alpha = if (palette == ModsM3Palette.DYNAMIC) 0.22f else 1f))
                                        .border(
                                            width = if (selected) 3.dp else 1.dp,
                                            color = if (selected) cs.onSurface else cs.outlineVariant,
                                            shape = CircleShape,
                                        )
                                        .clickable(role = Role.RadioButton) { actions.setM3Palette(palette) },
                                    contentAlignment = Alignment.Center,
                                ) {
                                    if (selected) {
                                        M3Icon(
                                            imageVector = ModsIcons.Check,
                                            contentDescription = palette.label,
                                            tint = if (palette == ModsM3Palette.DYNAMIC) cs.primary else Color.White,
                                            modifier = Modifier.size(20.dp),
                                        )
                                    } else if (palette == ModsM3Palette.DYNAMIC) {
                                        M3Text(
                                            text = "D",
                                            color = cs.primary,
                                            fontSize = 14.sp,
                                            fontWeight = FontWeight.Bold,
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }
            item {
                M3Text(
                    text = "Community",
                    color = cs.primary,
                    style = MaterialTheme.typography.labelLarge,
                    modifier = Modifier.padding(start = 8.dp, bottom = 6.dp),
                )
                M3Card(
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(24.dp),
                    colors = M3CardDefaults.cardColors(containerColor = cs.surfaceContainerLow),
                ) {
                    M3OptionRow(
                        title = "Submit Mods",
                        subtitle = "Share a mod for Library review on GitHub.",
                        onClick = { onOpenIssue("mod-submission.yml") },
                    )
                    M3Divider(modifier = Modifier.padding(horizontal = 20.dp), color = cs.outlineVariant)
                    M3OptionRow(
                        title = "Report a Bug",
                        subtitle = "Open a bug report on GitHub.",
                        onClick = { onOpenIssue("bug-report.yml") },
                    )
                }
            }
            item {
                M3Text(
                    text = "App v${BuildConfig.VERSION_NAME} · SDK v${BuildConfig.MOD_SDK_SHORT_VERSION}",
                    color = cs.onSurfaceVariant,
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(horizontal = 8.dp),
                )
            }
        }
    }

    if (showUiDialog) {
        M3AlertDialog(
            onDismissRequest = { showUiDialog = false },
            title = { M3Text("App UI") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    ModsUiStyle.entries.forEach { style ->
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(14.dp))
                                .clickable {
                                    actions.setUiStyle(style)
                                    showUiDialog = false
                                }
                                .padding(horizontal = 8.dp, vertical = 10.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            M3RadioButton(
                                selected = style == appearance.uiStyle,
                                onClick = {
                                    actions.setUiStyle(style)
                                    showUiDialog = false
                                },
                            )
                            Spacer(Modifier.width(8.dp))
                            Column {
                                M3Text(style.label, style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.Medium)
                                M3Text(style.summary, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                            }
                        }
                    }
                }
            },
            confirmButton = {
                M3TextButton(onClick = { showUiDialog = false }) { M3Text("Close") }
            },
        )
    }

    if (showThemeDialog) {
        M3AlertDialog(
            onDismissRequest = { showThemeDialog = false },
            title = { M3Text("Theme") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    ModsThemeMode.entries.forEach { mode ->
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(14.dp))
                                .clickable {
                                    actions.setThemeMode(mode)
                                    showThemeDialog = false
                                }
                                .padding(horizontal = 8.dp, vertical = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            M3RadioButton(
                                selected = mode == appearance.themeMode,
                                onClick = {
                                    actions.setThemeMode(mode)
                                    showThemeDialog = false
                                },
                            )
                            Spacer(Modifier.width(8.dp))
                            M3Text(mode.label, style = MaterialTheme.typography.bodyLarge)
                        }
                    }
                }
            },
            confirmButton = {
                M3TextButton(onClick = { showThemeDialog = false }) { M3Text("Close") }
            },
        )
    }
}

@Composable
private fun M3OptionRow(title: String, subtitle: String, onClick: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(role = Role.Button, onClick = onClick)
            .padding(horizontal = 20.dp, vertical = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(modifier = Modifier.weight(1f)) {
            M3Text(
                text = title,
                style = MaterialTheme.typography.bodyLarge,
                fontWeight = FontWeight.Medium,
                color = MaterialTheme.colorScheme.onSurface,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Spacer(Modifier.height(2.dp))
            M3Text(
                text = subtitle,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
        }
        Spacer(Modifier.width(12.dp))
        M3Icon(
            imageVector = ModsIcons.ChevronRight,
            contentDescription = null,
            tint = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.size(20.dp),
        )
    }
}
