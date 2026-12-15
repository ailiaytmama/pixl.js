/*
 * «Пульт» — Bluetooth-пульт для телефона и ноутбука.
 *
 * Режимы:
 *  Музыка    — играет: < > громкость, центр пауза; пауза: < > треки, центр play.
 *              Держи центр 1 с и отпусти — переключить режим вручную (если поставил паузу с телефона).
 *  Камера    — центр снимок, < таймер 3 с, > серия из 5 снимков.
 *  Рилсы     — > следующее видео, < предыдущее, центр пауза,
 *              держи центр 1 с и отпусти — автолистание вкл/выкл.
 *  Ноутбук   — список горячих клавиш (блокировка, микрофон Discord, скриншот...).
 *  Автопечать — печатает заготовленные русские фразы (remote_config.h).
 *
 * Везде: держи центр 3 секунды — назад.
 */

#include "app_remote.h"

#include <stdio.h>
#include <string.h>

#include "app_scheduler.h"
#include "app_timer.h"
#include "card_list_view.h"
#include "mini_app_launcher.h"
#include "mini_app_registry.h"
#include "mui_include.h"
#include "nrf_pwr_mgmt.h"

#include "ble_remote.h"
#include "remote_config.h"
#include "link_store.h"

typedef enum {
    REMOTE_VIEW_MENU,
    REMOTE_VIEW_MODE,
    REMOTE_VIEW_SUBLIST,
} remote_view_id_t;

typedef enum {
    MODE_STATUS,
    MODE_MUSIC,
    MODE_CAMERA,
    MODE_REELS,
    MODE_SLIDES,
    MODE_LAPTOP,
    MODE_TYPER,
    MODE_FORGET,
    MODE_BACK,
} remote_mode_t;

typedef enum {
    LAPTOP_LOCK,
    LAPTOP_DISCORD_MUTE,
    LAPTOP_SCREENSHOT,
    LAPTOP_DESKTOP,
    LAPTOP_ALT_TAB,
    LAPTOP_MUTE,
    LAPTOP_PLAY,
    LAPTOP_BACK,
} laptop_action_t;

typedef struct {
    const char *title;
    const char *text;
} remote_phrase_t;

static const remote_phrase_t m_phrases[] = {REMOTE_PHRASES};
#define PHRASE_COUNT (sizeof(m_phrases) / sizeof(m_phrases[0]))

typedef struct {
    mui_view_dispatcher_t *p_dispatcher;
    card_list_view_t *p_menu;
    card_list_view_t *p_sublist;
    mui_view_t *p_mode_view;

    remote_mode_t mode;
    bool sublist_is_typer;

    /* музыка */
    bool music_playing;
    /* камера */
    uint8_t cam_countdown; /* тики по 250 мс */
    uint8_t cam_burst_left;
    uint16_t cam_shots;
    /* рилсы */
    bool reels_auto;
    uint16_t reels_auto_ticks;
    uint16_t reels_count;

    /* удержание центра */
    bool center_long;
    uint8_t center_repeats;
    bool center_exit_done;

    /* всплывающая подсказка */
    const char *toast;
    uint8_t toast_ticks;

    /* последнее действие для анимации */
    uint8_t flash_ticks;
    const char *last_action;

    link_cfg_t *cfg; /* фразы, присланные с сайта */
} app_remote_t;

static app_remote_t *m_app = NULL;
APP_TIMER_DEF(m_remote_tmr);
static bool m_tmr_created = false;

#define TICK_MS 250

/* ------------------------------------------------------------------ */

static const char *state_text(void) {
    switch (ble_remote_get_state()) {
    case BLE_REMOTE_ADVERTISING:
        return "ждёт";
    case BLE_REMOTE_CONNECTED:
        return "связь...";
    case BLE_REMOTE_READY:
        return "готов";
    case BLE_REMOTE_ERROR:
        return "ошибка";
    default:
        return "выкл";
    }
}

static bool ready_or_toast(app_remote_t *app) {
    if (ble_remote_get_state() == BLE_REMOTE_READY) {
        return true;
    }
    app->toast = "Нет подключения";
    app->toast_ticks = 6;
    return false;
}

