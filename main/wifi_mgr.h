#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_SCAN_MAX 12

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool open;
} wifi_scan_item_t;

void wifi_mgr_init(void);
void wifi_mgr_start(void);
bool wifi_mgr_scan(wifi_scan_item_t *items, int *count);
bool wifi_mgr_connect(const char *ssid, const char *password);
void wifi_mgr_disconnect(void);
bool wifi_mgr_connected(void);
void wifi_mgr_status(char *out, size_t len);
const char *wifi_mgr_ip(void);
int wifi_mgr_rssi(void);
