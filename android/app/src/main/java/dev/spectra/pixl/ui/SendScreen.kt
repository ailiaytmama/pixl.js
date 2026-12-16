package dev.spectra.pixl.ui

import android.content.Intent
import android.graphics.Bitmap
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Chat
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.rounded.Apps
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Contrast
import androidx.compose.material.icons.rounded.CreditCard
import androidx.compose.material.icons.rounded.DeleteSweep
import androidx.compose.material.icons.rounded.ErrorOutline
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.Keyboard
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.Nfc
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.PhotoLibrary
import androidx.compose.material.icons.rounded.Place
import androidx.compose.material.icons.rounded.TextFields
import androidx.compose.material.icons.rounded.Wifi
import androidx.compose.material.icons.rounded.AutoFixOff
import androidx.compose.material.icons.rounded.LineWeight
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import dev.spectra.pixl.data.Glyphs
import dev.spectra.pixl.data.PixlCommands
import dev.spectra.pixl.nfc.NfcController
import kotlinx.coroutines.delay

@Composable
fun SendScreen(model: SendModel, nfc: NfcController, layout: AppLayout) {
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
            if (!nfcHere) {
                Banner("На этом телефоне нет NFC — отправлять на брелок не выйдет.")
            } else if (!nfcOn) {
                NfcOffBanner()
            }
            PillSelector(
                SendMode.entries, model.mode, { it.label },
                {
                    when (it) {
                        SendMode.TEXT -> Icons.Rounded.TextFields
                        SendMode.IMAGE -> Icons.Rounded.Image
                        SendMode.CARD -> Icons.Rounded.CreditCard
                        SendMode.PHRASE -> Icons.Rounded.Keyboard
                        SendMode.CLEAR -> Icons.Rounded.DeleteSweep
                    }
                }
            ) { model.mode = it; error = null }
            Gap(16)
            AnimatedContent(model.mode, transitionSpec = { fadeIn(tween(180)) togetherWith fadeOut(tween(120)) }, label = "mode") { m ->
                when (m) {
                    SendMode.TEXT -> TextEditor(model)
                    SendMode.IMAGE -> ImageEditor(model)
                    SendMode.CARD -> CardEditor(model)
                    SendMode.PHRASE -> PhraseEditor(model)
                    SendMode.CLEAR -> ClearEditor(model)
                }
            }
            error?.let {
                Gap(10)
                Hint(it, color = Neon.Pink)
            }
            Gap(110)
        }
    }

    val sendButton: @Composable (Modifier) -> Unit = { mod ->
        GlowButton(
            "Отправить на брелок", Icons.AutoMirrored.Rounded.Send,
            modifier = mod.fillMaxWidth().widthIn(max = 520.dp),
            enabled = nfcHere && nfcOn, onClick = send
        )
    }

    when (layout) {
        AppLayout.EXPANDED -> Row(Modifier.fillMaxSize().padding(horizontal = 24.dp)) {
            Column(
                Modifier.weight(0.42f).fillMaxHeight().padding(top = 12.dp, end = 24.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.Center
            ) {
                DeviceArt(preview, Modifier.widthIn(max = 380.dp).fillMaxWidth(0.9f))
                Gap(20)
                HowToSend()
            }
            Box(Modifier.weight(0.58f).fillMaxHeight()) {
                Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(top = 16.dp)) {
                    ScreenHeader("Связь", "Отправь что-нибудь на брелок")
                    controls()
                }
                StickyBottom { sendButton(Modifier) }
            }
        }

        AppLayout.TABLETOP -> Column(Modifier.fillMaxSize()) {
            Row(
                Modifier.weight(1f).fillMaxWidth().padding(horizontal = 24.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.Center
            ) {
                DeviceArt(preview, Modifier.fillMaxHeight())
                Spacer(Modifier.size(24.dp))
                Column(Modifier.widthIn(max = 320.dp)) { HowToSend() }
            }
            Box(Modifier.weight(1f).fillMaxWidth()) {
                Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 20.dp, vertical = 12.dp)) {
                    controls()
                }
                StickyBottom { sendButton(Modifier) }
            }
        }

        AppLayout.COMPACT -> Box(Modifier.fillMaxSize()) {
            Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 18.dp)) {
                Gap(12)
                ScreenHeader("Связь", "Отправь что-нибудь на брелок")
                Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                    DeviceArt(preview, Modifier.fillMaxWidth(0.62f))
                }
                Gap(18)
                controls()
            }
            StickyBottom { sendButton(Modifier) }
        }
    }

    SendSheet(nfc, onRetry = send)
}

