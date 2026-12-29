# Qubito Phase C1 — PR #7 ChatGPT Review 2

- **Date:** 2026-12-29
- **PR:** [#7 — Stability and UX hardening](https://github.com/Ele423/StackChan/pull/7)
- **Branch:** `qubito-c1-pr7-stability-ux`
- **Base:** `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08`
- **Exact reviewed head:** `08a46439319de723a9fbd2666de8154a77377572`
- **CI:** [Run #52441176046](https://github.com/Ele423/StackChan/actions/runs/52441176046)
- **Review scope:** Read-only source and test review of the exact PR head, plus CI provenance reported in the PR. No source or device changes made.

## 1. Disposition

**REQUEST CHANGES BEFORE MERGE.**

The PR7-01 and PR7-02 corrections from Review 1 are present in the reviewed source. Generation-scoped turn completion is implemented, cancellation invalidates completion for the cancelled generation, and the new tests cover both the with-flush and without-flush decoded-audio cases. Server `setupComplete` is also separated from local capture startup, with a distinct capture-start failure classification.

One related generation-boundary case remains: a new voice generation can open on `serverContent.modelTurn` before its first audio chunk arrives. The provider's generation tracker advances at that point, but the downlink pipeline is not notified until decoded audio is pushed. During that interval, `IsReplyPlaybackFinished()` can still consider the previous generation to be the latest decoded generation and accept its pending completion. This can cause an early Speaking-to-Listening transition while a newer generation has already opened.

This is a correctness gap in the same turn-boundary state machine and should be fixed before merge.

## 2. Blocking finding

### PR7-R2-01 — Publish model-generation opening to the downlink pipeline before audio arrives

**Severity:** High — merge blocker

The provider explicitly opens a voice generation on any `event.has_model_turn`, including a `modelTurn` event with no audio chunks yet. In the reviewed `processRawServerFrame()` path, this calls `cancellation_tracker_.OnServerModelTurn(..., gen_id)`. However, the pipeline learns about a generation only when `PushDecodedFramesWait(gen_id, ...)` is called for an audio chunk.

In `GeminiDownlinkPipeline::IsReplyPlaybackFinished()`, the guard added for PR7-01 compares `turn_complete_generation_id_` with `latest_decoded_generation_id_`. That comparison protects the case where generation B has already contributed decoded frames, but it does not protect the interval after B opens and before B's first audio frame is decoded.

A problematic sequence is:

1. Generation A has received `turnComplete`; A's decoded audio and raw inbox have drained.
2. AudioService is still playing A, so A's completion remains pending and `IsReplyPlaybackFinished(false)` is false.
3. The provider receives a new `serverContent.modelTurn` for generation B with no audio chunks yet. The cancellation tracker advances to B, but the pipeline's `latest_decoded_generation_id_` remains A.
4. AudioService reports idle before B's first audio chunk arrives.
5. The downlink loop calls `IsReplyPlaybackFinished(true)`. The queues are empty and A's completion ID still covers the pipeline's latest *decoded* generation, so the function can return true.
6. The provider clears the pending completion and schedules/sets Listening even though generation B has already opened.

The provider comment and tracker behavior make the no-audio modelTurn case an intentional protocol boundary, not an impossible state. Therefore, the pipeline's completion predicate must account for opened generations, not only generations that have already produced decoded audio.

**Required correction:**

- Publish the newly opened model generation to the downlink pipeline immediately when `OnServerModelTurn()` accepts it, independently of whether that event contains audio chunks.
- Track the latest opened/active generation separately from the latest decoded generation if those concepts serve different purposes.
- Make `IsReplyPlaybackFinished()` require the pending turn-completion generation to cover the latest opened generation, as well as the existing queue-empty and AudioService-idle conditions.
- Ensure stale/ignored modelTurn events during cancellation suppression do not advance the pipeline's active generation.
- Preserve explicit client-generation behavior and same-generation short-reply completion.

**Required regression test:**

Add a deterministic pipeline/provider-state test for the exact gap:

1. Generation A is opened, receives its own turn completion, and its decoded/raw queues drain.
2. Simulate AudioService still playing A; verify reply playback is not finished.
3. Open generation B through the modelTurn path, but do not enqueue any B audio yet.
4. Simulate AudioService becoming idle while B still has no audio chunks.
5. Assert `IsReplyPlaybackFinished(true)` remains false and the provider must not transition Speaking to Listening.
6. Enqueue B audio and verify normal prebuffer behavior.
7. Signal B's own `turnComplete`; after queues drain and AudioService becomes idle, assert normal completion succeeds.

The test should fail against the current reviewed implementation and pass only when the pipeline is informed of B's opening before B's first audio frame.

## 3. Review 1 remediation status

- **PR7-01, generation-scoped completion:** The implementation records `turn_complete_generation_id_`, checks the front decoded generation before prebuffer release, and invalidates completion when the corresponding generation is flushed. Tests `18g` and `18h` cover the Review 1 with-flush and decoded-audio/no-flush cases.
- **PR7-02, setup versus capture startup:** The provider marks server setup completion on the `setupComplete` event before starting local capture, and distinguishes `capture_start_failed` in session-end classification. Test `18f` covers the new reason.
- **Firmware-wide AES scope:** The PR description and work package now state that disabling hardware AES affects firmware-wide TLS and XiaoZhi/MQTT+UDP audio encryption, and require a XiaoZhi regression check during E4.

These are meaningful corrections. PR7-R2-01 is an additional uncovered interval in the same generation lifecycle, not a claim that the earlier fixes were absent.

## 4. Other reviewed changes and validation

The software-AES configuration, reduced Gemini task priorities, bounded prebuffer policy, touch-to-wake guard, and session-end UX remain directionally reasonable based on this source review. They still require actual CoreS3 runtime validation, including software-AES CPU cost, TLS/WSS stability, simultaneous uplink/downlink continuity, I2S scheduling, touch timing, and a live XiaoZhi voice regression.

The PR reports CI run [#52441176046](https://github.com/Ele423/StackChan/actions/runs/52441176046) as passing host CTest 7/7 and the ESP-IDF v6.1.1 CoreS3 build. The handoff/PR description additionally reports local ASan+UBSan 7/7, TSan 5/5, and token-issuer tests 12/12. Those local results are recorded as contributor-reported host evidence; they were not independently executed as part of this review.

PR #7 at `08a4643` is not hardware-validated. The earlier physical E4 evidence belongs to base `3027e0c`, not this PR head.

## 5. Required next step and authorization boundary

Please implement PR7-R2-01, add the modelTurn-before-first-audio regression test, and publish a new exact PR head with matching host tests and ESP-IDF CI. Then request another independent review of that exact revision.

**Final disposition: REQUEST CHANGES BEFORE MERGE at `08a46439319de723a9fbd2666de8154a77377572`. C1 device readiness remains WAIT.** This review does not authorize merging, OTA boot-selection changes, flashing, or any device operation.
