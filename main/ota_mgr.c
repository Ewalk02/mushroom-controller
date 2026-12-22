#include "ota_mgr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "control.h"
#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "fw_version.h"
#include "grow.h"
#include "light_cal.h"
#include "outputs.h"
#include "psa/crypto.h"
#include "sdkconfig.h"
#include "semver.h"
#include "settings.h"
#include "storage.h"
#include "time_mgr.h"
#include "wifi_mgr.h"

#ifndef CONFIG_MYCO_OTA_GITHUB_OWNER
#define CONFIG_MYCO_OTA_GITHUB_OWNER "CONFIGURE_ME"
#endif
#ifndef CONFIG_MYCO_OTA_GITHUB_REPO
#define CONFIG_MYCO_OTA_GITHUB_REPO "CONFIGURE_ME"
#endif

static const char *TAG = "ota";
static const int CHECK_PERIOD_S = 24 * 60 * 60;
static const int REMIND_DELAY_S = 24 * 60 * 60;
static const int HTTP_TIMEOUT_MS = 20000;
static const int MAX_BACKOFF_S = 6 * 60 * 60;

static SemaphoreHandle_t s_lock;
static EXT_RAM_BSS_ATTR ota_status_t s_status;
static EXT_RAM_BSS_ATTR ota_manifest_t s_manifest;
static EXT_RAM_BSS_ATTR char s_fw_url[256];
static EXT_RAM_BSS_ATTR char s_manifest_url[256];
static bool s_check_requested;
static bool s_install_requested;
static bool s_sd_install_requested;
static bool s_prompt_armed;
static int s_backoff_s = 60;
static int64_t s_next_check_epoch;
static int64_t s_remind_until;
static bool s_started;
static bool s_control_seen;
static bool s_safety_seen;

static void lock(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

static bool source_configured(void)
{
    return strcmp(CONFIG_MYCO_OTA_GITHUB_OWNER, "CONFIGURE_ME") != 0 &&
           strcmp(CONFIG_MYCO_OTA_GITHUB_REPO, "CONFIGURE_ME") != 0 &&
           CONFIG_MYCO_OTA_GITHUB_OWNER[0] && CONFIG_MYCO_OTA_GITHUB_REPO[0];
}

static void set_status(ota_state_t state, const char *text)
{
    lock();
    s_status.state = state;
    strncpy(s_status.status, text ? text : "", sizeof(s_status.status) - 1);
    unlock();
}

static void persist_history(const char *event)
{
    char stamp[32];
    time_mgr_format(stamp, sizeof(stamp));
    char line[160];
    snprintf(line, sizeof(line), "%s %s", stamp, event ? event : "");
    storage_nvs_set_str("ota_hist", line);
    if (storage_sd_mounted()) {
        storage_append_line("/sdcard/myco/logs/equipment/updates.csv", line);
    }
    lock();
    strncpy(s_status.history, line, sizeof(s_status.history) - 1);
    unlock();
}

static void load_prefs(void)
{
    int32_t auto_check = 1;
    if (storage_nvs_get_i32("ota_auto", &auto_check)) {
        s_status.auto_check = auto_check != 0;
    } else {
        s_status.auto_check = true;
    }
    storage_nvs_get_str("ota_skip", s_status.skipped_version, sizeof(s_status.skipped_version));
    storage_nvs_get_str("ota_last", s_status.last_check, sizeof(s_status.last_check));
    storage_nvs_get_str("ota_hist", s_status.history, sizeof(s_status.history));
    int32_t remind = 0;
    if (storage_nvs_get_i32("ota_remind", &remind)) {
        s_remind_until = remind;
    }
}

static void save_last_check(void)
{
    char stamp[32];
    time_mgr_format(stamp, sizeof(stamp));
    storage_nvs_set_str("ota_last", stamp);
    lock();
    strncpy(s_status.last_check, stamp, sizeof(s_status.last_check) - 1);
    unlock();
}

const char *ota_mgr_state_name(ota_state_t state)
{
    switch (state) {
    case OTA_STATE_IDLE: return "Idle";
    case OTA_STATE_NOT_CONFIGURED: return "Update source not configured";
    case OTA_STATE_WAITING_WIFI: return "Waiting for Wi-Fi";
    case OTA_STATE_WAITING_TIME: return "Waiting for trusted time";
    case OTA_STATE_CHECKING: return "Checking GitHub";
    case OTA_STATE_UP_TO_DATE: return "Firmware is up to date";
    case OTA_STATE_AVAILABLE: return "Update available";
    case OTA_STATE_DOWNLOADING: return "Downloading update";
    case OTA_STATE_VERIFYING: return "Verifying update";
    case OTA_STATE_FAILED: return "Update check failed";
    case OTA_STATE_NO_RELEASE: return "No stable release published";
    default: return "Unknown";
    }
}

static bool json_bool_true(const char *json, const char *key)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) {
        return false;
    }
    p += strlen(pattern);
    while (*p == ' ') {
        p++;
    }
    return strncmp(p, "true", 4) == 0;
}

