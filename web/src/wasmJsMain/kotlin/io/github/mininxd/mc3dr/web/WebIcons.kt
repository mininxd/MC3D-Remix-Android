package io.github.mininxd.mc3dr.web

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathFillType
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

object WebIcons {
    private val ink = SolidColor(Color.Black)

    val Search: ImageVector by lazy {
        icon("Search") {
            path(stroke = ink, strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(11f, 4f)
                curveTo(14.87f, 4f, 18f, 7.13f, 18f, 11f)
                curveTo(18f, 14.87f, 14.87f, 18f, 11f, 18f)
                curveTo(7.13f, 18f, 4f, 14.87f, 4f, 11f)
                curveTo(4f, 7.13f, 7.13f, 4f, 11f, 4f)
                close()
                moveTo(20f, 20f)
                lineTo(16.05f, 16.05f)
            }
        }
    }

    val Close: ImageVector by lazy {
        icon("Close") {
            path(stroke = ink, strokeLineWidth = 2.1f, strokeLineCap = StrokeCap.Round) {
                moveTo(6f, 6f)
                lineTo(18f, 18f)
                moveTo(18f, 6f)
                lineTo(6f, 18f)
            }
        }
    }

    val Sun: ImageVector by lazy {
        icon("Sun") {
            path(stroke = ink, strokeLineWidth = 1.9f, strokeLineCap = StrokeCap.Round) {
                moveTo(12f, 8f)
                curveTo(14.21f, 8f, 16f, 9.79f, 16f, 12f)
                curveTo(16f, 14.21f, 14.21f, 16f, 12f, 16f)
                curveTo(9.79f, 16f, 8f, 14.21f, 8f, 12f)
                curveTo(8f, 9.79f, 9.79f, 8f, 12f, 8f)
                close()
                moveTo(12f, 2.5f); lineTo(12f, 4.5f)
                moveTo(12f, 19.5f); lineTo(12f, 21.5f)
                moveTo(2.5f, 12f); lineTo(4.5f, 12f)
                moveTo(19.5f, 12f); lineTo(21.5f, 12f)
                moveTo(5.2f, 5.2f); lineTo(6.6f, 6.6f)
                moveTo(17.4f, 17.4f); lineTo(18.8f, 18.8f)
                moveTo(18.8f, 5.2f); lineTo(17.4f, 6.6f)
                moveTo(6.6f, 17.4f); lineTo(5.2f, 18.8f)
            }
        }
    }

    val Moon: ImageVector by lazy {
        icon("Moon") {
            path(stroke = ink, strokeLineWidth = 1.9f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(20.5f, 14.5f)
                curveTo(19.2f, 18.3f, 15.6f, 21f, 11.4f, 21f)
                curveTo(6.2f, 21f, 2f, 16.8f, 2f, 11.6f)
                curveTo(2f, 7.4f, 4.7f, 3.8f, 8.5f, 2.5f)
                curveTo(7.9f, 4.1f, 7.8f, 6f, 8.4f, 7.9f)
                curveTo(9.4f, 11.1f, 12.1f, 13.7f, 15.4f, 14.4f)
                curveTo(17.2f, 14.8f, 18.9f, 14.8f, 20.5f, 14.5f)
                close()
            }
        }
    }

    val ChevronDown: ImageVector by lazy {
        icon("ChevronDown") {
            path(stroke = ink, strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(6f, 9f)
                lineTo(12f, 15f)
                lineTo(18f, 9f)
            }
        }
    }

    val ChevronUp: ImageVector by lazy {
        icon("ChevronUp") {
            path(stroke = ink, strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(6f, 15f)
                lineTo(12f, 9f)
                lineTo(18f, 15f)
            }
        }
    }

    val Copy: ImageVector by lazy {
        icon("Copy") {
            path(stroke = ink, strokeLineWidth = 1.9f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(9f, 9f); lineTo(20f, 9f); lineTo(20f, 20f); lineTo(9f, 20f); close()
                moveTo(5f, 15f); lineTo(4f, 15f); lineTo(4f, 4f); lineTo(15f, 4f); lineTo(15f, 5f)
            }
        }
    }

    val Check: ImageVector by lazy {
        icon("Check") {
            path(stroke = ink, strokeLineWidth = 2.2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(5f, 13f)
                lineTo(9.5f, 17.5f)
                lineTo(19f, 7f)
            }
        }
    }

    val OpenExternal: ImageVector by lazy {
        icon("OpenExternal") {
            path(stroke = ink, strokeLineWidth = 1.9f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(14f, 4f); lineTo(20f, 4f); lineTo(20f, 10f)
                moveTo(10f, 14f); lineTo(20f, 4f)
                moveTo(19f, 14f); lineTo(19f, 19f); lineTo(5f, 19f); lineTo(5f, 5f); lineTo(10f, 5f)
            }
        }
    }

    private fun icon(
        name: String,
        block: ImageVector.Builder.() -> Unit,
    ): ImageVector = ImageVector.Builder(
        name = name,
        defaultWidth = 24.dp,
        defaultHeight = 24.dp,
        viewportWidth = 24f,
        viewportHeight = 24f,
    ).apply(block).build()
}