@Composable
private fun HowToSend() {
    NeonCard {
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconBadge(Icons.Rounded.Nfc, Neon.Cyan, 40)
            Spacer(Modifier.size(12.dp))
            Text("Как отправить", style = MaterialTheme.typography.titleMedium)
        }
        Gap(10)
        Hint("1. На брелке открой «Связь с сайтом».")
        Hint("2. Собери тут текст, картинку или карточку.")
        Hint("3. Нажми «Отправить» и приложи телефон к брелку.")
    }
}

@Composable
fun StickyBottom(content: @Composable () -> Unit) {
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.BottomCenter) {
        Box(
            Modifier
                .fillMaxWidth()
                .background(Brush.verticalGradient(listOf(Color.Transparent, Neon.Bg.copy(alpha = 0.92f), Neon.Bg)))
                .padding(start = 18.dp, end = 18.dp, top = 28.dp, bottom = 14.dp),
            contentAlignment = Alignment.Center
        ) { content() }
    }
}

@Composable
fun ScreenHeader(title: String, sub: String) {
    Column(Modifier.padding(bottom = 16.dp)) {
        Text(title, style = MaterialTheme.typography.displaySmall)
        Text(sub, style = MaterialTheme.typography.bodyLarge, color = Neon.Dim)
    }
}

@Composable
fun Banner(text: String, action: String? = null, onAction: () -> Unit = {}) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(bottom = 14.dp)
            .clip(RoundedCornerShape(18.dp))
            .background(Neon.Pink.copy(alpha = 0.12f))
            .border(1.dp, Neon.Pink.copy(alpha = 0.6f), RoundedCornerShape(18.dp))
            .padding(14.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Icon(Icons.Rounded.ErrorOutline, null, tint = Neon.Pink)
        Spacer(Modifier.size(10.dp))
        Text(text, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        if (action != null) {
            Spacer(Modifier.size(8.dp))
            GhostButton(action, active = true, onClick = onAction)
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
    Column {
        BudgetField(
            model.text, { model.text = it }, "Текст на экран брелка", PixlCommands.TEXT_MAX,
            placeholder = "Скоро буду", singleLine = false, minLines = 3
        )
        Gap(12)
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf("Скоро буду", "Привет!", "Я в Роблоксе", "Не беспокоить", "Люблю тебя", "Го катку?").forEach {
                GhostButton(it) { model.text = it }
            }
        }
        if (Glyphs.hasProblems(model.text)) {
            Gap(12)
            Hint("Брелок не рисует часть символов (заглавные Ж, Ш, Ю… и эмодзи). Заменю их на похожие — смотри превью.", color = Neon.Lime)
        }
    }
}

@Composable
private fun ImageEditor(model: SendModel) {
    val ctx = LocalContext.current
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        if (uri != null) runCatching { model.loadPhoto(ctx, uri) }
    }
    Column {
        DrawPad(model)
        Gap(12)
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            GhostButton("Кисть", Icons.Rounded.Brush, active = !model.eraser) { model.eraser = false }
            GhostButton("Ластик", Icons.Rounded.AutoFixOff, active = model.eraser) { model.eraser = true }
            GhostButton("Толщина ${model.brush}", Icons.Rounded.LineWeight) { model.brush = model.brush % 3 + 1 }
            GhostButton("Фото", Icons.Rounded.PhotoLibrary) {
                picker.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly))
            }
            GhostButton("Инверсия", Icons.Rounded.Contrast) { model.invert() }
            GhostButton("Стереть", Icons.Rounded.DeleteSweep) { model.clearImage() }
        }
        if (model.hasPhoto) {
            Gap(10)
            Text("Яркость фото", style = MaterialTheme.typography.labelMedium, color = Neon.Dim)
            Slider(
                value = model.threshold,
                onValueChange = { model.threshold = it; model.dither() },
                valueRange = 40f..220f,
                colors = SliderDefaults.colors(thumbColor = Neon.Cyan, activeTrackColor = Neon.Cyan, inactiveTrackColor = Neon.Line)
            )
        }
        Gap(6)
        Hint("Холст 80×40 точек, как на экране брелка. Рисуй пальцем.")
    }
}