static void show_toast(app_remote_t *app, const char *text) {
    app->toast = text;
    app->toast_ticks = 6;
}

static void action_flash(app_remote_t *app, const char *what) {
    app->last_action = what;
    app->flash_ticks = 3;
    nrf_pwr_mgmt_feed();
}

/* ------------------------------------------------------------------ */
/* Рилсы: свайп мышью (зажать ЛКМ и протянуть) — работает в Shorts,     */
/* Reels и TikTok, т.к. Android воспринимает это как жест пальцем       */
/* ------------------------------------------------------------------ */

static void reels_swipe(bool next) {
    /* загнать курсор в угол, чтобы начинать жест всегда с одного места */
    for (int i = 0; i < 6; i++) {
        ble_remote_mouse_move(-127, next ? 127 : -127);
    }
    /* отступить от края к левой трети экрана */
    ble_remote_mouse_move(60, next ? -60 : 60);
    /* протянуть */
    ble_remote_mouse_drag(0, next ? -22 : 22, 14);
}

/* ------------------------------------------------------------------ */

static void mode_view_draw_status_pill(mui_canvas_t *p_canvas, const char *title) {
    char buf[40];
    snprintf(buf, sizeof(buf), "%s · %s", title, state_text());
    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
    mui_canvas_set_draw_color(p_canvas, 1);
    mui_canvas_draw_rbox(p_canvas, 0, 0, 128, 13, 6);
    mui_canvas_set_draw_color(p_canvas, 0);
    uint8_t w = mui_canvas_get_utf8_width(p_canvas, buf);
    mui_canvas_draw_utf8(p_canvas, (128 - w) / 2, 11, buf);
    mui_canvas_set_draw_color(p_canvas, 1);
}

static void draw_hint_row(mui_canvas_t *p_canvas, uint8_t y, const char *left, const char *right) {
    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
    if (left) {
        mui_canvas_draw_utf8(p_canvas, 46, y, left);
    }
    if (right) {
        uint8_t w = mui_canvas_get_utf8_width(p_canvas, right);
        /* правее иконки (она занимает x < 44) */
        uint8_t x = (w < 128 - 46) ? (uint8_t)(128 - w) : 46;
        mui_canvas_draw_utf8(p_canvas, x, y, right);
    }
}

static void draw_big_icon(mui_canvas_t *p_canvas, app_remote_t *app, uint8_t icon) {
    /* иконка 32x32 в рамке-капсуле; при нажатии рамка «вспыхивает» */
    if (app->flash_ticks) {
        mui_canvas_draw_rbox(p_canvas, 2, 15, 38, 36, 8);
        mui_canvas_set_draw_color(p_canvas, 0);
        ui_draw_icon(p_canvas, 5, 17, icon, 2);
        mui_canvas_set_draw_color(p_canvas, 1);
    } else {
        mui_canvas_draw_rframe(p_canvas, 2, 15, 38, 36, 8);
        ui_draw_icon(p_canvas, 5, 17, icon, 2);
    }
}

