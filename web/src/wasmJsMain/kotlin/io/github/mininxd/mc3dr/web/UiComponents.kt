package io.github.mininxd.mc3dr.web

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import top.yukonga.miuix.kmp.basic.ButtonDefaults
import top.yukonga.miuix.kmp.basic.Card
import top.yukonga.miuix.kmp.basic.HorizontalDivider
import top.yukonga.miuix.kmp.basic.Icon
import top.yukonga.miuix.kmp.basic.IconButton
import top.yukonga.miuix.kmp.basic.Text
import top.yukonga.miuix.kmp.basic.TextButton
import top.yukonga.miuix.kmp.basic.TextField
import top.yukonga.miuix.kmp.theme.MiuixTheme

val Mc3Red = Color(0xFFC41622)
val Mc3RedDeep = Color(0xFF8C0D15)
val RoomGreenBgLight = Color(0xFFE7F7ED)
val RoomGreenFgLight = Color(0xFF126E3A)
val RoomGreenBgDark = Color(0xFF153823)
val RoomGreenFgDark = Color(0xFF7BE5A3)
val ArcadeGoldBgLight = Color(0xFFFEF5DC)
val ArcadeGoldFgLight = Color(0xFF8A5A00)
val ArcadeGoldBgDark = Color(0xFF3A2D0C)
val ArcadeGoldFgDark = Color(0xFFF6C756)

enum class BadgeTone {
    Red,
    Green,
    Gold,
    Neutral,
}

@Composable
fun CenteredPageColumn(
    modifier: Modifier = Modifier,
    verticalGap: Int = 14,
    content: @Composable androidx.compose.foundation.layout.ColumnScope.() -> Unit,
) {
    BoxWithConstraints(
        modifier = modifier.fillMaxWidth(),
        contentAlignment = Alignment.TopCenter,
    ) {
        val hPad = if (maxWidth >= 720.dp) 24.dp else 12.dp
        Column(
            modifier = Modifier
                .widthIn(max = 1040.dp)
                .fillMaxWidth()
                .padding(horizontal = hPad, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(verticalGap.dp),
            content = content,
        )
    }
}

@Composable
fun BadgePill(
    label: String,
    tone: BadgeTone = BadgeTone.Neutral,
    darkTheme: Boolean = false,
) {
    val (bg, fg) = when (tone) {
        BadgeTone.Red -> Mc3Red to Color.White
        BadgeTone.Green -> if (darkTheme) RoomGreenBgDark to RoomGreenFgDark else RoomGreenBgLight to RoomGreenFgLight
        BadgeTone.Gold -> if (darkTheme) ArcadeGoldBgDark to ArcadeGoldFgDark else ArcadeGoldBgLight to ArcadeGoldFgLight
        BadgeTone.Neutral -> MiuixTheme.colorScheme.secondaryContainer to MiuixTheme.colorScheme.onSecondaryContainer
    }
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(8.dp))
            .background(bg)
            .padding(horizontal = 10.dp, vertical = 5.dp),
    ) {
        Text(
            text = label,
            fontSize = 11.sp,
            fontWeight = FontWeight.SemiBold,
            color = fg,
        )
    }
}

@Composable
fun Mc3RedSectionHeader(
    title: String,
    subtitle: String? = null,
    rightTag: String? = null,
) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .background(
                Brush.horizontalGradient(
                    colors = listOf(Mc3Red, Mc3RedDeep),
                ),
            )
            .padding(horizontal = 18.dp, vertical = 12.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    color = Color.White,
                    fontSize = 17.sp,
                    fontWeight = FontWeight.Bold,
                )
                if (!subtitle.isNullOrEmpty()) {
                    Spacer(modifier = Modifier.height(2.dp))
                    Text(
                        text = subtitle,
                        color = Color.White.copy(alpha = 0.86f),
                        fontSize = 12.sp,
                    )
                }
            }
            if (!rightTag.isNullOrEmpty()) {
                Spacer(modifier = Modifier.width(10.dp))
                Text(
                    text = rightTag,
                    color = Color.White.copy(alpha = 0.92f),
                    fontSize = 12.sp,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.SemiBold,
                )
            }
        }
    }
}

