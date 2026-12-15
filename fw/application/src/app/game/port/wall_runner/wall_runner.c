/*
 * «Стенолаз» — вертикальный паркур по стенам для Allmiibo (экран 128x64).
 *
 * Игрок цепляется за левую или правую стену и автоматически лезет вверх.
 * Шипы на стенах — перепрыгивай на другую стену. Дроны летают по центру —
 * не врежься в прыжке. Кристаллы висят в воздухе — собирай в прыжке.
 * Рывок (●): 1.5 с неуязвимости и ускорения, перезарядка 8 с.
 * Чем выше забрался, тем быстрее всё летит.
 */

#include "wall_runner.h"

#include "app_timer.h"
#include "../common/driver.h"
#include "mui_core.h"
#include "nrf_delay.h"
#include "nrf_pwr_mgmt.h"

#include <stdio.h>
#include <string.h>

#define SCR_W 128
#define SCR_H 64
#define WALL_W 10

#define PW 7  /* ширина игрока */
#define PH 10 /* высота игрока */
#define PY 40 /* экранная Y игрока (верх) */
#define PX_LEFT (WALL_W)
#define PX_RIGHT (SCR_W - WALL_W - PW)

#define JUMP_FRAMES 9
#define FRAME_MS 33

#define FX(v) ((int32_t)(v) * 256)
#define UNFX(v) ((int16_t)((v) >> 8))

#define MAX_SPIKES 6
#define MAX_DRONES 3
#define MAX_COINS 4

#define DASH_FRAMES 45
#define DASH_COOLDOWN 240

extern const uint8_t u8g2_font_likeminecraft_te[];

typedef struct {
    uint8_t active;
    uint8_t side; /* 0 — левая стена, 1 — правая */
    uint8_t len;
    int32_t y; /* fx, верх шипов */
} spike_t;

typedef struct {
    uint8_t active;
    int32_t x, y; /* fx */
    int32_t vx;   /* fx */
} drone_t;

typedef struct {
    uint8_t active;
    int16_t x;
    int32_t y; /* fx */
} coin_t;

typedef enum { ST_TITLE, ST_PLAY, ST_DEAD } wr_state_t;

typedef struct {
    wr_state_t state;
    uint32_t frame;

    /* игрок */
    uint8_t side;
    uint8_t jumping;
    uint8_t jump_t;
    int16_t x;
    int16_t from_x, to_x;

    /* рывок */
    uint16_t dash_left;
    uint16_t dash_cd;

    /* мир */
    int32_t speed;      /* fx пикселей за кадр */
    int32_t distance;   /* fx пройдено */
    int32_t wall_scroll;/* fx для текстуры кирпичей */
    int32_t next_spike; /* fx: через сколько спавнить */
    int32_t next_drone;
    int32_t next_coin;
    uint8_t last_spike_side;

    spike_t spikes[MAX_SPIKES];
    drone_t drones[MAX_DRONES];
    coin_t coins[MAX_COINS];

    uint16_t crystals;
    uint32_t score;
    uint16_t death_anim;
} wr_game_t;

static uint32_t m_best_score = 0;

/* ---------- утилиты ---------- */

static int32_t rnd(int32_t lo, int32_t hi) { return lo + (int32_t)(JOY_random() % (uint16_t)(hi - lo + 1)); }

