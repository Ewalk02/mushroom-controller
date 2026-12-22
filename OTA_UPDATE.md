# Myco Chamber firmware updates

This document describes the GitHub OTA system added to the Waveshare ESP32-P4-WIFI6 controller.

The controller checks for a newer **stable** release, asks on the touchscreen, and installs only after explicit approval. Automatic installation stays off.

## What was already on the device

Inspected before any OTA work:

| Item | Finding |
|---|---|
| ESP-IDF | v6.0.1 on this machine; project requires 5.5.5 or newer |
| Flash | 32 MB |
| Partition table | `nvs` + `phy_init` + one 8 MB `factory` app. **No OTA slots.** |
| Wi-Fi | ESP32-C6 over ESP-Hosted SDIO, STA mode, credentials in NVS |
| Version reporting | None beyond the ESP-IDF project name |
| NVS | namespace `myco`: Wi-Fi, settings JSON, grow JSON, API token, clock, `light_fs` |
| microSD | `/sdcard/myco/` config, profiles, grows, logs, backups |
| Grow recovery | `grow_init()` restores `grow_json` from NVS |
| Photoresistor | GPIO20, compiled `BOARD_LIGHT_ADC_FULL_SCALE` = **3358** |

The ESP32-C6 wireless firmware is not updated by this feature.

## One-time USB migration

The old factory partition table cannot receive an OTA image. The first OTA-capable firmware must be flashed over USB.

1. Keep the chamber powered from USB. Do **not** run `erase-flash` or `erase_flash`. A full chip erase would wipe Wi-Fi, settings, grow state, and the stored light calibration.
2. Build and flash bootloader, partition table, and application:

```bash
idf.py -p PORT flash
```

3. The new table keeps `nvs` at `0x9000` and `phy_init` at `0xF000`, so those records survive. `otadata` sits at `0x10000`. The two application slots are `ota_0` at `0x20000` and `ota_1` at `0x820000`, 8 MB each.
4. After this USB flash, later updates can arrive from GitHub or microSD.

USB recovery remains available if an update fails.

## Update source

Local and development builds leave the GitHub source as:

- Owner: `CONFIGURE_ME`
- Repository: `CONFIGURE_ME`
- Channel: `stable`
- Hardware: `waveshare-esp32-p4-wifi6`

Set the real owner and repository in `idf.py menuconfig` under **MYCO CHAMBER**, or let the release workflow fill them from the repository that publishes the tag.

The firmware never contains a GitHub personal access token. Public repositories are read without authentication.

### Private repositories

A private GitHub repository cannot be read safely by putting a long-lived token in every controller. If the release repo is private, put a small HTTPS proxy in front of it. The proxy holds the GitHub credential, serves only the latest stable manifest and firmware, and the controllers continue to use certificate-validated HTTPS with the signed manifest. Do not embed a PAT in firmware.

## Release assets

Each stable GitHub Release must include:

- `myco-chamber-esp32p4.bin`
- `manifest.json`

The manifest is small JSON with version, hardware, sizes, SHA-256, release notes, and an ECDSA P-256 signature over a canonical payload. The controller rejects drafts, prereleases, older versions, other hardware, other partition schemas, oversized images, bad hashes, and bad signatures.

SHA-256 beside the binary is an integrity check only. Authenticity comes from the signature and the public key compiled into the firmware.

## Signing key

A development keypair was generated **outside** this repository:

- Private key: `~/.myco-chamber/ota_signing_key.pem`
- Public key: compiled into `main/ota_pubkey.h`

Do not commit the private key. For GitHub Actions, add the private key PEM as the repository secret `MYCO_OTA_SIGNING_KEY`. The release workflow refuses to publish if that secret is missing.

To sign a local image:

```bash
python3 tools/make_manifest.py \
  --bin build/mushroom_chamber_hwtest.bin \
  --key ~/.myco-chamber/ota_signing_key.pem \
  --version 1.0.1 \
  --notes "Describe the change"
```

## Publishing a stable release

1. Set `FW_VERSION` in `main/fw_version.h` and `PROJECT_VER` in the root `CMakeLists.txt` to the same semantic version.
2. Commit the firmware.
3. Create and push an approved tag such as `v1.0.1`.
4. The **Firmware release** workflow builds ESP32-P4 firmware, runs the host version tests, checks the 8 MB slot, signs `manifest.json`, and publishes the GitHub Release.

Development commits are not published as stable updates.

