# Qubito C1 PR #8 Implementation & Verification Plan (For ChatGPT & Claude Review)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Target Base Branch:** `qubito-c1-provider-framework` @ `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (currently untouched)  
**Inputs Incorporated:**
- [`C1-post-E4-firmware-baseline.md`](../C1-post-E4-firmware-baseline.md) (Work Item 1 — Verified)
- [`C1-E4-XiaoZhi-regression-validation.md`](../C1-E4-XiaoZhi-regression-validation.md) (Work Item 3 Revision 3 at `f910c4e` — FAIL)
- [`review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-2.md`](review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-2.md) (`35938da`)
- [`review_C1_E4_XiaoZhi_ChatGPT_2026-12-29_Review-2.md`](review_C1_E4_XiaoZhi_ChatGPT_2026-12-29_Review-2.md) (`0c199a6`)

**Status & Authorization Boundary:** **Design Plan Only — Zero firmware code, PRs, commits on C1, OTA slot switches, flashing, or NVS changes have been made.** Implementation of PR #8 will begin only after owner authorization.

---

## 1. Objective & Reviewer Alignment Matrix

Both ChatGPT Review 2 and Claude Review 2 accepted Revision 3's byte-exact ELF attribution (`Application::GetInstance()::instance` grew `+2,360 B` from `3,712 B` in Frozen B2 `bce6eb1` to `6,072 B` in C1 `b055f40`, producing `+2,208 B` net static internal DRAM after `-148 B` saved by software AES) and converged on the exact same design refinements for PR #8:

| Reviewer Requirement | Source | PR #8 Plan Disposition |
|---|---|---|
| Allocate external-route buffers lazily once in PSRAM on first acquire; retain until `~AudioService()` (do **not** free on every release) | Claude §4.1, ChatGPT `E4-R2-5` | **Adopted** (§3) |
| Restore shared `AudioTask` to exact B2 layout; keep XiaoZhi playback byte-for-byte unchanged and preserve all external lease/generation/cancellation/resampling/drain semantics | Claude §4.2, ChatGPT `E4-R2-4` | **Adopted** (§4) |
| Provide exact ESP32-S3 target-ABI memory accounting before implementation; treat recovery as predicted until verified from post-PR #8 CoreS3 ELF | ChatGPT `E4-R2-6` | **Adopted** (§2) |
| Add CoreS3 CI regression guard on `Application::GetInstance()::instance` via `nm -S`, printing measured size and enforcing documented upper bound (`<= 3900 B`) | Claude §4.3, ChatGPT `E4-R2-7` | **Adopted** (§5) |
| Keep PR #8 strictly narrow (zero `sdkconfig.defaults`, AES, Wi-Fi/lwIP, Gemini prebuffer/priority, or UI changes) | Claude §4.4, ChatGPT `E4-R2-8` | **Adopted** (§6) |
| Explicitly state PR #8 targets the static `.bss` delta only and may not alone resolve `errno=12`; pre-agree follow-up path if `errno=12` persists | Claude §3, ChatGPT §4 | **Adopted** (§6.2) |
| Add host unit tests for buffer lifecycle, PSRAM alloc failure, repeated acquire/release, cancellation, generation invalidation, and destruction | ChatGPT §4 #1 | **Adopted** (§7) |
| Pre-hardware gate (host tests, CI build + guard, ELF/section diff vs. B2 & `b055f40`, unchanged `sdkconfig`, commit + SHA-256) before any separate flashing approval | Claude §5, ChatGPT §4 | **Adopted** (§8) |

---

## 2. Exact Target-ABI Memory Accounting (`ChatGPT E4-R2-6`)

All sizes below are calculated for the **32-bit Xtensa LX7 ABI** used by ESP-IDF v6.1.1 (`esp32s3`, `xtensa-esp32s3-elf-g++`): `sizeof(void*) = 4`, `sizeof(size_t) = 4`, `sizeof(std::vector<int16_t>) = 12` (three pointers, `alignof = 4`), `sizeof(enum AudioTaskType) = 4`, `sizeof(uint64_t) = 8` (`alignof = 8`), `sizeof(bool) = 1`, `sizeof(std::optional<T>) = align_up(sizeof(T) + 1, alignof(T))`.