static bool rect_overlap(int16_t ax, int16_t ay, int16_t aw, int16_t ah, int16_t bx, int16_t by, int16_t bw,
                         int16_t bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void draw_text_center(u8g2_t *g, int16_t y, const char *s) {
    int16_t w = u8g2_GetUTF8Width(g, s);
    u8g2_DrawUTF8(g, (SCR_W - w) / 2, y, s);
}

/* ---------- игровая логика ---------- */

static void game_reset(wr_game_t *gm) {
    memset(gm, 0, sizeof(*gm));
    gm->state = ST_PLAY;
    gm->side = 0;
    gm->x = PX_LEFT;
    gm->speed = FX(1) + 64; /* 1.25 px/кадр */
    gm->next_spike = FX(40);
    gm->next_drone = FX(260);
    gm->next_coin = FX(90);
    gm->last_spike_side = 1;
}

static void start_jump(wr_game_t *gm, uint8_t side) {
    if (gm->jumping || gm->side == side) {
        return;
    }
    gm->jumping = 1;
    gm->jump_t = 0;
    gm->from_x = gm->x;
    gm->to_x = side ? PX_RIGHT : PX_LEFT;
    gm->side = side;
}

static void spawn_spike(wr_game_t *gm) {
    for (int i = 0; i < MAX_SPIKES; i++) {
        if (!gm->spikes[i].active) {
            spike_t *s = &gm->spikes[i];
            s->active = 1;
            /* чаще ставим шипы на ту стену, где сейчас игрок — заставляем прыгать */
            s->side = (rnd(0, 99) < 65) ? gm->side : (uint8_t)!gm->side;
            s->len = (uint8_t)rnd(10, 22);
            s->y = FX(-(int32_t)s->len);
            /* честный зазор: успеть перепрыгнуть при текущей скорости */
            int32_t gap = 24 + UNFX(gm->speed * JUMP_FRAMES) + rnd(0, 30);
            if (s->side != gm->last_spike_side) {
                gap += 10;
            }
            gm->last_spike_side = s->side;
            gm->next_spike = FX(s->len + gap);
            return;
        }
    }
    gm->next_spike = FX(10);
}

static void spawn_drone(wr_game_t *gm) {
    for (int i = 0; i < MAX_DRONES; i++) {
        if (!gm->drones[i].active) {
            drone_t *d = &gm->drones[i];
            d->active = 1;
            d->y = FX(-6);
            bool from_left = rnd(0, 1);
            d->x = FX(from_left ? (WALL_W + PW + 2) : (SCR_W - WALL_W - PW - 9));
            int32_t v = 160 + rnd(0, 120) + UNFX(gm->speed * 40);
            d->vx = from_left ? v : -v;
            gm->next_drone = FX(rnd(140, 260));
            return;
        }
    }
    gm->next_drone = FX(40);
}

static void spawn_coin(wr_game_t *gm) {
    for (int i = 0; i < MAX_COINS; i++) {
        if (!gm->coins[i].active) {
            coin_t *c = &gm->coins[i];
            c->active = 1;
            c->x = (int16_t)rnd(30, SCR_W - 36);
            c->y = FX(-6);
            gm->next_coin = FX(rnd(60, 130));
            return;
        }
    }
    gm->next_coin = FX(30);
}

static void game_die(wr_game_t *gm) {
    gm->state = ST_DEAD;
    gm->death_anim = 0;
    gm->score = UNFX(gm->distance) / 8 + gm->crystals * 5;
    if (gm->score > m_best_score) {
        m_best_score = gm->score;
    }
}

static void game_update(wr_game_t *gm, bool press_l, bool press_r, bool press_c) {
    gm->frame++;

    /* ввод */
    if (press_l) {
        start_jump(gm, 0);
    }
    if (press_r) {
        start_jump(gm, 1);
    }
    if (press_c && gm->dash_cd == 0) {
        gm->dash_left = DASH_FRAMES;
        gm->dash_cd = DASH_COOLDOWN;
    }
    if (gm->dash_cd) {
        gm->dash_cd--;
    }
    if (gm->dash_left) {
        gm->dash_left--;
    }

    /* скорость растёт с высотой */
    int32_t base = FX(1) + 64 + gm->distance / 700;
    if (base > FX(3) + 64) {
        base = FX(3) + 64;
    }
    gm->speed = gm->dash_left ? (base * 9 / 5) : base;

    gm->distance += gm->speed;
    gm->wall_scroll += gm->speed;

    /* прыжок */
    if (gm->jumping) {
        gm->jump_t++;
        int32_t t = gm->jump_t;
        /* ease-in-out по горизонтали */
        int32_t k = (t * t * (3 * JUMP_FRAMES - 2 * t)) * 256 / (JUMP_FRAMES * JUMP_FRAMES * JUMP_FRAMES);
        gm->x = gm->from_x + (int16_t)(((int32_t)(gm->to_x - gm->from_x) * k) / 256);
        if (gm->jump_t >= JUMP_FRAMES) {
            gm->jumping = 0;
            gm->x = gm->to_x;
        }
    }

    /* спавн */
    gm->next_spike -= gm->speed;
    if (gm->next_spike <= 0) {
        spawn_spike(gm);
    }
    if (gm->distance > FX(400)) {
        gm->next_drone -= gm->speed;
        if (gm->next_drone <= 0) {
            spawn_drone(gm);
        }
    }
    gm->next_coin -= gm->speed;
    if (gm->next_coin <= 0) {
        spawn_coin(gm);
    }

    int16_t py = PY;
    int16_t px = gm->x;
    bool invincible = gm->dash_left > 0;

    /* шипы */
    for (int i = 0; i < MAX_SPIKES; i++) {
        spike_t *s = &gm->spikes[i];
        if (!s->active) {
            continue;
        }
        s->y += gm->speed;
        int16_t sy = UNFX(s->y);
        if (sy > SCR_H) {
            s->active = 0;
            continue;
        }
        if (!invincible && !gm->jumping && s->side == gm->side) {
            if (sy < py + PH - 1 && sy + s->len > py + 1) {
                game_die(gm);
                return;
            }
        }
    }

    /* дроны */
    for (int i = 0; i < MAX_DRONES; i++) {
        drone_t *d = &gm->drones[i];
        if (!d->active) {
            continue;
        }
        d->y += gm->speed;
        d->x += d->vx;
        int16_t dx = UNFX(d->x);
        if (dx < WALL_W + PW + 2 || dx > SCR_W - WALL_W - PW - 9) {
            d->vx = -d->vx;
            d->x += d->vx;
        }
        int16_t dy = UNFX(d->y);
        if (dy > SCR_H) {
            d->active = 0;
            continue;
        }
        if (!invincible && rect_overlap(px + 1, py + 1, PW - 2, PH - 2, dx, dy, 7, 4)) {
            game_die(gm);
            return;
        }
        if (invincible && rect_overlap(px - 1, py - 1, PW + 2, PH + 2, dx, dy, 7, 4)) {
            /* в рывке сносим дрона — бонус */
            d->active = 0;
            gm->crystals += 2;
        }
    }

    /* кристаллы */
    for (int i = 0; i < MAX_COINS; i++) {
        coin_t *c = &gm->coins[i];
        if (!c->active) {
            continue;
        }
        c->y += gm->speed;
        int16_t cy = UNFX(c->y);
        if (cy > SCR_H) {
            c->active = 0;
            continue;
        }
        if (rect_overlap(px, py, PW, PH, c->x - 1, cy - 1, 7, 7)) {
            c->active = 0;
            gm->crystals++;
        }
    }
}

/* ---------- отрисовка ---------- */

static void draw_walls(u8g2_t *g, wr_game_t *gm) {
    int16_t off = UNFX(gm->wall_scroll) % 12;
    u8g2_SetDrawColor(g, 1);
    u8g2_DrawBox(g, 0, 0, WALL_W, SCR_H);
    u8g2_DrawBox(g, SCR_W - WALL_W, 0, WALL_W, SCR_H);
    /* кирпичная кладка — вырезаем швы */
    u8g2_SetDrawColor(g, 0);
    for (int16_t y = off - 12; y < SCR_H; y += 6) {
        if (y >= 0) {
            u8g2_DrawHLine(g, 0, y, WALL_W - 1);
            u8g2_DrawHLine(g, SCR_W - WALL_W + 1, y, WALL_W - 1);
        }
        bool odd = (((y - off) / 6) & 1) != 0;
        int16_t jx = odd ? 3 : 7;
        for (int16_t yy = y + 1; yy < y + 6; yy++) {
            if (yy >= 0 && yy < SCR_H) {
                u8g2_DrawPixel(g, jx, yy);
                u8g2_DrawPixel(g, SCR_W - WALL_W + jx, yy);
            }
        }
    }
    /* светлая кромка, чтобы стена читалась на LCD */
    u8g2_SetDrawColor(g, 1);
    u8g2_DrawVLine(g, WALL_W, 0, SCR_H);
    u8g2_DrawVLine(g, SCR_W - WALL_W - 1, 0, SCR_H);
}

static void draw_spikes(u8g2_t *g, wr_game_t *gm) {
    u8g2_SetDrawColor(g, 1);
    for (int i = 0; i < MAX_SPIKES; i++) {
        spike_t *s = &gm->spikes[i];
        if (!s->active) {
            continue;
        }
        int16_t sy = UNFX(s->y);
        for (int16_t y = sy; y + 4 <= sy + s->len; y += 4) {
            if (y < 0 || y + 4 > SCR_H) {
                continue;
            }
            if (s->side == 0) {
                u8g2_DrawTriangle(g, WALL_W, y, WALL_W, y + 4, WALL_W + 6, y + 2);
            } else {
                u8g2_DrawTriangle(g, SCR_W - WALL_W - 1, y, SCR_W - WALL_W - 1, y + 4, SCR_W - WALL_W - 7, y + 2);
            }
        }
    }
}

static void draw_drones(u8g2_t *g, wr_game_t *gm) {
    u8g2_SetDrawColor(g, 1);
    for (int i = 0; i < MAX_DRONES; i++) {
        drone_t *d = &gm->drones[i];
        if (!d->active) {
            continue;
        }
        int16_t x = UNFX(d->x), y = UNFX(d->y);
        if (y < 1 || y + 5 > SCR_H) {
            continue;
        }
        u8g2_DrawBox(g, x + 1, y + 1, 5, 3);
        /* мигающие винты */
        if ((gm->frame >> 1) & 1) {
            u8g2_DrawHLine(g, x - 1, y, 3);
            u8g2_DrawHLine(g, x + 5, y, 3);
        } else {
            u8g2_DrawPixel(g, x, y);
            u8g2_DrawPixel(g, x + 6, y);
        }
        u8g2_SetDrawColor(g, 0);
        u8g2_DrawPixel(g, x + 3, y + 2); /* «глаз» */
        u8g2_SetDrawColor(g, 1);
    }
}

static void draw_coins(u8g2_t *g, wr_game_t *gm) {
    u8g2_SetDrawColor(g, 1);
    for (int i = 0; i < MAX_COINS; i++) {
        coin_t *c = &gm->coins[i];
        if (!c->active) {
            continue;
        }
        int16_t x = c->x, y = UNFX(c->y);
        if (y < 2 || y + 3 > SCR_H) {
            continue;
        }
        /* вращающийся кристалл */
        uint8_t ph = (gm->frame >> 2) & 3;
        int16_t hw = (ph == 0) ? 2 : (ph == 2 ? 0 : 1);
        u8g2_DrawLine(g, x + 2 - hw, y + 2, x + 2, y - 1);
        u8g2_DrawLine(g, x + 2 + hw, y + 2, x + 2, y - 1);
        u8g2_DrawLine(g, x + 2 - hw, y + 2, x + 2, y + 5);
        u8g2_DrawLine(g, x + 2 + hw, y + 2, x + 2, y + 5);
    }
}

static void draw_player_at(u8g2_t *g, wr_game_t *gm, int16_t x, int16_t y, bool ghost) {
    bool on_left = (gm->side == 0);
    bool air = gm->jumping;
    int16_t cx = x + 3;

    if (ghost) {
        /* послеобраз — пунктирный силуэт */
        for (int16_t yy = y + 1; yy < y + PH; yy += 2) {
            u8g2_DrawPixel(g, cx, yy);
        }
        u8g2_DrawPixel(g, cx - 1, y + 1);
        u8g2_DrawPixel(g, cx + 1, y + 1);
        return;
    }

    /* голова */
    u8g2_DrawBox(g, cx - 1, y, 3, 3);
    /* тело */
    u8g2_DrawVLine(g, cx, y + 3, 4);

    uint8_t anim = (gm->frame >> 2) & 1;
    if (air) {
        /* растяжка в прыжке */
        u8g2_DrawLine(g, cx, y + 4, cx - 3, y + 2);
        u8g2_DrawLine(g, cx, y + 4, cx + 3, y + 2);
        u8g2_DrawLine(g, cx, y + 7, cx - 3, y + 9);
        u8g2_DrawLine(g, cx, y + 7, cx + 3, y + 9);
    } else {
        int16_t wx = on_left ? x : x + PW - 1; /* сторона стены */
        /* руки тянутся к стене, ноги перебирают */
        u8g2_DrawLine(g, cx, y + 4, wx, y + 2 + anim);
        u8g2_DrawLine(g, cx, y + 7, wx, y + 9 - anim);
        u8g2_DrawLine(g, cx, y + 7, on_left ? cx + 2 : cx - 2, y + 9);
    }
    /* шарф развевается вниз */
    int16_t sx = on_left ? cx + 1 : cx - 1;
    u8g2_DrawPixel(g, sx, y + 3);
    u8g2_DrawPixel(g, on_left ? sx + 1 : sx - 1, y + 4 + anim);
    u8g2_DrawPixel(g, on_left ? sx + 2 : sx - 2, y + 5);
}

static void draw_player(u8g2_t *g, wr_game_t *gm) {
    u8g2_SetDrawColor(g, 1);
    if (gm->dash_left) {
        /* послеобразы как в плейсе */
        draw_player_at(g, gm, gm->x, PY + 7, true);
        draw_player_at(g, gm, gm->x, PY + 14, true);
        /* линии скорости */
        for (int i = 0; i < 4; i++) {
            int16_t lx = WALL_W + 4 + (int16_t)((JOY_random() % (SCR_W - 2 * WALL_W - 8)));
            int16_t ly = (int16_t)(JOY_random() % 50);
            u8g2_DrawVLine(g, lx, ly, 6);
        }
    }
    draw_player_at(g, gm, gm->x, PY, false);
}

static void draw_hud(u8g2_t *g, wr_game_t *gm) {
    char buf[16];
    uint32_t m = UNFX(gm->distance) / 8;
    snprintf(buf, sizeof(buf), "%lum", (unsigned long)m);

    u8g2_SetFont(g, u8g2_font_likeminecraft_te);
    int16_t w = u8g2_GetStrWidth(g, buf) + 6;
    int16_t x = (SCR_W - w) / 2;
    u8g2_SetDrawColor(g, 0);
    u8g2_DrawBox(g, x - 1, 0, w + 2, 10);
    u8g2_SetDrawColor(g, 1);
    u8g2_DrawRFrame(g, x - 1, 0, w + 2, 11, 3);
    u8g2_DrawStr(g, x + 3, 8, buf);

    /* кристаллы — справа сверху */
    snprintf(buf, sizeof(buf), "%u", gm->crystals);
    int16_t cw = u8g2_GetStrWidth(g, buf);
    int16_t cx = SCR_W - WALL_W - cw - 9;
    u8g2_SetDrawColor(g, 0);
    u8g2_DrawBox(g, cx - 1, 0, cw + 9, 10);
    u8g2_SetDrawColor(g, 1);
    u8g2_DrawLine(g, cx + 2, 1, cx, 4);
    u8g2_DrawLine(g, cx + 2, 1, cx + 4, 4);
    u8g2_DrawLine(g, cx, 4, cx + 2, 7);
    u8g2_DrawLine(g, cx + 4, 4, cx + 2, 7);
    u8g2_DrawStr(g, cx + 7, 8, buf);

    /* шкала рывка внизу */
    int16_t bw = 40;
    int16_t bx = (SCR_W - bw) / 2;
    u8g2_SetDrawColor(g, 0);
    u8g2_DrawBox(g, bx - 1, SCR_H - 5, bw + 2, 5);
    u8g2_SetDrawColor(g, 1);
    u8g2_DrawFrame(g, bx - 1, SCR_H - 5, bw + 2, 5);
    int16_t fill = gm->dash_cd ? (int16_t)((int32_t)bw * (DASH_COOLDOWN - gm->dash_cd) / DASH_COOLDOWN) : bw;
    if (gm->dash_cd == 0 && ((gm->frame >> 3) & 1)) {
        fill = bw - 2; /* мигает, когда готов */
    }
    if (fill > 0) {
        u8g2_DrawBox(g, bx, SCR_H - 4, fill, 3);
    }
}

static void draw_title(u8g2_t *g, wr_game_t *gm) {
    char buf[24];
    draw_walls(g, gm);
    u8g2_SetDrawColor(g, 1);
    u8g2_SetFont(g, u8g2_font_wqy12_t_gb2312a);
    /* капсула с названием */
    u8g2_DrawRBox(g, 18, 6, SCR_W - 36, 17, 8);
    u8g2_SetDrawColor(g, 0);
    draw_text_center(g, 19, "Стенолаз");
    u8g2_SetDrawColor(g, 1);
    draw_text_center(g, 38, "< > - старт");
    u8g2_SetFont(g, u8g2_font_likeminecraft_te);
    snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)m_best_score);
    int16_t w = u8g2_GetStrWidth(g, buf);
    u8g2_DrawStr(g, (SCR_W - w) / 2, 52, buf);
    /* персонаж на стене для красоты */
    gm->x = PX_LEFT;
    draw_player_at(g, gm, PX_LEFT, 28 + ((gm->frame >> 4) & 1), false);
}

