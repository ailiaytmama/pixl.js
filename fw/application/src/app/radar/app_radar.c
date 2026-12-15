/*
 * «Радар».
 *  Трекеры — ищет в эфире AirTag/Find My, Samsung SmartTag, Tile и метки Google Find Hub,
 *            показывает их силу сигнала: ходишь с устройством и ищешь «горячо-холодно».
 *  Эфир    — анализатор спектра 2.4 ГГц (Wi-Fi каналы 1/6/11, Bluetooth).
 *
 * Для этого выключается штатный Bluetooth-стек, поэтому при выходе устройство
 * перезагружается (пара секунд, NFC-карточка сохраняется).
 */

#include "app_radar.h"

#include <stdio.h>
#include <string.h>

#include "app_scheduler.h"
#include "app_timer.h"
#include "bsp.h"
#include "nrf.h"
#include "cache.h"
#include "card_list_view.h"
#include "mini_app_launcher.h"
#include "mini_app_registry.h"
#include "mui_include.h"
#include "nrf_delay.h"
#include "nrf_pwr_mgmt.h"
#include "ntag_emu.h"

#include "radio_raw.h"

extern const uint8_t u8g2_font_likeminecraft_te[];

typedef enum { RADAR_VIEW_MENU, RADAR_VIEW_TRACKERS, RADAR_VIEW_SPECTRUM, RADAR_VIEW_CROWD } radar_view_t;

/* категории для «Сканера толпы» */
typedef enum {
    CROWD_PHONE,
    CROWD_BUDS,
    CROWD_WATCH,
    CROWD_PC,
    CROWD_TRACKER,
    CROWD_OTHER,
    CROWD_COUNT,
} crowd_cat_t;

static const char *const m_crowd_names[CROWD_COUNT] = {"Айфоны", "Наушники", "Часы", "Компы", "Трекеры", "Другое"};

typedef enum {
    TR_AIRTAG,
    TR_SMARTTAG,
    TR_TILE,
    TR_GOOGLE,
    TR_KIND_COUNT,
} tracker_kind_t;

static const char *const m_kind_names[TR_KIND_COUNT] = {"AirTag/FindMy", "SmartTag", "Tile", "Google метка"};

#define MAX_TRACKERS 12
#define MAX_SEEN 48
#define TRACKER_TIMEOUT_TICKS 40 /* ~10 с при обновлении 4 раза в секунду */

typedef struct {
    uint8_t addr[6];
    uint8_t kind;
    int8_t rssi;     /* сглаженный */
    uint8_t age;     /* тиков с последнего пакета */
    bool used;
} tracker_t;

typedef struct {
    uint8_t addr[6];
    uint8_t age;
    uint8_t cat;
    bool used;
} seen_t;

#define SPEC_BINS 81

typedef struct {
    mui_view_dispatcher_t *p_dispatcher;
    card_list_view_t *p_menu;
    mui_view_t *p_trackers;
    mui_view_t *p_spectrum;
    mui_view_t *p_crowd;
    radar_view_t view;
    bool radio_failed;

    tracker_t trackers[MAX_TRACKERS];
    seen_t seen[MAX_SEEN];
    uint8_t adv_channel;
    uint8_t selected; /* выбранный трекер для «горячо-холодно» */

    uint8_t spec_now[SPEC_BINS];  /* текущий уровень, 0..60 */
    uint8_t spec_peak[SPEC_BINS]; /* пиковые точки */
    uint16_t frame;
} app_radar_t;

static app_radar_t *m_app = NULL;
static bool m_radio_used = false;
APP_TIMER_DEF(m_radar_tmr);
static bool m_tmr_created = false;

/* ------------------------------------------------------------------ */
/* Разбор рекламных пакетов                                            */
/* ------------------------------------------------------------------ */

