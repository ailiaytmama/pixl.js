#ifndef BOOT_SPLASH_H
#define BOOT_SPLASH_H

#include "u8g2.h"

/* Заставка «Спектра» при включении (блокирует ~1.5 с) */
void boot_splash_run(u8g2_t *g);

#endif
