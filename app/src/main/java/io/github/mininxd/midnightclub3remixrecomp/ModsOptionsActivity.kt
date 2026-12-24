package io.github.mininxd.midnightclub3remixrecomp

import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.net.Uri
import android.os.Bundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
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
import top.yukonga.miuix.kmp.theme.darkColorScheme
import top.yukonga.miuix.kmp.theme.lightColorScheme

internal enum class ModsThemeMode(val label: String) {
    SYSTEM("System"), LIGHT("Light"), DARK("Dark"),
}

@Composable
internal fun ComponentActivity.ModsTheme(
    content: @Composable (ModsThemeMode, (ModsThemeMode) -> Unit) -> Unit,
) {
    val prefs = remember { getSharedPreferences("mods", Context.MODE_PRIVATE) }
    fun readMode(): ModsThemeMode {
        val saved = prefs.getString("theme", null)
        return ModsThemeMode.entries.firstOrNull { it.name == saved } ?: ModsThemeMode.SYSTEM
    }
    var mode by remember { mutableStateOf(readMode()) }
    DisposableEffect(prefs) {
        val listener = SharedPreferences.OnSharedPreferenceChangeListener { _, key ->
            if (key == "theme") mode = readMode()
        }
        prefs.registerOnSharedPreferenceChangeListener(listener)
        onDispose { prefs.unregisterOnSharedPreferenceChangeListener(listener) }
    }

    val dark = when (mode) {
        ModsThemeMode.SYSTEM -> isSystemInDarkTheme()
        ModsThemeMode.LIGHT -> false
        ModsThemeMode.DARK -> true
    }
    SideEffect {
        WindowCompat.getInsetsController(window, window.decorView).apply {
            isAppearanceLightStatusBars = !dark
            isAppearanceLightNavigationBars = !dark
        }
    }
    val colors = remember(dark) {
        if (dark) {
            darkColorScheme(
                primary = Color(0xFF91BEFF), onPrimary = Color(0xFF071F3B),
                onBackgroundVariant = Color(0xFFBABCC7), onSurfaceVariantActions = Color(0xFFBABCC7),
                disabledOnSecondaryVariant = Color(0xFFBABCC7),
            )
        } else {
            lightColorScheme(
                primary = Color(0xFF1559AE),
                onBackgroundVariant = Color(0xFF595B63), onSurfaceVariantActions = Color(0xFF595B63),
                disabledOnSecondaryVariant = Color(0xFF595B63),
            )
        }
    }
    MiuixTheme(colors = colors) {
        content(mode) { prefs.edit().putString("theme", it.name).apply() }
    }
}

class ModsOptionsActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            ModsTheme { mode, selectTheme ->
                Scaffold(
                    containerColor = MiuixTheme.colorScheme.surface,
                    topBar = {
                        TopAppBar(
                            title = "Options",
                            navigationIcon = {
                                IconButton(onClick = { finish() }, modifier = Modifier.padding(start = 12.dp).size(48.dp)) {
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
                                    title = "Theme",
                                    items = ModsThemeMode.entries.map { it.label },
                                    selectedIndex = mode.ordinal,
                                    onSelectedIndexChange = { selectTheme(ModsThemeMode.entries[it]) },
                                )
                            }
                        }
                        item {
                            Card(modifier = Modifier.fillMaxWidth()) {
                                SuperArrow(
                                    title = "Submit Mods",
                                    summary = "Share a mod ZIP for Library review on GitHub.",
                                    onClick = { openIssue("mod-submission.yml") },
                                )
                                HorizontalDivider(modifier = Modifier.padding(horizontal = 16.dp))
                                SuperArrow(
                                    title = "Report a Bug",
                                    summary = "Open a bug report on GitHub.",
                                    onClick = { openIssue("bug-report.yml") },
                                )
                            }
                        }
                    }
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
