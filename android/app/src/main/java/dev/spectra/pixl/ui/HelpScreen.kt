package dev.spectra.pixl.ui

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.Settings
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import dev.spectra.pixl.BuildConfig
import dev.spectra.pixl.dfu.DfuController

private class Topic(val title: String, val icon: IntArray, val lines: List<String>, val action: Pair<String, (Context) -> Unit>? = null)

private fun openUrl(ctx: Context, url: String) =
    ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))

private val topics = listOf(
    Topic(
        "Режим обновления", AppIcons.Chip, listOf(
            "Обычно: Настройки → «Обновление ПО». Экран брелка замрёт, так и надо.",
            "Если прошивка зависла: вынь батарейку, зажми джойстик вправо, вставь батарейку и держи больше 3 секунд.",
            "Дальше вкладка «Прошивка»: скачай свежую, найди «pixl dfu» и жми «Прошить».",
            "Если что-то оборвалось, не страшно: загрузчик на месте, просто повтори."
        )
    ),
    Topic(
        "Связь с брелком", BrelokIcons.Phone, listOf(
            "На брелке открой «Приложение». Если поднести телефон, сразу откроется это приложение.",
            "На вкладке «Связь» собери текст, картинку, NFC-карточку или фразу, жми «Отправить» и приложи телефон.",
            "Всё присланное хранится на брелке и не пропадает после перезагрузки.",
            "Пока приложение открыто, любое касание брелка покажет, какая карточка на нём сейчас."
        )
    ),
    Topic(
        "Пульт и русская автопечать", BrelokIcons.Keyboard, listOf(
            "На брелке открой Пульт и подключи телефон по Bluetooth к «Pixl Remote».",
            "Чтобы автопечать шла по-русски, у физической клавиатуры Pixl Remote должна стоять раскладка «Русский».",
        ),
        "Настройки клавиатуры" to { ctx ->
            val i = Intent("android.settings.HARD_KEYBOARD_SETTINGS").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            runCatching { ctx.startActivity(i) }.onFailure {
                ctx.startActivity(Intent(Settings.ACTION_INPUT_METHOD_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            }
        }
    ),
    Topic(
        "ДУМ", BrelokIcons.Skull, listOf(
            "Шутер в духе Doom: 3 уровня, бесы кидают огненные шары, громилы кусаются.",
            "Влево/вправо: поворот. Держи центр: идти. Стреляет сам, когда враг в прицеле.",
            "Двойной тап центром: пауза и выход. Аптечки, патроны и дробовик лежат на уровнях.",
            "Уровень проходится, когда дойдёшь до стены со стрелкой EXIT."
        )
    ),
    Topic(
        "Другие игры", BrelokIcons.Game, listOf(
            "Wall Run Parkour: выбери силу и этап, персонаж бежит сам. Влево/вправо: прыжки по стенам, нажатие: суперсила.",
            "Прятки 3D: найди выход, пока водящий не нашёл тебя. Влево/вправо: поворот, держи центр: идти, двойной тап: на заставку."
        )
    ),
    Topic(
        "Странички в интернете", BrelokIcons.Link, listOf(
            "Рулетка и сообщения открывают странички с GitHub Pages.",
            "Чтобы они работали, в репозитории: Settings → Pages → ветка develop, папка /docs → Save. Один раз."
        ),
        "Открыть настройки Pages" to { ctx -> openUrl(ctx, "https://github.com/${DfuController.REPO}/settings/pages") }
    ),
    Topic(
        "Если что-то не так", BrelokIcons.Settings, listOf(
            "Отправка не идёт: проверь, что NFC включён и на брелке открыто «Приложение». Держи телефон у брелка 1-2 секунды.",
            "Брелок не находится для прошивки: включи Bluetooth и разреши «Устройства поблизости».",
            "Брелок отклонил файл: его загрузчик ждёт другую подпись. Напиши, разберёмся."
        )
    ),
)

@Composable
fun HelpScreen(layout: AppLayout) {
    val pix = LocalPix.current
    val ctx = LocalContext.current
    val cols = if (layout == AppLayout.EXPANDED) 2 else 1
    var expanded by remember { mutableStateOf<String?>(null) }
    LazyVerticalGrid(
        columns = GridCells.Fixed(cols),
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(horizontal = pix * 6, vertical = pix * 6),
        horizontalArrangement = Arrangement.spacedBy(pix * 6),
        verticalArrangement = Arrangement.spacedBy(pix * 4)
    ) {
        item(span = { GridItemSpan(maxLineSpan) }) { TitleBar("Помощь") }
        items(topics) { t ->
            Column(Modifier.fillMaxWidth()) {
                CardRow(t.icon, t.title, if (expanded == t.title) "-" else "+", selected = expanded == t.title) {
                    expanded = if (expanded == t.title) null else t.title
                }
                if (expanded == t.title) {
                    Gap(4)
                    Panel {
                        t.lines.forEach { Hint("* $it", color = Gb.Ink) ; Gap(2) }
                        t.action?.let { (label, act) ->
                            Gap(4)
                            PixelButton(label, filled = true) { act(ctx) }
                        }
                    }
                }
            }
        }
        item(span = { GridItemSpan(maxLineSpan) }) {
            Panel("Ссылки") {
                Column(verticalArrangement = Arrangement.spacedBy(pix * 4)) {
                    CardRow(AppIcons.Download, "Свежая сборка", "→") { openUrl(ctx, DfuController.RELEASE_PAGE) }
                    CardRow(BrelokIcons.Link, "Репозиторий на GitHub", "→") { openUrl(ctx, "https://github.com/${DfuController.REPO}") }
                    CardRow(BrelokIcons.Laptop, "Сборки в Actions", "→") { openUrl(ctx, "https://github.com/${DfuController.REPO}/actions") }
                }
                Gap(6)
                Hint("Спектра Pixl v${BuildConfig.VERSION_NAME}")
            }
        }
    }
}
