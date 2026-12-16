#ifndef APP_NFC_MAGIC_H
#define APP_NFC_MAGIC_H

#include "mini_app_defines.h"

extern mini_app_t app_nfc_magic_info;

/* Вызывается при старте: если в эмуляторе осталась старая амибо-метка — заменяем на пустую NDEF */
void nfc_magic_boot_default(void);

/* Сделать активной меткой свою ссылку (используется рисовалкой) */
#include <stdbool.h>
bool nfc_magic_set_url(const char *title, const char *url);

/* Режим «Связь с приложением»: метка = ссылка на сайт-пульт, сайт может в неё записывать.
 * cb вызывается (в главном цикле) с данными метки после записи. */
#include <stdint.h>
typedef void (*nfc_magic_write_cb_t)(const uint8_t *tag_data);
bool nfc_magic_set_link(nfc_magic_write_cb_t cb);
void nfc_magic_link_done(void);
uint8_t nfc_magic_current(void);
bool nfc_magic_restore(uint8_t index);

#endif
