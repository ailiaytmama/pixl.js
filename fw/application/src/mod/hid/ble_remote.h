#ifndef BLE_REMOTE_H
#define BLE_REMOTE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Bluetooth-пульт: устройство представляется телефону/ноуту как
 * клавиатура + мультимедиа-кнопки + мышь (HID over GATT), с сопряжением.
 */

typedef enum {
    BLE_REMOTE_OFF,         /* стек не запущен */
    BLE_REMOTE_ADVERTISING, /* ждём подключения */
    BLE_REMOTE_CONNECTED,   /* подключено, идёт сопряжение */
    BLE_REMOTE_READY,       /* можно слать нажатия */
    BLE_REMOTE_ERROR,
} ble_remote_state_t;

/* Мультимедиа (Consumer Page) */
#define HID_CC_PLAY_PAUSE 0x00CD
#define HID_CC_NEXT 0x00B5
#define HID_CC_PREV 0x00B6
#define HID_CC_VOL_UP 0x00E9
#define HID_CC_VOL_DOWN 0x00EA
#define HID_CC_MUTE 0x00E2

/* Модификаторы клавиатуры */
#define HID_MOD_LCTRL 0x01
#define HID_MOD_LSHIFT 0x02
#define HID_MOD_LALT 0x04
#define HID_MOD_LGUI 0x08

/* Коды клавиш (USB HID Usage, раскладка US) */
#define HID_KEY_A 0x04
#define HID_KEY_D 0x07
#define HID_KEY_L 0x0F
#define HID_KEY_M 0x10
#define HID_KEY_S 0x16
#define HID_KEY_B 0x05
#define HID_KEY_ENTER 0x28
#define HID_KEY_ESC 0x29
#define HID_KEY_TAB 0x2B
#define HID_KEY_SPACE 0x2C
#define HID_KEY_F5 0x3E
#define HID_KEY_RIGHT 0x4F
#define HID_KEY_LEFT 0x50
#define HID_KEY_DOWN 0x51
#define HID_KEY_UP 0x52

void ble_remote_start(void); /* поднять стек (один раз) и начать рекламу */
void ble_remote_stop(void);  /* отключиться и перестать рекламироваться */
ble_remote_state_t ble_remote_get_state(void);
uint32_t ble_remote_last_error(void);
void ble_remote_forget_all(void); /* удалить все сохранённые сопряжения */
void ble_remote_get_peer_name(char *buf, uint8_t len);

/* Отправка нажатий (всё ставится в очередь и уходит по мере готовности) */
void ble_remote_consumer_tap(uint16_t usage);
void ble_remote_key_tap(uint8_t modifiers, uint8_t keycode);
void ble_remote_type_text(const char *ascii);
void ble_remote_type_ru(const char *utf8); /* русский текст, раскладка телефона — «Русский» */
void ble_remote_mouse_move(int8_t dx, int8_t dy);
void ble_remote_mouse_wheel(int8_t wheel);
void ble_remote_mouse_click(void);
void ble_remote_mouse_drag(int8_t dx, int8_t dy, uint8_t steps); /* зажать ЛКМ и протянуть */

#endif
