#include "card_list_view.h"
#include "nrf_pwr_mgmt.h"

/* Геометрия под окно 128x51 (под строкой статуса) */
#define CARD_H 17
#define CARD_STEP 17
#define CAPSULE_X 2
#define CAPSULE_W 118
#define SCROLLBAR_X 124

#define SCROLL_ANIM_MS 180
#define SHINE_ANIM_MS 450

/* Скругление капсулы радиусом 8.5 px: отступ слева/справа для каждой строки */
static const uint8_t capsule_inset[CARD_H] = {6, 4, 2, 2, 1, 1, 0, 0, 0, 0, 0, 1, 1, 2, 2, 4, 6};

void ui_draw_icon(mui_canvas_t *p_canvas, int16_t x, int16_t y, uint8_t icon, uint8_t scale) {
    if (icon >= UI_ICON_COUNT) {
        return;
    }
    const uint8_t *bmp = ui_icons[icon];
    int16_t cw = mui_canvas_get_width(p_canvas);
    int16_t ch = mui_canvas_get_height(p_canvas);
    for (int16_t row = 0; row < 16; row++) {
        for (int16_t col = 0; col < 16; col++) {
            if (bmp[row * 2 + (col >> 3)] & (1 << (col & 7))) {
                int16_t px = x + col * scale;
                int16_t py = y + row * scale;
                if (px < 0 || py < 0 || px + scale > cw || py + scale > ch) {
                    continue;
                }
                if (scale == 1) {
                    mui_canvas_draw_dot(p_canvas, px, py);
                } else {
                    mui_canvas_draw_box(p_canvas, px, py, scale, scale);
                }
            }
        }
    }
}

static void scroll_anim_exec(void *p, int32_t value) { ((card_list_view_t *)p)->scroll_value = value; }
static void shine_anim_exec(void *p, int32_t value) { ((card_list_view_t *)p)->shine_value = value; }

static void xor_capsule(mui_canvas_t *p_canvas, int16_t y) {
    mui_canvas_set_draw_color(p_canvas, 2);
    for (uint8_t r = 0; r < CARD_H; r++) {
        uint8_t x1 = CAPSULE_X + capsule_inset[r];
        uint8_t x2 = CAPSULE_X + CAPSULE_W - 1 - capsule_inset[r];
        mui_canvas_draw_line(p_canvas, x1, y + r, x2, y + r);
    }
    mui_canvas_set_draw_color(p_canvas, 1);
}

static void xor_shine(mui_canvas_t *p_canvas, int16_t y, int32_t shine) {
    if (shine <= 0 || shine >= CAPSULE_W + CARD_H) {
        return;
    }
    mui_canvas_set_draw_color(p_canvas, 2);
    for (uint8_t r = 1; r < CARD_H - 1; r++) {
        for (uint8_t k = 0; k < 2; k++) {
            int16_t x = CAPSULE_X + shine - r + k * 4;
            int16_t xmin = CAPSULE_X + capsule_inset[r] + 1;
            int16_t xmax = CAPSULE_X + CAPSULE_W - 2 - capsule_inset[r];
            if (x >= xmin && x <= xmax) {
                mui_canvas_draw_dot(p_canvas, x, y + r);
            }
        }
    }
    mui_canvas_set_draw_color(p_canvas, 1);
}

static void draw_card(mui_canvas_t *p_canvas, card_list_item_t *item, int16_t y, bool focused) {
    int16_t h = mui_canvas_get_height(p_canvas);
    if (y < 0 || y + CARD_H > h) {
        return; /* карточка вылезает за край — не рисуем, чтобы не было мусора */
    }
    if (!focused) {
        /* соседние карточки — тонкая рамка, чуть уже капсулы */
        mui_canvas_draw_rframe(p_canvas, CAPSULE_X + 4, y + 1, CAPSULE_W - 8, CARD_H - 2, 6);
    }
    ui_draw_icon(p_canvas, CAPSULE_X + 7, y + 1, item->icon, 1);

    mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
    uint8_t max_w = CAPSULE_W - 34;
    if (item->hint) {
        uint8_t hw = mui_canvas_get_utf8_width(p_canvas, item->hint);
        mui_canvas_draw_utf8(p_canvas, CAPSULE_X + CAPSULE_W - 8 - hw, y + 13, item->hint);
        max_w = (max_w > hw + 4) ? (max_w - hw - 4) : 0;
    }
    /* у truncate max_width — это правая граница в координатах канвы */
    mui_canvas_draw_utf8_truncate(p_canvas, CAPSULE_X + 26, y + 13, CAPSULE_X + 26 + max_w, item->text);
}

static void card_list_view_on_draw(mui_view_t *p_view, mui_canvas_t *p_canvas) {
    card_list_view_t *p_list = p_view->user_data;
    int16_t h = mui_canvas_get_height(p_canvas);
    int16_t center_y = (h - CARD_H) / 2;

    mui_canvas_set_draw_color(p_canvas, 1);

    if (p_list->count == 0) {
        mui_canvas_set_font(p_canvas, u8g2_font_wqy12_t_gb2312a);
        mui_canvas_draw_utf8(p_canvas, 30, center_y + 13, "Пусто :(");
        return;
    }

    for (int16_t i = 0; i < p_list->count; i++) {
        int16_t y = center_y + (i - p_list->focus) * CARD_STEP + p_list->scroll_value;
        if (y <= -CARD_H || y >= h) {
            continue;
        }
        draw_card(p_canvas, &p_list->items[i], y, i == p_list->focus);
    }

    /* неоновая капсула-«линза» поверх ленты (XOR — всё внутри инвертируется) */
    xor_capsule(p_canvas, center_y);
    xor_shine(p_canvas, center_y, p_list->shine_value);

    /* скроллбар справа */
    for (int16_t y = 0; y < h; y += 3) {
        mui_canvas_draw_dot(p_canvas, SCROLLBAR_X + 2, y);
    }
    if (p_list->count > 1) {
        int16_t thumb_h = h / p_list->count;
        if (thumb_h < 5) {
            thumb_h = 5;
        }
        int16_t thumb_y = (int32_t)(h - thumb_h) * p_list->focus / (p_list->count - 1);
        mui_canvas_draw_rbox(p_canvas, SCROLLBAR_X + 1, thumb_y, 3, thumb_h, 1);
    }
}

