/*
 * Wall Run Parkour — псевдо-3D бег по стенам по мотивам Roblox-плейса Спектры.
 *
 * Камера из-за спины, коридор между двумя стенами в перспективе.
 * Персонаж сам бежит по стене; < / > — прыжок на левую/правую стену,
 * центр — суперсила. Держать центр 3 с — выход.
 *
 * Этапы: Пустыня, Вулкан, Океан, Штормовой шпиль.
 * Силы: Проекционное колдовство, Сандевистан, Чидори, Кунай-телепорт,
 *       Тёмный попутчик, 8 секунд, Пичфазз.
 */

#include "wall_runner.h"

#include <stdio.h>
#include <string.h>

#include "../common/driver.h"
#include "app_timer.h"
#include "mui_core.h"
#include "mui_mem.h"
#include "nrf_delay.h"
#include "nrf_pwr_mgmt.h"
#include "wr_sprites.h"

extern const uint8_t u8g2_font_likeminecraft_te[];

/* ================================================================== */
/* Константы проекции                                                  */
/* ================================================================== */

#define SW 128
#define SH 64
#define VPX 64   /* точка схода */
#define VPY 16
#define KX 56    /* полуширина коридора на z=1 */
#define HF 46    /* высота камеры над полом (пол на z=1 -> y=62) */
#define HT 72    /* высота стен */

#define FX(v) ((int32_t)((v) * 256))
#define ZMAX FX(14)
#define ZP FX(1.3) /* глубина, на которой бежит игрок */
#define PLAYER_H 17 /* высота игрока над полом */

#define FRAME_MS 33

/* ================================================================== */
/* Этапы и силы                                                        */
/* ================================================================== */

typedef enum { ST_DESERT, ST_VOLCANO, ST_OCEAN, ST_STORM, ST_COUNT } stage_id_t;

typedef struct {
    const char *name;
    int32_t length; /* fx: длина трассы */
    int32_t speed;  /* fx: базовая скорость за кадр */
    uint8_t density;
    uint8_t stars;
} stage_info_t;

static const stage_info_t m_stages[ST_COUNT] = {
    {"Пустыня", FX(150), FX(0.11), 0, 1},
    {"Вулкан", FX(180), FX(0.13), 1, 2},
    {"Океан", FX(200), FX(0.15), 2, 3},
    {"\x01тормовой шпиль", FX(230), FX(0.17), 3, 4}, /* \x01 = рисуем «Ш» сами: её нет в шрифте */
};

typedef enum {
    PW_PROJECTION,
    PW_SANDEVISTAN,
    PW_CHIDORI,
    PW_KUNAI,
    PW_DARK,
    PW_8SEC,
    PW_PEACH,
    PW_COUNT
} power_id_t;

typedef struct {
    const char *name;
    const char *line1;
    const char *line2;
    uint16_t dur; /* кадров */
    uint16_t cd;  /* кадров перезарядки */
} power_info_t;

static const power_info_t m_powers[PW_COUNT] = {
    {"Проекц. колдовство", "24 кадра в секунду:", "скорость x2, неуязвим", 120, 420},
    {"Сандевистан", "мир замедляется,", "а ты - нет", 180, 540},
    {"Чидори", "рывок с молнией,", "сносит препятствия", 75, 360},
    {"Кунай-телепорт", "1: бросок куная", "2: телепорт к нему", 30, 240},
    {"Тёмный попутчик", "охота: препятствия", "режутся, +кристаллы", 150, 480},
    {"8 секунд", "умрёшь за 8 с -", "время отмотается", 240, 600},
    {"Пичфазз", "левитация над", "всеми ловушками", 120, 420},
};

/* выбор сохраняется, пока брелок не уснёт */
static uint8_t m_sel_power = PW_PROJECTION;
static uint8_t m_sel_stage = ST_DESERT;
static uint32_t m_best[ST_COUNT];

/* ================================================================== */
/* Препятствия                                                         */
/* ================================================================== */

typedef enum { HZ_NONE, HZ_WALL, HZ_GAP, HZ_AIR, HZ_CRYSTAL, HZ_KUNAI } hz_type_t;

typedef struct {
    uint8_t type;
    uint8_t side; /* 0 — левая стена, 1 — правая */
    uint8_t var;  /* вариант внешнего вида */
    int32_t z;    /* fx: абсолютная позиция на трассе */
    int32_t len;  /* fx: длина вдоль трассы */
} hazard_t;

#define MAX_HZ 24

/* ================================================================== */
/* Состояние игры                                                      */
/* ================================================================== */

typedef enum { GS_MENU, GS_PICK_POWER, GS_PICK_STAGE, GS_PLAY, GS_DEAD, GS_WIN } gstate_t;

typedef struct {
    int32_t pos;
    uint8_t side;
    hazard_t hz[MAX_HZ];
    uint16_t crystals;
} snapshot_t;

typedef struct {
    gstate_t state;
    uint8_t menu_sel;
    uint32_t t; /* анимационный счётчик */

    /* трасса */
    uint8_t stage;
    int32_t pos;     /* fx: сколько пробежали */
    int32_t spawn_z; /* fx: до куда уже насоздавали препятствий */
    uint8_t last_wall_side;
    hazard_t hz[MAX_HZ];

    /* игрок */
    uint8_t side;
    uint8_t jumping;
    uint8_t jump_t;
    uint8_t jump_from;
    uint16_t crystals;

    /* сила */
    uint8_t power;
    uint16_t pw_left; /* сколько ещё действует */
    uint16_t pw_cd;   /* перезарядка */
    uint16_t invuln;
    uint8_t kunai_out; /* кунай брошен, ждём телепорт */
    uint16_t kunai_timer;
    uint8_t flash;

    /* 8 секунд */
    uint8_t snap_valid;
    snapshot_t snap;

    uint16_t end_anim;
} game_t;


/* ================================================================== */
/* Низкоуровневое рисование прямо в буфер u8g2                         */
/* ================================================================== */

static uint8_t *m_fb;
static bool m_invert = false;

static const uint8_t m_bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static inline void px_set(int x, int y) {
    if ((unsigned)x < SW && (unsigned)y < SH) m_fb[(y >> 3) * SW + x] |= (uint8_t)(1 << (y & 7));
}
static inline void px_clr(int x, int y) {
    if ((unsigned)x < SW && (unsigned)y < SH) m_fb[(y >> 3) * SW + x] &= (uint8_t)~(1 << (y & 7));
}
static inline void px_xor(int x, int y) {
    if ((unsigned)x < SW && (unsigned)y < SH) m_fb[(y >> 3) * SW + x] ^= (uint8_t)(1 << (y & 7));
}
static inline void px_put(int x, int y, bool on) {
    if (on) px_set(x, y);
    else px_clr(x, y);
}
/* плотность 0..16 по Байеру */
static inline bool dith(int x, int y, int density) { return density > m_bayer[y & 3][x & 3]; }

