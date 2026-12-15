/*
 * «Термометр» — встроенный датчик температуры чипа nRF52.
 * Это температура самого чипа: когда брелок полежал без дела, она близка к воздуху (±3–4 °C).
 * Крупные цифры + график за последние ~2 минуты.
 */

#include "app_thermo.h"

#include <stdio.h>
#include <string.h>

#include "app_scheduler.h"
#include "app_timer.h"
#include "mini_app_launcher.h"
#include "mini_app_registry.h"
#include "mui_include.h"
#include "nrf.h"
#include "nrf_pwr_mgmt.h"
#include "nrf_sdh.h"
#include "nrf_soc.h"

#define HIST_LEN 120

typedef struct {
    mui_view_dispatcher_t *p_dispatcher;
    mui_view_t *p_view;
    int16_t hist[HIST_LEN]; /* в десятых градуса */
    uint8_t hist_n;
    int16_t now;            /* десятые градуса */
    int16_t tmin, tmax;
} app_thermo_t;

static app_thermo_t *m_app = NULL;
APP_TIMER_DEF(m_thermo_tmr);
static bool m_tmr_created = false;

static int16_t read_temp_x10(void) {
    int32_t t = 0; /* единицы 0.25 °C */
    if (nrf_sdh_is_enabled()) {
        sd_temp_get(&t);
    } else {
        NRF_TEMP->EVENTS_DATARDY = 0;
        NRF_TEMP->TASKS_START = 1;
        uint32_t guard = 0;
        while (NRF_TEMP->EVENTS_DATARDY == 0 && guard++ < 100000) {
        }
        t = NRF_TEMP->TEMP;
        NRF_TEMP->TASKS_STOP = 1;
    }
    return (int16_t)(t * 10 / 4);
}

/* ---------- крупные цифры «семисегментник» ---------- */

/* сегменты: a b c d e f g */
static const uint8_t m_seg[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

static void draw_digit(mui_canvas_t *c, uint8_t x, uint8_t y, uint8_t d, uint8_t w, uint8_t h, uint8_t t) {
    uint8_t s = m_seg[d % 10];
    uint8_t mid = y + h / 2 - t / 2;
    if (s & 0x01) mui_canvas_draw_box(c, x + t, y, w - 2 * t, t);              /* a */
    if (s & 0x02) mui_canvas_draw_box(c, x + w - t, y + t, t, h / 2 - t);      /* b */
    if (s & 0x04) mui_canvas_draw_box(c, x + w - t, y + h / 2, t, h / 2 - t); /* c */
    if (s & 0x08) mui_canvas_draw_box(c, x + t, y + h - t, w - 2 * t, t);      /* d */
    if (s & 0x10) mui_canvas_draw_box(c, x, y + h / 2, t, h / 2 - t);          /* e */
    if (s & 0x20) mui_canvas_draw_box(c, x, y + t, t, h / 2 - t);              /* f */
    if (s & 0x40) mui_canvas_draw_box(c, x + t, mid, w - 2 * t, t);            /* g */
}

static void thermo_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_thermo_t *app = p_view->user_data;
    char buf[32];

    mui_canvas_set_draw_color(p_canvas, 1);

    int16_t v = app->now;
    bool neg = v < 0;
    if (neg) v = -v;
    uint8_t whole = (uint8_t)((v / 10) % 100);
    uint8_t frac = (uint8_t)(v % 10);

    /* крупно: «23.5°» */
    uint8_t x = 4, y = 2, w = 14, h = 26, t = 3;
    if (neg) {
        mui_canvas_draw_box(p_canvas, x, y + h / 2 - 1, 6, 3);
        x += 8;
    }
    if (whole >= 10) {
        draw_digit(p_canvas, x, y, whole / 10, w, h, t);
        x += w + 4;
    }
    draw_digit(p_canvas, x, y, whole % 10, w, h, t);
    x += w + 3;
    mui_canvas_draw_box(p_canvas, x, y + h - 3, 3, 3); /* точка */
    x += 6;
    draw_digit(p_canvas, x, y, frac, 10, 18, 2);
    x += 13;
    mui_canvas_draw_rframe(p_canvas, x, y, 6, 6, 2); /* ° */
    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
    mui_canvas_draw_utf8(p_canvas, x + 7, y + 12, "C");

    /* справа мин/макс */
    snprintf(buf, sizeof(buf), "макс %d", app->tmax / 10);
    mui_canvas_draw_utf8(p_canvas, 86, 12, buf);
    snprintf(buf, sizeof(buf), "мин %d", app->tmin / 10);
    mui_canvas_draw_utf8(p_canvas, 86, 26, buf);

    /* график внизу: y 33..50 */
    const uint8_t gy0 = 33, gh = 17;
    mui_canvas_draw_line(p_canvas, 0, gy0 + gh, 127, gy0 + gh);
    if (app->hist_n > 1) {
        int16_t lo = app->hist[0], hi = app->hist[0];
        for (uint8_t i = 0; i < app->hist_n; i++) {
            if (app->hist[i] < lo) lo = app->hist[i];
            if (app->hist[i] > hi) hi = app->hist[i];
        }
        if (hi - lo < 20) { /* минимум 2 °C на шкалу, чтобы не дёргалось */
            int16_t c = (hi + lo) / 2;
            lo = c - 10;
            hi = c + 10;
        }
        uint8_t px = 0, py = 0;
        for (uint8_t i = 0; i < app->hist_n; i++) {
            uint8_t gx = (uint8_t)(127 - (app->hist_n - 1 - i));
            uint8_t gyv = (uint8_t)(gy0 + gh - (int32_t)(app->hist[i] - lo) * gh / (hi - lo));
            if (i) {
                mui_canvas_draw_line(p_canvas, px, py, gx, gyv);
            }
            px = gx;
            py = gyv;
        }
    } else {
        mui_canvas_draw_utf8(p_canvas, 20, 47, "собираю данные...");
    }
}

