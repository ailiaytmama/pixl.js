#include "mini_app_defines.h"
#include "app_status_bar.h"
#include "app_desktop.h"
#include "app_settings.h"
#include "app_game.h"
#include "app_remote.h"
#include "app_nfc_magic.h"
#include "app_radar.h"
#include "app_thermo.h"
#include "app_draw.h"
#include "app_link.h"
#include <stddef.h>

/*
 * Кастомная прошивка: амибо-функции убраны полностью.
 * Остались: пульт, игры, NFC-магия, радар и настройки (там же «Обновление ПО»).
 */
const mini_app_t* mini_app_registry[] = {
    &app_status_bar_info,
    &app_desktop_info,
    &app_remote_info,
    &app_game_info,
    &app_nfc_magic_info,
    &app_radar_info,
    &app_draw_info,
    &app_link_info,
    &app_thermo_info,
    &app_settings_info
};

const uint32_t mini_app_num = sizeof(mini_app_registry) / sizeof(mini_app_registry[0]);
