/*
 * Bluetooth HID пульт для Allmiibo/Pixl.js на SoftDevice S112.
 * Клавиатура (ID 1) + Consumer Control (ID 2) + мышь с колесом (ID 3).
 * Сопряжение Just Works с сохранением ключей (Peer Manager + FDS).
 *
 * Важно: модуль ничего не валит через APP_ERROR_CHECK на этапе запуска —
 * любая ошибка показывается на экране, чтобы штука не уходила в перезагрузку.
 */

#include "ble_remote.h"

#include <stdio.h>
#include <string.h>

#include "app_error.h"
#include "app_scheduler.h"
#include "app_timer.h"
#include "ble_advdata.h"
#include "ble_advertising.h"
#include "ble_conn_params.h"
#include "ble_conn_state.h"
#include "ble_hci.h"
#include "ble_hids.h"
#include "ble_srv_common.h"
#include "nrf_ble_gatt.h"
#include "nrf_ble_qwr.h"
#include "nrf_pwr_mgmt.h"
#include "nrf_sdh.h"
#include "nrf_sdh_ble.h"
#include "peer_manager.h"
#include "peer_manager_handler.h"
#include "fds.h"
#include "nrf_delay.h"
#include "nrf_fstorage.h"
#include "nrf_fstorage_sd.h"

#include "nrf_log.h"

#define APP_BLE_CONN_CFG_TAG 1
#define APP_BLE_OBSERVER_PRIO 3

#define DEVICE_NAME "Pixl Remote"

#define APP_ADV_FAST_INTERVAL 0x0028 /* 25 мс */
#define APP_ADV_SLOW_INTERVAL 0x0C80 /* 2 с */
#define APP_ADV_FAST_DURATION 3000   /* 30 с (в 10 мс) */
#define APP_ADV_SLOW_DURATION 18000  /* 180 с */

#define MIN_CONN_INTERVAL MSEC_TO_UNITS(7.5, UNIT_1_25_MS)
#define MAX_CONN_INTERVAL MSEC_TO_UNITS(30, UNIT_1_25_MS)
#define SLAVE_LATENCY 6
#define CONN_SUP_TIMEOUT MSEC_TO_UNITS(4300, UNIT_10_MS)

#define FIRST_CONN_PARAMS_UPDATE_DELAY APP_TIMER_TICKS(5000)
#define NEXT_CONN_PARAMS_UPDATE_DELAY APP_TIMER_TICKS(30000)
#define MAX_CONN_PARAMS_UPDATE_COUNT 3

#define CONNECTED_SLEEP_TIMEOUT_SEC 300

#define BASE_USB_HID_SPEC_VERSION 0x0101

/* индексы input-репортов в массиве ble_hids */
#define REP_IDX_KEYBOARD 0
#define REP_IDX_CONSUMER 1
#define REP_IDX_MOUSE 2

#define REP_ID_KEYBOARD 1
#define REP_ID_CONSUMER 2
#define REP_ID_MOUSE 3

#define KEYBOARD_REP_LEN 8
#define CONSUMER_REP_LEN 2
#define MOUSE_REP_LEN 4
#define KEYBOARD_OUT_REP_LEN 1

BLE_HIDS_DEF(m_hids, NRF_SDH_BLE_TOTAL_LINK_COUNT, KEYBOARD_REP_LEN, CONSUMER_REP_LEN, MOUSE_REP_LEN,
             KEYBOARD_OUT_REP_LEN);
NRF_BLE_GATT_DEF(m_gatt);
NRF_BLE_QWR_DEF(m_qwr);
BLE_ADVERTISING_DEF(m_advertising);

static volatile uint16_t m_conn_handle = BLE_CONN_HANDLE_INVALID;
static bool m_stack_ready = false;
static bool m_pm_ok = false;
static volatile bool m_notif_enabled = false;
static bool m_stopping = false;
static ble_remote_state_t m_state = BLE_REMOTE_OFF;
static uint32_t m_last_error = 0;
static uint16_t m_prev_sleep_timeout = 0;
static uint8_t m_mouse_buttons = 0;

/* ------------------------------------------------------------------ */
/* HID Report Map                                                      */
/* ------------------------------------------------------------------ */

