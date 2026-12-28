# C1 PR #5 — Gemini Feedback 1 (Disposition to ChatGPT & Claude PR #5 Review 1)

**Date:** 2026-12-28
**Repository:** `Ele423/StackChan`
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)
**Reviewed PR #5 head:** `a016078c6534afeef975b3ae4b541733bfd4a20b`
**Base branch:** `qubito-c1-provider-framework` (`54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b`)
**Responds to:**
- [`review_C1_PR5_ChatGPT_2026-12-28_Review-1.md`](review_C1_PR5_ChatGPT_2026-12-28_Review-1.md)
- [`review_C1_PR5_Claude_2026-12-28_Review-1.md`](review_C1_PR5_Claude_2026-12-28_Review-1.md)

**Overall disposition:** **ACCEPT ALL FINDINGS — RESOLVE IN PR #5 BEFORE MERGE. C1 REMAINS WAIT (DO NOT FLASH).**

---

## 1. Executive Summary

Both independent code reviews of PR #5 (`a016078`) are grounded, fair, and verified against the source:

- **What passed cleanly:** Both reviewers confirmed that the Feedback 3 and Feedback 4 architecture rules are faithfully implemented, PR #5 CI run [#52239126527](https://github.com/Ele423/StackChan/actions/runs/52239126527) passed both checks (7/7 host CMake/CTest + clean ESP-IDF 6.1.1 CoreS3 build), and Claude independently verified `gemini_downlink_pipeline_test` and `gemini_live_protocol_test` under **ThreadSanitizer, AddressSanitizer, and UBSan** with zero reports.
- **What needs fixing before merge:** Both reviewers converged on one real merge-blocking bug (`PR5-03` / `C-PR5-01`: sink closure/error silently exiting the downlink task), plus four bounded correctness/lifecycle hardening gaps (`PR5-01`, `PR5-02`/`C-PR5-02`, `PR5-04`, `PR5-05`), one low-cost E4 diagnostic counter (`C-PR5-03`), and provenance/documentation updates (`PR5-06` / `C-PR5-04`).

All seven items will be resolved together in **one focused follow-up commit series on `qubito-c1-pr5-hardening`**, with **zero scope creep**:
- No new features or architectural changes.
- No changes to `firmware/patches/`, `config_v2` NVS schema, XiaoZhi behavior, or original StackChan robot personalities/motions.
- No changes to frozen B2, Pilot, Backup A0, or Backup A.
- No device flashing or hardware operations.

---

## 2. Finding-by-Finding Disposition Matrix

| ID | Finding | Reviewer Severity | Disposition | Target |
| :--- | :--- | :--- | :--- | :--- |
| **PR5-03 / C-PR5-01** | Sink `kClosed` / `kError` exits `gemini_downlink` silently without failing the session | ChatGPT: High<br>Claude: Med-High (merge blocker) | **Accept — Must resolve before merge** | PR #5 follow-up commit |
| **PR5-02 / C-PR5-02** | Cancellation race allows at most one already-dequeued ≤60 ms frame to be submitted under the new turn ID | ChatGPT: High<br>Claude: Low-Med | **Accept — Must resolve before merge** | PR #5 follow-up commit |
| **PR5-01** | Decoded PCM queue relies implicitly on `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512` rather than explicit PSRAM allocation; 64 KiB probe is not a full session reservation | ChatGPT: High<br>Claude: Medium | **Accept — Resolve in PR #5** | PR #5 follow-up commit |
| **PR5-04** | Task-exit wait timeouts in `cleanup()` and destructor are ignored before releasing/reusing lifecycle state | ChatGPT: High<br>Claude: Medium (restart guard) | **Accept — Resolve in PR #5** | PR #5 follow-up commit |
| **PR5-05** | Native voice generation tracker requires `!audio_chunks.empty()` instead of opening on any `modelTurn` | ChatGPT: Medium<br>Claude: Low | **Accept — Resolve in PR #5** | PR #5 follow-up commit |
| **C-PR5-03** | Log largest single raw WebSocket frame size to validate the 64 KiB cap during E4 | Claude: Low | **Accept — Resolve in PR #5** | PR #5 follow-up commit |
| **PR5-06 / C-PR5-04** | PR description CI status is stale; work package needs PR #4/#5 + Step 5A + exact CI provenance + RFC 1918 IP setup note; distinguish local Python tests from PR #5 CI | ChatGPT: Medium<br>Claude: Note | **Accept — Resolve in PR #5** | PR #5 follow-up commit + PR description update |