static uint32_t hash2(int32_t a, int32_t b) {
    uint32_t h = (uint32_t)a * 374761393u + (uint32_t)b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static uint16_t m_rng = 0xACE1;
static uint16_t rnd16(void) {
    m_rng ^= (uint16_t)(m_rng << 7);
    m_rng ^= (uint16_t)(m_rng >> 9);
    m_rng ^= (uint16_t)(m_rng << 8);
    return m_rng;
}
static int32_t rnd_range(int32_t lo, int32_t hi) { return lo + (int32_t)(rnd16() % (uint16_t)(hi - lo + 1)); }

/* mode: 0 — стереть, 1 — нарисовать, 2 — инвертировать */
static void line(int x0, int y0, int x1, int y1, uint8_t mode) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 400; guard++) {
        if (mode == 0) px_clr(x0, y0);
        else if (mode == 1) px_set(x0, y0);
        else px_xor(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void disc(int cx, int cy, int r, int density, bool outline) {
    if (r < 1) {
        px_set(cx, cy);
        return;
    }
    for (int y = -r; y <= r; y++) {
        for (int x = -r; x <= r; x++) {
            int d2 = x * x + y * y;
            if (d2 <= r * r) {
                bool edge = d2 > (r - 1) * (r - 1);
                if (outline && edge) px_set(cx + x, cy + y);
                else px_put(cx + x, cy + y, dith(cx + x, cy + y, density));
            }
        }
    }
}

/* ================================================================== */
/* Проекция                                                            */
/* ================================================================== */

/* всё крупное — в куче интерфейса, только пока игра запущена */
typedef struct {
    game_t g;
    int16_t col_top[SW], col_bot[SW];
    int32_t col_z[SW];  /* fx глубина стены в колонке, 0 = центр */
    int32_t row_z[SH];  /* fx глубина пола в строке */
    int16_t row_hw[SH]; /* полуширина пола в строке, px */
    bool gap_col[SW];
} wr_mem_t;

static wr_mem_t *m_mem;
#define m_g (m_mem->g)
#define m_col_top (m_mem->col_top)
#define m_col_bot (m_mem->col_bot)
#define m_col_z (m_mem->col_z)
#define m_row_z (m_mem->row_z)
#define m_row_hw (m_mem->row_hw)
#define m_gap_col (m_mem->gap_col)

static void build_tables(void) {
    for (int x = 0; x < SW; x++) {
        int dx = x < VPX ? VPX - x : x - VPX;
        if (dx == 0) {
            m_col_z[x] = 0;
            m_col_top[x] = VPY;
            m_col_bot[x] = VPY;
            continue;
        }
        m_col_z[x] = (KX * 256) / dx;
        m_col_top[x] = (int16_t)(VPY - HT * dx / KX);
        m_col_bot[x] = (int16_t)(VPY + HF * dx / KX);
    }
    for (int y = 0; y < SH; y++) {
        if (y <= VPY) {
            m_row_z[y] = 0;
            m_row_hw[y] = 0;
            continue;
        }
        m_row_z[y] = (HF * 256) / (y - VPY);
        m_row_hw[y] = (int16_t)(KX * (y - VPY) / HF);
    }
}

/* экранные координаты точки в коридоре; xw: -256..256 (левая..правая стена) */
static int scr_x(int32_t zr, int xw_q8) {
    if (zr < FX(0.3)) zr = FX(0.3);
    return VPX + (int)(((int32_t)xw_q8 * KX) / zr);
}
static int scr_y(int32_t zr, int h) {
    if (zr < FX(0.3)) zr = FX(0.3);
    return VPY + (int)(((int32_t)(HF - h) * 256) / zr);
}

/* ================================================================== */
/* Фон: стены, пол, небо                                               */
/* ================================================================== */


static void mark_gaps(game_t *g) {
    memset(m_gap_col, 0, sizeof(m_gap_col));
    for (int i = 0; i < MAX_HZ; i++) {
        hazard_t *h = &g->hz[i];
        if (h->type != HZ_GAP) continue;
        int32_t z1 = h->z - g->pos, z2 = z1 + h->len;
        for (int x = 0; x < SW; x++) {
            if (m_col_z[x] == 0) continue;
            bool left = x < VPX;
            if ((h->side == 0) != left) continue;
            if (m_col_z[x] >= z1 && m_col_z[x] <= z2) m_gap_col[x] = true;
        }
    }
}

static bool floor_tex(uint8_t stage, int x, int y, int32_t zr, int xw, uint32_t t, int32_t pos) {
    /* пол светлый, рисунок тёмный — так персонаж и препятствия читаются */
    int32_t zw = zr + pos; /* мировая глубина */
    int fog = (int)(zr * 16 / ZMAX);
    if (fog > 15) fog = 15;
    switch (stage) {
    case ST_DESERT: {
        /* песок: волнистая рябь дюн */
        int32_t ph = (zw >> 5) + ((xw * xw) >> 11) + (xw >> 4);
        int k = (int)(ph & 15);
        if (k == 0 && fog < 13) return true;
        if (k == 1 && fog < 8) return ((x + y) & 1);
        return dith(x, y, fog > 10 ? 0 : 1);
    }
    case ST_VOLCANO: {
        /* лава: светится, по ней плывут тёмные плиты корки */
        uint32_t h = hash2((int32_t)((zw + (int32_t)t * 3) >> 7), (xw + 256) >> 5);
        int crust = (int)(h & 15);
        if (crust < 6) return fog < 12 ? true : dith(x, y, 6);
        if (crust < 8) return dith(x, y, 8);
        return false;
    }
    case ST_OCEAN: {
        /* вода: тёмные гребни волн бегут к камере, пена у стен */
        int32_t ph = (zw >> 4) + (int32_t)(t >> 1) + ((xw * 3) >> 6);
        int k = (int)(((ph % 20) + 20) % 20);
        if (xw < -230 || xw > 230) return (hash2((int32_t)(zw >> 4), (int32_t)(t >> 2)) & 1) ? false : true;
        if (k == 0 && fog < 14) return true;
        if (k == 1 && fog < 9) return ((x + y) & 1);
        return false;
    }
    default: {
        /* шторм: клубящиеся облака под шпилем */
        uint32_t h = hash2((int32_t)((zw + (int32_t)t * 6) >> 7), (xw + 256) >> 5);
        int d = (int)(h & 7) + 3 - fog / 3;
        return dith(x, y, d);
    }
    }
}

static bool wall_tex(uint8_t stage, int x, int y, int32_t zr, int32_t pos) {
    /* стены тёмные, кладка — белыми швами, вдали растворяются в светлом тумане */
    int32_t u = zr + pos;
    int h = HF - (int)(((int32_t)(y - VPY) * zr) >> 8); /* высота над полом */
    int fog = (int)(zr * 16 / ZMAX);
    if (fog > 15) fog = 15;
    int brick_h = 8;
    int row = (h >= 0 ? h : h - (brick_h - 1)) / brick_h;
    int32_t uu = u + ((row & 1) ? FX(0.5) : 0);
    int fr = (int)(uu & 0xFF);
    bool mortar_h = (((h % brick_h) + brick_h) % brick_h) == 0;
    bool mortar_v = fr < (26 - fog);

    if (fog >= 11) {
        /* туман вдали */
        return dith(x, y, 16 - (fog - 10) * 3);
    }
    switch (stage) {
    case ST_VOLCANO:
        /* базальт с огненными прожилками */
        if ((hash2((int32_t)(u >> 7), row) & 15) == 0 && ((y + (int)(u >> 6)) % 3 == 0)) return false;
        break;
    case ST_OCEAN:
        /* водоросли и ракушки у воды */
        if (h < 8 && (hash2((int32_t)(u >> 6), h >> 1) & 3) == 0) return false;
        break;
    case ST_STORM:
        /* металлические плиты: крупнее, с заклёпками */
        if (mortar_v) return (h & 3) != 0;
        if (((h % 16) + 16) % 16 == 0) return false;
        if (zr < FX(2.2)) return dith(x, y, 8);
        return true;
    case ST_DESERT:
        /* песчаник: швы шире, кладка чуть светлее */
        if (!mortar_h && !mortar_v && fog < 6) return dith(x, y, 13);
        break;
    default:
        break;
    }
    if (mortar_h || mortar_v) return false;
    /* ближний участок стены — полутон, чтобы тёмный силуэт персонажа на нём выделялся */
    if (zr < FX(2.2)) return dith(x, y, 7);
    if (zr < FX(3.0)) return dith(x, y, 11);
    return true;
}

static void sky_pixel(uint8_t stage, int x, int y, uint32_t t, bool lightning) {
    /* даль в центре — светлый просвет в конце коридора, как на референсе */
    int dx = x - VPX, dy = y - VPY;
    int r2 = dx * dx + dy * dy * 3;
    bool on;
    switch (stage) {
    case ST_STORM:
        on = lightning ? false : dith(x, y, 6 + (int)(hash2((x + (int)t) >> 3, y >> 2) & 3));
        break;
    case ST_VOLCANO:
        on = dith(x, y, r2 < 60 ? 0 : 4);
        if ((hash2(x, (int)(y + t / 2)) & 63) == 0) on = false; /* пепел */
        break;
    default:
        on = dith(x, y, r2 < 50 ? 0 : (r2 < 200 ? 1 : 3));
        break;
    }
    px_put(x, y, on);
}

static void render_world(game_t *g, bool lightning) {
    for (int y = 0; y < SH; y++) {
        int32_t fz = m_row_z[y];
        int hw = m_row_hw[y];
        for (int x = 0; x < SW; x++) {
            int dxp = x - VPX;
            bool is_floor = (y > VPY) && (dxp > -hw) && (dxp < hw);
            if (is_floor) {
                int xw = hw ? (dxp * 256) / hw : 0;
                px_put(x, y, floor_tex(g->stage, x, y, fz, xw, g->t, g->pos));
                continue;
            }
            int32_t cz = m_col_z[x];
            bool in_wall = cz && cz < ZMAX && y >= m_col_top[x] && y <= m_col_bot[x];
            if (in_wall && !m_gap_col[x]) {
                px_put(x, y, wall_tex(g->stage, x, y, cz, g->pos));
            } else if (in_wall) {
                px_put(x, y, dith(x, y, 2)); /* провал в стене */
            } else {
                sky_pixel(g->stage, x, y, g->t, lightning);
            }
        }
    }
    /* кромки провалов */
    for (int x = 1; x < SW; x++) {
        if (m_gap_col[x] != m_gap_col[x - 1]) {
            int xx = m_gap_col[x] ? x : x - 1;
            int y0 = m_col_top[xx] < 0 ? 0 : m_col_top[xx];
            for (int y = y0; y <= m_col_bot[xx] && y < SH; y++) px_set(xx, y);
        }
    }
}

/* ================================================================== */
/* Препятствия: отрисовка                                              */
/* ================================================================== */

static void draw_wall_hazard(game_t *g, hazard_t *h) {
    int32_t z1 = h->z - g->pos, z2 = z1 + h->len;
    if (z2 < FX(0.4) || z1 > ZMAX) return;
    if (z1 < FX(0.4)) z1 = FX(0.4);
    if (z2 > ZMAX) z2 = ZMAX;
    int dir = h->side ? -1 : 1; /* смотрят внутрь коридора */
    int xw = h->side ? 256 : -256;
    /* от дальних к ближним, чтобы ближние перекрывали */
    for (int32_t z = z2; z >= z1; z -= FX(0.3)) {
        int wx = scr_x(z, xw);
        int ytop = scr_y(z, PLAYER_H + 13);
        int ybot = scr_y(z, PLAYER_H - 11);
        int len = (int)((FX(5) * 256 / z) >> 8);
        if (len < 2) len = 2;
        int ymid = (ytop + ybot) / 2;
        switch (g->stage) {
        case ST_DESERT: {
            /* кактус: белый ствол с тёмным контуром и иголками */
            int r = len / 2 + 1;
            for (int y = ytop; y <= ybot; y++) {
                for (int k = 0; k <= r; k++) px_put(wx + dir * k, y, k == r);
                if (((y + (int)(z >> 6)) & 3) == 0) px_set(wx + dir * (r + 1), y);
            }
            for (int k = 0; k <= r; k++) px_set(wx + dir * k, ytop);
            break;
        }
        case ST_VOLCANO:
            /* струя огня: белое пламя с тёмными языками */
            for (int y = ytop; y <= ybot; y++) {
                int fl = len + (int)(hash2(y >> 1, (int)g->t) & 3);
                line(wx, y, wx + dir * fl, y, 0);
                if (((y + (int)g->t) & 3) == 0) px_set(wx + dir * fl, y);
            }
            break;
        case ST_OCEAN: {
            /* морской ёж: белый шар с тёмными иглами */
            int r = len / 2 + 1;
            disc(wx + dir * r, ymid, r, 0, true);
            for (int k = 0; k < 7; k++) {
                int a = k * 2 - 6;
                line(wx + dir * r, ymid, wx + dir * (r + r * (6 - (a < 0 ? -a : a)) / 6), ymid + a * r / 4, 1);
            }
            break;
        }
        default:
            /* электропанель: белые разряды */
            for (int y = ytop; y < ybot; y += 2) {
                int j = (int)(hash2(y, (int)g->t) % (uint32_t)(len + 1));
                line(wx, y, wx + dir * j, y + 1, 0);
            }
            break;
        }
        /* белый шип-треугольник с тёмным краем — опасность видна на любом этапе */
        for (int y = ytop; y <= ybot; y++) {
            int span = (y <= ymid) ? (y - ytop) * len / (ymid - ytop + 1) : (ybot - y) * len / (ybot - ymid + 1);
            line(wx, y, wx + dir * span, y, 0);
            px_set(wx + dir * span, y);
        }
    }
}

static void draw_air_hazard(game_t *g, hazard_t *h) {
    int32_t zr = h->z - g->pos;
    if (zr < FX(0.5) || zr > ZMAX) return;
    int cx = VPX;
    int s = (int)((FX(7) * 256 / zr) >> 8); /* масштаб */
    if (s < 1) s = 1;
    int y_floor = scr_y(zr, 0);
    int y_player = scr_y(zr, PLAYER_H);
    switch (g->stage) {
    case ST_DESERT: {
        /* песчаный смерч: кольца шире кверху, виляет */
        int wob = (int)(hash2((int)(g->t >> 2), 1) & 3) - 1;
        for (int k = 0; k < 8; k++) {
            int yy = y_floor - k * s / 2;
            int rw = 1 + (k + 2) * s / 6;
            int xc = cx + wob * k / 3;
            line(xc - rw, yy, xc + rw, yy, ((k + (int)(g->t / 2)) & 1) ? 1 : 2);
        }
        break;
    }
    case ST_VOLCANO: {
        /* падающий валун с огненным хвостом */
        int r = s;
        disc(cx, y_player, r, 10, true);
        for (int k = 1; k < 4; k++)
            line(cx - r / 2 + k, y_player - r - k * 3, cx + r / 2 - k, y_player - r - k * 3, 2);
        px_clr(cx - r / 3, y_player - r / 3);
        break;
    }
    case ST_OCEAN: {
        if (h->var & 1) {
            /* щупальце кракена с присосками */
            for (int k = 0; k <= 10; k++) {
                int yy = y_floor - k * s * 4 / 10;
                int xx = cx + (int)((k * k * s) / 60) * ((h->var & 2) ? 1 : -1) +
                         (int)(hash2(k, (int)(g->t >> 3)) & 1);
                int r = (s * (12 - k)) / 18;
                disc(xx, yy, r < 1 ? 1 : r, 13, true);
                if (r > 1 && (k & 1)) px_clr(xx, yy);
            }
        } else {
            /* акула выпрыгивает из воды */
            int ph = (int)((g->t >> 1) % 16);
            int lift = ph < 8 ? ph : 16 - ph;
            int yy = y_player + s - lift * s / 6;
            disc(cx, yy, s, 12, true);
            line(cx - s, yy, cx - s - s / 2, yy - s / 2, 1);
            line(cx - s, yy, cx - s - s / 2, yy + s / 2, 1);
            line(cx, yy - s, cx + s / 3, yy - 2 * s, 1);
            line(cx + s / 3, yy - 2 * s, cx + s / 2, yy - s, 1);
            px_clr(cx + s / 2, yy - s / 4);
            for (int k = -s; k <= s; k += 2) px_clr(cx + k, y_floor);
        }
        break;
    }
    default: {
        /* молния: зигзаг сверху до пола */
        int xx = cx, yy = 0;
        for (int k = 0; k < 6; k++) {
            int nx = cx + (int)(hash2(k, (int)(g->t >> 1)) % (uint32_t)(s + 1)) - s / 2;
            int ny = y_floor * (k + 1) / 6;
            line(xx, yy, nx, ny, 1);
            line(xx + 1, yy, nx + 1, ny, 0);
            xx = nx;
            yy = ny;
        }
        line(cx - s, y_floor, cx + s, y_floor, 1);
        break;
    }
    }
}

static void draw_crystal(game_t *g, hazard_t *h) {
    int32_t zr = h->z - g->pos;
    if (zr < FX(0.5) || zr > ZMAX) return;
    int s = (int)((FX(3) * 256 / zr) >> 8);
    if (s < 1) s = 1;
    int cx = VPX, cy = scr_y(zr, PLAYER_H + 4);
    int spin = (int)((g->t >> 2) & 3);
    int hw = spin == 0 ? s : (spin == 2 ? s / 3 : s * 2 / 3);
    line(cx - hw, cy, cx, cy - s - 1, 1);
    line(cx, cy - s - 1, cx + hw, cy, 1);
    line(cx + hw, cy, cx, cy + s + 1, 1);
    line(cx, cy + s + 1, cx - hw, cy, 1);
    if (s > 2) px_clr(cx, cy);
}

static void draw_kunai(game_t *g, hazard_t *h) {
    int32_t zr = h->z - g->pos;
    if (zr < FX(0.5) || zr > ZMAX) return;
    int x = scr_x(zr, h->side ? 200 : -200);
    int y = scr_y(zr, PLAYER_H + 6);
    int s = (int)((FX(3) * 256 / zr) >> 8) + 1;
    line(x, y - s, x, y + s, 1);
    line(x - s / 2, y - s / 2, x + s / 2, y - s / 2, 1);
    if ((g->t >> 2) & 1) disc(x, y + s + 1, 1, 0, true); /* мигающая метка */
}

/* ================================================================== */
/* Персонаж                                                            */
/* ================================================================== */

typedef enum { SPR_NORMAL, SPR_GHOST, SPR_ECHO } spr_mode_t;

static void blit_sprite(const wr_sprite_t *sp, int ox, int oy, spr_mode_t mode, bool light_hair) {
    for (int y = 0; y < WR_SPR_H; y++) {
        for (int x = 0; x < WR_SPR_W; x++) {
            int i = y * WR_SPR_ROW + (x >> 3);
            uint8_t b = (uint8_t)(1 << (x & 7));
            if (!(sp->mask[i] & b)) continue;
            bool ink = (sp->ink[i] & b) != 0;
            int X = ox + x, Y = oy + y;
            if (mode == SPR_GHOST) {
                if (ink && ((X + Y) & 1)) px_set(X, Y);
                continue;
            }
            if (mode == SPR_ECHO) {
                if (ink && ((X & 1) == 0) && ((Y & 1) == 0)) px_set(X, Y);
                continue;
            }
            if (ink && light_hair && (sp->hair[i] & b)) {
                px_put(X, Y, ((X + Y) & 1) != 0); /* светлые волосы (Наоя) */
            } else {
                px_put(X, Y, ink);
            }
        }
    }
}

static void player_screen_pos(game_t *g, int *ox, int *oy, uint8_t *spr) {
    int wl = scr_x(ZP, -256), wr = scr_x(ZP, 256);
    int ybase = scr_y(ZP, PLAYER_H) - WR_SPR_H / 2;
    int lx = wl - 2;              /* ноги касаются левой стены */
    int rx = wr - WR_SPR_W + 3;   /* ...правой */
    uint8_t run = (uint8_t)((g->t >> 2) & 3);

    if (g->power == PW_PEACH && g->pw_left) {
        /* левитация по центру коридора */
        *ox = VPX - WR_SPR_W / 2;
        *oy = ybase - 4 + (int)((g->t >> 3) & 1);
        *spr = (uint8_t)(WR_SPR_JUMP0_L + (g->side ? 1 : 0));
        return;
    }
    if (!g->jumping) {
        *ox = g->side ? rx : lx;
        *oy = ybase;
        *spr = (uint8_t)(run * 2 + (g->side ? 1 : 0));
        return;
    }
    int t = g->jump_t, T = 10;
    int fx = g->jump_from ? rx : lx, tx = g->jump_from ? lx : rx;
    *ox = fx + (tx - fx) * t / T;
    int arc = (t * (T - t)) * 16 / (T * T); /* 0..4..0 */
    *oy = ybase - arc * 3;
    *spr = (uint8_t)((t < T / 2 ? WR_SPR_JUMP0_L : WR_SPR_JUMP1_L) + (g->side ? 1 : 0));
}

static void draw_power_look(game_t *g, const wr_sprite_t *sp, int ox, int oy) {
    int hx = ox + sp->anchor[0], hy = oy + sp->anchor[1];
    int h1x = ox + sp->anchor[2], h1y = oy + sp->anchor[3];
    int h2x = ox + sp->anchor[4], h2y = oy + sp->anchor[5];
    int bx = ox + sp->anchor[6], by = oy + sp->anchor[7];
    bool active = g->pw_left > 0;

    switch (g->power) {
    case PW_SANDEVISTAN:
        /* имплант вдоль позвоночника */
        for (int k = -4; k <= 4; k += 2) px_clr(bx, by + k);
        break;
    case PW_CHIDORI: {
        int n = active ? 6 : 2;
        for (int k = 0; k < n; k++) {
            int ex = h1x + (int)(rnd16() % 9) - 4, ey = h1y + (int)(rnd16() % 9) - 4;
            line(h1x, h1y, ex, ey, active ? 2 : 1);
        }
        break;
    }
    case PW_KUNAI:
        line(h2x, h2y, h2x + 3, h2y + 4, 1);
        px_clr(h2x + 1, h2y + 1);
        break;
    case PW_DARK:
        line(h2x, h2y, h2x + 4, h2y - 2, 1); /* нож */
        px_clr(h2x + 2, h2y - 1);
        break;
    case PW_8SEC: {
        /* часики над головой */
        int cx = hx, cy = hy - 8;
        disc(cx, cy, 3, 0, true);
        int ph = (int)((g->t >> 2) & 3);
        static const int8_t ax[4] = {0, 2, 0, -2}, ay[4] = {-2, 0, 2, 0};
        line(cx, cy, cx + ax[ph], cy + ay[ph], 1);
        break;
    }
    case PW_PEACH: {
        /* пушистая аура */
        static const int8_t cs[8] = {8, 6, 0, -6, -8, -6, 0, 6};
        for (int k = 0; k < (active ? 14 : 5); k++) {
            int a = (int)(rnd16() % 8);
            int r = 13 + (int)(rnd16() % 3);
            px_xor(bx + cs[a] * r / 8, by + cs[(a + 2) & 7] * r / 8);
        }
        break;
    }
    default:
        break;
    }
}

static void draw_player(game_t *g, int fall) {
    int ox, oy;
    uint8_t spr;
    player_screen_pos(g, &ox, &oy, &spr);
    oy += fall;
    const wr_sprite_t *sp = &wr_sprites[spr];
    bool active = g->pw_left > 0;

    /* послеобразы / эхо */
    if (active && g->power == PW_PROJECTION) {
        blit_sprite(sp, ox + (g->side ? 3 : -3), oy + 9, SPR_GHOST, false);
        blit_sprite(sp, ox + (g->side ? 6 : -6), oy + 18, SPR_GHOST, false);
    } else if (active && g->power == PW_SANDEVISTAN) {
        for (int k = 3; k >= 1; k--) blit_sprite(sp, ox - k * 4, oy + k * 3, SPR_ECHO, false);
    }

    bool blink = g->invuln && ((g->t >> 1) & 1) && !active;
    if (!blink) {
        blit_sprite(sp, ox, oy, SPR_NORMAL, g->power == PW_PROJECTION);
        draw_power_look(g, sp, ox, oy);
    }
}

/* ================================================================== */
/* Генерация трассы                                                    */
/* ================================================================== */

static hazard_t *hz_alloc(game_t *g) {
    for (int i = 0; i < MAX_HZ; i++) {
        if (g->hz[i].type == HZ_NONE) return &g->hz[i];
    }
    return NULL;
}

static void spawn_ahead(game_t *g) {
    const stage_info_t *st = &m_stages[g->stage];
    int32_t horizon = g->pos + ZMAX + FX(2);
    while (g->spawn_z < horizon && g->spawn_z < st->length) {
        hazard_t *h = hz_alloc(g);
        if (!h) return;
        int32_t speed = st->speed + g->pos / 2000;
        int32_t jump_dist = speed * 12; /* дистанция прыжка + реакция */
        int32_t gap = jump_dist + FX(1.5) - FX(st->density) / 4 + FX(rnd_range(0, 20)) / 10;
        if (gap < jump_dist + FX(0.8)) gap = jump_dist + FX(0.8);

        int roll = rnd_range(0, 99);
        if (roll < 55) {
            /* препятствие на стене */
            h->type = (g->stage >= ST_OCEAN && roll < 15) ? HZ_GAP : HZ_WALL;
            h->side = (rnd_range(0, 99) < 60) ? (uint8_t)!g->last_wall_side : g->last_wall_side;
            h->len = FX(rnd_range(10, 26)) / 10 + FX(st->density) / 3;
            h->z = g->spawn_z;
            g->last_wall_side = h->side;
            g->spawn_z += h->len + gap;
        } else if (roll < 80) {
            /* препятствие в воздухе — не прыгай рядом с ним */
            h->type = HZ_AIR;
            h->var = (uint8_t)rnd_range(0, 3);
            h->z = g->spawn_z + FX(0.5);
            h->len = FX(0.6);
            g->spawn_z += FX(2.5) + gap / 2;
        } else {
            /* кристалл в воздухе — награда за прыжок */
            h->type = HZ_CRYSTAL;
            h->z = g->spawn_z;
            h->len = FX(0.5);
            g->spawn_z += FX(1.2);
        }
    }
}

static void game_start(game_t *g) {
    memset(g->hz, 0, sizeof(g->hz));
    g->stage = m_sel_stage;
    g->power = m_sel_power;
    g->pos = 0;
    g->spawn_z = FX(10);
    g->last_wall_side = 1;
    g->side = 0;
    g->jumping = 0;
    g->jump_t = 0;
    g->crystals = 0;
    g->pw_left = 0;
    g->pw_cd = 60;
    g->invuln = 30;
    g->kunai_out = 0;
    g->snap_valid = 0;
    g->flash = 0;
    g->end_anim = 0;
    g->state = GS_PLAY;
    m_rng = (uint16_t)(0x1234 + g->stage * 777 + (uint16_t)app_timer_cnt_get());
    if (m_rng == 0) m_rng = 1;
    spawn_ahead(g);
}

static void take_snapshot(game_t *g) {
    g->snap.pos = g->pos;
    g->snap.side = g->side;
    memcpy(g->snap.hz, g->hz, sizeof(g->hz));
    g->snap.crystals = g->crystals;
    g->snap_valid = 1;
}

static void restore_snapshot(game_t *g) {
    g->pos = g->snap.pos;
    g->side = g->snap.side;
    g->jumping = 0;
    memcpy(g->hz, g->snap.hz, sizeof(g->hz));
    g->crystals = g->snap.crystals;
    g->invuln = 45;
    g->flash = 6;
    g->snap_valid = 0;
    g->pw_left = 0;
}

static void die(game_t *g) {
    if (g->power == PW_8SEC && g->pw_left && g->snap_valid) {
        restore_snapshot(g); /* время отмоталось */
        return;
    }
    g->state = GS_DEAD;
    g->end_anim = 0;
}

/* ================================================================== */
/* Шаг игры                                                            */
/* ================================================================== */

static void activate_power(game_t *g) {
    if (g->power == PW_KUNAI) {
        if (g->kunai_out) {
            /* телепорт к кунаю */
            for (int i = 0; i < MAX_HZ; i++) {
                if (g->hz[i].type == HZ_KUNAI) {
                    g->pos = g->hz[i].z - ZP;
                    g->side = g->hz[i].side;
                    g->jumping = 0;
                    g->hz[i].type = HZ_NONE;
                }
            }
            g->kunai_out = 0;
            g->invuln = 30;
            g->flash = 4;
            g->pw_cd = m_powers[PW_KUNAI].cd;
            return;
        }
        if (g->pw_cd) return;
        hazard_t *h = hz_alloc(g);
        if (!h) return;
        h->type = HZ_KUNAI;
        h->side = g->side;
        h->z = g->pos + ZP;
        h->len = 0;
        g->kunai_out = 1;
        g->kunai_timer = 150;
        return;
    }
    if (g->pw_cd || g->pw_left) return;
    g->pw_left = m_powers[g->power].dur;
    g->pw_cd = m_powers[g->power].cd;
    if (g->power == PW_8SEC) take_snapshot(g);
    if (g->power == PW_CHIDORI) g->flash = 2;
}

static void game_update(game_t *g, bool pl, bool pr, bool pc) {
    const stage_info_t *st = &m_stages[g->stage];
    g->t++;

    if (pl && !g->jumping && g->side == 1) { g->jumping = 1; g->jump_t = 0; g->jump_from = 1; g->side = 0; }
    if (pr && !g->jumping && g->side == 0) { g->jumping = 1; g->jump_t = 0; g->jump_from = 0; g->side = 1; }
    if (pc) activate_power(g);

    if (g->pw_left) g->pw_left--;
    else if (g->pw_cd && !(g->power == PW_KUNAI && g->kunai_out)) g->pw_cd--;
    if (g->invuln) g->invuln--;
    if (g->flash) g->flash--;

    bool active = g->pw_left > 0;
    int32_t speed = st->speed + g->pos / 2000;
    if (active && g->power == PW_PROJECTION) speed = speed * 2;
    if (active && g->power == PW_CHIDORI) speed = speed * 5 / 2;
    if (active && g->power == PW_SANDEVISTAN) speed = speed * 2 / 5; /* мир медленный — успеваешь всё */

    g->pos += speed;
    if (g->jumping && ++g->jump_t >= 10) g->jumping = 0;

    /* кунай летит вперёд, потом висит */
    if (g->kunai_out) {
        for (int i = 0; i < MAX_HZ; i++) {
            if (g->hz[i].type == HZ_KUNAI && g->hz[i].z - g->pos < FX(8)) g->hz[i].z += FX(0.5);
        }
        if (g->kunai_timer && --g->kunai_timer == 0) {
            for (int i = 0; i < MAX_HZ; i++)
                if (g->hz[i].type == HZ_KUNAI) g->hz[i].type = HZ_NONE;
            g->kunai_out = 0;
            g->pw_cd = m_powers[PW_KUNAI].cd;
        }
    }

    bool immune_all = g->invuln || (active && (g->power == PW_PROJECTION || g->power == PW_CHIDORI));
    bool peach = active && g->power == PW_PEACH;
    bool dark = active && g->power == PW_DARK;
    int32_t zp_abs = g->pos + ZP;

    for (int i = 0; i < MAX_HZ; i++) {
        hazard_t *h = &g->hz[i];
        if (h->type == HZ_NONE || h->type == HZ_KUNAI) continue;
        int32_t z1 = h->z, z2 = h->z + h->len;
        if (z2 < g->pos - FX(1)) {
            h->type = HZ_NONE;
            continue;
        }
        /* Чидори сносит всё прямо впереди */
        if (active && g->power == PW_CHIDORI && h->type != HZ_CRYSTAL && z1 - zp_abs < FX(2.5) && z2 > zp_abs) {
            h->type = HZ_NONE;
            continue;
        }
        bool here = (zp_abs >= z1 - FX(0.15)) && (zp_abs <= z2 + FX(0.15));
        if (!here) continue;

        if (h->type == HZ_CRYSTAL) {
            if (g->jumping || peach) {
                h->type = HZ_NONE;
                g->crystals++;
            }
            continue;
        }
        bool hit = false;
        if ((h->type == HZ_WALL || h->type == HZ_GAP) && !g->jumping && !peach && h->side == g->side) hit = true;
        if (h->type == HZ_AIR && g->jumping && g->jump_t >= 2 && g->jump_t <= 8 && !peach) hit = true;
        if (!hit) continue;

        if (dark) {
            h->type = HZ_NONE;
            g->crystals += 2;
            g->flash = 2;
            continue;
        }
        if (immune_all) continue;
        die(g);
        return;
    }

    spawn_ahead(g);

    if (g->pos >= st->length) {
        g->state = GS_WIN;
        g->end_anim = 0;
        uint32_t score = (uint32_t)(st->length >> 8) + g->crystals * 10u;
        if (score > m_best[g->stage]) m_best[g->stage] = score;
    }
}

/* ================================================================== */
/* Текст / HUD                                                         */
/* ================================================================== */

/* кириллица; символ \x01 рисуется как самодельная «Ш» (её нет в шрифте) */
static void draw_text(u8g2_t *u, int x, int y, const char *s) {
    if (s[0] == '\x01') {
        for (int k = 0; k < 3; k++) u8g2_DrawVLine(u, x + k * 3, y - 9, 9);
        u8g2_DrawHLine(u, x, y - 1, 7);
        u8g2_DrawUTF8(u, x + 9, y, s + 1);
        return;
    }
    u8g2_DrawUTF8(u, x, y, s);
}

static int text_w(u8g2_t *u, const char *s) {
    if (s[0] == '\x01') return 9 + u8g2_GetUTF8Width(u, s + 1);
    return u8g2_GetUTF8Width(u, s);
}

static void text_center(u8g2_t *u, int y, const char *s) { draw_text(u, (SW - text_w(u, s)) / 2, y, s); }

/* капсула: filled — чёрная заливка, иначе белая подложка с чёрной рамкой */
static void pill(u8g2_t *u, int x, int y, int w, int h, bool filled) {
    int r = h / 2 - 1;
    if (r < 1) r = 1;
    u8g2_SetDrawColor(u, filled ? 1 : 0);
    u8g2_DrawRBox(u, x, y, w, h, r);
    u8g2_SetDrawColor(u, 1);
    u8g2_DrawRFrame(u, x, y, w, h, r);
}

static void draw_hud(u8g2_t *u, game_t *gm) {
    const stage_info_t *st = &m_stages[gm->stage];
    char buf[16];
    /* прогресс этапа — тонкая полоса сверху */
    int p = (int)((int64_t)gm->pos * (SW - 4) / st->length);
    if (p > SW - 4) p = SW - 4;
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawBox(u, 0, 0, SW, 4);
    u8g2_SetDrawColor(u, 1);
    u8g2_DrawFrame(u, 0, 0, SW, 4);
    if (p > 0) u8g2_DrawBox(u, 2, 1, p, 2);

    /* кристаллы справа */
    u8g2_SetFont(u, u8g2_font_likeminecraft_te);
    snprintf(buf, sizeof(buf), "%u", gm->crystals);
    int w = u8g2_GetStrWidth(u, buf);
    int x0 = SW - w - 15;
    pill(u, x0, 5, w + 14, 11, false);
    u8g2_DrawLine(u, x0 + 5, 7, x0 + 3, 10);
    u8g2_DrawLine(u, x0 + 5, 7, x0 + 7, 10);
    u8g2_DrawLine(u, x0 + 3, 10, x0 + 5, 13);
    u8g2_DrawLine(u, x0 + 7, 10, x0 + 5, 13);
    u8g2_DrawStr(u, x0 + 10, 14, buf);

    /* шкала силы снизу слева */
    const power_info_t *pw = &m_powers[gm->power];
    int bw = 40;
    pill(u, 1, SH - 9, bw + 4, 8, false);
    int fill;
    if (gm->pw_left) fill = (int)((int32_t)bw * gm->pw_left / pw->dur);
    else if (gm->power == PW_KUNAI && gm->kunai_out) fill = ((gm->t >> 2) & 1) ? bw : 0;
    else fill = (int)((int32_t)bw * (pw->cd - gm->pw_cd) / pw->cd);
    if (fill > bw) fill = bw;
    if (fill > 0) u8g2_DrawBox(u, 3, SH - 7, fill, 4);
    if (!gm->pw_cd && !gm->pw_left && ((gm->t >> 3) & 1)) {
        u8g2_SetDrawColor(u, 2);
        u8g2_DrawBox(u, 3, SH - 7, bw, 4);
        u8g2_SetDrawColor(u, 1);
    }
    /* «8 секунд»: крупный отсчёт */
    if (gm->power == PW_8SEC && gm->pw_left) {
        snprintf(buf, sizeof(buf), "%u", gm->pw_left / 30 + 1);
        pill(u, 48, SH - 11, 16, 10, true);
        u8g2_SetDrawColor(u, 0);
        u8g2_DrawStr(u, 53, SH - 3, buf);
        u8g2_SetDrawColor(u, 1);
    }
}

/* ================================================================== */
/* Экраны                                                              */
/* ================================================================== */

static void draw_hazards_pass(game_t *g, bool far) {
    for (int i = 0; i < MAX_HZ; i++) {
        hazard_t *h = &g->hz[i];
        if (h->type == HZ_NONE) continue;
        bool is_far = (h->z - g->pos) >= FX(4);
        if (is_far != far) continue;
        if (h->type == HZ_WALL) draw_wall_hazard(g, h);
        else if (h->type == HZ_AIR) draw_air_hazard(g, h);
        else if (h->type == HZ_CRYSTAL) draw_crystal(g, h);
        else if (h->type == HZ_KUNAI) draw_kunai(g, h);
    }
}

static void render_scene(game_t *g, bool with_player) {
    bool lightning = g->stage == ST_STORM && ((g->t % 97) < 2);
    mark_gaps(g);
    render_world(g, lightning);
    draw_hazards_pass(g, true);  /* сначала дальние */
    draw_hazards_pass(g, false); /* потом ближние */
    if (with_player) draw_player(g, 0);
}

static void post_effects(game_t *g) {
    bool active = g->pw_left > 0;
    if (active && g->power == PW_SANDEVISTAN) {
        /* глитч-полосы */
        for (int k = 0; k < 3; k++) {
            int y = (int)(rnd16() % SH);
            int sh = (int)(rnd16() % 5) - 2;
            uint8_t row[SW];
            for (int x = 0; x < SW; x++) row[x] = (uint8_t)((m_fb[(y >> 3) * SW + x] >> (y & 7)) & 1);
            for (int x = 0; x < SW; x++) {
                int sx = x - sh;
                px_put(x, y, (sx >= 0 && sx < SW) ? row[sx] : 0);
            }
        }
    }
    if (active && g->power == PW_PROJECTION) {
        /* линии скорости от центра */
        for (int k = 0; k < 5; k++) {
            int x = (int)(rnd16() % SW), y = (int)(rnd16() % (SH - 10)) + 5;
            int len = 6 + (int)(rnd16() % 6);
            int dx = x - VPX, dy = y - VPY;
            line(x, y, x + dx * len / 40, y + dy * len / 40, 2);
        }
    }
    if (active && g->power == PW_CHIDORI) {
        for (int k = 0; k < 2; k++) {
            int x = (int)(rnd16() % SW), y = 0;
            for (int s = 0; s < 5; s++) {
                int nx = x + (int)(rnd16() % 9) - 4, ny = y + 12;
                line(x, y, nx, ny, 2);
                x = nx;
                y = ny;
            }
        }
    }
    if (active && g->power == PW_DARK) m_invert = true;
    if (g->flash) {
        for (int i = 0; i < SW * SH / 8; i++) m_fb[i] ^= 0xFF;
    }
}

static const char *const m_menu_items[4] = {"Старт", "Выбрать силу", "Выбрать этап", "Выход"};

static void draw_menu(u8g2_t *u, game_t *g) {
    /* живой фон: выбранный этап, персонаж бежит */
    g->stage = m_sel_stage;
    g->power = m_sel_power;
    render_scene(g, true);

    /* полупрозрачная подложка под меню */
    for (int y = 40; y < SH; y++)
        for (int x = 0; x < SW; x++)
            if ((x + y) & 1) px_clr(x, y);

    /* логотип */
    u8g2_SetFont(u, u8g2_font_likeminecraft_te);
    const char *logo = "WALL RUN PARKOUR";
    int lw = u8g2_GetStrWidth(u, logo);
    pill(u, (SW - lw) / 2 - 6, 1, lw + 12, 12, true);
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawStr(u, (SW - lw) / 2, 10, logo);
    u8g2_SetDrawColor(u, 1);

    /* подпись над пунктом */
    if (g->menu_sel == 1 || g->menu_sel == 2) {
        const char *cap = g->menu_sel == 1 ? "POWER" : "STAGE";
        int cw = u8g2_GetStrWidth(u, cap);
        pill(u, (SW - cw) / 2 - 4, 34, cw + 8, 9, true);
        u8g2_SetDrawColor(u, 0);
        u8g2_DrawStr(u, (SW - cw) / 2, 42, cap);
        u8g2_SetDrawColor(u, 1);
    }

    /* пункт в неоновой капсуле + стрелки */
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    const char *item = m_menu_items[g->menu_sel];
    if (g->menu_sel == 1) item = m_powers[m_sel_power].name;
    else if (g->menu_sel == 2) item = m_stages[m_sel_stage].name;
    pill(u, 4, 44, SW - 8, 17, false);
    u8g2_DrawRFrame(u, 2, 42, SW - 4, 21, 9);
    text_center(u, 57, item);
    u8g2_DrawStr(u, 8, 57, "<");
    u8g2_DrawStr(u, SW - 13, 57, ">");
}

static void draw_pick_power(u8g2_t *u, game_t *g) {
    g->power = m_sel_power;
    g->pw_left = 1; /* показать силу во всей красе */
    render_scene(g, true);
    post_effects(g);
    g->pw_left = 0;
    if (m_invert) {
        for (int i = 0; i < SW * SH / 8; i++) m_fb[i] ^= 0xFF;
        m_invert = false;
    }
    const power_info_t *pw = &m_powers[m_sel_power];
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    pill(u, 0, 0, SW, 15, true);
    u8g2_SetDrawColor(u, 0);
    text_center(u, 12, pw->name);
    u8g2_DrawStr(u, 3, 12, "<");
    u8g2_DrawStr(u, SW - 9, 12, ">");
    u8g2_SetDrawColor(u, 1);
    /* описание внизу на подложке */
    pill(u, 0, SH - 27, SW, 27, false);
    text_center(u, SH - 15, pw->line1);
    text_center(u, SH - 3, pw->line2);
}

static void draw_pick_stage(u8g2_t *u, game_t *g) {
    g->stage = m_sel_stage;
    render_scene(g, true);
    const stage_info_t *st = &m_stages[m_sel_stage];
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    pill(u, 4, SH - 21, SW - 8, 19, false);
    text_center(u, SH - 7, st->name);
    u8g2_DrawStr(u, 8, SH - 7, "<");
    u8g2_DrawStr(u, SW - 13, SH - 7, ">");
    /* сложность — ромбики */
    pill(u, VPX - 26, 1, 52, 12, false);
    for (int k = 0; k < 4; k++) {
        int cx = VPX - 18 + k * 12, cy = 7;
        if (k < st->stars) {
            u8g2_DrawTriangle(u, cx - 4, cy, cx + 4, cy, cx, cy - 4);
            u8g2_DrawTriangle(u, cx - 4, cy, cx + 4, cy, cx, cy + 4);
        } else {
            u8g2_DrawCircle(u, cx, cy, 2, U8G2_DRAW_ALL);
        }
    }
    if (m_best[m_sel_stage]) {
        char buf[24];
        u8g2_SetFont(u, u8g2_font_likeminecraft_te);
        snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)m_best[m_sel_stage]);
        int w = u8g2_GetStrWidth(u, buf);
        pill(u, (SW - w) / 2 - 4, 14, w + 8, 10, true);
        u8g2_SetDrawColor(u, 0);
        u8g2_DrawStr(u, (SW - w) / 2, 22, buf);
        u8g2_SetDrawColor(u, 1);
    }
}

