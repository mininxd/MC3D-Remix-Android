package io.github.mininxd.midnightclub3remixrecomp

import android.content.Context
import android.content.SharedPreferences
import android.os.Build
import androidx.activity.ComponentActivity
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.darkColorScheme as m3DarkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme as m3LightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import top.yukonga.miuix.kmp.theme.MiuixTheme
import top.yukonga.miuix.kmp.theme.darkColorScheme
import top.yukonga.miuix.kmp.theme.lightColorScheme

internal enum class ModsThemeMode(val label: String) {
    SYSTEM("System"), LIGHT("Light"), DARK("Dark"),
}

internal enum class ModsUiStyle(val label: String, val summary: String) {
    MIUIX("Miuix", "HyperOS-inspired minimal cards"),
    MATERIAL3("Material 3 Expressive", "Adaptive color palettes and expressive shapes"),
}

internal enum class ModsM3Palette(val label: String, val swatch: Color?) {
    DYNAMIC("Dynamic (Wallpaper)", null),
    BLUE("Ocean Blue", Color(0xFF1559AE)),
    EMERALD("Emerald", Color(0xFF0F766E)),
    AMBER("Amber", Color(0xFFB45309)),
    CRIMSON("Crimson", Color(0xFFB32624)),
    VIOLET("Violet", Color(0xFF6D28D9)),
    MONOCHROME("Monochrome", Color(0xFF52525B)),
}

@Immutable
internal data class ModsAppearanceState(
    val uiStyle: ModsUiStyle,
    val themeMode: ModsThemeMode,
    val m3Palette: ModsM3Palette,
    val isDark: Boolean,
)

@Immutable
internal data class ModsAppearanceActions(
    val setUiStyle: (ModsUiStyle) -> Unit,
    val setThemeMode: (ModsThemeMode) -> Unit,
    val setM3Palette: (ModsM3Palette) -> Unit,
)

internal fun supportsDynamicColor(): Boolean = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S

internal fun availableM3Palettes(): List<ModsM3Palette> =
    if (supportsDynamicColor()) ModsM3Palette.entries else ModsM3Palette.entries.filter { it != ModsM3Palette.DYNAMIC }

private val M3ExpressiveShapes = Shapes(
    extraSmall = RoundedCornerShape(8.dp),
    small = RoundedCornerShape(14.dp),
    medium = RoundedCornerShape(20.dp),
    large = RoundedCornerShape(26.dp),
    extraLarge = RoundedCornerShape(32.dp),
)

