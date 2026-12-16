/*
 * «Связь с приложением» — приложение «Спектра Pixl» (или сайт-пульт) через NFC.
 *
 * Брелок становится записываемой NFC-меткой со ссылкой на сайт-пульт (p.html).
 * Поднёс телефон — открылся сайт. На сайте выбираешь, что отправить, жмёшь
 * «Отправить» и подносишь телефон ещё раз: Chrome записывает команду в метку
 * (Web NFC), брелок её разбирает.
 *
 * Команды (NDEF MIME «application/x-pixl», первый байт — код):
 *   1 TEXT    — текст на экран
 *   2 IMAGE   — картинка 80x40 на экран
 *   3 CARD    — новая NFC-карточка: тип, подпись\0, a\0, b\0
 *   4 PHRASE  — новая фраза автопечати: подпись\0, текст\0
 *   5 CLEAR_CARDS, 6 CLEAR_PHRASES
 */

#include "app_link.h"

#include <stdio.h>
#include <string.h>

#include "app_nfc_magic.h"
#include "app_scheduler.h"
#include "app_timer.h"
#include "card_list_view.h"
#include "link_store.h"
#include "mini_app_launcher.h"
#include "mini_app_registry.h"
#include "mui_include.h"
#include "ndef_tag.h"
#include "nrf_pwr_mgmt.h"

#define MIME_TYPE "application/x-pixl"

enum {
    CMD_TEXT = 1,
    CMD_IMAGE = 2,
    CMD_CARD = 3,
    CMD_PHRASE = 4,
    CMD_CLEAR_CARDS = 5,
    CMD_CLEAR_PHRASES = 6,
};

typedef enum { LINK_VIEW_STATUS, LINK_VIEW_MSG } link_view_t;

typedef struct {
    mui_view_dispatcher_t *p_dispatcher;
    mui_view_t *p_status;
    mui_view_t *p_msg;
    link_cfg_t *cfg;
    uint8_t prev_nfc;
    uint8_t wave;
    uint8_t toast_ticks;
    const char *toast;
    uint16_t received;
} app_link_t;

static app_link_t *m_app = NULL;
APP_TIMER_DEF(m_link_tmr);
static bool m_tmr_created = false;

/* ------------------------------------------------------------------ */
/* Разбор записанного                                                  */
/* ------------------------------------------------------------------ */

static size_t cstr_take(const uint8_t *p, size_t remain, char *out, size_t out_size) {
    size_t n = 0;
    while (n < remain && p[n]) n++;
    size_t c = n < out_size - 1 ? n : out_size - 1;
    memcpy(out, p, c);
    out[c] = 0;
    return (n < remain) ? n + 1 : n;
}

static const char *apply_cmd(link_cfg_t *cfg, const uint8_t *pl, size_t len) {
    if (len < 1) return "Пусто";
    uint8_t cmd = pl[0];
    const uint8_t *p = pl + 1;
    size_t remain = len - 1;
    switch (cmd) {
    case CMD_TEXT: {
        size_t n = remain < sizeof(cfg->msg_text) - 1 ? remain : sizeof(cfg->msg_text) - 1;
        memcpy(cfg->msg_text, p, n);
        cfg->msg_text[n] = 0;
        cfg->msg_type = LINK_MSG_TEXT;
        return "Текст получен";
    }
    case CMD_IMAGE:
        if (remain < LINK_IMG_BYTES) return "Картинка битая";
        memcpy(cfg->msg_img, p, LINK_IMG_BYTES);
        cfg->msg_type = LINK_MSG_IMAGE;
        return "Картинка получена";
    case CMD_CARD: {
        if (remain < 2) return "Карточка битая";
        uint8_t slot = cfg->n_cards < LINK_MAX_CARDS ? cfg->n_cards : LINK_MAX_CARDS - 1;
        link_card_t *c = &cfg->cards[slot];
        memset(c, 0, sizeof(*c));
        c->type = p[0];
        if (c->type > NDEF_CARD_MSG) c->type = NDEF_CARD_URL;
        size_t k = 1;
        k += cstr_take(p + k, remain - k, c->title, sizeof(c->title));
        if (k < remain) k += cstr_take(p + k, remain - k, c->a, sizeof(c->a));
        if (k < remain) cstr_take(p + k, remain - k, c->b, sizeof(c->b));
        if (cfg->n_cards < LINK_MAX_CARDS) cfg->n_cards++;
        return "Карточка добавлена";
    }
    case CMD_PHRASE: {
        uint8_t slot = cfg->n_phrases < LINK_MAX_PHRASES ? cfg->n_phrases : LINK_MAX_PHRASES - 1;
        link_phrase_t *ph = &cfg->phrases[slot];
        memset(ph, 0, sizeof(*ph));
        size_t k = cstr_take(p, remain, ph->title, sizeof(ph->title));
        if (k < remain) cstr_take(p + k, remain - k, ph->text, sizeof(ph->text));
        if (cfg->n_phrases < LINK_MAX_PHRASES) cfg->n_phrases++;
        return "Фраза добавлена";
    }
    case CMD_CLEAR_CARDS:
        cfg->n_cards = 0;
        return "Карточки удалены";
    case CMD_CLEAR_PHRASES:
        cfg->n_phrases = 0;
        return "Фразы удалены";
    default:
        return "Не понял команду";
    }
}

