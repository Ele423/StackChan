# Qubito C1 Post-E4 Firmware Baseline & Provenance Verification (Work Item 1)

**Status:** Verified (Published to `main` for independent review; C1 branch `b055f40` untouched; zero firmware code or device changes made)  
**Date:** 2026-12-29  
**Baseline Commit:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (`qubito-c1-provider-framework`)  
**Authorization Scope:** Strict read-only inspection only (zero firmware edits, zero flash writes/erases, zero OTA slot switches, zero NVS modifications).

---

## 1. End-to-End Provenance Table

Every link from source commit -> CI build -> CI artifact -> archived binary -> live CoreS3 `ota_0` flash -> both original E4 hardware logs was independently verified via SHA-256 and embedded ESP32-S3 App Descriptor (`0xabcd5432`):

| Item | Verified Evidence |
|---|---|
| **Source commit** | `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (parent `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08`) on `qubito-c1-provider-framework` |
| **CI workflow run** | Run `52451580837` (`Qubito C1 AudioService integration build`, `event=push`, `head_sha=b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a`, `conclusion=success`) |
| **CI Job 1 (Host tests)** | Job `162258742580` (`Host unit tests (CMake / CTest)`): `success`, **7/7 Passed (100%)** (`motion_math_test`, `ai_service_test`, `ai_service_settings_nvs_test`, `voice_mode_router_test`, `ai_service_credentials_nvs_test`, `gemini_live_protocol_test`, `gemini_downlink_pipeline_test`) |
| **CI Job 2 (CoreS3 build)** | Job `162258742869` (`Apply pinned patches and build CoreS3 firmware`, ESP-IDF `v6.1.1`): `success`, binary size `0x3b31f0` (`25%` free in `0x4f0000`) |
| **CI artifact ZIP** | Artifact ID `18115699408` (`qubito-c1-cores3-firmware`), `2,334,398` bytes, SHA-256 `94d57e337fca12793cde5579329bd2f62075457d34c356f876b42693164e9fb6` (verified identically across GitHub API digest, independent download, and local release archive) |
| **Firmware binary (`stack-chan.bin`)** | `3,879,408` bytes (`0x3b31f0`), SHA-256 `f1b3aecf48053e4d3cbfc28a55939bf227de0e38ee34d89c680195d92f736ff3` (exact match across CI artifact, local archive, and live CoreS3 `ota_0` flash readback) |
| **Embedded App Descriptor (`0xabcd5432`)** | `project=stack-chan`, `version=1.6.2`, `idf=v6.1.1`, `compile=Dec 29 2026 04:52:47`, full `elf_sha256=3f722a97909cc9e76c1911b7ca6d7ea1776b7a8afacafaf6540de190f8f459eb` (9-hex boot-banner prefix `3f722a979...`) |
| **Effective `sdkconfig` evidence** | Source `firmware/sdkconfig.defaults` at `b055f40` (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`, `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, `CONFIG_MBEDTLS_HARDWARE_AES=n`, `CONFIG_MBEDTLS_HARDWARE_GCM=n`) plus verbatim CI job `162258742869` `grep -Fx` assertions on generated `sdkconfig`: `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, `# CONFIG_MBEDTLS_HARDWARE_AES is not set` |
| **Original Gemini E4 log** | `c1-gemini-e4-run1.log` (preserved copy archived), SHA-256 `14faec5a72ae2ed65b90da269e37f6ebc28aeb88925aac9e6ff8bb77adf72fd6`; boot banner lines 36–47 confirm `0x20000`, `1.6.2`, `Dec 29 2026 04:52:47`, `ELF file SHA256: 3f722a979...` |
| **Original XiaoZhi E4 log** | `c1-xiaozhi-e4-regression.log` (preserved copy archived), SHA-256 `92bd11b6b4d97918cd1213c8be72483641ee4095a77ddf66384bf09dc957576b`; boot banners lines 36–47 & 351–362 (post-Setup-UI provider switch) and line 594 (`Ota: Running partition: ota_0`) confirm `0x20000`, `1.6.2`, `Dec 29 2026 04:52:47`, `ELF file SHA256: 3f722a979...` |
| **Reference boot logs** | `phase3-c1-boot.log` SHA-256 `c55855626fe3f886b422590e5af4c2d453d4d59cd8471f397016eddd85a5016e`; `phase1-b2-boot.log` SHA-256 `95a61240f09e48bc162a3e54e3dbf1a2dac680441775b9b2492f37c80270a3bc` |

---

## 2. Read-Only CoreS3 Device Flash & OTA State Verification

All device reads were performed in a single controlled read-only pass (`esptool read-flash` only) while Qubito was idle.

### 2.1 Live Partition Table (`0x8000`, 3,072 bytes readback)

