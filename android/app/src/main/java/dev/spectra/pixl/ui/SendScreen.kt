package dev.spectra.pixl.ui

import android.content.Intent
import android.graphics.Bitmap
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.style.TextAlign
import dev.spectra.pixl.data.Glyphs
import dev.spectra.pixl.data.PixlCommands
import dev.spectra.pixl.nfc.NfcController
import kotlinx.coroutines.delay

@Composable
fun SendScreen(model: SendModel, nfc: NfcController, layout: AppLayout) {
    val pix = LocalPix.current
    val preview = remember(model.mode, model.text, model.bitsRev, model.clearCards) { model.preview() }
    val nfcOn by nfc.enabled.collectAsState()
    val nfcHere by nfc.available.collectAsState()
    var error by remember { mutableStateOf<String?>(null) }
    val send: () -> Unit = {
        val (cmd, what) = model.build()
        if (cmd == null) error = what else {
            error = null
            nfc.arm(cmd, what)
        }
    }

    val controls: @Composable () -> Unit = {
        Column {
            if (!nfcHere) Banner("На этом телефоне нет NFC: отправлять на брелок не выйдет.")
            else if (!nfcOn) NfcOffBanner()
            PillSelector(
                SendMode.entries, model.mode, { it.label },
                {
                    when (it) {
                        SendMode.TEXT -> BrelokIcons.Text
                        SendMode.IMAGE -> AppIcons.Image
                        SendMode.CARD -> BrelokIcons.Nfc
                        SendMode.PHRASE -> BrelokIcons.Keyboard
                        SendMode.CLEAR -> AppIcons.Trash
                    }
                }
            ) { model.mode = it; error = null }
            Gap(10)
            when (model.mode) {
                SendMode.TEXT -> TextEditor(model)
                SendMode.IMAGE -> ImageEditor(model)
                SendMode.CARD -> CardEditor(model)
                SendMode.PHRASE -> PhraseEditor(model)
                SendMode.CLEAR -> ClearEditor(model)
            }
            error?.let {
                Gap(6)
                Banner(it)
            }
            Gap(40)
        }
    }

    val sendButton: @Composable () -> Unit = {
        PixelButton(
            "Отправить на брелок", BrelokIcons.Phone,
            modifier = Modifier.fillMaxWidth().widthIn(max = pix * 260),
            filled = true, enabled = nfcHere && nfcOn, onClick = send
        )
    }

    Box(Modifier.fillMaxSize()) {
        when (layout) {
            AppLayout.EXPANDED -> Row(Modifier.fillMaxSize().padding(horizontal = pix * 8)) {
                Column(
                    Modifier.weight(0.45f).fillMaxHeight().padding(top = pix * 8, end = pix * 10),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.Center
                ) {
                    DeviceArt(preview, Modifier.fillMaxWidth())
                    Gap(10)
                    HowToSend()
                }
                Box(Modifier.weight(0.55f).fillMaxHeight()) {
                    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(top = pix * 8)) {
                        TitleBar("Связь с брелком")
                        Gap(8)
                        controls()
                    }
                    StickyBottom { sendButton() }
                }
            }

            AppLayout.TABLETOP -> Column(Modifier.fillMaxSize()) {
                Row(
                    Modifier.weight(1f).fillMaxWidth().padding(horizontal = pix * 8, vertical = pix * 4),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.Center
                ) {
                    DeviceArt(preview, Modifier.fillMaxHeight())
                    HGap(10)
                    Column(Modifier.widthIn(max = pix * 140)) { HowToSend() }
                }
                Box(Modifier.weight(1f).fillMaxWidth()) {
                    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = pix * 8, vertical = pix * 4)) {
                        controls()
                    }
                    StickyBottom { sendButton() }
                }
            }

            AppLayout.COMPACT -> {
                Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = pix * 6)) {
                    Gap(6)
                    TitleBar("Связь с брелком")
                    Gap(8)
                    Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                        DeviceArt(preview, Modifier.fillMaxWidth(0.78f))
                    }
                    Gap(10)
                    controls()
                }
                StickyBottom { sendButton() }
            }
        }
        SendSheet(nfc, onRetry = send)
    }
}