/* ищем в метке NDEF-запись с нашим MIME-типом */
static const char *parse_tag(link_cfg_t *cfg, const uint8_t *tag, bool *show_msg) {
    const uint8_t *p = tag + 16; /* страница 4 */
    const uint8_t *end = tag + NDEF_TAG_SIZE - 8;
    *show_msg = false;
    while (p < end && *p == 0x00) p++; /* NULL TLV */
    if (p >= end || p[0] != 0x03) return NULL;
    size_t msg_len;
    if (p[1] == 0xFF) {
        msg_len = ((size_t)p[2] << 8) | p[3];
        p += 4;
    } else {
        msg_len = p[1];
        p += 2;
    }
    if (msg_len == 0 || p + msg_len > tag + NDEF_TAG_SIZE) return NULL;
    const uint8_t *msg_end = p + msg_len;

    while (p + 3 <= msg_end) {
        uint8_t hdr = p[0];
        uint8_t tnf = hdr & 0x07;
        bool sr = (hdr & 0x10) != 0, il = (hdr & 0x08) != 0;
        uint8_t type_len = p[1];
        size_t pay_len;
        const uint8_t *q;
        if (sr) {
            pay_len = p[2];
            q = p + 3;
        } else {
            if (p + 6 > msg_end) return NULL;
            pay_len = ((size_t)p[2] << 24) | ((size_t)p[3] << 16) | ((size_t)p[4] << 8) | p[5];
            q = p + 6;
        }
        uint8_t id_len = 0;
        if (il) id_len = *q++;
        const uint8_t *type = q;
        const uint8_t *payload = q + type_len + id_len;
        if (payload + pay_len > msg_end) return NULL;
        if (tnf == 0x02 && type_len == strlen(MIME_TYPE) && memcmp(type, MIME_TYPE, type_len) == 0) {
            const char *res = apply_cmd(cfg, payload, pay_len);
            *show_msg = (payload[0] == CMD_TEXT || payload[0] == CMD_IMAGE);
            return res;
        }
        if (hdr & 0x40) break; /* ME — последняя запись */
        p = payload + pay_len;
    }
    return NULL;
}

static void on_written(const uint8_t *tag_data) {
    app_link_t *app = m_app;
    if (!app || !app->cfg) return;
    bool show = false;
    const char *res = parse_tag(app->cfg, tag_data, &show);
    /* снова «чистая» метка со ссылкой на сайт — для следующей команды */
    nfc_magic_set_link(on_written);
    if (!res) {
        app->toast = "Запись не наша";
        app->toast_ticks = 20;
        return;
    }
    link_store_save(app->cfg);
    app->received++;
    app->toast = res;
    app->toast_ticks = 25;
    nrf_pwr_mgmt_feed();
    if (show) {
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, LINK_VIEW_MSG);
    }
    mui_update(mui());
}

/* ------------------------------------------------------------------ */
/* Экраны                                                              */
/* ------------------------------------------------------------------ */

