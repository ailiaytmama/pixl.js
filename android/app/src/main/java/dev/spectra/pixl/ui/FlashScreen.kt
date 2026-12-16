package dev.spectra.pixl.ui

import android.Manifest
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.content.pm.PackageManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Bluetooth
import androidx.compose.material.icons.rounded.BluetoothSearching
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.ErrorOutline
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Inventory2
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.dfu.DfuController.Phase

@Composable
fun FlashScreen(dfu: DfuController, layout: AppLayout) {
    val ctx = LocalContext.current
    val phase by dfu.phase.collectAsState()
    val fw by dfu.firmware.collectAsState()
    val devices by dfu.devices.collectAsState()
    val scanning by dfu.scanning.collectAsState()
    val rel by dfu.release.collectAsState()
    var btOn by remember { mutableStateOf(dfu.bluetoothOn()) }
    var confirm by remember { mutableStateOf<DfuController.Device?>(null) }

    val flashing = phase is Phase.Working || phase is Phase.Uploading || phase is Phase.Done || phase is Phase.Failed

    // экран не гаснет, пока идёт прошивка
    val view = LocalView.current
    DisposableEffect(phase) {
        view.keepScreenOn = phase is Phase.Working || phase is Phase.Uploading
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
        NeonCard(Modifier.fillMaxWidth(), glow = fw == null) {
            StepHead(1, "Файл прошивки", Icons.Rounded.Inventory2)
            Gap(12)
            if (fw != null) {
                Row(
                    Modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Neon.Lime.copy(alpha = 0.1f)).padding(12.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Icon(Icons.Rounded.CheckCircle, null, tint = Neon.Lime)
                    Spacer(Modifier.width(10.dp))
                    Text(fw!!.label, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                }
                Gap(12)
            }
            val dl = phase as? Phase.Downloading
            if (dl != null) {
                Text("Скачиваю… ${dl.percent}%", style = MaterialTheme.typography.bodyMedium, color = Neon.Dim)
                Gap(8)
                LinearProgressIndicator(
                    progress = { dl.percent / 100f },
                    modifier = Modifier.fillMaxWidth().height(6.dp).clip(CircleShape),
                    color = Neon.Cyan, trackColor = Neon.Line, drawStopIndicator = {}
                )
            } else {
                GlowButton(
                    "Скачать свежую" + (rel?.fwVersion?.let { " · v$it" } ?: ""),
                    Icons.Rounded.CloudDownload, Modifier.fillMaxWidth()
                ) { dfu.downloadLatest() }
                Gap(10)
                GhostButton("Выбрать свой файл", Icons.Rounded.FolderOpen, Modifier.fillMaxWidth()) {
                    pick.launch(arrayOf("application/zip", "application/x-zip-compressed", "application/octet-stream"))
                }
                rel?.fwDate?.let {
                    Gap(10)
                    Hint("Свежая собрана $it. Подходит и обёртка из GitHub Actions — распакую сам.")
                }
            }
        }
    }

    val step2: @Composable () -> Unit = {
        NeonCard(Modifier.fillMaxWidth(), glow = fw != null && devices.isEmpty()) {
            StepHead(2, "Брелок в режиме обновления", Icons.Rounded.Bluetooth)
            Gap(10)
            Hint("На брелке: Настройки → «Обновление ПО». Экран замрёт — это нормально.")
            Gap(4)
            Hint("Если брелок завис: вынь батарейку, зажми джойстик вправо, вставь батарейку и держи 3 секунды.")
            Gap(14)
            if (denied) Banner("Без доступа к устройствам поблизости брелок не найти. Разреши в настройках приложения.")
            if (!btOn && !scanning) Banner("Bluetooth выключен", "Включить") { scan() }
            if (scanning) Radar() else GhostButton(
                if (devices.isEmpty()) "Искать брелок" else "Искать заново",
                Icons.Rounded.BluetoothSearching, Modifier.fillMaxWidth(), active = true, onClick = scan
            )
            devices.forEach { d ->
                Gap(10)
                DeviceRow(d, enabled = fw != null) { confirm = d }
            }
            if (devices.isNotEmpty() && fw == null) {
                Gap(8)
                Hint("Сначала выбери файл прошивки (шаг 1).", color = Neon.Pink)
            }
        }
    }

    val progress: @Composable () -> Unit = {
        AnimatedVisibility(flashing) {
            ProgressCard(phase, onAbort = { dfu.abort() }, onClose = { dfu.clearPhase() })
        }
    }

    when (layout) {
        AppLayout.EXPANDED -> Row(Modifier.fillMaxSize().padding(horizontal = 28.dp)) {
            Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()).padding(vertical = 24.dp, horizontal = 0.dp)) {
                ScreenHeader("Прошивка", "Обнови брелок по Bluetooth")
                step1()
            }
            Spacer(Modifier.width(24.dp))
            Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()).padding(vertical = 24.dp)) {
                progress()
                Gap(14)
                if (!(phase is Phase.Working || phase is Phase.Uploading)) step2()
            }
        }

        AppLayout.TABLETOP -> Column(Modifier.fillMaxSize()) {
            Box(Modifier.weight(1f).fillMaxWidth().padding(20.dp), contentAlignment = Alignment.Center) {
                if (flashing) progress()
                else ScreenHeader("Прошивка", "Выбери файл и найди брелок внизу")
            }
            Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 20.dp, vertical = 12.dp)) {
                step1()
                Gap(14)
                step2()
                Gap(24)
            }
        }

        AppLayout.COMPACT -> Column(
            Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 18.dp)
        ) {
            Gap(12)
            ScreenHeader("Прошивка", "Обнови брелок по Bluetooth")
            progress()
            if (!(phase is Phase.Working || phase is Phase.Uploading)) {
                Gap(14)
                step1()
                Gap(14)
                step2()
            }
            Gap(24)
        }
    }

    confirm?.let { d ->
        androidx.compose.material3.AlertDialog(
            onDismissRequest = { confirm = null },
            containerColor = Neon.Bg2,
            title = { Text("Прошить брелок?") },
            text = {
                Text("«${fw?.label}» → ${d.name}.\nНе закрывай приложение и держи телефон рядом, это займёт около минуты.")
            },
            confirmButton = {
                GlowButton("Прошить", Icons.Rounded.Memory) {
                    confirm = null
                    dfu.flash(d)
                }
            },
            dismissButton = { GhostButton("Отмена") { confirm = null } }
        )
    }
}