static bool json_quoted_after(const char *json, const char *key, char *out, size_t len)
{
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (p == NULL || out == NULL || len == 0) {
        return false;
    }
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }
    if (*p != '"') {
        return false;
    }
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < len) {
        out[i++] = *p++;
    }
    out[i] = '\0';
    return i > 0;
}

static bool find_asset_url(const char *json, const char *asset_name, char *out, size_t len)
{
    const char *p = json;
    while ((p = strstr(p, "\"name\":")) != NULL) {
        char name[64] = {0};
        if (json_quoted_after(p, "name", name, sizeof(name)) && strcmp(name, asset_name) == 0) {
            const char *url = strstr(p, "\"browser_download_url\":");
            if (url && json_quoted_after(url, "browser_download_url", out, len)) {
                return strncmp(out, "https://", 8) == 0;
            }
        }
        p += 7;
    }
    return false;
}

static bool url_is_github_https(const char *url)
{
    return url && strncmp(url, "https://", 8) == 0 &&
           (strstr(url, "github.com/") || strstr(url, "githubusercontent.com/"));
}

static esp_err_t http_get(const char *url, char *body, size_t body_len, int *status_out, int *retry_after_s)
{
    if (status_out) {
        *status_out = 0;
    }
    if (retry_after_s) {
        *retry_after_s = 0;
    }
    if (!url_is_github_https(url) || body == NULL || body_len < 2) {
        return ESP_ERR_INVALID_ARG;
    }
    body[0] = '\0';

    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = false,
        .buffer_size = 8192,
        .buffer_size_tx = 4096,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    char ua[48];
    snprintf(ua, sizeof(ua), "MycoChamber/%s", FW_VERSION);
    esp_http_client_set_header(client, "User-Agent", ua);
    esp_http_client_set_header(client, "Accept", "application/vnd.github+json");

    /* GitHub release assets answer with HTTP 302 to release-assets.githubusercontent.com.
     * The open/fetch_headers path does not follow that redirect on its own. */
    esp_err_t err = ESP_FAIL;
    int status = 0;
    int content_len = 0;
    for (int hop = 0; hop < 5; hop++) {
        err = esp_http_client_open(client, 0);
        if (err != ESP_OK) {
            esp_http_client_cleanup(client);
            return err;
        }
        content_len = esp_http_client_fetch_headers(client);
        status = esp_http_client_get_status_code(client);
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            if (esp_http_client_set_redirection(client) != ESP_OK) {
                esp_http_client_close(client);
                esp_http_client_cleanup(client);
                return ESP_FAIL;
            }
            esp_http_client_close(client);
            continue;
        }
        break;
    }
    if (status_out) {
        *status_out = status;
    }
    if (retry_after_s) {
        char *retry = NULL;
        if (esp_http_client_get_header(client, "Retry-After", &retry) == ESP_OK && retry) {
            *retry_after_s = atoi(retry);
        }
    }
    if (status < 200 || status >= 300) {
        ESP_LOGW(TAG, "HTTP %d from %s", status, url);
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }
    if (content_len >= (int)body_len) {
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return ESP_ERR_INVALID_SIZE;
    }

    size_t used = 0;
    while (used + 1 < body_len) {
        const int n = esp_http_client_read(client, body + used, (int)(body_len - used - 1));
        if (n < 0) {
            err = ESP_FAIL;
            break;
        }
        if (n == 0) {
            break;
        }
        used += (size_t)n;
    }
    body[used] = '\0';
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return err;
}