@Composable
private fun DrawPad(model: SendModel) {
    val ink = Neon.LcdInk.toArgb()
    val paper = Neon.Lcd.toArgb()
    val bmp = remember(model.bitsRev) {
        val b = Bitmap.createBitmap(PixlCommands.IMG_W, PixlCommands.IMG_H, Bitmap.Config.ARGB_8888)
        for (i in model.bits.indices) b.setPixel(i % PixlCommands.IMG_W, i / PixlCommands.IMG_W, if (model.bits[i]) ink else paper)
        b
    }
    var last by remember { mutableStateOf<Pair<Int, Int>?>(null) }
    Box(
        Modifier
            .fillMaxWidth()
            .aspectRatio(2f)
            .clip(RoundedCornerShape(16.dp))
            .border(2.dp, Neon.accent, RoundedCornerShape(16.dp))
            .pointerInput(Unit) {
                fun cell(o: Offset) = Pair(
                    (o.x / size.width * PixlCommands.IMG_W).toInt(),
                    (o.y / size.height * PixlCommands.IMG_H).toInt()
                )
                detectTapGestures { o -> val c = cell(o); model.line(c.first, c.second, c.first, c.second) }
            }
            .pointerInput(Unit) {
                fun cell(o: Offset) = Pair(
                    (o.x / size.width * PixlCommands.IMG_W).toInt(),
                    (o.y / size.height * PixlCommands.IMG_H).toInt()
                )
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
        Image(
            bmp.asImageBitmap(), "Холст", Modifier.fillMaxSize(),
            contentScale = ContentScale.FillBounds, filterQuality = FilterQuality.None
        )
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
                    PixlCommands.CardType.URL -> Icons.Rounded.Link
                    PixlCommands.CardType.WIFI -> Icons.Rounded.Wifi
                    PixlCommands.CardType.CONTACT -> Icons.Rounded.Person
                    PixlCommands.CardType.APP -> Icons.Rounded.Apps
                    PixlCommands.CardType.GEO -> Icons.Rounded.Place
                    PixlCommands.CardType.MESSAGE -> Icons.AutoMirrored.Rounded.Chat
                }
            }
        ) { model.cardType = it }
        Gap(14)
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
        Gap(12)
        BudgetField(model.cardTitle, { model.cardTitle = it }, "Подпись в меню брелка", PixlCommands.CARD_TITLE_MAX, placeholder = "Мой сайт")
        Gap(10)
        BudgetField(
            model.cardA, { model.cardA = it }, t.aLabel,
            if (t == PixlCommands.CardType.MESSAGE) PixlCommands.CARD_B_MAX else PixlCommands.CARD_A_MAX,
            placeholder = t.aHint
        )
        if (t.bLabel != null) {
            Gap(10)
            BudgetField(model.cardB, { model.cardB = it }, t.bLabel, PixlCommands.CARD_B_MAX, placeholder = t.bHint)
        }
        Gap(8)
        Hint("Своих карточек влезает 6. Седьмая заменит последнюю. Они появятся в NFC-магии.")
    }
}

@Composable
private fun PhraseEditor(model: SendModel) {
    Column {
        BudgetField(model.phraseTitle, { model.phraseTitle = it }, "Название в меню", PixlCommands.PHRASE_TITLE_MAX, placeholder = "Норм")
        Gap(10)
        BudgetField(
            model.phraseText, { model.phraseText = it }, "Что напечатать", PixlCommands.PHRASE_TEXT_MAX,
            placeholder = "Всё норм, скоро буду", singleLine = false, minLines = 2
        )
        Gap(8)
        Hint("Фраза появится в Пульт → Автопечать. Брелок напечатает её как клавиатура. Влезает до 8 фраз.")
    }
}

