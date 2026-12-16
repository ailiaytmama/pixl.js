package dev.spectra.pixl.ui

import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import dev.spectra.pixl.data.PixlCommands
import kotlinx.coroutines.delay
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sqrt

/* ======================= пиксельная геометрия ======================= */

/** насколько срезан угол в каждой строке — как у капсул в прошивке */
private fun insets(r: Int): IntArray = IntArray(r) { k ->
    val d = r - k - 0.5f
    (r - sqrt((r * r - d * d).coerceAtLeast(0f))).roundToInt()
}

/** прямоугольник с «лесенкой» на углах; r — радиус в пикселях брелка, p — размер пикселя */
fun stairPath(x0: Float, y0: Float, x1: Float, y1: Float, rIn: Int, p: Float): Path {
    val maxR = (min(x1 - x0, y1 - y0) / 2f / p).toInt()
    val r = min(rIn, maxR).coerceAtLeast(0)
    val path = Path()
    if (r == 0) {
        path.moveTo(x0, y0); path.lineTo(x1, y0); path.lineTo(x1, y1); path.lineTo(x0, y1); path.close()
        return path
    }
    val ins = insets(r)
    path.moveTo(x0 + ins[0] * p, y0)
    path.lineTo(x1 - ins[0] * p, y0)
    for (k in 0 until r) {
        val y = y0 + (k + 1) * p
        path.lineTo(x1 - ins[k] * p, y)
        path.lineTo(x1 - (if (k + 1 < r) ins[k + 1] else 0) * p, y)
    }
    path.lineTo(x1, y1 - r * p)
    for (k in r - 1 downTo 0) {
        path.lineTo(x1 - ins[k] * p, y1 - (k + 1) * p)
        path.lineTo(x1 - ins[k] * p, y1 - k * p)
    }
    path.lineTo(x0 + ins[0] * p, y1)
    for (k in 0 until r) {
        val y = y1 - (k + 1) * p
        path.lineTo(x0 + ins[k] * p, y)
        path.lineTo(x0 + (if (k + 1 < r) ins[k + 1] else 0) * p, y)
    }
    path.lineTo(x0, y0 + r * p)
    for (k in r - 1 downTo 0) {
        path.lineTo(x0 + ins[k] * p, y0 + (k + 1) * p)
        path.lineTo(x0 + ins[k] * p, y0 + k * p)
    }
    path.close()
    return path
}

/** фон и рамка с пиксельными углами */
fun Modifier.pixelBox(fill: Color? = null, border: Color? = Gb.Ink, r: Int = 6, thick: Int = 1): Modifier = composed {
    val p = LocalPix.current.px.toFloat()
    drawBehind {
        val outer = stairPath(0f, 0f, size.width, size.height, r, p)
        if (fill != null) drawPath(outer, fill)
        if (border != null) {
            val t = thick * p
            val inner = stairPath(t, t, size.width - t, size.height - t, (r - thick).coerceAtLeast(0), p)
            val ring = Path()
            ring.op(outer, inner, PathOperation.Difference)
            drawPath(ring, border)
        }
    }
}

/** растр Байера, как в играх брелка: level 0..16 */
private val bayer = arrayOf(intArrayOf(0, 8, 2, 10), intArrayOf(12, 4, 14, 6), intArrayOf(3, 11, 1, 9), intArrayOf(15, 7, 13, 5))

fun Modifier.dither(level: Int, color: Color = Gb.Ink): Modifier = composed {
    val p = LocalPix.current.px.toFloat()
    drawBehind {
        val cols = (size.width / p).toInt() + 1
        val rows = (size.height / p).toInt() + 1
        for (y in 0 until rows) for (x in 0 until cols)
            if (level > bayer[y and 3][x and 3]) drawRect(color, Offset(x * p, y * p), Size(p, p))
    }
}

/* ======================= мелкие элементы ======================= */

@Composable
fun Gap(units: Int) {
    val pix = LocalPix.current
    Spacer(Modifier.height(pix * units))
}

@Composable
fun HGap(units: Int) {
    val pix = LocalPix.current
    Spacer(Modifier.width(pix * units))
}