static bool hash_partition(const esp_partition_t *part, int size, char out_hex[65])
{
    if (part == NULL || size <= 0 || (size_t)size > part->size) {
        return false;
    }
    if (psa_crypto_init() != PSA_SUCCESS) {
        return false;
    }
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    if (psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        return false;
    }
    uint8_t buf[1024];
    int offset = 0;
    while (offset < size) {
        const int chunk = (size - offset) > (int)sizeof(buf) ? (int)sizeof(buf) : (size - offset);
        if (esp_partition_read(part, offset, buf, chunk) != ESP_OK) {
            psa_hash_abort(&op);
            return false;
        }
        if (psa_hash_update(&op, buf, chunk) != PSA_SUCCESS) {
            psa_hash_abort(&op);
            return false;
        }
        offset += chunk;
    }
    uint8_t hash[32];
    size_t hash_len = 0;
    if (psa_hash_finish(&op, hash, sizeof(hash), &hash_len) != PSA_SUCCESS || hash_len != 32) {
        return false;
    }
    for (int i = 0; i < 32; i++) {
        snprintf(out_hex + (i * 2), 3, "%02x", hash[i]);
    }
    return true;
}

static bool hashes_equal(const char *a, const char *b)
{
    if (a == NULL || b == NULL || strlen(a) != 64 || strlen(b) != 64) {
        return false;
    }
    unsigned diff = 0;
    for (int i = 0; i < 64; i++) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'F') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'F') {
            cb = (char)(cb - 'A' + 'a');
        }
        diff |= (unsigned)(ca ^ cb);
    }
    return diff == 0;
}

static bool prepare_maintenance(char *reason, size_t reason_len)
{
    const control_status_t control = control_get();
    if (control.state == APP_FAULT) {
        snprintf(reason, reason_len, "Update blocked during a critical fault");
        return false;
    }
    if (!grow_flush()) {
        snprintf(reason, reason_len, "Could not persist the active grow");
        return false;
    }
    if (!settings_flush()) {
        snprintf(reason, reason_len, "Could not persist settings");
        return false;
    }
    light_cal_backup();
    control_set_maintenance(true);
    outputs_set_update_lock(true);
    outputs_all_off(OUTPUT_STOP_USER);
    persist_history("update-start");
    return true;
}

static void leave_maintenance(const char *why)
{
    outputs_set_update_lock(false);
    control_set_maintenance(false);
    persist_history(why ? why : "update-aborted");
}

static bool verify_written_image(const esp_partition_t *part, const ota_manifest_t *manifest, char *reason, size_t reason_len)
{
    if (part == NULL) {
        snprintf(reason, reason_len, "No inactive OTA partition");
        return false;
    }
    if (manifest->size > (int)part->size) {
        snprintf(reason, reason_len, "Firmware exceeds partition capacity");
        return false;
    }
    char hex[65];
    if (!hash_partition(part, manifest->size, hex) || !hashes_equal(hex, manifest->sha256)) {
        snprintf(reason, reason_len, "Firmware SHA-256 does not match the signed manifest");
        return false;
    }
    return true;
}

static bool download_https_image(const char *url, const ota_manifest_t *manifest, char *reason, size_t reason_len)
{
    const esp_partition_t *update = esp_ota_get_next_update_partition(NULL);
    if (update == NULL) {
        snprintf(reason, reason_len, "OTA partitions are missing; USB flash is required");
        return false;
    }
    if (manifest->size > (int)update->size) {
        snprintf(reason, reason_len, "Firmware exceeds partition capacity");
        return false;
    }

    /* GitHub release downloads redirect to a long CDN URL. The default 512-byte
     * transmit buffer cannot hold that request line, so OTA never starts. */
    esp_http_client_config_t http = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = false,
        .buffer_size = 8192,
        .buffer_size_tx = 4096,
        .max_redirection_count = 5,
    };
    esp_https_ota_config_t ota = {
        .http_config = &http,
    };
    esp_https_ota_handle_t handle = NULL;
    esp_err_t err = esp_https_ota_begin(&ota, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTPS OTA begin failed: %s", esp_err_to_name(err));
        snprintf(reason, reason_len, "HTTPS OTA could not start");
        return false;
    }

    lock();
    s_status.state = OTA_STATE_DOWNLOADING;
    s_status.progress_pct = 0;
    unlock();

    while (true) {
        err = esp_https_ota_perform(handle);
        const int read = esp_https_ota_get_image_len_read(handle);
        if (read > manifest->size) {
            esp_https_ota_abort(handle);
            snprintf(reason, reason_len, "Downloaded image is larger than the manifest");
            return false;
        }
        if (manifest->size > 0 && read > 0) {
            lock();
            s_status.progress_pct = (read * 100) / manifest->size;
            if (s_status.progress_pct > 99) {
                s_status.progress_pct = 99;
            }
            unlock();
        }
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            break;
        }
    }
    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(handle)) {
        esp_https_ota_abort(handle);
        snprintf(reason, reason_len, "Download interrupted; running firmware kept");
        return false;
    }

    set_status(OTA_STATE_VERIFYING, "Verifying firmware");
    if (!verify_written_image(update, manifest, reason, reason_len)) {
        esp_https_ota_abort(handle);
        return false;
    }
    err = esp_https_ota_finish(handle);
    if (err != ESP_OK) {
        snprintf(reason, reason_len, "Firmware image failed ESP-IDF validation");
        return false;
    }
    return true;
}

