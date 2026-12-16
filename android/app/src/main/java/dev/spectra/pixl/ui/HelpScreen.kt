package dev.spectra.pixl.ui

import android.content.Intent
import android.net.Uri
import android.provider.Settings
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.OpenInNew
import androidx.compose.material.icons.rounded.Build
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Keyboard
import androidx.compose.material.icons.rounded.Language
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Nfc
import androidx.compose.material.icons.rounded.SportsEsports
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import dev.spectra.pixl.BuildConfig
import dev.spectra.pixl.dfu.DfuController

private class Topic(val title: String, val icon: ImageVector, val lines: List<String>, val action: Pair<String, (android.content.Context) -> Unit>? = null)

private fun open(ctx: android.content.Context, url: String) =
    ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))

private val topics = listOf(
    Topic(
        "Режим обновления", Icons.Rounded.Memory, listOf(
            "Обычно: Настройки → «Обновление ПО». Экран брелка замрёт — так и надо.",
            "Если прошивка зависла: вынь батарейку, зажми джойстик вправо, вставь батарейку и держи больше 3 секунд.",
            "Дальше вкладка «Прошивка»: скачай свежую, найди «pixl dfu» и жми «Прошить».",
            "Если что-то оборвалось — не страшно, загрузчик на месте, просто повтори."
        )
    ),
    Topic(
        "Связь с брелком", Icons.Rounded.Nfc, listOf(
            "На брелке открой «Связь с сайтом». Теперь, если поднести телефон, сразу откроется это приложение.",
            "На вкладке «Связь» собери текст, картинку, NFC-карточку или фразу, нажми «Отправить» и приложи телефон.",
            "Всё, что прислал, сохраняется на брелке и не пропадает после перезагрузки.",
            "Пока приложение открыто, любое касание брелка показывает, какая карточка на нём сейчас."
        )
    ),
    Topic(
        "Пульт и русская автопечать", Icons.Rounded.Keyboard, listOf(
            "На брелке открой Пульт и подключи телефон по Bluetooth к «Pixl Remote».",
            "Чтобы автопечать шла по-русски, у физической клавиатуры Pixl Remote должна стоять раскладка «Русский».",
        ),
        "Открыть настройки клавиатуры" to { ctx ->
            val i = Intent("android.settings.HARD_KEYBOARD_SETTINGS").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            runCatching { ctx.startActivity(i) }.onFailure {
                ctx.startActivity(Intent(Settings.ACTION_INPUT_METHOD_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            }
        }
    ),
    Topic(
        "Странички в интернете", Icons.Rounded.Language, listOf(
            "Рулетка и сообщения открывают странички с GitHub Pages.",
            "Чтобы они работали, в репозитории: Settings → Pages → ветка develop, папка /docs → Save. Один раз."
        ),
        "Открыть настройки Pages" to { ctx -> open(ctx, "https://github.com/${DfuController.REPO}/settings/pages") }
    ),
    Topic(
        "Игры", Icons.Rounded.SportsEsports, listOf(
            "Wall Run Parkour: выбери силу и этап, персонаж бежит сам. Влево/вправо — прыжки по стенам, нажатие — суперсила.",
            "Прятки 3D: найди выход, пока водящий не нашёл тебя. Влево/вправо — поворот, центр — идти (держи — бежать). Стрелка сверху ведёт к выходу."
        )
    ),
    Topic(
        "Если что-то не так", Icons.Rounded.Build, listOf(
            "Отправка не идёт — проверь, что NFC включён и на брелке открыта «Связь с сайтом». Держи телефон у брелка 1–2 секунды.",
            "Брелок не находится для прошивки — включи Bluetooth и разреши приложению «Устройства поблизости».",
            "Брелок отклонил файл — значит, его загрузчик ждёт другую подпись. Напиши, разберёмся."
        )
    ),
)

@Composable
fun HelpScreen(layout: AppLayout) {
    val ctx = LocalContext.current
    val cols = if (layout == AppLayout.EXPANDED) 2 else 1
    LazyVerticalGrid(
        columns = GridCells.Fixed(cols),
        modifier = Modifier.fillMaxSize(),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(horizontal = if (cols == 2) 28.dp else 18.dp, vertical = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        item(span = { GridItemSpan(maxLineSpan) }) { ScreenHeader("Помощь", "Всё, что надо знать про брелок") }
        items(topics) { t -> TopicCard(t) }
        item(span = { GridItemSpan(maxLineSpan) }) {
            NeonCard(Modifier.fillMaxWidth()) {
                SectionTitle("Ссылки")
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    LinkRow("Свежая сборка (прошивка и приложение)") { open(ctx, DfuController.RELEASE_PAGE) }
                    LinkRow("Репозиторий на GitHub") { open(ctx, "https://github.com/${DfuController.REPO}") }
                    LinkRow("Сборки в Actions") { open(ctx, "https://github.com/${DfuController.REPO}/actions") }
                }
                Gap(12)
                Hint("Спектра Pixl v${BuildConfig.VERSION_NAME}")
            }
        }
    }
}

@Composable
private fun TopicCard(t: Topic) {
    val ctx = LocalContext.current
    var open by remember { mutableStateOf(false) }
    val rot by animateFloatAsState(if (open) 180f else 0f, label = "rot")
    NeonCard(Modifier.fillMaxWidth().clickable { open = !open }, glow = open) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            IconBadge(t.icon, Neon.Cyan, 40)
            Spacer(Modifier.size(12.dp))
            Text(t.title, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
            Icon(Icons.Rounded.ExpandMore, null, tint = Neon.Dim, modifier = Modifier.rotate(rot))
        }
        AnimatedVisibility(open) {
            Column(Modifier.padding(top = 12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                t.lines.forEach { Hint("• $it", color = Neon.Text.copy(alpha = 0.85f)) }
                t.action?.let { (label, act) ->
                    Gap(4)
                    GhostButton(label, active = true) { act(ctx) }
                }
            }
        }
    }
}

@Composable
private fun LinkRow(text: String, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().widthIn(max = 600.dp).clickable(onClick = onClick).padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(text, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.weight(1f))
        Icon(Icons.AutoMirrored.Rounded.OpenInNew, null, tint = Neon.Cyan)
    }
}
