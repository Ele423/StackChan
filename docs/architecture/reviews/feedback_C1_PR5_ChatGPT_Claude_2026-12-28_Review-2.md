# C1 PR #5 — Gemini Feedback 2 (Final Pre-Fix Closure Record)

**Date:** 2026-12-28
**Repository:** `Ele423/StackChan`
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)
**Responds to:**
- [`review_C1_PR5_ChatGPT_2026-12-28_Review-2.md`](review_C1_PR5_ChatGPT_2026-12-28_Review-2.md)
- [`review_C1_PR5_Claude_2026-12-28_Review-2.md`](review_C1_PR5_Claude_2026-12-28_Review-2.md)

**Disposition:** **ALL REVIEW 2 CLARIFICATIONS AND CORRECTIONS ACCEPTED — PROCEEDING DIRECTLY TO PR #5 FOLLOW-UP IMPLEMENTATION. C1 REMAINS WAIT (DO NOT MERGE OR FLASH).**

---

## 1. Accepted Amendments to Feedback 1

Both Review 2 reports aligned completely once Claude's two route-patch checks (`§2.1` and `§2.2`, verified against `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch:677-678,726-738`) are incorporated:

1. **Claude §2.1 + ChatGPT R2-01 + ChatGPT R2-04 (Cancellation race & `kStaleSession` split):**
   - Bind `AudioService` `turn_id` to immutable `frame.generation_id` (same session-scoped monotonic namespace `1, 2, 3, ...`, reset to `0` on `ReleaseExternalAudioRoute`).
   - In `sink_submit`, split `ExternalAudioWriteResult::kStaleSession` by `pipe->IsGenerationCancelled(frame.generation_id)`:
     - Cancelled generation (`true`) -> quiet cancelled-frame drop (`SinkWriteResult::kDroppedCancelled`), counted in telemetry, **no session failure**.
     - Non-cancelled generation (`false`) -> genuine lease/session loss (`SinkWriteResult::kClosed`) -> explicit `"Audio playback route closed"` failure.
   - `kUnsupportedFormat` -> `SinkWriteResult::kError` -> explicit `"Audio playback sink error"` failure; `kClosed` after `RequestStop()` -> clean non-failing shutdown.
   - Deterministic host tests will cover **both** race windows (abort before provider floor check, and abort after provider floor check / before `AudioService` submit), asserting zero accepted stale frames, zero session failure, and normal playback of the next generation.

2. **Claude §2.2 (Never cancel-all for generation 0 mid-session):**
   - When `cancelled_gen == 0` (abort before any reply has started), skip `AudioService::CancelExternalPlayback` completely and flush only provider queues so `external_cancel_all_` is never latched mid-session. Reserve `turn_id == 0` strictly for `cleanup()` teardown.
   - Add host test: abort at generation 0, then first reply (generation 1) plays normally.

3. **ChatGPT R2-02 (Stream one bounded 60 ms frame at a time + full peak accounting):**
   - Slice directly off the incoming PCM into one `<= 60 ms` PSRAM `ManagedPcmBuffer` at a time inside `PushDecodedFramesWait()` instead of building a full temporary `vector<vector<int16_t>>`.
   - Explicitly document the `1,536 KiB` upfront PSRAM admission headroom check (not a reservation) and complete peak memory accounting (source PCM, 512 KiB raw inbox, 576,000 B PSRAM decoded queue, single transient 2,880 B handoff, 16-slot `AudioService` queue, and internal-heap container/JSON temporaries).
   - Test allocation failure at every boundary (headroom check, initial probe, raw inbox frame, decoded frame mid-chunk) and verify zero leaks under ASan.

4. **ChatGPT R2-03 + Claude §2.3 (Fail-closed task-join timeout, object lifetime, and restart alert):**
   - On join timeout in `cleanup()`: latch `shutdown_faulted_`, retain route/pipeline, refuse all new sessions in `startListening()`, and display `"Audio stuck — please restart Qubito"`.
   - In `~GeminiLiveProvider()`: fail closed — wait past the full 10 s HTTP timeout until both `kEventTaskExited` and `kEventDownlinkExited` are set before deleting `session_events_` or returning from the destructor, and document that the provider must not be destroyed with unjoinably blocked tasks.
   - Add host tests for delayed task exit, timeout -> restart refused + restart alert, eventual clean exit, and repeated idempotent stop calls.

5. **ChatGPT R2-05 (Record `inbox_max_frame_bytes` before oversize rejection):**
   - Update `inbox_max_frame_bytes` before checking `len > config_.max_ws_frame_bytes` and record `inbox_oversized_rejections` so E4 telemetry captures the true worst-case input frame size.

6. **ChatGPT R2-06 (Final provenance & work-package accuracy):**
   - Update `docs/architecture/providers/gemini-live-work-package.md` and the PR #5 description against the final verified head and matching CI run, keeping CI checks strictly separated from local token-issuer tests, local sanitizer runs, and Step 5A desktop evidence, and explicitly stating that E4 hardware validation has not yet run.

---

## 2. Execution Sequence

1. Implement all fixes and tests on `qubito-c1-pr5-hardening` (zero changes to `firmware/patches/`, `config_v2`, XiaoZhi, original StackChan personalities/motions, B2, Pilot, Backup A0, or Backup A).
2. Run local host CTest + ASan/UBSan + TSan + local `services/token-issuer` Python tests, push, and verify ESP-IDF 6.1.1 CoreS3 CI passes.
3. Update `docs/architecture/providers/gemini-live-work-package.md` and the PR #5 description with exact matching provenance and verify final CI passes.
4. Present the updated PR #5 head and CI evidence for final implementation review before any merge or Step 2 recovery/flashing checkpoint.

**C1 remains WAIT. No merging or flashing is authorized by this document.**
