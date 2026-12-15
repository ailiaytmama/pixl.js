/*
 * Заставка при включении: неоновая капсула + крупный ник «Спектра» с бликом и искрами.
 * Рисуется напрямую через u8g2, ~1.4 с.
 */

#include "boot_splash.h"

#include <stdbool.h>
#include <string.h>

#include "nrf_delay.h"

#define SPLASH_NICK "Спектра"
#define SPLASH_SUB "CUSTOM FIRMWARE"

extern const uint8_t u8g2_font_likeminecraft_te[];

#define TXT_W 64
#define TXT_H 16

static uint8_t m_txt[TXT_H][TXT_W / 8];
static uint8_t m_txt_w = 0;

static bool px_get(u8g2_t *g, int x, int y) {
    uint8_t *buf = u8g2_GetBufferPtr(g);
    uint8_t tw = u8g2_GetBufferTileWidth(g);
    return (buf[(y / 8) * tw * 8 + x] >> (y & 7)) & 1;
}

/* растеризуем ник мелким шрифтом, чтобы потом вывести его увеличенным в 2 раза */
static void capture_text(u8g2_t *g) {
    memset(m_txt, 0, sizeof(m_txt));
    u8g2_ClearBuffer(g);
    u8g2_SetFont(g, u8g2_font_wqy12_t_gb2312a);
    u8g2_SetDrawColor(g, 1);
    m_txt_w = (uint8_t)u8g2_GetUTF8Width(g, SPLASH_NICK);
    if (m_txt_w > TXT_W) {
        m_txt_w = TXT_W;
    }
    u8g2_DrawUTF8(g, 0, 12, SPLASH_NICK);
    for (int y = 0; y < TXT_H; y++) {
        for (int x = 0; x < m_txt_w; x++) {
            if (px_get(g, x, y)) {
                m_txt[y][x >> 3] |= (uint8_t)(1 << (x & 7));
            }
        }
    }
    u8g2_ClearBuffer(g);
}

static void draw_big_text(u8g2_t *g, int ox, int oy, int reveal_x) {
    for (int y = 0; y < TXT_H; y++) {
        for (int x = 0; x < m_txt_w; x++) {
            if (ox + x * 2 > reveal_x) {
                break;
            }
            if (m_txt[y][x >> 3] & (1 << (x & 7))) {
                u8g2_DrawBox(g, ox + x * 2, oy + y * 2, 2, 2);
            }
        }
    }
}

static uint16_t m_rnd = 0x5EC7;
static uint16_t rnd(void) {
    m_rnd ^= (uint16_t)(m_rnd << 7);
    m_rnd ^= (uint16_t)(m_rnd >> 9);
    m_rnd ^= (uint16_t)(m_rnd << 8);
    return m_rnd;
}

void boot_splash_run(u8g2_t *g) {
    const int W = 128, H = 64;
    const int cap_w = 112, cap_h = 40;
    const int cap_x = (W - cap_w) / 2, cap_y = 6;

    capture_text(g);
    int text_w = m_txt_w * 2;
    int text_x = (W - text_w) / 2;
    int text_y = cap_y + 4;

    const int FRAMES = 46;
    for (int f = 0; f <= FRAMES; f++) {
        u8g2_ClearBuffer(g);
        u8g2_SetDrawColor(g, 1);

        /* 1. капсула раскрывается из центра */
        int grow = f < 12 ? f : 12;
        int cw = cap_w * grow / 12;
        if (cw < 18) cw = 18;
        int cx = (W - cw) / 2;
        u8g2_DrawRFrame(g, cx, cap_y, cw, cap_h, 18 < cw / 2 ? 18 : cw / 2 - 1);
        if (grow >= 12) {
            /* второй контур — «свечение» */
            u8g2_DrawRFrame(g, cap_x - 2, cap_y - 2, cap_w + 4, cap_h + 4, 20);
        }

        /* 2. ник проявляется слева направо */
        if (f >= 10) {
            int reveal = text_x + (f - 10) * text_w / 14;
            draw_big_text(g, text_x, text_y, reveal);
        }

        /* 3. блик пробегает по капсуле */
        if (f >= 24 && f < 38) {
            int sx = cap_x + (f - 24) * (cap_w + cap_h) / 14;
            u8g2_SetDrawColor(g, 2);
            for (int r = 2; r < cap_h - 2; r++) {
                for (int k = 0; k < 3; k++) {
                    int x = sx - r + k * 5;
                    if (x > cap_x + 6 && x < cap_x + cap_w - 6) {
                        u8g2_DrawPixel(g, x, cap_y + r);
                    }
                }
            }
            u8g2_SetDrawColor(g, 1);
        }

        /* 4. искры вокруг капсулы */
        if (f >= 14) {
            for (int i = 0; i < 6; i++) {
                int x = rnd() % W;
                int y = (rnd() & 1) ? (rnd() % (cap_y > 1 ? cap_y - 1 : 1)) : (cap_y + cap_h + 2 + rnd() % 6);
                if (y < H - 12) {
                    u8g2_DrawPixel(g, x, y);
                }
            }
        }

        /* 5. подпись снизу */
        if (f >= 30) {
            u8g2_SetFont(g, u8g2_font_likeminecraft_te);
            int sw = u8g2_GetStrWidth(g, SPLASH_SUB);
            int shown = (f - 30) * 3;
            char sub[24];
            strncpy(sub, SPLASH_SUB, sizeof(sub) - 1);
            sub[sizeof(sub) - 1] = 0;
            if (shown < (int)strlen(sub)) {
                sub[shown] = 0;
            }
            u8g2_DrawStr(g, (W - sw) / 2, H - 4, sub);
        }

        u8g2_SendBuffer(g);
        nrf_delay_ms(f == FRAMES ? 350 : 28);
    }
}