static void draw_toast(mui_canvas_t *c, app_link_t *app) {
    if (!app->toast_ticks || !app->toast) return;
    uint8_t w = mui_canvas_get_utf8_width(c, app->toast) + 12;
    if (w > 126) w = 126;
    uint8_t x = (128 - w) / 2;
    mui_canvas_set_draw_color(c, 0);
    mui_canvas_draw_box(c, x - 1, 17, w + 2, 18);
    mui_canvas_set_draw_color(c, 1);
    mui_canvas_draw_rbox(c, x, 18, w, 16, 7);
    mui_canvas_set_draw_color(c, 0);
    mui_canvas_draw_utf8(c, x + 6, 31, app->toast);
    mui_canvas_set_draw_color(c, 1);
}

static void status_on_draw(mui_view_t *p_view, mui_canvas_t *c) {
    app_link_t *app = p_view->user_data;
    char buf[40];
    mui_canvas_set_draw_color(c, 1);
    mui_canvas_set_font(c, u8g2_font_wqy12_t_gb2312a);

    mui_canvas_draw_rbox(c, 0, 0, 128, 14, 7);
    mui_canvas_set_draw_color(c, 0);
    const char *title = "Связь с приложением";
    uint8_t w = mui_canvas_get_utf8_width(c, title);
    mui_canvas_draw_utf8(c, (128 - w) / 2, 12, title);
    mui_canvas_set_draw_color(c, 1);

    ui_draw_icon(c, 4, 17, UI_ICON_NFC, 2);
    for (uint8_t k = 0; k < 3; k++) {
        uint8_t r = (uint8_t)((app->wave + k * 5) % 15);
        uint8_t x = 38 + r;
        if (x < 54) {
            mui_canvas_draw_line(c, x, 33 - r / 2 - 4, x + 2, 33);
            mui_canvas_draw_line(c, x + 2, 33, x, 33 + r / 2 + 4);
        }
    }
    mui_canvas_draw_utf8(c, 58, 27, "Поднеси");
    mui_canvas_draw_utf8(c, 58, 40, "телефон");
    snprintf(buf, sizeof(buf), "принято: %u", app->received);
    w = mui_canvas_get_utf8_width(c, buf);
    mui_canvas_draw_utf8(c, 127 - w, 51, buf);
    draw_toast(c, app);
}

/* перенос текста по словам */
static void draw_wrapped(mui_canvas_t *c, const char *text, uint8_t y0, uint8_t line_h, uint8_t max_lines) {
    char line[64];
    const char *p = text;
    uint8_t y = y0;
    for (uint8_t ln = 0; ln < max_lines && *p; ln++) {
        size_t best = 0, i = 0;
        while (p[i]) {
            /* до конца следующего слова */
            size_t j = i;
            while (p[j] == ' ') j++;
            while (p[j] && p[j] != ' ' && p[j] != '\n') j++;
            if (j >= sizeof(line)) break;
            memcpy(line, p, j);
            line[j] = 0;
            if (mui_canvas_get_utf8_width(c, line) > 124 && best) break;
            best = j;
            i = j;
            if (p[i] == '\n') break;
        }
        if (best == 0) { /* слово длиннее строки — рубим по байтам UTF-8 */
            best = 1;
            while (p[best] && (p[best] & 0xC0) == 0x80) best++;
        }
        memcpy(line, p, best);
        line[best] = 0;
        uint8_t w = mui_canvas_get_utf8_width(c, line);
        mui_canvas_draw_utf8(c, (128 - w) / 2, y, line);
        y += line_h;
        p += best;
        while (*p == ' ' || *p == '\n') p++;
    }
}

static void msg_on_draw(mui_view_t *p_view, mui_canvas_t *c) {
    app_link_t *app = p_view->user_data;
    mui_canvas_set_draw_color(c, 1);
    mui_canvas_set_font(c, u8g2_font_wqy12_t_gb2312a);
    if (!app->cfg || app->cfg->msg_type == LINK_MSG_NONE) {
        mui_canvas_draw_utf8(c, 14, 30, "Пока ничего нет");
        return;
    }
    if (app->cfg->msg_type == LINK_MSG_IMAGE) {
        uint8_t ox = (128 - LINK_IMG_W) / 2, oy = 5;
        mui_canvas_draw_rframe(c, ox - 2, oy - 2, LINK_IMG_W + 4, LINK_IMG_H + 4, 3);
        for (int y = 0; y < LINK_IMG_H; y++) {
            for (int x = 0; x < LINK_IMG_W; x++) {
                if (app->cfg->msg_img[y * (LINK_IMG_W / 8) + (x >> 3)] & (1 << (x & 7))) {
                    mui_canvas_draw_dot(c, ox + x, oy + y);
                }
            }
        }
    } else {
        mui_canvas_draw_rframe(c, 0, 0, 128, 51, 8);
        draw_wrapped(c, app->cfg->msg_text, 14, 13, 3);
    }
    draw_toast(c, app);
}