## What the controller does

- Checks GitHub after boot once Wi-Fi and trusted time are available, every 24 hours, after a missed check when connectivity returns, and when **Check for Updates** is pressed.
- Uses a background task. Environmental control keeps running during a check.
- Treats Wi-Fi or GitHub failure as a deferred check, not a firmware fault.
- Requires trusted time before HTTPS. Certificate validation is never turned off.
- Downloads over HTTPS with the ESP-IDF certificate bundle and follows GitHub redirects.
- Streams the image into the inactive OTA slot. The running slot is not overwritten.
- After approval, saves the grow and settings, turns outputs OFF, enters `MAINTENANCE_UPDATE`, verifies the image, then reboots.
- Blocks an update during `APP_FAULT`.
- If download or verification fails, returns to the previous operating state and keeps the current firmware.

## Rollback self-tests

Application rollback is enabled. On the first boot after an update the new image stays in `PENDING_VERIFY` until these essential checks pass:

- Control task started and left `APP_BOOT`
- Safety/watchdog task started
- Controller is not stuck in the update maintenance state

These do **not** cause rollback:

- SHT3X, INA219, or photoresistor missing
- microSD missing
- Wi-Fi or clock not ready

If the essential checks fail, the bootloader returns to the previous known-good image.

## Settings preserved across a normal update

Wi-Fi credentials, timezone, clock metadata, active grow snapshot, humidity and equipment settings, custom profiles, harvest history, SD logs, and the GPIO20 photoresistor calibration (`3358`) stay in NVS or on the card. The OTA path does not rewrite those schemas before the new image is marked valid.

## microSD fallback

Copy a signed pair to:

- `/sdcard/myco/update/manifest.json`
- `/sdcard/myco/update/myco-chamber-esp32p4.bin`

Then use **Settings → Firmware Update → Install from microSD**. The same compatibility, signature, hash, partition, and rollback checks apply.

## Touchscreen

When a newer compatible version is found, the controller shows current version, available version, notes, and:

- Install Update
- Remind Me Later
- Skip This Version

Remind Later and Skip This Version are stored in NVS. **Settings → System → Firmware Update** shows installed version, latest version, last check, Wi-Fi/time status, notes, history, rollback state, and the automatic-check switch. Automatic installation remains off.

## Acceptance tests

| # | Test | How it is covered now |
|---|---|---|
| 1 | Retrieve latest GitHub release metadata | Implemented; needs a configured public repo and a published release |
| 2 | Detect a newer compatible version | Implemented; host semver test covers numeric comparison |
| 3 | Ignore the installed version | Implemented; host test |
| 4 | Ignore older versions | Implemented; host test |
| 5 | Ignore incompatible hardware | Implemented in manifest compatibility checks |
| 6 | Notify the user | Touchscreen overlay implemented |
| 7 | Do not install without approval | Install starts only from the approval buttons |
| 8 | Remind Later persists | NVS `ota_remind` |
| 9 | Skip This Version persists | NVS `ota_skip` |
| 10 | Wi-Fi loss does not affect environmental controls | Check runs in a separate task; Wi-Fi loss already leaves control running |
| 11 | Download interruption does not erase working firmware | Inactive slot only; abort keeps the running partition |
| 12 | Corrupted firmware is rejected | SHA-256 and ESP-IDF image validation |
| 13 | Incorrect signatures are rejected | ECDSA verify before install |
| 14 | Image larger than the slot is rejected | Manifest size and partition size checks |
| 15 | Valid firmware installs | Implemented; needs physical hardware |
| 16 | Updated app starts and validates itself | Rollback confirm task |
| 17 | Failed startup rolls back | `PENDING_VERIFY` + essential self-tests |
| 18 | Active grow survives | Grow snapshot flushed before reboot; `grow_init()` restores it |
| 19 | Photoresistor calibration survives | Compiled 3358 plus NVS/SD backup; OTA does not change it |
| 20 | Custom profiles and SD history survive | Stored outside the app slots |
| 21 | Works from any internet Wi-Fi | Outbound HTTPS only |
| 22 | No router port forwarding | Device initiates the GitHub requests |
| 23 | USB recovery remains possible | `idf.py flash` still works |

Host tests and the firmware build can be run on the development computer. Items that need a controller on Wi-Fi, a published GitHub Release, a power-cycle during download, or a forced bad image are **physical hardware tests** and are not claimed as verified until they are run on the chamber.