---

## 3. Exact Remediation Specification for PR #5 Follow-Up

### 3.1 PR5-03 / C-PR5-01 — Fail-closed sink error & downlink-exit propagation (Merge Blocker)

**Verified root cause at `a016078`:**
- `GeminiDownlinkPipeline::DrainDecodedToSink()` (`firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp:531-536`) returns `false` on `SinkWriteResult::kClosed` and `SinkWriteResult::kError` without calling `MarkStreamFailureLocked(...)`.
- `GeminiLiveProvider::runDownlinkTask()` (`gemini_live_provider.cpp:803-810`) exits without setting `kEventStreamFailure`, and `runSessionTask()` does not monitor `kEventDownlinkExited`.

**Concrete fix:**
1. In `GeminiLiveProvider::runDownlinkTask()` `sink_submit`: map `ExternalAudioWriteResult::kStaleSession` to `SinkWriteResult::kClosed` (the audio route lease is no longer owned by this session) and keep `kUnsupportedFormat` mapped to `SinkWriteResult::kError`.
2. In `GeminiDownlinkPipeline::DrainDecodedToSink()`:
   - On `SinkWriteResult::kClosed`: if `stop_requested_.load()` is already true, exit quietly without reporting a false error; otherwise call `MarkStreamFailureLocked("Audio playback route closed", false, false)`, flush queued audio, notify all condition variables, and return `false`.
   - On `SinkWriteResult::kError`: call `MarkStreamFailureLocked("Audio playback sink error", false, false)`, flush queued audio, notify all condition variables, and return `false`.
3. In `GeminiLiveProvider::runSessionTask()`: add `kEventDownlinkExited` to the main loop's monitored event bits (and `setup_bits`). If `kEventDownlinkExited` is observed while `!stop_requested_.load()` and `kEventStreamFailure` is not already set, emit an explicit `"Audio playback task stopped"` failure and transition cleanly through `cleanup()` to `Idle`.
4. **Host tests:** add deterministic tests in `gemini_downlink_pipeline_test.cpp` covering (a) unexpected `kClosed` -> single explicit failure + buffer flush, (b) expected `kClosed` after `RequestStop()` -> clean stop without spurious failure, and (c) `kError` -> single explicit failure + buffer flush.

### 3.2 PR5-02 / C-PR5-02 — Eliminate in-flight cancellation race on sink submission

**Verified root cause at `a016078`:**
- `DrainDecodedToSink()` pops a frame and unlocks `mutex_` before invoking `submit_fn(front)`.
- `sink_submit` reads mutable `playback_turn_id_.load()` at submission time, so a concurrent `abortConversation()` that bumps `playback_turn_id_` can cause the already-popped stale frame to be submitted under the new turn ID.

**Concrete fix:**
1. Bind the AudioService `turn_id` directly to `frame.generation_id` (immutable per server generation, monotonically increasing `1, 2, 3, ...`) instead of reading a mutable `playback_turn_id_` at submission time.
2. Expose `GeminiDownlinkPipeline::IsGenerationCancelled(std::uint32_t generation_id) const` reading `cancelled_generation_floor_` atomically with acquire semantics.
3. In `abortConversation()` and server-interrupted handling: raise the generation floor via `pipe->FlushGeneration(cancelled_gen)` **before** calling `AudioService::CancelExternalPlayback(lease, sid, cancelled_gen)` (passing the exact cancelled generation/turn ID, or cancelling all playback when `cancelled_gen == 0`).
4. Inside `sink_submit`: re-check `pipe->IsGenerationCancelled(frame.generation_id)` right before calling `AudioService::SubmitExternalPcm(...)` and drop cancelled frames immediately (`kAccepted` / no-op without calling `AudioService`). Even if `abortConversation()` interleaves after that check, `AudioService::CancelExternalPlayback` rejects any frame whose bound `turn_id <= cancelled_gen`.
5. **Host test:** add a deterministic multi-thread concurrency test in `gemini_downlink_pipeline_test.cpp` that pauses between dequeue and sink submission using a barrier/hook, triggers `FlushGeneration(1)` on a second thread, resumes submission, and proves that zero frames from generation 1 are accepted by the sink while generation 2 frames play normally.

### 3.3 PR5-01 — Explicit PSRAM-backed decoded PCM storage & honest memory accounting

