package dev.spectra.pixl.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.remember
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.sp
import dev.spectra.pixl.R
import kotlin.math.roundToInt

/**
 * Четыре оттенка тусклого зелёного, как у экрана брелка и старого Game Boy.
 * Больше цветов в приложении нет.
 */
object Gb {
    val Paper = Color(0xFFC4CFA1) // фон, «выключенный пиксель»
    val Light = Color(0xFF9DAA7A) // подложки, неактивное
    val Dark = Color(0xFF55673F)  // второстепенный текст, рамки
    val Ink = Color(0xFF1F2B1C)   // «включённый пиксель»
}

/** старые имена — чтобы экран-превью брелка рисовался той же палитрой */
object Neon {
    val Lcd = Gb.Paper
    val LcdInk = Gb.Ink
}

val PixelFont = FontFamily(
    Font(R.font.spectra_pixel, FontWeight.Normal),
    Font(R.font.spectra_pixel_bold, FontWeight.Bold),
)

/**
 * Размер «пикселя брелка» на экране телефона: целое число физических пикселей,
 * чтобы шрифт и рамки были чёткими. На Pixel Fold это 3 px.
 */
class Pix(val px: Int, private val density: Float) {
    val dp: Dp get() = Dp(px / density)
    operator fun times(n: Int): Dp = Dp(px * n / density)
    fun text(k: Int, fontScale: Float): TextUnit = ((12f * px * k) / density / fontScale).sp
}

val LocalPix = compositionLocalOf { Pix(3, 2.625f) }

@Composable
fun SpectraTheme(content: @Composable () -> Unit) {
    val d = LocalDensity.current
    val wide = LocalConfiguration.current.screenWidthDp >= 600
    // на большом внутреннем экране — пиксель на 1 крупнее, чтобы не мельчить
    val pix = remember(d.density, wide) { Pix(maxOf(2, (d.density * 1.15f).roundToInt()) + if (wide) 1 else 0, d.density) }
    val body = pix.text(1, d.fontScale)
    val big = pix.text(2, d.fontScale)
    val line1 = (body.value * 1.3f).sp
    val line2 = (big.value * 1.15f).sp
    val base = TextStyle(fontFamily = PixelFont, color = Gb.Ink, fontSize = body, lineHeight = line1)
    val type = Typography(
        displaySmall = base.copy(fontSize = big, lineHeight = line2, fontWeight = FontWeight.Bold),
        headlineSmall = base.copy(fontSize = big, lineHeight = line2, fontWeight = FontWeight.Bold),
        titleLarge = base.copy(fontSize = big, lineHeight = line2, fontWeight = FontWeight.Bold),
        titleMedium = base.copy(fontWeight = FontWeight.Bold),
        bodyLarge = base,
        bodyMedium = base,
        bodySmall = base,
        labelLarge = base.copy(fontWeight = FontWeight.Bold),
        labelMedium = base,
        labelSmall = base,
    )
    val scheme = lightColorScheme(
        primary = Gb.Ink, onPrimary = Gb.Paper,
        secondary = Gb.Dark, onSecondary = Gb.Paper,
        background = Gb.Paper, onBackground = Gb.Ink,
        surface = Gb.Paper, onSurface = Gb.Ink,
        surfaceVariant = Gb.Light, onSurfaceVariant = Gb.Dark,
        outline = Gb.Ink, error = Gb.Ink,
    )
    CompositionLocalProvider(LocalPix provides pix) {
        MaterialTheme(colorScheme = scheme, typography = type, content = content)
    }
}
