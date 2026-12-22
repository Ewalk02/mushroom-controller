#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ota_manifest.h"

typedef enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_NOT_CONFIGURED,
    OTA_STATE_WAITING_WIFI,
    OTA_STATE_WAITING_TIME,
    OTA_STATE_CHECKING,
    OTA_STATE_UP_TO_DATE,
    OTA_STATE_AVAILABLE,
    OTA_STATE_DOWNLOADING,
    OTA_STATE_VERIFYING,
    OTA_STATE_FAILED,
    OTA_STATE_NO_RELEASE,
} ota_state_t;

typedef struct {
    ota_state_t state;
    bool auto_check;
    bool configured;
    bool wifi_connected;
    bool time_trusted;
    bool update_available;
    bool pending_verify;
    bool rollback_possible;
    int progress_pct;
    char installed_version[24];
    char available_version[24];
    char last_check[32];
    char status[96];
    char notes[512];
    char history[192];
    char skipped_version[24];
    char github_owner[40];
    char github_repo[40];
} ota_status_t;

void ota_mgr_start(void);
void ota_mgr_boot_confirm(void);
ota_status_t ota_mgr_status(void);
bool ota_mgr_should_prompt(void);
void ota_mgr_request_check(void);
void ota_mgr_remind_later(void);
void ota_mgr_skip_version(void);
void ota_mgr_set_auto_check(bool enabled);
bool ota_mgr_install_approved(void);
bool ota_mgr_install_from_sd(void);
bool ota_mgr_busy(void);
const char *ota_mgr_state_name(ota_state_t state);
