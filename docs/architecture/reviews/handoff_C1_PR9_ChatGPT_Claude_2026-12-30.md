# C1 PR #9 — Implementation & Verification Plan (XiaoZhi Pre-Init Internal-SRAM Recovery)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Target Base Branch:** `qubito-c1-provider-framework` (`362a3940e7ef960b2f858ebed285d0ea1eb0efa7`, post-merge CI [`#52670874657`](https://github.com/Ele423/StackChan/actions/runs/52670874657))  
**Planned PR Branch:** `qubito-c1-pr9-preinit-sram-recovery` *(not yet created)*  
**Prior Evidence & Review Basis:**
- [`C1-PR8-XiaoZhi-three-build-comparison.md`](../C1-PR8-XiaoZhi-three-build-comparison.md) (`7799613`)
- [`C1-PR8-01-Gemini-smoke-test-evidence.md`](../C1-PR8-01-Gemini-smoke-test-evidence.md) Revision 2 (`3b8a44e`)
- [`review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md`](review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md) (`3dce223`) & [`review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-2.md`](review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-2.md) (`a55d8aa`)
- [`review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md) (`c73acc0`) & [`review_C1_PR8_01_GeminiSmoke_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR8_01_GeminiSmoke_ChatGPT_2026-12-30_Review-1.md) (`980129d`)

**Status:** **PLAN ONLY — FOR INDEPENDENT CLAUDE & CHATGPT REVIEW BEFORE IMPLEMENTATION.**  
Zero firmware source changes, zero PRs/merges, zero OTA slot changes, zero NVS edits, and zero device operations have been performed. **Overall C1 device readiness remains WAIT.**

---

## 1. Objective & Problem Statement

PR #8 (`362a394`) recovered `100%` of C1's static internal-DRAM `.bss` regression (`-2,288 B`, putting `DRAM_DATA_BSS` at `77,200 B` — `80 B` **below** Frozen B2 — and `Application::GetInstance()::instance` at `3,784 B`) and passed the `PR8-01` Gemini Live CoreS3 hardware smoke test (`run3` + `run4`: 18 turns, `barge=2`, `lease=1..3` with `0 B` PSRAM reallocation on reuse, `min=10.1–11.3 KB`).

However, the three-build XiaoZhi hardware comparison (`7799613`) established a persistent **`+808 B` net additional pre-init runtime internal-SRAM consumption** in C1 (`362a394` and `b055f40`) relative to Frozen B2 (`bce6eb1`) between `heap_init` and `Application: After board/audio init` (`~2.8 s`):
- Frozen B2 (`bce6eb1`): `75,167 B` free at `2.8 s` (`After AFE create: free=10,775–10,787 B, largest=2,944–3,456 B`; settled idle `16,331–16,375 B`).
- C1 (`362a394`, XiaoZhi cold boot): `74,439 B` free at `2.8 s` (`-728 B` net = `+80 B` static advantage minus `+808 B` pre-init runtime consumption; `After AFE create: free=9,931 B, largest=2,816 B`; settled idle `15,719–15,727 B`).
- C1 (`362a394`, Gemini cold boot): `74,327 B` free at `2.8 s` (`4/4` boots in `run1`–`run4`).

**PR #9 Goal:** Implement the **two unanimously approved narrow pre-init runtime-memory cleanups** (`PR9-01` and `PR9-02`) with **zero `sdkconfig` changes**, verify them thoroughly on host and CoreS3 CI, and then measure the exact on-device internal-SRAM recovery and XiaoZhi/Gemini hardware behavior without claiming a pre-measured byte savings or claiming complete elimination of `EspUdp errno=12`.

---

## 2. Exact Proposed Scope (Strictly 4 Files)

