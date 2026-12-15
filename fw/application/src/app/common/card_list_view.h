#ifndef CARD_LIST_VIEW_H
#define CARD_LIST_VIEW_H

#include "mui_include.h"
#include "ui_icons.h"

/*
 * Вертикальная лента карточек с неоновой капсулой по центру.
 * Влево  = вверх по ленте, вправо = вниз,
 * короткое нажатие = выбрать, долгое нажатие = назад.
 */

#define CARD_LIST_MAX_ITEMS 16

struct card_list_view_s;
typedef struct card_list_view_s card_list_view_t;

typedef enum {
    CARD_LIST_EVENT_SELECTED,
    CARD_LIST_EVENT_BACK,
} card_list_event_t;

typedef void (*card_list_event_cb_t)(card_list_event_t event, card_list_view_t *p_view);

typedef struct {
    uint8_t icon;
    const char *text;
    const char *hint; /* необязательная подпись справа (может быть NULL) */
    uint32_t data;
} card_list_item_t;

struct card_list_view_s {
    mui_view_t *p_view;
    card_list_event_cb_t event_cb;
    void *user_data;

    card_list_item_t items[CARD_LIST_MAX_ITEMS];
    uint8_t count;
    uint8_t focus;

    mui_anim_t scroll_anim;
    int32_t scroll_value;
    mui_anim_t shine_anim;
    int32_t shine_value;
};

card_list_view_t *card_list_view_create(void);
void card_list_view_free(card_list_view_t *p_view);
mui_view_t *card_list_view_get_view(card_list_view_t *p_view);

void card_list_view_clear(card_list_view_t *p_view);
void card_list_view_add(card_list_view_t *p_view, uint8_t icon, const char *text, const char *hint, uint32_t data);
void card_list_view_set_hint(card_list_view_t *p_view, uint8_t index, const char *hint);

static inline void card_list_view_set_event_cb(card_list_view_t *p_view, card_list_event_cb_t cb) {
    p_view->event_cb = cb;
}
static inline void card_list_view_set_user_data(card_list_view_t *p_view, void *user_data) {
    p_view->user_data = user_data;
}
static inline uint8_t card_list_view_get_focus(card_list_view_t *p_view) { return p_view->focus; }
static inline void card_list_view_set_focus(card_list_view_t *p_view, uint8_t focus) {
    if (focus < p_view->count) {
        p_view->focus = focus;
    }
}
static inline uint32_t card_list_view_get_data(card_list_view_t *p_view) {
    return p_view->count ? p_view->items[p_view->focus].data : 0;
}

/* Рисование иконки 16x16 (scale = 1 или 2) — пригодится в других экранах */
void ui_draw_icon(mui_canvas_t *p_canvas, int16_t x, int16_t y, uint8_t icon, uint8_t scale);

#endif
