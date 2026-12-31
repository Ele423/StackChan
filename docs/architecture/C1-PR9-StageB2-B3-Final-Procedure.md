# C1 PR #9 — Consolidated Final Stage B2 / Stage B3 Procedure & Exit Rules (Revision 3)

**Date:** 2026-12-31 *(Revision 3; incorporates the five Revision 2 review fixes from `21b083c` and `a524691`)*  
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
- [`reviews/review_C1_PR9_StageB2-B3_ChatGPT_2026-12-30_Final-Consistency.md`](reviews/review_C1_PR9_StageB2-B3_ChatGPT_2026-12-30_Final-Consistency.md) (`56bb050`) & [`reviews/review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-1.md`](reviews/review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-1.md) (`e430855`)
- [`reviews/review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-2.md`](reviews/review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-2.md) (`a524691`) & [`reviews/review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-2.md`](reviews/review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-2.md) (`21b083c`)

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
- The host-built Stage B2 `otadata` image updates only `ota_seq` (`13`) and `crc` (`0x0d952722`) in Sector 1 and leaves Sector 1's `ota_state` unchanged at `ESP_OTA_IMG_UNDEFINED (0xffffffff)` (identical to what `otatool.py` computes). Therefore **automatic crash-triggered rollback is NOT active** during Stage B2/B3 (which is also required in Gemini Live mode because `Ota::MarkCurrentVersionValid()` is never called when `external_service_mode_ == true`). All rollback relies on the explicit USB-verified recovery procedure in §5.

