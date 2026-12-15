/*
 * «Рисовалка» — пиксель-арт 48x24 на брелоке и отправка на любой телефон по NFC.
 *
 * Управление (как «змейка»):
 *   < / >      — повернуть кисть (8 направлений)
 *   центр      — поехать / остановиться (едет и рисует)
 *   держать    — меню: перо, ластик, без следа, очистить, отправить по NFC
 *
 * Отправка: рисунок кодируется в ссылку NFC_PAGES_BASE "d.html#...",
 * брелок становится NFC-меткой — поднёс телефон, открылась картинка.
 */

#include "app_draw.h"

#include <stdio.h>
#include <string.h>

#include "app_nfc_magic.h"
#include "app_scheduler.h"
#include "app_timer.h"
#include "card_list_view.h"
#include "mini_app_launcher.h"
#include "mini_app_registry.h"
#include "mui_include.h"
#include "nfc_cards_config.h"
#include "nrf_pwr_mgmt.h"

#define CW 48
#define CH 24
#define ROW_BYTES (CW / 8)

typedef enum { TOOL_PEN, TOOL_ERASER, TOOL_MOVE } draw_tool_t;
typedef enum { DRAW_VIEW_CANVAS, DRAW_VIEW_MENU } draw_view_t;

enum {
    MENU_PEN,
    MENU_ERASER,
    MENU_MOVE,
    MENU_CLEAR,
    MENU_SEND,
    MENU_RESUME,
    MENU_EXIT,
};

/* рисунок живёт, пока брелок не уснёт */
static uint8_t m_pix[CH][ROW_BYTES];
static int8_t m_cx = CW / 2, m_cy = CH / 2;
static uint8_t m_dir = 0;
static draw_tool_t m_tool = TOOL_PEN;

static const int8_t m_dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int8_t m_dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

typedef struct {
    mui_view_dispatcher_t *p_dispatcher;
    mui_view_t *p_canvas_view;
    card_list_view_t *p_menu;
    bool moving;
    uint8_t blink;
    uint8_t toast_ticks;
    const char *toast;
} app_draw_t;

static app_draw_t *m_app = NULL;
APP_TIMER_DEF(m_draw_tmr);
static bool m_tmr_created = false;

/* ------------------------------------------------------------------ */

static bool pix_get(int x, int y) { return (m_pix[y][x >> 3] >> (x & 7)) & 1; }

static void apply_tool(void) {
    if (m_tool == TOOL_PEN) {
        m_pix[m_cy][m_cx >> 3] |= (uint8_t)(1 << (m_cx & 7));
    } else if (m_tool == TOOL_ERASER) {
        m_pix[m_cy][m_cx >> 3] &= (uint8_t)~(1 << (m_cx & 7));
    }
}

static void step(void) {
    int nx = m_cx + m_dx[m_dir];
    int ny = m_cy + m_dy[m_dir];
    if (nx < 0) nx = 0;
    if (nx >= CW) nx = CW - 1;
    if (ny < 0) ny = 0;
    if (ny >= CH) ny = CH - 1;
    m_cx = (int8_t)nx;
    m_cy = (int8_t)ny;
    apply_tool();
}

static void send_nfc(app_draw_t *app) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    static char url[260];
    const uint8_t *data = &m_pix[0][0];
    const size_t n = sizeof(m_pix); /* 144 байта -> 192 символа */
    size_t pos = (size_t)snprintf(url, sizeof(url), "%sd.html#", NFC_PAGES_BASE);
    for (size_t i = 0; i + 2 < n + 2 && i < n; i += 3) {
        uint32_t v = (uint32_t)data[i] << 16;
        if (i + 1 < n) v |= (uint32_t)data[i + 1] << 8;
        if (i + 2 < n) v |= data[i + 2];
        if (pos + 4 >= sizeof(url)) break;
        url[pos++] = b64[(v >> 18) & 63];
        url[pos++] = b64[(v >> 12) & 63];
        url[pos++] = b64[(v >> 6) & 63];
        url[pos++] = b64[v & 63];
    }
    url[pos] = 0;
    bool ok = nfc_magic_set_url("Рисунок", url);
    app->toast = ok ? "Поднеси телефон!" : "Не получилось";
    app->toast_ticks = 30;
}

