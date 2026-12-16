package dev.spectra.pixl

import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.Looper
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.core.content.res.ResourcesCompat
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.nfc.NfcController
import dev.spectra.pixl.ui.AppLayout
import dev.spectra.pixl.ui.AppRoot
import dev.spectra.pixl.ui.Lcd
import dev.spectra.pixl.ui.SendMode
import dev.spectra.pixl.ui.SendModel
import dev.spectra.pixl.ui.SpectraTheme
import dev.spectra.pixl.ui.Tab
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import java.time.Duration

/** снимки экранов под внешний и внутренний экран Pixel 9 Pro Fold */
@RunWith(AndroidJUnit4::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34])
class Shots {
    private fun shot(name: String, qualifiers: String, layout: AppLayout, tab: Tab, setup: (SendModel) -> Unit = {}) {
        RuntimeEnvironment.setQualifiers(qualifiers)
        val ctx = ApplicationProvider.getApplicationContext<android.content.Context>()
        ResourcesCompat.getFont(ctx, R.font.spectra_pixel)?.let { Lcd.typeface = it }
        ResourcesCompat.getFont(ctx, R.font.spectra_pixel_bold)?.let { Lcd.typefaceBold = it }
        val model = SendModel().also(setup)
        val act = Robolectric.buildActivity(ComponentActivity::class.java).setup().get()
        act.setContent {
            SpectraTheme { AppRoot(tab, {}, layout, model, NfcController(), DfuController(ctx)) }
        }
        shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(1500))
        val root = act.window.decorView
        val bmp = Bitmap.createBitmap(root.width, root.height, Bitmap.Config.ARGB_8888)
        root.draw(Canvas(bmp))
        val dir = File("build/shots").apply { mkdirs() }
        File(dir, "$name.png").outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private val outer = "w412dp-h900dp-xxhdpi"
    private val inner = "w880dp-h900dp-xxhdpi"

    @Test fun homeCompact() = shot("1_home_outer", outer, AppLayout.COMPACT, Tab.HOME)
    @Test fun sendCompact() = shot("2_send_outer", outer, AppLayout.COMPACT, Tab.SEND) { it.text = "Скоро буду, жди у входа" }
    @Test fun sendImage() = shot("3_send_image_outer", outer, AppLayout.COMPACT, Tab.SEND) { it.mode = SendMode.IMAGE; for (i in 0 until 80) it.line(i, 20 + (i % 10) - 5, i, 20) }
    @Test fun flashCompact() = shot("4_flash_outer", outer, AppLayout.COMPACT, Tab.FLASH)
    @Test fun helpCompact() = shot("5_help_outer", outer, AppLayout.COMPACT, Tab.HELP)
    @Test fun homeExpanded() = shot("6_home_inner", inner, AppLayout.EXPANDED, Tab.HOME)
    @Test fun sendExpanded() = shot("7_send_inner", inner, AppLayout.EXPANDED, Tab.SEND) { it.mode = SendMode.CARD; it.cardType = dev.spectra.pixl.data.PixlCommands.CardType.WIFI; it.cardTitle = "Дома"; it.cardA = "Keenetic-9805" }
    @Test fun flashTabletop() = shot("8_flash_tabletop", inner, AppLayout.TABLETOP, Tab.FLASH)
}