static void mode_view_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    app_remote_t *app = p_view->user_data;
    char buf[32];

    mui_canvas_set_draw_color(p_canvas, 1);
    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);

    switch (app->mode) {
    case MODE_MUSIC:
        mode_view_draw_status_pill(p_canvas, "Музыка");
        draw_big_icon(p_canvas, app, app->music_playing ? UI_ICON_PLAY : UI_ICON_PAUSE);
        mui_canvas_draw_utf8(p_canvas, 46, 26, app->music_playing ? "Играет" : "Пауза");
        if (app->music_playing) {
            draw_hint_row(p_canvas, 38, NULL, "< > громкость");
            draw_hint_row(p_canvas, 50, NULL, "центр: пауза");
        } else {
            draw_hint_row(p_canvas, 38, NULL, "< > треки");
            draw_hint_row(p_canvas, 50, NULL, "центр: играть");
        }
        break;

    case MODE_CAMERA:
        mode_view_draw_status_pill(p_canvas, "Камера");
        draw_big_icon(p_canvas, app, UI_ICON_CAMERA);
        if (app->cam_countdown) {
            snprintf(buf, sizeof(buf), "Таймер: %u", (app->cam_countdown + 3) / 4);
        } else if (app->cam_burst_left) {
            snprintf(buf, sizeof(buf), "Серия: %u", app->cam_burst_left);
        } else {
            snprintf(buf, sizeof(buf), "Снимков: %u", app->cam_shots);
        }
        mui_canvas_draw_utf8(p_canvas, 46, 26, buf);
        draw_hint_row(p_canvas, 38, NULL, "центр: снимок");
        draw_hint_row(p_canvas, 50, NULL, "<3 сек >серия");
        break;

    case MODE_REELS:
        mode_view_draw_status_pill(p_canvas, "Рилсы");
        draw_big_icon(p_canvas, app, UI_ICON_REELS);
        if (app->reels_auto) {
            uint16_t left = (REMOTE_REELS_AUTOSCROLL_SEC * 1000 / TICK_MS - app->reels_auto_ticks) * TICK_MS / 1000;
            snprintf(buf, sizeof(buf), "Авто: %u с", left);
        } else {
            snprintf(buf, sizeof(buf), "Видео: %u", app->reels_count);
        }
        mui_canvas_draw_utf8(p_canvas, 46, 26, buf);
        draw_hint_row(p_canvas, 38, NULL, "< > листать");
        draw_hint_row(p_canvas, 50, NULL, app->reels_auto ? "1с: авто выкл" : "1с: автолист");
        break;

    case MODE_SLIDES:
        mode_view_draw_status_pill(p_canvas, "Слайды");
        draw_big_icon(p_canvas, app, UI_ICON_SLIDES);
        mui_canvas_draw_utf8(p_canvas, 46, 26, app->last_action ? app->last_action : "Готов");
        draw_hint_row(p_canvas, 38, NULL, "< > листать");
        draw_hint_row(p_canvas, 50, NULL, "1с: старт F5");
        break;

    default:
        break;
    }

    /* всплывашка поверх */
    if (app->toast_ticks && app->toast) {
        uint8_t w = mui_canvas_get_utf8_width(p_canvas, app->toast) + 12;
        uint8_t x = (128 - w) / 2;
        mui_canvas_set_draw_color(p_canvas, 0);
        mui_canvas_draw_box(p_canvas, x - 1, 18, w + 2, 18);
        mui_canvas_set_draw_color(p_canvas, 1);
        mui_canvas_draw_rbox(p_canvas, x, 19, w, 16, 7);
        mui_canvas_set_draw_color(p_canvas, 0);
        mui_canvas_draw_utf8(p_canvas, x + 6, 32, app->toast);
        mui_canvas_set_draw_color(p_canvas, 1);
    }

    /* индикатор удержания центра (выход) */
    if (app->center_long && !app->center_exit_done) {
        uint8_t fill = app->center_repeats > 10 ? 10 : app->center_repeats;
        mui_canvas_draw_box(p_canvas, 0, 14, fill * 4 + 2, 1);
    }
}

static void go_back_to_menu(app_remote_t *app) {
    app->reels_auto = false;
    app->cam_countdown = 0;
    app->cam_burst_left = 0;
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, REMOTE_VIEW_MENU);
}

