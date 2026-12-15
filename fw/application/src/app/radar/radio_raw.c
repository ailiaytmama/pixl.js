#include "radio_raw.h"

#include "nrf.h"
#include "nrf_delay.h"
#include "nrf_drv_clock.h"
#include "nrf_sdh.h"
#include "app_timer.h"

static bool m_active = false;
static uint8_t m_rx_buf[48] __attribute__((aligned(4)));

bool radio_raw_active(void) { return m_active; }

static void radio_disable(void) {
    if (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled) {
        NRF_RADIO->EVENTS_DISABLED = 0;
        NRF_RADIO->TASKS_DISABLE = 1;
        uint32_t guard = 0;
        while (NRF_RADIO->EVENTS_DISABLED == 0 && guard++ < 100000) {
        }
    }
    NRF_RADIO->EVENTS_DISABLED = 0;
}

bool radio_raw_begin(void) {
    if (m_active) {
        return true;
    }
    if (nrf_sdh_is_enabled()) {
        if (nrf_sdh_disable_request() != NRF_SUCCESS) {
            return false;
        }
        uint32_t guard = 0;
        while (nrf_sdh_is_enabled() && guard++ < 1000) {
            nrf_delay_ms(1);
        }
        if (nrf_sdh_is_enabled()) {
            return false;
        }
    }

    /* радио нужен кварц 32 МГц */
    nrf_drv_clock_hfclk_request(NULL);
    uint32_t guard = 0;
    while (!nrf_drv_clock_hfclk_is_running() && guard++ < 2000) {
        nrf_delay_us(50);
    }

    NRF_RADIO->POWER = 1;
    NRF_RADIO->MODE = RADIO_MODE_MODE_Ble_1Mbit << RADIO_MODE_MODE_Pos;
    NRF_RADIO->TXPOWER = 0;
    m_active = true;
    return true;
}

void radio_raw_off(void) {
    if (!m_active) {
        return;
    }
    radio_disable();
    NRF_RADIO->POWER = 0;
    nrf_drv_clock_hfclk_release();
    m_active = false;
}

static void config_ble_adv(uint8_t adv_channel) {
    static const uint8_t freq[3] = {2, 26, 80}; /* 2402, 2426, 2480 МГц */
    uint8_t idx = (adv_channel >= 37 && adv_channel <= 39) ? (adv_channel - 37) : 0;

    NRF_RADIO->MODE = RADIO_MODE_MODE_Ble_1Mbit << RADIO_MODE_MODE_Pos;
    NRF_RADIO->FREQUENCY = freq[idx];
    NRF_RADIO->DATAWHITEIV = adv_channel;

    NRF_RADIO->PCNF0 = (1UL << RADIO_PCNF0_S0LEN_Pos) | (8UL << RADIO_PCNF0_LFLEN_Pos) | (0UL << RADIO_PCNF0_S1LEN_Pos);
    NRF_RADIO->PCNF1 = (RADIO_PCNF1_WHITEEN_Enabled << RADIO_PCNF1_WHITEEN_Pos) |
                       (RADIO_PCNF1_ENDIAN_Little << RADIO_PCNF1_ENDIAN_Pos) | (3UL << RADIO_PCNF1_BALEN_Pos) |
                       (0UL << RADIO_PCNF1_STATLEN_Pos) | (40UL << RADIO_PCNF1_MAXLEN_Pos);

    /* Access Address рекламных каналов 0x8E89BED6 */
    NRF_RADIO->BASE0 = 0x89BED600;
    NRF_RADIO->PREFIX0 = 0x8E;
    NRF_RADIO->RXADDRESSES = 1;

    NRF_RADIO->CRCCNF = (RADIO_CRCCNF_LEN_Three << RADIO_CRCCNF_LEN_Pos) |
                        (RADIO_CRCCNF_SKIPADDR_Skip << RADIO_CRCCNF_SKIPADDR_Pos);
    NRF_RADIO->CRCPOLY = 0x00065B;
    NRF_RADIO->CRCINIT = 0x555555;

    NRF_RADIO->PACKETPTR = (uint32_t)m_rx_buf;
}

uint8_t radio_raw_rssi(uint8_t mhz_offset) {
    if (!m_active) {
        return 127;
    }
    radio_disable();
    NRF_RADIO->FREQUENCY = mhz_offset;
    NRF_RADIO->PACKETPTR = (uint32_t)m_rx_buf;
    NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk;

    NRF_RADIO->EVENTS_READY = 0;
    NRF_RADIO->TASKS_RXEN = 1;
    uint32_t guard = 0;
    while (NRF_RADIO->EVENTS_READY == 0 && guard++ < 100000) {
    }
    NRF_RADIO->EVENTS_READY = 0;
    nrf_delay_us(20); /* установление RSSI */

    uint8_t best = 127;
    for (int k = 0; k < 3; k++) {
        NRF_RADIO->EVENTS_RSSIEND = 0;
        NRF_RADIO->TASKS_RSSISTART = 1;
        guard = 0;
        while (NRF_RADIO->EVENTS_RSSIEND == 0 && guard++ < 10000) {
        }
        uint8_t v = (uint8_t)(NRF_RADIO->RSSISAMPLE & 0x7F);
        if (v < best) {
            best = v;
        }
        nrf_delay_us(8);
    }
    NRF_RADIO->SHORTS = 0;
    radio_disable();
    return best;
}

void radio_raw_listen_adv(uint8_t adv_channel, uint16_t window_ms, radio_adv_cb_t cb) {
    if (!m_active) {
        return;
    }
    radio_disable();
    config_ble_adv(adv_channel);

    NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_ADDRESS_RSSISTART_Msk;
    NRF_RADIO->EVENTS_READY = 0;
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->TASKS_RXEN = 1;

    uint32_t start = app_timer_cnt_get();
    uint32_t window_ticks = APP_TIMER_TICKS(window_ms);

    while (app_timer_cnt_diff_compute(app_timer_cnt_get(), start) < window_ticks) {
        if (NRF_RADIO->EVENTS_END) {
            NRF_RADIO->EVENTS_END = 0;
            if (NRF_RADIO->CRCSTATUS == 1) {
                uint8_t len = m_rx_buf[1];
                if (len >= 6 && len <= 37 && cb) {
                    int8_t rssi = -(int8_t)(NRF_RADIO->RSSISAMPLE & 0x7F);
                    cb(m_rx_buf, (uint8_t)(len + 2), rssi);
                }
            }
            NRF_RADIO->TASKS_START = 1; /* ждём следующий пакет */
        }
    }
    NRF_RADIO->SHORTS = 0;
    radio_disable();
}
