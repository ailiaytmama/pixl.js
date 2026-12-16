/*
 * «ДУМ» — шутер от первого лица в духе Doom для экрана 128×64 и одной кнопки.
 *
 * Настоящий Doom сюда не влезет: ему нужны мегабайты памяти и WAD на 4 МБ,
 * а у брелка 64 КБ ОЗУ. Поэтому это свой маленький движок: рейкастинг
 * с текстурами, двери, демоны-спрайты, огненные шары, оружие, аптечки.
 *
 * Управление:
 *   < / >            — поворот (держать — быстрее)
 *   держать центр    — идти вперёд
 *   стрельба         — сама, когда враг в прицеле (одной кнопкой иначе никак)
 *   двойной тап      — пауза: продолжить / выйти
 *
 * Оптимизации: всё в одной куче ~5 КБ на время игры, стены рисуются
 * столбцами по текстуре 32×32 из флеша, пол и потолок — готовым растром,
 * видимость врагов проверяется раз в несколько кадров, кадр — 30 FPS.
 */

#include "doom.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../common/driver.h"
#include "app_timer.h"
#include "doom_assets.h"
#include "mui_core.h"
#include "mui_mem.h"
#include "nrf_delay.h"
#include "nrf_pwr_mgmt.h"

extern const uint8_t u8g2_font_likeminecraft_te[];

#define SW 128
#define SH 64
#define VH 53 /* высота 3D-вида, ниже — панель */
#define FRAME_MS 33

#define MAPW 16
#define MAPH 16
#define MAX_EN 12
#define MAX_PR 6
#define MAX_IT 10
#define MAX_DOORS 8
#define FIRE_W 128
#define FIRE_H 26
#define LEVELS 3

enum { C_EMPTY = 0, C_BRICK, C_TECH, C_HELL, C_DOOR, C_EXIT };
enum { E_IMP, E_BRUTE };
enum { ES_IDLE, ES_CHASE, ES_ATTACK, ES_PAIN, ES_DYING, ES_DEAD };
enum { IT_MED, IT_AMMO, IT_SHOTGUN };
enum { W_FIST, W_PISTOL, W_SHOTGUN };
enum { GS_TITLE, GS_INTRO, GS_PLAY, GS_PAUSE, GS_DEAD, GS_DONE, GS_WIN };

typedef struct {
    float x, y;
    int8_t hp;
    uint8_t type, st, timer, cool, anim;
} enemy_t;

typedef struct {
    float x, y, vx, vy;
    uint8_t alive;
} proj_t;

typedef struct {
    float x, y;
    uint8_t type, alive;
} item_t;

typedef struct {
    uint8_t x, y, timer;
    float open;
} door_t;

typedef struct {
    uint8_t map[MAPH][MAPW];
    float px, py, dx, dy, plx, ply;
    float bob, turn;
    int16_t hp, ammo;
    uint8_t has_shotgun, weapon, fire_t, cool, hurt_t, grin_t;
    int8_t look;
    uint8_t level, state, menu_sel;
    uint32_t t, lvl_frames;
    uint8_t kills, total;
    enemy_t en[MAX_EN];
    uint8_t n_en;
    proj_t pr[MAX_PR];
    item_t it[MAX_IT];
    uint8_t n_it;
    door_t door[MAX_DOORS];
    uint8_t n_door;
    uint8_t msg_t;
    const char *msg;
} doom_t;

typedef struct {
    doom_t g;
    float zbuf[SW];
    uint8_t fire[FIRE_W * FIRE_H];
    uint8_t order[MAX_EN + MAX_PR + MAX_IT];
    float odist[MAX_EN + MAX_PR + MAX_IT];
} doom_mem_t;

static doom_mem_t *m_mem;
static uint8_t *m_fb;

/* ------------------------------------------------------------------ */
/* Карты: # кирпич, = техно, % ад, D дверь, X выход, P старт,         */
/* i бес, b громила, h аптечка, a патроны, s дробовик                  */
/* ------------------------------------------------------------------ */

static const char *const m_levels[LEVELS][MAPH] = {
    {
        "================",
        "=P...=......a..=",
        "=....=.i....=..=",
        "=....D......=..=",
        "=....=..==D==..=",
        "==D===..=....i.=",
        "=......h=......=",
        "=.i.....=..b...=",
        "=....====......=",
        "=....=..==D=====",
        "=..a.=..=......=",
        "=====D===..i...=",
        "=..........=...X",
        "=.s..i.....D..h=",
        "=..........=...=",
        "================",
    },
    {
        "################",
        "#P..#.....i....#",
        "#...#..........#",
        "#...D...%%%%...#",
        "#...#...%..%.a.#",
        "##D##...%b.D...#",
        "#.......%..%...#",
        "#.h..i..%%%%..i#",
        "#..............#",
        "####D######D####",
        "#.....#....#...#",
        "#.a.i.#..b.#.h.#",
        "#.....D....#...#",
        "#..b..#....D...#",
        "#.....#..i.#..aX",
        "################",
    },
    {
        "%%%%%%%%%%%%%%%%",
        "%P.....%.....b.%",
        "%......%.......%",
        "%..a...D...i...%",
        "%......%.......%",
        "%%%D%%%%%%%D%%%%",
        "%...i....%.....%",
        "%.b......%..h..%",
        "%....%%..D.....%",
        "%.h..%%..%..i.b%",
        "%%%%%%%D%%%%D%%%",
        "%..i...%.....a.%",
        "%......%..b....%",
        "%.b..a.D.......%",
        "%......%..i..b.X",
        "%%%%%%%%%%%%%%%%",
    },
};

static const char *const m_level_names[LEVELS] = {"Ангар", "Лаборатория", "Врата ада"};