static int8_t classify(const uint8_t *pdu, uint8_t total_len) {
    uint8_t type = pdu[0] & 0x0F;
    if (type != 0 && type != 2 && type != 6) { /* ADV_IND, ADV_NONCONN_IND, ADV_SCAN_IND */
        return -1;
    }
    uint8_t len = pdu[1];
    const uint8_t *ad = &pdu[2 + 6]; /* после AdvA */
    int16_t remain = (int16_t)len - 6;

    while (remain >= 2) {
        uint8_t l = ad[0];
        if (l == 0 || l + 1 > remain) {
            break;
        }
        uint8_t t = ad[1];
        const uint8_t *d = &ad[2];
        uint8_t dl = l - 1;

        if (t == 0xFF && dl >= 3 && d[0] == 0x4C && d[1] == 0x00 && d[2] == 0x12) {
            return TR_AIRTAG; /* Apple Find My (offline finding) */
        }
        if (t == 0x16 && dl >= 2) {
            uint16_t uuid = d[0] | (d[1] << 8);
            if (uuid == 0xFD5A) return TR_SMARTTAG;
            if (uuid == 0xFEED || uuid == 0xFEEC) return TR_TILE;
            if (uuid == 0xFEAA && dl >= 3 && (d[2] == 0x40 || d[2] == 0x41)) return TR_GOOGLE;
        }
        if ((t == 0x02 || t == 0x03) && dl >= 2) {
            for (uint8_t i = 0; i + 1 < dl; i += 2) {
                uint16_t uuid = d[i] | (d[i + 1] << 8);
                if (uuid == 0xFEED || uuid == 0xFEEC) return TR_TILE;
                if (uuid == 0xFD5A) return TR_SMARTTAG;
            }
        }
        ad += l + 1;
        remain -= l + 1;
    }
    return -2; /* обычное устройство */
}

/* что за устройство: по рекламе Apple Continuity, Fast Pair, Appearance и т.п. */
static uint8_t classify_crowd(const uint8_t *pdu, int8_t tracker_kind) {
    if (tracker_kind >= 0) {
        return CROWD_TRACKER;
    }
    uint8_t len = pdu[1];
    const uint8_t *ad = &pdu[2 + 6];
    int16_t remain = (int16_t)len - 6;
    uint8_t cat = CROWD_OTHER;

    while (remain >= 2) {
        uint8_t l = ad[0];
        if (l == 0 || l + 1 > remain) {
            break;
        }
        uint8_t t = ad[1];
        const uint8_t *d = &ad[2];
        uint8_t dl = l - 1;

        if (t == 0xFF && dl >= 3) {
            uint16_t company = d[0] | (d[1] << 8);
            if (company == 0x004C) {
                uint8_t at = d[2]; /* тип сообщения Apple */
                if (at == 0x07) return CROWD_BUDS;              /* AirPods / Beats */
                if (at == 0x10 || at == 0x0C || at == 0x0F) return CROWD_PHONE; /* айфон/айпад/мак рядом */
            } else if (company == 0x0006) {
                return CROWD_PC; /* Windows (Swift Pair / CDP) */
            } else if (company == 0x0087 || company == 0x0157) {
                return CROWD_WATCH; /* Garmin, Huami/Amazfit */
            }
        }
        if (t == 0x16 && dl >= 2) {
            uint16_t uuid = d[0] | (d[1] << 8);
            if (uuid == 0xFE2C) cat = CROWD_BUDS; /* Google Fast Pair — обычно наушники */
        }
        if (t == 0x19 && dl >= 2) {
            uint16_t app = d[0] | (d[1] << 8);
            uint8_t category = (uint8_t)(app >> 6);
            if (category == 0x01) return CROWD_PHONE;
            if (category == 0x02) return CROWD_PC;
            if (category == 0x03) return CROWD_WATCH;
            if (category == 0x25 || app == 0x0941) return CROWD_BUDS;
        }
        ad += l + 1;
        remain -= l + 1;
    }
    return cat;
}

