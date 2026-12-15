#ifndef APP_NFC_MAGIC_H
#define APP_NFC_MAGIC_H

#include "mini_app_defines.h"

extern mini_app_t app_nfc_magic_info;

/* Вызывается при старте: если в эмуляторе осталась старая амибо-метка — заменяем на пустую NDEF */
void nfc_magic_boot_default(void);

#endif