/* ------------------------------------------------------------------ */

static void canvas_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_draw_t *app = p_view->user_data;

    mui_canvas_set_draw_color(p_canvas, 1);
    mui_canvas_draw_line(p_canvas, 0, 0, CW * 2 + 1, 0);
    mui_canvas_draw_line(p_canvas, 0, CH * 2 + 1, CW * 2 + 1, CH * 2 + 1);
    mui_canvas_draw_line(p_canvas, 0, 0, 0, CH * 2 + 1);
    mui_canvas_draw_line(p_canvas, CW * 2 + 1, 0, CW * 2 + 1, CH * 2 + 1);
    for (int y = 0; y < CH; y++) {
        for (int x = 0; x < CW; x++) {
            if (pix_get(x, y)) {
                mui_canvas_draw_box(p_canvas, 1 + x * 2, 1 + y * 2, 2, 2);
            }
        }
    }
    /* курсор мигает */
    if (app->blink & 2) {
        mui_canvas_set_draw_color(p_canvas, 2);
        mui_canvas_draw_box(p_canvas, 1 + m_cx * 2, 1 + m_cy * 2, 2, 2);
        mui_canvas_set_draw_color(p_canvas, 1);
    }

    /* правая панель: стрелка направления */
    const uint8_t ax = 112, ay = 12;
    mui_canvas_draw_rframe(p_canvas, 101, 1, 23, 23, 6);
    mui_canvas_draw_line(p_canvas, ax, ay, ax + m_dx[m_dir] * 8, ay + m_dy[m_dir] * 8);
    mui_canvas_draw_box(p_canvas, ax + m_dx[m_dir] * 8 - 1, ay + m_dy[m_dir] * 8 - 1, 3, 3);
    mui_canvas_draw_dot(p_canvas, ax, ay);

    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
    const char *tool = m_tool == TOOL_PEN ? "перо" : (m_tool == TOOL_ERASER ? "ласт" : "ход");
    uint8_t w = mui_canvas_get_utf8_width(p_canvas, tool);
    mui_canvas_draw_utf8(p_canvas, 128 - w, 37, tool);
    const char *st = app->moving ? "едет" : "стоп";
    w = mui_canvas_get_utf8_width(p_canvas, st);
    mui_canvas_draw_utf8(p_canvas, 128 - w, 50, st);

    if (app->toast_ticks && app->toast) {
        w = mui_canvas_get_utf8_width(p_canvas, app->toast) + 12;
        uint8_t x = (128 - w) / 2;
        mui_canvas_set_draw_color(p_canvas, 0);
        mui_canvas_draw_box(p_canvas, x - 1, 17, w + 2, 18);
        mui_canvas_set_draw_color(p_canvas, 1);
        mui_canvas_draw_rbox(p_canvas, x, 18, w, 16, 7);
        mui_canvas_set_draw_color(p_canvas, 0);
        mui_canvas_draw_utf8(p_canvas, x + 6, 31, app->toast);
        mui_canvas_set_draw_color(p_canvas, 1);
    }
}

static void canvas_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    app_draw_t *app = p_view->user_data;
    nrf_pwr_mgmt_feed();

    bool turn = (event->type == INPUT_TYPE_SHORT || event->type == INPUT_TYPE_REPEAT);
    if (turn && event->key == INPUT_KEY_LEFT) {
        m_dir = (uint8_t)((m_dir + 7) % 8);
    } else if (turn && event->key == INPUT_KEY_RIGHT) {
        m_dir = (uint8_t)((m_dir + 1) % 8);
    } else if (event->key == INPUT_KEY_CENTER) {
        if (event->type == INPUT_TYPE_SHORT) {
            app->moving = !app->moving;
            if (app->moving) {
                apply_tool();
            }
        } else if (event->type == INPUT_TYPE_LONG) {
            app->moving = false;
            mui_view_dispatcher_switch_to_view(app->p_dispatcher, DRAW_VIEW_MENU);
        }
    }
    mui_update(mui());
}

static void noop(mui_view_t *p_view) {}

/* ------------------------------------------------------------------ */