static void on_adv(const uint8_t *pdu, uint8_t total_len, int8_t rssi) {
    app_radar_t *app = m_app;
    if (!app) {
        return;
    }
    const uint8_t *addr = &pdu[2];
    int8_t kind = classify(pdu, total_len);
    if (kind == -1) {
        return;
    }

    /* все устройства вокруг — для счётчика */
    int free_seen = -1;
    bool found = false;
    for (int i = 0; i < MAX_SEEN; i++) {
        if (app->seen[i].used && memcmp(app->seen[i].addr, addr, 6) == 0) {
            app->seen[i].age = 0;
            found = true;
            break;
        }
        if (!app->seen[i].used && free_seen < 0) {
            free_seen = i;
        }
    }
    if (!found && free_seen >= 0) {
        app->seen[free_seen].used = true;
        app->seen[free_seen].age = 0;
        app->seen[free_seen].cat = classify_crowd(pdu, kind);
        memcpy(app->seen[free_seen].addr, addr, 6);
    }

    if (kind < 0) {
        return;
    }

    int free_tr = -1;
    for (int i = 0; i < MAX_TRACKERS; i++) {
        tracker_t *t = &app->trackers[i];
        if (t->used && memcmp(t->addr, addr, 6) == 0) {
            t->rssi = (int8_t)((t->rssi * 3 + rssi) / 4);
            t->age = 0;
            return;
        }
        if (!t->used && free_tr < 0) {
            free_tr = i;
        }
    }
    if (free_tr >= 0) {
        tracker_t *t = &app->trackers[free_tr];
        t->used = true;
        t->kind = (uint8_t)kind;
        t->rssi = rssi;
        t->age = 0;
        memcpy(t->addr, addr, 6);
    }
}

static uint8_t tracker_count(app_radar_t *app) {
    uint8_t n = 0;
    for (int i = 0; i < MAX_TRACKERS; i++) {
        if (app->trackers[i].used) n++;
    }
    return n;
}

static uint8_t seen_count(app_radar_t *app) {
    uint8_t n = 0;
    for (int i = 0; i < MAX_SEEN; i++) {
        if (app->seen[i].used) n++;
    }
    return n;
}

