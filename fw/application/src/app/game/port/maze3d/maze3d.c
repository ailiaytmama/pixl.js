/*
 * «Прятки 3D» — лабиринт от первого лица (рейкастинг, как Wolfenstein 3D)
 * по мотивам пряток из Roblox-плейса Спектры.
 *
 * Найди светящийся выход, пока водящий не нашёл тебя.
 *   < / >      — поворот (держать — крутиться)
 *   центр      — идти вперёд (держать — бежать)
 *   двойной тап    — назад на заставку; там держать центр 3 с — выход
 *
 * Справа сверху стрелка-компас на выход, слева — «сердцебиение»:
 * чем ближе водящий, тем чаще стучит.
 */

#include "maze3d.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../common/driver.h"
#include "app_timer.h"
#include "mui_core.h"
#include "mui_mem.h"
#include "nrf_delay.h"
#include "nrf_pwr_mgmt.h"

extern const uint8_t u8g2_font_likeminecraft_te[];

#define SW 128
#define SH 64
#define HORIZON 32

#define MW 21
#define MH 21

#define FRAME_MS 33

#define CELL_WALL 1
#define CELL_EXIT 2

typedef enum { MS_TITLE, MS_PLAY, MS_CAUGHT, MS_WIN } mstate_t;

typedef struct {
    uint8_t map[MH][MW];
    float px, py;   /* игрок */
    float dx, dy;   /* направление взгляда */
    float plx, ply; /* плоскость камеры */
    float sx, sy;   /* водящий */
    int8_t s_tx, s_ty; /* клетка, к которой идёт водящий */
    uint8_t ex, ey; /* выход */
    mstate_t state;
    uint32_t t;
    uint32_t play_frames;
    uint16_t end_anim;
    float bob;
} maze_t;

/* всё крупное живёт в куче интерфейса только пока игра запущена */
typedef struct {
    maze_t m;
    float zbuf[SW];
    uint8_t dist[MH][MW];
    uint8_t qx[MW * MH], qy[MW * MH];
    uint8_t stx[MW * MH / 4], sty[MW * MH / 4];
} maze_mem_t;

static maze_mem_t *m_mem;
static uint32_t m_best_frames = 0;
#define m_zbuf (m_mem->zbuf)
#define m_dist (m_mem->dist)
static uint8_t *m_fb;

static const uint8_t m_bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static inline bool dith(int x, int y, int d) { return d > m_bayer[y & 3][x & 3]; }
static inline void px_put(int x, int y, bool on) {
    if ((unsigned)x >= SW || (unsigned)y >= SH) return;
    uint8_t *p = &m_fb[(y >> 3) * SW + x];
    uint8_t b = (uint8_t)(1 << (y & 7));
    if (on) *p |= b;
    else *p &= (uint8_t)~b;
}

static uint16_t m_rng = 0x9E37;
static uint16_t rnd16(void) {
    m_rng ^= (uint16_t)(m_rng << 7);
    m_rng ^= (uint16_t)(m_rng >> 9);
    m_rng ^= (uint16_t)(m_rng << 8);
    return m_rng;
}

/* ------------------------------------------------------------------ */
/* Генерация лабиринта: DFS + несколько дыр для петель                */
/* ------------------------------------------------------------------ */

