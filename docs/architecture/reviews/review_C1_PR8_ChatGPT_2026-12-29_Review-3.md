# C1 PR #8 — ChatGPT Review 3 (merged commit `362a394` / post-merge CI run `#52670874657`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#8 — XiaoZhi internal SRAM recovery](https://github.com/Ele423/StackChan/pull/8)  
**Merged commit:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`  
**Final pre-squash implementation commit reported:** `9aaca755`  
**Post-merge CI:** [#52670874657](https://github.com/Ele423/StackChan/actions/runs/52670874657)  
**Post-merge artifact:** `18207682279` (`qubito-c1-cores3-firmware`)  
**Related records:** [ChatGPT PR #8 Review 1](review_C1_PR8_ChatGPT_2026-12-29_Review-1.md), [ChatGPT PR #8 Review 2](review_C1_PR8_ChatGPT_2026-12-29_Review-2.md), [Claude PR #8 Review 3](review_C1_PR8_Claude_2026-12-29_Review-3.md)  
**Review type:** Read-only follow-up review of the reported R2-01/R2-02 fixes, merged source state, PR merge metadata, and post-merge CI/artifact metadata.  
**Disposition:** **MERGE AND POST-MERGE CI VERIFIED; R2-01 AND R2-02 CLOSED AT SOURCE/TEST LEVEL; C1 DEVICE READINESS REMAINS WAIT.**

---

## 1. Executive verdict

PR #8 has been squash-merged at `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`. The post-merge GitHub Actions run `#52670874657` completed successfully for that exact commit, and the expected firmware artifact is present in the run's artifact metadata.

I independently inspected the merged allocator and host-test source relevant to ChatGPT Review 2:

- **R2-01 is addressed:** the allocator rejects invalid requests, including sizes that are not an integral multiple of the requested alignment, and the tests include mis-sized requests such as 65 bytes at 8-byte alignment.
- **R2-02 is addressed:** the concurrent producer/consumer test now checks meaningful accepted and consumed frame counts, waits on a bounded completion condition, and verifies the expected post-cancellation rejection behavior.

I found no remaining issue in these two Review 2 items that should block the merged source change. This closes the two low-priority refinements from ChatGPT Review 2 at the source/test level.

This conclusion must not be expanded into a claim of successful physical-device validation. The host test remains a mock harness around shared behavior, and green CI does not prove the live CoreS3 audio lifecycle.

## 2. Review 2 findings — disposition

| Finding | Merged-source assessment | Disposition |
|---|---|---|
| **R2-01 — aligned-allocation size divisibility** | `DefaultPsramBufferAllocator::IsValidRequest()` now rejects zero-byte requests, zero or non-power-of-two alignment, non-multiple sizes (`bytes % alignment != 0`), and size-plus-alignment overflow. The ESP allocation path uses `heap_caps_aligned_alloc()` with matching `heap_caps_free()`. The host test covers invalid divisibility (including 65/8) and other invalid requests. | **CLOSED** |
| **R2-02 — meaningful concurrent consumption assertions** | The test counts accepted and consumed frames, uses a condition variable with a bounded wait, checks the expected 80 accepted/consumed frames across the pre-cancellation sessions, and checks that the 160 post-cancellation frames are rejected. This replaces the prior tautological non-negative counter assertion with meaningful transfer assertions. | **CLOSED** |

The tests improve the generic allocator contract and the evidence that the mock producer/consumer scenario actually transfers frames. They do not turn the mock harness into an integration test of the production ESP-IDF `AudioService`.

## 3. Merge and CI evidence

The repository state and workflow metadata support these conclusions:

- PR #8 is merged; the squash merge commit is `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`.
- The merged source includes the two Review 2 refinements.
- Post-merge Actions run `#52670874657` completed with conclusion `success` for commit `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`.
- Artifact `18207682279`, named `qubito-c1-cores3-firmware`, is attached to that run.
- The artifact metadata reports archive digest `sha256:c30a12354ceda760ebd140a68bdf14a06ed91b1ddd4143f3986b50d5d5d6d429`. This is the **artifact archive digest**, not the SHA-256 of `stack-chan.bin`.

The Gemini handoff reports the firmware binary as 3,878,864 bytes with SHA-256:

```
7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065
```

**Hash verification boundary:** I confirmed the artifact's existence and archive digest from GitHub metadata, but did not download the artifact or independently recompute the firmware binary's SHA-256. The binary size and binary hash above therefore remain reported handoff values, not independently verified measurements in this review.

Gemini also reports local host tests and ASan/UBSan/TSan runs as passing. I did not independently reproduce those local executions; they are recorded as Gemini-reported evidence, not ChatGPT-executed tests.

## 4. Scope and residual evidence limits

PR #8's source and CI milestone is complete, but the following evidence boundaries remain:

1. **Mock versus production runtime:** the host test exercises shared helper behavior through `MockAudioRouteHarness`; it does not execute the complete production ESP-IDF `AudioService` on the CoreS3.
2. **Build versus device behavior:** a successful target build does not prove physical PSRAM allocation success, route acquisition/release, capture/playback correctness, or runtime stability.
3. **Dynamic allocation diagnosis:** the approximately 808 B post-boot dynamic-memory delta and the `EspUdp errno=12` allocation site remain unresolved unless separately closed by later measured evidence.
4. **XiaoZhi regression:** the prior XiaoZhi regression failure is not retroactively converted to a pass by this merge or CI run.
5. **Gemini Live E4:** no physical-device Gemini Live E4 result is established by the evidence reviewed here.

These are not reasons to reopen the two closed source/test refinements. They are separate runtime validation gates.

## 5. Recommended next validation sequence

Before any deployment, preserve the merged artifact and verify the exact downloaded firmware binary against the handoff SHA-256. Keep the Frozen B2 recovery path and existing OTA/NVS safeguards intact.

With separate explicit owner authorization for hardware operations:

1. Verify the B2 fallback and recovery procedure before changing the active firmware.
2. Deploy only the identified post-merge artifact, after confirming its downloaded `stack-chan.bin` size and SHA-256.
3. Run the agreed XiaoZhi regression first. Capture internal-heap telemetry and investigate any `EspUdp errno=12`, panic, reboot, or cryptographic error.
4. Proceed to Gemini Live E4 only after the XiaoZhi regression passes on that exact build.
5. Record the exact flashed binary hash and complete test logs so the result is attributable to the merged commit and artifact.

Do not infer that a flash is authorized merely because the artifact is available or CI is green.

## 6. Final disposition

- **PR #8 merge:** **VERIFIED** at `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`.
- **Post-merge CI:** **PASS** for run `#52670874657` on the exact merge commit.
- **ChatGPT Review 2 R2-01:** **CLOSED** at source/test level.
- **ChatGPT Review 2 R2-02:** **CLOSED** at source/test level.
- **Remaining source blocker from ChatGPT Review 2:** **NONE IDENTIFIED**.
- **Firmware binary SHA-256:** reported by Gemini; not independently recomputed in this review.
- **Local sanitizer runs:** reported by Gemini; not independently reproduced in this review.
- **CoreS3 hardware validation:** **NOT ESTABLISHED**.
- **C1 device readiness:** **WAIT pending controlled XiaoZhi regression and Gemini Live E4 hardware validation.**

No device, OTA selection, NVS, or flashing action was performed or authorized by this review.
