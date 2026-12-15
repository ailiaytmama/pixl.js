#ifndef LINK_STORE_H
#define LINK_STORE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * То, что присылает сайт-пульт: свои NFC-карточки, свои фразы автопечати,
 * последнее сообщение (текст или картинка). Лежит в файле /link.bin на флешке.
 */

#define LINK_MAX_CARDS 6
#define LINK_MAX_PHRASES 8
#define LINK_IMG_W 80
#define LINK_IMG_H 40
#define LINK_IMG_BYTES (LINK_IMG_W * LINK_IMG_H / 8)

typedef struct {
    uint8_t type; /* ndef_card_type_t */
    char title[24];
    char a[100];
    char b[32];
} link_card_t;

typedef struct {
    char title[20];
    char text[60];
} link_phrase_t;

typedef enum { LINK_MSG_NONE, LINK_MSG_TEXT, LINK_MSG_IMAGE } link_msg_type_t;

typedef struct {
    uint32_t magic;
    uint8_t n_cards;
    uint8_t n_phrases;
    uint8_t msg_type;
    uint8_t reserved;
    link_card_t cards[LINK_MAX_CARDS];
    link_phrase_t phrases[LINK_MAX_PHRASES];
    char msg_text[100];
    uint8_t msg_img[LINK_IMG_BYTES];
} link_cfg_t;

/* выделяет в куче интерфейса и читает с флешки (если файла нет — пустой) */
link_cfg_t *link_store_load(void);
int32_t link_store_save(const link_cfg_t *cfg);
void link_store_free(link_cfg_t *cfg);

#endif
