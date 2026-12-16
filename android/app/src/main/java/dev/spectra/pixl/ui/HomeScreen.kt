package dev.spectra.pixl.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextAlign
import dev.spectra.pixl.BuildConfig
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.nfc.NfcController
import kotlinx.coroutines.delay

@Composable
fun HomeScreen(
    nfc: NfcController,
    dfu: DfuController,
    layout: AppLayout,
    onSend: (SendMode) -> Unit,
    onFlash: () -> Unit,
) {
    val pix = LocalPix.current
    // экран брелка «живёт»: заставка, потом листается рабочий стол
    var frame by remember { mutableIntStateOf(0) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(if (frame < 12) 60 else 1300)
            frame = if (frame >= 12 + Lcd.desktopItems.size * 2) 0 else frame + 1
        }
    }
    val screen = remember(frame) {
        if (frame <= 12) Lcd.splash(frame / 10f) else Lcd.desktop((frame - 13) % Lcd.desktopItems.size)
    }

    val side: @Composable () -> Unit = {
        Column(verticalArrangement = Arrangement.spacedBy(pix * 8)) {
            SeenPanel(nfc)
            Panel("Быстро") {
                Column(verticalArrangement = Arrangement.spacedBy(pix * 4)) {
                    CardRow(BrelokIcons.Text, "Текст на экран", "→") { onSend(SendMode.TEXT) }
                    CardRow(AppIcons.Image, "Картинка", "→") { onSend(SendMode.IMAGE) }
                    CardRow(BrelokIcons.Nfc, "NFC-карточка", "→") { onSend(SendMode.CARD) }
                    CardRow(BrelokIcons.Keyboard, "Фраза автопечати", "→") { onSend(SendMode.PHRASE) }
                    CardRow(AppIcons.Chip, "Прошить брелок", "→", onClick = onFlash)
                }
            }
            UpdatesPanel(dfu, onFlash)
        }
    }

    when (layout) {
        AppLayout.EXPANDED -> Row(Modifier.fillMaxSize().padding(horizontal = pix * 8)) {
            Column(
                Modifier.weight(0.45f).fillMaxHeight().padding(end = pix * 10),
                verticalArrangement = Arrangement.Center,
                horizontalAlignment = Alignment.CenterHorizontally
            ) {
                Logo()
                Gap(10)
                DeviceArt(screen, Modifier.fillMaxWidth())
            }
            Column(Modifier.weight(0.55f).fillMaxHeight().verticalScroll(rememberScrollState()).padding(vertical = pix * 8)) {
                side()
            }
        }

        AppLayout.TABLETOP -> Column(Modifier.fillMaxSize()) {
            Row(
                Modifier.weight(1f).fillMaxWidth().padding(horizontal = pix * 8, vertical = pix * 4),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.Center
            ) {
                DeviceArt(screen, Modifier.fillMaxHeight())
                HGap(12)
                Box(Modifier.widthIn(max = pix * 140)) { Logo() }
            }
            Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = pix * 8, vertical = pix * 4)) {
                side()
            }
        }

        AppLayout.COMPACT -> Column(
            Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = pix * 6)
        ) {
            Gap(6)
            Logo()
            Gap(8)
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                DeviceArt(screen, Modifier.fillMaxWidth(0.8f))
            }
            Gap(10)
            side()
            Gap(12)
        }
    }
}

/** как заставка брелка: залитая капсула, «Спектра» вдвое крупнее, подпись снизу */
@Composable
private fun Logo() {
    Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.fillMaxWidth()) {
        TitleBar("Спектра", big = true)
        Gap(3)
        Text("CUSTOM FIRMWARE", style = MaterialTheme.typography.bodyMedium, color = Gb.Dark, textAlign = TextAlign.Center)
    }
}

@Composable
private fun SeenPanel(nfc: NfcController) {
    val seen by nfc.seen.collectAsState()
    Panel("Брелок") {
        Row(verticalAlignment = Alignment.CenterVertically) {
            PixIcon(BrelokIcons.Nfc, scale = 2)
            HGap(8)
            Column(Modifier.weight(1f)) {
                Text(seen?.summary ?: "Поднеси брелок к телефону", style = MaterialTheme.typography.titleMedium)
                Hint(
                    when {
                        seen == null -> "Покажу, какая NFC-карточка на нём сейчас"
                        seen?.linkMode == true -> "Можно отправлять: вкладка «Связь»"
                        else -> "Чтобы отправить что-то, открой на брелке «Приложение»"
                    }
                )
            }
        }
    }
}

@Composable
private fun UpdatesPanel(dfu: DfuController, onFlash: () -> Unit) {
    val pix = LocalPix.current
    val ctx = LocalContext.current
    val rel by dfu.release.collectAsState()
    val err by dfu.releaseError.collectAsState()
    LaunchedEffect(Unit) { dfu.refreshRelease() }
    val appNew = rel?.appVersion?.let { it > BuildConfig.VERSION_CODE } == true
    Panel("Обновления") {
        Text(
            when {
                rel != null -> buildString {
                    append("Прошивка ")
                    append(rel?.fwVersion?.let { "v$it" } ?: "ещё не вышла")
                    rel?.fwDate?.let { append(" · $it") }
                }
                err -> "Нет связи с GitHub"
                else -> "Проверяю..."
            },
            style = MaterialTheme.typography.bodyLarge
        )
        Text(
            "Приложение v${BuildConfig.VERSION_CODE}" + if (appNew) ": есть v${rel?.appVersion}!" else "",
            style = MaterialTheme.typography.bodyLarge, color = if (appNew) Gb.Ink else Gb.Dark
        )
        Gap(6)
        Row(horizontalArrangement = Arrangement.spacedBy(pix * 4)) {
            PixelButton("Прошить брелок", AppIcons.Chip, filled = !appNew, onClick = onFlash)
            if (appNew) PixelButton("Обновить", AppIcons.Download, filled = true) {
                ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(DfuController.APK_URL)))
            }
        }
    }
}