@Composable
private fun ClearEditor(model: SendModel) {
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        ChoiceCard("Мои NFC-карточки", "Удалить все карточки, присланные из приложения", Icons.Rounded.CreditCard, model.clearCards) { model.clearCards = true }
        ChoiceCard("Мои фразы", "Удалить все фразы автопечати, присланные из приложения", Icons.Rounded.Keyboard, !model.clearCards) { model.clearCards = false }
        Hint("Встроенные карточки и фразы останутся.")
    }
}

@Composable
private fun ChoiceCard(title: String, sub: String, icon: androidx.compose.ui.graphics.vector.ImageVector, active: Boolean, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(20.dp))
            .background(if (active) Neon.Cyan.copy(alpha = 0.1f) else Neon.CardHi)
            .border(1.dp, if (active) Neon.Cyan else Neon.Line, RoundedCornerShape(20.dp))
            .clickable(onClick = onClick)
            .padding(14.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        IconBadge(icon, if (active) Neon.Cyan else Neon.Dim, 40)
        Spacer(Modifier.size(12.dp))
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleMedium)
            Text(sub, style = MaterialTheme.typography.bodyMedium, color = Neon.Dim)
        }
    }
}

/* ------------------------------ шторка «приложи телефон» ------------------------------ */

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun SendSheet(nfc: NfcController, onRetry: () -> Unit) {
    val state by nfc.send.collectAsState()
    if (state is NfcController.SendState.Idle) return
    val haptic = LocalHapticFeedback.current
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)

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

    ModalBottomSheet(
        onDismissRequest = { nfc.cancel() },
        sheetState = sheet,
        containerColor = Neon.Bg2,
        contentColor = Neon.Text,
    ) {
        Column(
            Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 24.dp).padding(bottom = 24.dp),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Box(Modifier.size(180.dp), contentAlignment = Alignment.Center) {
                when (val s = state) {
                    is NfcController.SendState.Done ->
                        Icon(Icons.Rounded.CheckCircle, null, tint = Neon.Lime, modifier = Modifier.size(110.dp))
                    is NfcController.SendState.Failed ->
                        Icon(Icons.Rounded.ErrorOutline, null, tint = Neon.Pink, modifier = Modifier.size(110.dp))
                    else -> NfcPulse(s is NfcController.SendState.Writing)
                }
            }
            val (title, sub) = when (val s = state) {
                is NfcController.SendState.Waiting -> "Приложи телефон к брелку" to "Задней стороной, ближе к верхней части. На брелке должна быть открыта «Связь с сайтом»."
                is NfcController.SendState.Writing -> "Передаю…" to "Не убирай телефон"
                is NfcController.SendState.Done -> "Готово!" to "Брелок принял ${s.what}"
                is NfcController.SendState.Failed -> "Не получилось" to s.reason
                else -> "" to ""
            }
            Text(title, style = MaterialTheme.typography.headlineSmall, textAlign = TextAlign.Center)
            Gap(8)
            Text(sub, style = MaterialTheme.typography.bodyLarge, color = Neon.Dim, textAlign = TextAlign.Center)
            Gap(22)
            when (state) {
                is NfcController.SendState.Failed -> Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    GhostButton("Закрыть") { nfc.cancel() }
                    GlowButton("Ещё раз", onClick = onRetry)
                }
                is NfcController.SendState.Done -> {}
                else -> GhostButton("Отмена") { nfc.cancel() }
            }
        }
    }
}

@Composable
private fun NfcPulse(fast: Boolean) {
    val tr = rememberInfiniteTransition(label = "pulse")
    val p by tr.animateFloat(
        0f, 1f,
        infiniteRepeatable(tween(if (fast) 700 else 1600, easing = LinearEasing), RepeatMode.Restart),
        label = "p"
    )
    Canvas(Modifier.fillMaxSize()) {
        val c = center
        for (k in 0..2) {
            val t = (p + k / 3f) % 1f
            drawCircle(
                brush = Brush.linearGradient(listOf(Neon.Cyan, Neon.Pink)),
                radius = size.minDimension * (0.18f + 0.32f * t),
                center = c,
                alpha = (1f - t) * 0.8f,
                style = Stroke(width = 6f)
            )
        }
        drawCircle(Neon.CardHi, radius = size.minDimension * 0.17f, center = c)
    }
    Icon(Icons.Rounded.Nfc, null, tint = Neon.Cyan, modifier = Modifier.size(54.dp))
}