*(Honesty boundary: These are exact target-ABI predictions. Final recovered bytes will be reported strictly from the post-PR #8 CoreS3 CI ELF via `readelf -S`, `idf.py size`, and `xtensa-esp32s3-elf-nm -S -C`.)*

### 2.1 Shared `AudioTask` (Before vs. After)

| Field | Before PR #8 (`b055f40`) | After PR #8 (Restored B2 Layout) |
|---|---|---|
| `AudioTaskType type` | offset `0` (`4 B`) | offset `0` (`4 B`) |
| `std::vector<int16_t> pcm` | offset `4..15` (`12 B`) | offset `4..15` (`12 B`) |
| `uint32_t timestamp` | offset `16..19` (`4 B`) | offset `16..19` (`4 B`) |
| `uint32_t playback_id` | offset `20..23` (`4 B`) | offset `20..23` (`4 B`) |
| `uint32_t media_position_ms` | offset `24..27` (`4 B`) | offset `24..27` (`4 B`) |
| `uint32_t external_route_lease` .. `external_sample_rate_hz` (6 × `uint32_t`) | offset `28..51` (`24 B`) | *(removed)* |
| Alignment padding for `uint64_t` | offset `52..55` (`4 B`) | *(removed)* |
| `uint64_t external_timestamp_us` | offset `56..63` (`8 B`) | *(removed)* |
| **`sizeof(AudioTask)` / `alignof`** | **`64 B` / `alignof = 8`** | **`28 B` / `alignof = 4`** (`-36 B`) |
| **`sizeof(std::optional<AudioTask>)`** | **`72 B`** (`64 + 1 + 7 pad`) | **`32 B`** (`28 + 1 + 3 pad`) (**`-40 B` / slot**) |

- Impact on existing XiaoZhi queues in `AudioService` (`MAX_ENCODE_TASKS_IN_QUEUE = 2`, `MAX_PLAYBACK_TASKS_IN_QUEUE = 2`):
  - `FixedQueue<AudioTask, 2>` shrinks from `2 × 72 + 12 (+ 4 pad) = 160 B` (`alignof = 8`) to `2 × 32 + 12 = 76 B` (`alignof = 4`), saving **`84 B` per queue** (`-168 B` across both queues, subject to surrounding member alignment).

### 2.2 External Route Frames & Queues (Moved Out of Internal `.bss` to PSRAM)

| Type | Layout (32-bit Xtensa) | `sizeof(T)` / `alignof` | `sizeof(std::optional<T>)` | `FixedQueue<T, N>` Size |
|---|---|---|---|---|
| `ExternalAudioFrame` | `4 × uint32_t` (`0..15`), `uint64_t monotonic_timestamp_us` (`16..23`), `bool aec_processed` + `3 B` pad (`24..27`), `std::vector<int16_t> pcm` (`28..39`) | `40 B` / `8` | `48 B` | `N = 20`: `20 × 48 + 12 + 4 pad` = **`976 B`** |
| `ExternalPlaybackFrame` *(new)* | `std::vector<int16_t> pcm` (`0..11`), `6 × uint32_t` (`route_lease`, `playback_generation`, `session_id`, `turn_id`, `sequence`, `sample_rate_hz`, `12..35`), `4 B` pad (`36..39`), `uint64_t timestamp_us` (`40..47`) | `48 B` / `8` | `56 B` | `N = 16`: `16 × 56 + 12 + 4 pad` = **`912 B`** |
| Old inline `FixedQueue<AudioTask, 16>` *(removed from `.bss`)* | `16 × 72 + 12 + 4 pad` | — | `72 B` | **`1,168 B`** *(was in internal `.bss`)* |

- **New `ExternalAudioRouteBuffers` struct (PSRAM-only, `0 B` in XiaoZhi mode):**
  - `FixedQueue<ExternalAudioFrame, MAX_EXTERNAL_CAPTURE_FRAMES> capture_queue` (`976 B`)
  - `FixedQueue<ExternalPlaybackFrame, MAX_EXTERNAL_PLAYBACK_FRAMES> playback_queue` (`912 B`)
  - **Total `sizeof(ExternalAudioRouteBuffers)` = `1,888 B`** (`~1.84 KiB` allocated in PSRAM on first external-route acquire, plus standard heap allocator header ~16 B in PSRAM).

### 2.3 Predicted `Application::GetInstance()::instance` & Static DRAM Impact

| Component of Change in `Application::GetInstance()::instance` | Predicted Internal `.bss` Delta |
|---|---|
| Remove inline `FixedQueue<ExternalAudioFrame, 20> external_capture_queue_` | **`-976 B`** |
| Remove inline `FixedQueue<AudioTask, 16> external_playback_queue_` | **`-1,168 B`** |
| Shrink existing `audio_encode_queue_` (`2`) + `audio_playback_queue_` (`2`) via restored `AudioTask` | **`-160 B` to `-168 B`** |
| Add `ExternalAudioRouteBuffers* external_buffers_` pointer (plus `0–4 B` member padding) | **`+4 B` to `+8 B`** |
| **Predicted net delta on `Application::GetInstance()::instance`** | **`~-2,296 B` to `-2,308 B`** (`6,072 B -> ~3,764–3,776 B`, vs. B2 `3,712 B`) |
| **Remaining C1 fields in `Application` + `AudioService`** (`external_route_control_mutex_`, `external_output_resampler_`, 11 route state fields, `Application` external action handler/flag) | **`~+52 B` to `+64 B`** above B2's `3,712 B` |
| **Predicted net static DRAM (`TOTAL_DRAM`) vs. Frozen B2 (`bce6eb1`)** | **`~-84 B` to `-96 B` (lower than B2)** after the `-148 B` already saved by `CONFIG_MBEDTLS_HARDWARE_AES=n` |

---

## 3. Lazy One-Time PSRAM Lifetime & Synchronization Design (`Claude §4.1` & `ChatGPT E4-R2-5`)

### 3.1 Lifetime Policy
- **Initialization:** `ExternalAudioRouteBuffers* external_buffers_ = nullptr;` inside `AudioService`. Zero PSRAM and zero internal DRAM beyond the 4-byte pointer are allocated on boot or during XiaoZhi operation.
- **Allocation (First Acquire Only):**
  - Inside `AcquireExternalAudioRoute()` (serialized by `external_route_control_mutex_`), before touching AFE/codec state or acquiring a lease:
    1. Check under `audio_queue_mutex_` whether `service_stopped_` is set, a lease is already active (`external_route_lease_ != 0`), or XiaoZhi queues are active; fail immediately if so.
    2. Check whether `external_buffers_ == nullptr` (under `audio_queue_mutex_`).
    3. If `nullptr`, release `audio_queue_mutex_` (never perform heap allocation while holding `audio_queue_mutex_`) and allocate `ExternalAudioRouteBuffers` via explicit PSRAM allocator:
       - On `ESP_PLATFORM`: `heap_caps_malloc(sizeof(ExternalAudioRouteBuffers), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` + placement `new (raw) ExternalAudioRouteBuffers()`.
       - On host builds (`#ifndef ESP_PLATFORM`): injectable/default allocator helper (`new (std::nothrow) ExternalAudioRouteBuffers()`) so unit tests can deterministically inject allocation failures.
    4. If allocation returns `nullptr`: log an error, return `false` **without** advancing `next_external_route_lease_`, **without** altering AFE/wake-word state, and leaving normal XiaoZhi operation 100% intact (fail-closed).
    5. Publish `external_buffers_ = allocated` under `audio_queue_mutex_` before setting `external_route_lease_`. Because `external_route_control_mutex_` serializes all `AcquireExternalAudioRoute()` calls, `external_buffers_` transitions `nullptr -> non-null` **at most once** during the service lifetime.
- **Route Release (`ReleaseExternalAudioRoute()`):**
  - Holds `external_route_control_mutex_`, clears `capture_queue` under `audio_queue_mutex_`, runs `CancelExternalPlayback()` (which clears `playback_queue` and waits for `!output_in_flight_`), increments `external_playback_generation_`, calls `ResetExternalRouteStateLocked()` (clearing both queues and resetting lease/turn/sequence/cancellation counters), clears event bits, and notifies `audio_queue_cv_`.
  - **Does NOT free `external_buffers_`.** Storage remains valid across repeated acquire/release cycles and route reacquisitions without allocator churn or wait-predicate races.
- **Destruction (`~AudioService()`):**
  - Ordering:
    1. Call `Stop()` (or ensure `service_stopped_` is true, external route state is reset, and waiters are woken via event bits + `audio_queue_cv_.notify_all()`).
    2. Wait under `audio_queue_mutex_` for `!output_in_flight_` if a playback task is still active (note: on CoreS3 `Application::GetInstance()` is a process-lifetime static never destroyed at runtime; in host tests tasks/users are stopped before destruction).
    3. Under `audio_queue_mutex_`, swap `ExternalAudioRouteBuffers* to_free = external_buffers_; external_buffers_ = nullptr;`.
    4. Outside `audio_queue_mutex_`, call `to_free->~ExternalAudioRouteBuffers()` and `heap_caps_free(to_free)` (or test allocator free).

### 3.2 Complete Audit of All Access Sites (`ChatGPT E4-R2-5 #1–#5`)

Every single access to `capture_queue` and `playback_queue` in `audio_service.cc` occurs strictly while holding `audio_queue_mutex_`, and **no reference, pointer, or span into `external_buffers_` ever escapes the lock scope**:

| # | Method in `audio_service.cc` | Lock Held | Access & Null-Safety Invariant |
|---|---|---|---|
| 1 | `PushExternalCapturedPcmLocked` | `audio_queue_mutex_` (caller) | Early return if `external_buffers_ == nullptr`; pushes by value into `external_buffers_->capture_queue`. |
| 2 | `ResetExternalRouteStateLocked` | `audio_queue_mutex_` (caller) | `if (external_buffers_ != nullptr)` clears both `capture_queue` and `playback_queue`; resets lease, session, capture/playback turn, sequence, cancellation floor, and cancel-all flag. |
| 3 | `AudioOutputTask` | `audio_queue_mutex_` | Wait predicate checks `(external_buffers_ != nullptr && !external_buffers_->playback_queue.empty())`; pops by `std::move` into a stack-local `ExternalPlaybackFrame` **before** unlocking `audio_queue_mutex_`. |
| 4 | `AcquireExternalAudioRoute` | `external_route_control_mutex_` + `audio_queue_mutex_` | Lazy one-time PSRAM allocation outside `audio_queue_mutex_`; publishes under `audio_queue_mutex_`; increments `next_external_route_lease_` and `external_playback_generation_`, calls `ResetExternalRouteStateLocked()` so any prior session's state is invalidated before new lease is returned. |
| 5 | `ReleaseExternalAudioRoute` | `external_route_control_mutex_` + `audio_queue_mutex_` | Clears `capture_queue` (if non-null), drains `CancelExternalPlayback()`, increments `external_playback_generation_`, calls `ResetExternalRouteStateLocked()`; retains `external_buffers_`. |
| 6 | `StartExternalCapture` | `external_route_control_mutex_` + `audio_queue_mutex_` | Validates active lease/session and `external_buffers_ != nullptr`; clears `capture_queue`, resets capture sequence & `external_cancel_all_`. |
| 7 | `StopExternalCapture` | `external_route_control_mutex_` + `audio_queue_mutex_` | Validates active lease/session; if `external_buffers_ != nullptr`, clears `capture_queue`; notifies `audio_queue_cv_`. |
| 8 | `PopExternalCapturedPcm` | `audio_queue_mutex_` | `ready` predicate checks `external_buffers_ == nullptr || !external_buffers_->capture_queue.empty()`; checks `external_buffers_ != nullptr && !capture_queue.empty()` after wait; moves `ExternalAudioFrame` out by value before unlock. |
| 9 | `SubmitExternalPcm` | `audio_queue_mutex_` | Rejects with `kStaleSession` if `external_buffers_ == nullptr` or lease/session/cancelled checks fail; checks `playback_queue.empty()` / `.full()` and pushes `ExternalPlaybackFrame` by value under lock. |
| 10 | `CancelExternalPlayback`, `IsIdle`, `IsPlaybackDrainedLocked` | `audio_queue_mutex_` | `CancelExternalPlayback` clears `playback_queue` (if non-null) and waits for `!output_in_flight_`; `IsIdle()` and `IsPlaybackDrainedLocked()` treat `external_buffers_ == nullptr` as empty (`true`). |

---

## 4. Shared `AudioTask` Restoration & `AudioOutputTask` Refactor (`Claude §4.2` & `ChatGPT E4-R2-4`)

To keep XiaoZhi's playback path byte-for-byte identical and `AudioOutputTask` clean and minimal:
1. Restore `struct AudioTask` in `audio_service.h` to its exact 5-field B2 definition (`type`, `pcm`, `timestamp`, `playback_id`, `media_position_ms`).
2. Add `struct ExternalPlaybackFrame` in `audio_service.h` carrying `pcm`, `route_lease`, `playback_generation`, `session_id`, `turn_id`, `sequence`, `sample_rate_hz`, `timestamp_us`.
3. In `AudioService::AudioOutputTask()`:
   - Under `audio_queue_mutex_`, wait for `!audio_playback_queue_.empty() || (external_buffers_ != nullptr && !external_buffers_->playback_queue.empty()) || service_stopped_.load()`.
   - Branch cleanly on whether an external frame is popped (`bool is_external = false; ExternalPlaybackFrame ext_frame; AudioTask task;`):
     - **External branch:** Pop `ext_frame` from `external_buffers_->playback_queue`, apply the **exact same** 7-part validity check (`route_lease`, `playback_generation`, `session_id`, `!external_cancel_all_`, `turn_id != 0`, `turn_id > external_cancelled_turn_id_`, and `external_playback_turn_id_ == 0 || turn_id == external_playback_turn_id_`). If stale/cancelled, run `MarkPlaybackDrainedLocked()` + notify and `continue`. Otherwise mark `output_in_flight_ = true`, unlock, resample 16 kHz -> native rate via `external_output_resampler_` when `ext_frame.sample_rate_hz != codec_->output_sample_rate()`, or call `codec_->OutputData(ext_frame.pcm)` directly.
     - **XiaoZhi branch:** Pop `task` from `audio_playback_queue_`, mark `output_in_flight_ = true`, unlock, invoke `callbacks_.on_playback_progress(task.playback_id, task.media_position_ms)` if set, and call `codec_->OutputData(task.pcm)` — **identical to B2**.
   - Common epilogue (identical for both): update `last_output_time_`, re-lock `audio_queue_mutex_`, clear `output_in_flight_ = false`, invoke `MarkPlaybackDrainedLocked()` and `callbacks_.on_playback_drained()` when drained.

---

## 5. CoreS3 CI Singleton-Size Regression Guard (`Claude §4.3` & `ChatGPT E4-R2-7`)

In `.github/workflows/qubito-c1-audio-service-build.yml` (inside `Clean ESP-IDF CoreS3 build`, immediately after `idf.py -B build-c1-audio -D IDF_TARGET=esp32s3 build`):

1. Run `idf.py -B build-c1-audio size` and print ELF `.dram0.data` / `.dram0.bss` section sizes (`xtensa-esp32s3-elf-readelf -S -W build-c1-audio/stack-chan.elf`).
2. Extract `Application::GetInstance()::instance` size via `xtensa-esp32s3-elf-nm -S -C --radix=d build-c1-audio/stack-chan.elf`:
   - Fail CI if the symbol is missing or cannot be parsed.
   - Emit the exact measured byte count in CI output (e.g. `Application::GetInstance()::instance size = <N> B (limit = 3900 B; B2 baseline = 3712 B)`).
   - Enforce **`size <= 3900 B`** (`3,712 B` verified Frozen B2 baseline + `~64 B` remaining C1 route-control/handler state + `~124 B` documented compiler/alignment tolerance — tight enough to immediately catch any accidental inline queue or large member regression).

---

## 6. Strict Non-Goals & Honest Scope Expectation

### 6.1 Out of Scope for PR #8 (`Claude §4.4` & `ChatGPT E4-R2-8`)
- **Zero `sdkconfig.defaults` edits:** `CONFIG_MBEDTLS_HARDWARE_AES=n` stays unchanged; `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` is **not** bundled.
- **Zero Gemini provider / downlink / prebuffer / task-priority / UI / avatar / motion edits.**
- **Zero changes to `external_output_resampler_`:** Note as an observation for future profiling that `AudioService::Initialize()` currently calls `esp_ae_rate_cvt_open()` eagerly when `codec->output_sample_rate() != 16000` (which runs on CoreS3 24 kHz even in XiaoZhi mode and may account for part of the unprofiled `~808 B` post-boot dynamic delta). Deferring any resampler lifecycle change keeps PR #8 strictly single-cause and zero-risk to `GetExternalAudioFormat()`.

### 6.2 Explicit Expectation on Hardware Outcome (`Claude §3` & `ChatGPT §4`)
- PR #8 recovers the **static `.bss` regression** (`~2.3 KB` in `Application::GetInstance()::instance`). It does **not** touch the `~808 B` dynamic post-boot delta, and Frozen B2 itself has no archived active multi-turn XiaoZhi log (`2,796 B` post-WakeNet watermark).
- Therefore, **PR #8 is necessary and the right first step, but may not alone eliminate `EspUdp errno=12` on hardware.**
- If the post-PR #8 hardware XiaoZhi run still observes `EspUdp errno=12`, the pre-agreed next steps (each as a separate, independently reviewed work item) are:
  1. Profile the remaining `~808 B` dynamic delta (starting with `external_output_resampler_` and small internal-heap C1 allocations at `2.8 s` / idle).
  2. Evaluate `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` in its own dedicated PR with full XiaoZhi and Gemini Live regressions.

---

## 7. Host Unit Test Plan (`ChatGPT §4 #1`)

Because `audio_service.cc` lives in the patched `xiaozhi-esp32` dependency (requiring ESP-IDF FreeRTOS/codec headers on target), we will extract the pure, header-only/platform-agnostic **external route buffer & state controller** (or test a clean `ExternalAudioRouteBufferSlot` helper used directly by `AudioService` and compiled identically on host and ESP32-S3) into `firmware/main/ai_service/` (or `audio_service`) and add a dedicated CTest target (`external_audio_route_test`) covering:

1. **Zero allocation on construction / XiaoZhi path:** Constructing and using non-external state never invokes the PSRAM allocator (`alloc_count == 0`, pointer stays `nullptr`).
2. **Lazy one-time allocation on first acquire:** First acquire invokes allocator exactly once with explicit PSRAM capability request; subsequent repeated acquire/release cycles (`10×`) reuse the same buffer (`alloc_count == 1`, `free_count == 0`).
3. **Allocation failure is fail-closed:** When allocator returns `nullptr`, acquire returns `false`, lease stays `0`, generation is unchanged, and a subsequent acquire succeeds once allocation is restored.
4. **Queue reset & generation invalidation across release/reacquisition:** Enqueued capture/playback frames are cleared on release; stale lease/session/generation/cancelled-turn frames are rejected after reacquisition.
5. **Cancellation & stale-frame rejection:** `CancelExternalPlayback` (turn-specific and `turn_id == 0` cancel-all) rejects late frames for cancelled generations while allowing newer generations.
6. **Destruction ordering:** Destructor invokes element destructors and frees the PSRAM block exactly once (`free_count == 1`, `ptr == nullptr`), and destroying without ever acquiring is a clean no-op (`free_count == 0`).
7. **Target-ABI `static_assert` sanity checks** (host + ESP32-S3 build): verify `AudioTask` carries no external route fields and `ExternalAudioRouteBuffers` is never embedded by value in `AudioService`.

All 7 existing CTest targets + the new target must pass cleanly (including ASan/UBSan/TSan where supported).

---

## 8. Pre-Merge & Post-Merge Validation Gates (`ChatGPT §4` & `Claude §5`)

### 8.1 Pre-Merge Gate (Required Before Any Merge or Flashing Discussion)
1. All host unit tests pass (existing 7/7 + new external route buffer lifecycle test).
2. ESP-IDF v6.1.1 CoreS3 CI build passes with:
   - Exact `Application::GetInstance()::instance` size printed and passing the `<= 3900 B` CI guard.
   - Exact ELF `.dram0.data`, `.dram0.bss`, and total static DRAM comparison against Frozen B2 (`bce6eb1`) and `b055f40`.
   - Verbatim effective `sdkconfig` assertions unchanged (`CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, `# CONFIG_MBEDTLS_HARDWARE_AES is not set`).
   - Exact PR head commit SHA, CI run URL, artifact ID, binary size, and firmware SHA-256 recorded.
3. Independent source review sign-off from ChatGPT and Claude confirming no task or callback can access freed or stale external-buffer storage.

### 8.2 Post-Merge Hardware Gate (Separate Explicit Owner Authorization Required)
1. Single-slot deployment to inactive `ota_0` only via verified `esptool write-flash 0x20000` + dual readback (`ota_0` = PR #8 SHA-256, `ota_1` = Frozen B2 `10aa7140...` untouched). Never use `idf.py flash` or CI's multi-partition `esptool` command.
2. **XiaoZhi first (10-turn controlled run):**
   - `10` completed voice turns;
   - **zero** `EspUdp errno=12`;
   - `free sram` during `listening` at or above `~8 KB` (plus record post-WakeNet `minimal sram` watermark and `largest` contiguous block at AFE create for comparison with B2's `2,796 B` / `2,944 B`);
   - zero panics, reboots, or `esp-aes`/`esp-sha` errors; settled post-session SRAM recovery.
3. **Gemini Live on the exact same build:**
   - Re-verify E4 checks (touch-to-wake + `Connecting` / `< 1.2 s` `Listening` grace, barge-in, captions, zero `esp-aes`/`esp-sha`, internal `min` no lower than `b055f40`'s `7,808 B`, plus record both `free` and `largest_int` across checkpoints).
   - Once XiaoZhi regression passes, proceed to Post-E4 Work Item 2 (10-turn Gemini audio breakup investigation) and Work Item 4 (60-minute endurance).
