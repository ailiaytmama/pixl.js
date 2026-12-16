package dev.spectra.pixl.ui

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.dp
import dev.spectra.pixl.data.PixlCommands

/**
 * Отрисовка экрана брелка 128×64 так же, как это делает прошивка:
 * без сглаживания, с тем же расположением элементов. Потом картинка
 * растягивается «по пикселям», и выглядит как настоящий LCD.
 */
object Lcd {
    const val W = 128
    const val H = 64
    private const val TOP = 13 // высота статус-бара прошивки

    private val INK = Neon.LcdInk.toArgb()
    private val PAPER = Neon.Lcd.toArgb()

    private fun paint(size: Float = 12f, bold: Boolean = false) = Paint().apply {
        isAntiAlias = false
        isFilterBitmap = false
        textSize = size
        typeface = if (bold) Typeface.DEFAULT_BOLD else Typeface.DEFAULT
        color = INK
    }

    private fun blank(): Pair<Bitmap, Canvas> {
        val b = Bitmap.createBitmap(W, H, Bitmap.Config.ARGB_8888)
        val c = Canvas(b)
        c.drawColor(PAPER)
        return b to c
    }

    private fun statusBar(c: Canvas) {
        val p = paint(10f)
        // батарейка справа
        val fill = Paint().apply { color = INK; isAntiAlias = false }
        val stroke = Paint().apply { color = INK; isAntiAlias = false; style = Paint.Style.STROKE; strokeWidth = 1f }
        c.drawRect(110.5f, 2.5f, 124.5f, 9.5f, stroke)
        c.drawRect(125f, 4f, 127f, 8f, fill)
        c.drawRect(112f, 4f, 121f, 8f, fill)
        c.drawText("Спектра", 2f, 10f, p)
        c.drawLine(0f, 12.5f, W.toFloat(), 12.5f, stroke)
    }

    private fun textWidth(p: Paint, s: String) = p.measureText(s)

    /** перенос по словам, как draw_wrapped в прошивке */
    private fun wrap(p: Paint, text: String, maxW: Float, maxLines: Int): List<String> {
        val out = mutableListOf<String>()
        val words = text.replace('\n', ' ').split(' ').filter { it.isNotEmpty() }
        var line = ""
        for (w in words) {
            val cand = if (line.isEmpty()) w else "$line $w"
            if (textWidth(p, cand) <= maxW || line.isEmpty()) {
                if (textWidth(p, cand) > maxW && line.isEmpty()) {
                    // слово длиннее строки — рубим
                    var cut = w
                    while (cut.length > 1 && textWidth(p, cut) > maxW) cut = cut.dropLast(1)
                    out += cut
                    line = w.drop(cut.length)
                } else line = cand
            } else {
                out += line
                line = w
            }
            if (out.size >= maxLines) return out.take(maxLines)
        }
        if (line.isNotEmpty()) out += line
        return out.take(maxLines)
    }

    fun text(msg: String): Bitmap {
        val (b, c) = blank()
        statusBar(c)
        val stroke = Paint().apply { color = INK; isAntiAlias = false; style = Paint.Style.STROKE }
        c.drawRoundRect(RectF(0.5f, TOP + 0.5f, 127.5f, 63.5f), 8f, 8f, stroke)
        val p = paint()
        val lines = wrap(p, msg.ifBlank { "..." }, 124f, 3)
        var y = TOP + 14f
        for (l in lines) {
            c.drawText(l, (W - textWidth(p, l)) / 2f, y, p)
            y += 13f
        }
        return b
    }

    fun image(bits: BooleanArray): Bitmap {
        val (b, c) = blank()
        statusBar(c)
        val ox = (W - PixlCommands.IMG_W) / 2
        val oy = TOP + 5
        val stroke = Paint().apply { color = INK; isAntiAlias = false; style = Paint.Style.STROKE }
        c.drawRoundRect(RectF(ox - 1.5f, oy - 1.5f, ox + PixlCommands.IMG_W + 1.5f, oy + PixlCommands.IMG_H + 1.5f), 3f, 3f, stroke)
        for (i in bits.indices) if (bits[i]) b.setPixel(ox + i % PixlCommands.IMG_W, oy + i / PixlCommands.IMG_W, INK)
        return b
    }