static const uint8_t m_report_map[] = {
    /* Клавиатура, Report ID 1 */
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x06,       /* Usage (Keyboard) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, REP_ID_KEYBOARD,
    0x05, 0x07,       /*   Usage Page (Key Codes) */
    0x19, 0xE0, 0x29, 0xE7,
    0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08,
    0x81, 0x02,       /*   Input (Data, Variable, Absolute) — модификаторы */
    0x95, 0x01, 0x75, 0x08,
    0x81, 0x01,       /*   Input (Constant) — резерв */
    0x95, 0x05, 0x75, 0x01,
    0x05, 0x08,       /*   Usage Page (LEDs) */
    0x19, 0x01, 0x29, 0x05,
    0x91, 0x02,       /*   Output (Data, Variable, Absolute) */
    0x95, 0x01, 0x75, 0x03,
    0x91, 0x01,       /*   Output (Constant) */
    0x95, 0x06, 0x75, 0x08,
    0x15, 0x00, 0x25, 0x65,
    0x05, 0x07,
    0x19, 0x00, 0x29, 0x65,
    0x81, 0x00,       /*   Input (Data, Array) — до 6 клавиш */
    0xC0,

    /* Мультимедиа, Report ID 2 */
    0x05, 0x0C,       /* Usage Page (Consumer) */
    0x09, 0x01,       /* Usage (Consumer Control) */
    0xA1, 0x01,
    0x85, REP_ID_CONSUMER,
    0x15, 0x00, 0x26, 0xFF, 0x03,
    0x19, 0x00, 0x2A, 0xFF, 0x03,
    0x75, 0x10, 0x95, 0x01,
    0x81, 0x00,       /*   Input (Data, Array) */
    0xC0,

    /* Мышь, Report ID 3 */
    0x05, 0x01,
    0x09, 0x02,       /* Usage (Mouse) */
    0xA1, 0x01,
    0x85, REP_ID_MOUSE,
    0x09, 0x01,       /*   Usage (Pointer) */
    0xA1, 0x00,
    0x05, 0x09,       /*     Usage Page (Buttons) */
    0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01,
    0x95, 0x03, 0x75, 0x01,
    0x81, 0x02,
    0x95, 0x01, 0x75, 0x05,
    0x81, 0x01,
    0x05, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x38, /* X, Y, Wheel */
    0x15, 0x81, 0x25, 0x7F,
    0x75, 0x08, 0x95, 0x03,
    0x81, 0x06,       /*     Input (Data, Variable, Relative) */
    0xC0,
    0xC0,
};

/* ------------------------------------------------------------------ */
/* Очередь репортов                                                    */
/* ------------------------------------------------------------------ */

#define TXQ_SIZE 160

typedef struct {
    uint8_t idx;
    uint8_t len;
    uint8_t data[8];
} txq_item_t;

static txq_item_t m_txq[TXQ_SIZE];
static uint16_t m_txq_head = 0;
static uint16_t m_txq_tail = 0;

static uint16_t txq_count(void) { return (uint16_t)((m_txq_tail + TXQ_SIZE - m_txq_head) % TXQ_SIZE); }

static void txq_clear(void) { m_txq_head = m_txq_tail = 0; }
static void txq_clear_sched(void *p_event_data, uint16_t event_size) { txq_clear(); }

static void txq_pump(void) {
    while (m_txq_head != m_txq_tail) {
        if (m_conn_handle == BLE_CONN_HANDLE_INVALID || !m_notif_enabled) {
            return;
        }
        txq_item_t *it = &m_txq[m_txq_head];
        ret_code_t err = ble_hids_inp_rep_send(&m_hids, it->idx, it->len, it->data, m_conn_handle);
        if (err == NRF_ERROR_RESOURCES) {
            return; /* подождём BLE_GATTS_EVT_HVN_TX_COMPLETE */
        }
        if (err != NRF_SUCCESS) {
            NRF_LOG_INFO("hid send err %d", err);
        }
        m_txq_head = (m_txq_head + 1) % TXQ_SIZE;
    }
}

/* BLE-события приходят в прерывании — очередь трогаем только из главного цикла */
static void txq_pump_sched(void *p_event_data, uint16_t event_size) { txq_pump(); }

static void txq_push(uint8_t idx, const uint8_t *data, uint8_t len) {
    if (m_state != BLE_REMOTE_READY) {
        return;
    }
    if (txq_count() >= TXQ_SIZE - 1) {
        return; /* переполнение — просто выкидываем */
    }
    txq_item_t *it = &m_txq[m_txq_tail];
    it->idx = idx;
    it->len = len;
    memcpy(it->data, data, len);
    m_txq_tail = (m_txq_tail + 1) % TXQ_SIZE;
}

/* ------------------------------------------------------------------ */
/* Состояние                                                           */
/* ------------------------------------------------------------------ */

static void update_state(void) {
    if (!m_stack_ready) {
        m_state = m_last_error ? BLE_REMOTE_ERROR : BLE_REMOTE_OFF;
    } else if (m_conn_handle == BLE_CONN_HANDLE_INVALID) {
        m_state = (m_advertising.adv_mode_current != BLE_ADV_MODE_IDLE) ? BLE_REMOTE_ADVERTISING : BLE_REMOTE_OFF;
    } else {
        m_state = m_notif_enabled ? BLE_REMOTE_READY : BLE_REMOTE_CONNECTED;
    }
}

