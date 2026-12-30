# C1 PR #9 — Claude Code Review 1 (head `a201207` / CI run `#52837547438`)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#9 — lazy external output resampler and shorter boot config lifetime](https://github.com/Ele423/StackChan/pull/9) (`qubito-c1-pr9-preinit-sram-recovery` → `qubito-c1-provider-framework`)  
**Reviewed head:** `a201207624d2fde8a78d5ebeca17534e40fce230`  
**Base:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`  
**Plan:** [`handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md`](handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md), Revision 2 (`e8e0bef`)  
**Previous Claude review:** [PR #9 Plan Review 1](review_C1_PR9_Plan_Claude_2026-12-30_Review-1.md) (`1f0d692`)  
**Review type:** Read-only code review. All four xiaozhi-esp32 patches were applied to upstream `v2.5.2` at both `362a394` and `a201207`, and the resulting `audio_service.{h,cc}` compared. I also reviewed the `external_audio_route_buffers.h` and `hal_bridge.cc` diffs, ran local host tests and sanitizers, and read the CI job log.  
**Disposition:** **APPROVE PR #9 FOR MERGE AS A SOURCE CHANGE.** The code matches Plan Revision 2, both of my required plan changes are in, and CI is green on the exact head. C1 device readiness stays WAIT until the post-merge hardware gates (§6) pass.

---

## 1. Verdict

PR #9 is small and does what the locked plan says:
- the resampler is no longer opened at boot;
- it opens once, under `audio_queue_mutex_`, on the first eligible 16 kHz frame that needs conversion, and is kept until `~AudioService()`;
- `QubitoAIConfig` is freed before `app.Initialize()`.

Nothing else changes, so XiaoZhi's playback path and Gemini's 24 kHz path are unchanged. I found no merge blockers.

## 2. Plan items and my required changes

| Item | Result at `a201207` |
|---|---|
| **Scope: 4 files, no `sdkconfig` changes** | Met. The PR changes `external_audio_route_buffers.h`, the audio-route patch, `hal_bridge.cc` and `external_audio_route_test.cpp`. The `sdkconfig` defaults, the CI workflow and `CMakeLists.txt` are untouched. |
| **Eager open removed from `Initialize()`** | Met. `Initialize()` now has a comment where the open used to be. The old close in `~AudioService()`'s tail is moved into the locked teardown. |
| **Lazy open on the first eligible 16 kHz frame, under the lock** (my §4.3, adopted) | Met. `SubmitExternalPcm()` holds `audio_queue_mutex_` and runs every eligibility check first: stopped, route, lease, session, cancel, turn, sequence and queue space. It then calls `EnsureOpenLocked(16000, native_rate)` only when `sample_rate_hz == 16000 && native_rate != 16000`. Turn state is changed only after a successful open, so a failed open leaves the turn, sequence and queue untouched and returns `kUnsupportedFormat`. **24 kHz Gemini frames never reach the open.** |
| **`CancelExternalPlayback()` reset through the slot** (my §4.1, required) | Met. After the drain wait, the cancel path now calls `if (auto h = external_output_resampler_.GetLocked(); h != nullptr) esp_ae_rate_cvt_reset(h);` under the lock. Host test PR9-05 checks that a cancel resets without closing, and that a release (which cancels) also resets without closing. |
| **One log line on open and on failure** (my §4.2, required) | Met. `ESP_LOGI` "Lazily opened external PCM output resampler (16000 -> %lu Hz)" appears once, only when the handle is first created. `ESP_LOGE` with the error code appears on a failed open. |
| **Output task takes a snapshot of the handle under the lock** | Met. `ext_resampler` is read before `output_in_flight_ = true` and the unlock, and is used only outside the lock. The only close is in `~AudioService()`, after `service_stopped_` and `!output_in_flight_`. |
| **Capability-based `supports_16k_playback`** | Met. It is now `raw_native_rate > 0`. As I confirmed in the plan review, no caller reads this field today. |
| **Slot is handle-sized** | Met. `static_assert(sizeof(external_output_resampler_) == sizeof(esp_ae_rate_cvt_handle_t))` is in `audio_service.h`. The CoreS3 build passed, so it holds on the target. |
| **PR9-02: `QubitoAIConfig` freed before `app.Initialize()`** | Met. `load_initial_service_mode_selection()` returns only `config_loaded` and `xiaozhi_selected`. The two later uses read `selection.*`, and nothing captures the old locals. Behavior is unchanged. |

**One behavior check on the sequence logic.** The old code reset `external_last_playback_sequence_` to 0 on a turn change and then rejected `sequence <= 0`. The new code skips the sequence check on a turn change. Those are equivalent, because `sequence == 0` is already rejected earlier as `kStaleSession`.

## 3. Static figures (expected unchanged)

PR #9 changes runtime heap use only:
- the slot replaces a 4-byte handle with a 4-byte slot;
- `hal_bridge.cc` only changes when stack and heap memory is freed.

So `.dram0.data`, `.dram0.bss` and the singleton should not move. CI confirms this:

| Measure | `362a394` | PR #9 `a201207` |
|---|---|---|
| `DRAM_DATA_BSS` | 77,200 B | 77,200 B |
| `Application::GetInstance()::instance` | 3,784 B | 3,784 B |
| DIRAM used | 209,047 B | 209,047 B |

Any gain from PR #9 will only show on hardware, at the cold-boot checkpoint.

## 4. CI evidence (run `#52837547438`)

