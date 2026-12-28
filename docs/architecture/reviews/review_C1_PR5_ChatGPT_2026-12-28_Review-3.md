# C1 PR #5 — ChatGPT Review 3 (Revised Implementation)

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)  
**Reviewed head:** `2040e0d1eb72e2a67699c1325db9a3f381739f08`  
**Base:** `qubito-c1-provider-framework` at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b`  
**Specification reviewed:** [Gemini PR #5 Feedback 2](feedback_C1_PR5_ChatGPT_Claude_2026-12-28_Review-2.md)

**Disposition: REQUEST CHANGES — C1 REMAINS WAIT. DO NOT MERGE OR FLASH.**

This is a read-only implementation review of the revised PR head. No source, branch, workflow, test, build, merge, or device operation was performed as part of this review.

---

## 1. Executive assessment

The revision is a substantial improvement and addresses the principal implementation requirements from ChatGPT Review 2 and Gemini Feedback 2:

- Decoded PCM now uses an explicit PSRAM-backed buffer rather than relying on default STL allocation.
- PCM is split and enqueued one bounded frame at a time.
- Cancellation identity is retained on each frame, and the AudioService cancellation floor is checked under the same queue mutex used by submission.
- The provider distinguishes a cancelled stale frame from a genuine route/session loss.
- Generation-zero abort no longer needs to cancel all AudioService playback.
- An empty `serverContent.modelTurn` opens the voice generation before audio arrives.
- Oversized-frame telemetry is updated before rejection.
- Shutdown timeout handling now latches a fail-closed state, preserves the route/pipeline, blocks restart, and alerts the user.

These changes resolve or materially address the findings from the previous review rounds. However, the task-exit publication order still permits a task-lifetime race during shutdown. That is a merge blocker because the provider destructor can delete an event group while a task is about to signal it.

## 2. Blocking finding

### PR5-R3-01 — Publish task-exit event before marking the task exited

**Severity: High — merge blocker**

In `firmware/main/ai_service/providers/gemini_live_provider.cpp`, task-exit paths currently perform the lifecycle-gate notification before setting the corresponding FreeRTOS event-group bit.

The downlink task does this:

```cpp
lifecycle_gate_.MarkDownlinkExited();
xEventGroupSetBits(session_events_, kEventDownlinkExited);
```

The session-task exit paths similarly do this:

```cpp
lifecycle_gate_.MarkSessionExited();
xEventGroupSetBits(session_events_, kEventTaskExited);
```

The ordering is present in the normal downlink exit, normal session cleanup, the shutdown-timeout cleanup branch, and the session-task creation-failure path.

**Why this is unsafe**

`MarkDownlinkExited()` and `MarkSessionExited()` update the lifecycle gate and notify its condition variable. A waiter can therefore observe that all tasks have exited before the task has finished accessing provider-owned state.

In particular:

1. The destructor calls `requestSessionStop()`; if its bounded wait does not complete, it falls back to `lifecycle_gate_.WaitUntilAllExited()`.
2. The lifecycle gate can report all tasks exited immediately after `MarkSessionExited()`, even though the task still has to call `xEventGroupSetBits(session_events_, ...)`.
3. The destructor can then delete `session_events_` while the task is about to use it.
4. The downlink/session coordination path can likewise observe the gate as exited before the corresponding event bit has been published.

This undermines the purpose of PR5-04's fail-closed object-lifetime protection. The gate currently represents “the task is about to publish its exit event,” not “the task has completed its final provider-owned access.”

**Required correction**

For every task-exit path:

1. Set the corresponding event-group bit while `session_events_` is still guaranteed alive.
2. Call `MarkDownlinkExited()` or `MarkSessionExited()` only after the event publication.
3. Make the lifecycle-gate mark the task's final access to provider-owned state. Do not read or write provider members after it.
4. Apply the same ordering consistently to normal exit, timeout cleanup, task-creation failure, and any other early-return path.

Add a deterministic host-testable ordering test or a small lifecycle-publication abstraction that proves a waiter cannot observe task exit before exit publication is complete. The existing lifecycle-gate tests establish basic wait semantics but do not exercise this event-publication race.

Relevant source:
- [Downlink task exit](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp)
- [Session task cleanup and timeout exit](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp)
- [Lifecycle gate implementation](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp)

## 3. Remaining non-blocking hardening item

### PR5-R3-02 — Account for failures in standard-container and transient allocations

**Severity: Medium — clarify the recovery boundary**

The explicit PSRAM allocation paths for raw frames and decoded PCM now have deterministic failure handling and allocator-injection coverage. That is good progress.

Some allocations remain outside those injected allocator paths, including:

- `std::deque` metadata growth when raw or decoded frames are enqueued/reinserted;
- temporary `std::vector<int16_t>` data used by the JSON/base64-to-PCM handoff;
- JSON/base64 decoder strings and related transient allocations;
- callback/function-wrapper or other standard-library allocations, where applicable.

The work-package memory note acknowledges internal-heap overhead, but the current allocation-failure tests do not demonstrate behavior when these internal allocations fail.

Please do one of the following before treating the recovery claim as comprehensive:

- add an explicit, testable failure boundary around the relevant internal-heap allocations and verify that the session fails closed without leaking or leaving tasks/queues live; or
- narrow the documented guarantee to state that deterministic recovery covers the explicitly injected PSRAM allocations, while standard-library/internal-heap exhaustion remains outside that guarantee.

This is not a reason to undo the PSRAM design. It is a request to make the failure boundary precise and auditable.

## 4. Review of Gemini Feedback 2 acceptance

| Feedback 2 requirement | Review result | Notes |
|---|---|---|
| R2-01 / Claude §2.1 — cancellation check-to-submit race | **Addressed in implementation** | AudioService submission and cancellation-floor update are serialized under the AudioService queue mutex. The provider also distinguishes cancelled stale frames from genuine route loss. |
| Claude §2.2 — generation-zero abort | **Addressed** | Generation-zero abort avoids cancel-all; the first server model turn can open generation 1. |
| R2-02 — bounded streaming and memory accounting | **Substantially addressed** | Decoded PCM is PSRAM-backed and split one frame at a time. Internal-heap allocation failure remains the clarification in R3-02. |
| R2-03 / Claude §2.3 — fail-closed shutdown | **Partially addressed; blocker remains** | Timeout/restart protection is present, but task-exit publication occurs after the gate says the task has exited. |
| R2-05 — maximum raw-frame telemetry | **Addressed** | Maximum frame size and oversized-rejection counters are updated before rejection. |
| R2-06 — final provenance | **Pending** | Update the work package and PR description after the final code head and matching CI run are known. |

## 5. Verification evidence observed

At the time of this review:

- PR head: `2040e0d1eb72e2a67699c1325db9a3f381739f08`.
- GitHub Actions run: [#52353138785](https://github.com/Ele423/StackChan/actions/runs/52353138785).
- Host CMake/CTest job: **completed successfully**; the seven-test suite is reported as **7/7 passed**.
- ESP-IDF 6.1.1 CoreS3 build job: **in progress** when checked. The clean firmware build and artifact-upload steps had not completed.
- No CoreS3 E4 hardware validation was evidenced or performed.

A green host test job does not establish a successful target build. A successful target build, when available, will still be E3 build evidence—not E4 device validation.

## 6. Documentation and provenance

The PR description still labels E3 CI as pending, which is consistent with the target build still running at the time checked. The PR-branch copy of `docs/architecture/providers/gemini-live-work-package.md` still contains earlier PR #3-era implementation and release records and does not yet record the final PR #5 head and matching CI provenance.

After the implementation is corrected and the final CI run completes, update the work package and PR description with:

1. the exact final source commit;
2. the matching successful host and ESP-IDF CI run;
3. the artifact identity and SHA-256, if an artifact is produced;
4. separate records for local token-issuer tests and any local sanitizer runs;
5. the exact source/date and scope of Step 5A desktop evidence;
6. an explicit statement that CoreS3 E4 hardware validation has not yet been performed.

Do not reuse a previous CI run's artifact or checksum as provenance for a newer source head.

## 7. Final disposition and next gate

**REQUEST CHANGES. C1 remains WAIT. Do not merge or flash.**

The remaining required sequence is bounded:

1. Correct PR5-R3-01 across every task-exit path and add a deterministic regression test.
2. Clarify or test the internal-heap allocation-failure boundary described in PR5-R3-02.
3. Re-run host tests and obtain a successful ESP-IDF 6.1.1 CoreS3 build for the exact final commit.
4. Update the work package and PR description with matching provenance.
5. Return the exact final PR head and CI evidence for another source review.
6. Keep Step 2 recovery verification and the exact single-slot flashing procedure as separate gates. No merge or flash is authorized by this review.

**Evidence boundary:** This document is a source/CI review only. It does not establish CoreS3 runtime behavior, authorize merging, or authorize flashing Qubito.