/* отсортированные индексы трекеров по силе сигнала */
static uint8_t sorted_trackers(app_radar_t *app, uint8_t *out) {
    uint8_t n = 0;
    for (int i = 0; i < MAX_TRACKERS; i++) {
        if (app->trackers[i].used) out[n++] = (uint8_t)i;
    }
    for (uint8_t a = 0; a < n; a++) {
        for (uint8_t b = a + 1; b < n; b++) {
            if (app->trackers[out[b]].rssi > app->trackers[out[a]].rssi) {
                uint8_t tmp = out[a];
                out[a] = out[b];
                out[b] = tmp;
            }
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Экраны                                                              */
/* ------------------------------------------------------------------ */

static void draw_pill(mui_canvas_t *p_canvas, const char *text) {
    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
    mui_canvas_set_draw_color(p_canvas, 1);
    mui_canvas_draw_rbox(p_canvas, 0, 0, 128, 13, 6);
    mui_canvas_set_draw_color(p_canvas, 0);
    uint8_t w = mui_canvas_get_utf8_width(p_canvas, text);
    mui_canvas_draw_utf8(p_canvas, w < 124 ? (128 - w) / 2 : 2, 11, text);
    mui_canvas_set_draw_color(p_canvas, 1);
}

static uint8_t rssi_to_bar(int8_t rssi, uint8_t max) {
    /* -95 дБм = пусто, -40 дБм = полная шкала */
    int16_t v = (int16_t)(rssi + 95) * max / 55;
    if (v < 0) v = 0;
    if (v > max) v = max;
    return (uint8_t)v;
}

static void trackers_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_radar_t *app = p_view->user_data;
    char buf[40];

    if (app->radio_failed) {
        draw_pill(p_canvas, "Радар");
        mui_canvas_draw_utf8(p_canvas, 4, 32, "Радио не запустилось");
        return;
    }

    uint8_t idx[MAX_TRACKERS];
    uint8_t n = sorted_trackers(app, idx);
    snprintf(buf, sizeof(buf), "Трекеры: %u · BLE: %u", n, seen_count(app));
    draw_pill(p_canvas, buf);

    if (n == 0) {
        /* крутящийся луч радара */
        uint8_t cx = 20, cy = 33, r = 15;
        mui_canvas_draw_rframe(p_canvas, cx - r, cy - r, r * 2 + 1, r * 2 + 1, r);
        mui_canvas_draw_dot(p_canvas, cx, cy);
        static const int8_t dx[8] = {0, 10, 14, 10, 0, -10, -14, -10};
        static const int8_t dy[8] = {-14, -10, 0, 10, 14, 10, 0, -10};
        uint8_t ph = (app->frame >> 1) & 7;
        mui_canvas_draw_line(p_canvas, cx, cy, cx + dx[ph], cy + dy[ph]);
        mui_canvas_draw_utf8(p_canvas, 42, 30, "Чисто. Ищу...");
        mui_canvas_draw_utf8(p_canvas, 42, 44, "ходи и смотри");
        return;
    }

    if (app->selected >= n) {
        app->selected = 0;
    }
    tracker_t *t = &app->trackers[idx[app->selected]];

    /* выбранный трекер + большая шкала «горячо-холодно» */
    snprintf(buf, sizeof(buf), "%u/%u %s", app->selected + 1, n, m_kind_names[t->kind]);
    mui_canvas_draw_utf8(p_canvas, 0, 26, buf);

    uint8_t bar = rssi_to_bar(t->rssi, 100);
    const char *heat = bar > 75 ? "Горячо!" : (bar > 50 ? "Тепло" : (bar > 25 ? "Прохладно" : "Мимо"));
    mui_canvas_draw_rframe(p_canvas, 0, 30, 128, 10, 4);
    uint8_t fill = (uint8_t)(bar * 124 / 100);
    if (fill > 2) {
        mui_canvas_draw_rbox(p_canvas, 2, 32, fill, 6, 2);
    }
    snprintf(buf, sizeof(buf), "%s %d дБм", heat, t->rssi);
    mui_canvas_draw_utf8(p_canvas, 0, 51, buf);
    if (n > 1) {
        mui_canvas_draw_utf8(p_canvas, 112, 51, "< >");
    }
}

static void crowd_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_radar_t *app = p_view->user_data;
    char buf[40];

    if (app->radio_failed) {
        draw_pill(p_canvas, "Толпа");
        mui_canvas_draw_utf8(p_canvas, 4, 32, "Радио не запустилось");
        return;
    }

    uint8_t cnt[CROWD_COUNT] = {0};
    uint8_t total = 0;
    for (int i = 0; i < MAX_SEEN; i++) {
        if (app->seen[i].used && app->seen[i].cat < CROWD_COUNT) {
            cnt[app->seen[i].cat]++;
            total++;
        }
    }
    snprintf(buf, sizeof(buf), "Вокруг: %u", total);
    draw_pill(p_canvas, buf);

    /* 2 колонки по 3 строки: название + число + полоска */
    uint8_t maxc = 1;
    for (int i = 0; i < CROWD_COUNT; i++) {
        if (cnt[i] > maxc) maxc = cnt[i];
    }
    for (int i = 0; i < CROWD_COUNT; i++) {
        uint8_t col = (uint8_t)(i / 3);
        uint8_t row = (uint8_t)(i % 3);
        uint8_t x = col ? 66 : 0;
        uint8_t y = (uint8_t)(25 + row * 13);
        mui_canvas_draw_utf8(p_canvas, x, y, m_crowd_names[i]);
        snprintf(buf, sizeof(buf), "%u", cnt[i]);
        uint8_t w = mui_canvas_get_utf8_width(p_canvas, buf);
        mui_canvas_draw_utf8(p_canvas, x + 61 - w, y, buf);
        uint8_t bw = (uint8_t)(cnt[i] * 60 / maxc);
        if (bw) {
            mui_canvas_draw_box(p_canvas, x, y + 1, bw, 1);
        }
    }
    /* мигающая точка «идёт скан» */
    if (app->frame & 2) {
        mui_canvas_set_draw_color(p_canvas, 0);
        mui_canvas_draw_box(p_canvas, 118, 5, 3, 3);
        mui_canvas_set_draw_color(p_canvas, 1);
    }
}

static void spectrum_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_radar_t *app = p_view->user_data;

    if (app->radio_failed) {
        draw_pill(p_canvas, "Эфир");
        mui_canvas_draw_utf8(p_canvas, 4, 32, "Радио не запустилось");
        return;
    }

    /* пик по всему диапазону для заголовка */
    uint8_t best_ch = 0;
    for (uint8_t i = 1; i < SPEC_BINS; i++) {
        if (app->spec_now[i] > app->spec_now[best_ch]) best_ch = i;
    }
    char buf[48];
    snprintf(buf, sizeof(buf), "Пик %u МГц", 2400 + best_ch);
    draw_pill(p_canvas, buf);

    /* шкала: 81 канал → 128 пикселей, низ графика на y=43 */
    const uint8_t base = 43;
    for (uint8_t x = 0; x < 128; x++) {
        uint8_t ch = (uint8_t)((uint16_t)x * SPEC_BINS / 128);
        uint8_t h = app->spec_now[ch] / 2;
        if (h > 28) h = 28;
        if (h) {
            mui_canvas_draw_line(p_canvas, x, base - h, x, base);
        }
        uint8_t ph = app->spec_peak[ch] / 2;
        if (ph > 28) ph = 28;
        if (ph > h) {
            mui_canvas_draw_dot(p_canvas, x, base - ph);
        }
    }
    mui_canvas_draw_line(p_canvas, 0, base + 1, 127, base + 1);

    /* метки Wi-Fi каналов 1/6/11 и BLE-рекламы */
    mui_canvas_set_font(p_canvas, u8g2_font_likeminecraft_te);
    static const uint8_t wifi_ch[3] = {12, 37, 62};
    static const char *const wifi_lbl[3] = {"1", "6", "11"};
    for (int i = 0; i < 3; i++) {
        uint8_t x = (uint8_t)((uint16_t)wifi_ch[i] * 128 / SPEC_BINS);
        mui_canvas_draw_line(p_canvas, x, base + 2, x, base + 3);
        mui_canvas_draw_utf8(p_canvas, x > 2 ? x - 2 : 0, 51, wifi_lbl[i]);
    }
}