static bool install_sd_image(const ota_manifest_t *manifest, char *reason, size_t reason_len)
{
    const esp_partition_t *update = esp_ota_get_next_update_partition(NULL);
    if (update == NULL) {
        snprintf(reason, reason_len, "OTA partitions are missing; USB flash is required");
        return false;
    }
    if (manifest->size > (int)update->size) {
        snprintf(reason, reason_len, "Firmware exceeds partition capacity");
        return false;
    }

    FILE *f = fopen("/sdcard/myco/update/myco-chamber-esp32p4.bin", "rb");
    if (f == NULL) {
        snprintf(reason, reason_len, "SD firmware image is missing");
        return false;
    }

    esp_ota_handle_t handle = 0;
    if (esp_ota_begin(update, manifest->size, &handle) != ESP_OK) {
        fclose(f);
        snprintf(reason, reason_len, "Could not open the inactive OTA slot");
        return false;
    }

    uint8_t buf[1024];
    int written = 0;
    bool ok = true;
    while (written < manifest->size) {
        const size_t n = fread(buf, 1, sizeof(buf), f);
        if (n == 0) {
            ok = false;
            break;
        }
        if (esp_ota_write(handle, buf, n) != ESP_OK) {
            ok = false;
            break;
        }
        written += (int)n;
        lock();
        s_status.progress_pct = (written * 100) / manifest->size;
        unlock();
    }
    fclose(f);
    if (!ok || written != manifest->size) {
        esp_ota_abort(handle);
        snprintf(reason, reason_len, "SD firmware read failed; running firmware kept");
        return false;
    }
    if (!verify_written_image(update, manifest, reason, reason_len)) {
        esp_ota_abort(handle);
        return false;
    }
    if (esp_ota_end(handle) != ESP_OK || esp_ota_set_boot_partition(update) != ESP_OK) {
        snprintf(reason, reason_len, "SD firmware failed validation");
        return false;
    }
    return true;
}

static bool read_sd_text(const char *path, char *out, size_t out_len)
{
    if (path == NULL || out == NULL || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return false;
    }
    const size_t n = fread(out, 1, out_len - 1, f);
    fclose(f);
    out[n] = '\0';
    return n > 0;
}

static bool load_sd_manifest(ota_manifest_t *manifest, char *reason, size_t reason_len)
{
    char json[OTA_MANIFEST_MAX];
    if (!storage_sd_mounted() ||
        !read_sd_text("/sdcard/myco/update/manifest.json", json, sizeof(json))) {
        snprintf(reason, reason_len, "SD manifest is missing");
        return false;
    }
    if (!ota_manifest_parse(json, manifest) || !ota_manifest_verify_signature(manifest)) {
        snprintf(reason, reason_len, "SD manifest signature is invalid");
        return false;
    }
    if (!ota_manifest_compatible(manifest, FW_VERSION, reason, reason_len)) {
        return false;
    }
    return true;
}

static void apply_available(const ota_manifest_t *manifest)
{
    lock();
    s_manifest = *manifest;
    s_status.update_available = true;
    strncpy(s_status.available_version, manifest->version, sizeof(s_status.available_version) - 1);
    strncpy(s_status.notes, manifest->notes, sizeof(s_status.notes) - 1);
    s_status.state = OTA_STATE_AVAILABLE;
    strncpy(s_status.status, "Update available", sizeof(s_status.status) - 1);
    const bool skipped = s_status.skipped_version[0] &&
                         strcmp(s_status.skipped_version, manifest->version) == 0;
    const bool reminding = s_remind_until > 0 && time_mgr_valid() && time(NULL) < s_remind_until;
    s_prompt_armed = !skipped && !reminding;
    unlock();
}