static void gen_maze(maze_t *m) {
    memset(m->map, CELL_WALL, sizeof(m->map));
    uint8_t *stack_x = m_mem->stx, *stack_y = m_mem->sty;
    int sp = 0;
    int cx = 1, cy = 1;
    m->map[cy][cx] = 0;
    stack_x[sp] = (uint8_t)cx;
    stack_y[sp] = (uint8_t)cy;
    sp++;
    static const int8_t ddx[4] = {2, -2, 0, 0}, ddy[4] = {0, 0, 2, -2};
    while (sp > 0) {
        cx = stack_x[sp - 1];
        cy = stack_y[sp - 1];
        int opts[4], n = 0;
        for (int k = 0; k < 4; k++) {
            int nx = cx + ddx[k], ny = cy + ddy[k];
            if (nx > 0 && ny > 0 && nx < MW - 1 && ny < MH - 1 && m->map[ny][nx] == CELL_WALL) opts[n++] = k;
        }
        if (!n) {
            sp--;
            continue;
        }
        int k = opts[rnd16() % n];
        int nx = cx + ddx[k], ny = cy + ddy[k];
        m->map[cy + ddy[k] / 2][cx + ddx[k] / 2] = 0;
        m->map[ny][nx] = 0;
        stack_x[sp] = (uint8_t)nx;
        stack_y[sp] = (uint8_t)ny;
        sp++;
    }
    /* петли — чтобы можно было убегать кругами */
    for (int k = 0; k < 22; k++) {
        int x = 1 + (int)(rnd16() % (MW - 2)), y = 1 + (int)(rnd16() % (MH - 2));
        if (m->map[y][x] == CELL_WALL && ((x & 1) != (y & 1))) m->map[y][x] = 0;
    }
    /* выход в дальнем углу, в стене */
    m->ex = MW - 1;
    m->ey = MH - 2;
    m->map[m->ey][m->ex] = CELL_EXIT;
}

/* ------------------------------------------------------------------ */
/* Водящий: BFS к игроку                                              */
/* ------------------------------------------------------------------ */


static void bfs_from(maze_t *m, int tx, int ty) {
    uint8_t *qx = m_mem->qx, *qy = m_mem->qy;
    memset(m_dist, 0xFF, sizeof(m_mem->dist));
    int h = 0, t = 0;
    m_dist[ty][tx] = 0;
    qx[t] = (uint8_t)tx;
    qy[t] = (uint8_t)ty;
    t++;
    static const int8_t ddx[4] = {1, -1, 0, 0}, ddy[4] = {0, 0, 1, -1};
    while (h < t) {
        int x = qx[h], y = qy[h];
        h++;
        for (int k = 0; k < 4; k++) {
            int nx = x + ddx[k], ny = y + ddy[k];
            if (nx < 0 || ny < 0 || nx >= MW || ny >= MH) continue;
            if (m->map[ny][nx] != 0 || m_dist[ny][nx] != 0xFF) continue;
            m_dist[ny][nx] = (uint8_t)(m_dist[y][x] + 1);
            qx[t] = (uint8_t)nx;
            qy[t] = (uint8_t)ny;
            t++;
        }
    }
}

static int seeker_path_len(maze_t *m) {
    int sx = (int)m->sx, sy = (int)m->sy;
    return m_dist[sy][sx] == 0xFF ? 99 : m_dist[sy][sx];
}

static void seeker_step(maze_t *m) {
    float speed = 0.045f + (m->play_frames > 900 ? 0.01f : 0.0f);
    int cx = (int)m->sx, cy = (int)m->sy;
    float tx = m->s_tx + 0.5f, ty = m->s_ty + 0.5f;
    float ddx = tx - m->sx, ddy = ty - m->sy;
    float d = sqrtf(ddx * ddx + ddy * ddy);
    if (d < speed || (m->s_tx == cx && m->s_ty == cy && d < 0.1f)) {
        /* выбрать следующую клетку */
        m->sx = tx;
        m->sy = ty;
        bfs_from(m, (int)m->px, (int)m->py);
        cx = m->s_tx;
        cy = m->s_ty;
        int best = m_dist[cy][cx];
        int bx = cx, by = cy;
        bool chase = best < 14;
        static const int8_t ddx4[4] = {1, -1, 0, 0}, ddy4[4] = {0, 0, 1, -1};
        int start = (int)(rnd16() & 3);
        for (int i = 0; i < 4; i++) {
            int k = (start + i) & 3;
            int nx = cx + ddx4[k], ny = cy + ddy4[k];
            if (m->map[ny][nx] != 0) continue;
            if (chase) {
                if (m_dist[ny][nx] < best) {
                    best = m_dist[ny][nx];
                    bx = nx;
                    by = ny;
                }
            } else if (bx == cx && by == cy) {
                bx = nx; /* бродит */
                by = ny;
            }
        }
        m->s_tx = (int8_t)bx;
        m->s_ty = (int8_t)by;
        return;
    }
    m->sx += ddx / d * speed;
    m->sy += ddy / d * speed;
}

