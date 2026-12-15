/*
 * «NFC-магия» — Allmiibo притворяется NFC-меткой с полезной начинкой.
 * Поднёс телефон — открылась ссылка / подключился Wi-Fi / сохранился контакт / запустилось приложение.
 * Выбранная карточка остаётся активной даже после выхода и во сне:
 * поле NFC телефона само будит устройство.
 */

#include "app_nfc_magic.h"

#include <stdio.h>
#include <string.h>

#include "app_scheduler.h"
#include "app_timer.h"
#include "card_list_view.h"
#include "mini_app_launcher.h"
#include "mini_app_registry.h"
#include "mui_include.h"
#include "nrf_pwr_mgmt.h"
#include "ntag_emu.h"
#include "utils2.h"

#include "link_store.h"
#include "ndef_tag.h"
#include "nfc_cards_config.h"

#define MARKER "PIXLNDEF"
#define MARKER_LEN 8
#define INDEX_EMPTY 0xFE

/* разворачиваем конфиг в массив */
#define NFC_URL(t, url) {NDEF_CARD_URL, t, url, NULL},
#define NFC_WIFI(t, ssid, pass) {NDEF_CARD_WIFI, t, ssid, pass},
#define NFC_CONTACT(t, name, phone) {NDEF_CARD_CONTACT, t, name, phone},
#define NFC_APP(t, pkg) {NDEF_CARD_APP, t, pkg, NULL},
#define NFC_GEO(t, latlon) {NDEF_CARD_GEO, t, latlon, NULL},
static const ndef_card_t m_cards[] = {NFC_CARDS};
#undef NFC_URL
#undef NFC_WIFI
#undef NFC_CONTACT
#undef NFC_APP
#undef NFC_GEO

#define ROULETTE_URL(url) {NDEF_CARD_URL, "Рулетка", url, NULL},
#define ROULETTE_MSG(text) {NDEF_CARD_MSG, "Рулетка", NFC_PAGES_BASE "r.html#", text},
static const ndef_card_t m_roulette[] = {NFC_ROULETTE};
#undef ROULETTE_URL
#undef ROULETTE_MSG

#define CARD_COUNT (sizeof(m_cards) / sizeof(m_cards[0]))
#define ROULETTE_COUNT (sizeof(m_roulette) / sizeof(m_roulette[0]))
#define ITEM_OFF 0xF0
#define ITEM_BACK 0xF1
#define ITEM_ROULETTE 0xF2

#define INDEX_ROULETTE 0xFD
#define INDEX_CUSTOM 0xFC
#define INDEX_LINK 0xFB
#define INDEX_USER0 0x80 /* 0x80.. — карточки, присланные с сайта */
#define ITEM_USER0 0xE0

/* своя ссылка (например, рисунок) */
static char m_custom_url[300];
static const char *m_custom_title = "Рисунок";

typedef enum { NFCM_VIEW_LIST, NFCM_VIEW_BEAM } nfcm_view_t;

typedef struct {
    mui_view_dispatcher_t *p_dispatcher;
    card_list_view_t *p_list;
    mui_view_t *p_beam;
    uint8_t active;     /* индекс активной карточки */
    uint16_t reads;     /* сколько раз считали */
    uint8_t wave;       /* кадр анимации волн */
    uint8_t read_flash; /* вспышка «Считано!» */
    bool build_error;
    link_cfg_t *cfg;    /* карточки, присланные с сайта */
} app_nfcm_t;

static app_nfcm_t *m_app = NULL;
APP_TIMER_DEF(m_nfcm_tmr);
static bool m_tmr_created = false;

/* ------------------------------------------------------------------ */

static uint8_t card_icon(ndef_card_type_t t) {
    switch (t) {
    case NDEF_CARD_URL: return UI_ICON_LINK;
    case NDEF_CARD_WIFI: return UI_ICON_WIFI;
    case NDEF_CARD_CONTACT: return UI_ICON_CONTACT;
    case NDEF_CARD_APP: return UI_ICON_STAR;
    case NDEF_CARD_GEO: return UI_ICON_RADAR;
    default: return UI_ICON_NFC;
    }
}

