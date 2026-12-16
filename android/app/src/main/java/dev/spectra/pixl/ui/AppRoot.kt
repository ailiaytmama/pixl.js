package dev.spectra.pixl.ui

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.HelpOutline
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Nfc
import androidx.compose.material.icons.rounded.SmartDisplay
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.NavigationRail
import androidx.compose.material3.NavigationRailItem
import androidx.compose.material3.NavigationRailItemDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.nfc.NfcController

/** под какую форму телефона раскладывать экран */
enum class AppLayout {
    /** внешний экран или сложенный телефон */
    COMPACT,
    /** раскрытый Fold: навигация сбоку, две колонки */
    EXPANDED,
    /** «ноутбук»: телефон согнут, верхняя половина — превью, нижняя — управление */
    TABLETOP,
}

enum class Tab(val label: String, val icon: ImageVector) {
    HOME("Брелок", Icons.Rounded.SmartDisplay),
    SEND("Связь", Icons.Rounded.Nfc),
    FLASH("Прошивка", Icons.Rounded.Memory),
    HELP("Помощь", Icons.AutoMirrored.Rounded.HelpOutline),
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
    val content: @Composable () -> Unit = {
        AnimatedContent(
            tab,
            transitionSpec = { (fadeIn(tween(220)) + scaleIn(tween(220), initialScale = 0.98f)) togetherWith fadeOut(tween(120)) },
            label = "tab"
        ) { t ->
            when (t) {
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
    }

    Box(Modifier.fillMaxSize().background(Neon.background)) {
        if (layout == AppLayout.COMPACT) {
            Column(Modifier.fillMaxSize()) {
                Box(
                    Modifier.weight(1f).fillMaxWidth()
                        .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal))
                ) { content() }
                NavigationBar(containerColor = Neon.Bg2, tonalElevation = 0.dp) {
                    Tab.entries.forEach { t ->
                        NavigationBarItem(
                            selected = t == tab,
                            onClick = { onTab(t) },
                            icon = { Icon(t.icon, t.label) },
                            label = { Text(t.label) },
                            colors = NavigationBarItemDefaults.colors(
                                selectedIconColor = Neon.Bg,
                                selectedTextColor = Neon.Cyan,
                                indicatorColor = Neon.Cyan,
                                unselectedIconColor = Neon.Dim,
                                unselectedTextColor = Neon.Dim,
                            )
                        )
                    }
                }
            }
        } else {
            Row(Modifier.fillMaxSize()) {
                NavigationRail(
                    containerColor = Neon.Bg2,
                    modifier = Modifier.fillMaxHeight(),
                    header = {
                        Box(
                            Modifier.statusBarsPadding().padding(top = 12.dp, bottom = 20.dp).size(48.dp).clip(CircleShape).background(Neon.accent),
                            contentAlignment = Alignment.Center
                        ) { Text("С", color = Neon.Bg, fontWeight = FontWeight.Black, fontSize = 24.sp) }
                    }
                ) {
                    Spacer(Modifier.height(8.dp))
                    Tab.entries.forEach { t ->
                        NavigationRailItem(
                            selected = t == tab,
                            onClick = { onTab(t) },
                            icon = { Icon(t.icon, t.label) },
                            label = { Text(t.label, style = MaterialTheme.typography.labelMedium) },
                            colors = NavigationRailItemDefaults.colors(
                                selectedIconColor = Neon.Bg,
                                selectedTextColor = Neon.Cyan,
                                indicatorColor = Neon.Cyan,
                                unselectedIconColor = Neon.Dim,
                                unselectedTextColor = Neon.Dim,
                            ),
                            modifier = Modifier.padding(vertical = 6.dp)
                        )
                    }
                }
                Box(
                    Modifier.weight(1f).fillMaxHeight()
                        .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Vertical + WindowInsetsSides.End))
                ) { content() }
            }
        }
    }
}