private fun buildM3ColorScheme(context: Context, palette: ModsM3Palette, dark: Boolean): ColorScheme {
    if (palette == ModsM3Palette.DYNAMIC && supportsDynamicColor()) {
        return if (dark) dynamicDarkColorScheme(context) else dynamicLightColorScheme(context)
    }
    return when (if (palette == ModsM3Palette.DYNAMIC) ModsM3Palette.BLUE else palette) {
        ModsM3Palette.BLUE -> if (dark) {
            m3DarkColorScheme(
                primary = Color(0xFF9FCAFF), onPrimary = Color(0xFF00325A),
                primaryContainer = Color(0xFF00497F), onPrimaryContainer = Color(0xFFD1E4FF),
                secondary = Color(0xFFBBC7DB), onSecondary = Color(0xFF253140),
                secondaryContainer = Color(0xFF3C4858), onSecondaryContainer = Color(0xFFD7E3F8),
                background = Color(0xFF101418), onBackground = Color(0xFFE0E2E8),
                surface = Color(0xFF101418), onSurface = Color(0xFFE0E2E8),
                surfaceVariant = Color(0xFF42474E), onSurfaceVariant = Color(0xFFC3C7CF),
                surfaceContainerLowest = Color(0xFF0B0E13), surfaceContainerLow = Color(0xFF191C20),
                surfaceContainer = Color(0xFF1D2024), surfaceContainerHigh = Color(0xFF272A2F),
                surfaceContainerHighest = Color(0xFF32353A),
            )
        } else {
            m3LightColorScheme(
                primary = Color(0xFF1559AE), onPrimary = Color.White,
                primaryContainer = Color(0xFFD6E3FF), onPrimaryContainer = Color(0xFF001B3E),
                secondary = Color(0xFF545F71), onSecondary = Color.White,
                secondaryContainer = Color(0xFFD8E3F8), onSecondaryContainer = Color(0xFF111C2B),
                background = Color(0xFFF8F9FF), onBackground = Color(0xFF191C20),
                surface = Color(0xFFF8F9FF), onSurface = Color(0xFF191C20),
                surfaceVariant = Color(0xFFDFE2EB), onSurfaceVariant = Color(0xFF43474E),
                surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFF2F3FA),
                surfaceContainer = Color(0xFFECEEF4), surfaceContainerHigh = Color(0xFFE7E8EE),
                surfaceContainerHighest = Color(0xFFE1E2E9),
            )
        }
        ModsM3Palette.EMERALD -> if (dark) {
            m3DarkColorScheme(
                primary = Color(0xFF7FD9CB), onPrimary = Color(0xFF003731),
                primaryContainer = Color(0xFF005047), onPrimaryContainer = Color(0xFF9CF6E7),
                secondary = Color(0xFFB1CCC6), onSecondary = Color(0xFF1C3531),
                secondaryContainer = Color(0xFF334B47), onSecondaryContainer = Color(0xFFCCE8E2),
                background = Color(0xFF0E1513), onBackground = Color(0xFFDDE4E1),
                surface = Color(0xFF0E1513), onSurface = Color(0xFFDDE4E1),
                surfaceVariant = Color(0xFF3F4946), onSurfaceVariant = Color(0xFFBEC9C5),
                surfaceContainerLowest = Color(0xFF090F0E), surfaceContainerLow = Color(0xFF161D1B),
                surfaceContainer = Color(0xFF1A211F), surfaceContainerHigh = Color(0xFF252B2A),
                surfaceContainerHighest = Color(0xFF2F3634),
            )
        } else {
            m3LightColorScheme(
                primary = Color(0xFF0F766E), onPrimary = Color.White,
                primaryContainer = Color(0xFFB2F0E6), onPrimaryContainer = Color(0xFF00201C),
                secondary = Color(0xFF4A635E), onSecondary = Color.White,
                secondaryContainer = Color(0xFFCCE8E2), onSecondaryContainer = Color(0xFF06201C),
                background = Color(0xFFF4FBF8), onBackground = Color(0xFF161D1B),
                surface = Color(0xFFF4FBF8), onSurface = Color(0xFF161D1B),
                surfaceVariant = Color(0xFFDAE5E1), onSurfaceVariant = Color(0xFF3F4946),
                surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFEEF5F2),
                surfaceContainer = Color(0xFFE9F0ED), surfaceContainerHigh = Color(0xFFE3EAE7),
                surfaceContainerHighest = Color(0xFFDDE4E1),
            )
        }
        ModsM3Palette.AMBER -> if (dark) {
            m3DarkColorScheme(
                primary = Color(0xFFFFB961), onPrimary = Color(0xFF462A00),
                primaryContainer = Color(0xFF653E00), onPrimaryContainer = Color(0xFFFFDDB7),
                secondary = Color(0xFFDEC2A2), onSecondary = Color(0xFF3E2E17),
                secondaryContainer = Color(0xFF56442B), onSecondaryContainer = Color(0xFFFBDDBD),
                background = Color(0xFF17130D), onBackground = Color(0xFFECE1D5),
                surface = Color(0xFF17130D), onSurface = Color(0xFFECE1D5),
                surfaceVariant = Color(0xFF4F4539), onSurfaceVariant = Color(0xFFD2C4B4),
                surfaceContainerLowest = Color(0xFF110D08), surfaceContainerLow = Color(0xFF201B14),
                surfaceContainer = Color(0xFF241F18), surfaceContainerHigh = Color(0xFF2F2922),
                surfaceContainerHighest = Color(0xFF3A342C),
            )
        } else {
            m3LightColorScheme(
                primary = Color(0xFFB45309), onPrimary = Color.White,
                primaryContainer = Color(0xFFFFDDB7), onPrimaryContainer = Color(0xFF2B1700),
                secondary = Color(0xFF6F5B40), onSecondary = Color.White,
                secondaryContainer = Color(0xFFFBDDBD), onSecondaryContainer = Color(0xFF271904),
                background = Color(0xFFFFF8F2), onBackground = Color(0xFF201B14),
                surface = Color(0xFFFFF8F2), onSurface = Color(0xFF201B14),
                surfaceVariant = Color(0xFFEEE0CF), onSurfaceVariant = Color(0xFF4F4539),
                surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFFAF2E8),
                surfaceContainer = Color(0xFFF4ECE2), surfaceContainerHigh = Color(0xFFEEE6DD),
                surfaceContainerHighest = Color(0xFFE8E1D7),
            )
        }
        ModsM3Palette.CRIMSON -> if (dark) {
            m3DarkColorScheme(
                primary = Color(0xFFFFB4AC), onPrimary = Color(0xFF680005),
                primaryContainer = Color(0xFF93000B), onPrimaryContainer = Color(0xFFFFDAD5),
                secondary = Color(0xFFE7BDB8), onSecondary = Color(0xFF442926),
                secondaryContainer = Color(0xFF5D3F3C), onSecondaryContainer = Color(0xFFFFDAD5),
                background = Color(0xFF1A1110), onBackground = Color(0xFFF0DEDB),
                surface = Color(0xFF1A1110), onSurface = Color(0xFFF0DEDB),
                surfaceVariant = Color(0xFF534341), onSurfaceVariant = Color(0xFFD8C2BF),
                surfaceContainerLowest = Color(0xFF140C0B), surfaceContainerLow = Color(0xFF231918),
                surfaceContainer = Color(0xFF271D1C), surfaceContainerHigh = Color(0xFF322826),
                surfaceContainerHighest = Color(0xFF3D3230),
            )
        } else {
            m3LightColorScheme(
                primary = Color(0xFFB32624), onPrimary = Color.White,
                primaryContainer = Color(0xFFFFDAD5), onPrimaryContainer = Color(0xFF410002),
                secondary = Color(0xFF775652), onSecondary = Color.White,
                secondaryContainer = Color(0xFFFFDAD5), onSecondaryContainer = Color(0xFF2C1512),
                background = Color(0xFFFFF8F7), onBackground = Color(0xFF231918),
                surface = Color(0xFFFFF8F7), onSurface = Color(0xFF231918),
                surfaceVariant = Color(0xFFF5DDDA), onSurfaceVariant = Color(0xFF534341),
                surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFFFF0EE),
                surfaceContainer = Color(0xFFFCEAE7), surfaceContainerHigh = Color(0xFFF6E4E1),
                surfaceContainerHighest = Color(0xFFF0DEDB),
            )
        }
        ModsM3Palette.VIOLET -> if (dark) {
            m3DarkColorScheme(
                primary = Color(0xFFD0BCFF), onPrimary = Color(0xFF3A0092),
                primaryContainer = Color(0xFF5516BE), onPrimaryContainer = Color(0xFFE9DDFF),
                secondary = Color(0xFFCDC2DB), onSecondary = Color(0xFF342D40),
                secondaryContainer = Color(0xFF4B4358), onSecondaryContainer = Color(0xFFE9DEF8),
                background = Color(0xFF141218), onBackground = Color(0xFFE6E1E9),
                surface = Color(0xFF141218), onSurface = Color(0xFFE6E1E9),
                surfaceVariant = Color(0xFF49454F), onSurfaceVariant = Color(0xFFCAC4D0),
                surfaceContainerLowest = Color(0xFF0F0D13), surfaceContainerLow = Color(0xFF1D1B20),
                surfaceContainer = Color(0xFF211F26), surfaceContainerHigh = Color(0xFF2B2930),
                surfaceContainerHighest = Color(0xFF36343B),
            )
        } else {
            m3LightColorScheme(
                primary = Color(0xFF6D28D9), onPrimary = Color.White,
                primaryContainer = Color(0xFFE9DDFF), onPrimaryContainer = Color(0xFF22005D),
                secondary = Color(0xFF625B71), onSecondary = Color.White,
                secondaryContainer = Color(0xFFE8DEF8), onSecondaryContainer = Color(0xFF1E192B),
                background = Color(0xFFFDF8FF), onBackground = Color(0xFF1D1B20),
                surface = Color(0xFFFDF8FF), onSurface = Color(0xFF1D1B20),
                surfaceVariant = Color(0xFFE7E0EC), onSurfaceVariant = Color(0xFF49454F),
                surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFF7F2FA),
                surfaceContainer = Color(0xFFF1ECF4), surfaceContainerHigh = Color(0xFFECE6EE),
                surfaceContainerHighest = Color(0xFFE6E0E9),
            )
        }
        ModsM3Palette.MONOCHROME, ModsM3Palette.DYNAMIC -> if (dark) {
            m3DarkColorScheme(
                primary = Color(0xFFE4E4E7), onPrimary = Color(0xFF18181B),
                primaryContainer = Color(0xFF3F3F46), onPrimaryContainer = Color(0xFFF4F4F5),
                secondary = Color(0xFFA1A1AA), onSecondary = Color(0xFF18181B),
                secondaryContainer = Color(0xFF27272A), onSecondaryContainer = Color(0xFFE4E4E7),
                background = Color(0xFF0E0E10), onBackground = Color(0xFFE4E4E7),
                surface = Color(0xFF0E0E10), onSurface = Color(0xFFE4E4E7),
                surfaceVariant = Color(0xFF3F3F46), onSurfaceVariant = Color(0xFFB4B4BC),
                surfaceContainerLowest = Color(0xFF09090B), surfaceContainerLow = Color(0xFF18181B),
                surfaceContainer = Color(0xFF1F1F23), surfaceContainerHigh = Color(0xFF27272C),
                surfaceContainerHighest = Color(0xFF323238),
            )
        } else {
            m3LightColorScheme(
                primary = Color(0xFF27272A), onPrimary = Color.White,
                primaryContainer = Color(0xFFE4E4E7), onPrimaryContainer = Color(0xFF18181B),
                secondary = Color(0xFF52525B), onSecondary = Color.White,
                secondaryContainer = Color(0xFFE4E4E7), onSecondaryContainer = Color(0xFF18181B),
                background = Color(0xFFFAFAFA), onBackground = Color(0xFF18181B),
                surface = Color(0xFFFAFAFA), onSurface = Color(0xFF18181B),
                surfaceVariant = Color(0xFFE4E4E7), onSurfaceVariant = Color(0xFF52525B),
                surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFF4F4F5),
                surfaceContainer = Color(0xFFEEEEF0), surfaceContainerHigh = Color(0xFFE7E7EA),
                surfaceContainerHighest = Color(0xFFDFDFE3),
            )
        }
    }
}

