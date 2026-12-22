#include "ota_manifest.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fw_version.h"
#include "mbedtls/base64.h"
#include "mbedtls/pk.h"
#include "ota_pubkey.h"
#include "psa/crypto.h"
#include "semver.h"

static bool psa_ready(void)
{
    static bool ready;
    if (!ready) {
        ready = psa_crypto_init() == PSA_SUCCESS;
    }
    return ready;
}

void ota_sha256_hex(const uint8_t *data, size_t len, char out_hex[65])
{
    uint8_t hash[32];
    size_t hash_len = 0;
    out_hex[0] = '\0';
    if (!psa_ready() ||
        psa_hash_compute(PSA_ALG_SHA_256, data, len, hash, sizeof(hash), &hash_len) != PSA_SUCCESS ||
        hash_len != sizeof(hash)) {
        return;
    }
    for (int i = 0; i < 32; i++) {
        snprintf(out_hex + (i * 2), 3, "%02x", hash[i]);
    }
}

static const char *json_value_after_key(const char *json, const char *key)
{
    char pattern[48];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) {
        return NULL;
    }
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }
    return p;
}

static int json_int(const char *json, const char *key, int fallback)
{
    const char *p = json_value_after_key(json, key);
    if (p == NULL) {
        return fallback;
    }
    return atoi(p);
}

static void json_str(const char *json, const char *key, char *out, size_t len)
{
    if (out == NULL || len == 0) {
        return;
    }
    out[0] = '\0';
    const char *p = json_value_after_key(json, key);
    if (p == NULL || *p != '"') {
        return;
    }
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < len) {
        if (*p == '\\' && p[1] == 'n') {
            out[i++] = '\n';
            p += 2;
            continue;
        }
        if (*p == '\\' && p[1]) {
            p++;
        }
        out[i++] = *p++;
    }
    out[i] = '\0';
}

bool ota_manifest_parse(const char *json, ota_manifest_t *out)
{
    if (json == NULL || out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->schema = json_int(json, "schema", 0);
    out->firmware_schema = json_int(json, "firmware_schema", 0);
    out->partition_schema = json_int(json, "partition_schema", 0);
    out->size = json_int(json, "size", 0);
    json_str(json, "product", out->product, sizeof(out->product));
    json_str(json, "hardware", out->hardware, sizeof(out->hardware));
    json_str(json, "channel", out->channel, sizeof(out->channel));
    json_str(json, "version", out->version, sizeof(out->version));
    json_str(json, "build_id", out->build_id, sizeof(out->build_id));
    json_str(json, "build_date", out->build_date, sizeof(out->build_date));
    json_str(json, "git_commit", out->git_commit, sizeof(out->git_commit));
    json_str(json, "min_upgrade_from", out->min_upgrade_from, sizeof(out->min_upgrade_from));
    json_str(json, "firmware", out->firmware, sizeof(out->firmware));
    json_str(json, "sha256", out->sha256, sizeof(out->sha256));
    json_str(json, "notes", out->notes, sizeof(out->notes));
    json_str(json, "notes_sha256", out->notes_sha256, sizeof(out->notes_sha256));
    json_str(json, "sig_alg", out->sig_alg, sizeof(out->sig_alg));
    json_str(json, "signature", out->signature, sizeof(out->signature));
    return out->schema == 1 && out->version[0] && out->sha256[0] && out->signature[0] &&
           out->firmware[0] && out->size > 0;
}

bool ota_manifest_canonical(const ota_manifest_t *manifest, char *out, size_t out_len)
{
    if (manifest == NULL || out == NULL || out_len == 0) {
        return false;
    }
    const int n = snprintf(out, out_len,
                           "MYCO-OTA-1\n"
                           "product=%s\n"
                           "hardware=%s\n"
                           "channel=%s\n"
                           "version=%s\n"
                           "build_id=%s\n"
                           "build_date=%s\n"
                           "git_commit=%s\n"
                           "firmware_schema=%d\n"
                           "min_upgrade_from=%s\n"
                           "partition_schema=%d\n"
                           "firmware=%s\n"
                           "size=%d\n"
                           "sha256=%s\n"
                           "notes_sha256=%s\n",
                           manifest->product, manifest->hardware, manifest->channel, manifest->version,
                           manifest->build_id, manifest->build_date, manifest->git_commit,
                           manifest->firmware_schema, manifest->min_upgrade_from,
                           manifest->partition_schema, manifest->firmware, manifest->size,
                           manifest->sha256, manifest->notes_sha256);
    return n > 0 && (size_t)n < out_len;
}

bool ota_manifest_verify_signature(const ota_manifest_t *manifest)
{
    if (manifest == NULL || strcmp(manifest->sig_alg, "ecdsa-p256-sha256") != 0) {
        return false;
    }
    if (!psa_ready()) {
        return false;
    }

    char notes_hash[65];
    ota_sha256_hex((const uint8_t *)manifest->notes, strlen(manifest->notes), notes_hash);
    if (notes_hash[0] == '\0' || strcmp(notes_hash, manifest->notes_sha256) != 0) {
        return false;
    }

    char canonical[768];
    if (!ota_manifest_canonical(manifest, canonical, sizeof(canonical))) {
        return false;
    }

    uint8_t hash[32];
    size_t hash_len = 0;
    if (psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)canonical, strlen(canonical),
                         hash, sizeof(hash), &hash_len) != PSA_SUCCESS) {
        return false;
    }

    uint8_t sig[80];
    size_t sig_len = 0;
    if (mbedtls_base64_decode(sig, sizeof(sig), &sig_len,
                              (const unsigned char *)manifest->signature,
                              strlen(manifest->signature)) != 0) {
        return false;
    }

    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    const int parsed = mbedtls_pk_parse_public_key(
        &pk, (const unsigned char *)OTA_MANIFEST_PUBKEY_PEM, sizeof(OTA_MANIFEST_PUBKEY_PEM));
    bool ok = false;
    if (parsed == 0) {
        ok = mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, hash_len, sig, sig_len) == 0;
    }
    mbedtls_pk_free(&pk);
    return ok;
}