### 2.3 Automatic OTA Protection (Replacing Unsafe Power-Pull)
In `9ccda24` XiaoZhi mode, `Ota::CheckVersion()` (`ota.cc:219-244`) calls `UpgradeFirmware()` -> `Ota::Upgrade()` (`ota.cc:273-355`), which targets `ota_1` (`esp_ota_get_next_update_partition(NULL)`) and calls `esp_ota_begin(ota_1, ...)` (`ota.cc:348`) after opening `firmware.url`, receiving HTTP 200, and reading the first 288 bytes. Separately, `McpServer::AddUserOnlyTools()` registers `self.upgrade_firmware` (`mcp_server.cc:145`), which calls `Application::UpgradeFirmware(url)` with a caller-supplied URL (`DoToolCall()` does not enforce `user_only()`). **Yanking power is strictly prohibited.** Protection uses three layers:
1. **Layer 1 (Gemini First — Stage B2 & Stage B3 G3):** Stage B2 boot and Stage B3 Gemini Live tests execute while NVS is verified in Gemini Live mode (`external_service_mode_ == true`, so `Ota::CheckVersion()` is unreachable).
2. **Layer 2 (Mandatory Firmware-Download-Host Block Before Any XiaoZhi Boot):**
   - A host-side query to `https://api.tenclass.net/xiaozhi/ota/` is **not sufficient on its own**: it is a point-in-time observation subject to a time-of-check/time-of-use (TOCTOU) race (and does not send the device's own headers).
   - **Mandatory precondition before any XiaoZhi-mode device boot (Stage B3 G4):** Inspect the actual firmware download URL/host (`firmware.url`) from the OTA API response and enforce a **router/DNS/firewall block on that separate firmware-download host** while keeping the OTA API endpoint (`api.tenclass.net`) reachable as needed. *(This does not block Stage B2 or Stage B3 G3 Gemini Live, where NVS is verified in Gemini mode, but blocks all XiaoZhi-mode boots until implemented and proven.)*
   - **Missing / same-host stop rule:** If the OTA API response contains **no `firmware.url`**, or if `firmware.url` shares the **same host as `api.tenclass.net`** (making a host-level block that keeps the API reachable impossible), **STOP and decide before any XiaoZhi boot** — do not improvise a block.
   - **Both proof parts required (without involving the CoreS3 in an update attempt):**
     1. **Router/firewall configuration and host-side network evidence:** verify that the router/firewall rule applies to the CoreS3's actual network path and blocks the inspected firmware-download host while preserving access to `api.tenclass.net` as intended (plus confirming `version <= 1.6.2` and `force != 1` as an additional preflight guard); **AND**
     2. **Independent source-code / control-flow analysis:** inspect the deployed `Ota::Upgrade()` (`ota.cc:273-355`) control flow and establish that failure to resolve/connect/open the firmware GET request (`http->Open("GET", url)`) exits before `esp_ota_begin()` (`ota.cc:348`) and before any OTA partition erase/write.
   - **MCP upgrade path exclusion:** Because `self.upgrade_firmware` (`mcp_server.cc:145`) is a second path to `esp_ota_begin()`, **no XiaoZhi console device tools or other MCP tool calls may be issued during G4** (G5 readback and off-device B2 copies remain the backstop).
   - **Strict prohibition:** **NEVER prove this block by allowing the CoreS3 to boot into an update attempt.** PR #9 running from `ota_0` would target inactive `ota_1`, which holds the protected Frozen B2 image.
3. **Layer 3 (Protected Off-Device Recovery Copies + Mandatory G5 Readback After EVERY XiaoZhi Boot):** Before the campaign, preserve **separate, independently hash-verified off-device recovery copies** (outside both the device and the active working directory) of Frozen B2 (`3,817,536 B`, SHA-256 `10aa7140...6df`) and pre-switch `otadata` (`8,192 B`, SHA-256 `41848809...aca`). `chmod 444` is an additional read-only guard only and is **not an immutability guarantee**. Keep **mandatory G5 readback of `ota_1` (`0x510000`, `0x3a4040`) after every XiaoZhi boot/run and at campaign end** as an additional device-side integrity check — **not** as a substitute for Layer 2 preventing OTA writes.

---

## 3. Stage B2 Procedure — Slot Switch & Verified PR #9 Boot *(Requires Separate Owner Authorization)*

1. **Preserve & Hash-Verify Separate Off-Device Recovery Artifacts (Host, Read-Only):**
   - Preserve protected copies of verified `post-stageB1-ota1-b2.bin` (`3,817,536 B`, SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`) and `post-stageB1-otadata.bin` (`8,192 B`, SHA-256 `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca`) in **at least two locations**: a local protected copy (`chmod 444`) **and** a separate off-device recovery copy stored independently of both the CoreS3 device and the active working directory.
   - Verify exact sizes and expected SHA-256 hashes of every copy before starting the campaign (and immediately before any recovery use). Note explicitly that `chmod 444` is a read-only precaution only and **not** an immutability guarantee.
2. **Pre-Switch Device Checks (`--after no-reset`):**
   - Verify single USB port (`<USB_PORT>`).
   - Dump `pre-stageB2-otadata.bin` (`0xd000`, `0x2000`, `--after no-reset`) and assert SHA-256 == `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca` (`ota_1`, `seq=12`, `VALID`).
   - Dump `pre-stageB2-nvs.bin` (`0x9000`, `0x4000`, `--after no-reset`; strictly private local file, kept offline) and assert `qubito_ai/config_v2` has `magic == 0x51414932`, `schema_version == 2`, `active_service == 1 (DirectCloudAI)`, `provider == 1 (GoogleGemini)`. **Stop if mismatch.**
3. **Stage B2 `otadata` Write & Readback Verification (Host-Built Image + `esptool --after no-reset` — Must NOT Boot Device):**
   - **Why `otatool.py` is skipped:** In ESP-IDF `v6.1.1`, `otatool.py --esptool-args after=no-reset` does not pass `--after no-reset` to `esptool` (either argparse rejects `switch_ota_partition` or `OtatoolTarget.__init__` silently passes `esptool_args` into `recovery_bootloader_offset`), which would hard-reset the chip and boot PR #9 from `ota_0` unlogged before `esp_idf_monitor` attaches. Use the exact same `esptool --after no-reset write-flash 0xd000` path as §5 instead:
   - **Build on the host:** Copy the hash-verified `pre-stageB2-otadata.bin` (`41848809...aca`) to `post-stageB2-otadata.bin` and patch strictly:
     - `0x1000..0x1003` -> `0d 00 00 00` (`ota_seq = 13`, little-endian)
     - `0x101c..0x101f` -> `22 27 95 0d` (CRC `0x0d952722`, little-endian)
   - **Pre-write verification (stop on any mismatch):** Assert `post-stageB2-otadata.bin` is exactly `8,192 B`, SHA-256 == **`bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`**, and differs from `pre-stageB2-otadata.bin` at exactly 5 bytes (`['0x1000', '0x101c', '0x101d', '0x101e', '0x101f']`).
   - **Write without reset:**
     `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0xd000 post-stageB2-otadata.bin`
     Confirm command output ends with `Staying in bootloader.` and **no** hard reset; this write must **not** reset or boot the device.
   - **Read back** `post-stageB2-otadata-readback.bin` (`0xd000`, `0x2000`, `--after no-reset`) and assert ALL four conditions:
     - `post-stageB2-otadata-readback.bin` SHA-256 == **`bb76a1f85c805ba6fae26056b85f76fd0e95eb40f92c4cfa84d574b89692d148`**.
     - Exact **5-byte diff** vs. `pre-stageB2-otadata.bin`: offsets `['0x1000', '0x101c', '0x101d', '0x101e', '0x101f']`.
     - Sector 0 (`0xd000`): `seq=12 (ota_1) VALID crc=0xb5294047 ok=True`; Sector 1 (`0xe000`): `seq=13 (ota_0) UNDEFINED crc=0x0d952722 ok=True`.
     - `max(valid_seq) == 13` selects **`ota_0`**.
   - **Stop immediately on any mismatch** (run §5 recovery if `otadata` is inconsistent).
4. **Stage B2 Verified PR #9 Cold Boot (Separate, Deliberate Operation Logged with `script -q`):**
   - Only after Step 3's `otadata` readback passes, attach `esp_idf_monitor` (`stageB2-pr9-gemini-boot.log`) as a **separate, deliberate operation** to perform and log PR #9's **first** cold boot from `ota_0`.
   - Verify exact PR #9 boot banner:
     - `Loaded app from partition at offset 0x20000`
     - `App version: 1.6.2`, `Compile time: Dec 30 2026 21:14:15`, `ELF file SHA256: 0f5964088...`
     - Positive OTA-bypass confirmation: `External AI service selected; skipping XiaoZhi activation`, `GeminiLive: Initialized Gemini Live provider`, and **zero** `Ota: Current version` lines
     - Live `I (...)` runtime logs active; zero panics/AES/SHA errors; zero resampler-open/fail lines
     - Record `heap_init`, `2.83 s` `After board/audio init` (`free` / `min`), and settled Gemini `idle` `SystemInfo`.
   - **STOP after Stage B2 verification.** Stage B2 still requires separate explicit owner authorization before execution, and **no Stage B3 work begins automatically** (Stage B3 requires its own separate explicit owner authorization).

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
| **G1 — Pre-Init Cold-Boot SRAM (`After board/audio init`, `~2.83 s`)** | **Evaluate each required operating mode independently** — do **not** average Gemini and XiaoZhi measurements and do **not** use one mode's reading to compensate for or mask the other. Record both cold boots verbatim against `74,327 B`, `74,439 B`, and B2 `75,067 / 75,167 B`:<br>- **Gemini Live cold boot** *(evaluated independently against current-NVS `362a394` Gemini baseline `74,327 B`)*: **PASS** `> 74,327 B`; **FAIL (Stop & Investigate)** `<= 74,327 B`.<br>- **XiaoZhi cold boot** *(evaluated independently against `362a394` XiaoZhi `74,439 B` and current-NVS `74,327 B`)*:<br>&nbsp;&nbsp;- **Full PASS:** `> 74,439 B` (demonstrates net recovery above both `362a394` references).<br>&nbsp;&nbsp;- **Predetermined Acceptable Review / Middle Band:** `74,328–74,439 B` -> PR #9 qualifies (Outcome 2) if Gemini G1, G2, G3, G4, and G5 pass; **do NOT claim XiaoZhi memory improvement**; no extra test round.<br>&nbsp;&nbsp;- **FAIL (Stop & Investigate):** `<= 74,327 B` (zero recovery or regression).<br>- **Cross-mode rule:** A reading `<= 74,327 B` in **either** required mode is a G1 FAIL (-> **Outcome 4: Stop and investigate**). |
| **G2 — Lazy Resampler Lifecycle & Explicit 16 kHz Evidence Boundary** | - **Hardware expectation (XiaoZhi & 24 kHz native Gemini Live):** Live `I (...)` logs confirmed active (`AudioService:` / `GeminiLive:` / `SystemInfo:`) **AND** **`0`** `"Lazily opened external PCM output resampler"` lines **AND** **`0`** `"Failed to lazily open external PCM output resampler"` lines across every Gemini and XiaoZhi run (compiled-in `.rodata` instrumentation already verified at `0x0074f2` and `0x00749b` in `18277533603`).<br>- **G2 Violation (Stop & Investigate):** Any unexpected resampler-open or open-fail line on XiaoZhi or 24 kHz Gemini Live, OR missing live `I (...)` runtime logging.<br>- **Explicit Evidence Boundary (Mandatory Disclosure):** No compiled provider in `9ccda24` transmits 16 kHz external PCM on CoreS3 (Gemini Live plays native `24 kHz`; XiaoZhi uses Opus -> `output_resampler_`). Therefore **Stage B3 has no hardware 16 kHz stimulus**: zero hardware open lines prove *non-allocation on XiaoZhi and 24 kHz Gemini Live* only, while **16 kHz lazy open, single-open reuse, fail-closed open recovery, and `CancelExternalPlayback()` reset are validated by host unit tests `PR9-01`–`PR9-06` + ASan/UBSan + 5/5 TSan + source review only — NOT by CoreS3 hardware**. |
| **G3 — Gemini Live Regression *(Run First, Zero OTA Risk)*** | - `3` consecutive route leases (`lease=1, 2, 3`) with **`0 B` net PSRAM reallocation** on `lease=2` and `lease=3`; `0` alignment/OOM errors.<br>- **`>= 6` completed voice turns** + **`>= 1` successful barge-in** (`barge >= 1`, `cnd > 0`). *(Three turns are insufficient.)*<br>- Audio pipeline counters: `ovf=0`, `drop=0`, `stall=0`, `loss=0`, `sinkf=0`, `badfmt=0`.<br>- Clean teardown + post-session settled idle **`free sram >= 30,000 B`**.<br>- **Internal SRAM minimum: `minimal sram >= 9,500 B`** across all sessions *(strictly `>= 1,692 B` above `b055f40`'s `7,808 B`; compare verbatim against `362a394`'s `10,108–11,320 B`)*.<br>- `0` panics, `0` unexpected reboots, `0` `esp-aes`/`esp-sha` errors.<br>- Any violation -> **Stop & Investigate** (Outcome 4). |
| **G4 — XiaoZhi Regression *(After Mandatory Layer 2 Download-Host Block)*** | - **Mandatory pre-XiaoZhi OTA protection (§2.3 Layer 2):** Firmware-download-host block is active and proven by **both** (1) router/firewall configuration + host-side network evidence covering the CoreS3's actual network path while keeping `api.tenclass.net` reachable, **and** (2) independent `Ota::Upgrade()` source/control-flow proof exiting before `esp_ota_begin()` (**never** by booting the CoreS3 into an update attempt). Stop and decide before any XiaoZhi boot if the OTA API response has no `firmware.url` or `firmware.url` is on the same host as `api.tenclass.net`. Host preflight also confirms `version <= 1.6.2` and `force != 1` (else STOP without switching to XiaoZhi). **No XiaoZhi console device tools or other MCP tool calls** may be issued during G4 (`self.upgrade_firmware` exclusion).<br>- Follow the 60 s settle protocol on every settled attempt (SNTP synced + `idle` + `>= 60 s` + `>= 2` steady `SystemInfo` lines).<br>- **Bounded network-blocked boots (separate from voice attempts):** A network-blocked boot (including upstream cloud `Ota::CheckVersion()` / TLS stalls `> 60 s`) is **not** a voice attempt and is neither a voice pass nor a voice failure. Permit a **maximum of `3` network-blocked boots per XiaoZhi G4 run** (not counted toward the `<= 3` voice-attempt budget). After `3` network-blocked boots in the same G4 run without completing the required settled voice testing, classify G4 as **`network-INCOMPLETE`** and **STOP** (do not permit unbounded retries).<br>- **Owner-approved fixed voice target (separate voice-attempt budget):** **`2` successful settled runs**, each containing **`>= 2` completed voice turns**, within **`<= 3` voice attempts**, with **`<= 1` memory-blocked voice attempt** (`EspUdp: Failed to create receive task`, `native=12` — counts as a voice attempt). Record `EspUdp errno=12` count and rate per active listening minute.<br>- **Explicit stability/memory failure disposition (UNAMBIGUOUS STOP AND INVESTIGATE — Outcome 4):** Any of the following immediately halts the campaign under **Outcome 4 (Stop and investigate)** — they must **NOT** be reclassified as ordinary network-blocked boots or memory-blocked voice attempts and must **NOT** be hidden inside the retry budget:<br>&nbsp;&nbsp;1. XiaoZhi panic or unexpected reboot;<br>&nbsp;&nbsp;2. AES or SHA error (`esp-aes` / `esp-sha`);<br>&nbsp;&nbsp;3. Internal SRAM minimum below `1,000 B` (`minimal sram < 1,000 B`) during **any XiaoZhi test attempt, regardless of whether the attempt completes successfully**;<br>&nbsp;&nbsp;4. Post-session idle `free sram` fails to recover to within `512 B` (`> 512 B` drop) of the settled pre-session idle baseline. |
| **G5 — Protected B2 Integrity *(Mandatory After EACH XiaoZhi Boot & At Campaign End)*** | - After **every** XiaoZhi boot/run **and at campaign end**, read back `ota_1` (`0x510000`, `0x3a4040` = `3,817,536 B`, `--after no-reset`) and assert exact SHA-256 == **`10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`**.<br>- G5 is an additional device-side integrity check and **not** a substitute for §2.3 Layer 2 preventing OTA writes.<br>- **Any mismatch -> Recovery Required (Outcome 5):** stop campaign immediately, execute §5 recovery from the verified off-device B2 copy (`protected-b2-ota1.bin`), verify `ota_1` + `otadata` + booted B2 banner, and **void all subsequent results until recovery is verified**. |

Every Stage B2 and Stage B3 log must be self-identifying (recording firmware SHA-256 `dfdc17ba...c865`, booted partition `ota_0` / `0x20000`, active provider setting, UTC timestamps, and log SHA-256).

### 4.3 Consolidated Final Campaign Exit Matrix

| Campaign Outcome | Exact Trigger Conditions | Mandatory Disposition |
|---|---|---|
| **1. Qualify PR #9** | Independent `G1`: Gemini `> 74,327 B` **AND** XiaoZhi `> 74,439 B`; `G2` lifecycle clean (with explicit 16 kHz host-only disclosure); `G3` PASS (`>= 6` turns + `barge >= 1`, all resource/pipeline checks); `G4` PASS (zero stability failures); `G5` PASS (after every XiaoZhi boot and at campaign end). | Close C1 with Gemini Live and XiaoZhi qualification. Publish single C1 closure report. |
| **2. Qualify PR #9, limited XiaoZhi claim** | Independent `G1`: Gemini `> 74,327 B` **AND** XiaoZhi in **`74,328–74,439 B`**; `G2`, `G3` (`>= 6` turns + `barge >= 1`), `G4` (zero stability failures), `G5` PASS. | Close C1; record **no demonstrated XiaoZhi memory improvement**; no extra test round. |
| **3. Gemini-only closure** | Independent `G1`: Gemini `> 74,327 B` (and XiaoZhi `>= 74,328 B` if a XiaoZhi cold boot was recorded); `G2`, `G3` (`>= 6` turns + `barge >= 1`), `G5` PASS; `G4` memory-blocked (`> 1` `native=12` or `< 2/3` settled voice attempts) **OR** `network-INCOMPLETE` (reached the `3`-boot network-blocked cap, upstream Issue 1), with **zero** G4 stability failures. | Close Gemini Live provider objective; record XiaoZhi as unresolved/limited with Frozen B2 (`ota_1`) as XiaoZhi fallback. **No automatic PR #10 or PR #11.** |
| **4. Stop and investigate** | `G1 <= 74,327 B` in **either** required mode, OR `G2` lifecycle violation, OR `G3` FAIL (including `< 6` turns, `barge == 0`, `minimal sram < 9,500 B`, or any panic/AES/SHA error), **OR ANY G4 stability/memory failure** (XiaoZhi panic or unexpected reboot; AES/SHA error; `minimal sram < 1,000 B` during any XiaoZhi test attempt regardless of completion; or post-session idle failing to recover within `512 B` of settled pre-session idle — never reclassified as network-blocked or memory-blocked and never hidden inside the retry budget). | **Do NOT qualify PR #9.** Preserve all evidence and evaluate USB-verified rollback to Frozen B2 (§5). |
| **5. Recovery required** | `G5` Frozen B2 `ota_1` hash mismatch (`!= 10aa7140...6df`). | **Stop all testing immediately.** Restore & verify Frozen B2 (§5) and invalidate subsequent results until recovery is verified. |

---

## 5. Exact Verified Frozen B2 Recovery Procedure (`ota_1` + `otadata`)

If rollback or recovery is required at any point:
1. Verify protected off-device recovery copies immediately before use (preferring the separate off-device copy outside the active working directory if any local doubt exists; `chmod 444` is not an immutability guarantee):
   - `protected-preB2-otadata.bin`: `8,192 B`, SHA-256 `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca`.
   - `protected-b2-ota1.bin`: `3,817,536 B` (`0x3a4040`), SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`.
2. Read back live `ota_1` (`0x510000`, `0x3a4040`, `--after no-reset`):
   - If SHA-256 != `10aa7140...6df`, restore `ota_1`: `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0x510000 protected-b2-ota1.bin`, then read back `0x510000` (`0x3a4040`) and assert exact SHA-256 == `10aa7140...6df`.
3. Restore exact pre-switch `otadata`:
   - `esptool --chip esp32s3 --port <USB_PORT> -b 460800 --after no-reset write-flash 0xd000 protected-preB2-otadata.bin`.
   - Read back `0xd000` (`0x2000`, `--after no-reset`) and assert exact SHA-256 == `41848809a8c429f737589042a3019349a76f51d115fdeef0ceedc618d72e7aca`, Sector 0 `seq=12 (ota_1) VALID crc=0xb5294047`, Sector 1 `seq=11 (ota_0) UNDEFINED crc=0x28fe78fe`, `max(seq) == 12` -> `ota_1`.
4. **Mandatory Verified Boot Confirmation:**
   - Cold-boot via `esp_idf_monitor` under `script -q` and confirm `Loaded app from partition at offset 0x510000`, `Compile time: Dec 25 2026 20:56:19`, `ELF file SHA256: 757eec46e...`, Wi-Fi connected, zero panics.
   - **Rollback is not declared complete until this booted B2 confirmation passes** (noting B2's documented XiaoZhi voice limitation).
