package io.github.mininxd.mc3dr.web

import androidx.compose.ui.graphics.Color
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

    val ArrowBack: ImageVector by lazy {
        icon("ArrowBack") {
            path(stroke = ink, strokeLineWidth = 2.1f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(15f, 6f)
                lineTo(9f, 12f)
                lineTo(15f, 18f)
            }
        }
    }

    val ChevronRight: ImageVector by lazy {
        icon("ChevronRight") {
            path(stroke = ink, strokeLineWidth = 2f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(9f, 6f)
                lineTo(15f, 12f)
                lineTo(9f, 18f)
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

    val Download: ImageVector by lazy {
        icon("Download") {
            path(stroke = ink, strokeLineWidth = 1.95f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(12f, 4f); lineTo(12f, 15f)
                moveTo(7.5f, 10.5f); lineTo(12f, 15f); lineTo(16.5f, 10.5f)
                moveTo(5f, 19f); lineTo(19f, 19f)
            }
        }
    }

    val Globe: ImageVector by lazy {
        icon("Globe") {
            path(stroke = ink, strokeLineWidth = 1.85f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(12f, 3f)
                curveTo(16.97f, 3f, 21f, 7.03f, 21f, 12f)
                curveTo(21f, 16.97f, 16.97f, 21f, 12f, 21f)
                curveTo(7.03f, 21f, 3f, 16.97f, 3f, 12f)
                curveTo(3f, 7.03f, 7.03f, 3f, 12f, 3f)
                close()
                moveTo(3.5f, 12f); lineTo(20.5f, 12f)
                moveTo(12f, 3.2f)
                curveTo(14.7f, 6f, 14.7f, 18f, 12f, 20.8f)
                moveTo(12f, 3.2f)
                curveTo(9.3f, 6f, 9.3f, 18f, 12f, 20.8f)
            }
        }
    }

    val Gamepad: ImageVector by lazy {
        icon("Gamepad") {
            path(stroke = ink, strokeLineWidth = 1.85f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(6f, 8f); lineTo(18f, 8f)
                curveTo(20f, 8f, 21f, 9.8f, 21f, 12.2f)
                lineTo(20.2f, 16.2f)
                curveTo(19.9f, 17.5f, 18.6f, 18f, 17.5f, 17.2f)
                lineTo(15f, 15.2f); lineTo(9f, 15.2f); lineTo(6.5f, 17.2f)
                curveTo(5.4f, 18f, 4.1f, 17.5f, 3.8f, 16.2f)
                lineTo(3f, 12.2f)
                curveTo(3f, 9.8f, 4f, 8f, 6f, 8f)
                close()
                moveTo(8f, 10.5f); lineTo(8f, 13.5f)
                moveTo(6.5f, 12f); lineTo(9.5f, 12f)
                moveTo(15.5f, 11.3f); lineTo(15.5f, 11.3f)
                moveTo(17.5f, 12.7f); lineTo(17.5f, 12.7f)
            }
        }
    }

    val Sliders: ImageVector by lazy {
        icon("Sliders") {
            path(stroke = ink, strokeLineWidth = 1.9f, strokeLineCap = StrokeCap.Round) {
                moveTo(4f, 7f); lineTo(20f, 7f)
                moveTo(4f, 12f); lineTo(20f, 12f)
                moveTo(4f, 17f); lineTo(20f, 17f)
                moveTo(9f, 5f); lineTo(9f, 9f)
                moveTo(15f, 10f); lineTo(15f, 14f)
                moveTo(10f, 15f); lineTo(10f, 19f)
            }
        }
    }

    val Bolt: ImageVector by lazy {
        icon("Bolt") {
            path(stroke = ink, strokeLineWidth = 1.9f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(13f, 2.5f)
                lineTo(5.5f, 13f)
                lineTo(11.5f, 13f)
                lineTo(10.5f, 21.5f)
                lineTo(18.5f, 11f)
                lineTo(12.5f, 11f)
                close()
            }
        }
    }

    val Code: ImageVector by lazy {
        icon("Code") {
            path(stroke = ink, strokeLineWidth = 1.95f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(8f, 7f); lineTo(3.5f, 12f); lineTo(8f, 17f)
                moveTo(16f, 7f); lineTo(20.5f, 12f); lineTo(16f, 17f)
                moveTo(13.5f, 5f); lineTo(10.5f, 19f)
            }
        }
    }

    val Cpu: ImageVector by lazy {
        icon("Cpu") {
            path(stroke = ink, strokeLineWidth = 1.85f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(7f, 7f); lineTo(17f, 7f); lineTo(17f, 17f); lineTo(7f, 17f); close()
                moveTo(10f, 10f); lineTo(14f, 10f); lineTo(14f, 14f); lineTo(10f, 14f); close()
                moveTo(9.5f, 3.5f); lineTo(9.5f, 6.5f)
                moveTo(14.5f, 3.5f); lineTo(14.5f, 6.5f)
                moveTo(9.5f, 17.5f); lineTo(9.5f, 20.5f)
                moveTo(14.5f, 17.5f); lineTo(14.5f, 20.5f)
                moveTo(3.5f, 9.5f); lineTo(6.5f, 9.5f)
                moveTo(3.5f, 14.5f); lineTo(6.5f, 14.5f)
                moveTo(17.5f, 9.5f); lineTo(20.5f, 9.5f)
                moveTo(17.5f, 14.5f); lineTo(20.5f, 14.5f)
            }
        }
    }

    val HelpCircle: ImageVector by lazy {
        icon("HelpCircle") {
            path(stroke = ink, strokeLineWidth = 1.85f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(12f, 3f)
                curveTo(16.97f, 3f, 21f, 7.03f, 21f, 12f)
                curveTo(21f, 16.97f, 16.97f, 21f, 12f, 21f)
                curveTo(7.03f, 21f, 3f, 16.97f, 3f, 12f)
                curveTo(3f, 7.03f, 7.03f, 3f, 12f, 3f)
                close()
                moveTo(9.3f, 9.2f)
                curveTo(9.7f, 7.7f, 11.2f, 7f, 12.6f, 7.3f)
                curveTo(14f, 7.6f, 14.8f, 8.9f, 14.5f, 10.2f)
                curveTo(14.2f, 11.4f, 12.2f, 12f, 12f, 13.6f)
                moveTo(12f, 16.8f); lineTo(12f, 17f)
            }
        }
    }

    val Info: ImageVector by lazy {
        icon("Info") {
            path(stroke = ink, strokeLineWidth = 1.85f, strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round) {
                moveTo(12f, 3f)
                curveTo(16.97f, 3f, 21f, 7.03f, 21f, 12f)
                curveTo(21f, 16.97f, 16.97f, 21f, 12f, 21f)
                curveTo(7.03f, 21f, 3f, 16.97f, 3f, 12f)
                curveTo(3f, 7.03f, 7.03f, 3f, 12f, 3f)
                close()
                moveTo(12f, 11f); lineTo(12f, 16.5f)
                moveTo(12f, 7.5f); lineTo(12f, 8f)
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
