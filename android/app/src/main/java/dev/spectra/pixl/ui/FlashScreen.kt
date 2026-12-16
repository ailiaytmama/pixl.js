package dev.spectra.pixl.ui

import android.Manifest
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.content.pm.PackageManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.style.TextAlign
import androidx.core.content.ContextCompat
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.dfu.DfuController.Phase

@Composable
fun FlashScreen(dfu: DfuController, layout: AppLayout) {
    val pix = LocalPix.current
    val ctx = LocalContext.current
    val phase by dfu.phase.collectAsState()
    val fw by dfu.firmware.collectAsState()
    val devices by dfu.devices.collectAsState()
    val scanning by dfu.scanning.collectAsState()
    val rel by dfu.release.collectAsState()
    var btOn by remember { mutableStateOf(dfu.bluetoothOn()) }
    var confirm by remember { mutableStateOf<DfuController.Device?>(null) }

    val busy = phase is Phase.Working || phase is Phase.Uploading
    val showProgress = busy || phase is Phase.Done || phase is Phase.Failed

    // экран не гаснет, пока идёт прошивка
    val view = LocalView.current
    DisposableEffect(busy) {
        view.keepScreenOn = busy
        onDispose { view.keepScreenOn = false }
    }
    DisposableEffect(Unit) { onDispose { dfu.stopScan() } }
    LaunchedEffect(Unit) { if (rel == null) dfu.refreshRelease() }

    val perms = arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT, Manifest.permission.POST_NOTIFICATIONS)
    fun granted() = listOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT).all {
        ContextCompat.checkSelfPermission(ctx, it) == PackageManager.PERMISSION_GRANTED
    }
    var denied by remember { mutableStateOf(false) }
    val enableBt = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        btOn = dfu.bluetoothOn()
        if (btOn) dfu.startScan()
    }
    val askPerms = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        denied = !granted()
        if (!denied) {
            btOn = dfu.bluetoothOn()
            if (btOn) dfu.startScan() else enableBt.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
        }
    }
    val scan: () -> Unit = {
        if (!granted()) askPerms.launch(perms)
        else {
            btOn = dfu.bluetoothOn()
            if (btOn) dfu.startScan() else enableBt.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
        }
    }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) dfu.pickFile(uri)
    }

    val step1: @Composable () -> Unit = {
        Panel("1. Файл прошивки") {
            if (fw != null) {
                CardRow(AppIcons.Check, fw!!.label, "ok", selected = true)
                Gap(6)
            }
            val dl = phase as? Phase.Downloading
            if (dl != null) {
                Text("Скачиваю... ${dl.percent}%", style = MaterialTheme.typography.bodyLarge)
                Gap(4)
                SegBar(dl.percent / 100f)
            } else {
                PixelButton(
                    "Скачать свежую" + (rel?.fwVersion?.let { " v$it" } ?: ""),
                    AppIcons.Download, Modifier.fillMaxWidth(), filled = fw == null
                ) { dfu.downloadLatest() }
                Gap(4)
                PixelButton("Выбрать свой файл", AppIcons.Folder, Modifier.fillMaxWidth()) {
                    pick.launch(arrayOf("application/zip", "application/x-zip-compressed", "application/octet-stream"))
                }
                rel?.fwDate?.let {
                    Gap(4)
                    Hint("Свежая собрана $it. Обёртку из GitHub Actions тоже можно: распакую сам.")
                }
            }
        }
    }

    val step2: @Composable () -> Unit = {
        Panel("2. Брелок") {
            Hint("На брелке: Настройки → «Обновление ПО». Экран замрёт, так и надо.", color = Gb.Ink)
            Gap(2)
            Hint("Если брелок завис: вынь батарейку, зажми джойстик вправо, вставь батарейку и держи 3 секунды.")
            Gap(6)
            if (denied) Banner("Разреши приложению «Устройства поблизости», иначе брелок не найти.")
            if (!btOn && !scanning) Banner("Bluetooth выключен", "Включить") { scan() }
            if (scanning) Radar() else PixelButton(
                if (devices.isEmpty()) "Искать брелок" else "Искать заново",
                AppIcons.Search, Modifier.fillMaxWidth(), filled = fw != null, onClick = scan
            )
            devices.forEach { d ->
                Gap(4)
                CardRow(
                    AppIcons.Signal, d.name, "${d.rssi} дБм", enabled = fw != null,
                    onClick = { if (fw != null) confirm = d }
                )
            }
            if (devices.isNotEmpty() && fw == null) {
                Gap(4)
                Hint("Сначала выбери файл прошивки (шаг 1).", color = Gb.Ink)
            }
        }
    }

    val progress: @Composable () -> Unit = {
        if (showProgress) ProgressPanel(phase, onAbort = { dfu.abort() }, onClose = { dfu.clearPhase() })
    }

    Box(Modifier.fillMaxSize()) {
        when (layout) {
            AppLayout.EXPANDED -> Row(Modifier.fillMaxSize().padding(horizontal = pix * 8)) {
                Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()).padding(vertical = pix * 8)) {
                    TitleBar("Прошивка брелка")
                    Gap(8)
                    step1()
                }
                HGap(10)
                Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()).padding(vertical = pix * 8)) {
                    progress()
                    if (showProgress) Gap(8)
                    if (!busy) step2()
                }
            }

            AppLayout.TABLETOP -> Column(Modifier.fillMaxSize()) {
                Row(
                    Modifier.weight(1f).fillMaxWidth().padding(pix * 6),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.Center
                ) {
                    val pct = (phase as? Phase.Uploading)?.percent ?: if (phase is Phase.Done) 100 else null
                    val label = when (phase) {
                        is Phase.Done -> "готово"
                        is Phase.Failed -> "ошибка"
                        is Phase.Working -> "подключаюсь"
                        else -> "жду телефон"
                    }
                    val lcd = remember(pct, label) { Lcd.flash(pct, label) }
                    DeviceArt(lcd, Modifier.fillMaxHeight())
                    if (showProgress) {
                        HGap(10)
                        Box(Modifier.weight(1f)) { progress() }
                    }
                }
                Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = pix * 8, vertical = pix * 4)) {
                    step1()
                    Gap(8)
                    step2()
                    Gap(12)
                }
            }

            AppLayout.COMPACT -> Column(
                Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = pix * 6)
            ) {
                Gap(6)
                TitleBar("Прошивка брелка")
                Gap(8)
                progress()
                if (!busy) {
                    if (showProgress) Gap(8)
                    step1()
                    Gap(8)
                    step2()
                }
                Gap(12)
            }
        }

        confirm?.let { d ->
            PixModal(onDismiss = { confirm = null }) {
                TitleBar("Прошить брелок?")
                Gap(8)
                Text("«${fw?.label}» → ${d.name}", style = MaterialTheme.typography.bodyLarge, textAlign = TextAlign.Center)
                Gap(4)
                Hint("Не закрывай приложение и держи телефон рядом. Это около минуты.", align = TextAlign.Center)
                Gap(10)
                Row(horizontalArrangement = Arrangement.spacedBy(pix * 6)) {
                    PixelButton("Отмена") { confirm = null }
                    PixelButton("Прошить", AppIcons.Chip, filled = true) {
                        confirm = null
                        dfu.flash(d)
                    }
                }
            }
        }
    }
}