static void thermo_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    nrf_pwr_mgmt_feed();
    if (event->type == INPUT_TYPE_SHORT || event->type == INPUT_TYPE_LONG) {
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_THERMO);
    }
}

static void noop(mui_view_t *p_view) {}

static void sample(app_thermo_t *app) {
    app->now = read_temp_x10();
    if (app->hist_n == 0) {
        app->tmin = app->tmax = app->now;
    }
    if (app->now < app->tmin) app->tmin = app->now;
    if (app->now > app->tmax) app->tmax = app->now;
    if (app->hist_n < HIST_LEN) {
        app->hist[app->hist_n++] = app->now;
    } else {
        memmove(app->hist, app->hist + 1, (HIST_LEN - 1) * sizeof(int16_t));
        app->hist[HIST_LEN - 1] = app->now;
    }
}

static void thermo_tick_sched(void *p_event_data, uint16_t event_size) {
    if (!m_app) return;
    sample(m_app);
    mui_update(mui());
}

static void thermo_tick(void *p_context) { app_sched_event_put(NULL, 0, thermo_tick_sched); }

static void app_thermo_on_run(mini_app_inst_t *p_app_inst) {
    app_thermo_t *app = mui_mem_malloc(sizeof(app_thermo_t));
    memset(app, 0, sizeof(app_thermo_t));
    p_app_inst->p_handle = app;
    m_app = app;

    app->p_dispatcher = mui_view_dispatcher_create();
    app->p_view = mui_view_create();
    app->p_view->user_data = app;
    app->p_view->draw_cb = thermo_on_draw;
    app->p_view->input_cb = thermo_on_input;
    app->p_view->enter_cb = noop;
    app->p_view->exit_cb = noop;
    mui_view_dispatcher_add_view(app->p_dispatcher, 0, app->p_view);
    mui_view_dispatcher_attach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, 0);

    sample(app);

    if (!m_tmr_created) {
        app_timer_create(&m_thermo_tmr, APP_TIMER_MODE_REPEATED, thermo_tick);
        m_tmr_created = true;
    }
    app_timer_start(m_thermo_tmr, APP_TIMER_TICKS(1000), NULL);
}

static void app_thermo_on_kill(mini_app_inst_t *p_app_inst) {
    app_thermo_t *app = p_app_inst->p_handle;
    app_timer_stop(m_thermo_tmr);
    m_app = NULL;
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(app->p_dispatcher);
    mui_view_free(app->p_view);
    mui_mem_free(app);
    p_app_inst->p_handle = NULL;
}

static void app_thermo_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_thermo_info = {.id = MINI_APP_ID_THERMO,
                              .name = "thermo",
                              .icon = 0xe1b5,
                              .deamon = false,
                              .sys = false,
                              .hibernate_enabled = false,
                              .icon_32x32 = NULL,
                              .run_cb = app_thermo_on_run,
                              .kill_cb = app_thermo_on_kill,
                              .on_event_cb = app_thermo_on_event};