@Composable
private fun HowToSend() {
    Panel("Как отправить") {
        Hint("1. На брелке открой «Приложение».", color = Gb.Ink)
        Hint("2. Собери текст, картинку или карточку.", color = Gb.Ink)
        Hint("3. Жми «Отправить» и приложи телефон.", color = Gb.Ink)
    }
}

/** кнопка, прилипшая к низу экрана; переход к контенту — растром, как на брелке */
@Composable
fun StickyBottom(content: @Composable () -> Unit) {
    val pix = LocalPix.current
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.BottomCenter) {
        Column(Modifier.fillMaxWidth()) {
            Box(Modifier.fillMaxWidth().height(pix * 4).dither(8, Gb.Paper))
            Box(
                Modifier.fillMaxWidth().drawBehind { drawRect(Gb.Paper) }
                    .padding(start = pix * 6, end = pix * 6, top = pix * 2, bottom = pix * 6),
                contentAlignment = Alignment.Center
            ) { content() }
        }
    }
}

@Composable
fun Banner(text: String, action: String? = null, onAction: () -> Unit = {}) {
    val pix = LocalPix.current
    Row(
        Modifier
            .fillMaxWidth()
            .padding(bottom = pix * 6)
            .pixelBox(fill = Gb.Light, border = Gb.Ink, r = 6)
            .padding(pix * 6),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text("!", style = MaterialTheme.typography.titleLarge)
        HGap(6)
        Text(text, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        if (action != null) {
            HGap(4)
            PixelButton(action, filled = true, onClick = onAction)
        }
    }
}

@Composable
private fun NfcOffBanner() {
    val ctx = LocalContext.current
    Banner("NFC выключен", "Включить") {
        ctx.startActivity(Intent(Settings.ACTION_NFC_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}

/* ------------------------------ редакторы ------------------------------ */

@Composable
private fun TextEditor(model: SendModel) {
    val pix = LocalPix.current
    Column {
        PixField(
            model.text, { model.text = it }, "Текст на экран", PixlCommands.TEXT_MAX,
            placeholder = "Скоро буду", singleLine = false, minLines = 3
        )
        Gap(6)
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(pix * 4)) {
            listOf("Скоро буду", "Привет!", "Я в Роблоксе", "Не беспокоить", "Люблю тебя", "Го катку?").forEach {
                PixelButton(it) { model.text = it }
            }
        }
        if (Glyphs.hasProblems(model.text)) {
            Gap(6)
            Hint("Брелок не рисует часть символов (заглавные Ж, Ш, Ю… и эмодзи). Заменю их на похожие, смотри превью.")
        }
    }
}

@Composable
private fun ImageEditor(model: SendModel) {
    val ctx = LocalContext.current
    val pix = LocalPix.current
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        if (uri != null) runCatching { model.loadPhoto(ctx, uri) }
    }
    Column {
        DrawPad(model)
        Gap(6)
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(pix * 4)) {
            PixelButton("Кисть", BrelokIcons.Brush, filled = !model.eraser) { model.eraser = false }
            PixelButton("Ластик", AppIcons.Trash, filled = model.eraser) { model.eraser = true }
            PixelButton("Толщина ${model.brush}") { model.brush = model.brush % 3 + 1 }
            PixelButton("Фото", AppIcons.Image) {
                picker.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly))
            }
            PixelButton("Инверсия") { model.invert() }
            PixelButton("Стереть") { model.clearImage() }
        }
        if (model.hasPhoto) {
            Gap(6)
            Text("Яркость фото", style = MaterialTheme.typography.labelLarge)
            PixSlider(model.threshold, 40f..220f) { model.threshold = it; model.dither() }
        }
        Gap(4)
        Hint("Холст 80×40 точек, как на экране брелка. Рисуй пальцем.")
    }
}