static void set_error(uint32_t err) {
    if (err != NRF_SUCCESS && m_last_error == 0) {
        m_last_error = err;
        NRF_LOG_INFO("ble_remote error 0x%x", err);
    }
}

/* ------------------------------------------------------------------ */
/* Обработчики                                                         */
/* ------------------------------------------------------------------ */

static void advertising_start(void) {
    if (!m_stack_ready || m_conn_handle != BLE_CONN_HANDLE_INVALID) {
        return;
    }
    m_advertising.adv_modes_config.ble_adv_on_disconnect_disabled = false;
    ret_code_t err = ble_advertising_start(&m_advertising, BLE_ADV_MODE_FAST);
    if (err != NRF_SUCCESS && err != NRF_ERROR_INVALID_STATE) {
        set_error(err);
    }
    update_state();
}

static void pm_evt_handler(pm_evt_t const *p_evt) {
    pm_handler_on_pm_evt(p_evt);
    pm_handler_disconnect_on_sec_failure(p_evt);
    pm_handler_flash_clean(p_evt);

    if (p_evt->evt_id == PM_EVT_PEERS_DELETE_SUCCEEDED) {
        if (!m_stopping) {
            advertising_start();
        }
    }
}

static void on_hids_evt(ble_hids_t *p_hids, ble_hids_evt_t *p_evt) {
    switch (p_evt->evt_type) {
    case BLE_HIDS_EVT_NOTIF_ENABLED:
        m_notif_enabled = true;
        app_sched_event_put(NULL, 0, txq_pump_sched);
        break;
    case BLE_HIDS_EVT_NOTIF_DISABLED:
        break;
    default:
        break;
    }
    update_state();
}

static void service_error_handler(uint32_t nrf_error) { set_error(nrf_error); }

static void on_adv_evt(ble_adv_evt_t ble_adv_evt) { update_state(); }

