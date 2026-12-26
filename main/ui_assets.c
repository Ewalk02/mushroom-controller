#include "ui_assets.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "ui_assets";

extern const uint8_t bg_home_rgb565_start[] asm("_binary_bg_home_rgb565_start");
extern const uint8_t bg_home_rgb565_end[] asm("_binary_bg_home_rgb565_end");
extern const uint8_t splash_rgb565_start[] asm("_binary_splash_rgb565_start");
extern const uint8_t splash_rgb565_end[] asm("_binary_splash_rgb565_end");
extern const uint8_t logo_rgb565_start[] asm("_binary_logo_rgb565_start");

#define DECL_ASSET(name) \
    extern const uint8_t name##_start[] asm("_binary_" #name "_start")

DECL_ASSET(thumb_blue_oyster_rgb565);
DECL_ASSET(thumb_pink_oyster_rgb565);
DECL_ASSET(thumb_lions_mane_rgb565);
DECL_ASSET(thumb_shiitake_rgb565);
DECL_ASSET(thumb_chestnut_rgb565);
DECL_ASSET(thumb_king_oyster_rgb565);
DECL_ASSET(thumb_turkey_tail_rgb565);
DECL_ASSET(thumb_reishi_rgb565);
DECL_ASSET(thumb_pioppino_rgb565);
DECL_ASSET(thumb_enoki_rgb565);
DECL_ASSET(thumb_cordyceps_rgb565);
DECL_ASSET(thumb_psilocybin_rgb565);
DECL_ASSET(thumb_golden_oyster_rgb565);
DECL_ASSET(thumb_phoenix_rgb565);
DECL_ASSET(thumb_elm_oyster_rgb565);
DECL_ASSET(thumb_maitake_rgb565);
DECL_ASSET(thumb_nameko_rgb565);
DECL_ASSET(thumb_beech_shimeji_rgb565);
DECL_ASSET(thumb_wood_ear_rgb565);
DECL_ASSET(thumb_white_button_rgb565);
DECL_ASSET(thumb_shaggy_mane_rgb565);
DECL_ASSET(thumb_almond_rgb565);
DECL_ASSET(photo_blue_oyster_rgb565);
DECL_ASSET(photo_pink_oyster_rgb565);
DECL_ASSET(photo_lions_mane_rgb565);
DECL_ASSET(photo_shiitake_rgb565);
DECL_ASSET(photo_chestnut_rgb565);
DECL_ASSET(photo_king_oyster_rgb565);
DECL_ASSET(photo_turkey_tail_rgb565);
DECL_ASSET(photo_reishi_rgb565);
DECL_ASSET(photo_pioppino_rgb565);
DECL_ASSET(photo_enoki_rgb565);
DECL_ASSET(photo_cordyceps_rgb565);
DECL_ASSET(photo_psilocybin_rgb565);
DECL_ASSET(photo_golden_oyster_rgb565);
DECL_ASSET(photo_phoenix_rgb565);
DECL_ASSET(photo_elm_oyster_rgb565);
DECL_ASSET(photo_maitake_rgb565);
DECL_ASSET(photo_nameko_rgb565);
DECL_ASSET(photo_beech_shimeji_rgb565);
DECL_ASSET(photo_wood_ear_rgb565);
DECL_ASSET(photo_white_button_rgb565);
DECL_ASSET(photo_shaggy_mane_rgb565);
DECL_ASSET(photo_almond_rgb565);
DECL_ASSET(thumb_user_rgb565);
DECL_ASSET(photo_user_rgb565);

typedef struct {
    const char *id;
    lv_image_dsc_t thumb;
    lv_image_dsc_t photo;
} species_asset_t;

static lv_image_dsc_t s_bg;
static lv_image_dsc_t s_splash;
static lv_image_dsc_t s_logo;
static uint8_t *s_bg_ram;
static uint8_t *s_splash_ram;
static species_asset_t s_species[22];
static lv_image_dsc_t s_user_thumb;
static lv_image_dsc_t s_user_photo;

static void fill_dsc(lv_image_dsc_t *dsc, const uint8_t *data, uint16_t w, uint16_t h)
{
    memset(dsc, 0, sizeof(*dsc));
    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_RGB565;
    dsc->header.w = w;
    dsc->header.h = h;
    dsc->header.stride = (uint16_t)(w * 2);
    dsc->data_size = (uint32_t)w * (uint32_t)h * 2U;
    dsc->data = data;
}

