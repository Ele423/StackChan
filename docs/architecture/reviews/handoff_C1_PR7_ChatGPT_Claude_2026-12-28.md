# Qubito Phase C1 — PR #7 Independent Review Handoff (ChatGPT & Claude)

- **Date:** 2026-12-28
- **Target PR:** [Ele423/StackChan#7](https://github.com/Ele423/StackChan/pull/7) (`qubito-c1-pr7-stability-ux` -> `qubito-c1-provider-framework`)
- **Base Commit:** `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08` (merged PR #6)
- **Exact PR Head Commit:** `5d0a993c97b09d0d4753b4f0fde6f0676a84b22e` (`5d0a993`)
- **Commits on PR #7:**
  1. `b472556b2e0e033eab6c58796bde30382424eaf9` — `fix(c1): disable hardware AES DMA under PSRAM TLS, add turn prebuffer, and harden touch-to-wake UX (#7)`
  2. `5d0a993c97b09d0d4753b4f0fde6f0676a84b22e` — `ci(c1): inspect generated sdkconfig in firmware working directory`
- **Authorization Status:** **Review Only.** Do **not** merge PR #7, modify `otadata` boot selection, or flash Qubito until both ChatGPT and Claude complete independent reviews and explicit owner approval is granted. Frozen B2 remains untouched in `ota_1` (`0x510000`).

---

## 1. Hardware Evidence Driving PR #7 (`3027e0c` Physical CoreS3 E4 Validation)

Merged PR #6 (`3027e0c`, `stack-chan.bin` SHA-256 `a6ae90f4ffb991112b473ff312798dc4f405462458e885741686395a45b2b157`) was deployed safely to inactive `ota_0` (`0x20000`) with frozen B2 preserved in `ota_1` (`0x510000`) and validated on physical M5Stack CoreS3 hardware.

### What `3027e0c` Established on Physical Hardware
1. **PSRAM task stacks (`psram_stack=1`):**
   - `gemini_live` (`12 KiB` PSRAM stack): HWM **`8,244 B` free** (`4,044 B` peak used)
   - `gemini_downlink` (`8 KiB` PSRAM stack): HWM **`6,024 B` free** (`2,168 B` peak used)
2. **Direct CoreS3 TLS/WSS + `setupComplete`:**
   - Connected directly to pinned `v1beta` `BidiGenerateContentConstrained` (`models/gemini-live-1`) using a 1-use ephemeral token minted by the local LAN issuer.
   - `post_tls` internal SRAM: `15,819 B (min=14,852, largest=7,680)`.
3. **First live two-turn Gemini voice conversation (~30 s):**
   - Observed raw provider output metadata on hardware (**closes G-09 on CoreS3**): `mimeType=audio/pcm;rate=24000`, `rate=24000Hz`, first chunk `samples=1920` (80 ms).
   - Sustained 2 voice turns with zero drops, zero overflows, and zero playback stalls: `up=500(mute=0,fail=0)`, `cap_drop=0`, `dn_rx=30(sub=113,sup=0,cnd=0,badfmt=0)`, `inbox_pk=86,062 B (maxf=28,391 B, ovf=0, drop=0)`, `dec_pk=115,200 B (retry=4, stall=0, loss=0, sinkf=0)`, `turns=2`.
   - Active conversation memory steady: internal SRAM `21,411-23,163 B (min=12,168, largest=7,680)`, PSRAM `~7.49 MiB` (`7,850,720 B`) free.
4. **Clean `WithCaps` teardown:** Zero panics and zero `vTaskDeleteWithCaps(nullptr)` aborts across 10+ consecutive sessions; post-session idle internal SRAM held steady at `27.8-28.2 KiB` for 3 minutes.

### 4 Concrete Hardware Issues Discovered on `3027e0c` (Addressed by PR #7)
1. **Mid-session `esp-aes` DMA internal SRAM exhaustion:**
   - Observed live error chain: `E esp-aes: Failed to allocate memory` -> `esp-tls-mbedtls: write error :-0x0084` -> `EspSsl: SSL send failed: ret=-132, errno=11`.
   - Root cause: With `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` (TLS buffers in PSRAM), ESP32-S3 hardware AES DMA allocates temporary internal `MALLOC_CAP_DMA` bounce buffers that fail under CoreS3's `7,680 B` largest contiguous internal SRAM block.
2. **Touch-to-wake handshake self-cancellation (`bits=0x8`/`0x28` = `kEventStopRequested`):**
   - Cold token + TLS + `setupComplete` handshake takes ~3-4 s (> StackChan's 2 s touch debounce). Previously, `kToggleChat` called `stopListening()` while `connecting` (or immediately upon entering `listening`), silently cancelling the handshake on retry taps.
3. **Silent drops to `idle` & wiped ready captions:**
   - `Application::HandleStateChangedEvent()` cleared `"Connecting..."` immediately via `SetChatMessage("system", "")`; unexpected remote disconnects returned to `idle` with zero user-facing notice.
4. **Intermittent voice breaking during 24 kHz playback:**
   - Zero turn-start prebuffer ahead of bursty ~28 KB network frames (initial chunk was only 80 ms), plus `gemini_live`/`gemini_downlink` running at FreeRTOS priority `4` (tied with unpinned `AudioService` `audio_output` at priority `4`).

---

## 2. CI & Verification Provenance (Exact Head `5d0a993c97b09d0d4753b4f0fde6f0676a84b22e`)

- **GitHub Actions CI Run:** [#52437316221](https://github.com/Ele423/StackChan/actions/runs/52437316221) — **SUCCESS**
  - `Host unit tests (CMake / CTest)` (Job `162211506890`): **PASS (`7/7`, 100% tests passed)**
  - `Apply pinned patches and build CoreS3 firmware` (Job `162211506529`, ESP-IDF v6.1.1): **PASS**
- **Firmware Artifact (`qubito-c1-cores3-firmware`):**
  - **Artifact ID:** `18110107399` (`2,334,000` bytes ZIP, expires `2027-01-12T03:06:51Z`)
  - **Artifact ZIP Digest:** `sha256:737e246ebbf3667ada3133977e38edc22574a86bfc49030bea52ba08493bcebf`
  - **Binary Size (`stack-chan.bin`):** `3,878,832` bytes (`0x3b2fb0`, `0x13d050` bytes / **`25%` free** in `0x4f0000` app partition; `7,680` bytes smaller than PR #6 `3027e0c`)
  - **Binary SHA-256 (`stack-chan.bin`):** `50bf1d1ad04f90ef60c795955cb456c99d8dadf785a3d0daa86c60e35d61c414`
  - **Image Info:** Checksum `0x3d (valid)`, Validation hash `f418be59925be5ad06ff0add4dd8b0d425c6a9a48fbee980c541a15cf27d2b10 (valid)`, Compile time `Dec 29 2026 03:02:19`, ELF SHA-256 `c8add7a994496b52eaf362d69545b715cf8ae7400cc15a5b041642e382c59c41`
- **Separately Executed Local Verification (Ubuntu 24.04 devbox, commit `b472556` — identical C++/Python sources as `5d0a993`):**
  - Standard CTest: **7/7 PASS**
  - ASan + UBSan CTest: **7/7 PASS** (0 leaks, 0 UB)
  - TSan 5x stress (`gemini_downlink_pipeline_test`): **5/5 PASS**, 0 data races
  - `services/token-issuer` Python unit tests: **12/12 PASS**

---

## 3. Effective Generated `sdkconfig` Proof (Verbatim from CI Run `#52437316221`)

`.github/workflows/qubito-c1-audio-service-build.yml` now inspects the generated `firmware/sdkconfig` directly after `idf.py build` and asserts exact matches with `grep -Fx`:

```text
CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y
CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y
# CONFIG_MBEDTLS_HARDWARE_AES is not set
```

In addition, `firmware/main/ai_service/providers/gemini_live_provider.cpp` enforces compile-time preprocessor `#error` guards verifying:
- `CONFIG_SPIRAM == 1`
- `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM == 1`
- `!(CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC && CONFIG_MBEDTLS_HARDWARE_AES)`

*(Note: `CONFIG_MBEDTLS_HARDWARE_GCM` depends on `CONFIG_MBEDTLS_HARDWARE_AES` in ESP-IDF v6.1.1 Kconfig and is disabled automatically alongside `HARDWARE_AES`.)*

---

## 4. Surgical Scope (8 Files Changed)

Zero edits to `application.cc`, `stackchan_display.cc`, `audio_service.cc`, Setup UI, XiaoZhi provider, or StackChan display/avatar/servo/personality code:

- `firmware/sdkconfig.defaults` (+5 lines) — `CONFIG_MBEDTLS_HARDWARE_AES=n` and `CONFIG_MBEDTLS_HARDWARE_GCM=n`
- `.github/workflows/qubito-c1-audio-service-build.yml` (+5 lines) — verbatim `sdkconfig` printout + `grep -Fx` assertions
- `firmware/main/ai_service/providers/gemini_downlink_pipeline.h` (+62 lines) — prebuffer constants/config/telemetry, `ToggleChatPhase`/`ToggleChatDecision`/`EvaluateToggleChatAction`, `SessionEndInput`/`SessionEndClassification`/`ClassifySessionEndReason`
- `firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp` (+161 lines) — `ShouldHoldForPrebufferLocked`, prebuffer integration in `DrainDecodedToSink` & resets in init/failure/flush paths, `EvaluateToggleChatAction`, `ClassifySessionEndReason`
- `firmware/main/ai_service/providers/gemini_live_provider.h` (+8 lines) — `uplink_send_max_ms`, `downlink_parse_max_us`, `scheduleDeviceStateWithCaption`, touch/session-end atomics
- `firmware/main/ai_service/providers/gemini_live_provider.cpp` (+185/-28 lines) — hardware-AES compile guard, priority `4 -> 3` for `gemini_live`/`gemini_downlink`, `EvaluateToggleChatAction` wiring, nested `scheduleDeviceStateWithCaption`, `ClassifySessionEndReason` + `phase`/`cause` logging, prebuffer config, `tx_max`/`dec_max`/`prebuf` telemetry
- `firmware/tests/gemini_downlink_pipeline_test.cpp` (+240 lines) — Section 18 (`18a`-`18f`)
- `docs/architecture/providers/gemini-live-work-package.md` (+29/-1 lines) — honest `3027e0c` E4 evidence + PR #7 scope

---

## 5. Technical Design Details for Reviewer Audit

### 5.1 Software AES/GCM under PSRAM mbedTLS
- Disabling `CONFIG_MBEDTLS_HARDWARE_AES` and `CONFIG_MBEDTLS_HARDWARE_GCM` lets mbedTLS run AES-GCM directly in software on the PSRAM TLS buffers without allocating internal `MALLOC_CAP_DMA` bounce buffers.
- Expected trade-off for reviewers to check: modest CPU cost on Core 0 (`gemini_live` / `ssl_receive` at ~45-55 KB/s combined base64 audio traffic) in exchange for eliminating `esp-aes: Failed to allocate memory` (`-0x0084`) under CoreS3's `7,680 B` internal SRAM largest block.

### 5.2 Turn-Start Jitter Prebuffer & Task Priority
- **Prebuffer (`GeminiDownlinkPipeline::ShouldHoldForPrebufferLocked`):**
  - Configured by `GeminiLiveProvider` to `prebuffer_frames = 4` (`4 x 60 ms = 240 ms`) and `prebuffer_max_wait_ms = 300` ms (default `0` in `PipelineConfig` so existing unit tests without prebuffer keep exact behavior).
  - Releases the generation immediately upon ANY of 5 conditions:
    1. `gen_frames >= prebuffer_frames` (4 frames buffered for `front_gen`)
    2. `turn_complete_pending_` (short replies flush immediately with 0 wait)
    3. `has_newer_gen` (a newer generation is already queued behind `front_gen`)
    4. `near_capacity` (`decoded_queue_bytes_ + probe_bytes > config_.max_decoded_bytes`, preventing any deadlock in `PushDecodedFramesWait`)
    5. `timed_out` (`now_ms - prebuffer_started_ms_ >= prebuffer_max_wait_ms`, bounded at 300 ms; uses `prebuffer_waiting_generation_ != front_gen` rather than `started_ms == 0` so `t=0` clocks work cleanly)
  - Does not trip the 2 s playback stall watchdog (`stall_started_ms_ = 0` while holding).
  - Cleared cleanly on `InitializeSessionPool()`, `ReleaseSessionPool()`, `MarkStreamFailureLocked()`, `FlushAllAudio()`, and selectively on `FlushGeneration(cancelled_generation_id)`.
- **Task Priority:**
  - `kSessionTaskPriority` and `kDownlinkTaskPriority` lowered from `4 -> 3` (still pinned to Core 0).
  - `AudioService`'s `audio_output` remains untouched at priority `4` (unpinned), so I2S speaker output can always preempt Gemini JSON/base64/TLS work without touching `audio_service.cc` or XiaoZhi.

### 5.3 Deterministic Touch-to-Wake & Nested Caption Scheduling
- **`EvaluateToggleChatAction`:**
  - `!session_running` -> `kStartSession`
  - `kConnecting` or `kIdle` while `session_running` (closes the 1 ms startup window) -> `kIgnoreWhileConnecting`
  - `kSpeaking` -> `kAbortSpeaking` (always immediate, even inside grace window)
  - `kListening` within `1200 ms` of `listening_started_ms_` -> `kIgnoreDuringListeningGrace`
  - `kListening` at `>= 1200 ms` -> `kStopSession`
- **Nested `app_->Schedule` (`scheduleDeviceStateWithCaption`):**
  - `Application::Run()` processes `MAIN_EVENT_STATE_CHANGED` (line 212) strictly before `MAIN_EVENT_SCHEDULE` (line 266).
  - Outer `Schedule` calls `SetDeviceState(target_state)` (setting `MAIN_EVENT_STATE_CHANGED`) and enqueues an inner `Schedule` (setting `MAIN_EVENT_SCHEDULE`).
  - On the next event-loop iteration, `HandleStateChangedEvent()` runs first (clearing old chat messages), then the inner `Schedule` checks `if (app->GetDeviceState() == target_state)` and sets the caption (`"Connecting..."`, `"Listening..."`, or unexpected-disconnect idle notice) with zero edits to `application.cc` or `stackchan_display.cc`.
- **`ClassifySessionEndReason`:**
  - Snapshots `end_bits = xEventGroupGetBits(session_events_)` and `had_stream_failure` at the very top of `cleanup()` **before** setting `stop_requested_` or calling `ws->Close()`, and gates `downlink_exited_unexpectedly` on a local `downlink_started` flag (so pre-downlink failures never read the constructor's initial `kEventDownlinkExited` bit).
  - Marks `user_stop_requested_` in both `stopListening()` and `disconnect()` so intentional stops return cleanly to idle with `user_notice = nullptr`, while unexpected remote WS disconnect (`"Connection lost - tap to retry"`), `goAway` (`"Session ended - tap to talk"`), Wi-Fi loss (`"Wi-Fi disconnected"`), or stream failures surface plain-ASCII (LVGL Montserrat-safe) notices unless a specific `Alert` was already shown (`alert_shown_this_session_`).

---

## 6. Evidence Boundary & Review Questions

### Honest Distinction Between Evidence Levels
1. **Host-simulated unit & sanitizer tests (`7/7` CTest, `7/7` ASan/UBSan, `5/5` TSan, `12/12` token issuer):** Prove pure logic, prebuffer/toggle/end-reason state machines, and host-thread data-race freedom — **not** ESP32-S3 hardware timing or audio quality.
2. **Target CI build (Run `#52437316221`):** Proves ESP-IDF v6.1.1 compilation, linking, `#error` guards, effective `sdkconfig`, and image metadata — **not** runtime behavior.
3. **Physical CoreS3 hardware validation (E4):** `3027e0c` established PSRAM stacks + 2-turn live audio and exposed the 4 bugs above; **PR #7 (`5d0a993`) has NOT been flashed or tested on Qubito yet.**

### Suggested Focus Areas for Independent Review (ChatGPT & Claude)
1. **Software AES/GCM (`CONFIG_MBEDTLS_HARDWARE_AES=n`):** Any subtle interaction with ESP-IDF v6.1.1 Wi-Fi WPA2/CCMP, OTA/hash validation, or Core 0 CPU budget under sustained 24 kHz downlink + 16 kHz uplink?
2. **Prebuffer edge cases (`ShouldHoldForPrebufferLocked` & `runDownlinkTask`):** Any edge case where `turnComplete` arrives across generation boundaries, where `drain_all=false` pacing delays release, or where `FlushGeneration` races with `prebuffer_released_generation_`?
3. **Touch-to-wake & `cleanup()` event ordering:** Any race in `EvaluateToggleChatAction`, `downlink_started` / `end_bits` snapshotting, `alert_shown_this_session_` suppression, or nested `scheduleDeviceStateWithCaption`?
4. **XiaoZhi / StackChan regression isolation:** Confirm zero unintended impact on XiaoZhi mode, `AudioService`, display, or original StackChan behavior.
