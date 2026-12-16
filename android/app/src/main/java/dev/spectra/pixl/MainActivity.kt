package dev.spectra.pixl

import android.content.Intent
import android.nfc.NfcAdapter
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalConfiguration
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.window.layout.FoldingFeature
import androidx.window.layout.WindowInfoTracker
import dev.spectra.pixl.dfu.DfuController
import dev.spectra.pixl.nfc.NfcController
import androidx.core.content.res.ResourcesCompat
import dev.spectra.pixl.ui.AppLayout
import dev.spectra.pixl.ui.Lcd
import dev.spectra.pixl.ui.AppRoot
import dev.spectra.pixl.ui.SendModel
import dev.spectra.pixl.ui.SpectraTheme
import dev.spectra.pixl.ui.Tab
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {

    companion object {
        // живут, пока жив процесс: переживают сворачивание и раскладывание телефона
        private var nfcInst: NfcController? = null
        private var dfuInst: DfuController? = null
        private val sendModel = SendModel()
    }

    private lateinit var nfc: NfcController
    private lateinit var dfu: DfuController

    private var tab by mutableStateOf(Tab.HOME)
    private var tabletop by mutableStateOf(false)

    override fun onCreate(savedInstanceState: Bundle?) {
        // светлый «экран брелка» — значит, тёмные значки в системных полосах
        val paper = 0xFFC4CFA1.toInt()
        val ink = 0xFF1F2B1C.toInt()
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.light(paper, ink),
            navigationBarStyle = SystemBarStyle.light(paper, ink)
        )
        super.onCreate(savedInstanceState)
        nfc = nfcInst ?: NfcController().also { nfcInst = it }
        dfu = dfuInst ?: DfuController(applicationContext).also { dfuInst = it }
        nfc.attach(this)
        ResourcesCompat.getFont(this, R.font.spectra_pixel)?.let { Lcd.typeface = it }
        ResourcesCompat.getFont(this, R.font.spectra_pixel_bold)?.let { Lcd.typefaceBold = it }
        handleIntent(intent)

        // следим за сгибом: «ноутбук» = сгиб горизонтальный и телефон приоткрыт
        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                WindowInfoTracker.getOrCreate(this@MainActivity).windowLayoutInfo(this@MainActivity).collect { info ->
                    tabletop = info.displayFeatures.filterIsInstance<FoldingFeature>().any {
                        it.state == FoldingFeature.State.HALF_OPENED && it.orientation == FoldingFeature.Orientation.HORIZONTAL
                    }
                }
            }
        }

        setContent {
            SpectraTheme {
                val cfg = LocalConfiguration.current
                val layout = when {
                    tabletop -> AppLayout.TABLETOP
                    cfg.screenWidthDp >= 600 -> AppLayout.EXPANDED
                    else -> AppLayout.COMPACT
                }
                AppRoot(
                    tab = tab,
                    onTab = { tab = it; if (it != Tab.SEND) nfc.reset() },
                    layout = layout,
                    sendModel = sendModel,
                    nfc = nfc,
                    dfu = dfu,
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        nfc.resume(this)
    }

    override fun onPause() {
        nfc.pause(this)
        super.onPause()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handleIntent(intent)
    }

    /** брелок в режиме связи открыл приложение — сразу на вкладку «Связь» */
    private fun handleIntent(i: Intent?) {
        if (i?.action == NfcAdapter.ACTION_NDEF_DISCOVERED) {
            nfc.noteLinkIntent()
            tab = Tab.SEND
        }
    }
}