static void draw_end(u8g2_t *u, game_t *g, bool win) {
    if (!win) {
        /* персонаж срывается вниз */
        int fall = g->end_anim < 20 ? (int)(g->end_anim * g->end_anim / 4) : 100;
        mark_gaps(g);
        render_world(g, false);
        draw_hazards_pass(g, true);
        draw_hazards_pass(g, false);
        draw_player(g, fall);
        if (g->end_anim < 4 && (g->end_anim & 1)) {
            for (int i = 0; i < SW * SH / 8; i++) m_fb[i] ^= 0xFF;
        }
    } else {
        render_scene(g, true);
    }
    if (g->end_anim < 15) return;
    u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
    pill(u, 10, 12, SW - 20, 40, false);
    u8g2_DrawRFrame(u, 8, 10, SW - 16, 44, 12);
    text_center(u, 26, win ? "Этап пройден!" : "Сорвался!");
    char buf[32];
    if (win) {
        snprintf(buf, sizeof(buf), "кристаллы: %u", g->crystals);
    } else {
        const stage_info_t *st = &m_stages[g->stage];
        int pct = (int)((int64_t)g->pos * 100 / st->length);
        if (pct > 100) pct = 100;
        snprintf(buf, sizeof(buf), "пройдено %d%%", pct);
    }
    text_center(u, 39, buf);
    if (g->end_anim > 30) {
        u8g2_SetFont(u, u8g2_font_likeminecraft_te);
        const char *h = "< > MENU    O AGAIN";
        int w = u8g2_GetStrWidth(u, h);
        u8g2_DrawStr(u, (SW - w) / 2, 50, h);
    }
}