static void menu_on_event(card_list_event_t event, card_list_view_t *p_list) {
    app_draw_t *app = p_list->user_data;
    if (event == CARD_LIST_EVENT_BACK) {
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, DRAW_VIEW_CANVAS);
        return;
    }
    switch (card_list_view_get_data(p_list)) {
    case MENU_PEN: m_tool = TOOL_PEN; break;
    case MENU_ERASER: m_tool = TOOL_ERASER; break;
    case MENU_MOVE: m_tool = TOOL_MOVE; break;
    case MENU_CLEAR: memset(m_pix, 0, sizeof(m_pix)); break;
    case MENU_SEND: send_nfc(app); break;
    case MENU_EXIT:
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_DRAW);
        return;
    default: break;
    }
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, DRAW_VIEW_CANVAS);
}

static void draw_tick_sched(void *p_event_data, uint16_t event_size) {
    app_draw_t *app = m_app;
    if (!app) return;
    app->blink++;
    if (app->moving) {
        step();
        nrf_pwr_mgmt_feed();
    }
    if (app->toast_ticks) app->toast_ticks--;
    mui_update(mui());
}

static void draw_tick(void *p_context) { app_sched_event_put(NULL, 0, draw_tick_sched); }

static void app_draw_on_run(mini_app_inst_t *p_app_inst) {
    app_draw_t *app = mui_mem_malloc(sizeof(app_draw_t));
    memset(app, 0, sizeof(app_draw_t));
    p_app_inst->p_handle = app;
    m_app = app;

    app->p_dispatcher = mui_view_dispatcher_create();

    app->p_canvas_view = mui_view_create();
    app->p_canvas_view->user_data = app;
    app->p_canvas_view->draw_cb = canvas_on_draw;
    app->p_canvas_view->input_cb = canvas_on_input;
    app->p_canvas_view->enter_cb = noop;
    app->p_canvas_view->exit_cb = noop;

    app->p_menu = card_list_view_create();
    card_list_view_set_user_data(app->p_menu, app);
    card_list_view_set_event_cb(app->p_menu, menu_on_event);
    card_list_view_add(app->p_menu, UI_ICON_BRUSH, "Перо", NULL, MENU_PEN);
    card_list_view_add(app->p_menu, UI_ICON_OFF, "Ластик", NULL, MENU_ERASER);
    card_list_view_add(app->p_menu, UI_ICON_REELS, "Без следа", NULL, MENU_MOVE);
    card_list_view_add(app->p_menu, UI_ICON_BACK, "Очистить", NULL, MENU_CLEAR);
    card_list_view_add(app->p_menu, UI_ICON_NFC, "Отправить NFC", NULL, MENU_SEND);
    card_list_view_add(app->p_menu, UI_ICON_PLAY, "К рисунку", NULL, MENU_RESUME);
    card_list_view_add(app->p_menu, UI_ICON_BACK, "Выход", NULL, MENU_EXIT);

    mui_view_dispatcher_add_view(app->p_dispatcher, DRAW_VIEW_CANVAS, app->p_canvas_view);
    mui_view_dispatcher_add_view(app->p_dispatcher, DRAW_VIEW_MENU, card_list_view_get_view(app->p_menu));
    mui_view_dispatcher_attach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, DRAW_VIEW_CANVAS);

    if (!m_tmr_created) {
        app_timer_create(&m_draw_tmr, APP_TIMER_MODE_REPEATED, draw_tick);
        m_tmr_created = true;
    }
    app_timer_start(m_draw_tmr, APP_TIMER_TICKS(110), NULL);
}

static void app_draw_on_kill(mini_app_inst_t *p_app_inst) {
    app_draw_t *app = p_app_inst->p_handle;
    app_timer_stop(m_draw_tmr);
    m_app = NULL;
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(app->p_dispatcher);
    mui_view_free(app->p_canvas_view);
    card_list_view_free(app->p_menu);
    mui_mem_free(app);
    p_app_inst->p_handle = NULL;
}

static void app_draw_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_draw_info = {.id = MINI_APP_ID_DRAW,
                            .name = "draw",
                            .icon = 0xe1b5,
                            .deamon = false,
                            .sys = false,
                            .hibernate_enabled = false,
                            .icon_32x32 = NULL,
                            .run_cb = app_draw_on_run,
                            .kill_cb = app_draw_on_kill,
                            .on_event_cb = app_draw_on_event};