    /** экран «Связь с сайтом» с всплывашкой, как после приёма карточки/фразы */
    fun linkToast(toast: String?, received: Int = 1): Bitmap {
        val (b, c) = blank()
        statusBar(c)
        val fill = Paint().apply { color = INK; isAntiAlias = false }
        val p = paint()
        c.drawRoundRect(RectF(0f, TOP.toFloat(), 128f, TOP + 14f), 7f, 7f, fill)
        val inv = paint().apply { color = PAPER }
        val t = "Связь с сайтом"
        c.drawText(t, (W - textWidth(inv, t)) / 2f, TOP + 12f, inv)
        // значок NFC: три дуги
        val arc = Paint().apply { color = INK; isAntiAlias = false; style = Paint.Style.STROKE; strokeWidth = 2f }
        for (k in 0..2) {
            val r = 5f + k * 5f
            c.drawArc(RectF(14f - r, 41f - r, 14f + r, 41f + r), -50f, 100f, false, arc)
        }
        c.drawText("Поднеси", 58f, TOP + 27f, p)
        c.drawText("телефон", 58f, TOP + 40f, p)
        val r = "принято: $received"
        c.drawText(r, 127f - textWidth(p, r), TOP + 51f, p)
        if (toast != null) {
            val w = (textWidth(p, toast) + 12f).coerceAtMost(126f)
            val x = (W - w) / 2f
            val clear = Paint().apply { color = PAPER }
            c.drawRect(x - 1, TOP + 17f, x + w + 1, TOP + 35f, clear)
            c.drawRoundRect(RectF(x, TOP + 18f, x + w, TOP + 34f), 7f, 7f, fill)
            c.drawText(toast, x + 6f, TOP + 31f, inv)
        }
        return b
    }

    /** заставка «Спектра»: капсула раскрывается (t от 0 до 1) */
    fun splash(t: Float): Bitmap {
        val (b, c) = blank()
        val fill = Paint().apply { color = INK; isAntiAlias = false }
        val w = 30f + 92f * t.coerceIn(0f, 1f)
        c.drawRoundRect(RectF((W - w) / 2f, 14f, (W + w) / 2f, 42f), 14f, 14f, fill)
        if (t > 0.55f) {
            val p = paint(19f, true).apply { color = PAPER }
            val s = "Спектра"
            c.drawText(s, (W - textWidth(p, s)) / 2f, 35f, p)
        }
        if (t > 0.8f) {
            val p = paint(9f)
            val s = "CUSTOM FIRMWARE"
            c.drawText(s, (W - textWidth(p, s)) / 2f, 56f, p)
        }
        return b
    }

    val desktopItems = listOf("Пульт", "Игры", "NFC-магия", "Связь с сайтом", "Радар", "Рисовалка", "Термометр", "Настройки")

    /** рабочий стол: лента карточек с выделенной капсулой */
    fun desktop(sel: Int): Bitmap {
        val (b, c) = blank()
        statusBar(c)
        val fill = Paint().apply { color = INK; isAntiAlias = false }
        val stroke = Paint().apply { color = INK; isAntiAlias = false; style = Paint.Style.STROKE }
        val p = paint()
        val inv = paint().apply { color = PAPER }
        val n = desktopItems.size
        for (row in -1..1) {
            val i = ((sel + row) % n + n) % n
            val y = TOP + 19f + row * 16f
            if (row == 0) {
                c.drawRoundRect(RectF(2f, y - 8f, 121f, y + 8f), 8f, 8f, fill)
                c.drawRect(7f, y - 4f, 15f, y + 4f, Paint().apply { color = PAPER })
                c.drawText(desktopItems[i], 21f, y + 5f, inv)
            } else {
                c.drawRect(7.5f, y - 3.5f, 14.5f, y + 3.5f, stroke)
                c.drawText(desktopItems[i], 21f, y + 5f, p)
            }
        }
        // скроллбар
        c.drawLine(125.5f, TOP + 2f, 125.5f, 62f, stroke)
        val h = 48f / n
        c.drawRect(124f, TOP + 2f + sel * h, 127f, TOP + 2f + (sel + 1) * h, fill)
        return b
    }
}

