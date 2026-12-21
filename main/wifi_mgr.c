#include "wifi_mgr.h"

#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "settings.h"
#include "time_mgr.h"

static const char *TAG = "wifi";
static EventGroupHandle_t s_events;
static const int CONNECTED_BIT = BIT0;
static bool s_started;
static char s_ip[16] = "0.0.0.0";
static int s_rssi;

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        const settings_t settings = settings_get();
        if (settings.wifi_configured) {
            char pass[65];
            settings_get_wifi_password(pass, sizeof(pass));
            wifi_mgr_connect(settings.wifi_ssid, pass);
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_events, CONNECTED_BIT);
        strncpy(s_ip, "0.0.0.0", sizeof(s_ip));
        ESP_LOGW(TAG, "Wi-Fi disconnected; local control continues");
        if (settings_get().wifi_configured) {
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(s_events, CONNECTED_BIT);
        ESP_LOGI(TAG, "Wi-Fi got IP %s", s_ip);
        time_mgr_start_sntp();
    }
}

void wifi_mgr_init(void)
{
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &on_wifi, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
}

void wifi_mgr_start(void)
{
    if (s_started) {
        return;
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    s_started = true;
}

bool wifi_mgr_scan(wifi_scan_item_t *items, int *count)
{
    if (items == NULL || count == NULL) {
        return false;
    }
    *count = 0;
    wifi_mgr_start();
    wifi_scan_config_t scan = {0};
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) {
        return false;
    }
    uint16_t found = WIFI_SCAN_MAX;
    wifi_ap_record_t records[WIFI_SCAN_MAX];
    if (esp_wifi_scan_get_ap_records(&found, records) != ESP_OK) {
        return false;
    }
    for (uint16_t i = 0; i < found; i++) {
        strncpy(items[i].ssid, (const char *)records[i].ssid, sizeof(items[i].ssid) - 1);
        items[i].rssi = records[i].rssi;
        items[i].open = records[i].authmode == WIFI_AUTH_OPEN;
    }
    *count = found;
    return true;
}

bool wifi_mgr_connect(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    wifi_mgr_start();
    wifi_config_t cfg = {0};
    strncpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid) - 1);
    strncpy((char *)cfg.sta.password, password ? password : "", sizeof(cfg.sta.password) - 1);
    cfg.sta.threshold.authmode = (password && password[0]) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    esp_wifi_disconnect();
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK) {
        return false;
    }
    ESP_LOGI(TAG, "Connecting to SSID %s", ssid);
    return esp_wifi_connect() == ESP_OK;
}

void wifi_mgr_disconnect(void)
{
    esp_wifi_disconnect();
}

bool wifi_mgr_connected(void)
{
    return s_events && (xEventGroupGetBits(s_events) & CONNECTED_BIT);
}

void wifi_mgr_status(char *out, size_t len)
{
    if (wifi_mgr_connected()) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            s_rssi = ap.rssi;
        }
        snprintf(out, len, "Wi-Fi %s  %d dBm", s_ip, s_rssi);
    } else if (settings_get().wifi_configured) {
        snprintf(out, len, "Wi-Fi connecting");
    } else {
        snprintf(out, len, "Wi-Fi off");
    }
}

const char *wifi_mgr_ip(void)
{
    return s_ip;
}

int wifi_mgr_rssi(void)
{
    return s_rssi;
}