@Composable
fun CodeBlockCard(
    code: String,
    note: String? = null,
    onCopy: (String) -> Unit,
) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(MiuixTheme.colorScheme.secondaryContainer.copy(alpha = 0.55f))
            .border(
                width = 1.dp,
                color = MiuixTheme.colorScheme.dividerLine,
                shape = RoundedCornerShape(12.dp),
            )
            .padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.Top,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            SelectionContainer(modifier = Modifier.weight(1f)) {
                Text(
                    text = code,
                    fontFamily = FontFamily.Monospace,
                    fontSize = 12.sp,
                    lineHeight = 18.sp,
                    color = MiuixTheme.colorScheme.onSurface,
                )
            }
            Spacer(modifier = Modifier.width(8.dp))
            IconButton(
                onClick = { onCopy(code) },
                modifier = Modifier.size(32.dp),
            ) {
                Icon(
                    imageVector = WebIcons.Copy,
                    contentDescription = "Copy snippet",
                    tint = MiuixTheme.colorScheme.onSurfaceVariantActions,
                    modifier = Modifier.size(16.dp),
                )
            }
        }
        if (!note.isNullOrEmpty()) {
            Text(
                text = note,
                fontSize = 12.sp,
                color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
            )
        }
    }
}

@Composable
fun Mc3SearchInput(
    value: String,
    onValueChange: (String) -> Unit,
    placeholder: String,
    modifier: Modifier = Modifier,
) {
    TextField(
        value = value,
        onValueChange = onValueChange,
        label = placeholder,
        useLabelAsPlaceholder = true,
        singleLine = true,
        modifier = modifier.fillMaxWidth(),
        leadingIcon = {
            Icon(
                imageVector = WebIcons.Search,
                contentDescription = null,
                tint = MiuixTheme.colorScheme.onSurfaceVariantActions,
                modifier = Modifier
                    .padding(start = 12.dp, end = 6.dp)
                    .size(18.dp),
            )
        },
        trailingIcon = if (value.isNotEmpty()) {
            {
                IconButton(
                    onClick = { onValueChange("") },
                    modifier = Modifier.size(32.dp),
                ) {
                    Icon(
                        imageVector = WebIcons.Close,
                        contentDescription = "Clear",
                        tint = MiuixTheme.colorScheme.onSurfaceVariantActions,
                        modifier = Modifier.size(16.dp),
                    )
                }
            }
        } else null,
    )
}

@Composable
fun ExpandableFaqCard(item: TroubleshootingItem) {
    var expanded by remember(item.id) { mutableStateOf(false) }
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clickable { expanded = !expanded }
                .padding(16.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = item.question,
                    fontSize = 15.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = MiuixTheme.colorScheme.onSurface,
                    modifier = Modifier.weight(1f),
                )
                Spacer(modifier = Modifier.width(12.dp))
                Icon(
                    imageVector = if (expanded) WebIcons.ChevronUp else WebIcons.ChevronDown,
                    contentDescription = if (expanded) "Collapse" else "Expand",
                    tint = MiuixTheme.colorScheme.onSurfaceVariantActions,
                    modifier = Modifier.size(18.dp),
                )
            }
            AnimatedVisibility(visible = expanded) {
                Column {
                    Spacer(modifier = Modifier.height(10.dp))
                    HorizontalDivider()
                    Spacer(modifier = Modifier.height(10.dp))
                    Text(
                        text = item.answer,
                        fontSize = 14.sp,
                        lineHeight = 20.sp,
                        color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                    )
                }
            }
        }
    }
}

@Composable
fun PrimaryActionRow(
    primaryText: String,
    onPrimary: () -> Unit,
    secondaryText: String? = null,
    onSecondary: (() -> Unit)? = null,
    tertiaryText: String? = null,
    onTertiary: (() -> Unit)? = null,
) {
    BoxWithConstraints(modifier = Modifier.fillMaxWidth()) {
        if (maxWidth >= 520.dp) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                TextButton(
                    text = primaryText,
                    onClick = onPrimary,
                    colors = ButtonDefaults.textButtonColors(
                        color = Mc3Red,
                        textColor = Color.White,
                    ),
                )
                if (secondaryText != null && onSecondary != null) {
                    TextButton(
                        text = secondaryText,
                        onClick = onSecondary,
                    )
                }
                if (tertiaryText != null && onTertiary != null) {
                    TextButton(
                        text = tertiaryText,
                        onClick = onTertiary,
                    )
                }
            }
        } else {
            Column(
                modifier = Modifier.fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                TextButton(
                    text = primaryText,
                    onClick = onPrimary,
                    modifier = Modifier.fillMaxWidth(),
                    colors = ButtonDefaults.textButtonColors(
                        color = Mc3Red,
                        textColor = Color.White,
                    ),
                )
                if (secondaryText != null && onSecondary != null) {
                    TextButton(
                        text = secondaryText,
                        onClick = onSecondary,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
                if (tertiaryText != null && onTertiary != null) {
                    TextButton(
                        text = tertiaryText,
                        onClick = onTertiary,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
        }
    }
}