/** иконка 16×16 из прошивки, каждый бит — квадрат в размер «пикселя брелка» */
@Composable
fun PixIcon(bits: IntArray, color: Color = Gb.Ink, scale: Int = 1, modifier: Modifier = Modifier) {
    val pix = LocalPix.current
    Canvas(modifier.size(pix * (16 * scale))) {
        val p = pix.px.toFloat() * scale
        for (y in 0 until 16) {
            val row = bits[y]
            for (x in 0 until 16) if ((row shr x) and 1 == 1) drawRect(color, Offset(x * p, y * p), Size(p, p))
        }
    }
}

@Composable
fun Hint(text: String, modifier: Modifier = Modifier, color: Color = Gb.Dark, align: TextAlign? = null) {
    Text(text, style = MaterialTheme.typography.bodyMedium, color = color, modifier = modifier, textAlign = align)
}

/* ======================= капсулы и кнопки ======================= */

/**
 * Кнопка-капсула брелка. filled — залитая (главное действие), иначе рамка.
 * При нажатии инвертируется, как выделение в меню брелка.
 */
@Composable
fun PixelButton(
    text: String,
    icon: IntArray? = null,
    modifier: Modifier = Modifier,
    filled: Boolean = false,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    val pix = LocalPix.current
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val haptic = LocalHapticFeedback.current
    val inverted = enabled && (filled != pressed)
    val fg = if (!enabled) Gb.Dark else if (inverted) Gb.Paper else Gb.Ink
    Row(
        modifier
            .pixelBox(fill = if (inverted) Gb.Ink else if (!enabled) Gb.Light else Gb.Paper, border = if (enabled) Gb.Ink else Gb.Dark, r = 7)
            .clickable(interactionSource = src, indication = null, enabled = enabled) {
                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                onClick()
            }
            .heightIn(min = pix * 18)
            .padding(horizontal = pix * 8, vertical = pix * 3),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.Center
    ) {
        if (icon != null) {
            PixIcon(icon, fg)
            HGap(5)
        }
        Text(text, style = MaterialTheme.typography.labelLarge, color = fg, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

/** заголовок-капсула, как «Связь с приложением» на брелке */
@Composable
fun TitleBar(text: String, modifier: Modifier = Modifier, big: Boolean = false) {
    val pix = LocalPix.current
    Box(
        modifier.fillMaxWidth().pixelBox(fill = Gb.Ink, border = null, r = if (big) 10 else 7)
            .padding(vertical = pix * if (big) 4 else 2),
        contentAlignment = Alignment.Center
    ) {
        Text(
            text,
            style = if (big) MaterialTheme.typography.titleLarge else MaterialTheme.typography.titleMedium,
            color = Gb.Paper, maxLines = 1
        )
    }
}

/**
 * Строка-карточка из меню брелка: иконка, название, подсказка справа.
 * selected (или нажатие) — залитая капсула с бликом.
 */
@Composable
fun CardRow(
    icon: IntArray?,
    title: String,
    hint: String? = null,
    modifier: Modifier = Modifier,
    selected: Boolean = false,
    enabled: Boolean = true,
    onClick: (() -> Unit)? = null,
) {
    val pix = LocalPix.current
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val haptic = LocalHapticFeedback.current
    val inv = selected || pressed
    val fg = if (!enabled) Gb.Dark else if (inv) Gb.Paper else Gb.Ink
    Row(
        modifier
            .fillMaxWidth()
            .pixelBox(fill = if (inv) Gb.Ink else null, border = if (inv) null else Gb.Ink, r = 8)
            .then(
                if (inv) Modifier.drawBehind {
                    // блик в левом верхнем углу, как на брелке
                    val p = pix.px.toFloat()
                    drawRect(Gb.Paper, Offset(p * 6, p * 2), Size(p * 6, p))
                    drawRect(Gb.Paper, Offset(p * 4, p * 3), Size(p * 2, p))
                } else Modifier
            )
            .then(
                if (onClick != null) Modifier.clickable(interactionSource = src, indication = null, enabled = enabled) {
                    haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                    onClick()
                } else Modifier
            )
            .heightIn(min = pix * 22)
            .padding(horizontal = pix * 6, vertical = pix * 3),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (icon != null) {
            PixIcon(icon, fg)
            HGap(6)
        }
        Text(title, style = MaterialTheme.typography.bodyLarge, color = fg, modifier = Modifier.weight(1f), maxLines = 2, overflow = TextOverflow.Ellipsis)
        if (hint != null) {
            HGap(4)
            Text(hint, style = MaterialTheme.typography.bodyMedium, color = if (inv) Gb.Light else Gb.Dark, maxLines = 1)
        }
    }
}

/** панель с рамкой; заголовок — капсула на верхней кромке */
@Composable
fun Panel(
    title: String? = null,
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit,
) {
    val pix = LocalPix.current
    Box(modifier.fillMaxWidth()) {
        Column(
            Modifier
                .fillMaxWidth()
                .padding(top = if (title != null) pix * 8 else pix * 0)
                .pixelBox(fill = null, border = Gb.Ink, r = 6)
                .padding(start = pix * 7, end = pix * 7, bottom = pix * 7, top = if (title != null) pix * 12 else pix * 7),
            content = content
        )
        if (title != null) {
            Box(
                Modifier.padding(start = pix * 8).pixelBox(fill = Gb.Ink, border = null, r = 8)
                    .padding(horizontal = pix * 7, vertical = pix * 2)
            ) {
                Text(title, style = MaterialTheme.typography.titleMedium, color = Gb.Paper, maxLines = 1)
            }
        }
    }
}

/** ряд капсул-переключателей */
@Composable
fun <T> PillSelector(items: List<T>, selected: T, label: (T) -> String, icon: (T) -> IntArray?, onSelect: (T) -> Unit) {
    val pix = LocalPix.current
    Row(
        Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
        horizontalArrangement = Arrangement.spacedBy(pix * 4)
    ) {
        items.forEach { item ->
            PixelButton(label(item), icon(item), filled = item == selected) { onSelect(item) }
        }
    }
}

/* ======================= ввод ======================= */

/** сегментная полоска, как индикатор батареи брелка */
@Composable
fun SegBar(progress: Float, modifier: Modifier = Modifier, segments: Int = 16) {
    val pix = LocalPix.current
    Canvas(modifier.fillMaxWidth().height(pix * 7)) {
        val p = pix.px.toFloat()
        drawRect(Gb.Ink, Offset.Zero, Size(size.width, p))
        drawRect(Gb.Ink, Offset(0f, size.height - p), Size(size.width, p))
        drawRect(Gb.Ink, Offset.Zero, Size(p, size.height))
        drawRect(Gb.Ink, Offset(size.width - p, 0f), Size(p, size.height))
        val inner = size.width - 4 * p
        val sw = inner / segments
        val n = (progress.coerceIn(0f, 1f) * segments).roundToInt()
        for (i in 0 until n) drawRect(Gb.Ink, Offset(2 * p + i * sw, 2 * p), Size(sw - p, size.height - 4 * p))
    }
}

/** поле ввода в рамке; брелок считает байты — русская буква весит 2 */
@Composable
fun PixField(
    value: String,
    onValue: (String) -> Unit,
    label: String,
    maxBytes: Int,
    modifier: Modifier = Modifier,
    placeholder: String = "",
    singleLine: Boolean = true,
    minLines: Int = 1,
) {
    val pix = LocalPix.current
    val used = PixlCommands.utf8Len(value)
    Column(modifier.fillMaxWidth()) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label, style = MaterialTheme.typography.labelLarge, modifier = Modifier.weight(1f))
            Text("место ${maxBytes - used}", style = MaterialTheme.typography.bodyMedium, color = Gb.Dark)
        }
        Gap(2)
        BasicTextField(
            value = value,
            onValueChange = { v -> onValue(if (PixlCommands.utf8Len(v) <= maxBytes) v else PixlCommands.cutString(v, maxBytes)) },
            singleLine = singleLine,
            minLines = minLines,
            textStyle = MaterialTheme.typography.bodyLarge.copy(color = Gb.Ink),
            cursorBrush = SolidColor(Gb.Ink),
            modifier = Modifier.fillMaxWidth(),
            decorationBox = { inner ->
                Box(
                    Modifier.fillMaxWidth().pixelBox(fill = Gb.Paper, border = Gb.Ink, r = 4)
                        .padding(horizontal = pix * 6, vertical = pix * 5)
                ) {
                    if (value.isEmpty()) Text(placeholder, style = MaterialTheme.typography.bodyLarge, color = Gb.Light)
                    inner()
                }
            }
        )
        Gap(2)
        SegBar(used.toFloat() / maxBytes, segments = 20)
    }
}