/* ------------------------------------------------------------------ */
/* Работа радио (в главном цикле, кусочками)                           */
/* ------------------------------------------------------------------ */

static void radar_work(app_radar_t *app) {
    if (!radio_raw_active()) {
        return;
    }
    if (app->view == RADAR_VIEW_TRACKERS || app->view == RADAR_VIEW_CROWD) {
        static const uint8_t chans[3] = {37, 38, 39};
        radio_raw_listen_adv(chans[app->adv_channel], 60, on_adv);
        app->adv_channel = (app->adv_channel + 1) % 3;

        /* «старение» записей */
        for (int i = 0; i < MAX_TRACKERS; i++) {
            if (app->trackers[i].used && ++app->trackers[i].age > TRACKER_TIMEOUT_TICKS) {
                app->trackers[i].used = false;
            }
        }
        for (int i = 0; i < MAX_SEEN; i++) {
            if (app->seen[i].used && ++app->seen[i].age > TRACKER_TIMEOUT_TICKS) {
                app->seen[i].used = false;
            }
        }
        /* светодиод: горит, когда выбранный трекер совсем рядом */
        uint8_t idx[MAX_TRACKERS];
        uint8_t n = sorted_trackers(app, idx);
        if (n && app->trackers[idx[0]].rssi > -60) {
            bsp_board_led_invert(0);
        } else {
            bsp_board_led_off(0);
        }
    } else if (app->view == RADAR_VIEW_SPECTRUM) {
        for (uint8_t sweep = 0; sweep < 4; sweep++) {
            for (uint8_t ch = 0; ch < SPEC_BINS; ch++) {
                uint8_t v = radio_raw_rssi(ch); /* -dBm */
                uint8_t lvl = v >= 100 ? 0 : (uint8_t)(100 - v); /* 0 = -100 дБм */
                if (sweep == 0 || lvl > app->spec_now[ch]) {
                    app->spec_now[ch] = lvl;
                }
            }
        }
        for (uint8_t ch = 0; ch < SPEC_BINS; ch++) {
            if (app->spec_now[ch] >= app->spec_peak[ch]) {
                app->spec_peak[ch] = app->spec_now[ch];
            } else if ((app->frame & 3) == 0 && app->spec_peak[ch]) {
                app->spec_peak[ch]--;
            }
        }
    }
    app->frame++;
}

