package dev.spectra.pixl.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

object Neon {
    val Bg = Color(0xFF0A0A12)
    val Bg2 = Color(0xFF120C22)
    val Card = Color(0xFF15141F)
    val CardHi = Color(0xFF1D1B2C)
    val Line = Color(0xFF2B2940)
    val Cyan = Color(0xFF7CF7FF)
    val Pink = Color(0xFFFF5AD1)
    val Violet = Color(0xFF9B7BFF)
    val Lime = Color(0xFFB8FF6A)
    val Text = Color(0xFFEEEEFF)
    val Dim = Color(0xFF9A99B3)
    val Danger = Color(0xFFFF6B7A)

    val Lcd = Color(0xFFD7E3D2)
    val LcdInk = Color(0xFF17201B)

    val accent = Brush.linearGradient(listOf(Cyan, Violet, Pink))
    val accentH = Brush.horizontalGradient(listOf(Cyan, Pink))
    val background = Brush.verticalGradient(listOf(Color(0xFF1B1030), Bg, Bg))
}

private val scheme = darkColorScheme(
    primary = Neon.Cyan,
    onPrimary = Neon.Bg,
    secondary = Neon.Pink,
    onSecondary = Neon.Bg,
    tertiary = Neon.Violet,
    background = Neon.Bg,
    onBackground = Neon.Text,
    surface = Neon.Card,
    onSurface = Neon.Text,
    surfaceVariant = Neon.CardHi,
    onSurfaceVariant = Neon.Dim,
    surfaceContainer = Neon.Card,
    surfaceContainerHigh = Neon.CardHi,
    surfaceContainerLow = Neon.Bg2,
    outline = Neon.Line,
    outlineVariant = Neon.Line,
    error = Neon.Danger,
)

private val type = Typography(
    displaySmall = TextStyle(fontSize = 34.sp, fontWeight = FontWeight.Black, letterSpacing = (-0.5).sp),
    headlineSmall = TextStyle(fontSize = 24.sp, fontWeight = FontWeight.Bold),
    titleLarge = TextStyle(fontSize = 20.sp, fontWeight = FontWeight.Bold),
    titleMedium = TextStyle(fontSize = 16.sp, fontWeight = FontWeight.SemiBold),
    bodyLarge = TextStyle(fontSize = 16.sp, lineHeight = 22.sp),
    bodyMedium = TextStyle(fontSize = 14.sp, lineHeight = 20.sp),
    labelLarge = TextStyle(fontSize = 15.sp, fontWeight = FontWeight.SemiBold),
    labelMedium = TextStyle(fontSize = 12.sp, fontWeight = FontWeight.Medium),
)

@Composable
fun SpectraTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = scheme, typography = type, content = content)
}