@Composable
private fun DrawPad(model: SendModel) {
    val pix = LocalPix.current
    val ink = Gb.Ink.toArgb()
    val paper = Gb.Paper.toArgb()
    val bmp = remember(model.bitsRev) {
        val b = Bitmap.createBitmap(PixlCommands.IMG_W, PixlCommands.IMG_H, Bitmap.Config.ARGB_8888)
        for (i in model.bits.indices) b.setPixel(i % PixlCommands.IMG_W, i / PixlCommands.IMG_W, if (model.bits[i]) ink else paper)
        b
    }
    var last by remember { mutableStateOf<Pair<Int, Int>?>(null) }
    Box(
        Modifier
            .fillMaxWidth()
            .pixelBox(fill = null, border = Gb.Ink, r = 0, thick = 2)
            .padding(pix * 2)
            .aspectRatio(2f)
            .pointerInput(Unit) {
                detectTapGestures { o ->
                    val x = (o.x / size.width * PixlCommands.IMG_W).toInt()
                    val y = (o.y / size.height * PixlCommands.IMG_H).toInt()
                    model.line(x, y, x, y)
                }
            }
            .pointerInput(Unit) {
                fun cell(o: Offset) = Pair((o.x / size.width * PixlCommands.IMG_W).toInt(), (o.y / size.height * PixlCommands.IMG_H).toInt())
                detectDragGestures(
                    onDragStart = { o -> val c = cell(o); last = c; model.line(c.first, c.second, c.first, c.second) },
                    onDragEnd = { last = null },
                    onDragCancel = { last = null },
                ) { change, _ ->
                    val c = cell(change.position)
                    val l = last ?: c
                    model.line(l.first, l.second, c.first, c.second)
                    last = c
                }
            }
    ) {
        Image(bmp.asImageBitmap(), "Холст", Modifier.fillMaxSize(), contentScale = ContentScale.FillBounds, filterQuality = FilterQuality.None)
    }
}

@Composable
private fun CardEditor(model: SendModel) {
    val t = model.cardType
    Column {
        PillSelector(
            PixlCommands.CardType.entries, t, { it.label },
            {
                when (it) {
                    PixlCommands.CardType.URL -> BrelokIcons.Link
                    PixlCommands.CardType.WIFI -> BrelokIcons.Wifi
                    PixlCommands.CardType.CONTACT -> BrelokIcons.Contact
                    PixlCommands.CardType.APP -> AppIcons.Apps
                    PixlCommands.CardType.GEO -> AppIcons.Pin
                    PixlCommands.CardType.MESSAGE -> AppIcons.Chat
                }
            }
        ) { model.cardType = it }
        Gap(6)
        Hint(
            when (t) {
                PixlCommands.CardType.URL -> "Телефон друга откроет ссылку."
                PixlCommands.CardType.WIFI -> "Телефон друга предложит подключиться к сети."
                PixlCommands.CardType.CONTACT -> "Телефон друга предложит сохранить контакт."
                PixlCommands.CardType.APP -> "Откроет приложение (или его страницу в Google Play)."
                PixlCommands.CardType.GEO -> "Откроет точку на карте. Формат: широта,долгота."
                PixlCommands.CardType.MESSAGE -> "Откроется страничка с твоим сообщением."
            }
        )
        Gap(6)
        PixField(model.cardTitle, { model.cardTitle = it }, "Подпись в меню брелка", PixlCommands.CARD_TITLE_MAX, placeholder = "Мой сайт")
        Gap(6)
        PixField(
            model.cardA, { model.cardA = it }, t.aLabel,
            if (t == PixlCommands.CardType.MESSAGE) PixlCommands.CARD_B_MAX else PixlCommands.CARD_A_MAX,
            placeholder = t.aHint
        )
        if (t.bLabel != null) {
            Gap(6)
            PixField(model.cardB, { model.cardB = it }, t.bLabel, PixlCommands.CARD_B_MAX, placeholder = t.bHint)
        }
        Gap(4)
        Hint("Своих карточек влезает 6, седьмая заменит последнюю. Они появятся в NFC-магии.")
    }
}

@Composable
private fun PhraseEditor(model: SendModel) {
    Column {
        PixField(model.phraseTitle, { model.phraseTitle = it }, "Название в меню", PixlCommands.PHRASE_TITLE_MAX, placeholder = "Норм")
        Gap(6)
        PixField(
            model.phraseText, { model.phraseText = it }, "Что напечатать", PixlCommands.PHRASE_TEXT_MAX,
            placeholder = "Всё норм, скоро буду", singleLine = false, minLines = 2
        )
        Gap(4)
        Hint("Фраза появится в Пульт → Автопечать. Брелок напечатает её как клавиатура. Влезает до 8 фраз.")
    }
}

