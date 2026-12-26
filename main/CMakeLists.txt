idf_component_register(
    SRCS
        "app_main.c"
        "outputs.c"
        "sensors.c"
        "safety.c"
        "ui.c"
        "ui_assets.c"
        "light_cal.c"
        "storage.c"
        "settings.c"
        "time_mgr.c"
        "wifi_mgr.c"
        "profiles.c"
        "grow.c"
        "control.c"
        "logger.c"
        "net_api.c"
        "semver.c"
        "ota_manifest.c"
        "ota_mgr.c"
        "crash_log.c"
        "thingspeak.c"
        "touch_guard.c"
        "ntfy.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_driver_gpio
        esp_driver_ledc
        esp_driver_i2c
        esp_driver_sdmmc
        fatfs
        sdmmc
        vfs
        esp_adc
        esp_timer
        esp_system
        freertos
        nvs_flash
        esp_wifi
        esp_netif
        esp_event
        esp_http_server
        lwip
        app_update
        esp_https_ota
        esp_http_client
        mbedtls
        bootloader_support
        esp_partition
        espcoredump
    EMBED_FILES
        "assets/bg_home.rgb565"
        "assets/splash.rgb565"
        "assets/logo.rgb565"
        "assets/thumb_blue_oyster.rgb565"
        "assets/thumb_pink_oyster.rgb565"
        "assets/thumb_lions_mane.rgb565"
        "assets/thumb_shiitake.rgb565"
        "assets/thumb_chestnut.rgb565"
        "assets/thumb_king_oyster.rgb565"
        "assets/thumb_turkey_tail.rgb565"
        "assets/thumb_reishi.rgb565"
        "assets/thumb_pioppino.rgb565"
        "assets/thumb_enoki.rgb565"
        "assets/thumb_cordyceps.rgb565"
        "assets/thumb_psilocybin.rgb565"
        "assets/thumb_golden_oyster.rgb565"
        "assets/thumb_phoenix.rgb565"
        "assets/thumb_elm_oyster.rgb565"
        "assets/thumb_maitake.rgb565"
        "assets/thumb_nameko.rgb565"
        "assets/thumb_beech_shimeji.rgb565"
        "assets/thumb_wood_ear.rgb565"
        "assets/thumb_white_button.rgb565"
        "assets/thumb_shaggy_mane.rgb565"
        "assets/thumb_almond.rgb565"
        "assets/photo_blue_oyster.rgb565"
        "assets/photo_pink_oyster.rgb565"
        "assets/photo_lions_mane.rgb565"
        "assets/photo_shiitake.rgb565"
        "assets/photo_chestnut.rgb565"
        "assets/photo_king_oyster.rgb565"
        "assets/photo_turkey_tail.rgb565"
        "assets/photo_reishi.rgb565"
        "assets/photo_pioppino.rgb565"
        "assets/photo_enoki.rgb565"
        "assets/photo_cordyceps.rgb565"
        "assets/photo_psilocybin.rgb565"
        "assets/photo_golden_oyster.rgb565"
        "assets/photo_phoenix.rgb565"
        "assets/photo_elm_oyster.rgb565"
        "assets/photo_maitake.rgb565"
        "assets/photo_nameko.rgb565"
        "assets/photo_beech_shimeji.rgb565"
        "assets/photo_wood_ear.rgb565"
        "assets/photo_white_button.rgb565"
        "assets/photo_shaggy_mane.rgb565"
        "assets/photo_almond.rgb565"
        "assets/thumb_user.rgb565"
        "assets/photo_user.rgb565"
)

set(MYCO_GIT_COMMIT "unknown")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --short=12 HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE MYCO_GIT_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
endif()
if(MYCO_GIT_COMMIT STREQUAL "")
    set(MYCO_GIT_COMMIT "unknown")
endif()
string(TIMESTAMP MYCO_BUILD_DATE "%Y-%m-%d")
set(MYCO_BUILD_ID "${MYCO_BUILD_DATE}-${MYCO_GIT_COMMIT}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    FW_GIT_COMMIT="${MYCO_GIT_COMMIT}"
    FW_BUILD_DATE="${MYCO_BUILD_DATE}"
    FW_BUILD_ID="${MYCO_BUILD_ID}"
)