static void radar_tick_sched(void *p_event_data, uint16_t event_size) {
    if (!m_app) {
        return;
    }
    if (m_app->view != RADAR_VIEW_MENU) {
        radar_work(m_app);
        nrf_pwr_mgmt_feed(); /* пока сканирует — не засыпаем */
    }
    mui_update(mui());
}

static void radar_tick(void *p_context) { app_sched_event_put(NULL, 0, radar_tick_sched); }

/* ------------------------------------------------------------------ */

static void scan_view_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    app_radar_t *app = p_view->user_data;
    nrf_pwr_mgmt_feed();
    if (event->key == INPUT_KEY_CENTER && (event->type == INPUT_TYPE_LONG || event->type == INPUT_TYPE_SHORT)) {
        app->view = RADAR_VIEW_MENU;
        bsp_board_led_off(0);
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, RADAR_VIEW_MENU);
        return;
    }
    if (event->type == INPUT_TYPE_SHORT && app->view == RADAR_VIEW_TRACKERS) {
        uint8_t n = tracker_count(app);
        if (n) {
            if (event->key == INPUT_KEY_RIGHT) {
                app->selected = (app->selected + 1) % n;
            } else if (event->key == INPUT_KEY_LEFT) {
                app->selected = (app->selected + n - 1) % n;
            }
        }
    }
}

static void noop_view(mui_view_t *p_view) {}

static void open_scan(app_radar_t *app, radar_view_t view) {
    if (!radio_raw_active()) {
        app->radio_failed = !radio_raw_begin();
        m_radio_used = true;
    }
    app->view = view;
    app->frame = 0;
    if (view == RADAR_VIEW_SPECTRUM) {
        memset(app->spec_peak, 0, sizeof(app->spec_peak));
    }
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, view);
}

static void menu_on_event(card_list_event_t event, card_list_view_t *p_list) {
    app_radar_t *app = p_list->user_data;
    uint32_t data = card_list_view_get_data(p_list);
    if (event == CARD_LIST_EVENT_BACK || data == 0) {
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_RADAR);
        return;
    }
    open_scan(app, data == 1 ? RADAR_VIEW_TRACKERS : (data == 3 ? RADAR_VIEW_CROWD : RADAR_VIEW_SPECTRUM));
}