bool ota_manifest_compatible(const ota_manifest_t *manifest, const char *installed_version,
                             char *reason, size_t reason_len)
{
    if (reason && reason_len) {
        reason[0] = '\0';
    }
    if (manifest == NULL) {
        return false;
    }
    if (strcmp(manifest->product, FW_PRODUCT_ID) != 0) {
        snprintf(reason, reason_len, "Release is not a Myco Chamber image");
        return false;
    }
    if (strcmp(manifest->hardware, FW_HARDWARE_TARGET) != 0) {
        snprintf(reason, reason_len, "Release is for different hardware");
        return false;
    }
    if (strcmp(manifest->channel, FW_CHANNEL) != 0) {
        snprintf(reason, reason_len, "Release channel is not stable");
        return false;
    }
    if (manifest->firmware_schema != FW_SCHEMA_VERSION) {
        snprintf(reason, reason_len, "Firmware schema is incompatible");
        return false;
    }
    if (manifest->partition_schema != FW_PARTITION_SCHEMA) {
        snprintf(reason, reason_len, "Partition schema is incompatible");
        return false;
    }
    if (strcmp(manifest->firmware, FW_OTA_ASSET_BIN) != 0) {
        snprintf(reason, reason_len, "Unexpected firmware asset name");
        return false;
    }
    if (manifest->size <= 0 || manifest->size > FW_OTA_MAX_IMAGE_BYTES) {
        snprintf(reason, reason_len, "Firmware image exceeds the OTA slot");
        return false;
    }
    if (!semver_at_least(installed_version, manifest->min_upgrade_from)) {
        snprintf(reason, reason_len, "Installed version is below the minimum upgrade version");
        return false;
    }
    if (!semver_is_newer(manifest->version, installed_version)) {
        snprintf(reason, reason_len, "Release is not newer than the installed firmware");
        return false;
    }
    return true;
}
