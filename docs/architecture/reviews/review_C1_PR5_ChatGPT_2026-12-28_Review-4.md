# C1 PR #5 — ChatGPT Review 4 (Final Implementation Review)

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)  
**Reviewed head:** `c607637a74ae74f63010a2cc8921ed526503d765`  
**Base:** `qubito-c1-provider-framework` at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b`  
**Specification reviewed:** Gemini PR #5 Feedback 2, ChatGPT PR #5 Reviews 1–3, and the final PR description/work-package updates.

**Technical disposition: APPROVE PR #5 FOR MERGE. C1 DEVICE READINESS REMAINS WAIT. DO NOT FLASH.**

This is a read-only final implementation review. No source, branch, workflow, test, build, merge, or device operation was performed as part of this review.

---

## 1. Executive assessment

The `c607637` revision resolves the two remaining findings from ChatGPT Review 3 and closes the documentation/provenance gap that was still open in the previous review.

The key changes are now present in source and supporting evidence:

- Task-exit event publication occurs before the lifecycle gate marks the task exited.
- The lifecycle-gate mark is the final provider-state operation on each task-exit path.
- Host tests exercise the publication-before-mark ordering, notification/lifetime behavior, and non-latching `WaitForIdle`.
- The internal-heap allocation boundary is explicitly narrowed: deterministic recoverable OOM handling applies to the explicitly managed PSRAM buffers; standard-library/internal-heap exhaustion is outside that recovery guarantee and is documented as fail-stop under the configured C++ exception behavior.
- The PR description and C1 work package now identify the exact reviewed source head, matching CI run, firmware artifact, checksums, separately reported local verification, and the absence of E4 CoreS3 hardware validation.

I did not find a remaining source-level blocker in the reviewed PR #5 revision. The remaining concerns are device-validation gates, not reasons to hold this code change from merge.

## 2. Review 3 blocker resolved — task-exit publication and lifetime ordering

**Finding:** PR5-R3-01 — publish task-exit event before marking the task exited.

**Result: RESOLVED.**

The provider now routes task exits through `publishDownlinkExit()` and `publishSessionExit()`, which call the lifecycle gate's `PublishAndMark...Exited()` methods. Those methods execute the event-publication callback first and only then mark the corresponding task inactive.

The lifecycle gate therefore cannot report that all tasks have exited while the task is still about to publish its FreeRTOS event bit. The mark operation is the task's final access to provider-owned lifecycle state.

The change is applied to the shared exit helpers, including normal task exit and the early/task-creation failure paths that use those helpers. This closes the event-group deletion race identified in Review 3.

The added host tests cover:
- a waiter remaining blocked while exit publication is in progress;
- waiting for both task-exit publications;
- notification-under-lock and immediate gate-destruction stress;
- non-latching `WaitForIdle` timeout and clean restart behavior.

The PR description additionally reports separate local ASan/UBSan and TSan runs. Those sanitizer runs are owner-reported evidence; I did not execute them independently.

## 3. Review 3 allocation-boundary finding resolved by narrowing the guarantee

**Finding:** PR5-R3-02 — standard-container and transient internal-heap allocation failures.

**Result: ACCEPTED AS AN EXPLICIT FAILURE-BOUNDARY LIMITATION.**

The revised PR no longer implies that every allocation in the audio path has deterministic recoverable OOM handling.

The documented distinction is now clear:

- Raw WebSocket inbox and decoded PCM queue buffers use explicit PSRAM allocation and deterministic recoverable allocation-failure handling.
- The free-PSRAM check is an admission/headroom check, not a static reservation.
- Standard-library metadata, transient JSON/base64 strings, handoff vectors, and WebSocket/TLS/internal-heap allocations remain outside the recoverable OOM guarantee.
- Under the configured C++ exception behavior, an unhandled internal-heap `std::bad_alloc` is documented as a fail-stop abort/reboot rather than silent continuation or a recoverable stream error.

This is a narrower guarantee than complete allocation-failure recovery, but it is explicit and auditable. I accept this boundary for PR #5; it should remain visible in the work package and must not later be described as comprehensive recoverable OOM handling.

## 4. Verification and provenance

### GitHub Actions — exact reviewed head

- **Head:** `c607637a74ae74f63010a2cc8921ed526503d765`
- **CI run:** [#52363467557](https://github.com/Ele423/StackChan/actions/runs/52363467557)
- Host CMake/CTest: **PASS, 7/7**
- ESP-IDF 6.1.1 CoreS3 firmware build: **PASS**
- Firmware artifact upload: **PASS**
- Firmware size: **3,883,632 bytes**
- Application partition: `0x4F0000`; approximately **25% free**
- Firmware SHA-256: `c16ae893a083ac1ac0c2775c8dce1f59b8b9ab4267ae22f7ef677b083f2e89d8`
- Artifact: `qubito-c1-cores3-firmware`, ID `18078363095`
- Artifact ZIP SHA-256: `969c761b4650194007b441d387e0efe3cf867059a8d794dfa4103fbb2b53e4d7`
- Artifact expiry: `2027-01-11T19:05:16Z`

The CI run's host-test and target-build jobs both completed successfully for the exact reviewed head.

### Separately reported local verification

The PR description records owner-executed Ubuntu 24.04 verification on `c607637`:

- Standard CTest: 7/7.
- ASan + UBSan: 7/7, with no reported memory-leak or undefined-behavior findings.
- TSan: pipeline and protocol tests passed, with no reported data-race findings.
- Token-issuer Python unit tests: 12/12.
- Step 5A live cloud smoke test: desktop-only evidence from 2026-12-27.

These are distinct from GitHub Actions CI and are recorded here as PR-owner-reported results, not independently reproduced by this review.

### Hardware evidence boundary

**No CoreS3 E4 hardware validation has been performed.** A successful ESP-IDF build is E3 build evidence; it is not proof of runtime behavior on the physical Qubito device.

## 5. Remaining E4 validation items — not PR #5 merge blockers

The PR work package correctly retains the following as device-only checks:

1. Measure actual internal-heap minimums, PSRAM usage, and both task stack high-water marks during sustained Gemini Live sessions. The 8 KiB downlink stack remains provisional until measured on CoreS3.
2. Exercise touch-stop and server-interruption behavior on the device, including the documented case where a newer generation starts while up to 0.96 seconds of an older generation remains queued in AudioService. Confirm whether an audible tail remains after stopping the newer generation.
3. Exercise route loss, slow token-issuer response, and sustained playback on the actual CoreS3 audio path.

These checks are required before claiming device-verified Gemini Live behavior or changing the overall C1 readiness state. They do not invalidate the source/host-test/target-build result for PR #5.

## 6. Merge recommendation and separate device gate

**PR #5: APPROVE FOR MERGE.**

The previously blocking task-exit race is fixed and tested. The internal-heap OOM guarantee is now explicitly scoped rather than overstated. The exact reviewed head has passing host and ESP-IDF CI, and the PR/work-package provenance is aligned with that head and artifact.

**Overall C1: WAIT. Do not flash Qubito.**

Merging this implementation does not authorize device writes. Before any flash operation, the separate Step 2 recovery checkpoint must still be completed: archive and verify the expiring B2 recovery artifact, perform read-only `otadata` inspection, and prepare the exact single-slot `ota_0` flash / `ota_1` B2 rollback procedure for explicit owner approval. Do not execute the generic multi-region `esptool` command printed in CI logs.

**Evidence boundary:** This review recommends PR #5 for merge as a source change. It does not claim CoreS3 E4 validation, change the overall C1 WAIT status, or authorize flashing Qubito.
