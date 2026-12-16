package dev.spectra.pixl.dfu

import android.app.Activity
import dev.spectra.pixl.MainActivity
import no.nordicsemi.android.dfu.DfuBaseService

/** Служба прошивки Nordic DFU: держит соединение, пока брелок шьётся, даже если свернуть приложение. */
class DfuService : DfuBaseService() {
    override fun getNotificationTarget(): Class<out Activity> = MainActivity::class.java
    override fun isDebug(): Boolean = false
}