/** пиксельный ползунок */
@Composable
fun PixSlider(value: Float, range: ClosedFloatingPointRange<Float>, onChange: (Float) -> Unit) {
    val pix = LocalPix.current
    Canvas(
        Modifier
            .fillMaxWidth()
            .height(pix * 14)
            .pointerInput(range) {
                detectTapGestures { o ->
                    onChange(range.start + (o.x / size.width).coerceIn(0f, 1f) * (range.endInclusive - range.start))
                }
            }
            .pointerInput(range) {
                detectDragGestures { ch, _ ->
                    onChange(range.start + (ch.position.x / size.width).coerceIn(0f, 1f) * (range.endInclusive - range.start))
                }
            }
    ) {
        val p = pix.px.toFloat()
        val cy = size.height / 2
        var x = 0f
        while (x < size.width) {
            drawRect(Gb.Ink, Offset(x, cy - p / 2), Size(p, p)); x += 2 * p
        }
        val t = (value - range.start) / (range.endInclusive - range.start)
        val tx = (t * (size.width - 8 * p)).coerceIn(0f, size.width - 8 * p)
        drawPath(stairPath(tx, 0f, tx + 8 * p, size.height, 4, p), Gb.Ink)
        drawRect(Gb.Paper, Offset(tx + 3 * p, 3 * p), Size(2 * p, size.height - 6 * p))
    }
}

