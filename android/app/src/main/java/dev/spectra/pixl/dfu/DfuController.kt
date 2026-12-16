package dev.spectra.pixl.dfu

import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.net.Uri
import android.os.ParcelUuid
import android.provider.OpenableColumns
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import no.nordicsemi.android.dfu.DfuProgressListenerAdapter
import no.nordicsemi.android.dfu.DfuServiceController
import no.nordicsemi.android.dfu.DfuServiceInitiator
import no.nordicsemi.android.dfu.DfuServiceListenerHelper
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

class DfuController(context: Context) {

    companion object {
        const val REPO = "ailiaytmama/pixl.js"
        const val RELEASE_PAGE = "https://github.com/$REPO/releases/tag/latest"
        const val DL = "https://github.com/$REPO/releases/download/latest/"
        const val FW_ASSET = "pixl_lcd_dfu.zip"
        const val APK_URL = DL + "spectra-pixl.apk"
        private val DFU_UUID: ParcelUuid = ParcelUuid.fromString("0000fe59-0000-1000-8000-00805f9b34fb")
    }

    private val app = context.applicationContext
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)

    data class Device(val address: String, val name: String, val rssi: Int, val seen: Long)

    data class Firmware(val file: File, val label: String, val fromCloud: Boolean)

    data class Release(
        val fwVersion: Int?,
        val fwDate: String?,
        val appVersion: Int?,
    )

    sealed interface Phase {
        data object Idle : Phase
        data class Downloading(val percent: Int) : Phase
        data class Working(val step: String) : Phase
        data class Uploading(val percent: Int, val speedKb: Float, val part: Int, val parts: Int) : Phase
        data object Done : Phase
        data class Failed(val message: String) : Phase
    }

    private val _devices = MutableStateFlow<List<Device>>(emptyList())
    val devices: StateFlow<List<Device>> = _devices.asStateFlow()

    private val _scanning = MutableStateFlow(false)
    val scanning: StateFlow<Boolean> = _scanning.asStateFlow()

    private val _firmware = MutableStateFlow<Firmware?>(null)
    val firmware: StateFlow<Firmware?> = _firmware.asStateFlow()

    private val _phase = MutableStateFlow<Phase>(Phase.Idle)
    val phase: StateFlow<Phase> = _phase.asStateFlow()

    private val _release = MutableStateFlow<Release?>(null)
    val release: StateFlow<Release?> = _release.asStateFlow()

    private val _releaseError = MutableStateFlow(false)
    val releaseError: StateFlow<Boolean> = _releaseError.asStateFlow()

    private var scanJob: Job? = null
    private var dfuController: DfuServiceController? = null

    private val listener = object : DfuProgressListenerAdapter() {
        override fun onDeviceConnecting(deviceAddress: String) {
            _phase.value = Phase.Working("Подключаюсь к брелку…")
        }

        override fun onDfuProcessStarting(deviceAddress: String) {
            _phase.value = Phase.Working("Готовлю прошивку…")
        }

        override fun onEnablingDfuMode(deviceAddress: String) {
            _phase.value = Phase.Working("Перевожу в режим обновления…")
        }

        override fun onProgressChanged(
            deviceAddress: String, percent: Int, speed: Float, avgSpeed: Float, currentPart: Int, partsTotal: Int
        ) {
            _phase.value = Phase.Uploading(percent, avgSpeed, currentPart, partsTotal)
        }

        override fun onFirmwareValidating(deviceAddress: String) {
            _phase.value = Phase.Working("Брелок проверяет прошивку…")
        }

        override fun onDeviceDisconnecting(deviceAddress: String?) {
            if (_phase.value !is Phase.Failed) _phase.value = Phase.Working("Перезагрузка брелка…")
        }

        override fun onDfuCompleted(deviceAddress: String) {
            _phase.value = Phase.Done
            dfuController = null
        }

        override fun onDfuAborted(deviceAddress: String) {
            _phase.value = Phase.Failed("Прошивка отменена")
            dfuController = null
        }

        override fun onError(deviceAddress: String, error: Int, errorType: Int, message: String?) {
            _phase.value = Phase.Failed(humanError(message))
            dfuController = null
        }
    }

    init {
        DfuServiceInitiator.createDfuNotificationChannel(app)
        DfuServiceListenerHelper.registerProgressListener(app, listener)
    }

    private fun humanError(msg: String?): String {
        val m = msg ?: ""
        return when {
            m.contains("GATT", true) && m.contains("133") -> "Не удалось подключиться. Брелок точно в режиме обновления?"
            m.contains("REMOTE DFU INVALID OBJECT", true) || m.contains("signature", true) ->
                "Брелок отклонил файл: подпись не подходит к его загрузчику"
            m.contains("disconnected", true) -> "Связь оборвалась. Положи телефон рядом и повтори"
            m.isBlank() -> "Что-то пошло не так"
            else -> "Ошибка: $m"
        }
    }

    /* ---------------- поиск брелка в режиме обновления ---------------- */

    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val rec = result.scanRecord
            val name = rec?.deviceName ?: ""
            val hasDfu = rec?.serviceUuids?.contains(DFU_UUID) == true
            if (!hasDfu && !name.contains("dfu", true) && !name.contains("pixl", true) && !name.contains("DfuTarg", true)) return
            val d = Device(result.device.address, name.ifBlank { "Брелок (DFU)" }, result.rssi, System.currentTimeMillis())
            _devices.update { list -> (list.filter { it.address != d.address } + d).sortedByDescending { it.rssi } }
        }

        override fun onScanFailed(errorCode: Int) {
            _scanning.value = false
        }
    }

    @SuppressLint("MissingPermission")
    fun startScan() {
        val adapter = app.getSystemService(BluetoothManager::class.java)?.adapter ?: return
        if (!adapter.isEnabled) return
        val scanner = adapter.bluetoothLeScanner ?: return
        stopScan()
        _devices.value = emptyList()
        try {
            scanner.startScan(null, ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scanCb)
            _scanning.value = true
        } catch (_: SecurityException) {
            _scanning.value = false
            return
        }
        scanJob = scope.launch {
            // убираем пропавшие устройства, через 25 с прекращаем поиск
            repeat(25) {
                delay(1000)
                val now = System.currentTimeMillis()
                _devices.update { l -> l.filter { now - it.seen < 6000 } }
            }
            stopScan()
        }
    }

    @SuppressLint("MissingPermission")
    fun stopScan() {
        scanJob?.cancel()
        scanJob = null
        if (!_scanning.value) return
        try {
            app.getSystemService(BluetoothManager::class.java)?.adapter?.bluetoothLeScanner?.stopScan(scanCb)
        } catch (_: Exception) {
        }
        _scanning.value = false
    }

    fun bluetoothOn(): Boolean = app.getSystemService(BluetoothManager::class.java)?.adapter?.isEnabled == true

    /* ---------------- файл прошивки ---------------- */

    fun pickFile(uri: Uri) {
        scope.launch {
            val res = withContext(Dispatchers.IO) {
                runCatching {
                    var name = "прошивка.zip"
                    app.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
                        if (c.moveToFirst()) name = c.getString(0) ?: name
                    }
                    val f = File(app.cacheDir, "fw_picked.zip")
                    app.contentResolver.openInputStream(uri)!!.use { inp -> f.outputStream().use { inp.copyTo(it) } }
                    checkZip(f)
                    Firmware(f, name, false)
                }
            }
            res.onSuccess { _firmware.value = it; _phase.value = Phase.Idle }
                .onFailure { _phase.value = Phase.Failed(it.message ?: "Не получилось открыть файл") }
        }
    }

    /** быстрая проверка: внутри должен быть manifest.json — значит, это DFU-архив, а не обёртка из GitHub */
    private fun checkZip(f: File) {
        val names = mutableListOf<String>()
        java.util.zip.ZipFile(f).use { z -> z.entries().asSequence().forEach { names += it.name } }
        if ("manifest.json" !in names) {
            val inner = names.firstOrNull { it.endsWith(".zip") }
            if (inner != null) {
                // это обёртка из Actions — достаём внутренний архив сами
                java.util.zip.ZipFile(f).use { z ->
                    val e = z.getEntry(inner)
                    val tmp = File(f.parentFile, "fw_inner.zip")
                    z.getInputStream(e).use { inp -> tmp.outputStream().use { inp.copyTo(it) } }
                    tmp.copyTo(f, overwrite = true)
                    tmp.delete()
                }
                return
            }
            throw IllegalArgumentException("Это не файл прошивки: внутри нет manifest.json")
        }
    }

    fun downloadLatest() {
        if (_phase.value is Phase.Downloading) return
        scope.launch {
            _phase.value = Phase.Downloading(0)
            val res = withContext(Dispatchers.IO) {
                runCatching {
                    val f = File(app.cacheDir, "fw_latest.zip")
                    val conn = (URL(DL + FW_ASSET).openConnection() as HttpURLConnection).apply {
                        instanceFollowRedirects = true
                        connectTimeout = 15000
                        readTimeout = 30000
                    }
                    if (conn.responseCode != 200) throw IllegalStateException("Сервер ответил ${conn.responseCode}")
                    val total = conn.contentLengthLong
                    conn.inputStream.use { inp ->
                        f.outputStream().use { out ->
                            val buf = ByteArray(16 * 1024)
                            var done = 0L
                            while (true) {
                                val n = inp.read(buf)
                                if (n < 0) break
                                out.write(buf, 0, n)
                                done += n
                                if (total > 0) _phase.value = Phase.Downloading((done * 100 / total).toInt())
                            }
                        }
                    }
                    checkZip(f)
                    val v = _release.value?.fwVersion
                    Firmware(f, if (v != null) "Свежая прошивка v$v" else "Свежая прошивка", true)
                }
            }
            res.onSuccess { _firmware.value = it; _phase.value = Phase.Idle }
                .onFailure { _phase.value = Phase.Failed("Не скачалось: ${it.message ?: "нет сети"}") }
        }
    }

    fun refreshRelease() {
        scope.launch {
            val r = withContext(Dispatchers.IO) {
                runCatching {
                    fun get(u: String): String {
                        val c = (URL(u).openConnection() as HttpURLConnection).apply {
                            instanceFollowRedirects = true
                            connectTimeout = 10000
                            readTimeout = 10000
                            setRequestProperty("Accept", "application/vnd.github+json")
                        }
                        if (c.responseCode != 200) throw IllegalStateException("${c.responseCode}")
                        return c.inputStream.bufferedReader().use { it.readText() }
                    }
                    val json = JSONObject(get("https://api.github.com/repos/$REPO/releases/tags/latest"))
                    val assets = json.getJSONArray("assets")
                    var fwDate: String? = null
                    var hasFwVer = false
                    var hasAppVer = false
                    for (i in 0 until assets.length()) {
                        val a = assets.getJSONObject(i)
                        when (a.getString("name")) {
                            FW_ASSET -> fwDate = fmtDate(a.optString("updated_at"))
                            "fw-version.txt" -> hasFwVer = true
                            "app-version.txt" -> hasAppVer = true
                        }
                    }
                    Release(
                        fwVersion = if (hasFwVer) get(DL + "fw-version.txt").trim().toIntOrNull() else null,
                        fwDate = fwDate,
                        appVersion = if (hasAppVer) get(DL + "app-version.txt").trim().toIntOrNull() else null,
                    )
                }
            }
            r.onSuccess { _release.value = it; _releaseError.value = false }
                .onFailure { _releaseError.value = true }
        }
    }

    private fun fmtDate(iso: String?): String? = runCatching {
        DateTimeFormatter.ofPattern("d MMM, HH:mm", Locale.forLanguageTag("ru"))
            .withZone(ZoneId.systemDefault())
            .format(Instant.parse(iso))
    }.getOrNull()

    /* ---------------- прошивка ---------------- */

    fun flash(device: Device) {
        val fw = _firmware.value ?: return
        stopScan()
        _phase.value = Phase.Working("Подключаюсь к брелку…")
        val starter = DfuServiceInitiator(device.address)
            .setDeviceName(device.name)
            .setKeepBond(false)
            .setForeground(true)
            .setDisableNotification(false)
            .setPrepareDataObjectDelay(300L)
            .setPacketsReceiptNotificationsEnabled(true)
            .setPacketsReceiptNotificationsValue(10)
            .setNumberOfRetries(2)
            .setZip(fw.file.absolutePath)
        dfuController = starter.start(app, DfuService::class.java)
    }

    fun abort() {
        dfuController?.abort()
    }

    fun clearPhase() {
        if (_phase.value is Phase.Done || _phase.value is Phase.Failed) _phase.value = Phase.Idle
    }

    val busy: Boolean
        get() = _phase.value.let { it is Phase.Working || it is Phase.Uploading }
}
