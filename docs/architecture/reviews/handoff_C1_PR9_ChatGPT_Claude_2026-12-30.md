# C1 PR #9 — Implementation & Verification Plan (XiaoZhi Pre-Init Internal-SRAM Recovery)

**Revision:** **Revision 2 (Pre-Coding Decision Checkpoint — All Review 1 Clarifications Resolved)**  
**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Target Base Branch:** `qubito-c1-provider-framework` (`362a3940e7ef960b2f858ebed285d0ea1eb0efa7`, post-merge CI [`#52670874657`](https://github.com/Ele423/StackChan/actions/runs/52670874657))  
**Planned PR Branch:** `qubito-c1-pr9-preinit-sram-recovery`  
**Prior Evidence & Review Basis:**
- [`C1-PR8-XiaoZhi-three-build-comparison.md`](../C1-PR8-XiaoZhi-three-build-comparison.md) (`7799613`)
- [`C1-PR8-01-Gemini-smoke-test-evidence.md`](../C1-PR8-01-Gemini-smoke-test-evidence.md) Revision 2 (`3b8a44e`)
- [`review_C1_PR9_Plan_Claude_2026-12-30_Review-1.md`](review_C1_PR9_Plan_Claude_2026-12-30_Review-1.md) (`1f0d692`) — **APPROVED WITH 3 CHANGES (§4.1, §4.2, §4.3)**
- [`review_C1_PR9_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR9_ChatGPT_2026-12-30_Review-1.md) (`e7e6512`) — **APPROVED WITH 3 REQUIRED CLARIFICATIONS**

**Status:** **REVISION 2 LOCKED BEFORE CODING.**  
All pre-coding design decisions from Claude Review 1 and ChatGPT Review 1 are explicitly resolved below before writing any PR #9 code. Zero firmware merge, zero OTA slot changes, zero NVS edits, and zero device flashes are authorized by this document. **Overall C1 device readiness remains WAIT.**

---

## 0. Revision 2 Pre-Coding Decision Checkpoint (Review 1 Disposition)

| # | Review Item | Decision Locked Before Implementation |
|---|---|---|
| **1** | **Claude §4.1 (Required):** `CancelExternalPlayback()` resets `external_output_resampler_` (`audio_service.cc:1378-1380`) | **Adopted.** Inside `CancelExternalPlayback()` under `audio_queue_mutex_` after `audio_queue_cv_.wait(lock, !output_in_flight_)`, call `if (auto h = external_output_resampler_.GetLocked(); h != nullptr) { esp_ae_rate_cvt_reset(h); }`. Covered by host test `PR9-05` (cancel after a 16 kHz frame resets without closing or leaking). |
| **2** | **Claude §4.2 (Required):** Log once when resampler opens + on failure | **Adopted.** Emit one `ESP_LOGI(TAG, "Lazily opened external PCM output resampler (16000 -> %lu Hz)", ...)` when first opened and `ESP_LOGE(...)` on open failure. Added `"zero resampler-open log lines in XiaoZhi and 24 kHz Gemini runs"` to §5.2 hardware gates. |
| **3** | **Claude §4.3 (Recommended) + ChatGPT Req. 1 & 2b (Required):** Detached-open vs. open-under-lock; complete pre-open eligibility validation; `esp_ae_rate_cvt_open()` concurrency guarantee | **Explicitly selected: open ONCE under `audio_queue_mutex_` (`EnsureOpenLocked`), NOT detached-open.** See §3.1 for full justification: (a) validates **every** eligibility condition (service, route, lease/session, cancel, turn transition `kWouldBlock`, sequence, queue full) before opening with **zero TOCTOU gap** and **zero state mutation on open failure**; (b) strictly serializes `esp_ae_rate_cvt_open()` under `audio_queue_mutex_` so concurrent opens can **never** occur without adding a new mutex or `.bss` byte; (c) eliminates the unlocked submit window during `SubmitExternalPcm()`. Teardown `esp_ae_rate_cvt_close()` still runs **outside** `audio_queue_mutex_` in `~AudioService()` after `!output_in_flight_`. |
| **4** | **ChatGPT Req. 2a (Required):** Capability-based `supports_16k_playback` + consumer semantic audit + `kUnsupportedFormat` handling | **Verified in source at `362a394`.** `GetExternalAudioFormat()` reports conversion capability (`codec_ != nullptr && codec_->output_sample_rate() > 0`), never current allocation state. Source audit confirms the **sole** caller of `GetExternalAudioFormat()` in `firmware/` is `firmware/main/ai_service/providers/gemini_live_provider.cpp:1413`, which never reads `supports_16k_playback`. `gemini_live_provider.cpp:1039-1041` handles `ExternalAudioWriteResult::kUnsupportedFormat` explicitly and fail-closed (`pending_seq = 0; return SinkWriteResult::kError;`, triggering stream failure and clean teardown without enqueuing stale or partial audio). |
| **5** | **ChatGPT Req. 3 (Required):** Submitter lifetime / `AudioService` shutdown ordering guarantee & UB-free host tests | **Verified in source and documented explicitly (§3.2).** On firmware, `AudioService` is a value member of the immortal singleton `Application::GetInstance()` (`application.h:162`, `start_xiaozhi_app()` enters `app.Run()` which never returns). External providers must stop and quiesce all submitters before `~AudioService()` can run (**caller-quiescence contract**). We do **not** claim `service_stopped_` alone guards against concurrent C++ object destruction, and host tests test the documented caller-quiescence protocol (joining producer/consumer threads before object destruction — never racing a C++ destructor against an active method call). |

---

## 1. Objective & Problem Statement

PR #8 (`362a394`) recovered `100%` of C1's static internal-DRAM `.bss` regression (`-2,288 B`, putting `DRAM_DATA_BSS` at `77,200 B` — `80 B` **below** Frozen B2 — and `Application::GetInstance()::instance` at `3,784 B`) and passed the `PR8-01` Gemini Live CoreS3 hardware smoke test (`run3` + `run4`: 18 turns, `barge=2`, `lease=1..3` with `0 B` PSRAM reallocation on reuse, `min=10.1–11.3 KB`).

However, the three-build XiaoZhi hardware comparison (`7799613`) established a persistent **`+808 B` net additional pre-init runtime internal-SRAM consumption** in C1 (`362a394` and `b055f40`) relative to Frozen B2 (`bce6eb1`) between `heap_init` and `Application: After board/audio init` (`~2.8 s`):
- Frozen B2 (`bce6eb1`): `75,167 B` free at `2.8 s` (`After AFE create: free=10,775–10,787 B, largest=2,944–3,456 B`; settled idle `16,331–16,375 B`).
- C1 (`362a394`, XiaoZhi cold boot): `74,439 B` free at `2.8 s` (`-728 B` net = `+80 B` static advantage minus `+808 B` pre-init runtime consumption; `After AFE create: free=9,931 B, largest=2,816 B`; settled idle `15,719–15,727 B`).
- C1 (`362a394`, Gemini cold boot): `74,327 B` free at `2.8 s` (`4/4` boots in `run1`–`run4`).

**PR #9 Goal:** Implement the **two unanimously approved narrow pre-init runtime-memory cleanups** (`PR9-01` and `PR9-02`) with **zero `sdkconfig` changes**, verify them thoroughly on host and CoreS3 CI, and then measure the exact on-device internal-SRAM recovery and XiaoZhi/Gemini hardware behavior without pre-claiming byte savings or claiming complete elimination of `EspUdp errno=12`.

---

## 2. Exact Scope (Strictly 4 Tracked Files)

| File | Change Summary |
|---|---|
| `firmware/main/ai_service/external_audio_route_buffers.h` | Add header-only, zero-ESP-dependency `LazyExternalResamplerSlot<HandleT, Ops>` (`sizeof == sizeof(HandleT)` = `4 B` on Xtensa) providing `EnsureOpenLocked()`, `GetLocked()`, `IsOpenLocked()`, `ReleaseForDestructionLocked()`, and `CloseDetached()`. |
| `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` (`main/audio/audio_service.h`, `main/audio/audio_service.cc`) | **`PR9-01`:** Remove eager `esp_ae_rate_cvt_open()` from `AudioService::Initialize()`; replace raw `external_output_resampler_` handle with `LazyExternalResamplerSlot` (`static_assert` size = `sizeof(esp_ae_rate_cvt_handle_t)`); report capability-based `supports_16k_playback`; lazily open once under `audio_queue_mutex_` after all frame/turn/sequence/queue eligibility checks pass on the first eligible 16 kHz external playback frame requiring conversion (`native_rate != 16000`); emit one-time `ESP_LOGI` on open and `ESP_LOGE` on failure; snapshot handle under lock in `AudioOutputTask()`; reset under lock in `CancelExternalPlayback()`; retain across route release; detach under lock and close outside lock in `~AudioService()`. **Zero new `std::mutex`.** |
| `firmware/main/hal/board/hal_bridge.cc` | **`PR9-02`:** Extract `load_initial_service_mode_selection()` in `start_xiaozhi_app()` so `qubito::ai::QubitoAIConfig ai_config` and all of its heap-allocated `std::string` fields are destroyed **before** `app.Initialize()` and `app.Run()`. |
| `firmware/tests/external_audio_route_test.cpp` | Add host unit tests (`PR9-01` through `PR9-06`) covering zero open on XiaoZhi and 24 kHz native paths, first-eligible 16 kHz lazy open, reuse across frames and route leases (`lease=1..10`), complete pre-open eligibility rejection (stale lease, cancelled turn, duplicate/out-of-order sequence, full queue, turn-change `kWouldBlock`), open failure fail-closed without state mutation + retry recovery, `CancelExternalPlayback()` reset-without-close, serialized single open under concurrent 16 kHz submitters, post-stop rejection, and caller-quiesced teardown under ASan+UBSan and TSan. |

*(No changes to `firmware/sdkconfig.defaults`, `.github/workflows/qubito-c1-audio-service-build.yml`, `firmware/tests/CMakeLists.txt`, `gemini_live_provider.cpp`, `ai_service_settings.cpp`, or any other patch.)*

---

## 3. Detailed Technical Design & Resolved Contracts

### 3.1 `PR9-01` — Lazy `external_output_resampler_` (Open-Under-Lock Selection & Justification)

#### Trigger Point (Unanimously Confirmed)
Open lazily on the **first eligible 16 kHz external playback frame that actually requires sample-rate conversion** (`sample_rate_hz == 16000 && native_rate != 16000`), then retain once for the lifetime of `AudioService` until `~AudioService()`:
- **XiaoZhi mode:** `0 B` allocated (never opened).
- **Gemini Live 24 kHz native mode on CoreS3 (`24000 == 24000`):** `0 B` allocated (never opened).
- **Any future 16 kHz external provider (`16000 != 24000`):** Opens lazily once on the first eligible 16 kHz frame, logs once, retains across sessions, resets on cancel, and closes on `~AudioService()`.
- *Honest test boundary:* No current provider sends 16 kHz external PCM on CoreS3 hardware, so the 16 kHz open-and-convert path is covered by host tests + code inspection (just as the prior eager path was), while hardware logs prove zero resampler opens on XiaoZhi and 24 kHz Gemini Live.

#### Explicit Design Selection: Open-Once-Under-`audio_queue_mutex_` (Chosen Over Detached-Open)
We explicitly select **opening once under `audio_queue_mutex_`** (Claude §4.3) over Revision 1's detached-open design:
1. **Eliminates the TOCTOU window completely (ChatGPT Req. 1):** Every eligibility check (`service_stopped_`, `ext != nullptr`, `lease_id`, `session_id`, `external_cancel_all_`, `turn_id`, turn-transition `!playback_queue.empty() || output_in_flight_`, `sequence`, and `!playback_queue.full()`) executes atomically under `audio_queue_mutex_` immediately before `EnsureOpenLocked(16000, native_rate)`. State (`external_playback_turn_id_`, `external_last_playback_sequence_`, `playback_drained_notified_`, `ext->playback_queue`) is mutated **only after** `EnsureOpenLocked()` succeeds — so an ineligible frame can never trigger allocation, and a failed open leaves all route/turn/sequence state untouched and fails closed with `kUnsupportedFormat`.
2. **Proves `esp_ae_rate_cvt_open()` concurrency safety without relying on undocumented library thread-safety (ChatGPT Req. 2b):** Holding `audio_queue_mutex_` strictly serializes the one-time open so at most **one** `esp_ae_rate_cvt_open()` call can ever be in flight — with **`0 B` extra `.bss`** and **`0` new `std::mutex`**.
3. **Eliminates unlocked submit-path lifetime windows (ChatGPT Req. 3):** No unlock/relock occurs inside `SubmitExternalPcm()`.
4. **Acceptable lock-hold cost:** Unlike PR #8's ~1.9 KB PSRAM buffer allocation on every first Gemini session, `external_output_resampler_` is opened **at most once per boot**, never on XiaoZhi or 24 kHz Gemini Live, and `esp_ae_rate_cvt_open()` is a short, pure-CPU heap + filter-table initialization that performs no I/O and never calls back into `AudioService`. `esp_ae_rate_cvt_close()` in `~AudioService()` still runs **outside** `audio_queue_mutex_` after waiting for `!output_in_flight_`.

#### Exact Method-by-Method Contract in `audio_service.{h,cc}`
1. **Member & size guard (`audio_service.h`):**
   - Replace `esp_ae_rate_cvt_handle_t external_output_resampler_ = nullptr;` with:
     ```cpp
     qubito::ai::LazyExternalResamplerSlot<esp_ae_rate_cvt_handle_t, ExternalOutputResamplerOps>
         external_output_resampler_;
     ```
   - `static_assert(sizeof(external_output_resampler_) == sizeof(esp_ae_rate_cvt_handle_t))` (`4 B` on Xtensa; `0 B` growth in `AudioService` and `Application::GetInstance()::instance`, staying at `3,784 B`).
2. **`AudioService::Initialize()` (`audio_service.cc:94-104`):**
   - Remove the eager `esp_ae_rate_cvt_open(&external_output_cfg, &external_output_resampler_)` block completely.
3. **`AudioService::GetExternalAudioFormat()` (`audio_service.cc:1171-1185`):**
   - Capability-based reporting under `audio_queue_mutex_`:
     ```cpp
     const int raw_native_rate = codec_ != nullptr ? codec_->output_sample_rate() : 0;
     format.native_playback_sample_rate_hz =
         raw_native_rate > 0 ? static_cast<uint32_t>(raw_native_rate) : 16000;
     format.playback_channels = 1;
     format.supports_16k_playback = raw_native_rate > 0;
     ```
   - **Consumer semantic audit (`362a394`):** Across `firmware/`, `GetExternalAudioFormat()` is called only at `firmware/main/ai_service/providers/gemini_live_provider.cpp:1413`, which consumes `native_playback_sample_rate_hz`, `capture_sample_rate_hz`, `capture_frame_duration_ms`, and `capture_aec_active`; **no caller reads `supports_16k_playback`**.
4. **`AudioService::SubmitExternalPcm()` (`audio_service.cc:1279-1342`):**
   - Pre-lock validation: reject `service_stopped_.load()` (`kClosed`), `codec_ == nullptr || pcm.empty() || codec_->output_sample_rate() <= 0` (`kUnsupportedFormat`), unsupported sample rate (`sample_rate_hz != native_rate && sample_rate_hz != 16000`) or `max_samples == 0 || pcm.size() > max_samples` (`kUnsupportedFormat`), and zero `lease_id/session_id/turn_id/sequence` (`kStaleSession`).
   - Acquire `audio_queue_mutex_` once:
     1. Reject `service_stopped_.load()` (`kClosed`).
     2. Validate `ext != nullptr`, `lease_id == external_route_lease_`, `session_id == external_route_session_id_`, `!external_cancel_all_`, and `turn_id > external_cancelled_turn_id_` (`kStaleSession`).
     3. Check turn/sequence eligibility **without mutating state**:
        - `turn_changed = (external_playback_turn_id_ != turn_id)`: if `turn_changed && (!ext->playback_queue.empty() || output_in_flight_)` return `kWouldBlock`.
        - If `!turn_changed && sequence <= external_last_playback_sequence_` return `kStaleSession`.
     4. Check queue admission: if `ext->playback_queue.full()` return `kWouldBlock`.
     5. If `needs_16k_resample && !external_output_resampler_.IsOpenLocked()`:
        - Call `const int open_err = external_output_resampler_.EnsureOpenLocked(16000, native_rate);`.
        - If `!external_output_resampler_.IsOpenLocked()`: log `ESP_LOGE(TAG, "Failed to lazily open external PCM output resampler (16000 -> %lu Hz): %d", ...)` and return `ExternalAudioWriteResult::kUnsupportedFormat` (fail closed, zero state mutated, retryable on future call if memory recovers).
        - Otherwise log once: `ESP_LOGI(TAG, "Lazily opened external PCM output resampler (16000 -> %lu Hz)", ...)`.
     6. Commit `turn_changed` (`external_playback_turn_id_ = turn_id; external_last_playback_sequence_ = 0;`), update `external_last_playback_sequence_ = sequence; playback_drained_notified_ = false;`, enqueue `frame`, and notify `audio_queue_cv_`.
   - **`kUnsupportedFormat` caller audit (`362a394`):** `gemini_live_provider.cpp:1039-1041` maps `ExternalAudioWriteResult::kUnsupportedFormat` to `SinkWriteResult::kError` (after clearing `pending_seq = 0`), marking stream failure and tearing down the session cleanly without enqueuing stale/partial audio or misinterpreting it as a permanent persisted setting failure.
5. **`AudioService::AudioOutputTask()` (`audio_service.cc:474-530`):**
   - While holding `audio_queue_mutex_` (just before setting `output_in_flight_ = true` and unlocking), snapshot `const esp_ae_rate_cvt_handle_t ext_resampler = is_external ? external_output_resampler_.GetLocked() : nullptr;`.
   - Outside the lock (with `output_in_flight_ == true`), use `ext_resampler` when `ext_frame.sample_rate_hz != static_cast<uint32_t>(codec_->output_sample_rate())` (keeping defensive `ext_resampler == nullptr` log-and-drop).
   - `AudioOutputTask` remains the **sole** caller of `esp_ae_rate_cvt_process(ext_resampler, ...)`. Ordinary XiaoZhi playback (`!is_external`) is completely untouched.
6. **`AudioService::CancelExternalPlayback()` (`audio_service.cc:1344-1388`):**
   - Under `audio_queue_mutex_`, after clearing `ext->playback_queue` and waiting `audio_queue_cv_.wait(lock, [this]() { return !output_in_flight_; })`:
     ```cpp
     if (auto ext_resampler = external_output_resampler_.GetLocked(); ext_resampler != nullptr) {
         esp_ae_rate_cvt_reset(ext_resampler);
     }
     ```
   - Safe because `!output_in_flight_` guarantees `AudioOutputTask` is not processing `ext_resampler` and `audio_queue_mutex_` prevents new frames from entering output until reset completes. Does **not** close the resampler.
7. **`AudioService::ReleaseExternalAudioRoute()`:**
   - Unchanged; retains `external_output_resampler_` until `~AudioService()`.
8. **`AudioService::~AudioService()` (`audio_service.cc:30-58`):**
   - Sets `service_stopped_.store(true);`, locks `audio_queue_mutex_`, notifies `audio_queue_cv_`, waits for `!output_in_flight_`, detaches both slots via `ReleaseForDestructionLocked()`, releases `audio_queue_mutex_`, and destroys/closes both outside the lock (`DestroyDetached(to_free)` and `CloseDetached(resampler_to_close)`).

---

### 3.2 `AudioService` / Provider Shutdown Ordering & Caller-Quiescence Contract (ChatGPT Req. 3)

- **Firmware ownership & shutdown order (verified at `362a394`):**
  1. `AudioService` is a non-heap value member (`AudioService audio_service_;`) of the process-lifetime singleton `Application::GetInstance()` (`firmware/xiaozhi-esp32/main/application.h:162`).
  2. `start_xiaozhi_app()` (`firmware/main/hal/board/hal_bridge.cc:152`) calls `app.Run()`, which runs the main FreeRTOS event loop and never returns during normal operation.
  3. Any external provider (`GeminiLiveProvider` or future providers) that acquires an external audio route **must stop and join/quiesce its downlink/submitter tasks and release its route before `AudioService` destruction can begin** (standard C++ object-lifetime / caller-quiescence contract; `service_stopped_` does **not** and cannot substitute for caller quiescence against concurrent C++ object destruction).
  4. Once external submitters are quiesced, `~AudioService()` synchronizes against `AudioOutputTask` via `service_stopped_.store(true)` + `audio_queue_mutex_` + `audio_queue_cv_.wait(lock, !output_in_flight_)`, detaches `external_buffers_` and `external_output_resampler_` under the lock, and frees/closes both outside the lock.
- **Host test concurrency discipline:** Host tests explicitly verify post-stop rejection (`service_stopped_ == true` returns `kClosed` without opening) and concurrent submit/output/cancel/release safety, then **join all producer and consumer threads before object destruction** (caller-quiescence protocol — never UB racing a C++ destructor against a running member function).

---

### 3.3 `PR9-02` — Shorter `QubitoAIConfig` Lifetime in `start_xiaozhi_app()`

In `firmware/main/hal/board/hal_bridge.cc:114-153`:
- Extract a file-local helper `load_initial_service_mode_selection()` returning `{bool config_loaded; bool xiaozhi_selected;}`:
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
- `start_xiaozhi_app()` calls `const auto selection = load_initial_service_mode_selection();` before `app.SetExternalServiceMode(!selection.xiaozhi_selected)` and `app.Initialize()`, so `ai_config` and its owned `std::string` fields leave scope **before** `app.Initialize()` and `app.Run()`.
- Zero changes to `LoadQubitoAIConfig()`, `StartConfiguredAIService()`, NVS `config_v2` schema, provider selection, or unreadable-settings alert paths.

---

### 3.4 Runtime Heap Measurement Strategy

- **No pre-claimed byte savings:** Actual recovery is reported only after CoreS3 hardware measurement.
- **No permanent profiling code merged into `qubito-c1-provider-framework`:** Compare post-PR #9 cold boots on the **same provider setting** against `362a394` (`74,439 B` XiaoZhi; `74,327 B` Gemini) and Frozen B2 (`75,167 B` XiaoZhi) at `After board/audio init`, `Before AFE create`, `After AFE create`, and settled `idle`.
- **Fallback diagnostic protocol:** Only if post-PR #9 combined recovery at `2.8 s` is unexpectedly small (e.g., `< ~400 B`), run a separate, unmerged throwaway diagnostic branch to isolate per-site deltas.

---

## 4. Explicit Non-Goals (Strictly Out of Scope for PR #9)

- **Zero `firmware/sdkconfig.defaults` changes** (no `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` or other sdkconfig edits).
- **Zero `EspSsl` / `WebSocket` / DNS connect-timeout changes** (tracked separately as proposed PR #10).
- **Zero Gemini Live audio-breakup or caption-sync changes** (tracked separately under Work Item 2 + dedicated Gemini Audio & Caption Sync PR).
- **Zero `std::mutex` additions or removals** (`external_route_control_mutex_` and `input_resampler_mutex_` untouched).
- **Zero changes to Frozen B2, Pilot, NVS `config_v2` schema, XiaoZhi playback ordering, or Gemini route/generation/cancellation/PSRAM buffer semantics.**
- **No claim that PR #9 eliminates all `EspUdp errno=12` events.**

---

## 5. Verification & Acceptance Plan

### 5.1 Pre-Merge Host & CI Gates (Required Before Review / Merge)
1. **Host CMake/CTest (8/8 PASS):**
   - Extend `firmware/tests/external_audio_route_test.cpp` (explicitly noting the evidence boundary: host tests exercise `LazyExternalResamplerSlot` + `MockAudioRouteHarness`, not the compiled ESP-IDF `AudioService` TU) with:
     - `PR9-01`: Zero resampler open on XiaoZhi path and native-rate (24 kHz) external playback path; `supports_16k_playback` reflects capability before any open.
     - `PR9-02`: First eligible 16 kHz frame (when `native_rate == 24000`) opens resampler exactly once and outputs resampled frame.
     - `PR9-03`: Repeated 16 kHz frames and repeated `Acquire`/`Release` cycles (`lease=1..10`) reuse the single resampler (`open_calls == 1`, `close_calls == 0` until teardown).
     - `PR9-04`: Complete pre-open eligibility enforcement (stale lease, cancelled turn, duplicate/out-of-order sequence, full queue `kWouldBlock`, turn-transition `kWouldBlock`, post-stop `kClosed`) never opens resampler; simulated open failure fails closed (`kUnsupportedFormat`), mutates zero turn/sequence/queue state, and recovers cleanly once allocation succeeds.
     - `PR9-05`: `CancelExternalPlayback()` after 16 kHz frames calls `reset` (`reset_calls == 1`, `close_calls == 0`), does not close the resampler, and subsequent 16 kHz turn reuses the same handle (`open_calls == 1`).
     - `PR9-06`: Concurrent producer threads (mixed 24 kHz + 16 kHz + cancel) + consumer thread (`AudioOutputTask` model) + route release verify strictly serialized single open (`open_calls == 1`, `max_concurrent_opens == 1`), zero use-after-close, and clean caller-quiesced teardown (all threads joined before destruction; `close_calls == 1`).
2. **Local Sanitizers & Regression Suites:**
   - `external_audio_route_test` under **ASan + UBSan** (`-Wall -Wextra -Werror`) — clean.
   - `external_audio_route_test` under **TSan** (`5/5` consecutive runs) — clean.
   - `services/token-issuer` unit tests (`12/12` PASS; untouched).
   - Clean 4-patch apply from upstream `xiaozhi-esp32 v2.5.2` with `git diff --check` clean.
3. **CoreS3 ESP-IDF v6.1.1 CI Build (`qubito-c1-audio-service-build.yml`):**
   - All 4 patches apply cleanly; `static_assert(sizeof(AudioTask) == 28)` and `static_assert(sizeof(external_output_resampler_) == sizeof(esp_ae_rate_cvt_handle_t))` pass on `xtensa-esp32s3-elf-g++`.
   - Fail-closed ELF guard passes (`DRAM_DATA_BSS <= 77,200 B`, `Application::GetInstance()::instance <= 3,900 B`; expected exact `77,200 B` and `3,784 B`).
   - All 3 `sdkconfig` safety lines asserted verbatim (`CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, `# CONFIG_MBEDTLS_HARDWARE_AES is not set`).
   - Record exact PR head commit SHA, CI run URL, artifact ID, `stack-chan.bin` size & SHA-256, and ELF SHA-256.

### 5.2 Post-Merge Hardware Validation Gates (Separate Explicit Owner Approval Required)
Using the proven single-slot `ota_0`-only write procedure (keeping Frozen B2 verified untouched in `ota_1` via dual-slot SHA-256 readback; never `idf.py flash`):
1. **Same-Provider Cold-Boot Heap Checkpoints:**
   - **XiaoZhi cold boot:** Record `heap_init`, `After board/audio init` (compare against `362a394`'s `74,439 B` and Frozen B2's `75,167 B`), `Before AFE create` (`free/min/largest`), `After AFE create` (`free/min/largest`), and settled `idle`.
   - **Gemini cold boot:** Record `After board/audio init` (compare against `362a394`'s `74,327 B`).
   - Report actual measured recovery honestly.
2. **XiaoZhi Regression (First Gate — Scripted Comparison):**
   - Run **at least two scripted XiaoZhi runs** on PR #9 and compare `EspUdp errno=12` per listening minute, active listening/speaking `free sram`, `minimal sram`, and post-session idle recovery against Frozen B2 (`ota_1`) and `362a394`.
   - Confirm **zero** `"Lazily opened external PCM output resampler"` log lines, zero panics/reboots, and zero `esp-aes`/`esp-sha` errors.
3. **Gemini Live Regression (Second Gate — Same Build):**
   - Multi-session reuse (`lease=1`, `lease=2`, `lease=3`) confirming `0 B` new PSRAM allocation on reuse, **zero** `"Lazily opened external PCM output resampler"` log lines, and zero alignment/OOM errors.
   - At least 1 verified server-side barge-in (`barge >= 1`), clean teardown + post-idle recovery, internal `min` compared against `362a394`'s `10,108–11,320 B`, zero panics/AES/SHA errors.

---

## 6. Evidence & Authorization Boundary

- A green CI run is necessary for code review but does **not** authorize PR merge, firmware flashing, or device readiness.
- **Overall C1 device readiness remains WAIT.** Frozen B2 remains preserved untouched in `ota_1`.
