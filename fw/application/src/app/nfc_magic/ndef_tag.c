#include "ndef_tag.h"

#include <stdio.h>
#include <string.h>

#define NDEF_AREA_START 16                 /* страница 4 */
#define NDEF_AREA_END (130 * 4)            /* до динамических lock-битов */
#define NDEF_MAX_MSG (496 - 4 - 1) /* CC объявляет 496 байт, минус TLV-заголовок и терминатор */

/* Префиксы URI (NFC Forum URI RTD) */
static const char *const m_uri_prefixes[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:",
};

typedef struct {
    uint8_t *buf;
    size_t len;
    size_t cap;
    bool overflow;
} wbuf_t;

static void wb_put(wbuf_t *w, const void *data, size_t n) {
    if (w->len + n > w->cap) {
        w->overflow = true;
        return;
    }
    memcpy(w->buf + w->len, data, n);
    w->len += n;
}

static void wb_u8(wbuf_t *w, uint8_t v) { wb_put(w, &v, 1); }

static void wb_u16be(wbuf_t *w, uint16_t v) {
    wb_u8(w, (uint8_t)(v >> 8));
    wb_u8(w, (uint8_t)(v & 0xFF));
}

static void wb_str(wbuf_t *w, const char *s) { wb_put(w, s, strlen(s)); }

/* Один NDEF-рекорд. mb/me — первый/последний в сообщении. */
static void ndef_record(wbuf_t *w, bool mb, bool me, uint8_t tnf, const char *type, const uint8_t *payload,
                        size_t payload_len) {
    size_t type_len = strlen(type);
    bool sr = payload_len < 256;
    uint8_t hdr = tnf & 0x07;
    if (mb) hdr |= 0x80;
    if (me) hdr |= 0x40;
    if (sr) hdr |= 0x10;
    wb_u8(w, hdr);
    wb_u8(w, (uint8_t)type_len);
    if (sr) {
        wb_u8(w, (uint8_t)payload_len);
    } else {
        wb_u8(w, 0);
        wb_u8(w, 0);
        wb_u8(w, (uint8_t)(payload_len >> 8));
        wb_u8(w, (uint8_t)(payload_len & 0xFF));
    }
    wb_put(w, type, type_len);
    wb_put(w, payload, payload_len);
}

static void ndef_uri(wbuf_t *w, const char *uri, bool me) {
    static uint8_t payload[420];
    uint8_t code = 0;
    size_t best = 0;
    for (uint8_t i = 1; i < sizeof(m_uri_prefixes) / sizeof(m_uri_prefixes[0]); i++) {
        size_t pl = strlen(m_uri_prefixes[i]);
        if (pl > best && strncmp(uri, m_uri_prefixes[i], pl) == 0) {
            best = pl;
            code = i;
        }
    }
    const char *rest = uri + best;
    size_t rl = strlen(rest);
    if (rl > sizeof(payload) - 1) {
        w->overflow = true;
        return;
    }
    payload[0] = code;
    memcpy(payload + 1, rest, rl);
    ndef_record(w, true, me, 0x01, "U", payload, rl + 1);
}

static void ndef_wifi(wbuf_t *w, const char *ssid, const char *pass) {
    uint8_t cred[200];
    wbuf_t c = {.buf = cred, .len = 0, .cap = sizeof(cred)};
    bool open = (pass == NULL || pass[0] == 0);

    /* содержимое Credential */
    uint8_t inner[190];
    wbuf_t in = {.buf = inner, .len = 0, .cap = sizeof(inner)};
    wb_u16be(&in, 0x1026); /* Network Index */
    wb_u16be(&in, 1);
    wb_u8(&in, 1);
    wb_u16be(&in, 0x1045); /* SSID */
    wb_u16be(&in, (uint16_t)strlen(ssid));
    wb_str(&in, ssid);
    wb_u16be(&in, 0x1003); /* Authentication Type */
    wb_u16be(&in, 2);
    wb_u16be(&in, open ? 0x0001 : 0x0020); /* Open / WPA2-Personal */
    wb_u16be(&in, 0x100F); /* Encryption Type */
    wb_u16be(&in, 2);
    wb_u16be(&in, open ? 0x0001 : 0x0008); /* None / AES */
    wb_u16be(&in, 0x1027); /* Network Key */
    wb_u16be(&in, open ? 0 : (uint16_t)strlen(pass));
    if (!open) {
        wb_str(&in, pass);
    }
    wb_u16be(&in, 0x1020); /* MAC Address = broadcast */
    wb_u16be(&in, 6);
    for (int i = 0; i < 6; i++) {
        wb_u8(&in, 0xFF);
    }
    if (in.overflow) {
        w->overflow = true;
        return;
    }

    wb_u16be(&c, 0x100E); /* Credential */
    wb_u16be(&c, (uint16_t)in.len);
    wb_put(&c, inner, in.len);
    if (c.overflow) {
        w->overflow = true;
        return;
    }
    ndef_record(w, true, true, 0x02, "application/vnd.wfa.wsc", cred, c.len);
}