/* короткие нажатия в режимах */
static void mode_short(app_remote_t *app, input_key_t key) {
    switch (app->mode) {
    case MODE_MUSIC:
        if (!ready_or_toast(app)) return;
        if (key == INPUT_KEY_CENTER) {
            ble_remote_consumer_tap(HID_CC_PLAY_PAUSE);
            app->music_playing = !app->music_playing;
            action_flash(app, "play/pause");
        } else if (app->music_playing) {
            ble_remote_consumer_tap(key == INPUT_KEY_LEFT ? HID_CC_VOL_DOWN : HID_CC_VOL_UP);
            action_flash(app, "громкость");
        } else {
            ble_remote_consumer_tap(key == INPUT_KEY_LEFT ? HID_CC_PREV : HID_CC_NEXT);
            action_flash(app, "трек");
        }
        break;

    case MODE_CAMERA:
        if (!ready_or_toast(app)) return;
        if (key == INPUT_KEY_CENTER) {
            ble_remote_consumer_tap(HID_CC_VOL_UP);
            app->cam_shots++;
            action_flash(app, "щёлк");
        } else if (key == INPUT_KEY_LEFT) {
            app->cam_countdown = 12; /* 3 секунды */
        } else {
            app->cam_burst_left = 5;
        }
        break;

    case MODE_REELS:
        if (!ready_or_toast(app)) return;
        if (key == INPUT_KEY_CENTER) {
            ble_remote_mouse_click();
            action_flash(app, "пауза");
        } else {
            reels_swipe(key == INPUT_KEY_RIGHT);
            app->reels_count++;
            app->reels_auto_ticks = 0;
            action_flash(app, "свайп");
        }
        break;

    case MODE_SLIDES:
        if (!ready_or_toast(app)) return;
        if (key == INPUT_KEY_CENTER) {
            ble_remote_key_tap(0, HID_KEY_B);
            action_flash(app, "Затемнить");
        } else if (key == INPUT_KEY_LEFT) {
            ble_remote_key_tap(0, HID_KEY_LEFT);
            action_flash(app, "Назад");
        } else {
            ble_remote_key_tap(0, HID_KEY_RIGHT);
            action_flash(app, "Далее");
        }
        break;

    default:
        break;
    }
}

/* «держал 1 с и отпустил» — дополнительное действие режима */
static void mode_long_release(app_remote_t *app) {
    switch (app->mode) {
    case MODE_MUSIC:
        app->music_playing = !app->music_playing;
        show_toast(app, app->music_playing ? "Режим: играет" : "Режим: пауза");
        break;
    case MODE_REELS:
        if (!ready_or_toast(app)) return;
        app->reels_auto = !app->reels_auto;
        app->reels_auto_ticks = 0;
        show_toast(app, app->reels_auto ? "Автолистание" : "Авто выкл");
        break;
    case MODE_SLIDES:
        if (!ready_or_toast(app)) return;
        ble_remote_key_tap(0, HID_KEY_F5);
        action_flash(app, "Старт показа");
        break;
    case MODE_CAMERA:
        show_toast(app, "Держи 3 с - выход");
        break;
    default:
        break;
    }
}

static void mode_view_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    app_remote_t *app = p_view->user_data;
    nrf_pwr_mgmt_feed();

    if (event->key == INPUT_KEY_CENTER) {
        switch (event->type) {
        case INPUT_TYPE_PRESS:
            app->center_long = false;
            app->center_repeats = 0;
            app->center_exit_done = false;
            break;
        case INPUT_TYPE_SHORT:
            mode_short(app, INPUT_KEY_CENTER);
            break;
        case INPUT_TYPE_LONG:
            app->center_long = true;
            app->center_repeats = 0;
            break;
        case INPUT_TYPE_REPEAT:
            if (app->center_long && !app->center_exit_done) {
                app->center_repeats++;
                if (app->center_repeats >= 10) { /* 1 с + 10 × 200 мс = 3 с */
                    app->center_exit_done = true;
                    go_back_to_menu(app);
                }
            }
            break;
        case INPUT_TYPE_RELEASE:
            if (app->center_long && !app->center_exit_done) {
                mode_long_release(app);
            }
            app->center_long = false;
            app->center_repeats = 0;
            break;
        default:
            break;
        }
        return;
    }

    /* влево/вправо */
    if (event->type == INPUT_TYPE_SHORT) {
        mode_short(app, event->key);
    } else if (event->type == INPUT_TYPE_REPEAT && app->mode == MODE_MUSIC && app->music_playing) {
        /* удержание = плавная громкость */
        mode_short(app, event->key);
    }
}

static void mode_view_on_enter(mui_view_t *p_view) {}
static void mode_view_on_exit(mui_view_t *p_view) {}