static const char *card_kind(ndef_card_type_t t) {
    switch (t) {
    case NDEF_CARD_URL: return "ссылка";
    case NDEF_CARD_WIFI: return "Wi-Fi";
    case NDEF_CARD_CONTACT: return "контакт";
    case NDEF_CARD_APP: return "приложение";
    case NDEF_CARD_GEO: return "карта";
    case NDEF_CARD_MSG: return "сюрприз";
    default: return "пусто";
    }
}

static uint8_t current_index(void) {
    ntag_t *tag = ntag_emu_get_current_tag();
    if (memcmp(tag->notes, MARKER, MARKER_LEN) == 0) {
        return tag->notes[MARKER_LEN];
    }
    return 0xFF;
}

static bool build_and_set_rw(const ndef_card_t *card, uint8_t index, uint8_t extra, bool writable) {
    ntag_t *tag = ntag_emu_get_current_tag();
    uint8_t uid[7];
    uint8_t dev[8];
    utils_get_device_id(dev);
    uid[0] = 0x04; /* NXP */
    memcpy(&uid[1], dev, 6);

    if (ndef_tag_build(tag->data, card, uid) < 0) {
        return false;
    }
    tag->type = NTAG_215;
    tag->read_only = !writable;
    memset(tag->notes, 0, sizeof(tag->notes));
    memcpy(tag->notes, MARKER, MARKER_LEN);
    tag->notes[MARKER_LEN] = index;
    tag->notes[MARKER_LEN + 1] = extra;
    ntag_emu_set_tag(tag);
    return true;
}

static bool build_and_set(const ndef_card_t *card, uint8_t index, uint8_t extra) {
    return build_and_set_rw(card, index, extra, false);
}

static bool activate(uint8_t index) {
    static const ndef_card_t empty = {NDEF_CARD_EMPTY, "", NULL, NULL};
    const ndef_card_t *card = (index < CARD_COUNT) ? &m_cards[index] : &empty;
    return build_and_set(card, (index < CARD_COUNT) ? index : INDEX_EMPTY, 0);
}

/* следующий случайный пункт рулетки (не повторяет предыдущий) */
static bool roulette_next(void) {
    ntag_t *tag = ntag_emu_get_current_tag();
    uint8_t last = (current_index() == INDEX_ROULETTE) ? tag->notes[MARKER_LEN + 1] : 0xFF;
    uint32_t r = app_timer_cnt_get();
    r ^= r >> 7;
    r *= 2654435761u;
    uint8_t next = (uint8_t)((r >> 16) % ROULETTE_COUNT);
    if (ROULETTE_COUNT > 1 && next == last) {
        next = (uint8_t)((next + 1 + (r & 3)) % ROULETTE_COUNT);
        if (next == last) {
            next = (uint8_t)((next + 1) % ROULETTE_COUNT);
        }
    }
    return build_and_set(&m_roulette[next], INDEX_ROULETTE, next);
}

bool nfc_magic_set_url(const char *title, const char *url) {
    strncpy(m_custom_url, url, sizeof(m_custom_url) - 1);
    m_custom_url[sizeof(m_custom_url) - 1] = 0;
    m_custom_title = title;
    ndef_card_t card = {NDEF_CARD_URL, title, m_custom_url, NULL};
    return build_and_set(&card, INDEX_CUSTOM, 0);
}

static void nfcm_on_tag_event(ntag_event_type_t type, void *context, ntag_t *tag);

/* ---------- API для «Связи» и присланных карточек ---------- */

static nfc_magic_write_cb_t m_write_cb = NULL;

uint8_t nfc_magic_current(void) { return current_index(); }

