# Qubito Phase C1 — PR #7 ChatGPT Review 1

- **Date:** 2026-12-28
- **PR:** [#7 — Stability and UX hardening](https://github.com/Ele423/StackChan/pull/7)
- **Branch:** `qubito-c1-pr7-stability-ux`
- **Base:** `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08`
- **Exact reviewed head:** `5d0a993c97b09d0d4753b4f0fde6f0676a84b22e`
- **CI:** [Run #52437316221](https://github.com/Ele423/StackChan/actions/runs/52437316221)
- **Review scope:** Read-only source, tests, handoff, and CI review. No repository or device changes made.

## 1. Disposition

**REQUEST CHANGES BEFORE MERGE.**

PR #7 addresses real issues found during the preceding CoreS3 E4 run, and its overall direction is reasonable. The software-AES configuration, lower provider task priorities, bounded prebuffer, touch-to-wake guard, and user-facing session-end classification are all relevant improvements.

However, the new prebuffer has a generation-boundary correctness defect: `turn_complete_pending_` is a single pipeline-wide boolean, while `FlushGeneration()` does not clear or associate it with the generation that completed. A completion signal from an interrupted/older reply can therefore release the next reply's prebuffer prematurely. This undermines one of the central playback-stability changes in this PR and should be fixed with a regression test before merge.

## 2. Blocking finding

### PR7-01 — Make turn-completion state generation-aware

**Severity:** High — merge blocker

In `gemini_downlink_pipeline.cpp`:

- `ShouldHoldForPrebufferLocked(front_gen)` treats the global `turn_complete_pending_` flag as sufficient to release whichever generation is currently at the front of the decoded queue.
- `SetTurnCompletePending(bool)` stores only a pipeline-wide boolean; it does not identify the generation whose `turnComplete` event was received.
- `FlushGeneration(cancelled_generation_id)` removes the cancelled generation's frames and resets its prebuffer waiting/released bookkeeping, but does not clear or invalidate `turn_complete_pending_`.
- `FlushAllAudio()` does clear the flag, which highlights the asymmetry with generation-scoped cancellation.

A problematic sequence is:

1. Generation A receives `turnComplete`, setting `turn_complete_pending_ = true`.
2. A's decoded frames have drained, but AudioService is still playing A, so the provider has not yet reached the playback-finished condition that clears the pending flag.
3. A is interrupted or cancelled; `FlushGeneration(A)` removes A's queued frames but leaves the global completion flag set.
4. Generation B starts and its first decoded frames enter the queue.
5. `ShouldHoldForPrebufferLocked(B)` sees the stale global flag and releases B immediately, even though B has not reached its own prebuffer threshold, timeout, capacity escape, newer-generation condition, or terminal event.

The same class of cross-generation contamination can occur whenever a completion marker outlives the generation to which it belongs.

**Required correction:**

- Associate pending turn completion with a generation ID, or otherwise guarantee that a completion signal can only release the matching generation.
- Ensure generation cancellation/flush invalidates completion state for the cancelled generation without accidentally clearing a newer generation's completion state.
- Preserve the intended immediate release for genuinely short replies when that reply's own `turnComplete` arrives.

**Required regression test:**

Add a deterministic pipeline test for this exact sequence:

1. Queue generation A frames and set A's turn-complete state.
2. Keep simulated AudioService playback active so A's completion remains pending.
3. Interrupt/cancel A and call `FlushGeneration(A)`.
4. Queue the first frame(s) for generation B.
5. Assert B remains held below its configured prebuffer threshold and before timeout/capacity escape.
6. Signal B's own completion (or reach another valid release condition) and assert only then that B is released.

The test should also assert that stale A completion cannot release B, and that B's own short-reply completion still releases promptly.

## 3. Additional clarification

### PR7-02 — Distinguish server setup completion from capture startup

**Severity:** Low — diagnostic accuracy

The reviewed provider code sets `setup_completed_` after `StartExternalCapture()` succeeds. These are two different milestones: Gemini's `setupComplete` event may have arrived even if local capture startup subsequently fails.

If capture startup fails after the server has completed setup, session-end classification can report `phase=pre-setup` even though the remote session reached post-setup.

Consider tracking the server's `setupComplete` event separately from successful local capture startup. Keep the phase label tied to the server protocol milestone, and report capture-start failure as its own cause if useful. This is a diagnostic refinement, not the merge blocker above.

## 4. Review of the other PR #7 changes

### 4.1 Software AES/GCM under PSRAM TLS

Disabling hardware AES/GCM is a plausible response to the observed internal DMA allocation failure under PSRAM-backed TLS buffers. The compile-time guard and generated application `sdkconfig` assertions are useful safeguards.

The remaining risk is runtime performance and side effects, not an obvious source-level blocker from this review. E4 should verify sustained TLS/WSS traffic and simultaneous audio capture/playback under software AES, watching CPU scheduling, uplink continuity, downlink stalls, and internal heap. Do not treat the prior hardware evidence at base commit `3027e0c` as validation of this configuration change.

### 4.2 Provider task priority

Reducing the Gemini tasks from priority 4 to 3 is a reasonable way to avoid competing directly with AudioService's priority-4 output task. Confirm on CoreS3 that this protects I2S playback without starving network receive, decode, or uplink work.

### 4.3 Turn-start prebuffer

The bounded prebuffer design has sensible escape conditions for threshold, timeout, capacity pressure, and a newer generation. The host tests cover ordinary threshold release, short replies, timeout, and constrained capacity.

The generation-boundary test described in PR7-01 is missing. Until completion state is generation-scoped, the existing prebuffer tests do not establish correct behavior across barge-in/turn transitions.

### 4.4 Touch-to-wake and session-end UX

The extracted decision helper is straightforward and its host tests cover the principal connecting/listening/speaking cases. The 1200 ms grace interval and nested caption scheduling still require physical event-loop and touch validation; host helper tests cannot prove the actual CoreS3 timing or UI ordering.

The session-end classifier is useful, but the setup-versus-capture milestone distinction in PR7-02 should be considered to keep phase telemetry truthful.

### 4.5 StackChan/XiaoZhi regression scope

The handoff reports no edits to the protected application, display, AudioService, Setup UI, XiaoZhi provider, or personality/motion paths. That is a good scope boundary. It does not replace a regression run on the actual device after a separately authorized deployment.

## 5. Verification and evidence boundary

The handoff and PR record report:

- GitHub Actions run `#52437316221`: host CTest **7/7 PASS** and ESP-IDF v6.1.1 CoreS3 firmware build **PASS**.
- Firmware artifact ID `18110107399`; reported binary SHA-256 `50bf1d1ad04f90ef60c795955cb456c99d8dadf785a3d0daa86c60e35d61c414`.
- Separately reported Ubuntu host verification: CTest 7/7, ASan/UBSan 7/7, TSan 5/5, and token-issuer tests 12/12.
- Physical CoreS3 E4 evidence belongs to the preceding base `3027e0c`, not PR #7's exact head.

The CI run establishes compilation and host-test results for the reported PR head; it does not establish PR #7 runtime behavior on the CoreS3. The separately reported local sanitizer results are recorded as handoff evidence, not as tests independently executed by this review.

PR #7 itself remains **not hardware-validated**. No flash, OTA boot-selection change, merge, or device operation is authorized by this review.

## 6. Required next step

Please correct PR7-01, add the generation-boundary regression test, and publish a new exact PR head with matching host tests and ESP-IDF CI. Then request a fresh independent review of that exact revision.

**Final disposition: REQUEST CHANGES BEFORE MERGE. PR #7 is not approved for merge at `5d0a993c`; C1 device readiness remains WAIT.**
