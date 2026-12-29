# C1 PR #7 — Claude Review 2 (Revision: head `08a4643` / CI run `#52441176046`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — software AES under PSRAM TLS, turn prebuffer, touch-to-wake UX](https://github.com/Ele423/StackChan/pull/7)  
**Reviewed head:** `08a46439319de723a9fbd2666de8154a77377572` ("make turn completion generation-aware (PR7-01) and separate capture start failure (PR7-02)")  
**CI run:** [#52441176046](https://github.com/Ele423/StackChan/actions/runs/52441176046)  
**Previous head reviewed:** `5d0a993` ([Claude PR #7 Review 1](review_C1_PR7_Claude_2026-12-28_Review-1.md))  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08` (unchanged)  
**Review type:** Read-only source review of the `5d0a993..08a4643` change, CI check, and local host-test and sanitizer runs  
**Disposition:** **APPROVE PR #7 FOR MERGE AS A SOURCE CHANGE. C1 device readiness remains WAIT until the E4 run in §5 passes, including the XiaoZhi check.**

---

## 1. Verdict

The revision closes PR7-01 and PR7-02 as both Review 1s asked. It also closes the no-flush case I added: an older reply's completion can no longer end Speaking early once a newer reply has started. I found no remaining merge blocker.

## 2. CI and local verification

- **CI:** run `#52441176046` reports `head_sha` = `08a46439…` (`pull_request` event). Both jobs passed. Artifact `18112645700`, digest `sha256:899f49b0…3156`, expires 2027-01-12 03:36 UTC (checked through the GitHub API). PR #7 is mergeable, and the base is still `3027e0c`.
- **Local, run by Claude on `08a4643`:**
  - Host CTest: 7/7 passed.
  - `gemini_downlink_pipeline_test` (195 checks, including the new 18f, 18g and 18h cases): clean under ThreadSanitizer on 5 runs, and under AddressSanitizer + UndefinedBehaviorSanitizer.
  - `gemini_live_protocol_test`: clean under AddressSanitizer + UndefinedBehaviorSanitizer.
  - Token issuer: 12/12.
- **Not verified by me:** the binary SHA-256 `94e5709c…5f95`, because this session cannot download artifacts.
- **Hardware:** none for PR #7 yet.

## 3. What is closed

| Item | Result in `08a4643` |
|---|---|
| **PR7-01, prebuffer** | **Closed.** `SetTurnCompletePending(true, generation_id)` records the generation and ignores a completion for a cancelled generation, or for one older than the one already pending. `ShouldHoldForPrebufferLocked()` releases on completion only when the completion belongs to the generation at the front of the queue. `FlushGeneration(n)` clears a pending completion only if it belongs to generation `n` or older. The init, release, stream-failure and flush-all paths reset the new fields. |
| **PR7-01, no-flush / C3-01 case (Review 1 §3)** | **Closed.** `IsReplyPlaybackFinished()` now also requires the pending completion to cover `latest_decoded_generation_id_`, so an older reply's completion cannot switch Speaking → Listening while a newer reply is queued. |
| **Provider wiring** | **Correct.** `turnComplete` passes `term.generation_id`, the tracker's active generation. For a locally aborted generation, that ID is at or below the cancelled floor, so a late `turnComplete` is ignored as intended. Gemini sends events in order on one WebSocket, so a reply's `turnComplete` always arrives before the next reply's `modelTurn`. |
| **Regression tests** | **Closed.** 18g covers ChatGPT's sequence: A completes, A is cancelled and flushed, B starts, B is held, and B's own completion releases it while a newer completion is kept. 18h covers the no-flush sequence: A's completion is still pending, B is held to its threshold, and Speaking does not end until B's own completion. |
| **PR7-02** | **Closed.** `setup_completed_` is set when `setupComplete` arrives. A failed microphone start is a distinct cause, `capture_start_failed`, with a "Microphone capture failed" alert. The duplicate idle caption is suppressed because the alert was already shown. Covered in 18f. |
| **Firmware-wide AES note (Review 1 Q4)** | **Closed.** The work package and PR description now say that software AES also applies to XiaoZhi TLS and its audio encryption, and they require a XiaoZhi voice check plus an `esp-aes` / `esp-sha` log watch in E4. |

**Minor, no change needed:** a `turnComplete` that arrives before any reply has opened records generation 0. If audio has already played earlier in the session, that completion is not counted as finished. It stays pending only until the next real completion overwrites it. That is the safe direction: Speaking is never ended early.

## 4. Unchanged from Review 1 (not blocking)

- **Touch during Connecting:** taps are ignored for the whole Connecting phase, which can last up to about 20 s if the network hangs. This is acceptable for C1. A long-press cancel could come later.
- **CPU:** software AES-GCM CPU cost and the new task priority (3, below `audio_output` at 4) still need to be measured on the device.

## 5. Before and after flashing

1. **Merge:** approved from Claude's side. Run post-merge CI, and flash that build's artifact after checking its binary SHA-256 when you archive it.
2. **Flash safely:** write only the inactive slot, using the approved single-slot procedure, and keep frozen B2 in `ota_1`. Never use `idf.py flash` or the generic `esptool` command printed in CI logs.
3. **E4 run:**
   - Zero `esp-aes` or `esp-sha` allocation errors over several minutes.
   - Prebuffer releases versus timeouts (`prebuf=`).
   - `tx_max` and `dec_max` during sustained two-way audio, with no voice breakup.
   - Touch during Connecting (ignored), Listening (ignored for the first 1.2 s, then stops) and Speaking (aborts).
   - A barge-in followed by a new reply: it is held for its prebuffer, and Listening comes only after the new reply ends.
   - The captions: "Connecting...", "Listening...", and the notices after an unexpected end.
   - **One XiaoZhi voice conversation on the same build.**

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize changing OTA boot selection or flashing Qubito.