static void check_github(void)
{
    if (!source_configured()) {
        set_status(OTA_STATE_NOT_CONFIGURED, "Set the GitHub owner and repository in firmware config");
        return;
    }
    if (!wifi_mgr_connected()) {
        set_status(OTA_STATE_WAITING_WIFI, "Wi-Fi unavailable; check deferred");
        return;
    }
    if (!time_mgr_valid()) {
        set_status(OTA_STATE_WAITING_TIME, "Trusted time required for HTTPS");
        return;
    }

    set_status(OTA_STATE_CHECKING, "Checking GitHub");
    char url[192];
    snprintf(url, sizeof(url), "https://api.github.com/repos/%s/%s/releases/latest",
             CONFIG_MYCO_OTA_GITHUB_OWNER, CONFIG_MYCO_OTA_GITHUB_REPO);

    char *body = calloc(1, 24576);
    if (body == NULL) {
        set_status(OTA_STATE_FAILED, "Not enough memory for the GitHub response");
        return;
    }

    int status = 0;
    int retry_after = 0;
    const esp_err_t err = http_get(url, body, 24576, &status, &retry_after);
    if (err != ESP_OK || status == 0) {
        free(body);
        set_status(OTA_STATE_FAILED, "GitHub could not be reached; control continues");
        s_backoff_s = s_backoff_s < MAX_BACKOFF_S ? s_backoff_s * 2 : MAX_BACKOFF_S;
        return;
    }
    if (status == 403 || status == 429) {
        free(body);
        set_status(OTA_STATE_FAILED, "GitHub rate limit; check deferred");
        s_backoff_s = retry_after > 0 ? retry_after : (s_backoff_s < MAX_BACKOFF_S ? s_backoff_s * 2 : MAX_BACKOFF_S);
        return;
    }
    if (status == 404) {
        free(body);
        save_last_check();
        set_status(OTA_STATE_NO_RELEASE, "No stable release published");
        s_backoff_s = 60;
        return;
    }
    if (status != 200) {
        free(body);
        set_status(OTA_STATE_FAILED, "GitHub returned an unexpected status");
        return;
    }
    if (json_bool_true(body, "draft") || json_bool_true(body, "prerelease")) {
        free(body);
        save_last_check();
        set_status(OTA_STATE_NO_RELEASE, "Latest GitHub release is not stable");
        return;
    }

    char manifest_url[256] = {0};
    char fw_url[256] = {0};
    const bool have_manifest = find_asset_url(body, FW_OTA_ASSET_MANIFEST, manifest_url, sizeof(manifest_url));
    const bool have_fw = find_asset_url(body, FW_OTA_ASSET_BIN, fw_url, sizeof(fw_url));
    char release_notes[512] = {0};
    json_quoted_after(body, "body", release_notes, sizeof(release_notes));
    free(body);
    if (!have_manifest || !have_fw || !url_is_github_https(manifest_url) || !url_is_github_https(fw_url)) {
        set_status(OTA_STATE_FAILED, "Release is missing the signed manifest or firmware");
        return;
    }

    char *manifest_json = calloc(1, OTA_MANIFEST_MAX);
    if (manifest_json == NULL) {
        set_status(OTA_STATE_FAILED, "Not enough memory for the manifest");
        return;
    }
    int manifest_status = 0;
    if (http_get(manifest_url, manifest_json, OTA_MANIFEST_MAX, &manifest_status, NULL) != ESP_OK ||
        manifest_status != 200) {
        free(manifest_json);
        save_last_check();
        set_status(OTA_STATE_FAILED, "Manifest download failed");
        return;
    }

    ota_manifest_t manifest;
    char reason[96] = {0};
    const bool parsed = ota_manifest_parse(manifest_json, &manifest);
    free(manifest_json);
    if (!parsed) {
        set_status(OTA_STATE_FAILED, "Manifest could not be parsed");
        persist_history("manifest-parse-failed");
        return;
    }
    if (!ota_manifest_verify_signature(&manifest)) {
        set_status(OTA_STATE_FAILED, "Manifest signature rejected");
        persist_history("manifest-rejected");
        return;
    }
    save_last_check();
    s_backoff_s = 60;
    if (!ota_manifest_compatible(&manifest, FW_VERSION, reason, sizeof(reason))) {
        lock();
        s_status.update_available = false;
        s_prompt_armed = false;
        strncpy(s_status.available_version, manifest.version, sizeof(s_status.available_version) - 1);
        unlock();
        set_status(OTA_STATE_UP_TO_DATE, reason[0] ? reason : "Firmware is up to date");
        return;
    }
    if (manifest.notes[0] == '\0' && release_notes[0]) {
        strncpy(manifest.notes, release_notes, sizeof(manifest.notes) - 1);
    }
    strncpy(s_fw_url, fw_url, sizeof(s_fw_url) - 1);
    strncpy(s_manifest_url, manifest_url, sizeof(s_manifest_url) - 1);
    apply_available(&manifest);
    persist_history("update-available");
}