/* ------------------------------------------------------------------ */
/* Подсписки: «Ноутбук» и «Автопечать»                                 */
/* ------------------------------------------------------------------ */

static void sublist_fill(app_remote_t *app) {
    card_list_view_t *l = app->p_sublist;
    card_list_view_clear(l);
    if (app->sublist_is_typer) {
        if (!app->cfg) {
            app->cfg = link_store_load();
        }
        if (app->cfg) {
            for (uint8_t i = 0; i < app->cfg->n_phrases && l->count < CARD_LIST_MAX_ITEMS - 1; i++) {
                card_list_view_add(l, UI_ICON_KEYBOARD, app->cfg->phrases[i].title, NULL, 0x40 + i);
            }
        }
        for (uint32_t i = 0; i < PHRASE_COUNT && l->count < CARD_LIST_MAX_ITEMS - 1; i++) {
            card_list_view_add(l, UI_ICON_TEXT, m_phrases[i].title, NULL, i);
        }
        card_list_view_add(l, UI_ICON_BACK, "Назад", "RU", 0xFF);
    } else {
        card_list_view_add(l, UI_ICON_LAPTOP, "Блок экрана", NULL, LAPTOP_LOCK);
        card_list_view_add(l, UI_ICON_MUSIC, "Микро Discord", NULL, LAPTOP_DISCORD_MUTE);
        card_list_view_add(l, UI_ICON_CAMERA, "Скриншот", NULL, LAPTOP_SCREENSHOT);
        card_list_view_add(l, UI_ICON_SLIDES, "Рабочий стол", NULL, LAPTOP_DESKTOP);
        card_list_view_add(l, UI_ICON_KEYBOARD, "Alt+Tab", NULL, LAPTOP_ALT_TAB);
        card_list_view_add(l, UI_ICON_OFF, "Звук вкл/выкл", NULL, LAPTOP_MUTE);
        card_list_view_add(l, UI_ICON_PLAY, "Плей/пауза", NULL, LAPTOP_PLAY);
        card_list_view_add(l, UI_ICON_BACK, "Назад", NULL, LAPTOP_BACK);
    }
}

static void sublist_on_event(card_list_event_t event, card_list_view_t *p_list) {
    app_remote_t *app = p_list->user_data;
    uint32_t data = card_list_view_get_data(p_list);

    if (event == CARD_LIST_EVENT_BACK || (app->sublist_is_typer && data == 0xFF) ||
        (!app->sublist_is_typer && data == LAPTOP_BACK)) {
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, REMOTE_VIEW_MENU);
        return;
    }
    if (ble_remote_get_state() != BLE_REMOTE_READY) {
        card_list_view_set_hint(p_list, card_list_view_get_focus(p_list), "нет связи");
        return;
    }

    if (app->sublist_is_typer) {
        if (data >= 0x40 && data < 0x40 + LINK_MAX_PHRASES && app->cfg) {
            ble_remote_type_ru(app->cfg->phrases[data - 0x40].text);
            card_list_view_set_hint(p_list, card_list_view_get_focus(p_list), "ок!");
        } else if (data < PHRASE_COUNT) {
            ble_remote_type_ru(m_phrases[data].text);
            card_list_view_set_hint(p_list, card_list_view_get_focus(p_list), "ок!");
        }
        return;
    }

    switch (data) {
    case LAPTOP_LOCK:
        ble_remote_key_tap(HID_MOD_LGUI, HID_KEY_L);
        break;
    case LAPTOP_DISCORD_MUTE:
        ble_remote_key_tap(HID_MOD_LCTRL | HID_MOD_LSHIFT, HID_KEY_M);
        break;
    case LAPTOP_SCREENSHOT:
        ble_remote_key_tap(HID_MOD_LGUI | HID_MOD_LSHIFT, HID_KEY_S);
        break;
    case LAPTOP_DESKTOP:
        ble_remote_key_tap(HID_MOD_LGUI, HID_KEY_D);
        break;
    case LAPTOP_ALT_TAB:
        ble_remote_key_tap(HID_MOD_LALT, HID_KEY_TAB);
        break;
    case LAPTOP_MUTE:
        ble_remote_consumer_tap(HID_CC_MUTE);
        break;
    case LAPTOP_PLAY:
        ble_remote_consumer_tap(HID_CC_PLAY_PAUSE);
        break;
    default:
        break;
    }
    card_list_view_set_hint(p_list, card_list_view_get_focus(p_list), "ок!");
}

