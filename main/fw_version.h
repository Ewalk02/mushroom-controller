#pragma once

/*
 * Installed firmware identity. Release builds overwrite the GitHub owner and
 * repository from Kconfig. Local USB builds keep CONFIGURE_ME until those
 * values are set. Do not put a GitHub token in this firmware.
 */

#define FW_PRODUCT_ID           "myco-chamber"
#define FW_HARDWARE_TARGET      "waveshare-esp32-p4-wifi6"
#define FW_VERSION              "1.0.2"
#define FW_CHANNEL              "stable"
#define FW_SCHEMA_VERSION       1
#define FW_PARTITION_SCHEMA     2
#define FW_MIN_UPGRADE_FROM     "0.0.0"
#define FW_OTA_ASSET_BIN        "myco-chamber-esp32p4.bin"
#define FW_OTA_ASSET_MANIFEST   "manifest.json"
#define FW_OTA_MAX_IMAGE_BYTES  (8 * 1024 * 1024)

#ifndef FW_GIT_COMMIT
#define FW_GIT_COMMIT           "unknown"
#endif
#ifndef FW_BUILD_DATE
#define FW_BUILD_DATE           "unknown"
#endif
#ifndef FW_BUILD_ID
#define FW_BUILD_ID             "local"
#endif
