# C1 PR #9 — Consolidated Final Stage B2 / Stage B3 Procedure & Exit Rules

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Candidate Firmware (`ota_0`, already written & readback-verified in Stage B1):**
- Branch / Commit: `qubito-c1-provider-framework` @ `9ccda2461f960e65ca3f5300d6962a010603c300`
- Post-Merge CI Run: [`#52840740417`](https://github.com/Ele423/StackChan/actions/runs/52840740417) (`push`, `PASS`)
- Locked Artifact: `18277533603` (`qubito-c1-cores3-firmware`, ZIP `2,334,459 B`, SHA-256 `70fd0090061433db6f470e65b59cba1c62a01c9c9fe9db91b004de4a44276b43`)
- `stack-chan.bin`: `3,879,216 B` (`0x3b3130`), SHA-256 `dfdc17ba6e4cd8bdafca97c668e1c1ead429f69426a85946bf2f05bc7607c865`, Compile time `Dec 30 2026 21:14:15`, ELF SHA-256 `0f59640885fc3aae940ee3ed0173ac832c83b35b154306f81cf50a526b7cadab`
- Stage B1 Readback Log SHA-256 (`2026-12-30T22:53:00Z`–`22:54:08Z`): `7424da20f5e42ca7cf5ed50b4c8df8a43424831865a6b5b32ba83707c8ca09fb`

**Protected Recovery Baseline (`ota_1`, verified untouched in Stage B1):**
- Frozen B2 (`bce6eb161620ccdc50f017654a5f42bd7c05551c`): `0x510000`, `3,817,536 B` (`0x3a4040`), SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`, Compile time `Dec 25 2026 20:56:19`, ELF SHA-256 `757eec46e...`
- Verified pre-switch `otadata` (`0xd000..0xefff`, `8,192 B`): SHA-256 `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` (`ota_1`, `seq=12`, `VALID`)
- **Known recovery boundary (accepted by owner):** Frozen B2 in `ota_1` is a **verified bootable recovery image** (`ota_1` hash, `otadata` CRC, 2/2 clean boots from `0x510000`, preserved Wi-Fi/NVS); reliable XiaoZhi voice operation on B2 is **not established** due to pre-existing upstream defects documented in [`C1-PR9-StageA-B2-Fallback-Diagnostics.md`](C1-PR9-StageA-B2-Fallback-Diagnostics.md) (`d424ff3`).

**Related Records:**
- [`C1-PR8-XiaoZhi-three-build-comparison.md`](C1-PR8-XiaoZhi-three-build-comparison.md) (`7799613`)
- [`C1-PR8-01-Gemini-smoke-test-evidence.md`](C1-PR8-01-Gemini-smoke-test-evidence.md) Rev 2 (`3b8a44e`)
- [`C1-PR9-StageA-B2-Fallback-Diagnostics.md`](C1-PR9-StageA-B2-Fallback-Diagnostics.md) (`d424ff3`)
- [`reviews/decision_C1_PR9_StageB1_ChatGPT_2026-12-30.md`](reviews/decision_C1_PR9_StageB1_ChatGPT_2026-12-30.md) (`ce89480`) & [`reviews/review_C1_PR9_StageB1_Claude_2026-12-30_Review-1.md`](reviews/review_C1_PR9_StageB1_Claude_2026-12-30_Review-1.md) (`522ba7c`)

---

> **AUTHORIZATION BOUNDARY (READ FIRST):**  
> **Publishing this document authorizes ZERO device operations.** No `otadata` write, no slot switch, no reboot, no NVS edit, no firmware write, and no hardware test is authorized or performed by this document. **Stage B2** (slot switch + verified boot only) and **Stage B3** (hardware acceptance tests) require **separate explicit owner authorizations** after independent consistency review of this procedure. **Overall C1 device readiness remains WAIT.**

---

## 1. Scope Freeze & Fallback Hierarchy

This document freezes the **final PR #9 validation campaign** for Phase C1:
- **No automatic PR #10, no automatic PR #11, and no new C1 development cycle** unless bounded Stage B3 evidence demonstrates a genuine C1-specific regression.
- Pre-existing upstream defects (`EspSsl` `cfg.timeout_ms = 0` TLS hang and `EspUdp` `3,072 B` internal-SRAM receive-task allocation) remain tracked in the platform-maintenance backlog, not as C1 prerequisites.

### Explicit Fallback Hierarchy
1. **PR #9 (`9ccda24`, `ota_0`)** — Final C1 candidate under validation.
2. **Frozen B2 (`bce6eb1`, `ota_1`)** — Protected recovery baseline and **XiaoZhi fallback** (`10aa7140...6df`).
3. **PR #8 (`362a394`)** — Gemini Live comparison/fallback reference only; **not** the XiaoZhi fallback (carries the documented `+808 B` pre-init runtime SRAM deficit measured in `7799613`).

---

## 2. Pre-Stage-B2 Technical Verifications (Resolved Before Authorization)

### 2.1 Pre-Switch NVS Mode Verification (Proves Gemini Live OTA-Check Bypass Before Booting `ota_0`)
In `9ccda24`, `Application::HandleNetworkConnectedEvent()` (`application.cc:294-301`) bypasses `ActivationTask` and `Ota::CheckVersion()` **only when `external_service_mode_ == true`** (set by `load_initial_service_mode_selection()` in `hal_bridge.cc` when persisted `qubito_ai/config_v2` has `active_service != AIServiceType::XiaoZhi`).

Before Stage B2 writes `otadata` or boots `ota_0`, Stage B2 performs a **strictly read-only NVS dump** (`0x9000`, `0x4000` = `16,384 B`, `--after no-reset`) and verifies locally in Python (printing **zero** secrets, URLs, tokens, or credentials, and never committing or sharing the raw NVS binary):
- Locate the live `qubito_ai` / `config_v2` entry (`PersistedConfig` in `firmware/main/ai_service/ai_service_settings.cpp:14-26`, `ai_service_types.h:9-10`):
  - `magic == 0x51414932` (`"QAI2"`)
  - `schema_version == 2`
  - `active_service == 1` (`AIServiceType::DirectCloudAI` != `XiaoZhi [0]`)
  - `provider == 1` (`AIProvider::GoogleGemini`)
- **Mandatory stop rule:** If `active_service != 1` or `provider != 1`, **STOP immediately before writing `otadata`** — do not assume the OTA-check bypass is active.

### 2.2 Independent `otadata` CRC (`seq=13`, `0x0d952722`), Raw Bytes & Bootloader Rollback Behavior

**Algorithm (`espressif/esp-idf@v6.1.1` `components/bootloader_support/src/bootloader_common_loader.c:73-86`):**
- `bootloader_common_ota_select_crc(s)` computes `esp_rom_crc32_le(UINT32_MAX, (uint8_t*)&s->ota_seq, 4)` over **only** the 4 little-endian bytes of `ota_seq` (reflected IEEE 802.3 polynomial `0xEDB88320`, pre-inverted initial register `~0xFFFFFFFF = 0`, final bitwise invert).

**Independent Bit-by-Bit + `binascii.crc32` Verification:**

| `ota_seq` | Selected Slot | Raw 4-Byte LE | Bit-by-Bit `esp_rom_crc32_le` | `binascii.crc32(..., 0xFFFFFFFF)` | Verification |
|---:|---|---|---|---|---|
| `10` | `ota_1` | `0a000000` | `0x90421f9b` | `0x90421f9b` | Matches live Sector 0 (pre-Stage A3) |
| `11` | `ota_0` | `0b000000` | `0x28fe78fe` | `0x28fe78fe` | Matches live Sector 1 (Stage A2–B1) |
| `12` | `ota_1` | `0c000000` | `0xb5294047` | `0xb5294047` | Matches live Sector 0 (Stage A3–B1) |
| **`13`** | **`ota_0`** | **`0d000000`** | **`0x0d952722`** | **`0x0d952722`** | **INDEPENDENTLY VERIFIED** |

**Exact Raw 32-Byte Sector 1 (`0xe000`) Record for Stage B2 (`seq=13`, `ota_0`, `ESP_OTA_IMG_UNDEFINED`):**
- `0d000000 ffffffffffffffffffffffffffffffffffffffff ffffffff 2227950d`
  - `0x00..0x03`: `ota_seq` = `0d000000` (`13` LE)
  - `0x04..0x17`: `seq_label` = `20 × 0xff`
  - `0x18..0x1b`: `ota_state` = `ffffffff` (`ESP_OTA_IMG_UNDEFINED`)
  - `0x1c..0x1f`: `crc` = `2227950d` (`0x0d952722` LE)

**Full `8,192 B` (`0xd000..0xefff`) Byte-for-Byte Hash Proof:**
- **Pre-switch reconstructed SHA-256** (`Sector 0: seq=12 VALID crc=0xb5294047` + `Sector 1: seq=11 UNDEFINED crc=0x28fe78fe`, `0xff`-padded):  
  `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` (**exact match to live `post-stageB1-otadata.bin`**)
- **Predicted post-Stage-B2 SHA-256** (`Sector 0: seq=12 VALID crc=0xb5294047` + `Sector 1: seq=13 UNDEFINED crc=0x0d952722`, `0xff`-padded):  
  **`bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`**  
  (Exact **5-byte diff** strictly inside Sector 1: offsets `0x1000`, `0x101c`, `0x101d`, `0x101e`, `0x101f`.)

**Deployed Bootloader Rollback Behavior (`sdkconfig.defaults:5` + `bootloader_utility.c:392-448`):**
- `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` is compiled into the deployed bootloader (`Dec 26 2026 04:05:28`), **but** automatic crash-triggered rollback activates **only** when `ota_state == ESP_OTA_IMG_NEW (0x0)` -> `ESP_OTA_IMG_PENDING_VERIFY (0x1)` -> `ESP_OTA_IMG_ABORTED (0x4)`.
- `otatool.py switch_ota_partition --slot 0` writes `ota_state = ESP_OTA_IMG_UNDEFINED (0xffffffff)`. Therefore **automatic crash-triggered rollback is NOT active** during Stage B2/B3 (which is also required in Gemini Live mode because `Ota::MarkCurrentVersionValid()` is never called when `external_service_mode_ == true`). All rollback relies on the explicit USB-verified recovery procedure in §5.

### 2.3 Automatic OTA Protection (Replacing Unsafe Power-Pull)
In `9ccda24` XiaoZhi mode, `Ota::CheckVersion()` (`ota.cc:219-244`) calls `UpgradeFirmware()` -> `Ota::Upgrade()` (`ota.cc:273-355`), which targets `ota_1` (`esp_ota_get_next_update_partition(NULL)`) and calls `esp_ota_begin(ota_1, ...)` (`ota.cc:348`) after receiving HTTP 200 and the first 288 bytes from `firmware.url`. **Yanking power is prohibited.** Protection uses three layers:
1. **Layer 1 (Gemini First):** Stage B2 boot and Stage B3 Gemini Live tests execute while NVS is verified in Gemini Live mode (`Ota::CheckVersion()` unreachable).
2. **Layer 2 (Pre-XiaoZhi Host OTA Preflight + Optional Download-Host Block):** Immediately before switching NVS to XiaoZhi, query `https://api.tenclass.net/xiaozhi/ota/` from the host and verify returned `firmware.version <= 1.6.2` and `firmware.force != 1`. If `version > 1.6.2` or `force == 1`, **STOP — do not switch to XiaoZhi mode**. *(Optional router/DNS block of the separate firmware-download host in `firmware.url` prevents `esp_ota_begin()` from ever being reached even if the cloud changes mid-test.)*
3. **Layer 3 (Immutable Off-Device B2 Backup + Mandatory G5 Readback After EVERY XiaoZhi Boot):** Lock an immutable `chmod 444` copy of the verified `3,817,536 B` Frozen B2 image (`10aa7140...6df`) before Stage B2, and run **mandatory G5 readback of `ota_1` (`0x510000`, `0x3a4040`) after every XiaoZhi boot/run**.

---

## 3. Stage B2 Procedure — Slot Switch & Verified PR #9 Boot *(Requires Separate Owner Authorization)*

1. **Lock Immutable Protected Recovery Artifacts (Host, Read-Only):**
   - Copy verified `post-stageB1-ota1-b2.bin` (`3,817,536 B`, SHA-256 `10aa7140...6df`) -> `immutable-b2-ota1.bin` (`chmod 444`) and `post-stageB1-otadata.bin` (`8,192 B`, SHA-256 `41848809...aca`) -> `immutable-preB2-otadata.bin` (`chmod 444`). Assert both exact sizes and SHA-256s.
2. **Pre-Switch Device Checks (`--after no-reset`):**
   - Verify single USB port (`<USB_PORT>`).
   - Dump `pre-stageB2-otadata.bin` (`0xd000`, `0x2000`) and assert SHA-256 == `41848809...aca` (`ota_1`, `seq=12`, `VALID`).
   - Dump `pre-stageB2-nvs.bin` (`0x9000`, `0x4000`, strictly private local file, deleted or kept offline) and assert `qubito_ai/config_v2` has `magic == 0x51414932`, `schema_version == 2`, `active_service == 1 (DirectCloudAI)`, `provider == 1 (GoogleGemini)`. **Stop if mismatch.**
3. **Stage B2 `otadata` Write & Readback Verification:**
   - Execute: `otatool.py --port <USB_PORT> --baud 460800 switch_ota_partition --slot 0`.
   - Read back `post-stageB2-otadata.bin` (`0xd000`, `0x2000`, `--after no-reset`).
   - Assert ALL four conditions:
     - `post-stageB2-otadata.bin` SHA-256 == **`bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`**.
     - Exact **5-byte diff** vs. `pre-stageB2-otadata.bin`: offsets `['0x1000', '0x101c', '0x101d', '0x101e', '0x101f']`.
     - Sector 0 (`0xd000`): `seq=12 (ota_1) VALID crc=0xb5294047 ok=True`; Sector 1 (`0xe000`): `seq=13 (ota_0) UNDEFINED crc=0x0d952722 ok=True`.
     - `max(valid_seq) == 13` selects **`ota_0`**.
   - **Stop immediately on any mismatch** (run §5 recovery if `otadata` is inconsistent).
4. **Stage B2 Verified PR #9 Cold Boot (Logged with `script -q`, Self-Identifying Metadata):**
   - Attach `esp_idf_monitor` (`stageB2-pr9-gemini-boot.log`) to cold-boot `ota_0`.
   - Verify exact PR #9 boot banner:
     - `Loaded app from partition at offset 0x20000`
     - `App version: 1.6.2`, `Compile time: Dec 30 2026 21:14:15`, `ELF file SHA256: 0f5964088...`
     - `GeminiLive: Initialized Gemini Live provider` and **zero** `Ota: Current version` lines (confirming OTA bypass)
     - Live `I (...)` runtime logs active; zero panics/AES/SHA errors; zero resampler-open/fail lines
     - Record `heap_init`, `2.83 s` `After board/audio init` (`free` / `min`), and settled Gemini `idle` `SystemInfo`.
   - **STOP after Stage B2 verification.** Stage B3 requires separate explicit owner authorization.

---

## 4. Stage B3 Acceptance Matrix & Consolidated Exit Rules *(Requires Separate Owner Authorization)*

### 4.1 Baseline Provenance (`After board/audio init`, `~2.83 s`)
| Baseline | Firmware | Provenance |
|---|---|---|
| **`74,439 B`** (`min=40,436 B`) | C1 `362a394` | `C1-PR8-XiaoZhi-three-build-comparison.md` (`7799613`), log `bc5f4ffb...c713` (XiaoZhi mode prior to Gemini NVS write). |
| **`74,327 B`** (`min=40,324 B`) | C1 `362a394` | `C1-PR8-01-Gemini-smoke-test-evidence.md` Rev 2 (`3b8a44e`), **4/4 identical boots** (`c053ac37...`, `cb37c485...`, `307f14d8...`, `77699445...`) under current NVS state. |
| **`75,167 B` / `75,067 B`** | Frozen B2 `bce6eb1` | `75,167 B` (earlier 2/2 boots: `phase1-b2-boot.log`, `207b2305...`); `75,067 B` (current-NVS 3/3 boots: `80889042...`, `b5631c91...`, `e509e9d8...`). |

### 4.2 Exact Measurable Gates (G1–G5)

| Gate | Exact Criterion & Measurement Protocol |
|---|---|
| **G1 — Pre-Init Cold-Boot SRAM (`After board/audio init`, `~2.83 s`)** | Record both Gemini cold boot and XiaoZhi cold boot verbatim against `74,327 B`, `74,439 B`, and B2 `75,067 / 75,167 B`:<br>- **Full PASS:** `> 74,439 B` (demonstrates net recovery above both `362a394` references).<br>- **Predetermined Acceptable Middle Band:** `74,328–74,439 B` -> PR #9 qualifies if G2/G3/G4/G5 pass; **do NOT claim XiaoZhi memory improvement**; no extra test round.<br>- **FAIL (Stop & Investigate):** `<= 74,327 B` (zero recovery or regression). |
| **G2 — Lazy Resampler Lifecycle & Explicit 16 kHz Evidence Boundary** | - **Hardware expectation (XiaoZhi & 24 kHz native Gemini Live):** Live `I (...)` logs confirmed active (`AudioService:` / `GeminiLive:` / `SystemInfo:`) **AND** **`0`** `"Lazily opened external PCM output resampler"` lines **AND** **`0`** `"Failed to lazily open external PCM output resampler"` lines across every Gemini and XiaoZhi run (compiled-in `.rodata` instrumentation already verified at `0x0074f2` and `0x00749b` in `18277533603`).<br>- **G2 Violation (Stop & Investigate):** Any unexpected resampler-open or open-fail line on XiaoZhi or 24 kHz Gemini Live, OR missing live `I (...)` runtime logging.<br>- **Explicit Evidence Boundary (Mandatory Disclosure):** No compiled provider in `9ccda24` transmits 16 kHz external PCM on CoreS3 (Gemini Live plays native `24 kHz`; XiaoZhi uses Opus -> `output_resampler_`). Therefore **Stage B3 has no hardware 16 kHz stimulus**: zero hardware open lines prove *non-allocation on XiaoZhi and 24 kHz Gemini Live* only, while **16 kHz lazy open, single-open reuse, fail-closed open recovery, and `CancelExternalPlayback()` reset are validated by host unit tests `PR9-01`–`PR9-06` + ASan/UBSan + 5/5 TSan + source review only — NOT by CoreS3 hardware**. |
| **G3 — Gemini Live Regression *(Run First, Zero OTA Risk)*** | - `3` consecutive route leases (`lease=1, 2, 3`) with **`0 B` net PSRAM reallocation** on `lease=2` and `lease=3`; `0` alignment/OOM errors.<br>- `>= 3` completed voice turns + **`barge >= 1`** (`cnd > 0`).<br>- Audio pipeline counters: `ovf=0`, `drop=0`, `stall=0`, `loss=0`, `sinkf=0`, `badfmt=0`.<br>- Clean teardown + post-session settled idle **`free sram >= 30,000 B`**.<br>- **Internal SRAM minimum: `minimal sram >= 9,500 B`** across all sessions *(strictly `>= 1,692 B` above `b055f40`'s `7,808 B`; compare verbatim against `362a394`'s `10,108–11,320 B`)*.<br>- `0` panics, `0` unexpected reboots, `0` `esp-aes`/`esp-sha` errors.<br>- Any violation -> **Stop & Investigate**. |
| **G4 — XiaoZhi Regression *(After Host OTA Preflight)*** | - Pre-XiaoZhi host check confirms `api.tenclass.net/xiaozhi/ota/` returns `version <= 1.6.2` and `force != 1` (else STOP without switching to XiaoZhi).<br>- Follow the 60 s settle protocol on every attempt (SNTP synced + `idle` + `>= 60 s` + `>= 2` steady `SystemInfo` lines).<br>- **Owner-approved fixed voice target:** **`2` successful settled runs** of **`>= 2` completed voice turns each**, within **`<= 3` total attempts**, with **`<= 1` memory-blocked attempt** (`EspUdp: Failed to create receive task`, `native=12`).<br>- *(Cloud `Ota::CheckVersion()` stalls `> 60 s` are classified as upstream Issue 1 — neither a voice pass nor a voice failure — and stop immediately.)*<br>- **Memory/stability on successful runs:** `minimal sram >= 1,000 B`; post-session idle `free sram` recovers within `<= 512 B` of pre-session settled idle; record `EspUdp errno=12` count and rate per active listening minute; `0` panics, `0` unexpected reboots, `0` `esp-aes`/`esp-sha` errors. |
| **G5 — Protected B2 Integrity *(Mandatory After EACH XiaoZhi Boot)*** | - After **every** XiaoZhi boot/run, read back `ota_1` (`0x510000`, `0x3a4040` = `3,817,536 B`, `--after no-reset`) and assert exact SHA-256 == **`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`**.<br>- **Any mismatch -> Recovery Required:** stop campaign immediately, execute §5 recovery from `immutable-b2-ota1.bin`, verify `ota_1` + `otadata` + booted B2 banner, and **void all subsequent results until recovery is verified**. |

Every Stage B2 and Stage B3 log must be self-identifying (recording firmware SHA-256 `dfdc17ba...c865`, booted partition `ota_0` / `0x20000`, active provider setting, UTC timestamps, and log SHA-256).

### 4.3 Consolidated Final Campaign Exit Matrix

| Campaign Outcome | Exact Trigger Conditions | Mandatory Disposition |
|---|---|---|
| **1. Qualify PR #9** | `G1 > 74,439 B`; `G2` lifecycle clean (with explicit 16 kHz host-only disclosure); `G3` PASS; `G4` PASS; `G5` PASS (after every XiaoZhi boot). | Close C1 with Gemini Live and XiaoZhi qualification. Publish single C1 closure report. |
| **2. Qualify PR #9, limited XiaoZhi claim** | `G1` in **`74,328–74,439 B`**; `G2`, `G3`, `G4`, `G5` PASS. | Close C1; record **no demonstrated XiaoZhi memory improvement**; no extra test round. |
| **3. Gemini-only closure** | `G1 >= 74,328 B`; `G2`, `G3`, `G5` PASS; `G4` memory-blocked (`> 1` `native=12` or `< 2/3` runs) or network-INCOMPLETE (upstream Issue 1). | Close Gemini Live provider objective; record XiaoZhi as unresolved/limited with Frozen B2 (`ota_1`) as XiaoZhi fallback. **No automatic PR #10 or PR #11.** |
| **4. Stop and investigate** | `G1 <= 74,327 B`, OR `G2` lifecycle violation, OR `G3` FAIL (including `minimal sram < 9,500 B` or any panic/AES/SHA error). | **Do NOT qualify PR #9.** Preserve all evidence and evaluate USB-verified rollback to Frozen B2 (§5). |
| **5. Recovery required** | `G5` Frozen B2 `ota_1` hash mismatch (`!= 10aa7140...6df`). | **Stop all testing immediately.** Restore & verify Frozen B2 (§5) and invalidate subsequent results until recovery is verified. |

---

## 5. Exact Verified Frozen B2 Recovery Procedure (`ota_1` + `otadata`)

If rollback or recovery is required at any point:
1. Verify local protected copies:
   - `immutable-preB2-otadata.bin`: `8,192 B`, SHA-256 `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca`.
   - `immutable-b2-ota1.bin`: `3,817,536 B` (`0x3a4040`), SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`.
2. Read back live `ota_1` (`0x510000`, `0x3a4040`, `--after no-reset`):
   - If SHA-256 != `10aa7140...6df`, restore `ota_1`: `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0x510000 immutable-b2-ota1.bin`, then read back `0x510000` (`0x3a4040`) and assert exact SHA-256 == `10aa7140...6df`.
3. Restore exact pre-switch `otadata`:
   - `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0xd000 immutable-preB2-otadata.bin`.
   - Read back `0xd000` (`0x2000`, `--after no-reset`) and assert exact SHA-256 == `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca`, Sector 0 `seq=12 (ota_1) VALID crc=0xb5294047`, Sector 1 `seq=11 (ota_0) UNDEFINED crc=0x28fe78fe`, `max(seq) == 12` -> `ota_1`.
4. **Mandatory Verified Boot Confirmation:**
   - Cold-boot via `esp_idf_monitor` under `script -q` and confirm `Loaded app from partition at offset 0x510000`, `Compile time: Dec 25 2026 20:56:19`, `ELF file SHA256: 757eec46e...`, Wi-Fi connected, zero panics.
   - **Rollback is not declared complete until this booted B2 confirmation passes** (noting B2's documented XiaoZhi voice limitation).
