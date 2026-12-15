#include "link_store.h"

#include <string.h>

#include "mui_mem.h"
#include "vfs.h"

#define LINK_FILE_NAME "/link.bin"
#define LINK_MAGIC 0x4B4E4C50u /* "PLNK" */

link_cfg_t *link_store_load(void) {
    link_cfg_t *cfg = mui_mem_malloc(sizeof(link_cfg_t));
    if (!cfg) {
        return NULL;
    }
    memset(cfg, 0, sizeof(link_cfg_t));
    vfs_driver_t *p_driver = vfs_get_default_driver();
    if (p_driver && p_driver->mounted()) {
        int32_t err = p_driver->read_file_data(LINK_FILE_NAME, cfg, sizeof(link_cfg_t));
        if (err < 0 || cfg->magic != LINK_MAGIC || cfg->n_cards > LINK_MAX_CARDS ||
            cfg->n_phrases > LINK_MAX_PHRASES) {
            memset(cfg, 0, sizeof(link_cfg_t));
        }
    }
    cfg->magic = LINK_MAGIC;
    /* страховка от битых строк */
    for (int i = 0; i < LINK_MAX_CARDS; i++) {
        cfg->cards[i].title[sizeof(cfg->cards[i].title) - 1] = 0;
        cfg->cards[i].a[sizeof(cfg->cards[i].a) - 1] = 0;
        cfg->cards[i].b[sizeof(cfg->cards[i].b) - 1] = 0;
    }
    for (int i = 0; i < LINK_MAX_PHRASES; i++) {
        cfg->phrases[i].title[sizeof(cfg->phrases[i].title) - 1] = 0;
        cfg->phrases[i].text[sizeof(cfg->phrases[i].text) - 1] = 0;
    }
    cfg->msg_text[sizeof(cfg->msg_text) - 1] = 0;
    return cfg;
}

int32_t link_store_save(const link_cfg_t *cfg) {
    vfs_driver_t *p_driver = vfs_get_default_driver();
    if (!p_driver || !p_driver->mounted()) {
        return -1;
    }
    return p_driver->write_file_data(LINK_FILE_NAME, (void *)cfg, sizeof(link_cfg_t));
}

void link_store_free(link_cfg_t *cfg) {
    if (cfg) {
        mui_mem_free(cfg);
    }
}
