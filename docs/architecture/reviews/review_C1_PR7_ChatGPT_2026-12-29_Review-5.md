# ChatGPT PR #7 Review 5 — Voice-only scope closes the client-generation rollback race

**Review date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — C1 stability and UX hardening](https://github.com/Ele423/StackChan/pull/7)  
**Exact head reviewed:** `da592126c53a6e94141187817309276790ac98bd`  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08`

## Disposition

**APPROVE PR #7 FOR MERGE AS A SOURCE CHANGE.**

The latest revision adopts the simplest safe resolution to Review 4: Phase C1 is explicitly voice-only, so client-originated text turns are not admitted. The unused send/rollback path has been removed rather than made more complicated. This removes the failed-send/server-observation race from the C1 runtime scope while preserving the generation-aware handling required for native voice responses.

This approval is limited to the source change at the exact head above. It is not approval to flash Qubito or a claim that this revision has passed physical CoreS3 E4 validation.

## 1. Review 4 finding — closed

At the prior head, `40a38d17`, a client generation could be published before `Send()`; a server `modelTurn` could then be accepted for that generation before `Send()` returned failure. Because server observation was not a rollback barrier, the tracker and pipeline could potentially revert state after the server had already observed the generation.

The current head removes that path:

- `GeminiLiveProvider::sendText()` returns `AIServiceResult::Unsupported` in Phase C1 and does not publish a client generation.
- `GeminiLiveProvider::capabilities()` now reports `text_input = false`, consistent with the runtime behavior.
- `ClientGenerationRollback`, `RollbackClientGeneration()`, `RollbackOpenedGeneration()`, and `SendClientTextTurnSynchronized()` have been removed.
- The replacement C1 admission helper rejects the operation without mutating tracker or pipeline state.
- Test `PR7-18k` checks that disabled text-turn admission leaves the active generation and A's pending completion unchanged, after which A can still be consumed normally.

This is a sound scope decision for the stated C1 objective: a working native Gemini Live voice provider. Text-input support can be reintroduced in a later phase with a complete generation-admission/observation protocol and corresponding tests; it should not be kept partially active in C1.

## 2. Previously identified generation and completion issues — retained fixes

The prior Review 1–3 corrections remain present in the reviewed source:

- Turn completion is generation-scoped; stale completion from an older or cancelled generation cannot release a newer generation's prebuffer.
- Server `setupComplete` is distinguished from local capture-start failure.
- Accepted `serverContent.modelTurn` advances the pipeline's opened-generation watermark even when no audio chunk is present yet.
- Completion consumption and the Speaking-to-Listening state transition are coordinated under `tracker_mutex_`, preventing a newer accepted server generation from interleaving between the completion check and state transition.
- Test `PR7-18j` exercises the completion-consume versus generation-open race, including a 50-iteration host-thread stress test.
- Test `PR7-18k` covers the new voice-only text-input boundary.

The lock coordination remains dependent on every future generation-open path using the same tracker mutex. That requirement should remain documented if client text turns or another generation source is added later.

## 3. Other PR #7 scope and implementation checks

The reviewed PR continues to include the hardware-driven changes from the earlier reviews:

- Hardware AES/GCM acceleration is disabled in the firmware-wide `sdkconfig.defaults` configuration to avoid the observed internal DMA allocation failure with PSRAM-backed mbedTLS buffers. The generated CoreS3 CI configuration explicitly verifies `CONFIG_MBEDTLS_HARDWARE_AES` is unset.
- Gemini task priorities are reduced below AudioService's audio-output task priority.
- Generation-aware downlink prebuffering and completion logic remain in place.
- Touch-to-wake handling distinguishes connection-in-progress, the post-listening grace interval, and immediate speaking interruption.
- Server `setupComplete` and local capture startup are tracked as distinct events; unexpected session endings have explicit classifications and user-facing notices.
- The changes do not modify `application.cc`, `stackchan_display.cc`, `audio_service.cc`, the XiaoZhi provider, or StackChan display/personality code.

The firmware-wide AES configuration change is not isolated to Gemini: XiaoZhi TLS and MQTT/UDP audio encryption are also affected. The post-merge E4 plan must retain the live XiaoZhi voice regression check and watch for AES/SHA allocation or crypto errors. This is a hardware-validation gate, not a reason to reject the source change.

One small maintainability note, not a merge blocker: `AdmitC1ClientTextTurn()` is currently a no-op that always returns false and accepts unused tracker/pipeline/mutex parameters. A future cleanup could replace it with a simpler explicit unsupported path, or retain it only if the helper is intentionally serving as a named Phase C1 admission boundary. The present behavior is clear and safe.

## 4. CI and evidence boundary

The PR description reports CI run [#52449486823](https://github.com/Ele423/StackChan/actions/runs/52449486823) for exact head `da592126c53a6e94141187817309276790ac98bd`:

- Host CMake/CTest: **PASS (7/7)**.
- ESP-IDF v6.1.1 CoreS3 target build: **PASS**.
- Generated `sdkconfig` assertions: **PASS**, including external task-stack support, mbedTLS external-memory allocation, and hardware AES disabled.
- Firmware artifact upload: **PASS**.

The PR description also reports local CTest 7/7, ASan+UBSan 7/7, TSan 5/5, and token-issuer tests 12/12. These local results are owner-reported and were not independently reproduced in this review.

The CI build establishes host-test and target-compilation evidence only. It does not establish physical CoreS3 runtime behavior. The exact `da59212` head remains unvalidated on Qubito hardware; the PR description correctly keeps all device-verified capability flags false and release readiness Not Ready.

## 5. Authorization and readiness

- **PR #7:** approve for merge as a source change at exact head `da592126c53a6e94141187817309276790ac98bd`.
- **C1 device readiness:** remains **WAIT** until post-merge E4 validation is completed.
- **Required E4 coverage:** live Gemini voice turns and playback stability; interruption/barge-in; touch-to-wake and session-end UX; route/network-loss recovery; memory/stack telemetry; and live XiaoZhi regression under the firmware-wide software-AES configuration.
- **Device operations:** this review does not authorize OTA boot-selection changes, flashing, or any other device operation. Those require separate explicit owner approval and the established slot-specific runbook.

No source files, PR branch, CI workflows, merge state, OTA selection, or device state were changed as part of this review.

## 6. Publication record

This review was published to the repository and attached to PR #7 as follows:

- Review document created on `main`: commit `97d395bf2558e9f11a763496614d77c0d93ac490`.
- Review index updated on `main`: commit `9952250d0141bd88c686aa9f1671936ca31f08`.
- PR #7 review comment: [GitHub review #6540160728](https://github.com/Ele423/StackChan/pull/7#pullrequestreview-6540160728), submitted against exact head `da592126c53a6e94141187817309276790ac98bd`.

GitHub records this as a **COMMENT** review because the PR author cannot submit a formal approving review on their own pull request. The comment body explicitly records the **APPROVE FOR MERGE AS A SOURCE CHANGE** disposition and the separate C1 device-readiness **WAIT** boundary.