static void draw_dead(u8g2_t *g, wr_game_t *gm) {
    char buf[24];
    /* «вспышка» при смерти */
    if (gm->death_anim < 6 && (gm->death_anim & 1)) {
        u8g2_SetDrawColor(g, 1);
        u8g2_DrawBox(g, 0, 0, SCR_W, SCR_H);
        return;
    }
    u8g2_SetDrawColor(g, 1);
    u8g2_DrawRFrame(g, 14, 4, SCR_W - 28, SCR_H - 8, 6);
    u8g2_SetFont(g, u8g2_font_wqy12_t_gb2312a);
    draw_text_center(g, 18, gm->score >= m_best_score && gm->score > 0 ? "Новый рекорд!" : "Сорвался");
    u8g2_SetFont(g, u8g2_font_likeminecraft_te);
    snprintf(buf, sizeof(buf), "SCORE %lu", (unsigned long)gm->score);
    int16_t w = u8g2_GetStrWidth(g, buf);
    u8g2_DrawStr(g, (SCR_W - w) / 2, 32, buf);
    snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)m_best_score);
    w = u8g2_GetStrWidth(g, buf);
    u8g2_DrawStr(g, (SCR_W - w) / 2, 42, buf);
    if (gm->death_anim > 20) {
        u8g2_SetFont(g, u8g2_font_wqy12_t_gb2312a);
        draw_text_center(g, 56, "< > ещё раз");
    }
}

