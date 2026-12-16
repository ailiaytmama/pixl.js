package dev.spectra.pixl.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.nfc.NfcController

/** под какую форму телефона раскладывать экран */
enum class AppLayout {
    /** внешний экран или сложенный телефон */
    COMPACT,
    /** раскрытый Fold: меню-лента слева, две колонки */
    EXPANDED,
    /** «ноутбук»: верхняя половина — брелок, нижняя — управление */
    TABLETOP,
}

enum class Tab(val label: String, val icon: IntArray) {
    HOME("Брелок", AppIcons.Device),
    SEND("Связь", BrelokIcons.Phone),
    FLASH("Прошивка", AppIcons.Chip),
    HELP("Помощь", AppIcons.Help),
}

@Composable
fun AppRoot(
    tab: Tab,
    onTab: (Tab) -> Unit,
    layout: AppLayout,
    sendModel: SendModel,
    nfc: NfcController,
    dfu: DfuController,
) {
    val pix = LocalPix.current
    val content: @Composable () -> Unit = {
        // переход между вкладками мгновенный, как на брелке
        when (tab) {
            Tab.HOME -> HomeScreen(
                nfc, dfu, layout,
                onSend = { m -> sendModel.mode = m; onTab(Tab.SEND) },
                onFlash = { onTab(Tab.FLASH) }
            )
            Tab.SEND -> SendScreen(sendModel, nfc, layout)
            Tab.FLASH -> FlashScreen(dfu, layout)
            Tab.HELP -> HelpScreen(layout)
        }
    }

    Box(Modifier.fillMaxSize().drawBehind { drawRect(Gb.Paper) }) {
        Column(Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal))) {
            BrelokStatusBar("Спектра · ${tab.label}")
            if (layout == AppLayout.COMPACT) {
                Box(Modifier.weight(1f).fillMaxWidth()) { content() }
                BottomTabs(tab, onTab)
            } else {
                Row(Modifier.weight(1f).fillMaxWidth()) {
                    SideMenu(tab, onTab)
                    // вертикальная черта-разделитель
                    Box(Modifier.fillMaxHeight().width(pix.dp).drawBehind { drawRect(Gb.Ink) })
                    Box(
                        Modifier.weight(1f).fillMaxHeight()
                            .windowInsetsPadding(WindowInsets.navigationBars.only(WindowInsetsSides.Bottom))
                    ) { content() }
                }
            }
        }
    }
}

/** нижнее меню: капсулы-вкладки, выбранная залита, как выделение на брелке */
@Composable
private fun BottomTabs(tab: Tab, onTab: (Tab) -> Unit) {
    val pix = LocalPix.current
    val haptic = LocalHapticFeedback.current
    Column(Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.navigationBars.only(WindowInsetsSides.Bottom))) {
        Box(Modifier.fillMaxWidth().height(pix.dp).drawBehind { drawRect(Gb.Ink) })
        Row(
            Modifier.fillMaxWidth().padding(horizontal = pix * 3, vertical = pix * 3),
            horizontalArrangement = Arrangement.spacedBy(pix * 2)
        ) {
            Tab.entries.forEach { t ->
                val sel = t == tab
                Column(
                    Modifier
                        .weight(1f)
                        .pixelBox(fill = if (sel) Gb.Ink else null, border = null, r = 7)
                        .clickable(remember { MutableInteractionSource() }, indication = null) {
                            haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            onTab(t)
                        }
                        .padding(vertical = pix * 3),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    PixIcon(t.icon, if (sel) Gb.Paper else Gb.Ink)
                    Gap(1)
                    Text(t.label, style = MaterialTheme.typography.bodyMedium, color = if (sel) Gb.Paper else Gb.Ink, maxLines = 1)
                }
            }
        }
    }
}

/** боковое меню на раскрытом Fold — лента карточек, как рабочий стол брелка */
@Composable
private fun SideMenu(tab: Tab, onTab: (Tab) -> Unit) {
    val pix = LocalPix.current
    Column(
        Modifier.fillMaxHeight().width(pix * 120).padding(pix * 6)
            .windowInsetsPadding(WindowInsets.navigationBars.only(WindowInsetsSides.Bottom)),
        verticalArrangement = Arrangement.spacedBy(pix * 4)
    ) {
        Tab.entries.forEach { t ->
            CardRow(t.icon, t.label, selected = t == tab) { onTab(t) }
        }
        Box(Modifier.weight(1f))
        Hint("держи телефон у брелка, и он откроет «Связь»")
    }
}