static void app_radar_on_run(mini_app_inst_t *p_app_inst) {
    app_radar_t *app = mui_mem_malloc(sizeof(app_radar_t));
    memset(app, 0, sizeof(app_radar_t));
    p_app_inst->p_handle = app;
    m_app = app;

    app->p_dispatcher = mui_view_dispatcher_create();
    app->p_menu = card_list_view_create();
    card_list_view_set_user_data(app->p_menu, app);
    card_list_view_set_event_cb(app->p_menu, menu_on_event);
    card_list_view_add(app->p_menu, UI_ICON_CONTACT, "Сканер толпы", NULL, 3);
    card_list_view_add(app->p_menu, UI_ICON_RADAR, "Трекеры", NULL, 1);
    card_list_view_add(app->p_menu, UI_ICON_WIFI, "Эфир 2.4 ГГц", NULL, 2);
    card_list_view_add(app->p_menu, UI_ICON_BACK, "Назад", NULL, 0);

    app->p_trackers = mui_view_create();
    app->p_trackers->user_data = app;
    app->p_trackers->draw_cb = trackers_on_draw;
    app->p_trackers->input_cb = scan_view_on_input;
    app->p_trackers->enter_cb = noop_view;
    app->p_trackers->exit_cb = noop_view;

    app->p_spectrum = mui_view_create();
    app->p_spectrum->user_data = app;
    app->p_spectrum->draw_cb = spectrum_on_draw;
    app->p_spectrum->input_cb = scan_view_on_input;
    app->p_spectrum->enter_cb = noop_view;
    app->p_spectrum->exit_cb = noop_view;

    mui_view_dispatcher_add_view(app->p_dispatcher, RADAR_VIEW_MENU, card_list_view_get_view(app->p_menu));
    mui_view_dispatcher_add_view(app->p_dispatcher, RADAR_VIEW_TRACKERS, app->p_trackers);
    mui_view_dispatcher_add_view(app->p_dispatcher, RADAR_VIEW_SPECTRUM, app->p_spectrum);

    app->p_crowd = mui_view_create();
    app->p_crowd->user_data = app;
    app->p_crowd->draw_cb = crowd_on_draw;
    app->p_crowd->input_cb = scan_view_on_input;
    app->p_crowd->enter_cb = noop_view;
    app->p_crowd->exit_cb = noop_view;
    mui_view_dispatcher_add_view(app->p_dispatcher, RADAR_VIEW_CROWD, app->p_crowd);
    mui_view_dispatcher_attach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, RADAR_VIEW_MENU);

    if (!m_tmr_created) {
        app_timer_create(&m_radar_tmr, APP_TIMER_MODE_REPEATED, radar_tick);
        m_tmr_created = true;
    }
    app_timer_start(m_radar_tmr, APP_TIMER_TICKS(250), NULL);
}

static void app_radar_on_kill(mini_app_inst_t *p_app_inst) {
    app_radar_t *app = p_app_inst->p_handle;

    app_timer_stop(m_radar_tmr);
    m_app = NULL;
    bsp_board_led_off(0);

    mui_view_dispatcher_switch_to_view(app->p_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(app->p_dispatcher);
    card_list_view_free(app->p_menu);
    mui_view_free(app->p_trackers);
    mui_view_free(app->p_spectrum);
    mui_view_free(app->p_crowd);
    mui_mem_free(app);
    p_app_inst->p_handle = NULL;

    if (m_radio_used) {
        /* Bluetooth-стек выключен — чистый перезапуск, NFC-карточку сохраняем в кэш */
        radio_raw_off();
        cache_data_t *p_cache = cache_get_data();
        memcpy(&p_cache->ntag, ntag_emu_get_current_tag(), sizeof(ntag_t));
        p_cache->enabled = 0;
        cache_save();
        nrf_delay_ms(20);
        NVIC_SystemReset();
    }
}

static void app_radar_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_radar_info = {.id = MINI_APP_ID_RADAR,
                             .name = "radar",
                             .icon = 0xe1b5,
                             .deamon = false,
                             .sys = false,
                             .hibernate_enabled = false,
                             .icon_32x32 = NULL,
                             .run_cb = app_radar_on_run,
                             .kill_cb = app_radar_on_kill,
                             .on_event_cb = app_radar_on_event};