| Label | Type | Subtype | Offset | Size |
|---|---|---|---|---|
| `nvs` | `0x01` | `0x02` | `0x00009000` | `0x00004000` (`16,384 B`) |
| `otadata` | `0x01` | `0x00` | `0x0000d000` | `0x00002000` (`8,192 B`) |
| `phy_init` | `0x01` | `0x01` | `0x0000f000` | `0x00001000` (`4,096 B`) |
| `ota_0` | `0x00` | `0x10` | `0x00020000` | `0x004f0000` (`5,177,344 B`) |
| `ota_1` | `0x00` | `0x11` | `0x00510000` | `0x004f0000` (`5,177,344 B`) |
| `assets` | `0x01` | `0x82` | `0x00a00000` | `0x00400000` (`4,194,304 B`) |
| `coredump` | `0x01` | `0x03` | `0x00e00000` | `0x00010000` (`65,536 B`) |

### 2.2 Live `otadata` (`0xd000`, 8,192 bytes readback)

| Sector | Offset | Sequence | Slot | State | Stored CRC32 | Expected CRC32 |
|---|---|---|---|---|---|---|
| Sector 0 | `0xd000` | `7` | `ota_0` | `VALID` | `0x6228c746` | `0x6228c746` (match) |
| Sector 1 | `0xe000` | `6` | `ota_1` | `UNDEFINED` | `0xda94a023` | `0xda94a023` (match) |

### 2.3 Live OTA Slot Readback Comparison

- **`ota_0` (`0x20000`, `3,879,408` bytes):**
  - Readback SHA-256: `f1b3aecf48053e4d3cbfc28a55939bf227de0e38ee34d89c680195d92f736ff3` — **EXACT MATCH** to CI artifact `18115699408` (`b055f40`).
  - App Descriptor: `stack-chan` `1.6.2`, `Dec 29 2026 04:52:47`, `v6.1.1`, `elf_sha256=3f722a97909cc9e76c1911b7ca6d7ea1776b7a8afacafaf6540de190f8f459eb`.
- **`ota_1` (`0x510000`, `3,817,536` bytes):**
  - Readback SHA-256: `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df` — **EXACT MATCH** to permanent B2 archive `stack-chan.bin`.
  - App Descriptor: `stack-chan` `1.6.2`, `Dec 25 2026 20:56:19`, `v6.1.1`, `elf_sha256=757eec46e26520dbd774d073c2cb58e3d1c287d0b54985b5058cb485c4aae64a`.

### 2.4 OTA Fallback vs. Automatic Rollback Semantics

- `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` is enabled in firmware (`firmware/sdkconfig.defaults`), and `Hal::_confirm_ota_image_if_stable()` (`firmware/main/hal/hal.cpp`) marks `PENDING_VERIFY` images `VALID`.
- Because `ota_0` (`seq=7`) is currently in state `VALID` (not `PENDING_VERIFY`), **automatic bootloader rollback on crash is not active**.
- Recovery to frozen B2 (`ota_1`, `seq=6`) is a **manual USB slot switch** (`otatool.py switch_ota_partition --slot 1`).
- Operational bootability of `ota_1` (B2) was previously verified on hardware during Phase 1B (`phase1-b2-boot.log`: loaded from `0x510000`, `Dec 25 2026 20:56:19`, `ELF 757eec46e...`, `Ota: Running partition: ota_1`, reached `idle`) and was not re-triggered during this read-only work item.

### 2.5 Post-Readback Normal Operation & NVS Integrity

- As expected for ESP32-S3 USB-Serial/JTAG, `esptool read-flash` triggered a clean RTS hard reset without modifying flash.
- `post-readback-boot.log` confirmed clean boot from `0x20000` (`Dec 29 2026 04:52:47`, `ELF 3f722a979...`), intact NVS settings (timezone, servo zero offsets, Wi-Fi credentials, `light` theme, XiaoZhi provider mode), `srmodels` load, Wi-Fi association, and healthy post-init SRAM (`72,151 B` after audio init; `19,947 B` free / `17,752 B` min at 24.8 s during activation).
- Raw `nvs` partition bytes were intentionally not dumped to logs to prevent exposing Wi-Fi credentials or device tokens.

---

## 3. Unresolved Verification Limitations (Honest Disclosure)

1. **Full generated `sdkconfig` file not archived by CI:** CI run `52451580837` uploaded `stack-chan.bin` and `stack-chan.bin.sha256` only, not the full generated `firmware/sdkconfig`. Effective `sdkconfig` verification rests on `firmware/sdkconfig.defaults` at `b055f40` plus the three verbatim `grep -Fx` checks logged in CI job `162258742869`.
2. **NVS byte-level immutability across provider switches:** No flash/OTA tool touched `0x9000`; however, switching between Gemini Live and XiaoZhi via Qubito's Setup UI intentionally writes the selected provider key in NVS, so NVS is expected to reflect the currently selected provider rather than remaining byte-identical across provider toggles.
3. **Fallback boot not re-executed in Work Item 1:** Per the read-only authorization boundary, `ota_1` (B2) was verified by SHA-256 readback against the archive and linked to its prior Phase 1B live-boot log (`phase1-b2-boot.log`), without switching OTA boot selection.

---

## 4. Disposition

- **Firmware provenance (`b055f40`):** **Verified**
- **OTA fallback arrangement (`ota_0` = C1 `b055f40`, `ota_1` = Frozen B2):** **Verified (manual USB switch; operational boot backed by Phase 1B log + current readback SHA-256 match)**