static void ble_evt_handler(ble_evt_t const *p_ble_evt, void *p_context) {
    ret_code_t err;

    switch (p_ble_evt->header.evt_id) {
    case BLE_GAP_EVT_CONNECTED:
        m_conn_handle = p_ble_evt->evt.gap_evt.conn_handle;
        m_notif_enabled = false;
        nrf_ble_qwr_conn_handle_assign(&m_qwr, m_conn_handle);
        m_prev_sleep_timeout = nrf_pwr_mgmt_get_timeout();
        if (m_prev_sleep_timeout < CONNECTED_SLEEP_TIMEOUT_SEC) {
            nrf_pwr_mgmt_set_timeout(CONNECTED_SLEEP_TIMEOUT_SEC);
        }
        nrf_pwr_mgmt_feed();
        break;

    case BLE_GAP_EVT_DISCONNECTED:
        m_conn_handle = BLE_CONN_HANDLE_INVALID;
        m_notif_enabled = false;
        app_sched_event_put(NULL, 0, txq_clear_sched);
        if (m_prev_sleep_timeout) {
            nrf_pwr_mgmt_set_timeout(m_prev_sleep_timeout);
            m_prev_sleep_timeout = 0;
        }
        break;

    case BLE_GAP_EVT_PHY_UPDATE_REQUEST: {
        ble_gap_phys_t const phys = {.rx_phys = BLE_GAP_PHY_AUTO, .tx_phys = BLE_GAP_PHY_AUTO};
        sd_ble_gap_phy_update(p_ble_evt->evt.gap_evt.conn_handle, &phys);
    } break;

    case BLE_GAP_EVT_SEC_PARAMS_REQUEST:
        if (!m_pm_ok) {
            /* запасной вариант, если хранилище ключей не поднялось */
            ble_gap_sec_params_t sec = {0};
            sec.bond = 0;
            sec.mitm = 0;
            sec.io_caps = BLE_GAP_IO_CAPS_NONE;
            sec.min_key_size = 7;
            sec.max_key_size = 16;
            sd_ble_gap_sec_params_reply(m_conn_handle, BLE_GAP_SEC_STATUS_SUCCESS, &sec, NULL);
        }
        break;

    case BLE_GATTS_EVT_SYS_ATTR_MISSING:
        if (!m_pm_ok) {
            sd_ble_gatts_sys_attr_set(m_conn_handle, NULL, 0, 0);
        }
        break;

    case BLE_GATTS_EVT_HVN_TX_COMPLETE:
        app_sched_event_put(NULL, 0, txq_pump_sched);
        break;

    case BLE_GATTC_EVT_TIMEOUT:
        sd_ble_gap_disconnect(p_ble_evt->evt.gattc_evt.conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
        break;

    case BLE_GATTS_EVT_TIMEOUT:
        sd_ble_gap_disconnect(p_ble_evt->evt.gatts_evt.conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
        break;

    default:
        break;
    }
    (void)err;
    update_state();
}

static void qwr_error_handler(uint32_t nrf_error) { set_error(nrf_error); }
static void conn_params_error_handler(uint32_t nrf_error) { set_error(nrf_error); }

/* ------------------------------------------------------------------ */
/* Инициализация                                                       */
/* ------------------------------------------------------------------ */

static ret_code_t stack_init(void) {
    ret_code_t err;
    if (!nrf_sdh_is_enabled()) {
        err = nrf_sdh_enable_request();
        if (err) return err;
    }
    uint32_t ram_start = 0;
    err = nrf_sdh_ble_default_cfg_set(APP_BLE_CONN_CFG_TAG, &ram_start);
    if (err) return err;
    err = nrf_sdh_ble_enable(&ram_start);
    if (err) return err;

    NRF_SDH_BLE_OBSERVER(m_ble_observer, APP_BLE_OBSERVER_PRIO, ble_evt_handler, NULL);
    return NRF_SUCCESS;
}

static ret_code_t gap_init(void) {
    ret_code_t err;
    ble_gap_conn_sec_mode_t sec_mode;
    BLE_GAP_CONN_SEC_MODE_SET_OPEN(&sec_mode);

    err = sd_ble_gap_device_name_set(&sec_mode, (const uint8_t *)DEVICE_NAME, strlen(DEVICE_NAME));
    if (err) return err;
    err = sd_ble_gap_appearance_set(BLE_APPEARANCE_HID_KEYBOARD);
    if (err) return err;

    ble_gap_conn_params_t gap_conn_params = {0};
    gap_conn_params.min_conn_interval = MIN_CONN_INTERVAL;
    gap_conn_params.max_conn_interval = MAX_CONN_INTERVAL;
    gap_conn_params.slave_latency = SLAVE_LATENCY;
    gap_conn_params.conn_sup_timeout = CONN_SUP_TIMEOUT;
    return sd_ble_gap_ppcp_set(&gap_conn_params);
}

static ret_code_t hids_init(void) {
    static ble_hids_inp_rep_init_t inp_rep[3];
    static ble_hids_outp_rep_init_t outp_rep[1];
    ble_hids_init_t hids_init_obj;

    memset(inp_rep, 0, sizeof(inp_rep));
    memset(outp_rep, 0, sizeof(outp_rep));

    const uint8_t ids[3] = {REP_ID_KEYBOARD, REP_ID_CONSUMER, REP_ID_MOUSE};
    const uint8_t lens[3] = {KEYBOARD_REP_LEN, CONSUMER_REP_LEN, MOUSE_REP_LEN};
    for (int i = 0; i < 3; i++) {
        inp_rep[i].max_len = lens[i];
        inp_rep[i].rep_ref.report_id = ids[i];
        inp_rep[i].rep_ref.report_type = BLE_HIDS_REP_TYPE_INPUT;
        inp_rep[i].sec.cccd_wr = SEC_JUST_WORKS;
        inp_rep[i].sec.wr = SEC_JUST_WORKS;
        inp_rep[i].sec.rd = SEC_JUST_WORKS;
    }

    outp_rep[0].max_len = KEYBOARD_OUT_REP_LEN;
    outp_rep[0].rep_ref.report_id = REP_ID_KEYBOARD;
    outp_rep[0].rep_ref.report_type = BLE_HIDS_REP_TYPE_OUTPUT;
    outp_rep[0].sec.wr = SEC_JUST_WORKS;
    outp_rep[0].sec.rd = SEC_JUST_WORKS;

    memset(&hids_init_obj, 0, sizeof(hids_init_obj));
    hids_init_obj.evt_handler = on_hids_evt;
    hids_init_obj.error_handler = service_error_handler;
    hids_init_obj.is_kb = false;
    hids_init_obj.is_mouse = false;
    hids_init_obj.inp_rep_count = 3;
    hids_init_obj.p_inp_rep_array = inp_rep;
    hids_init_obj.outp_rep_count = 1;
    hids_init_obj.p_outp_rep_array = outp_rep;
    hids_init_obj.feature_rep_count = 0;
    hids_init_obj.p_feature_rep_array = NULL;
    hids_init_obj.rep_map.data_len = sizeof(m_report_map);
    hids_init_obj.rep_map.p_data = (uint8_t *)m_report_map;
    hids_init_obj.hid_information.bcd_hid = BASE_USB_HID_SPEC_VERSION;
    hids_init_obj.hid_information.b_country_code = 0;
    hids_init_obj.hid_information.flags = HID_INFO_FLAG_REMOTE_WAKE_MSK | HID_INFO_FLAG_NORMALLY_CONNECTABLE_MSK;
    hids_init_obj.included_services_count = 0;
    hids_init_obj.p_included_services_array = NULL;

    hids_init_obj.rep_map.rd_sec = SEC_JUST_WORKS;
    hids_init_obj.hid_information.rd_sec = SEC_JUST_WORKS;
    hids_init_obj.protocol_mode_rd_sec = SEC_JUST_WORKS;
    hids_init_obj.protocol_mode_wr_sec = SEC_JUST_WORKS;
    hids_init_obj.ctrl_point_wr_sec = SEC_JUST_WORKS;

    return ble_hids_init(&m_hids, &hids_init_obj);
}

static ret_code_t advertising_init(void) {
    ble_advertising_init_t init;
    static ble_uuid_t adv_uuids[] = {{BLE_UUID_HUMAN_INTERFACE_DEVICE_SERVICE, BLE_UUID_TYPE_BLE}};

    memset(&init, 0, sizeof(init));
    init.advdata.name_type = BLE_ADVDATA_FULL_NAME;
    init.advdata.include_appearance = true;
    init.advdata.flags = BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE;
    init.advdata.uuids_complete.uuid_cnt = sizeof(adv_uuids) / sizeof(adv_uuids[0]);
    init.advdata.uuids_complete.p_uuids = adv_uuids;

    init.config.ble_adv_fast_enabled = true;
    init.config.ble_adv_fast_interval = APP_ADV_FAST_INTERVAL;
    init.config.ble_adv_fast_timeout = APP_ADV_FAST_DURATION;
    init.config.ble_adv_slow_enabled = true;
    init.config.ble_adv_slow_interval = APP_ADV_SLOW_INTERVAL;
    init.config.ble_adv_slow_timeout = APP_ADV_SLOW_DURATION;

    init.evt_handler = on_adv_evt;
    init.error_handler = service_error_handler;

    ret_code_t err = ble_advertising_init(&m_advertising, &init);
    if (err) return err;
    ble_advertising_conn_cfg_tag_set(&m_advertising, APP_BLE_CONN_CFG_TAG);
    return NRF_SUCCESS;
}

static ret_code_t conn_params_init(void) {
    ble_conn_params_init_t cp_init;
    memset(&cp_init, 0, sizeof(cp_init));
    cp_init.p_conn_params = NULL;
    cp_init.first_conn_params_update_delay = FIRST_CONN_PARAMS_UPDATE_DELAY;
    cp_init.next_conn_params_update_delay = NEXT_CONN_PARAMS_UPDATE_DELAY;
    cp_init.max_conn_params_update_count = MAX_CONN_PARAMS_UPDATE_COUNT;
    cp_init.start_on_notify_cccd_handle = BLE_GATT_HANDLE_INVALID;
    cp_init.disconnect_on_fail = false;
    cp_init.evt_handler = NULL;
    cp_init.error_handler = conn_params_error_handler;
    return ble_conn_params_init(&cp_init);
}

static ret_code_t peer_manager_init(void) {
    ret_code_t err = pm_init();
    if (err) return err;

    ble_gap_sec_params_t sec_param;
    memset(&sec_param, 0, sizeof(sec_param));
    sec_param.bond = 1;
    sec_param.mitm = 0;
    sec_param.lesc = 0;
    sec_param.keypress = 0;
    sec_param.io_caps = BLE_GAP_IO_CAPS_NONE;
    sec_param.oob = 0;
    sec_param.min_key_size = 7;
    sec_param.max_key_size = 16;
    sec_param.kdist_own.enc = 1;
    sec_param.kdist_own.id = 1;
    sec_param.kdist_peer.enc = 1;
    sec_param.kdist_peer.id = 1;

    err = pm_sec_params_set(&sec_param);
    if (err) return err;
    return pm_register(pm_evt_handler);
}

/* ------------------------------------------------------------------ */
/* Самовосстановление хранилища сопряжений                              */
/* Если в области FDS лежит мусор от прошлой прошивки, Peer Manager не  */
/* стартует. Тогда стираем эти 2 страницы и перезагружаемся.            */
/* ------------------------------------------------------------------ */

#define BOND_RESET_MAGIC 0xB0D5EA5Eu
static __attribute__((section(".noinit"))) uint32_t m_bond_reset_magic;

static void fs_reset_evt_handler(nrf_fstorage_evt_t *p_evt) {}

NRF_FSTORAGE_DEF(nrf_fstorage_t m_fs_bond_reset) = {
    .evt_handler = fs_reset_evt_handler,
    .start_addr = 0,
    .end_addr = 0,
};

static void bond_storage_erase_and_reboot(void) {
    uint32_t page_size = NRF_FICR->CODEPAGESIZE;
    uint32_t end = NRF_UICR->NRFFW[0];
    if (end == 0xFFFFFFFF) {
        end = NRF_FICR->CODESIZE * page_size;
    }
    uint32_t pages = (FDS_VIRTUAL_PAGES * FDS_VIRTUAL_PAGE_SIZE * 4) / page_size;
    uint32_t start = end - pages * page_size;

    /* защита: никогда не трогаем область, куда может попасть код приложения (до 0x74000) */
    if (start < 0x74000) {
        return;
    }

    m_fs_bond_reset.start_addr = start;
    m_fs_bond_reset.end_addr = end;
    if (nrf_fstorage_init(&m_fs_bond_reset, &nrf_fstorage_sd, NULL) != NRF_SUCCESS) {
        return;
    }
    if (nrf_fstorage_erase(&m_fs_bond_reset, start, pages, NULL) != NRF_SUCCESS) {
        return;
    }
    for (int i = 0; i < 300 && nrf_fstorage_is_busy(&m_fs_bond_reset); i++) {
        nrf_delay_ms(10);
    }
    m_bond_reset_magic = BOND_RESET_MAGIC;
    nrf_delay_ms(10);
    NVIC_SystemReset();
}

static void remote_init_once(void) {
    static bool tried = false;
    if (tried) {
        return;
    }
    tried = true;

    ret_code_t err;
    if ((err = stack_init()) != NRF_SUCCESS) { set_error(err); return; }
    if ((err = gap_init()) != NRF_SUCCESS) { set_error(err); return; }
    if ((err = nrf_ble_gatt_init(&m_gatt, NULL)) != NRF_SUCCESS) { set_error(err); return; }

    nrf_ble_qwr_init_t qwr_init = {0};
    qwr_init.error_handler = qwr_error_handler;
    if ((err = nrf_ble_qwr_init(&m_qwr, &qwr_init)) != NRF_SUCCESS) { set_error(err); return; }

    if ((err = hids_init()) != NRF_SUCCESS) { set_error(err); return; }
    if ((err = advertising_init()) != NRF_SUCCESS) { set_error(err); return; }
    if ((err = conn_params_init()) != NRF_SUCCESS) { set_error(err); return; }

    /* хранилище сопряжений; если не поднялось — работаем без запоминания */
    err = peer_manager_init();
    m_pm_ok = (err == NRF_SUCCESS);
    if (!m_pm_ok) {
        NRF_LOG_INFO("peer manager failed: %d", err);
        if (m_bond_reset_magic != BOND_RESET_MAGIC) {
            bond_storage_erase_and_reboot(); /* не вернётся, если стёрлось */
        }
    } else {
        m_bond_reset_magic = 0;
    }

    m_stack_ready = true;
}

/* ------------------------------------------------------------------ */
/* Публичное API                                                       */
/* ------------------------------------------------------------------ */

void ble_remote_start(void) {
    m_stopping = false;
    remote_init_once();
    advertising_start();
}

void ble_remote_stop(void) {
    if (!m_stack_ready) {
        return;
    }
    m_stopping = true;
    txq_clear();
    m_advertising.adv_modes_config.ble_adv_on_disconnect_disabled = true;
    if (m_advertising.adv_mode_current != BLE_ADV_MODE_IDLE) {
        sd_ble_gap_adv_stop(m_advertising.adv_handle);
        m_advertising.adv_mode_current = BLE_ADV_MODE_IDLE;
    }
    if (m_conn_handle != BLE_CONN_HANDLE_INVALID) {
        sd_ble_gap_disconnect(m_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
    }
    update_state();
}

ble_remote_state_t ble_remote_get_state(void) {
    if (m_stack_ready) {
        update_state();
    } else if (m_last_error) {
        m_state = BLE_REMOTE_ERROR;
    }
    return m_state;
}

uint32_t ble_remote_last_error(void) { return m_last_error; }

void ble_remote_forget_all(void) {
    if (!m_stack_ready) {
        return;
    }
    if (m_conn_handle != BLE_CONN_HANDLE_INVALID) {
        sd_ble_gap_disconnect(m_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
    }
    if (m_pm_ok) {
        pm_peers_delete();
    }
}

void ble_remote_get_peer_name(char *buf, uint8_t len) {
    /* имя телефона по BLE без GATT-клиента не узнать — показываем количество сохранённых пар */
    if (m_pm_ok) {
        snprintf(buf, len, "пар: %u", (unsigned)pm_peer_count());
    } else {
        snprintf(buf, len, "без памяти");
    }
}

void ble_remote_consumer_tap(uint16_t usage) {
    uint8_t press[CONSUMER_REP_LEN] = {(uint8_t)(usage & 0xFF), (uint8_t)(usage >> 8)};
    uint8_t release[CONSUMER_REP_LEN] = {0, 0};
    txq_push(REP_IDX_CONSUMER, press, CONSUMER_REP_LEN);
    txq_push(REP_IDX_CONSUMER, release, CONSUMER_REP_LEN);
    txq_pump();
}

void ble_remote_key_tap(uint8_t modifiers, uint8_t keycode) {
    uint8_t press[KEYBOARD_REP_LEN] = {modifiers, 0, keycode, 0, 0, 0, 0, 0};
    uint8_t release[KEYBOARD_REP_LEN] = {0};
    txq_push(REP_IDX_KEYBOARD, press, KEYBOARD_REP_LEN);
    txq_push(REP_IDX_KEYBOARD, release, KEYBOARD_REP_LEN);
    txq_pump();
}

/* ASCII -> HID (раскладка US) */
static bool ascii_to_hid(char c, uint8_t *mod, uint8_t *key) {
    static const char *shifted_digits = ")!@#$%^&*(";
    *mod = 0;
    if (c >= 'a' && c <= 'z') {
        *key = HID_KEY_A + (c - 'a');
        return true;
    }
    if (c >= 'A' && c <= 'Z') {
        *mod = HID_MOD_LSHIFT;
        *key = HID_KEY_A + (c - 'A');
        return true;
    }
    if (c >= '1' && c <= '9') {
        *key = 0x1E + (c - '1');
        return true;
    }
    if (c == '0') {
        *key = 0x27;
        return true;
    }
    for (int i = 0; i < 10; i++) {
        if (shifted_digits[i] == c) {
            *mod = HID_MOD_LSHIFT;
            *key = (i == 0) ? 0x27 : (uint8_t)(0x1E + i - 1);
            return true;
        }
    }
    switch (c) {
    case ' ': *key = HID_KEY_SPACE; return true;
    case '\n': *key = HID_KEY_ENTER; return true;
    case '\t': *key = HID_KEY_TAB; return true;
    case '-': *key = 0x2D; return true;
    case '_': *mod = HID_MOD_LSHIFT; *key = 0x2D; return true;
    case '=': *key = 0x2E; return true;
    case '+': *mod = HID_MOD_LSHIFT; *key = 0x2E; return true;
    case '[': *key = 0x2F; return true;
    case '{': *mod = HID_MOD_LSHIFT; *key = 0x2F; return true;
    case ']': *key = 0x30; return true;
    case '}': *mod = HID_MOD_LSHIFT; *key = 0x30; return true;
    case '\\': *key = 0x31; return true;
    case '|': *mod = HID_MOD_LSHIFT; *key = 0x31; return true;
    case ';': *key = 0x33; return true;
    case ':': *mod = HID_MOD_LSHIFT; *key = 0x33; return true;
    case '\'': *key = 0x34; return true;
    case '"': *mod = HID_MOD_LSHIFT; *key = 0x34; return true;
    case '`': *key = 0x35; return true;
    case '~': *mod = HID_MOD_LSHIFT; *key = 0x35; return true;
    case ',': *key = 0x36; return true;
    case '<': *mod = HID_MOD_LSHIFT; *key = 0x36; return true;
    case '.': *key = 0x37; return true;
    case '>': *mod = HID_MOD_LSHIFT; *key = 0x37; return true;
    case '/': *key = 0x38; return true;
    case '?': *mod = HID_MOD_LSHIFT; *key = 0x38; return true;
    default: return false;
    }
}

void ble_remote_type_text(const char *ascii) {
    uint8_t mod, key;
    for (const char *p = ascii; *p; p++) {
        if (ascii_to_hid(*p, &mod, &key)) {
            uint8_t press[KEYBOARD_REP_LEN] = {mod, 0, key, 0, 0, 0, 0, 0};
            uint8_t release[KEYBOARD_REP_LEN] = {0};
            txq_push(REP_IDX_KEYBOARD, press, KEYBOARD_REP_LEN);
            txq_push(REP_IDX_KEYBOARD, release, KEYBOARD_REP_LEN);
        }
    }
    txq_pump();
}


/* ------------------------------------------------------------------ */
/* Русская печать: телефон должен стоять на раскладке «Русский»        */
/* для физической клавиатуры Pixl Remote                               */
/* ------------------------------------------------------------------ */

/* а..я -> клавиши раскладки ЙЦУКЕН */
static const uint8_t m_ru_keys[32] = {
    0x09, /* а f */ 0x36, /* б , */ 0x07, /* в d */ 0x18, /* г u */
    0x0F, /* д l */ 0x17, /* е t */ 0x33, /* ж ; */ 0x13, /* з p */
    0x05, /* и b */ 0x14, /* й q */ 0x15, /* к r */ 0x0E, /* л k */
    0x19, /* м v */ 0x1C, /* н y */ 0x0D, /* о j */ 0x0A, /* п g */
    0x0B, /* р h */ 0x06, /* с c */ 0x11, /* т n */ 0x08, /* у e */
    0x04, /* ф a */ 0x2F, /* х [ */ 0x1A, /* ц w */ 0x1B, /* ч x */
    0x0C, /* ш i */ 0x12, /* щ o */ 0x30, /* ъ ] */ 0x16, /* ы s */
    0x10, /* ь m */ 0x34, /* э ' */ 0x37, /* ю . */ 0x1D, /* я z */
};

static bool ru_to_hid(uint32_t cp, uint8_t *mod, uint8_t *key) {
    *mod = 0;
    if (cp >= 0x430 && cp <= 0x44F) {
        *key = m_ru_keys[cp - 0x430];
        return true;
    }
    if (cp >= 0x410 && cp <= 0x42F) {
        *mod = HID_MOD_LSHIFT;
        *key = m_ru_keys[cp - 0x410];
        return true;
    }
    if (cp == 0x451) { *key = 0x35; return true; }                       /* ё */
    if (cp == 0x401) { *mod = HID_MOD_LSHIFT; *key = 0x35; return true; } /* Ё */
    if (cp >= '1' && cp <= '9') { *key = (uint8_t)(0x1E + (cp - '1')); return true; }
    switch (cp) {
    case '0': *key = 0x27; return true;
    case ' ': *key = HID_KEY_SPACE; return true;
    case '\n': *key = HID_KEY_ENTER; return true;
    case '.': *key = 0x38; return true;
    case ',': *mod = HID_MOD_LSHIFT; *key = 0x38; return true;
    case '!': *mod = HID_MOD_LSHIFT; *key = 0x1E; return true;
    case '"': *mod = HID_MOD_LSHIFT; *key = 0x1F; return true;
    case ';': *mod = HID_MOD_LSHIFT; *key = 0x21; return true;
    case '%': *mod = HID_MOD_LSHIFT; *key = 0x22; return true;
    case ':': *mod = HID_MOD_LSHIFT; *key = 0x23; return true;
    case '?': *mod = HID_MOD_LSHIFT; *key = 0x24; return true;
    case '*': *mod = HID_MOD_LSHIFT; *key = 0x25; return true;
    case '(': *mod = HID_MOD_LSHIFT; *key = 0x26; return true;
    case ')': *mod = HID_MOD_LSHIFT; *key = 0x27; return true;
    case '-': *key = 0x2D; return true;
    case '_': *mod = HID_MOD_LSHIFT; *key = 0x2D; return true;
    case '=': *key = 0x2E; return true;
    case '+': *mod = HID_MOD_LSHIFT; *key = 0x2E; return true;
    default: return false;
    }
}

void ble_remote_type_ru(const char *utf8) {
    const uint8_t *p = (const uint8_t *)utf8;
    while (*p) {
        uint32_t cp;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xE0) == 0xC0 && p[1]) {
            cp = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
            p += 2;
        } else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
            cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            p += 3;
        } else {
            p++;
            continue;
        }
        uint8_t mod, key;
        if (ru_to_hid(cp, &mod, &key)) {
            uint8_t press[KEYBOARD_REP_LEN] = {mod, 0, key, 0, 0, 0, 0, 0};
            uint8_t release[KEYBOARD_REP_LEN] = {0};
            txq_push(REP_IDX_KEYBOARD, press, KEYBOARD_REP_LEN);
            txq_push(REP_IDX_KEYBOARD, release, KEYBOARD_REP_LEN);
        }
    }
    txq_pump();
}

static void mouse_report(int8_t dx, int8_t dy, int8_t wheel) {
    uint8_t rep[MOUSE_REP_LEN] = {m_mouse_buttons, (uint8_t)dx, (uint8_t)dy, (uint8_t)wheel};
    txq_push(REP_IDX_MOUSE, rep, MOUSE_REP_LEN);
}

void ble_remote_mouse_move(int8_t dx, int8_t dy) {
    mouse_report(dx, dy, 0);
    txq_pump();
}

void ble_remote_mouse_wheel(int8_t wheel) {
    mouse_report(0, 0, wheel);
    txq_pump();
}

void ble_remote_mouse_click(void) {
    m_mouse_buttons = 0x01;
    mouse_report(0, 0, 0);
    m_mouse_buttons = 0x00;
    mouse_report(0, 0, 0);
    txq_pump();
}

void ble_remote_mouse_drag(int8_t dx, int8_t dy, uint8_t steps) {
    m_mouse_buttons = 0x01;
    mouse_report(0, 0, 0);
    for (uint8_t i = 0; i < steps; i++) {
        mouse_report(dx, dy, 0);
    }
    m_mouse_buttons = 0x00;
    mouse_report(0, 0, 0);
    txq_pump();
}
