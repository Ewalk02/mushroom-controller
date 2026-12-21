#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define STORAGE_NVS_NS "myco"

esp_err_t storage_init(void);
bool storage_sd_mounted(void);
int storage_sd_free_mb(void);
esp_err_t storage_mount_sd(void);
bool storage_ensure_layout(void);

bool storage_nvs_get_str(const char *key, char *out, size_t out_len);
bool storage_nvs_set_str(const char *key, const char *value);
bool storage_nvs_get_i32(const char *key, int32_t *out);
bool storage_nvs_set_i32(const char *key, int32_t value);
bool storage_nvs_erase_key(const char *key);
bool storage_nvs_erase_user(void);

bool storage_write_atomic(const char *path, const char *text);
bool storage_read_text(const char *path, char *out, size_t out_len);
bool storage_backup_calibration(void);
bool storage_append_line(const char *path, const char *line);