bool nfc_magic_restore(uint8_t index) {
    if (index == INDEX_ROULETTE) return roulette_next();
    if (index < CARD_COUNT || index == INDEX_EMPTY) return activate(index);
    if (index >= INDEX_USER0 && index < INDEX_USER0 + LINK_MAX_CARDS) {
        link_cfg_t *cfg = link_store_load();
        bool ok = false;
        uint8_t i = (uint8_t)(index - INDEX_USER0);
        if (cfg && i < cfg->n_cards) {
            ndef_card_t card = {(ndef_card_type_t)cfg->cards[i].type, cfg->cards[i].title, cfg->cards[i].a, cfg->cards[i].b};
            ok = build_and_set(&card, index, 0);
        }
        link_store_free(cfg);
        if (ok) return true;
    }
    return activate(INDEX_EMPTY);
}

bool nfc_magic_set_link(nfc_magic_write_cb_t cb) {
    m_write_cb = cb;
    ndef_card_t card = {NDEF_CARD_URL, "Связь", NFC_PAGES_BASE "p.html", NULL};
    return build_and_set_rw(&card, INDEX_LINK, 0, true); /* метку можно перезаписать с сайта */
}

void nfc_magic_link_done(void) { m_write_cb = NULL; }

void nfc_magic_boot_default(void) {
    if (current_index() == 0xFF) {
        /* осталась амибо-метка от старой прошивки — затираем пустой NDEF-меткой */
        activate(INDEX_EMPTY);
    }
    /* обработчик считываний живёт всегда — рулетка крутится даже во сне */
    ntag_emu_set_update_cb(nfcm_on_tag_event, NULL);
}

/* ------------------------------------------------------------------ */

static void nfcm_on_tag_event(ntag_event_type_t type, void *context, ntag_t *tag) {
    if (type == NTAG_EVENT_TYPE_READ && current_index() == INDEX_ROULETTE) {
        roulette_next(); /* следующий телефон получит другое */
    }
    if (type == NTAG_EVENT_TYPE_WRITTEN && current_index() == INDEX_LINK && m_write_cb) {
        m_write_cb(tag->data); /* сайт что-то записал — разбираем */
    }
    if (m_app && type == NTAG_EVENT_TYPE_READ) {
        m_app->reads++;
        m_app->read_flash = 8;
        nrf_pwr_mgmt_feed();
        mui_update(mui());
    }
}

static void list_fill(app_nfcm_t *app) {
    card_list_view_t *l = app->p_list;
    uint8_t cur = current_index();
    card_list_view_clear(l);
    for (uint8_t i = 0; i < CARD_COUNT && i < CARD_LIST_MAX_ITEMS - 3; i++) {
        card_list_view_add(l, card_icon(m_cards[i].type), m_cards[i].title, (i == cur) ? "вкл" : NULL, i);
    }
    if (app->cfg) {
        for (uint8_t i = 0; i < app->cfg->n_cards && l->count < CARD_LIST_MAX_ITEMS - 3; i++) {
            card_list_view_add(l, card_icon((ndef_card_type_t)app->cfg->cards[i].type), app->cfg->cards[i].title,
                               (cur == INDEX_USER0 + i) ? "вкл" : NULL, ITEM_USER0 + i);
        }
    }
    card_list_view_add(l, UI_ICON_STAR, "Рулетка", (cur == INDEX_ROULETTE) ? "вкл" : NULL, ITEM_ROULETTE);
    card_list_view_add(l, UI_ICON_OFF, "Выключить", (cur == INDEX_EMPTY) ? "вкл" : NULL, ITEM_OFF);
    card_list_view_add(l, UI_ICON_BACK, "Назад", NULL, ITEM_BACK);
    if (cur < CARD_COUNT) {
        card_list_view_set_focus(l, cur);
    }
}

