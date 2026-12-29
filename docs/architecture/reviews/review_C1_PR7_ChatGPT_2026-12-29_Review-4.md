# ChatGPT PR #7 Review 4 — Server-observed generation must not be rolled back

**Review date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — C1 stability and UX hardening](https://github.com/Ele423/StackChan/pull/7)  
**Exact head reviewed:** `40a38d17cb9fc3802fcb9d7ed09b260b3d0366d5`  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08`

## Disposition

**REQUEST CHANGES BEFORE MERGE.**

The two Review 3 changes are present: completion consumption is coordinated with the provider state transition under `tracker_mutex_`, and text-turn admission checks transport readiness before publishing a generation. The remaining issue is in the failed-send rollback path: a server-observed generation can still be rolled back because observation is not recorded as a commit condition in the cancellation tracker.

## 1. Required correction — never roll back a generation already observed from the server

Relevant implementation:

- `firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp`: `SendClientTextTurnSynchronized()` publishes the client generation under `tracker_mutex`, releases that mutex, and then calls `send_fn(gen_id)`.
- On send failure it reacquires `tracker_mutex`, calls `tracker.RollbackClientGeneration(rollback)`, ignores the returned boolean, and independently attempts `pipe->RollbackOpenedGeneration(gen_id, prev_opened)`.
- `GeminiTurnCancellationTracker::OnServerModelTurn()` accepts a model turn while the tracker is in `kOpen` and returns the active generation ID, but it does not record that the generation has now been observed by the server.
- `RollbackClientGeneration()` currently checks only generation identity and `kOpen` state. Therefore a server-observed generation remains eligible for rollback.
- `RollbackOpenedGeneration()` can also succeed for a server-observed `modelTurn` that has not yet produced decoded audio or a terminal event, because its guards only see the latest opened/decoded/completed generation state.

### Concrete interleaving

1. Generation A has a valid pending completion.
2. `SendClientTextTurnSynchronized()` allocates and publishes client generation B, then releases `tracker_mutex` and calls the transport send function.
3. Before `Send()` returns false, the receive path processes a server `modelTurn`. The tracker is already `kOpen`, so `OnServerModelTurn()` accepts the event as generation B. The pipeline records B as opened.
4. `Send()` returns false.
5. The rollback path reacquires `tracker_mutex`. `RollbackClientGeneration()` still succeeds because B remains the active `kOpen` generation; server observation did not change its rollback eligibility.
6. The pipeline rollback can also succeed if B has not yet produced decoded audio or completion.
7. The tracker and pipeline revert to A even though the server has demonstrably observed B.

This is not covered by the current `PR7-18k-2` test: its send callback observes B in the pipeline/tracker, but it does not concurrently inject a server `modelTurn` before returning failure.

### Required change

Represent client-generation admission and server observation as distinct lifecycle states (or an equivalent explicit commit marker). Once the receive path accepts a `modelTurn` for B, B must become non-rollbackable even if the local `Send()` call subsequently reports failure.

Make tracker and pipeline rollback one conditional transaction: only revert both when the same generation is still unobserved and both sides confirm that rollback is valid. Do not ignore the tracker's rollback result and then independently roll back the pipeline. If rollback cannot be proven safe, preserve the generation and route the resulting transport ambiguity through a documented fail-closed/recovery policy rather than reverting state underneath an observed server turn.

Add a deterministic regression test that forces this exact interleaving:

1. A is complete and has a pending completion.
2. B is published before `Send()`.
3. During the send callback, inject an accepted server `modelTurn` for B (including the no-audio case).
4. Make `Send()` return false.
5. Verify B remains represented consistently in tracker and pipeline, A's completion is not incorrectly restored/consumed as though B never existed, and subsequent B audio/terminal events are assigned and handled correctly.

Also retain the existing disconnected-socket and ordinary failed-send rollback tests, which cover the safe rollback cases where no server observation occurred.

## 2. Review 3 dispositions

The inspected implementation addresses the core Review 3 changes:

- `TryConsumeReplyPlaybackFinished()` holds `tracker_mutex_` while the pipeline atomically consumes a completed generation and while the provider callback performs the Speaking-to-Listening transition. This closes the previously identified gap between completion check and state transition, assuming all generation-open paths continue to use the same tracker mutex.
- `SendClientTextTurnSynchronized()` checks connectivity before allocating/publishing the client generation and publishes before invoking `Send()`, preserving response-ordering requirements.
- The failed-send rollback is conditional on generation identity, but is not yet conditional on absence of server observation; this is the remaining blocker described in §1.

## 3. CI and evidence boundary

The PR description reports CI run [#52446784498](https://github.com/Ele423/StackChan/actions/runs/52446784498) for exact head `40a38d17cb9fc3802fcb9d7ed09b260b3d0366d5`. The host CMake/CTest and ESP-IDF v6.1.1 CoreS3 build jobs passed.

The PR description reports local Ubuntu 24.04 results: CTest 7/7, ASan+UBSan 7/7, TSan 5/5, and token-issuer tests 12/12. These are owner-reported, not independently reproduced in this review.

The successful CI build establishes target compilation, not physical CoreS3 runtime validation. The PR description explicitly states this PR head has not undergone E4 hardware validation. The firmware-wide software-AES impact on XiaoZhi TLS and MQTT+UDP audio remains a required post-merge hardware regression check.

## 4. Authorization and readiness

- **PR #7:** do not merge until §1 is addressed and the resulting exact head is independently reviewed.
- **C1 device readiness:** remains **WAIT**.
- **Device operations:** this review does not authorize OTA boot-selection changes, flashing, or any device operation. Frozen B2 and existing recovery safeguards must remain protected.

No source files, PR branch, CI workflows, merge state, OTA selection, or device state were changed as part of this review.