static void run_install(bool from_sd)
{
    char reason[96] = {0};
    ota_manifest_t manifest;
    lock();
    manifest = s_manifest;
    unlock();

    if (from_sd) {
        if (!load_sd_manifest(&manifest, reason, sizeof(reason))) {
            set_status(OTA_STATE_FAILED, reason);
            return;
        }
        lock();
        s_manifest = manifest;
        unlock();
    } else if (!s_status.update_available || s_fw_url[0] == '\0') {
        set_status(OTA_STATE_FAILED, "No approved update is ready");
        return;
    }

    if (!prepare_maintenance(reason, sizeof(reason))) {
        set_status(OTA_STATE_FAILED, reason);
        return;
    }

    const bool ok = from_sd ? install_sd_image(&manifest, reason, sizeof(reason))
                            : download_https_image(s_fw_url, &manifest, reason, sizeof(reason));
    if (!ok) {
        leave_maintenance("update-failed");
        set_status(OTA_STATE_FAILED, reason[0] ? reason : "Update failed");
        return;
    }

    persist_history("update-installed");
    set_status(OTA_STATE_VERIFYING, "Restarting into the new firmware");
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}

static void ota_task(void *arg)
{
    (void)arg;
    bool boot_check_done = false;
    bool was_connected = false;

    while (true) {
        const bool connected = wifi_mgr_connected();
        lock();
        s_status.wifi_connected = connected;
        s_status.time_trusted = time_mgr_valid();
        s_status.configured = source_configured();
        const bool auto_check = s_status.auto_check;
        const bool check_now = s_check_requested;
        const bool install_now = s_install_requested;
        const bool sd_now = s_sd_install_requested;
        s_check_requested = false;
        s_install_requested = false;
        s_sd_install_requested = false;
        unlock();

        if (install_now || sd_now) {
            run_install(sd_now);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        const int64_t now = time_mgr_valid() ? (int64_t)time(NULL) : 0;
        const bool due = now > 0 && s_next_check_epoch > 0 && now >= s_next_check_epoch;
        const bool missed = connected && !was_connected;
        was_connected = connected;

        if (check_now || (auto_check && connected && time_mgr_valid() &&
                          (!boot_check_done || due || missed))) {
            check_github();
            boot_check_done = true;
            if (time_mgr_valid()) {
                s_next_check_epoch = (int64_t)time(NULL) +
                                     ((s_status.state == OTA_STATE_FAILED) ? s_backoff_s : CHECK_PERIOD_S);
            }
        } else if (!connected) {
            if (s_status.state != OTA_STATE_AVAILABLE && s_status.state != OTA_STATE_DOWNLOADING) {
                set_status(source_configured() ? OTA_STATE_WAITING_WIFI : OTA_STATE_NOT_CONFIGURED,
                           source_configured() ? "Wi-Fi unavailable; check deferred"
                                               : "Set the GitHub owner and repository in firmware config");
            }
        } else if (connected && !time_mgr_valid() && s_status.state != OTA_STATE_AVAILABLE) {
            set_status(OTA_STATE_WAITING_TIME, "Trusted time required for HTTPS");
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void confirm_task(void *arg)
{
    (void)arg;
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (running) {
        esp_ota_get_state_partition(running, &state);
    }
    lock();
    s_status.pending_verify = state == ESP_OTA_IMG_PENDING_VERIFY;
    s_status.rollback_possible = esp_ota_check_rollback_is_possible();
    unlock();

    if (state != ESP_OTA_IMG_PENDING_VERIFY) {
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "First boot after update; waiting for startup self-tests");
    vTaskDelay(pdMS_TO_TICKS(8000));

    /*
     * Essential checks only. A missing SHT3X, INA219, photoresistor, SD card,
     * or Wi-Fi link is handled by the normal fault/status paths and must not
     * trap the controller in a rollback loop.
     */
    output_status_t outputs;
    outputs_get_status(&outputs);
    const control_status_t control = control_get();
    const bool ok = s_control_seen && s_safety_seen &&
                    control.state != APP_BOOT &&
                    control.state != APP_MAINTENANCE_UPDATE;
    (void)outputs;
    if (!ok) {
        ESP_LOGE(TAG, "Startup self-test failed; rolling back");
        persist_history("rollback");
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }

    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        ESP_LOGI(TAG, "Updated firmware marked valid");
        persist_history("update-confirmed");
        lock();
        s_status.pending_verify = false;
        unlock();
    }
    vTaskDelete(NULL);
}

void ota_mgr_start(void)
{
    if (s_started) {
        return;
    }
    s_lock = xSemaphoreCreateMutex();
    memset(&s_status, 0, sizeof(s_status));
    strncpy(s_status.installed_version, FW_VERSION, sizeof(s_status.installed_version) - 1);
    strncpy(s_status.github_owner, CONFIG_MYCO_OTA_GITHUB_OWNER, sizeof(s_status.github_owner) - 1);
    strncpy(s_status.github_repo, CONFIG_MYCO_OTA_GITHUB_REPO, sizeof(s_status.github_repo) - 1);
    load_prefs();
    s_status.state = source_configured() ? OTA_STATE_IDLE : OTA_STATE_NOT_CONFIGURED;
    s_started = true;
    xTaskCreate(ota_task, "ota", 12288, NULL, 3, NULL);
}

void ota_mgr_boot_confirm(void)
{
    s_control_seen = true;
    s_safety_seen = true;
    xTaskCreate(confirm_task, "ota_ok", 4096, NULL, 4, NULL);
}

ota_status_t ota_mgr_status(void)
{
    lock();
    ota_status_t copy = s_status;
    unlock();
    copy.wifi_connected = wifi_mgr_connected();
    copy.time_trusted = time_mgr_valid();
    return copy;
}

bool ota_mgr_should_prompt(void)
{
    lock();
    const bool prompt = s_prompt_armed && s_status.update_available &&
                        s_status.state == OTA_STATE_AVAILABLE;
    unlock();
    return prompt;
}

void ota_mgr_request_check(void)
{
    lock();
    s_check_requested = true;
    unlock();
}

void ota_mgr_remind_later(void)
{
    const int32_t until = time_mgr_valid() ? (int32_t)(time(NULL) + REMIND_DELAY_S) : 0;
    storage_nvs_set_i32("ota_remind", until);
    lock();
    s_remind_until = until;
    s_prompt_armed = false;
    unlock();
    persist_history("remind-later");
}

void ota_mgr_skip_version(void)
{
    lock();
    strncpy(s_status.skipped_version, s_status.available_version, sizeof(s_status.skipped_version) - 1);
    s_prompt_armed = false;
    char skipped[24];
    strncpy(skipped, s_status.skipped_version, sizeof(skipped) - 1);
    skipped[sizeof(skipped) - 1] = '\0';
    unlock();
    storage_nvs_set_str("ota_skip", skipped);
    persist_history("skip-version");
}

void ota_mgr_set_auto_check(bool enabled)
{
    storage_nvs_set_i32("ota_auto", enabled ? 1 : 0);
    lock();
    s_status.auto_check = enabled;
    unlock();
}

bool ota_mgr_install_approved(void)
{
    if (ota_mgr_busy()) {
        return false;
    }
    lock();
    s_install_requested = true;
    s_prompt_armed = false;
    unlock();
    return true;
}

bool ota_mgr_install_from_sd(void)
{
    if (ota_mgr_busy() || !storage_sd_mounted()) {
        return false;
    }
    lock();
    s_sd_install_requested = true;
    unlock();
    return true;
}

bool ota_mgr_busy(void)
{
    lock();
    const bool busy = s_status.state == OTA_STATE_DOWNLOADING || s_status.state == OTA_STATE_VERIFYING;
    unlock();
    return busy;
}
