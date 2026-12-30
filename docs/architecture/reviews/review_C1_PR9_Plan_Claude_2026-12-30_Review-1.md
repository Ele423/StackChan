# C1 PR #9 Implementation & Verification Plan — Claude Review 1

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Reviewed plan:** [`handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md`](handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md) (commit `eb0c765`)  
**Base:** `qubito-c1-provider-framework` at `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`  
**Review type:** Read-only review of the plan, checked against the applied audio-route patch (`audio_service.{h,cc}` as built from `362a394`'s four patches on xiaozhi-esp32 `v2.5.2`), `hal_bridge.cc` and the Gemini provider at `362a394`.  
**Disposition:** **APPROVE THE PLAN WITH THREE CHANGES (§4).**
- The 4-file scope and zero `sdkconfig` changes are right.
- I accept the first-16-kHz-frame trigger.
- The plan misses one place that uses the resampler: `CancelExternalPlayback()` resets it.
- It needs a one-line log when the resampler opens, so hardware runs can show it never opens.
- I suggest opening the resampler under `audio_queue_mutex_`, a one-time allocation, rather than detached. That removes most of the new race handling.

C1 device readiness: WAIT.

---

## 1. Verdict

The plan is well-scoped and follows the agreed direction: PR9-01 lazy resampler, PR9-02 shorter `QubitoAIConfig` lifetime, no `sdkconfig`, no permanent profiling code, and no byte savings claimed in advance. The measurement strategy, same-provider cold-boot checkpoints with an unmerged diagnostic as fallback, and the hardware gates match what both reviewers asked for. The changes below are small and can be folded in before coding starts.

## 2. Scope (4 files): confirmed

- `external_audio_route_buffers.h` gets the new slot helper.
- The audio-route patch gets PR9-01.
- `hal_bridge.cc` gets PR9-02.
- `external_audio_route_test.cpp` gets the tests.

That is the minimum set. `CMakeLists.txt` needs no change because the test target already exists. The non-goals list matches my earlier reviews: no `sdkconfig`, no connect-timeout work, no Gemini audio or caption work, no mutex changes.

**PR9-02 checks out against the source.** In `start_xiaozhi_app()` at `362a394`, `ai_config` is only read to compute `config_loaded` and `xiaozhi_selected`. `StartConfiguredAIService()` doesn't receive it. Moving the load into a helper that returns those two flags changes no behavior, and frees the strings before `app.Initialize()`, so the effect shows at the 2.8 s checkpoint.

## 3. PR9-01 trigger point: first 16 kHz frame accepted

I proposed opening at the first `AcquireExternalAudioRoute()`. ChatGPT proposed opening on the first frame that actually needs conversion. **I agree with the plan's choice of the first-frame trigger.** On CoreS3, Gemini plays at 24 kHz, the codec's native rate, so with this trigger neither XiaoZhi nor Gemini ever opens the resampler. That saves the memory in both modes, which my Acquire-time version did not.

**I also confirmed nothing depends on the eager handle as a capability flag.** The only consumer of `GetExternalAudioFormat()` in `firmware/main` is the Gemini provider, which reads `native_playback_sample_rate_hz` but not `supports_16k_playback`. So changing `supports_16k_playback` to "can attempt", as the plan proposes, is safe.

**One honest limit:** no current provider sends 16 kHz external PCM. The 16 kHz open-and-convert path will be covered by host tests only, not by any hardware run, which is already true of the existing eager path. That is acceptable, and it is a reason to keep that path as simple as possible (§4.3).

## 4. Requested changes

### 4.1 Include the resampler reset in `CancelExternalPlayback()` (missing from the plan)

The plan lists `Initialize()`, `GetExternalAudioFormat()`, `SubmitExternalPcm()`, `AudioOutputTask()`, `ReleaseExternalAudioRoute()` and `~AudioService()`. But `CancelExternalPlayback()` also uses the handle. After clearing the playback queue and waiting for `!output_in_flight_`, under `audio_queue_mutex_`, it calls `esp_ae_rate_cvt_reset(external_output_resampler_)` when the handle is non-null.

With the slot, that becomes `if (auto h = external_output_resampler_.GetLocked()) esp_ae_rate_cvt_reset(h);` under the same lock. It stays safe because the output task is not using the handle at that point. Please add it to §3.1 and to a host test (cancel after a 16 kHz frame resets without closing).

### 4.2 Log once when the resampler opens, and when an open fails

Add one `ESP_LOGI` when the resampler is opened (`16000 -> %lu Hz`) and keep the planned `ESP_LOGE` on failure. That is not profiling code. It lets the hardware gates *show* that XiaoZhi and 24 kHz Gemini never open it, instead of inferring that from memory figures. Add to §5.2 gate 3: "no resampler-open line in the Gemini or XiaoZhi logs".

### 4.3 Suggest opening under `audio_queue_mutex_` (simpler; recommended, not blocking)

The detached open → re-lock → adopt-once → stop check → close-redundant sequence copies PR #8's buffer pattern. PR #8 needed it for a ~1.9 KB PSRAM allocation on a path every Gemini session takes. Here the open happens at most once per boot, on a path no current provider uses. Opening the resampler while holding `audio_queue_mutex_`, after the stale-lease check, would mean:
- **no duplicate-open race**, because the second caller sees the handle under the lock (PR9-05's duplicate case disappears);
- **no stop race**, because `~AudioService()` takes the same lock (PR9-05's post-stop case disappears);
- **no unlock and relock in `SubmitExternalPcm()`**, and no re-validation after reacquiring.

The cost is holding the mutex once for the duration of `esp_ae_rate_cvt_open()`, a short allocation that doesn't call back into `AudioService`. The output task waits on that mutex briefly, once per boot at most.

If the detached design is kept, the plan as written is correct. In that case:
- keep PR9-05;
- make sure the "route released while opening" case returns `kStaleSession` and keeps the handle, as §3.1 says.

## 5. Locking, tests and gates

- **Locking contract:** correct as written.
  - The output task takes a snapshot of the handle under the lock.
  - The only `esp_ae_rate_cvt_process()` caller is the output task.
  - The only close is in `~AudioService()`, after `service_stopped_` is set and `!output_in_flight_`.
  - The stale-lease check before opening means an unleased caller can never cause an allocation.
- **`static_assert(sizeof(external_output_resampler_) == sizeof(void*))`:** good. It keeps `Application::GetInstance()::instance` at 3,784 B.
- **Host tests PR9-01 to PR9-06, with ASan+UBSan and TSan:** good, plus the cancel-reset case from §4.1. With §4.3, PR9-05 shrinks. Keep stating that the host tests cover the helper and the model harness, not the compiled `AudioService`.
- **CI gates:** good.
  - expected `DRAM_DATA_BSS` = 77,200 B and singleton = 3,784 B;
  - both static asserts;
  - the three `sdkconfig` lines;
  - provenance recorded.
- **Hardware gates:** good. They match my smoke-test Review 2.
  - same-provider cold boots against 74,439 B (XiaoZhi) and 74,327 B (Gemini), with B2's 75,167 B as reference;
  - at least two scripted XiaoZhi runs against B2, compared on `errno=12` per listening minute;
  - Gemini multi-session reuse plus a barge-in, with internal `min` compared with 10.1–11.3 KB;
  - add the "no resampler-open line" check from §4.2.
  - In Gemini mode, the cold-boot checkpoint should also improve, since the resampler is no longer opened at boot in either mode.

## 6. Status

- **PR #9 plan:** approved with changes §4.1 (required), §4.2 (required) and §4.3 (recommended).
- **Trigger point:** first 16 kHz frame needing conversion.
- **Implementation:** may start once the plan is updated, with Ele's go-ahead.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a read-only review of a plan and of source code. It authorizes no code change, merge, device operation, OTA slot change, flash or NVS change.