@Composable
private fun StepHead(n: Int, title: String, icon: androidx.compose.ui.graphics.vector.ImageVector) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(30.dp).clip(CircleShape).background(Neon.accent), contentAlignment = Alignment.Center) {
            Text("$n", color = Neon.Bg, fontWeight = FontWeight.Black)
        }
        Spacer(Modifier.width(12.dp))
        Text(title, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
        Icon(icon, null, tint = Neon.Dim)
    }
}

@Composable
private fun DeviceRow(d: DfuController.Device, enabled: Boolean, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(18.dp))
            .background(Neon.Bg.copy(alpha = 0.6f))
            .border(1.dp, if (enabled) Neon.Cyan.copy(alpha = 0.6f) else Neon.Line, RoundedCornerShape(18.dp))
            .clickable(enabled = enabled, onClick = onClick)
            .padding(14.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        SignalBars(d.rssi)
        Spacer(Modifier.width(14.dp))
        Column(Modifier.weight(1f)) {
            Text(d.name, style = MaterialTheme.typography.titleMedium)
            Text("${d.address} · ${d.rssi} дБм", style = MaterialTheme.typography.labelMedium, color = Neon.Dim)
        }
        Text("Прошить", color = if (enabled) Neon.Cyan else Neon.Dim, style = MaterialTheme.typography.labelLarge)
    }
}