/* ---------- главный цикл ---------- */

int wall_runner_run(void) {
    static wr_game_t game;
    wr_game_t *gm = &game;
    u8g2_t *g = &mui()->u8g2;

    memset(gm, 0, sizeof(*gm));
    gm->state = ST_TITLE;

    bool prev_l = true, prev_r = true, prev_c = true; /* игнорируем нажатие, которым запустили игру */

    while (1) {
        uint32_t t0 = app_timer_cnt_get();

        JOY_idle();
        if (JOY_exit()) {
            break;
        }

        bool l = JOY_left_pressed();
        bool r = JOY_right_pressed();
        bool c = JOY_act_pressed();
        bool press_l = l && !prev_l;
        bool press_r = r && !prev_r;
        bool press_c = c && !prev_c;
        prev_l = l;
        prev_r = r;
        prev_c = c;

        if (l || r || c) {
            nrf_pwr_mgmt_feed();
        }

        switch (gm->state) {
        case ST_TITLE:
            gm->frame++;
            if (press_l || press_r) {
                game_reset(gm);
            }
            break;
        case ST_PLAY:
            game_update(gm, press_l, press_r, press_c);
            break;
        case ST_DEAD:
            gm->frame++;
            gm->death_anim++;
            if (gm->death_anim > 20 && (press_l || press_r)) {
                game_reset(gm);
            }
            break;
        }

        u8g2_ClearBuffer(g);
        if (gm->state == ST_TITLE) {
            draw_title(g, gm);
        } else if (gm->state == ST_PLAY) {
            draw_walls(g, gm);
            draw_spikes(g, gm);
            draw_coins(g, gm);
            draw_drones(g, gm);
            draw_player(g, gm);
            draw_hud(g, gm);
        } else {
            draw_dead(g, gm);
        }
        u8g2_SendBuffer(g);

        uint32_t elapsed = app_timer_cnt_diff_compute(app_timer_cnt_get(), t0);
        uint32_t frame_ticks = APP_TIMER_TICKS(FRAME_MS);
        if (elapsed < frame_ticks) {
            nrf_delay_ms((frame_ticks - elapsed) * 1000 / APP_TIMER_CLOCK_FREQ + 1);
        }
    }
    return 0;
}