/* ------------------------------------------------------------------ */
/* Главное меню пульта                                                 */
/* ------------------------------------------------------------------ */

static const char *m_status_hint = "выкл";

static void menu_fill(app_remote_t *app) {
    card_list_view_t *l = app->p_menu;
    card_list_view_clear(l);
    card_list_view_add(l, UI_ICON_BLUETOOTH, "Bluetooth", m_status_hint, MODE_STATUS);
    card_list_view_add(l, UI_ICON_MUSIC, "Музыка", NULL, MODE_MUSIC);
    card_list_view_add(l, UI_ICON_CAMERA, "Камера", NULL, MODE_CAMERA);
    card_list_view_add(l, UI_ICON_REELS, "Рилсы", NULL, MODE_REELS);
    card_list_view_add(l, UI_ICON_LAPTOP, "Ноутбук", NULL, MODE_LAPTOP);
    card_list_view_add(l, UI_ICON_KEYBOARD, "Автопечать", NULL, MODE_TYPER);
    card_list_view_add(l, UI_ICON_OFF, "Забыть пары", NULL, MODE_FORGET);
    card_list_view_add(l, UI_ICON_BACK, "Выход", NULL, MODE_BACK);
}

static void menu_on_event(card_list_event_t event, card_list_view_t *p_list) {
    app_remote_t *app = p_list->user_data;

    if (event == CARD_LIST_EVENT_BACK) {
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_REMOTE);
        return;
    }

    remote_mode_t mode = (remote_mode_t)card_list_view_get_data(p_list);
    switch (mode) {
    case MODE_STATUS:
        /* перезапуск рекламы — если телефон не видит устройство */
        ble_remote_start();
        card_list_view_set_hint(p_list, 0, "ищи в BT");
        break;
    case MODE_MUSIC:
    case MODE_CAMERA:
    case MODE_REELS:
    case MODE_SLIDES:
        app->mode = mode;
        app->toast_ticks = 0;
        app->flash_ticks = 0;
        app->last_action = NULL;
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, REMOTE_VIEW_MODE);
        break;
    case MODE_LAPTOP:
    case MODE_TYPER:
        app->sublist_is_typer = (mode == MODE_TYPER);
        sublist_fill(app);
        mui_view_dispatcher_switch_to_view(app->p_dispatcher, REMOTE_VIEW_SUBLIST);
        break;
    case MODE_FORGET:
        ble_remote_forget_all();
        card_list_view_set_hint(p_list, card_list_view_get_focus(p_list), "готово");
        break;
    case MODE_BACK:
    default:
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_REMOTE);
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Таймер: обновление статуса, таймер камеры, серия, автолистание       */
/* ------------------------------------------------------------------ */

static void remote_tick_sched(void *p_event_data, uint16_t event_size) {
    app_remote_t *app = m_app;
    if (!app) {
        return;
    }

    const char *st = state_text();
    if (st != m_status_hint) {
        m_status_hint = st;
        card_list_view_set_hint(app->p_menu, 0, st);
    }

    if (app->toast_ticks) {
        app->toast_ticks--;
    }
    if (app->flash_ticks) {
        app->flash_ticks--;
    }

    bool ready = (ble_remote_get_state() == BLE_REMOTE_READY);

    if (app->cam_countdown) {
        app->cam_countdown--;
        if (app->cam_countdown == 0 && ready) {
            ble_remote_consumer_tap(HID_CC_VOL_UP);
            app->cam_shots++;
            action_flash(app, "щёлк");
        }
    } else if (app->cam_burst_left) {
        if (ready) {
            ble_remote_consumer_tap(HID_CC_VOL_UP);
            app->cam_shots++;
            action_flash(app, "щёлк");
        }
        app->cam_burst_left--;
    }

    if (app->reels_auto && app->mode == MODE_REELS) {
        app->reels_auto_ticks++;
        if (app->reels_auto_ticks >= REMOTE_REELS_AUTOSCROLL_SEC * 1000 / TICK_MS) {
            app->reels_auto_ticks = 0;
            if (ready) {
                reels_swipe(true);
                app->reels_count++;
                action_flash(app, "свайп");
            }
        }
        nrf_pwr_mgmt_feed(); /* в автолистании не засыпаем */
    }

    mui_update(mui());
}