static void list_on_event(card_list_event_t event, card_list_view_t *p_list) {
    app_nfcm_t *app = p_list->user_data;
    uint32_t data = card_list_view_get_data(p_list);

    if (event == CARD_LIST_EVENT_BACK || data == ITEM_BACK) {
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_NFC_MAGIC);
        return;
    }
    if (data == ITEM_OFF) {
        uint8_t f = card_list_view_get_focus(p_list);
        activate(INDEX_EMPTY);
        list_fill(app);
        card_list_view_set_focus(p_list, f);
        return;
    }
    if (data == ITEM_ROULETTE) {
        app->build_error = !roulette_next();
        app->active = INDEX_ROULETTE;
    } else if (data >= ITEM_USER0 && data < ITEM_USER0 + LINK_MAX_CARDS && app->cfg) {
        uint8_t i = (uint8_t)(data - ITEM_USER0);
        link_card_t *c = &app->cfg->cards[i];
        ndef_card_t card = {(ndef_card_type_t)c->type, c->title, c->a, c->b};
        app->build_error = !build_and_set(&card, INDEX_USER0 + i, 0);
        app->active = INDEX_USER0 + i;
    } else {
        app->build_error = !activate((uint8_t)data);
        app->active = (uint8_t)data;
    }
    app->reads = 0;
    app->read_flash = 0;
    list_fill(app);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, NFCM_VIEW_BEAM);
}

/* ------------------------------------------------------------------ */

static void beam_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_nfcm_t *app = p_view->user_data;
    ndef_card_t shown = {NDEF_CARD_EMPTY, "NFC", NULL, NULL};
    const ndef_card_t *card = &shown;
    if (app->active < CARD_COUNT) {
        card = &m_cards[app->active];
    } else if (app->active == INDEX_ROULETTE) {
        shown.title = "Рулетка";
        shown.type = NDEF_CARD_MSG;
    } else if (app->active == INDEX_CUSTOM) {
        shown.title = m_custom_title;
        shown.type = NDEF_CARD_URL;
    } else if (app->active >= INDEX_USER0 && app->active < INDEX_USER0 + LINK_MAX_CARDS && app->cfg) {
        link_card_t *c = &app->cfg->cards[app->active - INDEX_USER0];
        shown.title = c->title;
        shown.type = (ndef_card_type_t)c->type;
    }
    char buf[48];

    mui_canvas_set_draw_color(p_canvas, 1);
    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);

    /* иконка NFC + расходящиеся волны */
    ui_draw_icon(p_canvas, 4, 17, UI_ICON_NFC, 2);
    for (uint8_t k = 0; k < 3; k++) {
        uint8_t r = (uint8_t)((app->wave + k * 5) % 15);
        uint8_t x = 38 + r;
        if (x < 54) {
            mui_canvas_draw_line(p_canvas, x, 33 - r / 2 - 4, x + 2, 33);
            mui_canvas_draw_line(p_canvas, x + 2, 33, x, 33 + r / 2 + 4);
        }
    }

    /* заголовок-капсула */
    mui_canvas_draw_rbox(p_canvas, 0, 0, 128, 14, 7);
    mui_canvas_set_draw_color(p_canvas, 0);
    uint8_t w = mui_canvas_get_utf8_width(p_canvas, card->title);
    mui_canvas_draw_utf8(p_canvas, (128 - w) / 2, 12, card->title);
    mui_canvas_set_draw_color(p_canvas, 1);

    if (app->build_error) {
        mui_canvas_draw_utf8(p_canvas, 58, 28, "Не влезло!");
        mui_canvas_draw_utf8(p_canvas, 58, 42, "сократи");
        return;
    }

    if (app->read_flash) {
        mui_canvas_draw_rbox(p_canvas, 58, 18, 68, 16, 7);
        mui_canvas_set_draw_color(p_canvas, 0);
        mui_canvas_draw_utf8(p_canvas, 64, 31, "Считано!");
        mui_canvas_set_draw_color(p_canvas, 1);
    } else {
        mui_canvas_draw_utf8(p_canvas, 60, 28, "Поднеси");
        mui_canvas_draw_utf8(p_canvas, 60, 41, "телефон");
    }
    snprintf(buf, sizeof(buf), "%s · %u", card_kind(card->type), app->reads);
    w = mui_canvas_get_utf8_width(p_canvas, buf);
    mui_canvas_draw_utf8(p_canvas, 127 - w, 51, buf);
}