static void status_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    app_link_t *app = p_view->user_data;
    nrf_pwr_mgmt_feed();
    if (event->key == INPUT_KEY_CENTER && event->type == INPUT_TYPE_LONG) {
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_LINK);
    } else if (event->type == INPUT_TYPE_SHORT) {
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, LINK_VIEW_MSG);
    }
}

static void msg_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    app_link_t *app = p_view->user_data;
    nrf_pwr_mgmt_feed();
    if (event->type == INPUT_TYPE_SHORT || event->type == INPUT_TYPE_LONG) {
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, LINK_VIEW_STATUS);
    }
}

static void noop(mui_view_t *p_view) {}

static void link_tick_sched(void *p_event_data, uint16_t event_size) {
    if (!m_app) return;
    m_app->wave = (m_app->wave + 1) % 15;
    if (m_app->toast_ticks) m_app->toast_ticks--;
    mui_update(mui());
}

static void link_tick(void *p_context) { app_sched_event_put(NULL, 0, link_tick_sched); }

static void app_link_on_run(mini_app_inst_t *p_app_inst) {
    app_link_t *app = mui_mem_malloc(sizeof(app_link_t));
    memset(app, 0, sizeof(app_link_t));
    p_app_inst->p_handle = app;
    m_app = app;

    app->cfg = link_store_load();
    app->prev_nfc = nfc_magic_current();

    app->p_dispatcher = mui_view_dispatcher_create();
    app->p_status = mui_view_create();
    app->p_status->user_data = app;
    app->p_status->draw_cb = status_on_draw;
    app->p_status->input_cb = status_on_input;
    app->p_status->enter_cb = noop;
    app->p_status->exit_cb = noop;
    app->p_msg = mui_view_create();
    app->p_msg->user_data = app;
    app->p_msg->draw_cb = msg_on_draw;
    app->p_msg->input_cb = msg_on_input;
    app->p_msg->enter_cb = noop;
    app->p_msg->exit_cb = noop;

    mui_view_dispatcher_add_view(app->p_dispatcher, LINK_VIEW_STATUS, app->p_status);
    mui_view_dispatcher_add_view(app->p_dispatcher, LINK_VIEW_MSG, app->p_msg);
    mui_view_dispatcher_attach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, LINK_VIEW_STATUS);

    nfc_magic_set_link(on_written);

    if (!m_tmr_created) {
        app_timer_create(&m_link_tmr, APP_TIMER_MODE_REPEATED, link_tick);
        m_tmr_created = true;
    }
    app_timer_start(m_link_tmr, APP_TIMER_TICKS(120), NULL);
}

static void app_link_on_kill(mini_app_inst_t *p_app_inst) {
    app_link_t *app = p_app_inst->p_handle;
    app_timer_stop(m_link_tmr);
    m_app = NULL;
    nfc_magic_link_done();
    nfc_magic_restore(app->prev_nfc); /* вернуть ту NFC-карточку, что была до «Связи» */

    mui_view_dispatcher_switch_to_view(app->p_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(app->p_dispatcher);
    mui_view_free(app->p_status);
    mui_view_free(app->p_msg);
    link_store_free(app->cfg);
    mui_mem_free(app);
    p_app_inst->p_handle = NULL;
}

static void app_link_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_link_info = {.id = MINI_APP_ID_LINK,
                            .name = "link",
                            .icon = 0xe1b5,
                            .deamon = false,
                            .sys = false,
                            .hibernate_enabled = false,
                            .icon_32x32 = NULL,
                            .run_cb = app_link_on_run,
                            .kill_cb = app_link_on_kill,
                            .on_event_cb = app_link_on_event};