/* таймер срабатывает в прерывании — переносим работу в главный цикл */
static void remote_tick(void *p_context) { app_sched_event_put(NULL, 0, remote_tick_sched); }

/* ------------------------------------------------------------------ */

static void app_remote_on_run(mini_app_inst_t *p_app_inst) {
    app_remote_t *app = mui_mem_malloc(sizeof(app_remote_t));
    memset(app, 0, sizeof(app_remote_t));
    p_app_inst->p_handle = app;
    m_app = app;

    app->p_dispatcher = mui_view_dispatcher_create();

    app->p_menu = card_list_view_create();
    card_list_view_set_user_data(app->p_menu, app);
    card_list_view_set_event_cb(app->p_menu, menu_on_event);

    app->p_sublist = card_list_view_create();
    card_list_view_set_user_data(app->p_sublist, app);
    card_list_view_set_event_cb(app->p_sublist, sublist_on_event);

    app->p_mode_view = mui_view_create();
    app->p_mode_view->user_data = app;
    app->p_mode_view->draw_cb = mode_view_on_draw;
    app->p_mode_view->input_cb = mode_view_on_input;
    app->p_mode_view->enter_cb = mode_view_on_enter;
    app->p_mode_view->exit_cb = mode_view_on_exit;

    mui_view_dispatcher_add_view(app->p_dispatcher, REMOTE_VIEW_MENU, card_list_view_get_view(app->p_menu));
    mui_view_dispatcher_add_view(app->p_dispatcher, REMOTE_VIEW_MODE, app->p_mode_view);
    mui_view_dispatcher_add_view(app->p_dispatcher, REMOTE_VIEW_SUBLIST, card_list_view_get_view(app->p_sublist));
    mui_view_dispatcher_attach(app->p_dispatcher, MUI_LAYER_WINDOW);

    ble_remote_start();
    m_status_hint = state_text();
    menu_fill(app);
    card_list_view_set_focus(app->p_menu, 1);
    mui_view_dispatcher_switch_to_view(app->p_dispatcher, REMOTE_VIEW_MENU);

    if (!m_tmr_created) {
        app_timer_create(&m_remote_tmr, APP_TIMER_MODE_REPEATED, remote_tick);
        m_tmr_created = true;
    }
    app_timer_start(m_remote_tmr, APP_TIMER_TICKS(TICK_MS), NULL);
}

static void app_remote_on_kill(mini_app_inst_t *p_app_inst) {
    app_remote_t *app = p_app_inst->p_handle;

    app_timer_stop(m_remote_tmr);
    m_app = NULL;

    ble_remote_stop();

    mui_view_dispatcher_switch_to_view(app->p_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(app->p_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(app->p_dispatcher);
    card_list_view_free(app->p_menu);
    card_list_view_free(app->p_sublist);
    mui_view_free(app->p_mode_view);
    link_store_free(app->cfg);

    mui_mem_free(app);
    p_app_inst->p_handle = NULL;
}

static void app_remote_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_remote_info = {.id = MINI_APP_ID_REMOTE,
                              .name = "remote",
                              .icon = 0xe1b5,
                              .deamon = false,
                              .sys = false,
                              .hibernate_enabled = false,
                              .icon_32x32 = NULL,
                              .run_cb = app_remote_on_run,
                              .kill_cb = app_remote_on_kill,
                              .on_event_cb = app_remote_on_event};