/* ------------------------------------------------------------------ */
/* Пиксели                                                             */
/* ------------------------------------------------------------------ */

static const uint8_t m_bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static inline bool dith(int x, int y, int d) { return d > m_bayer[y & 3][x & 3]; }

static inline void px_put(int x, int y, bool on) {
    if ((unsigned)x >= SW || (unsigned)y >= SH) return;
    uint8_t *p = &m_fb[(y >> 3) * SW + x];
    uint8_t b = (uint8_t)(1 << (y & 7));
    if (on) *p |= b;
    else *p &= (uint8_t)~b;
}

static inline bool spr_bit(const uint8_t *data, int w, int u, int v) {
    return (data[v * ((w + 7) >> 3) + (u >> 3)] >> (7 - (u & 7))) & 1;
}

static uint16_t m_rng = 0x1234;
static uint16_t rnd(void) {
    m_rng ^= (uint16_t)(m_rng << 7);
    m_rng ^= (uint16_t)(m_rng >> 9);
    m_rng ^= (uint16_t)(m_rng << 8);
    return m_rng;
}

/* спрайт 1:1 (оружие, лицо), с маской */
static void blit(const dsprite_t *s, int x0, int y0, int clip_y, bool invert) {
    for (int v = 0; v < s->h; v++) {
        int y = y0 + v;
        if (y < 0 || y >= clip_y) continue;
        for (int u = 0; u < s->w; u++) {
            if (s->mask && !spr_bit(s->mask, s->w, u, v)) continue;
            bool ink = spr_bit(s->ink, s->w, u, v);
            px_put(x0 + u, y, invert ? !ink : ink);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Уровень                                                             */
/* ------------------------------------------------------------------ */

static door_t *door_at(doom_t *g, int x, int y) {
    for (int i = 0; i < g->n_door; i++)
        if (g->door[i].x == x && g->door[i].y == y) return &g->door[i];
    return NULL;
}

/* можно ли стоять в клетке */
static bool walkable(doom_t *g, int x, int y) {
    if (x < 0 || y < 0 || x >= MAPW || y >= MAPH) return false;
    uint8_t c = g->map[y][x];
    if (c == C_EMPTY) return true;
    if (c == C_DOOR) {
        door_t *d = door_at(g, x, y);
        return d && d->open > 0.85f;
    }
    return false;
}

static void load_level(doom_t *g, uint8_t lvl) {
    g->level = lvl;
    g->n_en = g->n_it = g->n_door = 0;
    g->kills = 0;
    memset(g->pr, 0, sizeof(g->pr));
    for (int y = 0; y < MAPH; y++) {
        for (int x = 0; x < MAPW; x++) {
            char c = m_levels[lvl][y][x];
            uint8_t cell = C_EMPTY;
            switch (c) {
            case '#': cell = C_BRICK; break;
            case '=': cell = C_TECH; break;
            case '%': cell = C_HELL; break;
            case 'X': cell = C_EXIT; break;
            case 'D':
                cell = C_DOOR;
                if (g->n_door < MAX_DOORS) {
                    door_t *d = &g->door[g->n_door++];
                    d->x = (uint8_t)x;
                    d->y = (uint8_t)y;
                    d->open = 0;
                    d->timer = 0;
                }
                break;
            case 'P':
                g->px = x + 0.5f;
                g->py = y + 0.5f;
                break;
            case 'i':
            case 'b':
                if (g->n_en < MAX_EN) {
                    enemy_t *e = &g->en[g->n_en++];
                    memset(e, 0, sizeof(*e));
                    e->x = x + 0.5f;
                    e->y = y + 0.5f;
                    e->type = c == 'i' ? E_IMP : E_BRUTE;
                    e->hp = c == 'i' ? 3 : 6;
                    e->st = ES_IDLE;
                    e->cool = (uint8_t)(30 + rnd() % 40);
                }
                break;
            case 'h':
            case 'a':
            case 's':
                if (g->n_it < MAX_IT) {
                    item_t *it = &g->it[g->n_it++];
                    it->x = x + 0.5f;
                    it->y = y + 0.5f;
                    it->type = c == 'h' ? IT_MED : (c == 'a' ? IT_AMMO : IT_SHOTGUN);
                    it->alive = 1;
                }
                break;
            }
            g->map[y][x] = cell;
        }
    }
    g->total = g->n_en;
    /* смотрим вдоль самого длинного свободного направления */
    g->dx = 1;
    g->dy = 0;
    if (!walkable(g, (int)g->px + 1, (int)g->py)) {
        g->dx = 0;
        g->dy = 1;
    }
    g->plx = -g->dy * 0.55f;
    g->ply = g->dx * 0.55f;
    g->lvl_frames = 0;
    g->hurt_t = g->fire_t = g->cool = 0;
    g->msg_t = 0;
}

static void new_game(doom_t *g) {
    g->hp = 100;
    g->ammo = 30;
    g->has_shotgun = 0;
    g->weapon = W_PISTOL;
    load_level(g, 0);
}

/* ------------------------------------------------------------------ */
/* Луч: попадание в стену с учётом дверей                              */
/* ------------------------------------------------------------------ */

typedef struct {
    float dist, wallx;
    uint8_t cell, side;
} hit_t;

static void cast(doom_t *g, float rdx, float rdy, hit_t *h) {
    int mx = (int)g->px, my = (int)g->py;
    float ddx = fabsf(1.0f / (rdx == 0 ? 1e-6f : rdx));
    float ddy = fabsf(1.0f / (rdy == 0 ? 1e-6f : rdy));
    int sx, sy;
    float sdx, sdy;
    if (rdx < 0) { sx = -1; sdx = (g->px - mx) * ddx; }
    else { sx = 1; sdx = (mx + 1.0f - g->px) * ddx; }
    if (rdy < 0) { sy = -1; sdy = (g->py - my) * ddy; }
    else { sy = 1; sdy = (my + 1.0f - g->py) * ddy; }
    h->cell = C_BRICK;
    h->side = 0;
    for (int i = 0; i < 40; i++) {
        if (sdx < sdy) { sdx += ddx; mx += sx; h->side = 0; }
        else { sdy += ddy; my += sy; h->side = 1; }
        if (mx < 0 || my < 0 || mx >= MAPW || my >= MAPH) break;
        uint8_t c = g->map[my][mx];
        if (!c) continue;
        float d = h->side == 0 ? (sdx - ddx) : (sdy - ddy);
        float wx = h->side == 0 ? (g->py + d * rdy) : (g->px + d * rdx);
        wx -= floorf(wx);
        if (c == C_DOOR) {
            /* дверь отъезжает вбок: открытая часть пропускает луч */
            door_t *dr = door_at(g, mx, my);
            float op = dr ? dr->open : 0;
            if (wx < op) continue;
            wx -= op;
        }
        h->cell = c;
        h->dist = d < 0.05f ? 0.05f : d;
        h->wallx = wx;
        return;
    }
    h->dist = 30;
    h->wallx = 0;
}

/* прямая видимость между двумя точками (для врагов) */
static bool line_of_sight(doom_t *g, float ax, float ay, float bx, float by) {
    float vx = bx - ax, vy = by - ay;
    float len = sqrtf(vx * vx + vy * vy);
    int steps = (int)(len * 4) + 1;
    for (int i = 1; i < steps; i++) {
        float t = (float)i / steps;
        int cx = (int)(ax + vx * t), cy = (int)(ay + vy * t);
        if (!walkable(g, cx, cy)) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Рендер                                                              */
/* ------------------------------------------------------------------ */

static const dsprite_t *tex_for(uint8_t c) {
    switch (c) {
    case C_TECH: return &tex_tech;
    case C_HELL: return &tex_hell;
    case C_DOOR: return &tex_door;
    case C_EXIT: return &tex_exit;
    default: return &tex_brick;
    }
}

static void render_world(doom_t *g, int hz) {
    float *zb = m_mem->zbuf;
    hit_t h;
    for (int x = 0; x < SW; x++) {
        float camx = 2.0f * x / SW - 1.0f;
        float rdx = g->dx + g->plx * camx, rdy = g->dy + g->ply * camx;
        cast(g, rdx, rdy, &h);
        zb[x] = h.dist;
        int lh = (int)(VH / h.dist);
        int y0 = hz - lh / 2, y1 = y0 + lh;

        /* потолок: тёмный, к горизонту чуть светлее */
        int ye = y0 < VH ? y0 : VH;
        for (int y = 0; y < ye; y++) px_put(x, y, dith(x, y, y < hz - 12 ? 14 : 12));
        /* пол: светлее у ног, темнее вдали */
        for (int y = (y1 > 0 ? y1 : 0); y < VH; y++) {
            int dy = y - hz;
            px_put(x, y, dith(x, y, dy > 18 ? 5 : (dy > 10 ? 7 : (dy > 5 ? 9 : 11))));
        }

        /* стена по текстуре */
        const dsprite_t *tx = tex_for(h.cell);
        int tu = (int)(h.wallx * 32);
        if ((h.side == 0 && rdx > 0) || (h.side == 1 && rdy < 0)) tu = 31 - tu;
        tu &= 31;
        int base = 2 + (int)(h.dist * 1.2f) + (h.side ? 3 : 0);
        if (base > 15) base = 15;
        bool detail = h.dist < 9.0f;
        float step = 32.0f / (lh ? lh : 1);
        int ys = y0 < 0 ? 0 : y0;
        float tp = (ys - y0) * step;
        int yl = y1 < VH ? y1 : VH;
        for (int y = ys; y < yl; y++) {
            int tv = (int)tp & 31;
            tp += step;
            bool on = (detail && spr_bit(tx->ink, 32, tu, tv)) || dith(x, y, base);
            if (h.cell == C_EXIT && !detail) on = dith(x, y, 6);
            px_put(x, y, on);
        }
        if (y0 >= 0 && y0 < VH) px_put(x, y0, true);
        if (y1 - 1 >= 0 && y1 - 1 < VH) px_put(x, y1 - 1, true);
    }
}

/* масштабированный спрайт в мире; bottom — экранная y низа, h — высота */
static void draw_billboard(const dsprite_t *s, int cx, int bottom, int h, float depth, bool invert) {
    if (h < 2) return;
    int w = h * s->w / s->h;
    if (w < 1) w = 1;
    int left = cx - w / 2, top = bottom - h;
    float *zb = m_mem->zbuf;
    for (int x = left < 0 ? 0 : left; x < left + w && x < SW; x++) {
        if (zb[x] < depth) continue;
        int u = (x - left) * s->w / w;
        for (int y = top < 0 ? 0 : top; y < bottom && y < VH; y++) {
            int v = (y - top) * s->h / h;
            if (!spr_bit(s->mask, s->w, u, v)) continue;
            bool ink = spr_bit(s->ink, s->w, u, v);
            px_put(x, y, invert ? !ink : ink);
        }
    }
}

static const dsprite_t *enemy_sprite(doom_t *g, enemy_t *e, bool *inv) {
    *inv = false;
    if (e->type == E_IMP) {
        switch (e->st) {
        case ES_ATTACK: return &imp_attack;
        case ES_PAIN: *inv = (e->timer & 2) != 0; return &imp_pain;
        case ES_DYING: return &imp_die1;
        case ES_DEAD: return &imp_die2;
        default: return ((g->t >> 3) + e->anim) & 1 ? &imp_walk2 : &imp_walk1;
        }
    }
    switch (e->st) {
    case ES_ATTACK: return &brute_bite;
    case ES_PAIN: *inv = (e->timer & 2) != 0; return &brute_walk1;
    case ES_DYING: *inv = true; return &brute_walk2;
    case ES_DEAD: return &brute_dead;
    default: return ((g->t >> 2) + e->anim) & 1 ? &brute_walk2 : &brute_walk1;
    }
}

static void render_things(doom_t *g, int hz) {
    float inv = 1.0f / (g->plx * g->dy - g->dx * g->ply);
    uint8_t *ord = m_mem->order;
    float *od = m_mem->odist;
    int n = 0;
    /* 0..MAX_EN-1 враги, затем снаряды, затем предметы */
    for (int i = 0; i < g->n_en; i++) {
        float vx = g->en[i].x - g->px, vy = g->en[i].y - g->py;
        od[n] = vx * vx + vy * vy;
        ord[n++] = (uint8_t)i;
    }
    for (int i = 0; i < MAX_PR; i++) {
        if (!g->pr[i].alive) continue;
        float vx = g->pr[i].x - g->px, vy = g->pr[i].y - g->py;
        od[n] = vx * vx + vy * vy;
        ord[n++] = (uint8_t)(MAX_EN + i);
    }
    for (int i = 0; i < g->n_it; i++) {
        if (!g->it[i].alive) continue;
        float vx = g->it[i].x - g->px, vy = g->it[i].y - g->py;
        od[n] = vx * vx + vy * vy;
        ord[n++] = (uint8_t)(MAX_EN + MAX_PR + i);
    }
    /* дальние первыми (вставками — объектов мало) */
    for (int i = 1; i < n; i++) {
        float d = od[i];
        uint8_t o = ord[i];
        int j = i - 1;
        while (j >= 0 && od[j] < d) {
            od[j + 1] = od[j];
            ord[j + 1] = ord[j];
            j--;
        }
        od[j + 1] = d;
        ord[j + 1] = o;
    }
    for (int k = 0; k < n; k++) {
        int id = ord[k];
        float wx, wy, height = 1.0f, lift = 0;
        const dsprite_t *s;
        bool invert = false;
        if (id < MAX_EN) {
            enemy_t *e = &g->en[id];
            wx = e->x;
            wy = e->y;
            s = enemy_sprite(g, e, &invert);
            height = e->type == E_IMP ? 0.95f : 0.72f;
            if (e->st == ES_DEAD) height = e->type == E_IMP ? 0.95f : 0.72f;
        } else if (id < MAX_EN + MAX_PR) {
            proj_t *p = &g->pr[id - MAX_EN];
            wx = p->x;
            wy = p->y;
            s = &fireball;
            height = 0.22f;
            lift = 0.35f;
            invert = (g->t & 2) != 0;
        } else {
            item_t *it = &g->it[id - MAX_EN - MAX_PR];
            wx = it->x;
            wy = it->y;
            s = it->type == IT_MED ? &it_med : (it->type == IT_AMMO ? &it_ammo : &it_shotgun);
            height = 0.32f;
        }
        float vx = wx - g->px, vy = wy - g->py;
        float tx = inv * (g->dy * vx - g->dx * vy);
        float ty = inv * (-g->ply * vx + g->plx * vy);
        if (ty < 0.2f) continue;
        int scx = (int)((SW / 2) * (1 + tx / ty));
        int floor_y = hz + (int)(VH / ty / 2);
        int h = (int)(VH / ty * height);
        int bottom = floor_y - (int)(VH / ty * lift);
        draw_billboard(s, scx, bottom, h, ty, invert);
    }
}

static void render_hud(doom_t *g, u8g2_t *u) {
    char buf[8];
    /* панель снизу */
    for (int y = VH; y < SH; y++)
        for (int x = 0; x < SW; x++) px_put(x, y, true);
    for (int x = 0; x < SW; x++) px_put(x, VH, false);
    u8g2_SetFont(u, u8g2_font_likeminecraft_te);
    u8g2_SetDrawColor(u, 0);
    /* здоровье: крестик + число */
    for (int k = -2; k <= 2; k++) {
        px_put(5 + k, 59, false);
        px_put(5, 59 + k, false);
    }
    snprintf(buf, sizeof(buf), "%d", g->hp < 0 ? 0 : g->hp);
    u8g2_DrawStr(u, 10, 63, buf);
    /* патроны */
    snprintf(buf, sizeof(buf), "%d", g->ammo);
    int w = u8g2_GetStrWidth(u, buf);
    u8g2_DrawStr(u, SW - 3 - w, 63, buf);
    for (int k = 0; k < 3; k++) {
        int bx = SW - 8 - w - k * 3;
        for (int y = 57; y <= 61; y++) px_put(bx, y, false);
        px_put(bx, 56, k & 1);
    }
    /* оружие словом */
    const char *wn = g->weapon == W_SHOTGUN ? "SG" : (g->weapon == W_PISTOL ? "PI" : "FI");
    u8g2_DrawStr(u, 34, 63, wn);
    snprintf(buf, sizeof(buf), "%d/%d", g->kills, g->total);
    w = u8g2_GetStrWidth(u, buf);
    u8g2_DrawStr(u, 92 - w, 63, buf);
    u8g2_SetDrawColor(u, 1);

    /* лицо по центру, наезжает на вид */
    const dsprite_t *f = &face_normal;
    if (g->hp <= 0) f = &face_dead;
    else if (g->hurt_t) f = &face_hurt;
    else if (g->grin_t) f = &face_grin;
    else if (g->hp < 40) f = (g->t / 20) & 1 ? &face_hurt : &face_normal;
    else if (g->look < 0) f = &face_left;
    else if (g->look > 0) f = &face_right;
    blit(f, SW / 2 - 7, SH - 14, SH, false);
}

static void render_weapon(doom_t *g) {
    const dsprite_t *s;
    bool firing = g->fire_t > 0;
    switch (g->weapon) {
    case W_SHOTGUN: s = firing ? &w_shotgun_f : &w_shotgun; break;
    case W_PISTOL: s = firing ? &w_pistol_f : &w_pistol; break;
    default: s = firing ? &w_fist_f : &w_fist; break;
    }
    int bx = (int)(sinf(g->bob * 0.5f) * 3);
    int by = (int)(fabsf(cosf(g->bob * 0.5f)) * 2) + (firing ? -2 : 0);
    blit(s, 70 + bx, VH - s->h + 5 + by, VH, false); /* справа, чтобы не закрывать прицел */
}

static void render_crosshair(void) {
    int cx = SW / 2, cy = VH / 2;
    /* две точки XOR — видно на любом фоне */
    for (int k = 2; k <= 3; k++) {
        uint8_t *p;
        p = &m_fb[(cy >> 3) * SW + cx - k];
        *p ^= (uint8_t)(1 << (cy & 7));
        p = &m_fb[(cy >> 3) * SW + cx + k];
        *p ^= (uint8_t)(1 << (cy & 7));
    }
}

/* ------------------------------------------------------------------ */
/* Логика                                                              */
/* ------------------------------------------------------------------ */

static void say(doom_t *g, const char *s) {
    g->msg = s;
    g->msg_t = 45;
}

static void hurt_player(doom_t *g, int dmg) {
    if (g->hp <= 0) return;
    g->hp -= dmg;
    g->hurt_t = 8;
    if (g->hp <= 0) {
        g->hp = 0;
        g->state = GS_DEAD;
        g->t = 0;
    }
}

static void rotate(doom_t *g, float a) {
    float c = cosf(a), s = sinf(a);
    float odx = g->dx;
    g->dx = g->dx * c - g->dy * s;
    g->dy = odx * s + g->dy * c;
    float opl = g->plx;
    g->plx = g->plx * c - g->ply * s;
    g->ply = opl * s + g->ply * c;
}

static void move_player(doom_t *g, float sp) {
    const float pad = 0.22f;
    float nx = g->px + g->dx * sp, ny = g->py + g->dy * sp;
    if (walkable(g, (int)(nx + (g->dx > 0 ? pad : -pad)), (int)g->py)) g->px = nx;
    if (walkable(g, (int)g->px, (int)(ny + (g->dy > 0 ? pad : -pad)))) g->py = ny;
    g->bob += 0.4f;
}

static void pick_weapon(doom_t *g) {
    if (g->has_shotgun && g->ammo >= 2) g->weapon = W_SHOTGUN;
    else if (g->ammo >= 1) g->weapon = W_PISTOL;
    else g->weapon = W_FIST;
}

/* враг, в которого сейчас смотрит прицел; NULL — никого */
static enemy_t *target(doom_t *g, float range, float tol, float *out_dist) {
    float inv = 1.0f / (g->plx * g->dy - g->dx * g->ply);
    enemy_t *best = NULL;
    float bd = range;
    for (int i = 0; i < g->n_en; i++) {
        enemy_t *e = &g->en[i];
        if (e->st >= ES_DYING) continue;
        float vx = e->x - g->px, vy = e->y - g->py;
        float tx = inv * (g->dy * vx - g->dx * vy);
        float ty = inv * (-g->ply * vx + g->plx * vy);
        if (ty < 0.2f || ty > bd) continue;
        int scx = (int)((SW / 2) * (1 + tx / ty));
        float half = (VH / ty) * 0.33f * tol + 1.5f;
        if (fabsf(scx - SW / 2) > half) continue;
        if (m_mem->zbuf[SW / 2] + 0.3f < ty) continue; /* за стеной */
        best = e;
        bd = ty;
    }
    if (out_dist) *out_dist = bd;
    return best;
}

static void damage_enemy(doom_t *g, enemy_t *e, int dmg) {
    e->hp -= dmg;
    if (e->hp <= 0) {
        e->st = ES_DYING;
        e->timer = 10;
        g->kills++;
        g->grin_t = 25;
    } else {
        e->st = ES_PAIN;
        e->timer = 6;
    }
}

/* стрельба сама, когда враг в прицеле */
static void auto_fire(doom_t *g) {
    if (g->cool) {
        g->cool--;
        return;
    }
    pick_weapon(g);
    float dist;
    float range = g->weapon == W_FIST ? 0.9f : 14.0f;
    float tol = g->weapon == W_SHOTGUN ? 1.5f : 1.0f;
    enemy_t *e = target(g, range, tol, &dist);
    if (!e) return;
    switch (g->weapon) {
    case W_SHOTGUN:
        g->ammo -= 2;
        damage_enemy(g, e, dist < 4 ? 4 : 2);
        g->cool = 22;
        break;
    case W_PISTOL:
        g->ammo -= 1;
        damage_enemy(g, e, 1);
        g->cool = 12;
        break;
    default:
        damage_enemy(g, e, 1);
        g->cool = 14;
        break;
    }
    g->fire_t = 5;
    /* выстрел будит всех в округе */
    for (int i = 0; i < g->n_en; i++) {
        enemy_t *o = &g->en[i];
        if (o->st == ES_IDLE) {
            float vx = o->x - g->px, vy = o->y - g->py;
            if (vx * vx + vy * vy < 49) o->st = ES_CHASE;
        }
    }
}

static void spawn_fireball(doom_t *g, enemy_t *e) {
    for (int i = 0; i < MAX_PR; i++) {
        proj_t *p = &g->pr[i];
        if (p->alive) continue;
        float vx = g->px - e->x, vy = g->py - e->y;
        float l = sqrtf(vx * vx + vy * vy);
        if (l < 0.01f) return;
        p->x = e->x;
        p->y = e->y;
        p->vx = vx / l * 0.11f;
        p->vy = vy / l * 0.11f;
        p->alive = 1;
        return;
    }
}

static void enemy_move(doom_t *g, enemy_t *e, float sp) {
    float vx = g->px - e->x, vy = g->py - e->y;
    float l = sqrtf(vx * vx + vy * vy);
    if (l < 0.01f) return;
    /* лёгкое виляние, чтобы не шли по линейке */
    float wob = ((int)((g->t + e->anim * 7) / 20) & 1) ? 0.35f : -0.35f;
    float mx = (vx / l) - (vy / l) * wob, my = (vy / l) + (vx / l) * wob;
    float nx = e->x + mx * sp, ny = e->y + my * sp;
    if (walkable(g, (int)(nx + (mx > 0 ? 0.25f : -0.25f)), (int)e->y)) e->x = nx;
    if (walkable(g, (int)e->x, (int)(ny + (my > 0 ? 0.25f : -0.25f)))) e->y = ny;
    /* враги тоже открывают двери */
    int cx = (int)(e->x + mx * 0.7f), cy = (int)(e->y + my * 0.7f);
    if (cx >= 0 && cy >= 0 && cx < MAPW && cy < MAPH && g->map[cy][cx] == C_DOOR) {
        door_t *d = door_at(g, cx, cy);
        if (d && d->open < 0.01f) d->open = 0.01f;
    }
}

static void update_enemies(doom_t *g) {
    for (int i = 0; i < g->n_en; i++) {
        enemy_t *e = &g->en[i];
        float vx = g->px - e->x, vy = g->py - e->y;
        float d2 = vx * vx + vy * vy;
        switch (e->st) {
        case ES_IDLE:
            /* проверяем видимость не каждый кадр — экономим время */
            if (((g->t + i) & 7) == 0 && d2 < 100 && line_of_sight(g, e->x, e->y, g->px, g->py)) e->st = ES_CHASE;
            break;
        case ES_CHASE:
            if (e->type == E_IMP) {
                if (d2 > 6.0f) enemy_move(g, e, 0.028f);
                if (e->cool) e->cool--;
                else if (d2 < 81 && line_of_sight(g, e->x, e->y, g->px, g->py)) {
                    e->st = ES_ATTACK;
                    e->timer = 12;
                }
            } else {
                if (d2 > 0.6f) enemy_move(g, e, 0.052f);
                else {
                    e->st = ES_ATTACK;
                    e->timer = 14;
                }
            }
            break;
        case ES_ATTACK:
            if (e->timer) e->timer--;
            if (e->type == E_IMP && e->timer == 6) spawn_fireball(g, e);
            if (e->type == E_BRUTE && e->timer == 7 && d2 < 1.3f) hurt_player(g, 8 + rnd() % 8);
            if (!e->timer) {
                e->st = ES_CHASE;
                e->cool = (uint8_t)(45 + rnd() % 45);
            }
            break;
        case ES_PAIN:
            if (e->timer) e->timer--;
            if (!e->timer) e->st = ES_CHASE;
            break;
        case ES_DYING:
            if (e->timer) e->timer--;
            if (!e->timer) e->st = ES_DEAD;
            break;
        default: break;
        }
    }
}

static void update_projectiles(doom_t *g) {
    for (int i = 0; i < MAX_PR; i++) {
        proj_t *p = &g->pr[i];
        if (!p->alive) continue;
        p->x += p->vx;
        p->y += p->vy;
        if (!walkable(g, (int)p->x, (int)p->y)) {
            p->alive = 0;
            continue;
        }
        float vx = g->px - p->x, vy = g->py - p->y;
        if (vx * vx + vy * vy < 0.12f) {
            p->alive = 0;
            hurt_player(g, 9 + rnd() % 7);
        }
    }
}

/* двери: открытие плавное, закрытие — тоже */
static void update_doors2(doom_t *g) {
    for (int i = 0; i < g->n_door; i++) {
        door_t *d = &g->door[i];
        float vx = d->x + 0.5f - g->px, vy = d->y + 0.5f - g->py;
        bool near = vx * vx + vy * vy < 2.2f;
        bool busy = (int)g->px == d->x && (int)g->py == d->y;
        for (int k = 0; k < g->n_en && !busy; k++)
            if (g->en[k].st < ES_DYING && (int)g->en[k].x == d->x && (int)g->en[k].y == d->y) busy = true;
        /* timer: 0 — стоит, 1 — открывается, 2.. — держится открытой, 255 — закрывается */
        (void)busy;
        if (near) d->timer = d->open >= 1 ? 90 : 1;
        if (d->timer == 1) {
            d->open += 0.07f;
            if (d->open >= 1) {
                d->open = 1;
                d->timer = 90;
            }
        } else if (d->timer > 1 && d->timer < 255) {
            if (busy) d->timer = 90;
            else if (--d->timer == 1) d->timer = 255;
        } else if (d->timer == 255) {
            if (busy) {
                d->timer = 1;
            } else {
                d->open -= 0.07f;
                if (d->open <= 0) {
                    d->open = 0;
                    d->timer = 0;
                }
            }
        } else if (d->open > 0 && d->open < 1) {
            d->timer = 1; /* враг толкнул дверь */
        }
    }
}

static void pickups(doom_t *g) {
    for (int i = 0; i < g->n_it; i++) {
        item_t *it = &g->it[i];
        if (!it->alive) continue;
        float vx = it->x - g->px, vy = it->y - g->py;
        if (vx * vx + vy * vy > 0.3f) continue;
        switch (it->type) {
        case IT_MED:
            if (g->hp >= 100) continue;
            g->hp = g->hp + 25 > 100 ? 100 : g->hp + 25;
            say(g, "+25 здоровья");
            break;
        case IT_AMMO:
            if (g->ammo >= 99) continue;
            g->ammo = g->ammo + 12 > 99 ? 99 : g->ammo + 12;
            say(g, "+12 патронов");
            break;
        default:
            g->has_shotgun = 1;
            g->ammo = g->ammo + 8 > 99 ? 99 : g->ammo + 8;
            say(g, "дробовик!");
            break;
        }
        it->alive = 0;
        g->grin_t = 15;
    }
}

static bool at_exit(doom_t *g) {
    for (int y = (int)g->py - 1; y <= (int)g->py + 1; y++)
        for (int x = (int)g->px - 1; x <= (int)g->px + 1; x++) {
            if (x < 0 || y < 0 || x >= MAPW || y >= MAPH || g->map[y][x] != C_EXIT) continue;
            float vx = x + 0.5f - g->px, vy = y + 0.5f - g->py;
            if (vx * vx + vy * vy < 0.66f) return true;
        }
    return false;
}

/* ------------------------------------------------------------------ */
/* Экраны                                                              */
/* ------------------------------------------------------------------ */

static void pill(u8g2_t *u, int x, int y, int w, int h) {
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawRBox(u, x, y, w, h, h / 2 - 1);
    u8g2_SetDrawColor(u, 1);
    u8g2_DrawRFrame(u, x, y, w, h, h / 2 - 1);
}

static void text_center(u8g2_t *u, int y, const char *s) { u8g2_DrawUTF8(u, (SW - u8g2_GetUTF8Width(u, s)) / 2, y, s); }

/* огонь как в заставке Doom: тепло ползёт вверх и гаснет */
static void fire_step(void) {
    uint8_t *f = m_mem->fire;
    for (int x = 0; x < FIRE_W; x++) f[(FIRE_H - 1) * FIRE_W + x] = 36;
    for (int y = 1; y < FIRE_H; y++) {
        for (int x = 0; x < FIRE_W; x++) {
            int src = y * FIRE_W + x;
            uint8_t v = f[src];
            uint16_t r = rnd() & 3;
            int dst = src - FIRE_W - (int)r + 1;
            if (dst < 0) dst = 0;
            f[dst] = v > (r & 1) ? (uint8_t)(v - (r & 1)) : 0;
        }
    }
}

static void fire_draw(void) {
    uint8_t *f = m_mem->fire;
    for (int y = 0; y < FIRE_H; y++)
        for (int x = 0; x < FIRE_W; x++) {
            int v = f[y * FIRE_W + x] * 17 / 36;
            if (v) px_put(x, SH - FIRE_H + y, dith(x, y, v));
        }
}

static void screen_title(doom_t *g, u8g2_t *u) {
    fire_step();
    fire_draw();
    blit(&logo, (SW - logo.w) / 2, 2, SH, false);
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    if ((g->t / 15) & 1) {
        pill(u, 22, 30, 84, 15);
        text_center(u, 42, "нажми центр");
    }
}

static void screen_intro(doom_t *g, u8g2_t *u) {
    char buf[32];
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    pill(u, 2, 0, SW - 4, 16);
    snprintf(buf, sizeof(buf), "%d: %s", g->level + 1, m_level_names[g->level]);
    text_center(u, 12, buf);
    u8g2_DrawUTF8(u, 4, 30, "< >  поворот");
    u8g2_DrawUTF8(u, 4, 43, "держи центр: идти");
    u8g2_DrawUTF8(u, 4, 56, "двойной тап: пауза");
    u8g2_SetFont(u, u8g2_font_likeminecraft_te);
    if ((g->t / 12) & 1) u8g2_DrawStr(u, SW - 18, 63, "GO");
}

static void screen_stats(doom_t *g, u8g2_t *u, const char *title) {
    char buf[32];
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    pill(u, 6, 4, SW - 12, 56);
    text_center(u, 19, title);
    snprintf(buf, sizeof(buf), "убито: %d из %d", g->kills, g->total);
    text_center(u, 34, buf);
    uint32_t s = g->lvl_frames / 30;
    snprintf(buf, sizeof(buf), "время %lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    text_center(u, 48, buf);
}

static void screen_pause(doom_t *g, u8g2_t *u) {
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    pill(u, 14, 6, SW - 28, 50);
    text_center(u, 20, "пауза");
    const char *items[2] = {"играть", "выйти"};
    for (int i = 0; i < 2; i++) {
        int y = 26 + i * 14;
        int w = u8g2_GetUTF8Width(u, items[i]);
        if (g->menu_sel == i) {
            u8g2_DrawRBox(u, (SW - w) / 2 - 8, y, w + 16, 13, 6);
            u8g2_SetDrawColor(u, 0);
        }
        u8g2_DrawUTF8(u, (SW - w) / 2, y + 11, items[i]);
        u8g2_SetDrawColor(u, 1);
    }
}

/* ------------------------------------------------------------------ */
/* Главный цикл                                                        */
/* ------------------------------------------------------------------ */

int doom_run(void) {
    m_mem = mui_mem_malloc(sizeof(doom_mem_t));
    if (!m_mem) return 0;
    memset(m_mem, 0, sizeof(doom_mem_t));
    doom_t *g = &m_mem->g;
    u8g2_t *u = &mui()->u8g2;
    m_rng = (uint16_t)(app_timer_cnt_get() | 1);
    g->state = GS_TITLE;

    bool prev_c = true; /* кнопку ещё держат после выбора игры в меню */
    uint16_t held = 100; /* отпускание кнопки из меню — не нажатие */
    uint8_t last_tap = 0; /* кадров с прошлого короткого нажатия */
    bool quit = false;

    while (!quit) {
        uint32_t t0 = app_timer_cnt_get();
        JOY_idle();

        bool l = JOY_left_pressed(), r = JOY_right_pressed(), c = JOY_act_pressed();
        bool press = c && !prev_c;
        bool release = !c && prev_c;
        bool tap = release && held < 8; /* короткое нажатие */
        if (c) held++;
        if (release) held = 0;
        prev_c = c;
        if (l || r || c) nrf_pwr_mgmt_feed();
        if (last_tap < 255) last_tap++;
        g->t++;

        /* на экранах-меню держать центр 3 с — выйти, как в других играх */
        if (g->state != GS_PLAY && g->state != GS_PAUSE && JOY_exit()) break;

        m_fb = u8g2_GetBufferPtr(u);
        u8g2_ClearBuffer(u);
        u8g2_SetDrawColor(u, 1);

        switch (g->state) {
        case GS_TITLE:
            screen_title(g, u);
            if (tap) {
                new_game(g);
                g->state = GS_INTRO;
                g->t = 0;
            }
            break;

        case GS_INTRO:
            screen_intro(g, u);
            if (tap || g->t > 150) {
                g->state = GS_PLAY;
                g->t = 0;
                last_tap = 255;
            }
            break;

        case GS_PLAY: {
            g->lvl_frames++;
            /* двойной тап — пауза */
            if (tap) {
                if (last_tap < 12) {
                    g->state = GS_PAUSE;
                    g->menu_sel = 0;
                }
                last_tap = 0;
            }
            if (l || r) {
                g->turn = g->turn < 0.11f ? g->turn + 0.012f : 0.11f;
                if (g->turn < 0.05f) g->turn = 0.05f;
                rotate(g, l ? -g->turn : g->turn);
                g->look = l ? -1 : 1;
            } else {
                g->turn = 0;
                g->look = 0;
            }
            if (c && held > 2) move_player(g, 0.085f);
            update_doors2(g);
            update_enemies(g);
            update_projectiles(g);
            pickups(g);
            if (g->fire_t) g->fire_t--;
            if (g->hurt_t) g->hurt_t--;
            if (g->grin_t) g->grin_t--;
            if (g->msg_t) g->msg_t--;

            int hz = VH / 2 + (int)(sinf(g->bob) * 1.2f);
            render_world(g, hz);
            render_things(g, hz);
            if (g->state == GS_PLAY) auto_fire(g);
            render_crosshair();
            render_weapon(g);
            render_hud(g, u);
            if (g->msg_t) {
                u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
                int w = u8g2_GetUTF8Width(u, g->msg);
                pill(u, (SW - w) / 2 - 6, 0, w + 12, 14);
                u8g2_DrawUTF8(u, (SW - w) / 2, 11, g->msg);
            }
            /* вспышка при попадании */
            if (g->hurt_t > 5)
                for (int i = 0; i < SW * (VH / 8); i++) m_fb[i] ^= 0xFF;
            if (at_exit(g)) {
                g->state = g->level + 1 >= LEVELS ? GS_WIN : GS_DONE;
                g->t = 0;
            }
            break;
        }

        case GS_PAUSE: {
            int hz = VH / 2;
            render_world(g, hz);
            render_things(g, hz);
            render_hud(g, u);
            screen_pause(g, u);
            if (l || r) {
                if (g->t & 1) g->menu_sel = l ? 0 : 1;
            }
            if (tap) {
                if (g->menu_sel == 0) {
                    g->state = GS_PLAY;
                    last_tap = 255;
                } else {
                    quit = true;
                }
            }
            break;
        }

        case GS_DEAD:
            render_world(g, VH - 6);
            render_things(g, VH - 6);
            render_hud(g, u);
            if (g->t > 20) {
                u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
                pill(u, 14, 8, SW - 28, 30);
                text_center(u, 21, "ты погиб");
                text_center(u, 34, "центр: заново");
                if (tap) {
                    uint8_t lvl = g->level;
                    g->hp = 100;
                    g->ammo = g->ammo < 30 ? 30 : g->ammo;
                    load_level(g, lvl);
                    g->state = GS_INTRO;
                    g->t = 0;
                }
            }
            break;

        case GS_DONE:
            screen_stats(g, u, "уровень пройден");
            if (g->t > 30 && tap) {
                load_level(g, (uint8_t)(g->level + 1));
                g->state = GS_INTRO;
                g->t = 0;
            }
            break;

        case GS_WIN:
            fire_step();
            fire_draw();
            screen_stats(g, u, "ад зачищен!");
            if (g->t > 30 && tap) {
                g->state = GS_TITLE;
                g->t = 0;
            }
            break;
        }

        u8g2_SendBuffer(u);
        uint32_t elapsed = app_timer_cnt_diff_compute(app_timer_cnt_get(), t0);
        uint32_t frame_ticks = APP_TIMER_TICKS(FRAME_MS);
        if (elapsed < frame_ticks) nrf_delay_ms((frame_ticks - elapsed) * 1000 / APP_TIMER_CLOCK_FREQ + 1);
    }
    mui_mem_free(m_mem);
    m_mem = NULL;
    return 0;
}
