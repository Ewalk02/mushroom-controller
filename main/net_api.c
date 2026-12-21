#include "net_api.h"

#include <stdio.h>
#include <string.h>

#include "control.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "grow.h"
#include "outputs.h"
#include "sensors.h"
#include "settings.h"
#include "time_mgr.h"
#include "wifi_mgr.h"

static const char *TAG = "net";
static httpd_handle_t s_server;

static bool authorized(httpd_req_t *req)
{
    char token[32] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-Myco-Token", token, sizeof(token)) != ESP_OK) {
        return false;
    }
    return strcmp(token, settings_api_token()) == 0;
}

static esp_err_t status_get(httpd_req_t *req)
{
    if (!authorized(req)) {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "token required");
        return ESP_FAIL;
    }
    sensor_reading_t sensors;
    output_status_t outputs;
    sensors_get(&sensors);
    outputs_get_status(&outputs);
    const grow_session_t grow = grow_get();
    char clock[32];
    time_mgr_format(clock, sizeof(clock));
    char body[512];
    snprintf(body, sizeof(body),
             "{\"clock\":\"%s\",\"wifi\":\"%s\",\"species\":\"%s\",\"rh\":%.1f,\"temp_f\":%.1f,"
             "\"light_pct\":%d,\"mister\":%d,\"intake\":%d,\"circ\":%d,\"led\":%d}",
             clock, wifi_mgr_ip(), grow.profile.name,
             sensors.humidity_rh, sensors_c_to_f(sensors.temperature_c), sensors.light_percent,
             outputs.on[OUTPUT_MISTER], outputs.on[OUTPUT_INTAKE],
             outputs.on[OUTPUT_CIRCULATION], outputs.on[OUTPUT_LED]);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

void net_api_start(void)
{
    if (s_server != NULL) {
        return;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGW(TAG, "Local HTTP server did not start");
        return;
    }
    const httpd_uri_t status = {
        .uri = "/api/status",
        .method = HTTP_GET,
        .handler = status_get,
    };
    httpd_register_uri_handler(s_server, &status);
    ESP_LOGI(TAG, "Local API listening; requests need X-Myco-Token");
}