static void beam_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    app_nfcm_t *app = p_view->user_data;
    nrf_pwr_mgmt_feed();
    if ((event->type == INPUT_TYPE_LONG && event->key == INPUT_KEY_CENTER) ||
        (event->type == INPUT_TYPE_SHORT && event->key != INPUT_KEY_CENTER)) {
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, NFCM_VIEW_LIST);
    }
}

static void beam_on_enter(mui_view_t *p_view) {}
static void beam_on_exit(mui_view_t *p_view) {}

/* ------------------------------------------------------------------ */

static void nfcm_tick_sched(void *p_event_data, uint16_t event_size) {
    if (!m_app) {
        return;
    }
    m_app->wave = (m_app->wave + 1) % 15;
    if (m_app->read_flash) {
        m_app->read_flash--;
    }
    mui_update(mui());
}

static void nfcm_tick(void *p_context) { app_sched_event_put(NULL, 0, nfcm_tick_sched); }

static void app_nfcm_on_run(mini_app_inst_t *p_app_inst) {
    app_nfcm_t *app = mui_mem_malloc(sizeof(app_nfcm_t));
    memset(app, 0, sizeof(app_nfcm_t));
    p_app_inst->p_handle = app;
    m_app = app;

    app->p_dispatcher = mui_view_dispatcher_create();
    app->p_list = card_list_view_create();
    card_list_view_set_user_data(app->p_list, app);
    card_list_view_set_event_cb(app->p_list, list_on_event);

    app->p_beam = mui_view_create();
    app->p_beam->user_data = app;
    app->p_beam->draw_cb = beam_on_draw;
    app->p_beam->input_cb = beam_on_input;
    app->p_beam->enter_cb = beam_on_enter;
    app->p_beam->exit_cb = beam_on_exit;

    mui_view_dispatcher_add_view(app->p_dispatcher, NFCM_VIEW_LIST, card_list_view_get_view(app->p_list));
    mui_view_dispatcher_add_view(app->p_dispatcher, NFCM_VIEW_BEAM, app->p_beam);
    mui_view_dispatcher_attach(app->p_dispatcher, MUI_LAYER_WINDOW);

    app->cfg = link_store_load();
    list_fill(app);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, NFCM_VIEW_LIST);

    if (!m_tmr_created) {
        app_timer_create(&m_nfcm_tmr, APP_TIMER_MODE_REPEATED, nfcm_tick);
        m_tmr_created = true;
    }
    app_timer_start(m_nfcm_tmr, APP_TIMER_TICKS(120), NULL);
}

static void app_nfcm_on_kill(mini_app_inst_t *p_app_inst) {
    app_nfcm_t *app = p_app_inst->p_handle;

    app_timer_stop(m_nfcm_tmr);
    m_app = NULL;

    mui_view_dispatcher_switch_to_view(app->p_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(app->p_dispatcher);
    card_list_view_free(app->p_list);
    mui_view_free(app->p_beam);
    link_store_free(app->cfg);
    mui_mem_free(app);
    p_app_inst->p_handle = NULL;
}

static void app_nfcm_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_nfc_magic_info = {.id = MINI_APP_ID_NFC_MAGIC,
                                 .name = "nfc magic",
                                 .icon = 0xe1b5,
                                 .deamon = false,
                                 .sys = false,
                                 .hibernate_enabled = false,
                                 .icon_32x32 = NULL,
                                 .run_cb = app_nfcm_on_run,
                                 .kill_cb = app_nfcm_on_kill,
                                 .on_event_cb = app_nfcm_on_event};
