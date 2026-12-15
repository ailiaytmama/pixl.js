#include "app_desktop.h"
#include "mini_app_registry.h"

#include "mui_include.h"

#include "card_list_view.h"
#include "i18n/language.h"
#include "mini_app_launcher.h"

#include "settings.h"

/*
 * Главное меню в стиле плейса: вертикальная лента карточек с капсулой.
 */

typedef enum { DESKTOP_VIEW_ID_MAIN } desktop_view_id_t;

static void app_desktop_on_run(mini_app_inst_t *p_app_inst);
static void app_desktop_on_kill(mini_app_inst_t *p_app_inst);
static void app_desktop_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event);

typedef struct {
    card_list_view_t *p_list;
    mui_view_dispatcher_t *p_view_dispatcher;
} app_desktop_t;

typedef struct {
    uint32_t id;
    uint8_t icon;
    const char *name;
} desktop_entry_t;

static const desktop_entry_t m_entries[] = {
    {MINI_APP_ID_REMOTE, UI_ICON_REMOTE, "Пульт"},
    {MINI_APP_ID_GAME, UI_ICON_GAME, "Игры"},
    {MINI_APP_ID_NFC_MAGIC, UI_ICON_NFC, "NFC-магия"},
    {MINI_APP_ID_LINK, UI_ICON_LINK, "Связь с сайтом"},
    {MINI_APP_ID_RADAR, UI_ICON_RADAR, "Радар"},
    {MINI_APP_ID_DRAW, UI_ICON_BRUSH, "Рисовалка"},
    {MINI_APP_ID_THERMO, UI_ICON_THERMO, "Термометр"},
    {MINI_APP_ID_SETTINGS, UI_ICON_SETTINGS, "Настройки"},
};

/* запоминаем, где стоял фокус, чтобы после выхода из приложения вернуться туда же */
static uint8_t m_last_focus = 0;

static void app_desktop_on_list_event(card_list_event_t event, card_list_view_t *p_list) {
    if (event == CARD_LIST_EVENT_SELECTED) {
        m_last_focus = card_list_view_get_focus(p_list);
        mini_app_launcher_run(mini_app_launcher(), card_list_view_get_data(p_list));
    }
}

void app_desktop_on_run(mini_app_inst_t *p_app_inst) {
    app_desktop_t *p_app_handle = mui_mem_malloc(sizeof(app_desktop_t));

    p_app_inst->p_handle = p_app_handle;
    p_app_handle->p_view_dispatcher = mui_view_dispatcher_create();
    p_app_handle->p_list = card_list_view_create();

    for (uint32_t i = 0; i < sizeof(m_entries) / sizeof(m_entries[0]); i++) {
        if (mini_app_registry_find_by_id(m_entries[i].id) != NULL) {
            card_list_view_add(p_app_handle->p_list, m_entries[i].icon, m_entries[i].name, NULL, m_entries[i].id);
        }
    }
    card_list_view_set_focus(p_app_handle->p_list, m_last_focus);
    card_list_view_set_event_cb(p_app_handle->p_list, app_desktop_on_list_event);
    card_list_view_set_user_data(p_app_handle->p_list, p_app_handle);

    mui_view_dispatcher_add_view(p_app_handle->p_view_dispatcher, DESKTOP_VIEW_ID_MAIN,
                                 card_list_view_get_view(p_app_handle->p_list));
    mui_view_dispatcher_attach(p_app_handle->p_view_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_switch_to_view(p_app_handle->p_view_dispatcher, DESKTOP_VIEW_ID_MAIN);
}

void app_desktop_on_kill(mini_app_inst_t *p_app_inst) {
    app_desktop_t *p_app_handle = p_app_inst->p_handle;

    mui_view_dispatcher_switch_to_view(p_app_handle->p_view_dispatcher, VIEW_NONE);
    mui_view_dispatcher_detach(p_app_handle->p_view_dispatcher, MUI_LAYER_WINDOW);
    mui_view_dispatcher_free(p_app_handle->p_view_dispatcher);
    card_list_view_free(p_app_handle->p_list);

    mui_mem_free(p_app_handle);

    p_app_inst->p_handle = NULL;
}

void app_desktop_on_event(mini_app_inst_t *p_app_inst, mini_app_event_t *p_event) {}

mini_app_t app_desktop_info = {.id = MINI_APP_ID_DESKTOP,
                               .name = "desktop",
                               .icon = 0xe1f0,
                               .deamon = false,
                               .sys = true,
                               .hibernate_enabled = false,
                               .run_cb = app_desktop_on_run,
                               .kill_cb = app_desktop_on_kill,
                               .on_event_cb = app_desktop_on_event};
