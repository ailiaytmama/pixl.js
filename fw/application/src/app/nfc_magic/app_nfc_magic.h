#ifndef APP_NFC_MAGIC_H
#define APP_NFC_MAGIC_H

#include "mini_app_defines.h"

extern mini_app_t app_nfc_magic_info;

/* Вызывается при старте: если в эмуляторе осталась старая амибо-метка — заменяем на пустую NDEF */
void nfc_magic_boot_default(void);

/* Сделать активной меткой свою ссылку (используется рисовалкой) */
#include <stdbool.h>
bool nfc_magic_set_url(const char *title, const char *url);

#endif
