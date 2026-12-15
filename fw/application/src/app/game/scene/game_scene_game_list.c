#include "app_game.h"
#include "game_scene.h"
#include "game_view.h"

#include "mini_app_launcher.h"
#include "mini_app_registry.h"

#include "tiny_arkanoid.h"
#include "tiny_invaders.h"
#include "tiny_lander.h"
#include "tiny_tris.h"
#include "wall_runner.h"

static uint8_t m_last_game = 0;

static void game_scene_game_list_on_event(card_list_event_t event, card_list_view_t *p_list) {
    app_game_t *app = p_list->user_data;

    if (event == CARD_LIST_EVENT_SELECTED && card_list_view_get_data(p_list) != 0) {
        m_last_game = card_list_view_get_focus(p_list);
        game_view_set_game_run(app->p_game_view, (game_run_t)card_list_view_get_data(p_list));
        mui_scene_dispatcher_next_scene(app->p_scene_dispatcher, GAME_SCENE_PLAY);
    } else {
        /* «Назад» или долгое нажатие */
        mini_app_launcher_kill(mini_app_launcher(), MINI_APP_ID_GAME);
    }
}

void game_scene_game_list_on_enter(void *user_data) {
    app_game_t *app = user_data;
    card_list_view_t *p_list = app->p_list_view;

    card_list_view_clear(p_list);
    card_list_view_add(p_list, UI_ICON_RUNNER, "Стенолаз", "NEW", (uint32_t)wall_runner_run);
    card_list_view_add(p_list, UI_ICON_INVADERS, "Захватчики", NULL, (uint32_t)tiny_invaders_run);
    card_list_view_add(p_list, UI_ICON_ARKANOID, "Арканоид", NULL, (uint32_t)tiny_arkanoid_run);
    card_list_view_add(p_list, UI_ICON_LANDER, "Посадка", NULL, (uint32_t)tiny_lander_run);
    card_list_view_add(p_list, UI_ICON_TETRIS, "Тетрис", NULL, (uint32_t)tiny_tris_run);
    card_list_view_add(p_list, UI_ICON_BACK, "Назад", NULL, 0);
    card_list_view_set_focus(p_list, m_last_game);
    card_list_view_set_event_cb(p_list, game_scene_game_list_on_event);

    mui_view_dispatcher_switch_to_view(app->p_view_dispatcher, GAME_VIEW_ID_LIST);
}

void game_scene_game_list_on_exit(void *user_data) {}
