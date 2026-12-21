#pragma once

#include "lvgl.h"

void ui_assets_init(void);
const lv_image_dsc_t *ui_assets_bg(void);
const lv_image_dsc_t *ui_assets_splash(void);
const lv_image_dsc_t *ui_assets_logo(void);
const lv_image_dsc_t *ui_assets_thumb(const char *species_id);
const lv_image_dsc_t *ui_assets_photo(const char *species_id);