/* ================================================================== */
/* Главный цикл                                                        */
/* ================================================================== */

static void bg_idle_step(game_t *g) {
    g->t++;
    g->pos += FX(0.08); /* фон бежит сам */
    if (g->pos > FX(60)) g->pos = 0;
    if ((g->t % 40) == 0 && !g->jumping) {
        g->jumping = 1;
        g->jump_t = 0;
        g->jump_from = g->side;
        g->side ^= 1;
    }
    if (g->jumping && ++g->jump_t >= 10) g->jumping = 0;
}

int wall_runner_run(void) {
    m_mem = mui_mem_malloc(sizeof(wr_mem_t));
    if (!m_mem) return 0;
    memset(m_mem, 0, sizeof(wr_mem_t));
    game_t *g = &m_g;
    u8g2_t *u = &mui()->u8g2;

    build_tables();
    g->state = GS_MENU;
    g->stage = m_sel_stage;
    g->power = m_sel_power;

    bool prev_l = true, prev_r = true, prev_c = true; /* игнорируем нажатие, которым запустили игру */
    bool quit = false;

    while (!quit) {
        uint32_t t0 = app_timer_cnt_get();

        JOY_idle();
        if (JOY_exit()) break;

        bool l = JOY_left_pressed(), r = JOY_right_pressed(), c = JOY_act_pressed();
        bool pl = l && !prev_l, pr = r && !prev_r, pc = c && !prev_c;
        prev_l = l;
        prev_r = r;
        prev_c = c;
        if (l || r || c) nrf_pwr_mgmt_feed();

        m_fb = u8g2_GetBufferPtr(u);
        m_invert = false;
        u8g2_ClearBuffer(u);
        u8g2_SetDrawColor(u, 1);

        switch (g->state) {
        case GS_MENU:
            bg_idle_step(g);
            if (pl) g->menu_sel = (uint8_t)((g->menu_sel + 3) % 4);
            if (pr) g->menu_sel = (uint8_t)((g->menu_sel + 1) % 4);
            if (pc) {
                if (g->menu_sel == 0) game_start(g);
                else if (g->menu_sel == 1) g->state = GS_PICK_POWER;
                else if (g->menu_sel == 2) g->state = GS_PICK_STAGE;
                else quit = true;
            }
            if (g->state == GS_MENU) draw_menu(u, g);
            else if (g->state == GS_PLAY) render_scene(g, true);
            break;

        case GS_PICK_POWER:
            bg_idle_step(g);
            if (pl) m_sel_power = (uint8_t)((m_sel_power + PW_COUNT - 1) % PW_COUNT);
            if (pr) m_sel_power = (uint8_t)((m_sel_power + 1) % PW_COUNT);
            if (pc) {
                g->state = GS_MENU;
                g->menu_sel = 1;
            }
            draw_pick_power(u, g);
            break;

        case GS_PICK_STAGE:
            bg_idle_step(g);
            if (pl) m_sel_stage = (uint8_t)((m_sel_stage + ST_COUNT - 1) % ST_COUNT);
            if (pr) m_sel_stage = (uint8_t)((m_sel_stage + 1) % ST_COUNT);
            if (pc) {
                g->state = GS_MENU;
                g->menu_sel = 2;
            }
            draw_pick_stage(u, g);
            break;

        case GS_PLAY:
            game_update(g, pl, pr, pc);
            if (g->state == GS_PLAY) {
                render_scene(g, true);
                post_effects(g);
                draw_hud(u, g);
            } else {
                draw_end(u, g, g->state == GS_WIN);
            }
            break;

        case GS_DEAD:
        case GS_WIN:
            g->t++;
            g->end_anim++;
            if (g->end_anim > 30) {
                if (pc) {
                    game_start(g);
                } else if (pl || pr) {
                    g->state = GS_MENU;
                    g->menu_sel = 0;
                    g->pos = 0;
                    g->pw_left = 0;
                    memset(g->hz, 0, sizeof(g->hz));
                }
            }
            if (g->state == GS_DEAD || g->state == GS_WIN) draw_end(u, g, g->state == GS_WIN);
            else if (g->state == GS_PLAY) render_scene(g, true);
            else draw_menu(u, g);
            break;
        }

        if (m_invert) {
            for (int i = 0; i < SW * SH / 8; i++) m_fb[i] ^= 0xFF;
        }
        u8g2_SendBuffer(u);

        uint32_t elapsed = app_timer_cnt_diff_compute(app_timer_cnt_get(), t0);
        uint32_t frame_ticks = APP_TIMER_TICKS(FRAME_MS);
        if (elapsed < frame_ticks) {
            nrf_delay_ms((frame_ticks - elapsed) * 1000 / APP_TIMER_CLOCK_FREQ + 1);
        }
    }
    mui_mem_free(m_mem);
    m_mem = NULL;
    return 0;
}
