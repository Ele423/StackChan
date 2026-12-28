# Qubito C1 PR #6 Review Handoff — PSRAM Task Stacks, WithCaps Lifecycle & Diagnostics

- **Date:** 2026-12-28
- **Author:** Gemini (Antigravity)
- **Reviewers:** ChatGPT & Claude
- **Pull Request:** [#6 — `fix(c1): move gemini_live and gemini_downlink stacks to PSRAM with WithCaps lifecycle and diagnostics`](https://github.com/Ele423/StackChan/pull/6)
- **Branch / Base:** `qubito-c1-pr6-psram-task-stacks` → `qubito-c1-provider-framework`
- **Authorization Status:** **Open for independent review only.** Source changes are paused. Merging PR #6, modifying `otadata` boot selection, and flashing Qubito remain **not authorized** pending independent review. Frozen B2 remains preserved untouched in `ota_1` (`0x510000`).

---

## 1. Context: Post-PR #5 Deployment & First CoreS3 E4 Hardware Findings

1. **PR #5 merged & post-merge CI verified:**
   - Squash-merged reviewed PR #5 (`c607637a`) into `qubito-c1-provider-framework` at **`8aa723360b4fc7509e91e80d1801a77060007c7d`** (CI run [#52369685884](https://github.com/Ele423/StackChan/actions/runs/52369685884), artifact `18082895262`, `stack-chan.bin` `3,883,632` B, SHA-256 `63d2cb7a9cbaa839ef252f92c3e7fc81118f86cc822fa9e79ced07e3f2ac060a`, ELF `b34855854...`).
2. **Step 2 Ops & Recovery Checkpoint completed before first write:**
   - Permanently archived expiring B2 artifact ZIP (`17872566227`, SHA-256 `1615629e...`) and extracted B2 `stack-chan.bin` (`3,817,536` B, SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`).
   - Verified existing pre-B2 full-flash backup checksum (`02808c60...`; physical full-flash restore remains unverified by design).
   - Read-only USB inspection verified the live CoreS3 partition table (`otadata` `0xd000` 8 KiB, `ota_0` `0x20000` `0x4f0000`, `ota_1` `0x510000` `0x4f0000`) and byte-exact `ota_1` readback match to frozen B2 (`10aa7140...`).
   - Executed owner-approved phased single-slot deployment: Phase 1 proved manual USB rollback by switching `otadata` to `ota_1` (`seq=2`) via ESP-IDF v6.1.1 `otatool.py` v2.0 and booting frozen B2 (`0x510000`); Phase 2 wrote C1 `8aa7233` strictly to inactive `ota_0` (`0x20000..0x3d4fff`) and read-back verified both `ota_0` (`63d2cb7a...`) and untouched `ota_1` (`10aa7140...`); Phase 3 switched `otadata` to `ota_0` (`seq=3`) and verified live C1 boot (`0x20000`, `Dec 28 2026 19:37:05`, ELF `b34855854...`).
3. **Stage 1 — Existing XiaoZhi & Original StackChan Regression (`8aa7233`): PASS**
   - Face/avatar rendering, idle personality & servo motion, Wi-Fi connectivity, Setup UI (masked Device Auth Token, `https://issuer-host` placeholder, `Managed by issuer (gemini-live-1)` hint, RFC 1918 LAN HTTP warning on save), and existing XiaoZhi voice conversation all behaved as expected.
4. **Stage 2 — Partial Gemini Live E4 Hardware Findings (`8aa7233`, 4 consecutive sessions):**
   - **Verified supporting subsystems & fail-closed recovery ONLY:**
     - Private-LAN-bound token issuer returned `HTTP 200` on `/healthz`, `HTTP 401` on missing/wrong bearer with zero credentials in logs, and `HTTP 200 outcome=issued` (`models/gemini-live-1`, `v1beta`, `in=16000Hz`, `out=24000Hz`) for 4/4 CoreS3 requests.
     - Touch activation (`idle -> connecting`), Wi-Fi power-save switch (`PERFORMANCE` → `LOW_POWER`), and SNTP clock sync worked cleanly.
     - CoreS3 full-duplex `AfeAudioEngine` (`AEC(FD_LOW_COST, NLP_VERY_AGGRESSIVE) + VAD(WebRTC)`) initialized cleanly and `AudioService` acquired & released exclusive leases (`lease=1..4`, `cap=16000Hz/60ms/aec=1`, `out_native=24000Hz`).
     - Observed **`7,965,236` bytes (~7.60 MiB) free PSRAM** post-AFE.
     - All 4 sessions failed closed cleanly at `E GeminiLive: Failed to create gemini_downlink task` (`Alert [warning] Gemini Live: Low memory starting audio`), releasing route & PSRAM pool and returning to `idle` (`free sram` restored to `~27–28.8 KiB`) with zero crash, hang, or leak.
   - **Immediate root cause:**
     - `AfeAudioEngine: After AFE create: free=10843 min=4748 largest=7680`
     - With `gemini_live` (`12,288 B` internal-SRAM stack; HWM `8,724–9,204 B` free) already in internal SRAM, the largest contiguous internal block post-AFE was **`7,680 B`** — smaller than `gemini_downlink`'s `8,192 B` internal-SRAM stack request.
   - **What is NOT established:** The four sessions do **not** establish a successful Gemini Live session. Direct Gemini TLS/WSS (`post_tls`), `setupComplete`, `LISTENING`, uplink streaming, 24 kHz playback, `stack_dl` HWM, touch-stop during playback, server `interrupted` barge-in, forced mid-session route/network loss, and slow token-mint stop all remain **unverified on CoreS3 hardware**. `Release readiness` remains **Not Ready**.

---

## 2. PR #6 Provenance & Build Verification

- **Head Commit SHA:** `60fba4ae344063958760666e41df223be269f4b6`
- **GitHub Actions CI Run:** [https://github.com/Ele423/StackChan/actions/runs/52394655486](https://github.com/Ele423/StackChan/actions/runs/52394655486)
  - `Host unit tests (CMake / CTest)`: **7/7 PASS** (`14s`)
  - `Apply pinned patches and build CoreS3 firmware` (ESP-IDF `v6.1.1`): **PASS** (`9m30s`, all 4 pinned XiaoZhi patches applied cleanly)
- **Artifact:** `qubito-c1-cores3-firmware`
  - **Artifact ID:** `18091848559`
  - **ZIP Size:** `2,339,484` bytes
  - **ZIP Digest:** `sha256:73b9e26b15c521b5b1588f50eca30e6f4b24dab08f195594da652385ab88d39f`
  - **Expires:** `2027-01-11T22:10:13Z`
- **Firmware Binary (`stack-chan.bin`):**
  - **Binary Size:** `3,886,400` bytes (`0x3b4d40`), `0x13b2c0` bytes (**25%**) free in `0x4f0000` app partition
  - **Binary SHA-256:** `b4cd1d0281dd2680f7ff8dc05a2734da2b57b71d0b3e04152be7005ec1968a61`
  - **Image Info:** Checksum `0xa9 (valid)`, Validation hash `48c8136be4fb42d2330f27b02fa8d4cd98cbb2804a9e3577f4e21dc03d150657 (valid)`, Compile time `Dec 28 2026 22:04:06`, ELF SHA-256 `d5587149315756c54d6608044c14d66fcd36bc59a9b55d28c01497cbbb2b2725`
- **Separately Executed Local Verification (Ubuntu 24.04 dev container, commit `60fba4a`):**
  - Standard CTest: **7/7 PASS**
  - ASan + UBSan CTest: **7/7 PASS** (0 leaks, 0 UB)
  - TSan 5× stress (`gemini_downlink_pipeline_test`, including 200× notify-under-lock gate destroy + 40× mixed start/fail/cancel/normal cycles): **5/5 PASS**, 0 data races
  - `services/token-issuer` Python unit tests: **12/12 PASS**

---

## 3. Surgical Scope (7 Files Changed)

Only `gemini_live` (`12 KiB`) and `gemini_downlink` (`8 KiB`) task stacks were moved to PSRAM. Display, motion, personality, Setup UI, HAL, and XiaoZhi patches are **completely untouched**:

- `firmware/sdkconfig.defaults` (+2 lines)
- `firmware/main/ai_service/providers/gemini_downlink_pipeline.h` (+39 lines)
- `firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp` (+63 lines)
- `firmware/main/ai_service/providers/gemini_live_provider.h` (+11/-6 lines)
- `firmware/main/ai_service/providers/gemini_live_provider.cpp` (+197/-56 lines)
- `firmware/tests/gemini_downlink_pipeline_test.cpp` (+321 lines)
- `docs/architecture/providers/gemini-live-work-package.md` (+44/-2 lines)

---

## 4. Effective Generated `sdkconfig` Confirmation

- **Workflow artifact caveat:** `.github/workflows/qubito-c1-audio-service-build.yml` uploads `stack-chan.bin` and `stack-chan.bin.sha256`, not the raw generated `firmware/sdkconfig` file.
- **Direct compile-time & CI-log proof from run `#52394655486`:**
  1. `firmware/sdkconfig.defaults` explicitly locks:
     - `CONFIG_SPIRAM=y`
     - `CONFIG_SPIRAM_SPEED_80M=y`
     - `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`
     - `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=65536`
     - `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`
  2. The main application configure step (`22:02:32Z`) loaded `firmware/sdkconfig.defaults` into `firmware/sdkconfig` cleanly with zero dependency warnings for `FREERTOS_TASK_CREATE_ALLOW_EXT_MEM`. The subsequent bootloader subproject configure step (`22:03:06Z`, where FreeRTOS is not active) explicitly confirmed the generated `firmware/sdkconfig` entry:
     `FREERTOS_TASK_CREATE_ALLOW_EXT_MEM has user-set value y from /__w/StackChan/StackChan/firmware/sdkconfig`.
  3. Compilation step `[2480/2514]` compiled `gemini_live_provider.cpp` against the generated `sdkconfig.h`, passing hard `#error` preprocessor guards requiring both `CONFIG_SPIRAM` (`== 1`) and `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM` (`== 1`), and linking `xTaskCreatePinnedToCoreWithCaps()` / `vTaskDeleteWithCaps()` (`<freertos/idf_additions.h>`) and `esp_ptr_external_ram()` (`<esp_memory_utils.h>`).

---

## 5. ESP-IDF 6.1.1 Cache-Disabled Safety Audit

- **Direct & transitive calls inside `gemini_live` and `gemini_downlink`:**
  - Audited all call graphs and repository-wide `nvs_*`, `Settings(..., true)`, `esp_partition_write`/`erase`, `esp_ota_*`, and `spi_flash_*` call sites: neither `gemini_live` nor `gemini_downlink` performs flash/NVS writes, erases, or OTA operations.
  - Device credentials are read once from NVS during `GeminiLiveProvider::initialize()` on the main task (internal-RAM stack).
  - `Board::SetPowerSaveLevel()` calls `esp_wifi_set_ps()` (live boot logs confirm `wifi:config NVS flash: disabled`).
  - `AudioService::AcquireExternalAudioRoute()` initializes `AfeAudioEngine` (`AEC(FD_LOW_COST)` + `VAD(WebRTC)`) in RAM/PSRAM without flash writes or MMU remapping.
  - mbedTLS reads the embedded root CA bundle through normal cached flash reads (cache remains enabled).
- **Concurrent system operations that disable flash cache:**
  - On ESP32-S3 under ESP-IDF 6.1.1, `spi_flash_disable_interrupts_caches_and_other_cpu()` suspends scheduling and stalls the peer core inside an IRAM-resident IPC handler running on an **internal-RAM stack** before disabling cache (flushing Xtensa register windows while cache is still enabled). Neither PSRAM-stack task executes while flash cache is disabled.
  - `esp_ota_mark_app_valid_cancel_rollback()` (`hal.cpp:114`) runs once at boot before `start_xiaozhi_app()`.
  - Setup UI (`ai_service_settings.cpp`, `ai_service_credentials.cpp`) and servo zero-calibration (`hal_servo.cpp`) cannot run concurrently with an active Gemini Live session.
  - SNTP sync updates the external PCF8563 RTC over I2C rather than NVS (`hal_rtc.cpp` only writes NVS when timezone is explicitly changed).
  - StackChan's own HAL already runs two permanent PSRAM-stack tasks (`imu` in `hal_imu.cpp:57` and `headtouch` in `hal_head_touch.cpp:162`) via `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM)`.
  - **Residual platform note:** Other firmware paths (`hal_ble.cpp`, `hal_ws_avatar.cpp`, `stackchan.cc` MCP brightness/volume) can trigger NVS writes if invoked externally; overlapping flash writes with hardware-accelerated mbedTLS DMA (`esp_cache_msync`) under `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` is a known ESP32-S3 platform constraint independent of task-stack placement, so concurrent BLE/local-WS NVS writes during active TLS sessions remain out of scope for C1.

---

## 6. Downlink Suspension & Peer-Deletion Lifecycle (Timeout & Failure Handling)

- **Strict `WithCaps` ↔ `vTaskDeleteWithCaps()` pairing + ESP-IDF `#19559` mitigation:**
  1. `gemini_downlink` is created in `runSessionTask()` via `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` into a task-local `TaskHandle_t downlink_handle` (removing shared cross-task `TaskHandle_t` member fields).
  2. When `runDownlinkTask()` finishes, all stack locals (`ManagedByteBuffer`, `shared_ptr<GeminiDownlinkPipeline>`, etc.) are destroyed first, then the outer wrapper calls `publishDownlinkExit()` (final access to `this`), and parks indefinitely in `for (;;) { vTaskSuspend(nullptr); }`.
  3. Inside `gemini_live`'s `cleanup()`, after `lifecycle_gate_.WaitForDownlinkExit(3000)` returns `true`, `WaitAndReapSuspendedCapsTask()` polls `eTaskGetState(downlink_handle) == eSuspended` (1 ms slices, up to 200 ms) and invokes **peer** `vTaskDeleteWithCaps(downlink_handle)` synchronously — avoiding `vTaskDeleteWithCaps(nullptr)`'s temporary internal-RAM cleanup-task allocation under low internal SRAM (ESP-IDF `#19559`).
  4. Only after `gemini_downlink` is reaped does `cleanup()` release the `AudioService` route and PSRAM pool; `gemini_live` then returns from `runSessionTask()` (destroying all locals), calls `publishSessionExit()`, and calls `vTaskDeleteWithCaps(nullptr)` once ~27 KiB internal SRAM is restored.
- **Task-creation failure paths (recoverable, non-faulted):**
  - `gemini_live` creation failure: frees `args`, clears `session_running_`, logs `ClassifyTaskCreateFailure()` (`psram_stack_exhausted` / `internal_stack_exhausted` / `internal_tcb_exhausted` / `unknown_or_fragmentation`) plus raw FreeRTOS `BaseType_t` return code, `args_ok`, `req_stack`, `caps`, `sizeof(StaticTask_t)`, and full internal/PSRAM heap metrics (`largest_int`, `largest_psram`), and calls `publishSessionExit()` so the gate returns to idle (not faulted).
  - `gemini_downlink` creation failure: keeps `downlink_handle = nullptr`, frees `dl_args`, calls `publishDownlinkExit()`, logs the same classified diagnostics, and runs `cleanup()` which skips `vTaskDeleteWithCaps()` and cleanly releases the `AudioService` route and PSRAM pool (not faulted).
- **Timeout / fail-closed paths:**
  - If `WaitForDownlinkExit(3000)` times out **or** `WaitAndReapSuspendedCapsTask()` times out after 200 ms (downlink failed to enter `eSuspended`): `vTaskDeleteWithCaps(downlink_handle)` is **not** called, `shutdown_faulted_` is latched fail-closed (`WaitForDownlinkExit` / `LatchShutdownFault`), the `AudioService` route and PSRAM pipeline are retained intact to prevent UAF, `session_end_timeout` is logged, the user is alerted to restart Qubito, and all subsequent `startListening()` calls are refused.
- **Runtime stack-placement & fragmentation diagnostics:**
  - Entry of both `gemini_live` and `gemini_downlink` logs `esp_ptr_external_ram(&stack_probe)` (`psram_stack=1/0`) alongside `heap_int`, `largest_int`, `psram`, and `largest_psram`.
  - `largest_int` and `largest_psram` are logged at `init`, `pre_session_task`, `pre_downlink_task`, `post_tls`, `session_start`, `session_tick`, `session_end`, and `session_end_timeout`.

---

## 7. Evidence Boundary

| Evidence Layer | What PR #6 Proves | What PR #6 Does **Not** Prove |
|---|---|---|
| **Host-simulated lifecycle tests** (CTest `7/7`, ASan+UBSan `7/7`, TSan `5/5`, Python `12/12`) | Logic correctness, thread safety, zero leaks/UB/races for `ClassifyTaskCreateFailure`, PSRAM headroom/OOM handling, `WaitAndReapSuspendedCapsTask` suspended-then-delete ordering and timeout fail-closed behavior, and 40× mixed start/fail/cancel/normal cycles with exact 50/50 create/delete pairing and 0 leaked resources. | Does **not** execute FreeRTOS SMP scheduler, ESP-IDF `xTaskCreatePinnedToCoreWithCaps()` / `vTaskDeleteWithCaps()`, ESP32-S3 cache/MMU, or real hardware SRAM fragmentation. |
| **Target compilation** (CI `#52394655486`, ESP-IDF `v6.1.1` `esp32s3`) | All 4 pinned XiaoZhi patches apply cleanly; `CONFIG_SPIRAM=1` and `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=1` compile-time guards pass; ESP-IDF `WithCaps` and `esp_ptr_external_ram` APIs compile and link into a valid `3,886,400`-byte CoreS3 firmware image (25% partition free). | Does **not** prove runtime behavior on silicon, actual `psram_stack=1`, post-AFE `largest_int` headroom, TLS/WSS success, or stack high-water marks. |
| **CoreS3 E4 hardware validation** | Prior `8aa7233` `run9.log` verified Stage 1 XiaoZhi/StackChan regression PASS and Stage 2 supporting subsystems + 4/4 fail-closed recovery on internal SRAM fragmentation (`largest=7680 < 8192`). **PR #6 (`60fba4a`) has zero hardware validation yet.** | End-to-end Gemini Live session (`post_tls`, `setupComplete`, `LISTENING`, uplink, 24 kHz playback, `stack_dl` HWM, touch-stop, `interrupted` barge-in, forced route/network loss, slow token-mint stop) remains **unverified on CoreS3 hardware**. `Release readiness` remains **Not Ready**. |
