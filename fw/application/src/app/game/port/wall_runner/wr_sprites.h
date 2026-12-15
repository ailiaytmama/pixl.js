#ifndef WR_SPRITES_H
#define WR_SPRITES_H

#include <stdint.h>

/* Спрайты персонажа 26x30: ink (чёрное), mask (силуэт + обводка), hair (волосы),
 * якоря: голова x,y; ближняя рука x,y; дальняя рука x,y; середина торса x,y */
#define WR_SPR_W 26
#define WR_SPR_H 30
#define WR_SPR_ROW 4

typedef struct {
    uint8_t ink[WR_SPR_H * WR_SPR_ROW];
    uint8_t mask[WR_SPR_H * WR_SPR_ROW];
    uint8_t hair[WR_SPR_H * WR_SPR_ROW];
    int8_t anchor[8];
} wr_sprite_t;

enum {
    WR_SPR_RUN0_L, WR_SPR_RUN0_R,
    WR_SPR_RUN1_L, WR_SPR_RUN1_R,
    WR_SPR_RUN2_L, WR_SPR_RUN2_R,
    WR_SPR_RUN3_L, WR_SPR_RUN3_R,
    WR_SPR_JUMP0_L, WR_SPR_JUMP0_R,
    WR_SPR_JUMP1_L, WR_SPR_JUMP1_R,
    WR_SPR_COUNT
};

extern const wr_sprite_t wr_sprites[WR_SPR_COUNT];

#endif
