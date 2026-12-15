#ifndef NDEF_TAG_H
#define NDEF_TAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Сборка образа метки NTAG215 (540 байт) с NDEF-сообщением.
 * Чистый C без зависимостей от SDK — проверяется на компьютере.
 */

#define NDEF_TAG_SIZE 540

typedef enum {
    NDEF_CARD_URL,
    NDEF_CARD_WIFI,
    NDEF_CARD_CONTACT,
    NDEF_CARD_APP,
    NDEF_CARD_GEO,
    NDEF_CARD_MSG, /* a = адрес странички, b = текст (кодируется в #фрагмент) */
    NDEF_CARD_EMPTY,
} ndef_card_type_t;

typedef struct {
    ndef_card_type_t type;
    const char *title;
    const char *a; /* ссылка / SSID / имя / пакет / координаты */
    const char *b; /* пароль / телефон / NULL */
} ndef_card_t;

/* Записывает образ метки в tag (NDEF_TAG_SIZE байт). Возвращает длину NDEF или -1, если не влезло. */
int ndef_tag_build(uint8_t *tag, const ndef_card_t *card, const uint8_t uid7[7]);

#endif