@Composable
private fun SignalBars(rssi: Int) {
    val level = when {
        rssi > -60 -> 4
        rssi > -70 -> 3
        rssi > -80 -> 2
        else -> 1
    }
    Row(verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(3.dp)) {
        for (i in 1..4) {
            Box(
                Modifier.width(5.dp).height((6 + i * 5).dp).clip(RoundedCornerShape(2.dp))
                    .background(if (i <= level) Neon.Cyan else Neon.Line)
            )
        }
    }
}

@Composable
private fun Radar() {
    val tr = rememberInfiniteTransition(label = "radar")
    val a by tr.animateFloat(0f, 360f, infiniteRepeatable(tween(1800, easing = LinearEasing), RepeatMode.Restart), label = "a")
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Canvas(Modifier.size(56.dp)) {
            for (k in 1..3) drawCircle(Neon.Line, radius = size.minDimension / 2 * k / 3, style = Stroke(2f))
            drawArc(
                brush = Brush.sweepGradient(listOf(Neon.Cyan.copy(alpha = 0f), Neon.Cyan)),
                startAngle = a - 70f, sweepAngle = 70f, useCenter = true
            )
        }
        Spacer(Modifier.width(14.dp))
        Column {
            Text("Ищу брелок…", style = MaterialTheme.typography.titleMedium)
            Text("Он должен называться «pixl dfu»", style = MaterialTheme.typography.bodyMedium, color = Neon.Dim)
        }
    }
}

@Composable
private fun ProgressCard(phase: Phase, onAbort: () -> Unit, onClose: () -> Unit) {
    val pct = (phase as? Phase.Uploading)?.percent ?: if (phase is Phase.Done) 100 else 0
    val anim by animateFloatAsState(pct / 100f, tween(400), label = "pct")
    val tr = rememberInfiniteTransition(label = "spin")
    val spin by tr.animateFloat(0f, 360f, infiniteRepeatable(tween(1400, easing = LinearEasing)), label = "spin")
    NeonCard(Modifier.fillMaxWidth(), glow = true) {
        Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
            Box(Modifier.size(190.dp), contentAlignment = Alignment.Center) {
                Canvas(Modifier.fillMaxSize().padding(10.dp)) {
                    val st = Stroke(width = 16f, cap = StrokeCap.Round)
                    drawArc(Neon.Line, 0f, 360f, false, style = st)
                    when (phase) {
                        is Phase.Uploading, is Phase.Done -> drawArc(
                            brush = Brush.sweepGradient(listOf(Neon.Cyan, Neon.Violet, Neon.Pink, Neon.Cyan)),
                            startAngle = -90f, sweepAngle = 360f * anim, useCenter = false, style = st
                        )
                        is Phase.Failed -> drawArc(Neon.Pink, -90f, 360f, false, style = st)
                        else -> drawArc(
                            brush = Brush.sweepGradient(listOf(Neon.Cyan.copy(alpha = 0f), Neon.Cyan)),
                            startAngle = spin, sweepAngle = 100f, useCenter = false, style = st,
                            topLeft = Offset.Zero, size = Size(size.width, size.height)
                        )
                    }
                }
                when (phase) {
                    is Phase.Done -> Icon(Icons.Rounded.CheckCircle, null, tint = Neon.Lime, modifier = Modifier.size(72.dp))
                    is Phase.Failed -> Icon(Icons.Rounded.ErrorOutline, null, tint = Neon.Pink, modifier = Modifier.size(72.dp))
                    is Phase.Uploading -> Text("${phase.percent}%", fontSize = 40.sp, fontWeight = FontWeight.Black)
                    else -> Icon(Icons.Rounded.Memory, null, tint = Neon.Cyan, modifier = Modifier.size(56.dp))
                }
            }
            Gap(8)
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
            Text(title, style = MaterialTheme.typography.headlineSmall, textAlign = TextAlign.Center)
            Gap(4)
            Text(sub, style = MaterialTheme.typography.bodyLarge, color = Neon.Dim, textAlign = TextAlign.Center)
            Gap(16)
            when (phase) {
                is Phase.Done, is Phase.Failed -> GhostButton("Понятно", active = true, onClick = onClose)
                else -> GhostButton("Отменить", onClick = onAbort)
            }
        }
    }
}