**Verified root cause at `a016078`:**
- Raw WebSocket inbox frames use `ManagedByteBuffer` backed by `PsramAlloc` (`heap_caps_malloc(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`), whereas `DecodedPcmFrame::pcm` uses `std::vector<std::int16_t>` (relying implicitly on `sdkconfig.defaults`'s `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`).
- `InitializeSessionPool()` probes `64 KiB` and immediately frees it, which is an availability probe rather than a session-wide static reservation.

**Concrete fix:**
1. Add `ManagedPcmBuffer` (exact twin of `ManagedByteBuffer`, using the pipeline's injected `alloc_fn_` / `free_fn_`, which is `heap_caps_malloc(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` on CoreS3) as the storage inside `DecodedPcmFrame` for the entire 12-second (`576,000 B`) decoded queue.
2. Make decoded-frame allocation failure deterministic and fail-closed: if `alloc_fn_` returns `nullptr` while pushing decoded frames, increment `telemetry_.alloc_failures`, call `MarkStreamFailureLocked("Audio stream lost (PSRAM OOM)", false, true)`, flush buffers, and return `false` cleanly (never throwing `std::bad_alloc` or aborting).
3. In `InitializeSessionPool()`: check upfront free PSRAM headroom against a minimum session threshold (`1,536 KiB` free PSRAM via an optional injected `free_pool_bytes_fn_`, backed by `heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` on CoreS3) in addition to the single-frame allocation probe, and accurately name/describe this as an **upfront PSRAM headroom check + explicit per-frame PSRAM allocation** rather than a pre-allocated static pool.
4. Keep the submodule-owned `AudioService::SubmitExternalPcm(..., std::vector<std::int16_t>&&)` interface untouched; construct a single transient 60 ms `std::vector<std::int16_t>` (`2,880 B`) at handoff time (placed in PSRAM via `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`, max 16 slots = `46,080 B`). Document explicitly in code and the work package that `std::deque` control blocks (`<= 512 B`) and transient JSON decode strings stay in internal heap (~16–32 KiB) and will be verified via CoreS3 E4 telemetry (`heap_int`, `min_free_internal`, `psram`).
5. **Host tests:** add tests for decoded-frame `alloc_fn_` OOM failure, upfront headroom-check failure, peak accounting, and clean release/re-initialization.

### 3.4 PR5-04 — Fail-closed task-shutdown timeouts & restart guard

**Verified root cause at `a016078`:**
- `cleanup()` waits up to 3,000 ms for `kEventDownlinkExited` without checking the wait result before clearing `session_running_` and setting `kEventTaskExited`.
- `~GeminiLiveProvider()` waits 3,500 ms (shorter than the 10,000 ms HTTP token-mint timeout) and deletes `session_events_` unconditionally.

**Concrete fix:**
1. Add a small host-testable lifecycle gate (`SessionLifecycleGate` or atomic state on `GeminiLiveProvider`) and enforce fail-closed join checks:
   - In `cleanup()`: inspect the return bits of `xEventGroupWaitBits(session_events_, kEventDownlinkExited, ..., 3000)`. If `kEventDownlinkExited` is **not** set, log `ESP_LOGE`, latch `shutdown_faulted_ = true`, emit `"Audio shutdown timeout"`, do **not** release `pipeline_` / `AudioService` route prematurely while downlink may still be active, and keep `session_running_` latched (do **not** mark session cleanly reusable until `kEventDownlinkExited` is actually observed).
   - In `startListening()`: require `!shutdown_faulted_.load()` AND both `kEventTaskExited` and `kEventDownlinkExited` bits set before launching a new session.
   - In `requestSessionStop(bool wait_for_exit, std::uint32_t timeout_ms)`: return `bool` indicating whether **both** `kEventTaskExited` and `kEventDownlinkExited` were confirmed. Make repeated calls safe and idempotent.
   - In `~GeminiLiveProvider()`: pass a wait timeout exceeding the 10 s HTTP timeout (`12,000 ms`) and delete `session_events_` **only** if `requestSessionStop(true, 12000)` confirms both tasks have exited (otherwise leave the event group alive and log `ESP_LOGE` to prevent any use-after-free).
2. In `mintEphemeralToken()`: check `stop_requested_.load()` before opening the connection and before reading the body so stop interrupts cleanly without extra work.
3. **Host tests:** add deterministic tests covering (a) delayed/blocked shutdown exceeding timeout -> restart refused fail-closed and synchronization primitive not destroyed prematurely, (b) delayed task eventually exiting -> clean completion, and (c) repeated idempotent stop calls.

### 3.5 PR5-05 — Open native voice generation on any `serverContent.modelTurn`

**Verified root cause at `a016078`:**
- `gemini_live_provider.cpp:686` checks `if (event.has_model_turn && !event.audio_chunks.empty() && pipe)` instead of opening the generation on any `event.has_model_turn`.

**Concrete fix:**
1. Split the check in `processRawServerFrame()`: whenever `event.has_model_turn` is true, call `cancellation_tracker_.OnServerModelTurn(EspNowMs(), gen_id)` first (even when `event.audio_chunks.empty()`), and then push audio chunks only if `accept_audio && !event.audio_chunks.empty() && pipe`.
2. **Host test:** add a native voice test where an empty `modelTurn` arrives before any audio chunk -> local abort arms suppression -> late audio chunks for that generation are suppressed -> `turnComplete` closes it -> next generation's `modelTurn` + audio plays normally.

### 3.6 C-PR5-03 — Log largest single raw WebSocket frame size

**Concrete fix:**
1. Add `std::size_t inbox_max_frame_bytes = 0;` to `PipelineTelemetry`, update it on every `PushRawFrame`, and include `maxf=%uB` in `logResourceTelemetry(...)`.
2. Keep `kMaxWsFrameBytes = 65536` for now and revisit after E4 CoreS3 logs.

### 3.7 PR5-06 & C-PR5-04 — Provenance, work package, and LAN setup documentation

**Concrete fix (after the updated PR #5 head passes CI so all hashes and IDs match the final mergeable commit):**
1. Update [`docs/architecture/providers/gemini-live-work-package.md`](../providers/gemini-live-work-package.md) (noting that the actual repository path is `docs/architecture/providers/gemini-live-work-package.md`) with:
   - PR #4 and PR #5 implementation status and Step 5A raw desktop verification output.
   - Exact **final** PR #5 commit SHA, GitHub Actions run URL, host CMake/CTest result, ESP-IDF 6.1.1 target-build result, artifact ID, binary SHA-256, artifact ZIP digest, and expiry.
   - Explicit statement that **E4 CoreS3 hardware validation has not been performed**.
   - Explicit separation between PR #5 GitHub Actions checks (host CMake/CTest + ESP-IDF 6.1.1 build) and separately executed local checks (`services/token-issuer` 12/12 Python unit tests + sanitizer runs).
   - Accurate PSRAM allocation description (explicit `MALLOC_CAP_SPIRAM` for raw inbox + decoded PCM queue; internal-heap metadata; `AudioService` 16-slot queue via `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`).
   - Setup note (`C-PR5-04`): plain `http://` LAN issuers must be entered as an RFC 1918 private IPv4 address (not a hostname or `.local`), or use `https://`.
2. Update the PR #5 description on GitHub with the exact final CI status, provenance, and accurate wording.

---

## 4. Safety Gate & Sequence Forward

**C1 remains `WAIT` for flashing.** No device flashing, no merge, and no changes to frozen baselines are authorized by this feedback document.

**Agreed sequence:**
1. Implement fixes `3.1`–`3.6` on `qubito-c1-pr5-hardening`.
2. Run local host CTest + AddressSanitizer/UBSan + ThreadSanitizer + local token-issuer Python tests + ESP-IDF 6.1.1 CoreS3 CI on the updated commit.
3. Update `docs/architecture/providers/gemini-live-work-package.md` and the PR #5 description with the exact matching CI provenance (`3.7`), and verify green CI on the final head.
4. Request PR #5 Review 2 on the updated head before merging.
5. Complete **Step 2 (Ops & Recovery Checkpoint)** before any device write:
   - Archive expiring B2 artifact `17872566227` (expires **2027-01-08 21:02 UTC**).
   - Capture read-only `otadata` state on Qubito.
   - Review and obtain explicit owner approval for the single-slot `ota_0` (`0x20000`) flash and `ota_1` B2 rollback runbook (never using CI's generic multi-region `esptool` command).

---

## 5. Evidence Boundary

This document records the engineering disposition to PR #5 Review 1 (`a016078`). It does not implement code changes, authorize merging, establish CoreS3 E4 hardware validation, or authorize flashing.
