package dev.spectra.pixl.nfc

import android.app.Activity
import android.nfc.NdefMessage
import android.nfc.NdefRecord
import android.nfc.NfcAdapter
import android.nfc.Tag
import android.nfc.tech.Ndef
import android.os.Bundle
import dev.spectra.pixl.data.PixlCommands
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

/**
 * Работа с брелком по NFC. Пока приложение на экране, телефон в режиме считывателя:
 * браузер не выскакивает, а мы сами решаем — прочитать, что сейчас на брелке, или записать команду.
 */
class NfcController {

    sealed interface SendState {
        data object Idle : SendState
        data object Waiting : SendState
        data object Writing : SendState
        data class Done(val what: String) : SendState
        data class Failed(val reason: String) : SendState
    }

    data class Seen(val summary: String, val linkMode: Boolean, val at: Long = System.currentTimeMillis())

    private val _send = MutableStateFlow<SendState>(SendState.Idle)
    val send: StateFlow<SendState> = _send.asStateFlow()

    private val _seen = MutableStateFlow<Seen?>(null)
    val seen: StateFlow<Seen?> = _seen.asStateFlow()

    private val _available = MutableStateFlow(true)
    val available: StateFlow<Boolean> = _available.asStateFlow()

    private val _enabled = MutableStateFlow(true)
    val enabled: StateFlow<Boolean> = _enabled.asStateFlow()

    @Volatile private var pending: Pair<PixlCommands.Command, String>? = null
    private var adapter: NfcAdapter? = null

    fun attach(activity: Activity) {
        adapter = NfcAdapter.getDefaultAdapter(activity)
        _available.value = adapter != null
        _enabled.value = adapter?.isEnabled == true
    }

    fun resume(activity: Activity) {
        val a = adapter ?: return
        _enabled.value = a.isEnabled
        if (!a.isEnabled) return
        val opts = Bundle().apply { putInt(NfcAdapter.EXTRA_READER_PRESENCE_CHECK_DELAY, 250) }
        a.enableReaderMode(
            activity,
            { tag -> onTag(tag) },
            NfcAdapter.FLAG_READER_NFC_A or NfcAdapter.FLAG_READER_NO_PLATFORM_SOUNDS,
            opts
        )
    }

    fun pause(activity: Activity) {
        try {
            adapter?.disableReaderMode(activity)
        } catch (_: Exception) {
        }
    }

    /** подготовить команду: запишется при следующем касании брелка */
    fun arm(cmd: PixlCommands.Command, what: String) {
        pending = cmd to what
        _send.value = SendState.Waiting
    }

    fun cancel() {
        pending = null
        _send.value = SendState.Idle
    }

    fun reset() {
        if (pending == null) _send.value = SendState.Idle
    }

    /** брелок открыл приложение сам (ссылка связи) — считаем, что он в режиме связи */
    fun noteLinkIntent() {
        _seen.value = Seen("Брелок в режиме связи", linkMode = true)
    }

    private fun onTag(tag: Tag) {
        val job = pending
        val ndef = Ndef.get(tag)
        if (ndef == null) {
            if (job != null) _send.value = SendState.Failed("Это не брелок или метка без NDEF")
            return
        }
        try {
            ndef.connect()
            if (job != null) {
                _send.value = SendState.Writing
                if (!ndef.isWritable) {
                    _send.value = SendState.Failed("Брелок не принимает запись. Открой на нём «Связь с сайтом»")
                    return
                }
                val rec = NdefRecord.createMime(PixlCommands.MIME, job.first.payload)
                val msg = NdefMessage(arrayOf(rec))
                if (msg.byteArrayLength > ndef.maxSize) {
                    _send.value = SendState.Failed("Слишком много данных для брелка")
                    return
                }
                ndef.writeNdefMessage(msg)
                pending = null
                _send.value = SendState.Done(job.second)
                _seen.value = Seen("Принял: ${job.second}", linkMode = true)
            } else {
                val msg = ndef.cachedNdefMessage ?: ndef.ndefMessage
                _seen.value = describe(msg, ndef.isWritable)
            }
        } catch (e: Exception) {
            if (job != null) {
                _send.value = SendState.Failed("Связь сорвалась. Держи телефон у брелка подольше")
            }
        } finally {
            try {
                ndef.close()
            } catch (_: Exception) {
            }
        }
    }

    private fun describe(msg: NdefMessage?, writable: Boolean): Seen {
        val rec = msg?.records?.firstOrNull() ?: return Seen("Брелок пустой", false)
        val uri = rec.toUri()?.toString()
        if (uri != null) {
            if (uri.contains("pixl.js/p.html")) return Seen("Брелок в режиме связи", linkMode = writable)
            if (uri.contains("pixl.js/r.html") || uri.contains("pixl.js/d.html")) return Seen("На брелке: сообщение", false)
            if (uri.startsWith("tel:")) return Seen("На брелке: номер ${uri.removePrefix("tel:")}", false)
            if (uri.startsWith("geo:")) return Seen("На брелке: геоточка", false)
            return Seen("На брелке: ${uri.removePrefix("https://").removePrefix("http://").take(40)}", false)
        }
        val type = String(rec.type, Charsets.US_ASCII)
        return when {
            type == "application/vnd.wfa.wsc" -> Seen("На брелке: Wi-Fi", false)
            type.startsWith("text/vcard", true) || type.startsWith("text/x-vcard", true) -> Seen("На брелке: визитка", false)
            type == "android.com:pkg" -> Seen("На брелке: запуск приложения", false)
            else -> Seen("На брелке: ${type.ifBlank { "данные" }}", false)
        }
    }
}