@Composable
internal fun ComponentActivity.ModsAppearanceProvider(
    content: @Composable (ModsAppearanceState, ModsAppearanceActions) -> Unit,
) {
    val context = LocalContext.current
    val prefs = remember { getSharedPreferences("mods", Context.MODE_PRIVATE) }

    fun readTheme(): ModsThemeMode =
        ModsThemeMode.entries.firstOrNull { it.name == prefs.getString("theme", null) } ?: ModsThemeMode.SYSTEM

    fun readUiStyle(): ModsUiStyle =
        ModsUiStyle.entries.firstOrNull { it.name == prefs.getString("ui_style", null) } ?: ModsUiStyle.MATERIAL3

    fun readPalette(): ModsM3Palette {
        val default = if (supportsDynamicColor()) ModsM3Palette.DYNAMIC else ModsM3Palette.BLUE
        val saved = ModsM3Palette.entries.firstOrNull { it.name == prefs.getString("m3_palette", null) } ?: default
        return if (saved == ModsM3Palette.DYNAMIC && !supportsDynamicColor()) ModsM3Palette.BLUE else saved
    }

    var themeMode by remember { mutableStateOf(readTheme()) }
    var uiStyle by remember { mutableStateOf(readUiStyle()) }
    var m3Palette by remember { mutableStateOf(readPalette()) }

    DisposableEffect(prefs) {
        val listener = SharedPreferences.OnSharedPreferenceChangeListener { _, key ->
            when (key) {
                "theme" -> themeMode = readTheme()
                "ui_style" -> uiStyle = readUiStyle()
                "m3_palette" -> m3Palette = readPalette()
            }
        }
        prefs.registerOnSharedPreferenceChangeListener(listener)
        onDispose { prefs.unregisterOnSharedPreferenceChangeListener(listener) }
    }

    val dark = when (themeMode) {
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

    val state = ModsAppearanceState(
        uiStyle = uiStyle,
        themeMode = themeMode,
        m3Palette = m3Palette,
        isDark = dark,
    )
    val actions = remember(prefs) {
        ModsAppearanceActions(
            setUiStyle = { prefs.edit().putString("ui_style", it.name).apply() },
            setThemeMode = { prefs.edit().putString("theme", it.name).apply() },
            setM3Palette = { prefs.edit().putString("m3_palette", it.name).apply() },
        )
    }

    val miuixColors = remember(dark) {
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

    val m3Colors = remember(context, m3Palette, dark) {
        buildM3ColorScheme(context, m3Palette, dark)
    }

    if (uiStyle == ModsUiStyle.MATERIAL3) {
        MaterialTheme(colorScheme = m3Colors, shapes = M3ExpressiveShapes) {
            MiuixTheme(colors = miuixColors) {
                content(state, actions)
            }
        }
    } else {
        MiuixTheme(colors = miuixColors) {
            content(state, actions)
        }
    }
}