static void card_list_start_anim(card_list_view_t *p_list, int32_t from) {
    mui_anim_stop(&p_list->scroll_anim);
    mui_anim_set_values(&p_list->scroll_anim, from, 0);
    mui_anim_start(&p_list->scroll_anim);

    mui_anim_stop(&p_list->shine_anim);
    mui_anim_set_values(&p_list->shine_anim, 0, CAPSULE_W + CARD_H);
    mui_anim_start(&p_list->shine_anim);
}

static void card_list_view_on_input(mui_view_t *p_view, mui_input_event_t *event) {
    card_list_view_t *p_list = p_view->user_data;
    nrf_pwr_mgmt_feed();

    bool move = (event->type == INPUT_TYPE_SHORT || event->type == INPUT_TYPE_REPEAT);

    if (move && event->key == INPUT_KEY_LEFT && p_list->count > 0) {
        if (p_list->focus > 0) {
            p_list->focus--;
            card_list_start_anim(p_list, -CARD_STEP);
        } else if (event->type == INPUT_TYPE_SHORT) {
            p_list->focus = p_list->count - 1;
            card_list_start_anim(p_list, CARD_STEP * 2);
        }
    } else if (move && event->key == INPUT_KEY_RIGHT && p_list->count > 0) {
        if (p_list->focus + 1 < p_list->count) {
            p_list->focus++;
            card_list_start_anim(p_list, CARD_STEP);
        } else if (event->type == INPUT_TYPE_SHORT) {
            p_list->focus = 0;
            card_list_start_anim(p_list, -CARD_STEP * 2);
        }
    } else if (event->key == INPUT_KEY_CENTER) {
        if (event->type == INPUT_TYPE_SHORT && p_list->count > 0) {
            if (p_list->event_cb) {
                p_list->event_cb(CARD_LIST_EVENT_SELECTED, p_list);
            }
        } else if (event->type == INPUT_TYPE_LONG) {
            if (p_list->event_cb) {
                p_list->event_cb(CARD_LIST_EVENT_BACK, p_list);
            }
        }
    }
}

static void card_list_view_on_enter(mui_view_t *p_view) {
    card_list_view_t *p_list = p_view->user_data;
    card_list_start_anim(p_list, CARD_STEP);
}

static void card_list_view_on_exit(mui_view_t *p_view) {
    card_list_view_t *p_list = p_view->user_data;
    mui_anim_stop(&p_list->scroll_anim);
    mui_anim_stop(&p_list->shine_anim);
    p_list->scroll_value = 0;
    p_list->shine_value = 0;
}

card_list_view_t *card_list_view_create(void) {
    card_list_view_t *p_list = mui_mem_malloc(sizeof(card_list_view_t));
    memset(p_list, 0, sizeof(card_list_view_t));

    mui_anim_init(&p_list->scroll_anim);
    mui_anim_set_var(&p_list->scroll_anim, p_list);
    mui_anim_set_path_cb(&p_list->scroll_anim, lv_anim_path_ease_out);
    mui_anim_set_exec_cb(&p_list->scroll_anim, scroll_anim_exec);
    mui_anim_set_time(&p_list->scroll_anim, SCROLL_ANIM_MS);
    mui_anim_set_values(&p_list->scroll_anim, 0, 0);

    mui_anim_init(&p_list->shine_anim);
    mui_anim_set_var(&p_list->shine_anim, p_list);
    mui_anim_set_path_cb(&p_list->shine_anim, lv_anim_path_ease_in_out);
    mui_anim_set_exec_cb(&p_list->shine_anim, shine_anim_exec);
    mui_anim_set_time(&p_list->shine_anim, SHINE_ANIM_MS);
    mui_anim_set_values(&p_list->shine_anim, 0, 0);

    mui_view_t *p_view = mui_view_create();
    p_view->user_data = p_list;
    p_view->draw_cb = card_list_view_on_draw;
    p_view->input_cb = card_list_view_on_input;
    p_view->enter_cb = card_list_view_on_enter;
    p_view->exit_cb = card_list_view_on_exit;
    p_list->p_view = p_view;

    return p_list;
}

void card_list_view_free(card_list_view_t *p_list) {
    mui_anim_stop(&p_list->scroll_anim);
    mui_anim_stop(&p_list->shine_anim);
    mui_view_free(p_list->p_view);
    mui_mem_free(p_list);
}

mui_view_t *card_list_view_get_view(card_list_view_t *p_list) { return p_list->p_view; }

void card_list_view_clear(card_list_view_t *p_list) {
    p_list->count = 0;
    p_list->focus = 0;
}

void card_list_view_add(card_list_view_t *p_list, uint8_t icon, const char *text, const char *hint, uint32_t data) {
    if (p_list->count >= CARD_LIST_MAX_ITEMS) {
        return;
    }
    card_list_item_t *item = &p_list->items[p_list->count++];
    item->icon = icon;
    item->text = text;
    item->hint = hint;
    item->data = data;
}

void card_list_view_set_hint(card_list_view_t *p_list, uint8_t index, const char *hint) {
    if (index < p_list->count) {
        p_list->items[index].hint = hint;
    }
}
