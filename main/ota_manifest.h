#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define OTA_MANIFEST_MAX 4096

typedef struct {
    int schema;
    char product[24];
    char hardware[40];
    char channel[16];
    char version[24];
    char build_id[32];
    char build_date[24];
    char git_commit[16];
    int firmware_schema;
    char min_upgrade_from[24];
    int partition_schema;
    char firmware[48];
    int size;
    char sha256[65];
    char notes[512];
    char notes_sha256[65];
    char sig_alg[32];
    char signature[128];
} ota_manifest_t;

bool ota_manifest_parse(const char *json, ota_manifest_t *out);
bool ota_manifest_canonical(const ota_manifest_t *manifest, char *out, size_t out_len);
bool ota_manifest_verify_signature(const ota_manifest_t *manifest);
bool ota_manifest_compatible(const ota_manifest_t *manifest, const char *installed_version,
                             char *reason, size_t reason_len);
void ota_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);