| File | Change Summary |
|---|---|
| `firmware/main/ai_service/external_audio_route_buffers.h` | Add header-only, zero-ESP-dependency `LazyExternalResamplerSlot<HandleT, Ops>` (`sizeof == sizeof(void*)` = `4 B` on Xtensa) following PR #8's detached-open / adopt-once-locked / release-for-destruction-locked contract. |
| `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` (`main/audio/audio_service.h`, `main/audio/audio_service.cc`) | **`PR9-01`:** Remove eager `esp_ae_rate_cvt_open()` from `AudioService::Initialize()`, replace raw `external_output_resampler_` handle with `LazyExternalResamplerSlot`, lazily open once on the first valid 16 kHz external playback frame requiring conversion (`native_rate != 16000`), retain until `~AudioService()`, and preserve `GetExternalAudioFormat()`, `SubmitExternalPcm()`, `AudioOutputTask()`, and shutdown serialization with **zero new `std::mutex`**. |
| `firmware/main/hal/board/hal_bridge.cc` | **`PR9-02`:** Extract `load_initial_service_mode_selection()` (inner scope / small helper) in `start_xiaozhi_app()` so `qubito::ai::QubitoAIConfig ai_config` and all of its heap-allocated `std::string` fields are destroyed **before** `app.Initialize()` and `app.Run()`. |
| `firmware/tests/external_audio_route_test.cpp` | Add host unit tests (`PR9-01` through `PR9-06`) covering lazy resampler non-allocation on XiaoZhi and native-rate (24 kHz) external paths, first-use 16 kHz lazy open, repeated reuse without re-open across frames and sessions, open failure fail-closed + retry recovery, duplicate concurrent open zero-leak, and concurrent submit / output / release / destruction ordering under ASan+UBSan and TSan. |

*(No changes to `firmware/sdkconfig.defaults`, `.github/workflows/qubito-c1-audio-service-build.yml`, `firmware/tests/CMakeLists.txt`, `gemini_live_provider.cpp`, `ai_service_settings.cpp`, or any other patch.)*

---

## 3. Detailed Technical Design

### 3.1 `PR9-01` — Lazy `external_output_resampler_`

#### Design Decision: Trigger on First Mismatched-Rate (16 kHz) External Playback Frame
Both reviewers approved making `external_output_resampler_` lazy and retaining it until `~AudioService()`:
- Claude Review 2 §4 suggested opening on the first `AcquireExternalAudioRoute()` (where `codec_rate != 16000`).
- ChatGPT Review 1 §5 suggested deferring creation until an external output frame **actually requires sample-rate conversion**.

**Proposed choice: defer creation until the first valid 16 kHz external playback frame submitted when `codec_->output_sample_rate() != 16000`, then retain once until `~AudioService()`.**
- **Rationale:**
  1. **XiaoZhi mode:** `0 B` allocated (never opened).
  2. **Gemini Live 24 kHz native mode on CoreS3 (`24000 == 24000`):** **`0 B` allocated** (never opened, preserving internal SRAM on Gemini Live sessions too!).
  3. **Any 16 kHz external provider (`16000 != 24000`):** Opens lazily once on the first valid 16 kHz `SubmitExternalPcm()` frame, retains until `~AudioService()`, and converts via the exact same `esp_ae_rate_cvt_process()` path in `AudioOutputTask()`.
- *(Review check: if either reviewer prefers opening at `AcquireExternalAudioRoute()` instead of first 16 kHz frame so 16 kHz capability is materialized at route acquisition time, please flag this in Review 1 — switching the trigger point is trivial before coding.)*

#### Exact Storage, Locking, and Lifecycle Contract (Zero `.bss` Growth, Zero New `std::mutex`)
1. **Static storage (`audio_service.h`):**
   - Replace `esp_ae_rate_cvt_handle_t external_output_resampler_ = nullptr;` (`4 B` on Xtensa) with:
     ```cpp
     qubito::ai::LazyExternalResamplerSlot<esp_ae_rate_cvt_handle_t, ExternalOutputResamplerOps>
         external_output_resampler_;
     ```
   - `static_assert(sizeof(external_output_resampler_) == sizeof(esp_ae_rate_cvt_handle_t))` guarantees **`0 B` growth in `AudioService` and `Application::GetInstance()::instance`** (`3,784 B` unchanged) and **`0 B` new `std::mutex` internal-SRAM cost** (reuses existing `audio_queue_mutex_` for pointer publication/read/detach).
