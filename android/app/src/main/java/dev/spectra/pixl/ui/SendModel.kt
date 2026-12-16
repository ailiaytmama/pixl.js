package dev.spectra.pixl.ui

import android.content.Context
import android.graphics.Bitmap
import android.graphics.ImageDecoder
import android.net.Uri
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import dev.spectra.pixl.data.Glyphs
import dev.spectra.pixl.data.PixlCommands
import dev.spectra.pixl.data.PixlCommands.IMG_H
import dev.spectra.pixl.data.PixlCommands.IMG_W

enum class SendMode(val label: String) { TEXT("Текст"), IMAGE("Картинка"), CARD("NFC-карточка"), PHRASE("Фраза"), CLEAR("Очистить") }

/** всё, что набрано на экране «Связь»; живёт, пока открыто приложение */
class SendModel {
    var mode by mutableStateOf(SendMode.TEXT)

    var text by mutableStateOf("")

    val bits = BooleanArray(IMG_W * IMG_H)
    var bitsRev by mutableIntStateOf(0)
    var eraser by mutableStateOf(false)
    var brush by mutableIntStateOf(2)
    private var photoLum: FloatArray? = null
    var hasPhoto by mutableStateOf(false)
    var threshold by mutableFloatStateOf(128f)

    var cardType by mutableStateOf(PixlCommands.CardType.URL)
    var cardTitle by mutableStateOf("")
    var cardA by mutableStateOf("")
    var cardB by mutableStateOf("")

    var phraseTitle by mutableStateOf("")
    var phraseText by mutableStateOf("")

    var clearCards by mutableStateOf(true)

    /* ---------- рисование ---------- */

    fun plot(x: Int, y: Int) {
        val r = brush
        for (dy in 0 until r) for (dx in 0 until r) {
            val X = x + dx - r / 2
            val Y = y + dy - r / 2
            if (X in 0 until IMG_W && Y in 0 until IMG_H) bits[Y * IMG_W + X] = !eraser
        }
    }

    fun line(x0: Int, y0: Int, x1: Int, y1: Int) {
        val n = maxOf(kotlin.math.abs(x1 - x0), kotlin.math.abs(y1 - y0), 1)
        for (i in 0..n) plot(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n)
        bitsRev++
    }

    fun clearImage() {
        bits.fill(false); photoLum = null; hasPhoto = false; bitsRev++
    }

    fun invert() {
        for (i in bits.indices) bits[i] = !bits[i]
        bitsRev++
    }

    fun loadPhoto(ctx: Context, uri: Uri) {
        val src = ImageDecoder.decodeBitmap(ImageDecoder.createSource(ctx.contentResolver, uri)) { d, info, _ ->
            d.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
            val s = maxOf(1, minOf(info.size.width / 320, info.size.height / 160))
            d.setTargetSize(info.size.width / s, info.size.height / s)
        }
        // «заполнить» рамку 80×40 с обрезкой краёв
        val scale = maxOf(IMG_W.toFloat() / src.width, IMG_H.toFloat() / src.height)
        val w = (src.width * scale).toInt().coerceAtLeast(IMG_W)
        val h = (src.height * scale).toInt().coerceAtLeast(IMG_H)
        val scaled = Bitmap.createScaledBitmap(src, w, h, true)
        val ox = (w - IMG_W) / 2
        val oy = (h - IMG_H) / 2
        val lum = FloatArray(IMG_W * IMG_H)
        for (y in 0 until IMG_H) for (x in 0 until IMG_W) {
            val c = scaled.getPixel(ox + x, oy + y)
            val r = (c shr 16) and 0xFF
            val g = (c shr 8) and 0xFF
            val b = c and 0xFF
            lum[y * IMG_W + x] = 0.3f * r + 0.59f * g + 0.11f * b
        }
        photoLum = lum
        hasPhoto = true
        dither()
    }

    /** растр Флойда — Штейнберга, как на сайте */
    fun dither() {
        val src = photoLum ?: return
        val l = src.copyOf()
        val t = threshold
        for (y in 0 until IMG_H) for (x in 0 until IMG_W) {
            val i = y * IMG_W + x
            val o = l[i]
            val n = if (o < t) 0f else 255f
            val e = o - n
            bits[i] = n == 0f
            if (x < IMG_W - 1) l[i + 1] += e * 7 / 16
            if (y < IMG_H - 1) {
                if (x > 0) l[i + IMG_W - 1] += e * 3 / 16
                l[i + IMG_W] += e * 5 / 16
                if (x < IMG_W - 1) l[i + IMG_W + 1] += e / 16
            }
        }
        bitsRev++
    }

    /* ---------- команда и превью ---------- */

    /** null + текст ошибки, если чего-то не хватает */
    fun build(): Pair<PixlCommands.Command?, String> = when (mode) {
        SendMode.TEXT ->
            if (text.isBlank()) null to "Напиши текст" else PixlCommands.Text(text.trim()) to "текст"
        SendMode.IMAGE ->
            if (bits.none { it }) null to "Нарисуй что-нибудь или выбери фото" else PixlCommands.Image(bits.copyOf()) to "картинку"
        SendMode.CARD -> when {
            cardTitle.isBlank() -> null to "Придумай подпись для карточки"
            cardA.isBlank() -> null to "Заполни поле «${cardType.aLabel}»"
            else -> PixlCommands.Card(cardType, cardTitle.trim(), cardA, cardB) to "карточку «${cardTitle.trim()}»"
        }
        SendMode.PHRASE -> when {
            phraseTitle.isBlank() || phraseText.isBlank() -> null to "Заполни оба поля"
            else -> PixlCommands.Phrase(phraseTitle.trim(), phraseText) to "фразу «${phraseTitle.trim()}»"
        }
        SendMode.CLEAR ->
            if (clearCards) PixlCommands.ClearCards to "очистку карточек" else PixlCommands.ClearPhrases to "очистку фраз"
    }

    fun preview(): Bitmap = when (mode) {
        SendMode.TEXT -> Lcd.text(PixlCommands.cutString(Glyphs.fix(text.trim()), PixlCommands.TEXT_MAX))
        SendMode.IMAGE -> Lcd.image(bits)
        SendMode.CARD -> Lcd.linkToast("Карточка добавлена")
        SendMode.PHRASE -> Lcd.linkToast("Фраза добавлена")
        SendMode.CLEAR -> Lcd.linkToast(if (clearCards) "Карточки удалены" else "Фразы удалены")
    }
}