/** «радар» поиска: точка бегает по растровой дуге */
@Composable
private fun Radar() {
    val pix = LocalPix.current
    val tr = rememberInfiniteTransition(label = "radar")
    val t by tr.animateFloat(0f, 1f, infiniteRepeatable(tween(1200, easing = LinearEasing), RepeatMode.Restart), label = "t")
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Canvas(Modifier.size(pix * 24)) {
            val p = pix.px.toFloat()
            val n = 8
            val lit = (t * n).toInt()
            for (k in 0 until n) {
                val a = k * Math.PI * 2 / n
                val x = (12 + 9 * Math.cos(a)).toInt()
                val y = (12 + 9 * Math.sin(a)).toInt()
                val s = if (k == lit) 3 else 1
                drawRect(Gb.Ink, Offset((x - s / 2) * p, (y - s / 2) * p), Size(s * p, s * p))
            }
            drawRect(Gb.Ink, Offset(11 * p, 11 * p), Size(2 * p, 2 * p))
        }
        HGap(8)
        Column {
            Text("Ищу брелок...", style = MaterialTheme.typography.titleMedium)
            Hint("Он называется «pixl dfu»")
        }
    }
}

@Composable
private fun ProgressPanel(phase: Phase, onAbort: () -> Unit, onClose: () -> Unit) {
    val pix = LocalPix.current
    val pct = (phase as? Phase.Uploading)?.percent ?: if (phase is Phase.Done) 100 else 0
    val tr = rememberInfiniteTransition(label = "busy")
    val t by tr.animateFloat(0f, 1f, infiniteRepeatable(tween(900, easing = LinearEasing)), label = "t")
    Panel("Прошивка") {
        Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
            Box(Modifier.height(pix * 40).fillMaxWidth(), contentAlignment = Alignment.Center) {
                when (phase) {
                    is Phase.Done -> PixIcon(AppIcons.Check, scale = 2)
                    is Phase.Failed -> Text("!", style = MaterialTheme.typography.displaySmall)
                    is Phase.Uploading -> Text("${phase.percent}%", style = MaterialTheme.typography.displaySmall)
                    else -> PixIcon(AppIcons.Chip, scale = 2)
                }
            }
            if (phase is Phase.Uploading || phase is Phase.Done) SegBar(pct / 100f, segments = 20)
            else if (phase is Phase.Working) SegBar(((t * 20).toInt() % 20 + 1) / 20f, segments = 20)
            Gap(6)
            val (title, sub) = when (phase) {
                is Phase.Uploading -> "Заливаю прошивку" to buildString {
                    append(String.format("%.1f КБ/с", phase.speedKb))
                    if (phase.parts > 1) append(" · часть ${phase.part} из ${phase.parts}")
                }
                is Phase.Working -> phase.step to "Держи телефон рядом с брелком"
                is Phase.Done -> "Готово!" to "Брелок перезагружается с новой прошивкой"
                is Phase.Failed -> "Не вышло" to phase.message
                else -> "" to ""
            }
            Text(title, style = MaterialTheme.typography.titleMedium, textAlign = TextAlign.Center)
            Hint(sub, align = TextAlign.Center)
            Gap(8)
            when (phase) {
                is Phase.Done, is Phase.Failed -> PixelButton("Понятно", filled = true, onClick = onClose)
                else -> PixelButton("Отменить", onClick = onAbort)
            }
        }
    }
}