/** брелок целиком: корпус, неоновая кромка, экран и джойстик */
@Composable
fun DeviceArt(screen: Bitmap, modifier: Modifier = Modifier, glow: Float = 1f) {
    BoxWithConstraints(modifier.aspectRatio(0.86f), contentAlignment = Alignment.TopCenter) {
        val w = maxWidth
        Canvas(Modifier.fillMaxSize()) {
            val r = size.width * 0.14f
            val pad = size.width * 0.03f
            val body = Size(size.width - pad * 2, size.height - pad * 2)
            // мягкое свечение
            for (k in 4 downTo 1) {
                drawRoundRect(
                    brush = Brush.linearGradient(listOf(Neon.Cyan, Neon.Violet, Neon.Pink)),
                    topLeft = Offset(pad - k * 3f, pad - k * 3f),
                    size = Size(body.width + k * 6f, body.height + k * 6f),
                    cornerRadius = CornerRadius(r + k * 3f),
                    alpha = 0.06f * glow,
                    style = Stroke(width = 6f)
                )
            }
            drawRoundRect(
                brush = Brush.verticalGradient(listOf(Color(0xFF2A2740), Color(0xFF141320))),
                topLeft = Offset(pad, pad),
                size = body,
                cornerRadius = CornerRadius(r)
            )
            drawRoundRect(
                brush = Brush.linearGradient(listOf(Neon.Cyan, Neon.Violet, Neon.Pink)),
                topLeft = Offset(pad, pad),
                size = body,
                cornerRadius = CornerRadius(r),
                alpha = 0.85f * glow,
                style = Stroke(width = size.width * 0.012f)
            )
            // ободок экрана
            val sx = size.width * 0.11f
            val sy = size.height * 0.09f
            val sw = size.width - sx * 2
            val sh = sw / 2f
            drawRoundRect(
                color = Color(0xFF07070C),
                topLeft = Offset(sx - size.width * 0.025f, sy - size.width * 0.025f),
                size = Size(sw + size.width * 0.05f, sh + size.width * 0.05f),
                cornerRadius = CornerRadius(size.width * 0.04f)
            )
            // джойстик
            val cx = size.width / 2f
            val cy = size.height * 0.80f
            val jr = size.width * 0.11f
            drawCircle(Color(0xFF0B0A12), radius = jr * 1.25f, center = Offset(cx, cy))
            drawCircle(
                brush = Brush.radialGradient(listOf(Color(0xFF4A4566), Color(0xFF1E1C2C)), center = Offset(cx - jr * 0.3f, cy - jr * 0.3f), radius = jr * 1.4f),
                radius = jr, center = Offset(cx, cy)
            )
            drawCircle(Neon.Pink.copy(alpha = 0.8f * glow), radius = jr, center = Offset(cx, cy), style = Stroke(width = size.width * 0.008f))
            // стрелочки влево/вправо
            val a = jr * 1.7f
            val t = size.width * 0.022f
            for (dir in listOf(-1f, 1f)) {
                val x = cx + dir * a
                drawLine(Neon.Dim, Offset(x - dir * t, cy - t), Offset(x, cy), strokeWidth = 4f)
                drawLine(Neon.Dim, Offset(x - dir * t, cy + t), Offset(x, cy), strokeWidth = 4f)
            }
            // отверстие под кольцо
            drawCircle(Color(0xFF07070C), radius = size.width * 0.025f, center = Offset(size.width * 0.1f, size.width * 0.06f))
        }
        val sx = w * 0.11f
        val sw = w - sx * 2
        Box(
            Modifier
                .offset(y = w / 0.86f * 0.09f)
                .size(width = sw, height = sw / 2f)
        ) {
            Image(
                bitmap = screen.asImageBitmap(),
                contentDescription = "Экран брелка",
                modifier = Modifier.fillMaxSize(),
                contentScale = ContentScale.FillBounds,
                filterQuality = FilterQuality.None
            )
        }
    }
}

/** только экран, без корпуса — для превью в узких местах */
@Composable
fun LcdOnly(screen: Bitmap, modifier: Modifier = Modifier) {
    Image(
        bitmap = screen.asImageBitmap(),
        contentDescription = "Экран брелка",
        modifier = modifier.fillMaxWidth().aspectRatio(2f),
        contentScale = ContentScale.FillBounds,
        filterQuality = FilterQuality.None
    )
}