2. **`AudioService::Initialize()` (`audio_service.cc:96-103`):**
   - Remove the eager `esp_ae_rate_cvt_open(&external_output_cfg, &external_output_resampler_)` block completely.
3. **`AudioService::GetExternalAudioFormat()` (`audio_service.cc:1171-1185`):**
   - Under `audio_queue_mutex_`:
     ```cpp
     format.supports_16k_playback =
         codec_ != nullptr && codec_->output_sample_rate() > 0;
     ```
   - Preserves the advertised 16 kHz playback capability on CoreS3 (`24000 Hz > 0`) without requiring eager allocation (`grep` across `firmware/` confirmed no caller inspects `external_output_resampler_` directly).
   - *(Optional failure visibility: if a prior `OpenDetached` failed transiently, subsequent `SubmitExternalPcm(16000)` attempts still fail closed cleanly and can retry if memory recovers, matching PR #8's `LazyExternalBufferSlot` recovery model.)*
4. **`AudioService::SubmitExternalPcm()` (`audio_service.cc:1279-1350`):**
   - Check `service_stopped_.load()`, `codec_ != nullptr`, `!pcm.empty()`, `sample_rate_hz == native_rate || sample_rate_hz == 16000`, `max_samples`, and non-zero `lease_id/session_id/turn_id/sequence`.
   - **Native-rate fast path (`sample_rate_hz == native_rate`, e.g., Gemini Live 24 kHz):** Unchanged single `audio_queue_mutex_` critical section; **never touches or allocates `external_output_resampler_`**.
   - **Mismatched 16 kHz path (`sample_rate_hz == 16000 && native_rate != 16000`):**
     1. Acquire `audio_queue_mutex_`, validate `service_stopped_`, `ext != nullptr`, `lease_id == external_route_lease_`, `session_id == external_route_session_id_`, `!external_cancel_all_`, and `turn_id > external_cancelled_turn_id_` **first** (so a stale/unleased caller can never trigger resampler allocation).
     2. If `external_output_resampler_.IsAllocatedLocked()` is already `true`: proceed directly to turn/sequence/queue validation and enqueue under the **same** lock (no extra unlock/relock on steady-state 16 kHz frames).
     3. If `external_output_resampler_.IsAllocatedLocked()` is `false`: unlock `audio_queue_mutex_` and call `LazyExternalResamplerSlot::OpenDetached(16000, native_rate)` **outside** `audio_queue_mutex_`.
        - If `OpenDetached()` returns `nullptr`: log `ESP_LOGE(TAG, "Failed to lazily open external PCM output resampler (16000 -> %lu Hz)", ...)` and **fail closed**, returning `ExternalAudioWriteResult::kUnsupportedFormat` without enqueuing or mutating route/XiaoZhi state.
        - If `OpenDetached()` succeeds: re-acquire `audio_queue_mutex_`:
          - If `service_stopped_.load()`: do **not** adopt; unlock and call `CloseDetached(newly_opened)` immediately, returning `ExternalAudioWriteResult::kClosed` (eliminates any race with `~AudioService()`).
          - Otherwise adopt once: `to_close = external_output_resampler_.AdoptOnceLocked(newly_opened)` (if two threads raced on first 16 kHz open, the redundant handle `to_close` is closed outside the lock — zero leak).
          - Re-validate `ext`, `lease_id`, `session_id`, `external_cancel_all_`, `turn_id`, sequence ordering, and queue space under the same lock before enqueuing (if the route was released or cancelled while `OpenDetached` ran, the handle remains safely retained for future sessions and `SubmitExternalPcm` returns `kStaleSession` without enqueuing).
          - After unlocking, if `to_close != nullptr`, call `CloseDetached(to_close)`.
5. **`AudioService::AudioOutputTask()` (`audio_service.cc:470-550`):**
   - While holding `audio_queue_mutex_` (before setting `output_in_flight_ = true` and unlocking), snapshot `esp_ae_rate_cvt_handle_t ext_resampler = is_external ? external_output_resampler_.GetLocked() : nullptr;`.
   - Outside the lock (with `output_in_flight_ == true`): if `ext_frame.sample_rate_hz != native_rate`, use `ext_resampler` (defensive null check logs `ESP_LOGE` and drops frame safely if ever null).
   - **Concurrency proof:** `AudioOutputTask` is the **sole** caller of `esp_ae_rate_cvt_process(ext_resampler, ...)`, and `ext_resampler` is **never** closed while `output_in_flight_ == true` (only in `~AudioService()` after `service_stopped_ = true` and `audio_queue_cv_.wait(lock, !output_in_flight_)`).
   - **Ordinary XiaoZhi path (`!is_external`):** Operation, callbacks (`on_playback_progress`, `on_playback_drained`), and `codec_->OutputData(task.pcm)` ordering are completely preserved.
6. **`AudioService::ReleaseExternalAudioRoute()`:**
   - Unchanged; does **not** close `external_output_resampler_` (retains until `~AudioService()`, matching PR #8's `external_buffers_` lifetime so playback/release cannot race on handle destruction).
7. **`AudioService::~AudioService()` (`audio_service.cc:32-58`):**
   - Inside the existing `audio_queue_mutex_` critical section after `service_stopped_.store(true)` and `audio_queue_cv_.wait(lock, [this]() { return !output_in_flight_; })`:
     ```cpp
     to_free = external_buffers_.ReleaseForDestructionLocked();
     resampler_to_close = external_output_resampler_.ReleaseForDestructionLocked();
     ```
   - Outside the lock: `DestroyDetached(to_free)` and `CloseDetached(resampler_to_close)`.

---

### 3.2 `PR9-02` — Shorter `QubitoAIConfig` Lifetime in `start_xiaozhi_app()`

In `firmware/main/hal/board/hal_bridge.cc:118-156`:
- Currently `qubito::ai::QubitoAIConfig ai_config;` is declared in `start_xiaozhi_app()`'s outer frame right before `app.Initialize()` and `app.Run()` (which never returns), keeping `ai_config`'s heap-allocated `std::string` fields (`gateway.gateway_url`, `direct_cloud.endpoint`, `model_id`, `custom_model_id`, `voice_id`, `legacy_b1_direct_model_id`) allocated in internal SRAM for the entire uptime of the device.
- **Proposed change:** Extract a small `InitialServiceModeSelection` struct + inner scope (or file-local helper `load_initial_service_mode_selection()`):
  ```cpp
  struct InitialServiceModeSelection {
      bool config_loaded = false;
      bool xiaozhi_selected = false;
  };

  InitialServiceModeSelection load_initial_service_mode_selection()
  {
      qubito::ai::QubitoAIConfig ai_config;
      InitialServiceModeSelection selection;
      selection.config_loaded = qubito::ai::LoadQubitoAIConfig(ai_config);
      selection.xiaozhi_selected =
          selection.config_loaded &&
          ai_config.active_service == qubito::ai::AIServiceType::XiaoZhi;
      return selection;
  }
  ```
- `start_xiaozhi_app()` calls `const auto selection = load_initial_service_mode_selection();` before `app.SetExternalServiceMode(!selection.xiaozhi_selected)` and `app.Initialize()`, so `ai_config` is guaranteed destroyed and its heap strings freed **before** `app.Initialize()` runs and **before** the `2.8 s` `After board/audio init` checkpoint.
- **Preserved invariants:** Zero change to `LoadQubitoAIConfig()`, `StartConfiguredAIService()`, NVS `config_v2` schema, persisted keys, provider selection logic, or `app.Alert(...)` error paths.

---

### 3.3 Runtime Heap Measurement Strategy (Reconciling Claude & ChatGPT)

- **No pre-claimed byte savings:** This plan does **not** claim an exact byte count recovered until measured on physical CoreS3 hardware.
- **No permanent profiling code merged into `qubito-c1-provider-framework`:**
  - Both `362a394` cold-boot checkpoints at `Application: After board/audio init` (`~2.8 s`) are deterministic per provider setting (`74,439 B` in XiaoZhi mode; `74,327 B` in Gemini mode across 4/4 boots).
  - Comparing post-PR #9 cold boots on the **same provider setting** against `362a394` and Frozen B2 (`75,167 B`) directly measures PR #9's combined recovery at `After board/audio init`, `Before AFE create` (`free / min / largest`), `After AFE create` (`free / min / largest`), and settled `idle` without adding permanent logging overhead or altering memory layout.
- **Fallback diagnostic protocol (if combined recovery is unexpectedly small):**
  - If post-PR #9 cold-boot recovery at `2.8 s` is materially smaller than expected (e.g., `< ~400 B`), we will build a **separate, unmerged throwaway diagnostic branch** logging `heap_caps_get_free_size(MALLOC_CAP_INTERNAL)` and `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)` around `load_initial_service_mode_selection()`, `AudioService::Initialize()`, and `AudioService::Start()` to settle the per-site breakdown without merging profiling code into C1.

---

## 4. Explicit Non-Goals (Strictly Out of Scope for PR #9)

- **Zero `firmware/sdkconfig.defaults` changes** (keep `CONFIG_MBEDTLS_HARDWARE_AES=n`, `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` unchanged; do **not** touch `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`).
- **Zero `EspSsl` / `WebSocket` / DNS connect-timeout changes** (tracked separately as proposed PR #10 right after PR #9).
- **Zero Gemini Live audio-breakup or caption-sync changes** (tracked separately under Work Item 2 + dedicated Gemini Audio & Caption Sync PR).
- **Zero `std::mutex` removal or refactor** (`external_route_control_mutex_` and `input_resampler_mutex_` stay untouched).
- **Zero changes to Frozen B2, Pilot, NVS `config_v2` schema, XiaoZhi playback ordering, or Gemini route/generation/cancellation/PSRAM buffer semantics.**
- **No claim that PR #9 eliminates all `EspUdp errno=12` events** (Frozen B2 itself encounters `errno=12` in Session 1).

---

## 5. Verification & Acceptance Plan

### 5.1 Pre-Merge Host & CI Gates (Required Before Review / Merge)
1. **Host CMake/CTest (8/8 PASS):**
   - Extend `firmware/tests/external_audio_route_test.cpp` (noting clearly that host tests exercise shared helpers + `MockAudioRouteHarness`, not the compiled ESP-IDF `AudioService` TU) with:
     - `PR9-01`: Zero resampler open on XiaoZhi path and on native-rate (24 kHz) external playback path.
     - `PR9-02`: First valid 16 kHz frame (when `native_rate == 24000`) opens resampler exactly once and outputs resampled frame.
     - `PR9-03`: Repeated 16 kHz frames and repeated `Acquire`/`Release` cycles (`lease=1..10`) reuse the single resampler (`open_calls == 1`, `close_calls == 0` until destructor).
     - `PR9-04`: Stale/unleased 16 kHz submit never opens resampler; simulated `OpenDetached` failure fails closed (`kUnsupportedFormat`), does not enqueue, leaves route intact, and recovers cleanly once allocation succeeds.
     - `PR9-05`: Duplicate concurrent `OpenDetached` -> `AdoptOnceLocked` closes redundant handle with zero leak; post-stop `service_stopped_ == true` refuses adoption and closes detached handle with zero leak.
     - `PR9-06`: Concurrent producer (mixed 24 kHz + 16 kHz + cancel) + consumer (`AudioOutputTask` model) + `Release` + destructor teardown verifies zero use-after-close and zero leaked handles.
2. **Local Sanitizers & Regression Suites:**
   - `external_audio_route_test` under **ASan + UBSan** (`-Wall -Wextra -Werror`) — clean.
   - `external_audio_route_test` under **TSan** (`5/5` consecutive runs) — clean.
   - `services/token-issuer` unit tests (`12/12` PASS; untouched).
   - Clean 4-patch apply from upstream `xiaozhi-esp32 v2.5.2` with `git diff --check` clean.
3. **CoreS3 ESP-IDF v6.1.1 CI Build (`qubito-c1-audio-service-build.yml`):**
   - All 4 patches apply cleanly; `static_assert(sizeof(AudioTask) == 28)` and `static_assert(sizeof(external_output_resampler_) == sizeof(void*))` pass on `xtensa-esp32s3-elf-g++`.
   - Fail-closed ELF guard passes with **unchanged or improved** static DRAM: `DRAM_DATA_BSS <= 77,200 B` and `Application::GetInstance()::instance <= 3,900 B` (expected exact `77,200 B` and `3,784 B`).
   - All 3 `sdkconfig` safety lines asserted verbatim (`CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, `# CONFIG_MBEDTLS_HARDWARE_AES is not set`).
   - Record exact commit SHA, CI run URL, artifact ID, `stack-chan.bin` size & SHA-256, and ELF SHA-256.

### 5.2 Post-Merge Hardware Validation Gates (Separate Explicit Owner Approval Required)
Using the proven single-slot `ota_0`-only write procedure (keeping Frozen B2 verified untouched in `ota_1` via dual-slot SHA-256 readback; never `idf.py flash`):
1. **Same-Provider Cold-Boot Heap Checkpoints:**
   - **XiaoZhi cold boot:** Record `heap_init`, `After board/audio init` (compare against `362a394`'s `74,439 B` and Frozen B2's `75,167 B`), `Before AFE create` (`free/min/largest`), `After AFE create` (`free/min/largest`), and settled `idle`.
   - **Gemini cold boot:** Record `After board/audio init` (compare against `362a394`'s `74,327 B`).
   - Record the **actual measured recovery honestly**, whatever it is.
2. **XiaoZhi Regression (First Gate — Scripted Comparison):**
   - Run **at least two scripted XiaoZhi runs** on PR #9 (same device position and prompt sequence) and compare **`EspUdp errno=12` errors per listening minute**, active listening/speaking `free sram`, `minimal sram`, and post-session idle recovery against Frozen B2 (`ota_1`) and `362a394`.
   - Zero panics, zero unexpected reboots, zero `esp-aes`/`esp-sha` errors.
3. **Gemini Live Regression (Second Gate — Same Build):**
   - Multi-session reuse (`lease=1`, `lease=2`, `lease=3`) confirming `0 B` new PSRAM allocation on reuse and zero alignment/OOM errors (and confirming 24 kHz Gemini never opens `external_output_resampler_`).
   - At least 1 verified server-side barge-in (`barge >= 1`), clean teardown + post-idle recovery, internal `min` compared against `362a394`'s `10,108–11,320 B`, zero panics/AES/SHA errors.
4. **Post-PR #9 Decision Point:**
   - Only after post-PR #9 XiaoZhi and Gemini evidence is reviewed will we decide on:
     - **PR #10:** Bounded/cancellable `EspSsl` / WSS connect timeout (`cfg.timeout_ms > 0` + DNS/cancellation design).
     - **Work Item 2 / Gemini Audio & Caption Sync PR:** Diagnose mild voice breakup + synchronize `outputTranscription` captions to playback.
     - **Separate `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` evaluation** (preceded by a once-per-window `largest`-block diagnostic on first `errno=12`) if XiaoZhi `errno=12` incidence remains materially unacceptable.

---

## 6. Evidence & Authorization Boundary

- This document is a **design and verification plan only**.
- Zero firmware source edits, PRs, merges, OTA slot switches, NVS changes, or device flashes are performed or authorized by this plan.
- **Overall C1 device readiness remains WAIT.** Frozen B2 remains preserved untouched in `ota_1`.