static void ndef_vcard(wbuf_t *w, const char *name, const char *phone) {
    char vc[220];
    int n = snprintf(vc, sizeof(vc), "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:%s\r\nTEL;TYPE=CELL:%s\r\nEND:VCARD\r\n", name,
                     phone ? phone : "");
    if (n < 0 || n >= (int)sizeof(vc)) {
        w->overflow = true;
        return;
    }
    ndef_record(w, true, true, 0x02, "text/vcard", (const uint8_t *)vc, (size_t)n);
}

static void ndef_app(wbuf_t *w, const char *pkg) {
    /* Android Application Record — откроет приложение или его страницу в Play */
    ndef_record(w, true, true, 0x04, "android.com:pkg", (const uint8_t *)pkg, strlen(pkg));
}

static void ndef_geo(wbuf_t *w, const char *latlon) {
    char uri[64];
    int n = snprintf(uri, sizeof(uri), "geo:%s", latlon);
    if (n < 0 || n >= (int)sizeof(uri)) {
        w->overflow = true;
        return;
    }
    ndef_uri(w, uri, true);
}

/* ссылка + текст в процентной кодировке после # */
static void ndef_msg(wbuf_t *w, const char *base, const char *text) {
    static char url[400];
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(base);
    if (n >= sizeof(url) - 1) {
        w->overflow = true;
        return;
    }
    memcpy(url, base, n);
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        unsigned char c = *p;
        bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                    c == '_' || c == '.' || c == '~';
        if (safe) {
            if (n + 1 >= sizeof(url)) { w->overflow = true; return; }
            url[n++] = (char)c;
        } else {
            if (n + 3 >= sizeof(url)) { w->overflow = true; return; }
            url[n++] = '%';
            url[n++] = hex[c >> 4];
            url[n++] = hex[c & 15];
        }
    }
    url[n] = 0;
    ndef_uri(w, url, true);
}

int ndef_tag_build(uint8_t *tag, const ndef_card_t *card, const uint8_t uid7[7]) {
    uint8_t msg[NDEF_MAX_MSG];
    wbuf_t w = {.buf = msg, .len = 0, .cap = sizeof(msg)};

    switch (card->type) {
    case NDEF_CARD_URL:
        ndef_uri(&w, card->a, true);
        break;
    case NDEF_CARD_WIFI:
        ndef_wifi(&w, card->a, card->b);
        break;
    case NDEF_CARD_CONTACT:
        ndef_vcard(&w, card->a, card->b);
        break;
    case NDEF_CARD_APP:
        ndef_app(&w, card->a);
        break;
    case NDEF_CARD_GEO:
        ndef_geo(&w, card->a);
        break;
    case NDEF_CARD_MSG:
        ndef_msg(&w, card->a, card->b);
        break;
    case NDEF_CARD_EMPTY:
    default:
        break;
    }
    if (w.overflow) {
        return -1;
    }

    memset(tag, 0, NDEF_TAG_SIZE);

    /* UID (7 байт) + BCC по ISO 14443-3 */
    tag[0] = uid7[0];
    tag[1] = uid7[1];
    tag[2] = uid7[2];
    tag[3] = 0x88 ^ uid7[0] ^ uid7[1] ^ uid7[2];
    tag[4] = uid7[3];
    tag[5] = uid7[4];
    tag[6] = uid7[5];
    tag[7] = uid7[6];
    tag[8] = uid7[3] ^ uid7[4] ^ uid7[5] ^ uid7[6];
    tag[9] = 0x48; /* internal */
    tag[10] = 0x00; /* static lock */
    tag[11] = 0x00;
    /* Capability Container: NDEF 1.0, 496 байт, чтение/запись */
    tag[12] = 0xE1;
    tag[13] = 0x10;
    tag[14] = 0x3E;
    tag[15] = 0x00;

    /* NDEF TLV */
    size_t p = NDEF_AREA_START;
    tag[p++] = 0x03;
    if (w.len < 0xFF) {
        tag[p++] = (uint8_t)w.len;
    } else {
        tag[p++] = 0xFF;
        tag[p++] = (uint8_t)(w.len >> 8);
        tag[p++] = (uint8_t)(w.len & 0xFF);
    }
    memcpy(&tag[p], msg, w.len);
    p += w.len;
    tag[p] = 0xFE; /* Terminator TLV */

    /* конфигурационные страницы NTAG215 */
    tag[130 * 4 + 3] = 0xBD; /* dynamic lock + RFUI */
    tag[131 * 4 + 0] = 0x04; /* CFG0: MIRROR */
    tag[131 * 4 + 3] = 0xFF; /* AUTH0: пароль выключен */
    tag[132 * 4 + 0] = 0x00; /* CFG1: ACCESS */
    tag[133 * 4 + 0] = 0xFF; /* PWD */
    tag[133 * 4 + 1] = 0xFF;
    tag[133 * 4 + 2] = 0xFF;
    tag[133 * 4 + 3] = 0xFF;

    return (int)w.len;
}