/* ------------------------------------------------------------------ */
/* Рендер                                                             */
/* ------------------------------------------------------------------ */

static void render(maze_t *m) {
    float bob = sinf(m->bob) * 1.5f;
    int hz = HORIZON + (int)bob;

    for (int x = 0; x < SW; x++) {
        float camx = 2.0f * x / SW - 1.0f;
        float rdx = m->dx + m->plx * camx, rdy = m->dy + m->ply * camx;
        int mapx = (int)m->px, mapy = (int)m->py;
        float ddx = fabsf(1.0f / (rdx == 0 ? 1e-6f : rdx));
        float ddy = fabsf(1.0f / (rdy == 0 ? 1e-6f : rdy));
        int stepx, stepy;
        float sdx, sdy;
        if (rdx < 0) { stepx = -1; sdx = (m->px - mapx) * ddx; }
        else { stepx = 1; sdx = (mapx + 1.0f - m->px) * ddx; }
        if (rdy < 0) { stepy = -1; sdy = (m->py - mapy) * ddy; }
        else { stepy = 1; sdy = (mapy + 1.0f - m->py) * ddy; }
        int side = 0, cell = 0;
        for (int i = 0; i < 64; i++) {
            if (sdx < sdy) { sdx += ddx; mapx += stepx; side = 0; }
            else { sdy += ddy; mapy += stepy; side = 1; }
            if (mapx < 0 || mapy < 0 || mapx >= MW || mapy >= MH) { cell = CELL_WALL; break; }
            cell = m->map[mapy][mapx];
            if (cell) break;
        }
        float dist = side == 0 ? (sdx - ddx) : (sdy - ddy);
        if (dist < 0.05f) dist = 0.05f;
        m_zbuf[x] = dist;
        int lh = (int)(SH / dist * 0.9f);
        int y0 = hz - lh / 2, y1 = hz + lh / 2;

        float wallx = side == 0 ? (m->py + dist * rdy) : (m->px + dist * rdx);
        wallx -= floorf(wallx);

        /* потолок и пол */
        for (int y = 0; y < SH; y++) {
            if (y >= y0 && y <= y1) continue;
            if (y < y0) {
                px_put(x, y, dith(x, y, 12 - (y > hz - 6 ? 4 : 0))); /* тёмный потолок */
            } else {
                int dy = y - hz;
                int d = dy > 20 ? 2 : (dy > 10 ? 1 : 0);
                /* плитка пола */
                float rowd = (float)SH * 0.45f / (dy + 0.5f);
                float fx = m->px + rowd * rdx, fy = m->py + rowd * rdy;
                bool tile = ((int)floorf(fx * 2) + (int)floorf(fy * 2)) & 1;
                px_put(x, y, tile ? dith(x, y, d + 2) : dith(x, y, d));
            }
        }

        /* стена */
        int fog = (int)(dist * 2.0f);
        if (fog > 10) fog = 10;
        for (int y = (y0 < 0 ? 0 : y0); y <= y1 && y < SH; y++) {
            float v = (float)(y - y0) / (float)(lh ? lh : 1);
            bool on;
            if (cell == CELL_EXIT) {
                /* выход: светлый проём с бегущими полосами */
                bool frame = wallx < 0.12f || wallx > 0.88f || v < 0.08f;
                bool stripe = (((int)(v * 10 + m->t * 0.3f)) & 1) && (wallx > 0.3f && wallx < 0.7f);
                on = frame || stripe;
            } else {
                int row = (int)(v * 6.0f);
                float wx = wallx + ((row & 1) ? 0.5f : 0.0f);
                wx -= floorf(wx);
                bool mortar = (fabsf(v * 6.0f - row) < 0.10f) || (wx < 0.06f);
                if (mortar && dist < 6.0f) {
                    on = false;
                } else {
                    int d = (side ? 13 : 9) - fog;
                    if (d < 2) d = 2;
                    on = dith(x, y, d);
                }
            }
            px_put(x, y, on);
        }
        /* ребро стены — для чёткости */
        if (y0 >= 0) px_put(x, y0, true);
        if (y1 < SH) px_put(x, y1, true);
    }

    /* водящий — блочный аватар (billboard) */
    float spx = m->sx - m->px, spy = m->sy - m->py;
    float inv = 1.0f / (m->plx * m->dy - m->dx * m->ply);
    float tx = inv * (m->dy * spx - m->dx * spy);
    float ty = inv * (-m->ply * spx + m->plx * spy);
    if (ty > 0.2f) {
        int scx = (int)((SW / 2) * (1 + tx / ty));
        int sh = (int)(SH / ty * 0.85f);
        int sw = sh / 2;
        int top = hz - sh / 2 + sh / 10;
        int walk = (int)((m->t >> 2) & 1);
        for (int x = scx - sw / 2; x < scx + sw / 2; x++) {
            if (x < 0 || x >= SW || m_zbuf[x] < ty) continue;
            float u = (float)(x - (scx - sw / 2)) / (float)sw; /* 0..1 */
            for (int y = top; y < top + sh; y++) {
                if (y < 0 || y >= SH) continue;
                float v = (float)(y - top) / (float)sh;
                bool on = false, white = false;
                if (v < 0.22f) {
                    /* голова: квадрат, глаза */
                    on = u > 0.28f && u < 0.72f;
                    if (on && v > 0.08f && v < 0.13f && ((u > 0.36f && u < 0.44f) || (u > 0.56f && u < 0.64f))) white = true;
                } else if (v < 0.58f) {
                    on = u > 0.12f && u < 0.88f; /* торс + руки */
                    if (on && (u < 0.26f || u > 0.74f) && v > 0.50f) on = false;
                } else {
                    /* ноги, шагают */
                    bool lleg = u > 0.24f && u < 0.47f, rleg = u > 0.53f && u < 0.76f;
                    on = lleg || rleg;
                    if (walk && lleg && v > 0.92f) on = false;
                    if (!walk && rleg && v > 0.92f) on = false;
                }
                if (white) px_put(x, y, false);
                else if (on) px_put(x, y, true);
            }
            /* светлая обводка по бокам */
            if (x == scx - sw / 2 || x == scx + sw / 2 - 1) {
                for (int y = top; y < top + sh; y++) px_put(x, y, (y & 1));
            }
        }
    }
}