- `head_sha` = `a2012076…` (`pull_request` event). Both jobs succeeded, with host CTest 8/8. PR #9 is mergeable with no conflicts, and the base is `362a394`.
- The CoreS3 build log shows the three `sdkconfig` lines unchanged:
  - `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`
  - `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`
  - `# CONFIG_MBEDTLS_HARDWARE_AES is not set`
- The log shows no compiler warnings from `audio_service`, `hal_bridge` or the route header.
- Artifact `18277475909` (digest `sha256:9ccec509…8633`). Image size 3,879,216 B, `stack-chan.bin` SHA-256 `98a870f5…9527`, ELF SHA-256 `935d18c5…0b37`. These are read from the CI log; I did not download the binary.

## 5. Local verification (run by Claude on `a201207`)

- **Patches:** all four apply cleanly to upstream `v2.5.2`, and `git diff --check` is clean.
- **Host CTest:** 8/8 passed.
- **`external_audio_route_test`:** passes, including PR9-01 to PR9-06. It is clean under ThreadSanitizer (5 runs) and AddressSanitizer + UndefinedBehaviorSanitizer, built with `-Wall -Wextra -Werror`.
- **`gemini_downlink_pipeline_test`:** clean under ThreadSanitizer (5 runs) and AddressSanitizer + UndefinedBehaviorSanitizer.
- **Token issuer:** 12/12 on all 5 runs.
- **Boundary:** the host tests cover the slot helper and the mock harness, not the compiled `AudioService`. The 16 kHz open-and-convert path has no hardware coverage, because no current provider sends 16 kHz audio. Plan Revision 2 states this too.

**Minor, no change needed:** if opening keeps failing, every later 16 kHz frame retries the open and logs `ESP_LOGE` again. That is acceptable, since nothing sends 16 kHz today and it fails closed, but it would be noisy if it ever happened.

## 6. After merge (Ele's approval needed for device steps)

1. Run post-merge CI, and record the commit, run, artifact and binary SHA-256. Check the downloaded binary before writing.
2. Write `ota_0` only, using the approved single-slot procedure, with B2 kept in `ota_1` and both slots read back. Never use `idf.py flash`.
3. **Cold-boot checkpoints, comparing boots with the same provider setting.**
   - In XiaoZhi mode, "After board/audio init" against 74,439 B, with B2's 75,167 B as reference.
   - In Gemini mode, against 74,327 B.
   - Also record the before-AFE, after-AFE and idle values.
   - Record the actual recovery, whatever it is.
4. **No "Lazily opened external PCM output resampler" line** in any XiaoZhi or Gemini log.
5. **XiaoZhi:** at least two scripted runs, compared with Frozen B2 on `errno=12` per listening minute. Zero panics, zero AES/SHA errors.
6. **Gemini repeat smoke test:**
   - leases 1–3 with 0 B new PSRAM on reuse;
   - at least one barge-in;
   - a clean teardown;
   - internal `min` compared with `362a394`'s 10.1–11.3 KB.

## 7. Status

- **PR #9 source:** approved for merge at `a201207`.
- **CI `#52837547438`:** green, built from exactly that head.
- **Static figures:** unchanged, as expected.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize merging, flashing, OTA slot changes or NVS changes.
