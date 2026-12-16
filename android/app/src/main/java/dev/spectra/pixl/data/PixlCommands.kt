package dev.spectra.pixl.data

import java.io.ByteArrayOutputStream

/**
 * Команды для брелка: та же раскладка байтов, что разбирает прошивка в app_link.c.
 * NDEF MIME «application/x-pixl», первый байт — код команды.
 */
object PixlCommands {
    const val MIME = "application/x-pixl"
    const val PAGES = "https://ailiaytmama.github.io/pixl.js/"

    const val IMG_W = 80
    const val IMG_H = 40

    /* ограничения прошивки (байты UTF-8 без завершающего нуля) */
    const val TEXT_MAX = 99
    const val CARD_TITLE_MAX = 23
    const val CARD_A_MAX = 99
    const val CARD_B_MAX = 31
    const val PHRASE_TITLE_MAX = 19
    const val PHRASE_TEXT_MAX = 59

    enum class CardType(val code: Int, val label: String, val aLabel: String, val aHint: String, val bLabel: String?, val bHint: String) {
        URL(0, "Ссылка", "Адрес", "https://", null, ""),
        WIFI(1, "Wi-Fi", "Имя сети", "Keenetic-9805", "Пароль", "пароль"),
        CONTACT(2, "Визитка", "Имя", "Илья", "Телефон", "+7"),
        APP(3, "Приложение", "Пакет", "com.whatsapp", null, ""),
        GEO(4, "Геоточка", "Координаты", "55.7539,37.6208", null, ""),
        MESSAGE(5, "Сообщение", "Текст сообщения", "Ты лучший!", null, ""),
    }

    sealed interface Command {
        val payload: ByteArray
    }

    class Text(val text: String) : Command {
        override val payload get() = byteArrayOf(1) + utf8Cut(Glyphs.fix(text), TEXT_MAX)
    }

    /** bits: IMG_W*IMG_H, true = чёрная точка */
    class Image(val bits: BooleanArray) : Command {
        override val payload: ByteArray
            get() {
                val out = ByteArray(1 + IMG_W * IMG_H / 8)
                out[0] = 2
                for (i in bits.indices) if (bits[i]) {
                    val y = i / IMG_W
                    val x = i % IMG_W
                    val idx = 1 + y * (IMG_W / 8) + (x shr 3)
                    out[idx] = (out[idx].toInt() or (1 shl (x and 7))).toByte()
                }
                return out
            }
    }

    class Card(val type: CardType, val title: String, val a: String, val b: String) : Command {
        override val payload: ByteArray
            get() {
                val s = ByteArrayOutputStream()
                s.write(3)
                s.write(type.code)
                s.write(utf8Cut(Glyphs.fix(title), CARD_TITLE_MAX)); s.write(0)
                if (type == CardType.MESSAGE) {
                    s.write(utf8Cut(PAGES + "r.html", CARD_A_MAX)); s.write(0)
                    s.write(utf8Cut(a, CARD_B_MAX)); s.write(0)
                } else {
                    s.write(utf8Cut(a.trim(), CARD_A_MAX)); s.write(0)
                    s.write(utf8Cut(b.trim(), CARD_B_MAX)); s.write(0)
                }
                return s.toByteArray()
            }
    }

    class Phrase(val title: String, val text: String) : Command {
        override val payload: ByteArray
            get() {
                val s = ByteArrayOutputStream()
                s.write(4)
                s.write(utf8Cut(Glyphs.fix(title), PHRASE_TITLE_MAX)); s.write(0)
                s.write(utf8Cut(text, PHRASE_TEXT_MAX)); s.write(0)
                return s.toByteArray()
            }
    }

    object ClearCards : Command {
        override val payload get() = byteArrayOf(5)
    }

    object ClearPhrases : Command {
        override val payload get() = byteArrayOf(6)
    }

    fun utf8Len(s: String) = s.toByteArray(Charsets.UTF_8).size

    /** обрезает строку так, чтобы в UTF-8 было не больше max байт, не разрывая символы */
    fun utf8Cut(s: String, max: Int): ByteArray {
        val sb = StringBuilder()
        var n = 0
        var i = 0
        while (i < s.length) {
            val cp = s.codePointAt(i)
            val len = String(Character.toChars(cp)).toByteArray(Charsets.UTF_8).size
            if (n + len > max) break
            sb.appendCodePoint(cp)
            n += len
            i += Character.charCount(cp)
        }
        return sb.toString().toByteArray(Charsets.UTF_8)
    }

    fun cutString(s: String, max: Int) = String(utf8Cut(s, max), Charsets.UTF_8)
}

/**
 * Шрифт брелка (wqy12) не умеет часть символов. Заменяем их на похожие,
 * чтобы на экране не было дыр.
 */
object Glyphs {
    private val missing = setOf(
        'Е', 'Ж', 'Й', 'Х', 'Ц', 'Ш', 'Щ', 'Ъ', 'Ы', 'Ь', 'Ю', 'ъ', 'ѐ',
        '←', '→', '↑', '↓', '▲', '▼', '●', '★', '█', '•', '…', '«', '»', '—', '№', '°', '◄', '►'
    )

    fun isMissing(c: Char) = c in missing

    fun fix(s: String): String {
        val sb = StringBuilder()
        var i = 0
        while (i < s.length) {
            val cp = s.codePointAt(i)
            i += Character.charCount(cp)
            // эмодзи и прочие символы вне BMP брелок не нарисует
            if (cp > 0xFFFF || cp in 0x2600..0x27BF || cp == 0xFE0F || cp == 0x200D) continue
            val c = cp.toChar()
            when (c) {
                'Е', 'Ж', 'Й', 'Х', 'Ц', 'Ш', 'Щ', 'Ъ', 'Ы', 'Ь', 'Ю' -> sb.append(c.lowercaseChar())
                'ъ' -> sb.append('ь')
                'ѐ' -> sb.append('е')
                '…' -> sb.append("...")
                '—', '–' -> sb.append('-')
                '«', '»', '„', '“', '”' -> sb.append('"')
                '•', '●' -> sb.append('*')
                '№' -> sb.append("N")
                '°' -> sb.append(' ')
                '←', '◄' -> sb.append('<')
                '→', '►' -> sb.append('>')
                '↑', '▲' -> sb.append('^')
                '↓', '▼' -> sb.append('v')
                '★', '█' -> sb.append('*')
                else -> sb.append(c)
            }
        }
        return sb.toString()
    }

    fun hasProblems(s: String) = s.any { it in missing } || s.codePoints().anyMatch { it > 0xFFFF || it in 0x2600..0x27BF }
}
