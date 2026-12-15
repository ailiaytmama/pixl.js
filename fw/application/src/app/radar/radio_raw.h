#ifndef RADIO_RAW_H
#define RADIO_RAW_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Прямое управление радио nRF52832 в обход SoftDevice S112
 * (S112 не умеет сканировать эфир — только быть устройством).
 * Перед использованием SoftDevice выключается; вернуть его можно только перезагрузкой.
 */

bool radio_raw_begin(void); /* выключить SoftDevice, запустить HFXO */
bool radio_raw_active(void);

/* RSSI на частоте 2400+mhz_offset МГц (0..80), в -dBm (чем меньше, тем сильнее сигнал) */
uint8_t radio_raw_rssi(uint8_t mhz_offset);

/* Приём рекламных пакетов BLE на канале 37/38/39 в течение window_ms.
 * cb вызывается на каждый пакет с правильным CRC. */
typedef void (*radio_adv_cb_t)(const uint8_t *pdu, uint8_t len, int8_t rssi_dbm);
void radio_raw_listen_adv(uint8_t adv_channel, uint16_t window_ms, radio_adv_cb_t cb);

void radio_raw_off(void);

#endif
