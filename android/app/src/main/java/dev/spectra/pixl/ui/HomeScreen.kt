package dev.spectra.pixl.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.CreditCard
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Nfc
import androidx.compose.material.icons.rounded.SystemUpdate
import androidx.compose.material.icons.rounded.TextFields
import androidx.compose.material3.Icon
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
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
    // экран брелка «оживает»: заставка, потом листается рабочий стол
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

    val hero: @Composable (Modifier) -> Unit = { m ->
        Box(m, contentAlignment = Alignment.Center) { DeviceArt(screen, Modifier.fillMaxWidth()) }
    }
    val side: @Composable () -> Unit = {
        Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
            SeenCard(nfc)
            SectionTitle("Быстро")
            QuickGrid(layout, onSend, onFlash)
            UpdatesCard(dfu, onFlash)
        }
    }

    when (layout) {
        AppLayout.EXPANDED -> Row(Modifier.fillMaxSize().padding(horizontal = 28.dp)) {
            Column(
                Modifier.weight(0.45f).fillMaxHeight().padding(end = 28.dp),
                verticalArrangement = Arrangement.Center,
                horizontalAlignment = Alignment.CenterHorizontally
            ) {
                Title()
                Spacer(Modifier.size(24.dp))
                hero(Modifier.widthIn(max = 400.dp).fillMaxWidth(0.85f))
            }
            Column(Modifier.weight(0.55f).fillMaxHeight().verticalScroll(rememberScrollState()).padding(vertical = 24.dp)) {
                side()
            }
        }

        AppLayout.TABLETOP -> Column(Modifier.fillMaxSize()) {
            Row(
                Modifier.weight(1f).fillMaxWidth().padding(horizontal = 28.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.Center
            ) {
                Box(Modifier.fillMaxHeight()) { DeviceArt(screen, Modifier.fillMaxHeight()) }
                Spacer(Modifier.size(28.dp))
                Title()
            }
            Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 20.dp, vertical = 12.dp)) {
                side()
            }
        }

        AppLayout.COMPACT -> Column(
            Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 18.dp)
        ) {
            Gap(14)
            Title()
            Gap(18)
            hero(Modifier.fillMaxWidth(0.7f).align(Alignment.CenterHorizontally))
            Gap(22)
            side()
            Gap(24)
        }
    }
}

@OptIn(ExperimentalTextApi::class)
@Composable
private fun Title() {
    Column {
        Text(
            "Спектра",
            style = TextStyle(brush = Neon.accentH, fontSize = 44.sp, fontWeight = FontWeight.Black, letterSpacing = (-1).sp)
        )
        Text("Allmiibo · своя прошивка", style = MaterialTheme.typography.bodyLarge, color = Neon.Dim)
    }
}

@Composable
private fun SeenCard(nfc: NfcController) {
    val seen by nfc.seen.collectAsState()
    NeonCard(Modifier.fillMaxWidth(), glow = seen?.linkMode == true) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconBadge(Icons.Rounded.Nfc, if (seen?.linkMode == true) Neon.Lime else Neon.Cyan)
            Spacer(Modifier.size(14.dp))
            Column(Modifier.weight(1f)) {
                Text(seen?.summary ?: "Поднеси брелок к телефону", style = MaterialTheme.typography.titleMedium)
                Text(
                    if (seen == null) "Покажу, какая NFC-карточка на нём сейчас"
                    else if (seen?.linkMode == true) "Можно отправлять: открой «Связь»"
                    else "Чтобы отправить что-то, открой на брелке «Связь с сайтом»",
                    style = MaterialTheme.typography.bodyMedium, color = Neon.Dim
                )
            }
        }
    }
}

@Composable
private fun QuickGrid(layout: AppLayout, onSend: (SendMode) -> Unit, onFlash: () -> Unit) {
    val items = listOf(
        Triple("Текст", Icons.Rounded.TextFields, { onSend(SendMode.TEXT) }),
        Triple("Картинка", Icons.Rounded.Brush, { onSend(SendMode.IMAGE) }),
        Triple("NFC-карточка", Icons.Rounded.CreditCard, { onSend(SendMode.CARD) }),
        Triple("Прошить", Icons.Rounded.Memory, onFlash),
    )
    val cols = if (layout == AppLayout.COMPACT) 2 else 4
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        items.chunked(cols).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                row.forEach { (label, icon, action) -> QuickTile(label, icon, Modifier.weight(1f), action) }
            }
        }
    }
}

@Composable
private fun QuickTile(label: String, icon: ImageVector, modifier: Modifier, onClick: () -> Unit) {
    Column(
        modifier
            .clip(RoundedCornerShape(22.dp))
            .background(Neon.CardHi)
            .clickable(onClick = onClick)
            .padding(16.dp)
    ) {
        Box(
            Modifier.size(42.dp).clip(CircleShape).background(Neon.accent),
            contentAlignment = Alignment.Center
        ) { Icon(icon, null, tint = Neon.Bg, modifier = Modifier.size(22.dp)) }
        Gap(12)
        Text(label, style = MaterialTheme.typography.titleMedium)
    }
}

@Composable
private fun UpdatesCard(dfu: DfuController, onFlash: () -> Unit) {
    val ctx = LocalContext.current
    val rel by dfu.release.collectAsState()
    val err by dfu.releaseError.collectAsState()
    LaunchedEffect(Unit) { dfu.refreshRelease() }
    val appNew = rel?.appVersion?.let { it > BuildConfig.VERSION_CODE } == true
    NeonCard(Modifier.fillMaxWidth(), glow = appNew) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconBadge(Icons.Rounded.SystemUpdate, Neon.Violet)
            Spacer(Modifier.size(14.dp))
            Column(Modifier.weight(1f)) {
                Text("Обновления", style = MaterialTheme.typography.titleMedium)
                Text(
                    when {
                        rel != null -> buildString {
                            append("Прошивка ")
                            append(rel?.fwVersion?.let { "v$it" } ?: "ещё не опубликована")
                            rel?.fwDate?.let { append(" · $it") }
                        }
                        err -> "Нет связи с GitHub"
                        else -> "Проверяю…"
                    },
                    style = MaterialTheme.typography.bodyMedium, color = Neon.Dim
                )
                Text(
                    "Приложение v${BuildConfig.VERSION_CODE}" + if (appNew) " · есть v${rel?.appVersion}" else "",
                    style = MaterialTheme.typography.bodyMedium, color = if (appNew) Neon.Lime else Neon.Dim
                )
            }
        }
        Gap(12)
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            GhostButton("Прошить брелок", active = true, onClick = onFlash)
            if (appNew) GhostButton("Обновить приложение") {
                ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(DfuController.APK_URL)))
            }
        }
    }
}