/* ======================= окна ======================= */

/** «модалка» брелка: растр поверх экрана и рамка-капсула */
@Composable
fun PixModal(onDismiss: () -> Unit, content: @Composable ColumnScope.() -> Unit) {
    val pix = LocalPix.current
    Box(
        Modifier.fillMaxSize().dither(6).pointerInput(Unit) { detectTapGestures { onDismiss() } },
        contentAlignment = Alignment.Center
    ) {
        Column(
            Modifier
                .padding(pix * 10)
                .fillMaxWidth()
                .pixelBox(fill = Gb.Paper, border = Gb.Ink, r = 10, thick = 2)
                .pointerInput(Unit) { detectTapGestures { } }
                .padding(pix * 10),
            horizontalAlignment = Alignment.CenterHorizontally,
            content = content
        )
    }
}

/* ======================= статус-бар как на брелке ======================= */

@Composable
fun BrelokStatusBar(title: String = "Спектра", modifier: Modifier = Modifier) {
    val pix = LocalPix.current
    val ctx = LocalContext.current
    var level by remember { mutableIntStateOf(100) }
    LaunchedEffect(Unit) {
        while (true) {
            val i: Intent? = ctx.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
            val l = i?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
            val s = i?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
            if (l >= 0 && s > 0) level = l * 100 / s
            delay(60_000)
        }
    }
    Column(modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth().padding(horizontal = pix * 4, vertical = pix * 2), verticalAlignment = Alignment.CenterVertically) {
            Text(title, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.weight(1f))
            Text("$level%", style = MaterialTheme.typography.bodyMedium)
            HGap(3)
            Canvas(Modifier.size(width = pix * 17, height = pix * 8)) {
                val p = pix.px.toFloat()
                drawRect(Gb.Ink, Offset.Zero, Size(15 * p, p))
                drawRect(Gb.Ink, Offset(0f, 7 * p), Size(15 * p, p))
                drawRect(Gb.Ink, Offset.Zero, Size(p, 8 * p))
                drawRect(Gb.Ink, Offset(14 * p, 0f), Size(p, 8 * p))
                drawRect(Gb.Ink, Offset(15 * p, 2 * p), Size(2 * p, 4 * p))
                val n = ((level + 24) / 25).coerceIn(0, 4)
                for (k in 0 until n) drawRect(Gb.Ink, Offset((2 + k * 3) * p, 2 * p), Size(2 * p, 4 * p))
            }
        }
        Box(Modifier.fillMaxWidth().height(pix.dp).drawBehind { drawRect(Gb.Ink) })
    }
}
