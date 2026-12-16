package dev.spectra.pixl.ui

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalDensity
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

    /** шрифт брелка (тот же wqy12, что в прошивке); ставится из MainActivity */
    var typeface: Typeface = Typeface.MONOSPACE
    var typefaceBold: Typeface = Typeface.MONOSPACE

    private fun paint(size: Float = 12f, bold: Boolean = false) = Paint().apply {
        isAntiAlias = false
        isFilterBitmap = false
        // шрифт нарисован под 12 px: 12 — один в один, 24 — вдвое крупнее
        textSize = if (size > 14f) 24f else 12f
        typeface = if (bold) typefaceBold else this@Lcd.typeface
        color = INK
    }

    private fun blank(): Pair<Bitmap, Canvas> {
        val b = Bitmap.createBitmap(W, H, Bitmap.Config.ARGB_8888)
        val c = Canvas(b)
        c.drawColor(PAPER)
        return b to c
    }

    private fun statusBar(c: Canvas) {
        val p = paint(12f)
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

    /** экран «Связь с приложением» с всплывашкой, как после приёма карточки/фразы */
    fun linkToast(toast: String?, received: Int = 1): Bitmap {
        val (b, c) = blank()
        statusBar(c)
        val fill = Paint().apply { color = INK; isAntiAlias = false }
        val p = paint()
        c.drawRoundRect(RectF(0f, TOP.toFloat(), 128f, TOP + 14f), 7f, 7f, fill)
        val inv = paint().apply { color = PAPER }
        val t = "Связь с приложением"
        c.drawText(t, (W - textWidth(inv, t)) / 2f, TOP + 12f, inv)
        // значок NFC 2x, как в прошивке (ui_draw_icon)
        val ic = BrelokIcons.Nfc
        for (y in 0 until 16) for (x in 0 until 16)
            if ((ic[y] shr x) and 1 == 1) c.drawRect(4f + x * 2, TOP + 17f + y * 2, 6f + x * 2, TOP + 19f + y * 2, fill)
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
            val p = paint(24f, false).apply { color = PAPER }
            val s = "Спектра"
            c.drawText(s, (W - textWidth(p, s)) / 2f, 35f, p)
        }
        if (t > 0.8f) {
            val p = paint(12f)
            val s = "CUSTOM FIRMWARE"
            c.drawText(s, (W - textWidth(p, s)) / 2f, 56f, p)
        }
        return b
    }

    /** экран обновления: капсула, полоска, проценты */
    fun flash(percent: Int?, label: String): Bitmap {
        val (b, c) = blank()
        val fill = Paint().apply { color = INK; isAntiAlias = false }
        val stroke = Paint().apply { color = INK; isAntiAlias = false; style = Paint.Style.STROKE }
        val inv = paint().apply { color = PAPER }
        val p = paint()
        c.drawRoundRect(RectF(2f, 2f, 126f, 18f), 8f, 8f, fill)
        val t = "Обновление ПО"
        c.drawText(t, (W - textWidth(inv, t)) / 2f, 14f, inv)
        c.drawRect(8.5f, 27.5f, 119.5f, 38.5f, stroke)
        val n = ((percent ?: 0) * 108 / 100)
        var x = 10
        while (x < 10 + n) { c.drawRect(x.toFloat(), 29f, (x + 3).toFloat(), 37f, fill); x += 4 }
        val s = if (percent != null) "$percent%" else label
        c.drawText(s, (W - textWidth(p, s)) / 2f, 56f, p)
        return b
    }

    val desktopItems = listOf("Пульт", "Игры", "NFC-магия", "Приложение", "Радар", "Рисовалка", "Термометр", "Настройки")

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

/**
 * Брелок целиком, нарисованный «пикселями»: корпус, экран, джойстик.
 * Экран выводится целым масштабом, поэтому каждый пиксель брелка — чёткий квадрат.
 */
@Composable
fun DeviceArt(screen: Bitmap, modifier: Modifier = Modifier, glow: Float = 1f) {
    BoxWithConstraints(modifier.aspectRatio(BW.toFloat() / BH)) {
        val px = with(LocalDensity.current) { maxWidth.toPx() }
        val u = maxOf(1, (px / BW).toInt())
        val img = remember(screen) { screen.asImageBitmap() }
        Canvas(Modifier.fillMaxSize()) {
            val ox = ((size.width - u * BW) / 2f).toInt().toFloat()
            val oy = ((size.height - u * BH) / 2f).toInt().toFloat()
            val p = u.toFloat()
            fun r(x: Int, y: Int, w: Int, h: Int, c: Color) = drawRect(c, Offset(ox + x * p, oy + y * p), Size(w * p, h * p))
            // корпус
            drawPath(stairPath(ox, oy, ox + BW * p, oy + BH * p, 14, p), Gb.Ink)
            drawPath(stairPath(ox + 2 * p, oy + 2 * p, ox + (BW - 2) * p, oy + (BH - 2) * p, 12, p), Gb.Dark)
            drawPath(stairPath(ox + 3 * p, oy + 3 * p, ox + (BW - 3) * p, oy + (BH - 3) * p, 11, p), Gb.Ink)
            // ушко под кольцо
            drawPath(stairPath(ox + 8 * p, oy + 6 * p, ox + 14 * p, oy + 12 * p, 3, p), Gb.Paper)
            // рамка экрана
            r(SX - 3, SY - 3, 128 + 6, 64 + 6, Gb.Dark)
            r(SX - 1, SY - 1, 128 + 2, 64 + 2, Gb.Ink)
            drawImage(
                img,
                dstOffset = androidx.compose.ui.unit.IntOffset((ox + SX * p).toInt(), (oy + SY * p).toInt()),
                dstSize = androidx.compose.ui.unit.IntSize(128 * u, 64 * u),
                filterQuality = FilterQuality.None
            )
            // джойстик
            val cx = BW / 2
            val cy = SY + 64 + 24
            drawPath(stairPath(ox + (cx - 14) * p, oy + (cy - 14) * p, ox + (cx + 14) * p, oy + (cy + 14) * p, 14, p), Gb.Dark)
            drawPath(stairPath(ox + (cx - 11) * p, oy + (cy - 11) * p, ox + (cx + 11) * p, oy + (cy + 11) * p, 11, p), Gb.Light)
            drawPath(stairPath(ox + (cx - 9) * p, oy + (cy - 9) * p, ox + (cx + 9) * p, oy + (cy + 9) * p, 9, p), Gb.Paper)
            r(cx - 6, cy - 6, 4, 2, Gb.Light) // блик
            // стрелки < >
            for (k in 0..3) {
                r(cx - 25 + k, cy - k, 1, 1 + 2 * k, Gb.Light) // <
                r(cx + 25 - k, cy - k, 1, 1 + 2 * k, Gb.Light) // >
            }
        }
    }
}

private const val BW = 152
private const val BH = 136
private const val SX = 12
private const val SY = 14

/** только экран, без корпуса */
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