@Composable
private fun ClearEditor(model: SendModel) {
    val pix = LocalPix.current
    Column(verticalArrangement = Arrangement.spacedBy(pix * 4)) {
        CardRow(BrelokIcons.Nfc, "Мои NFC-карточки", "все", selected = model.clearCards) { model.clearCards = true }
        CardRow(BrelokIcons.Keyboard, "Мои фразы", "все", selected = !model.clearCards) { model.clearCards = false }
        Hint("Удалится только присланное из приложения. Встроенное останется.")
    }
}

/* ------------------------------ окно «приложи телефон» ------------------------------ */

@Composable
private fun SendSheet(nfc: NfcController, onRetry: () -> Unit) {
    val state by nfc.send.collectAsState()
    if (state is NfcController.SendState.Idle) return
    val haptic = LocalHapticFeedback.current
    val pix = LocalPix.current

    LaunchedEffect(state) {
        when (state) {
            is NfcController.SendState.Done -> {
                haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                delay(1700)
                nfc.cancel()
            }
            is NfcController.SendState.Failed -> haptic.performHapticFeedback(HapticFeedbackType.LongPress)
            else -> {}
        }
    }

    PixModal(onDismiss = { nfc.cancel() }) {
        Box(Modifier.size(pix * 64), contentAlignment = Alignment.Center) {
            when (state) {
                is NfcController.SendState.Done -> PixIcon(AppIcons.Check, scale = 3)
                is NfcController.SendState.Failed -> Text("!", style = MaterialTheme.typography.displaySmall)
                else -> NfcWaves(state is NfcController.SendState.Writing)
            }
        }
        Gap(4)
        val (title, sub) = when (val s = state) {
            is NfcController.SendState.Waiting -> "Приложи телефон" to "Задней стороной к брелку. На брелке открыто «Приложение»."
            is NfcController.SendState.Writing -> "Передаю..." to "Не убирай телефон"
            is NfcController.SendState.Done -> "Готово!" to "Брелок принял ${s.what}"
            is NfcController.SendState.Failed -> "Не вышло" to s.reason
            else -> "" to ""
        }
        TitleBar(title)
        Gap(6)
        Text(sub, style = MaterialTheme.typography.bodyLarge, textAlign = TextAlign.Center)
        Gap(10)
        when (state) {
            is NfcController.SendState.Failed -> Row(horizontalArrangement = Arrangement.spacedBy(pix * 6)) {
                PixelButton("Закрыть") { nfc.cancel() }
                PixelButton("Ещё раз", filled = true, onClick = onRetry)
            }
            is NfcController.SendState.Done -> {}
            else -> PixelButton("Отмена") { nfc.cancel() }
        }
    }
}

/** волны NFC: квадрат-брелок и расходящиеся «лесенкой» кольца */
@Composable
private fun NfcWaves(fast: Boolean) {
    val pix = LocalPix.current
    val tr = rememberInfiniteTransition(label = "nfc")
    val t by tr.animateFloat(0f, 3.99f, infiniteRepeatable(tween(if (fast) 600 else 1500, easing = LinearEasing), RepeatMode.Restart), label = "t")
    Canvas(Modifier.fillMaxSize()) {
        val p = pix.px.toFloat()
        val cx = (size.width / 2 / p).toInt() * p
        val cy = (size.height / 2 / p).toInt() * p
        val step = t.toInt()
        for (k in 0..2) {
            if (k >= step) continue
            val rr = 8 + k * 7
            val r = rr * p
            val outer = stairPath(cx - r, cy - r, cx + r, cy + r, rr, p)
            val inner = stairPath(cx - r + p, cy - r + p, cx + r - p, cy + r - p, rr - 1, p)
            val ring = Path()
            ring.op(outer, inner, PathOperation.Difference)
            drawPath(ring, Gb.Ink)
        }
        drawRect(Gb.Ink, Offset(cx - 4 * p, cy - 4 * p), Size(8 * p, 8 * p))
    }
}