void ui_assets_init(void)
{
    const size_t bg_size = (size_t)(bg_home_rgb565_end - bg_home_rgb565_start);
    fill_dsc(&s_bg, bg_home_rgb565_start, 800, 480);
    fill_dsc(&s_splash, splash_rgb565_start, 800, 480);
    fill_dsc(&s_logo, logo_rgb565_start, 40, 40);

    static const char *ids[22] = {
        "blue_oyster", "pink_oyster", "lions_mane", "shiitake", "chestnut", "king_oyster",
        "turkey_tail", "reishi", "pioppino", "enoki", "cordyceps", "psilocybin",
        "golden_oyster", "phoenix", "elm_oyster", "maitake", "nameko", "beech_shimeji",
        "wood_ear", "white_button", "shaggy_mane", "almond",
    };
    const uint8_t *thumbs[22] = {
        thumb_blue_oyster_rgb565_start, thumb_pink_oyster_rgb565_start, thumb_lions_mane_rgb565_start,
        thumb_shiitake_rgb565_start, thumb_chestnut_rgb565_start, thumb_king_oyster_rgb565_start,
        thumb_turkey_tail_rgb565_start, thumb_reishi_rgb565_start, thumb_pioppino_rgb565_start,
        thumb_enoki_rgb565_start, thumb_cordyceps_rgb565_start, thumb_psilocybin_rgb565_start,
        thumb_golden_oyster_rgb565_start, thumb_phoenix_rgb565_start, thumb_elm_oyster_rgb565_start,
        thumb_maitake_rgb565_start, thumb_nameko_rgb565_start, thumb_beech_shimeji_rgb565_start,
        thumb_wood_ear_rgb565_start, thumb_white_button_rgb565_start, thumb_shaggy_mane_rgb565_start,
        thumb_almond_rgb565_start,
    };
    const uint8_t *photos[22] = {
        photo_blue_oyster_rgb565_start, photo_pink_oyster_rgb565_start, photo_lions_mane_rgb565_start,
        photo_shiitake_rgb565_start, photo_chestnut_rgb565_start, photo_king_oyster_rgb565_start,
        photo_turkey_tail_rgb565_start, photo_reishi_rgb565_start, photo_pioppino_rgb565_start,
        photo_enoki_rgb565_start, photo_cordyceps_rgb565_start, photo_psilocybin_rgb565_start,
        photo_golden_oyster_rgb565_start, photo_phoenix_rgb565_start, photo_elm_oyster_rgb565_start,
        photo_maitake_rgb565_start, photo_nameko_rgb565_start, photo_beech_shimeji_rgb565_start,
        photo_wood_ear_rgb565_start, photo_white_button_rgb565_start, photo_shaggy_mane_rgb565_start,
        photo_almond_rgb565_start,
    };
    for (int i = 0; i < 22; i++) {
        s_species[i].id = ids[i];
        fill_dsc(&s_species[i].thumb, thumbs[i], 104, 104);
        fill_dsc(&s_species[i].photo, photos[i], 200, 200);
    }
    fill_dsc(&s_user_thumb, thumb_user_rgb565_start, 104, 104);
    fill_dsc(&s_user_photo, photo_user_rgb565_start, 200, 200);

    s_bg_ram = heap_caps_malloc(bg_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_bg_ram != NULL && bg_size == s_bg.data_size) {
        memcpy(s_bg_ram, bg_home_rgb565_start, bg_size);
        s_bg.data = s_bg_ram;
        ESP_LOGI(TAG, "Home background copied to PSRAM (%u bytes)", (unsigned)bg_size);
    } else {
        ESP_LOGW(TAG, "Home background stays in flash");
    }

    const size_t splash_size = (size_t)(splash_rgb565_end - splash_rgb565_start);
    s_splash_ram = heap_caps_malloc(splash_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_splash_ram != NULL && splash_size == s_splash.data_size) {
        memcpy(s_splash_ram, splash_rgb565_start, splash_size);
        s_splash.data = s_splash_ram;
        ESP_LOGI(TAG, "Splash image copied to PSRAM (%u bytes)", (unsigned)splash_size);
    } else {
        ESP_LOGW(TAG, "Splash image stays in flash");
    }
}

const lv_image_dsc_t *ui_assets_bg(void)
{
    return &s_bg;
}

const lv_image_dsc_t *ui_assets_splash(void)
{
    return &s_splash;
}

const lv_image_dsc_t *ui_assets_logo(void)
{
    return &s_logo;
}

static const species_asset_t *find_species(const char *species_id)
{
    if (species_id != NULL) {
        for (int i = 0; i < 22; i++) {
            if (strcmp(s_species[i].id, species_id) == 0) {
                return &s_species[i];
            }
        }
    }
    return NULL;
}

const lv_image_dsc_t *ui_assets_thumb(const char *species_id)
{
    const species_asset_t *found = find_species(species_id);
    return found != NULL ? &found->thumb : &s_user_thumb;
}

const lv_image_dsc_t *ui_assets_photo(const char *species_id)
{
    const species_asset_t *found = find_species(species_id);
    return found != NULL ? &found->photo : &s_user_photo;
}