static void draw_hud(u8g2_t *u, maze_t *m) {
    char buf[16];
    /* таймер */
    u8g2_SetFont(u, u8g2_font_likeminecraft_te);
    uint32_t s = m->play_frames / 30;
    snprintf(buf, sizeof(buf), "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    int w = u8g2_GetStrWidth(u, buf);
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawRBox(u, (SW - w) / 2 - 4, 0, w + 8, 10, 4);
    u8g2_SetDrawColor(u, 1);
    u8g2_DrawRFrame(u, (SW - w) / 2 - 4, 0, w + 8, 10, 4);
    u8g2_DrawStr(u, (SW - w) / 2, 8, buf);

    /* компас на выход */
    float ax = m->ex + 0.5f - m->px, ay = m->ey + 0.5f - m->py;
    float rel = atan2f(ay, ax) - atan2f(m->dy, m->dx);
    float ca = cosf(rel), sa = sinf(rel);
    int cx = SW - 9, cy = 9;
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawDisc(u, cx, cy, 8, U8G2_DRAW_ALL);
    u8g2_SetDrawColor(u, 1);
    u8g2_DrawCircle(u, cx, cy, 8, U8G2_DRAW_ALL);
    /* «вперёд» = вверх на компасе */
    int tipx = cx + (int)(sa * 6), tipy = cy - (int)(ca * 6);
    u8g2_DrawLine(u, cx, cy, tipx, tipy);
    u8g2_DrawDisc(u, tipx, tipy, 1, U8G2_DRAW_ALL);

    /* сердцебиение: чем ближе водящий, тем чаще */
    int pl = seeker_path_len(m);
    int period = pl < 4 ? 6 : (pl < 8 ? 12 : (pl < 14 ? 24 : 0));
    int hx = 8, hy = 8;
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawDisc(u, hx, hy, 8, U8G2_DRAW_ALL);
    u8g2_SetDrawColor(u, 1);
    bool beat = period && ((m->t % period) < period / 3);
    int r = beat ? 4 : 3;
    u8g2_DrawDisc(u, hx - r / 2, hy - 1, r / 2 + 1, U8G2_DRAW_ALL);
    u8g2_DrawDisc(u, hx + r / 2, hy - 1, r / 2 + 1, U8G2_DRAW_ALL);
    u8g2_DrawTriangle(u, hx - r - 1, hy, hx + r + 1, hy, hx, hy + r + 2);
    if (period == 0) {
        u8g2_SetDrawColor(u, 0);
        u8g2_DrawPixel(u, hx - 1, hy);
        u8g2_DrawPixel(u, hx + 1, hy);
        u8g2_SetDrawColor(u, 1);
    }
}

static void pill(u8g2_t *u, int x, int y, int w, int h) {
    u8g2_SetDrawColor(u, 0);
    u8g2_DrawRBox(u, x, y, w, h, h / 2 - 1);
    u8g2_SetDrawColor(u, 1);
    u8g2_DrawRFrame(u, x, y, w, h, h / 2 - 1);
}

static void text_center(u8g2_t *u, int y, const char *s) {
    u8g2_DrawUTF8(u, (SW - u8g2_GetUTF8Width(u, s)) / 2, y, s);
}

static void game_reset(maze_t *m) {
    m_rng = (uint16_t)(app_timer_cnt_get() | 1);
    gen_maze(m);
    m->px = 1.5f;
    m->py = 1.5f;
    m->dx = 1.0f;
    m->dy = 0.0f;
    m->plx = 0.0f;
    m->ply = 0.66f;
    /* водящий в центре лабиринта */
    int sx = MW / 2, sy = MH / 2;
    if (m->map[sy][sx]) sx |= 1, sy |= 1;
    m->sx = sx + 0.5f;
    m->sy = sy + 0.5f;
    m->s_tx = (int8_t)sx;
    m->s_ty = (int8_t)sy;
    m->play_frames = 0;
    m->end_anim = 0;
    m->state = MS_PLAY;
}

static void rotate(maze_t *m, float a) {
    float c = cosf(a), s = sinf(a);
    float odx = m->dx;
    m->dx = m->dx * c - m->dy * s;
    m->dy = odx * s + m->dy * c;
    float opl = m->plx;
    m->plx = m->plx * c - m->ply * s;
    m->ply = opl * s + m->ply * c;
}

static void move(maze_t *m, float sp) {
    float nx = m->px + m->dx * sp, ny = m->py + m->dy * sp;
    const float pad = 0.22f;
    if (m->map[(int)m->py][(int)(nx + (m->dx > 0 ? pad : -pad))] != CELL_WALL) m->px = nx;
    if (m->map[(int)(ny + (m->dy > 0 ? pad : -pad))][(int)m->px] != CELL_WALL) m->py = ny;
    m->bob += 0.35f;
}

int maze3d_run(void) {
    m_mem = mui_mem_malloc(sizeof(maze_mem_t));
    if (!m_mem) return 0;
    memset(m_mem, 0, sizeof(maze_mem_t));
    maze_t *m = &m_mem->m;
    u8g2_t *u = &mui()->u8g2;
    m_rng = (uint16_t)(app_timer_cnt_get() | 1);
    gen_maze(m);
    m->px = 1.5f;
    m->py = 1.5f;
    m->dx = 1.0f;
    m->plx = 0.0f;
    m->ply = 0.66f;
    m->sx = 10.5f;
    m->sy = 10.5f;
    m->state = MS_TITLE;

    bool prev_c = true;
    uint16_t held = 100; /* отпускание кнопки из меню — не нажатие */
    uint8_t last_tap = 255;

    while (1) {
        uint32_t t0 = app_timer_cnt_get();
        JOY_idle();
        /* во время игры центр = идти, поэтому долгое удержание не выкидывает из игры */
        if (m->state != MS_PLAY && JOY_exit()) break;

        bool l = JOY_left_pressed(), r = JOY_right_pressed(), c = JOY_act_pressed();
        bool release = !c && prev_c;
        bool pc = release && held < 8; /* короткое нажатие */
        if (c) held++;
        if (release) held = 0;
        if (last_tap < 255) last_tap++;
        prev_c = c;
        if (l || r || c) nrf_pwr_mgmt_feed();
        m->t++;

        m_fb = u8g2_GetBufferPtr(u);
        u8g2_ClearBuffer(u);
        u8g2_SetDrawColor(u, 1);

        switch (m->state) {
        case MS_TITLE:
            rotate(m, 0.02f);
            render(m);
            u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
            pill(u, 14, 4, SW - 28, 17);
            text_center(u, 17, "Прятки 3D");
            pill(u, 2, 34, SW - 4, 28);
            text_center(u, 46, "найди выход, пока");
            text_center(u, 59, "тебя не нашли");
            if (pc) game_reset(m);
            break;

        case MS_PLAY:
            m->play_frames++;
            if (pc) {
                if (last_tap < 12) {
                    m->state = MS_TITLE; /* двойной тап — на заставку */
                    break;
                }
                last_tap = 0;
            }
            if (l) rotate(m, -0.09f);
            if (r) rotate(m, 0.09f);
            if (c) move(m, 0.075f);
            seeker_step(m);
            render(m);
            draw_hud(u, m);
            {
                float ddx = m->sx - m->px, ddy = m->sy - m->py;
                if (ddx * ddx + ddy * ddy < 0.35f) {
                    m->state = MS_CAUGHT;
                    m->end_anim = 0;
                }
                float exd = (m->ex + 0.5f - m->px) * (m->ex + 0.5f - m->px) + (m->ey + 0.5f - m->py) * (m->ey + 0.5f - m->py);
                if (exd < 0.8f) {
                    m->state = MS_WIN;
                    m->end_anim = 0;
                    if (!m_best_frames || m->play_frames < m_best_frames) m_best_frames = m->play_frames;
                }
            }
            break;

        case MS_CAUGHT:
        case MS_WIN: {
            m->end_anim++;
            render(m);
            if (m->state == MS_CAUGHT && m->end_anim < 6 && (m->end_anim & 1)) {
                for (int i = 0; i < SW * SH / 8; i++) m_fb[i] ^= 0xFF;
            }
            u8g2_SetFont(u, u8g2_font_wqy12_t_gb2312a);
            pill(u, 8, 10, SW - 16, 44);
            text_center(u, 26, m->state == MS_WIN ? "Ты сбежал!" : "Тебя нашли!");
            char buf[32];
            uint32_t s = m->play_frames / 30;
            snprintf(buf, sizeof(buf), "время %lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
            text_center(u, 40, buf);
            if (m->end_anim > 25) {
                u8g2_SetFont(u, u8g2_font_likeminecraft_te);
                text_center(u, 51, "O AGAIN");
                if (pc) game_reset(m);
            }
            break;
        }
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
