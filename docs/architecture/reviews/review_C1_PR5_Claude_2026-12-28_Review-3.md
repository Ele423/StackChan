# C1 PR #5 — Claude Review 3 (PR #5 Revision: `2040e0d` / head `d28a161`)

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)  
**Revision reviewed:** code commit `2040e0d1eb72e2a67699c1325db9a3f381739f08` ("Resolve Review 1-2 findings"), with PR head `d28a161781359b58429562be1e2d8b4bc8645d07` (documentation-only on top of `2040e0d`)  
**Previous head reviewed:** `a016078c6534afeef975b3ae4b541733bfd4a20b` (Claude PR #5 Reviews 1 and 2)  
**Base:** `qubito-c1-provider-framework` at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b`  
**Responds to:** [Gemini PR #5 Feedback 2](feedback_C1_PR5_ChatGPT_Claude_2026-12-28_Review-2.md) (the disposition this revision implements) and [ChatGPT PR #5 Review 3](review_C1_PR5_ChatGPT_2026-12-28_Review-3.md)  
**Review type:** Read-only source review of the revision, plus local host tests, sanitizer runs and a CI check  
**Disposition:** **REQUEST CHANGES (one small, bounded fix plus provenance). C1 REMAINS WAIT; DO NOT MERGE OR FLASH.**  
**Revision of this review:** §3 expanded with the full race analysis at the owner's request (same day).

---

## 1. Executive assessment

The revision implements every item Gemini's Feedback 2 promised. It also closes all three corrections from Claude PR #5 Review 2: the `kStaleSession` split, no cancel-all for generation 0, and the restart alert after a shutdown timeout. The code is in much better shape than `a016078`, and CI passes on both `2040e0d` and the final head `d28a161`.

ChatGPT Review 3 found one real object-lifetime race in the task-exit order (PR5-R3-01). I missed it in my first pass over this revision. I have since traced it through the source, and §3 gives the full details: which tasks, the exact interleaving, the code lines, what happens on the device, how likely it is, the fix and the tests. It cannot be triggered by today's firmware, but it should be fixed in PR #5 before merge. The fix is a reorder on each exit path, notifying under the gate's lock, and a non-latching wait in `startListening`.

The rest is non-blocking: narrowing the memory-failure wording (§4), refreshing the PR description (§5.1), and two items to watch during on-device validation (§5.2, §5.3).

**Flash verdict: WAIT.** Merge needs the §3 fix, refreshed provenance and a re-review of the final head. Flashing also needs the Step 2 recovery package (§8).

The PR #5-versus-follow-up question raised after Claude PR #5 Review 1 **no longer applies**. The downlink-exit fix is inside PR #5, and the remaining fix is small enough to stay there.

## 2. Feedback 2 items checked against the revision

| Feedback 2 item | Result in `2040e0d` |
|---|---|
| 1. `turn_id` bound to generation; `kStaleSession` split | **Closed.** `sink_submit` passes `frame.generation_id` as the AudioService `turn_id`. It drops cancelled generations before calling AudioService (pre-check). On `kStaleSession` it re-checks `IsGenerationCancelled()`: a cancelled generation is a quiet `kDroppedCancelled`, otherwise `kClosed`, which fails the session with "Audio playback route closed". `kUnsupportedFormat` gives "Audio playback sink error". `kClosed` after `RequestStop()` exits quietly. The pipeline floor is raised (`FlushGeneration`) before `CancelExternalPlayback`, so the post-check sees the raised floor. Host tests cover both race windows. |
| 2. No cancel-all for generation 0 | **Closed.** Both the local abort and the server `interrupted` path skip `CancelExternalPlayback` when the generation is 0. Turn 0 now appears only in teardown after the downlink join. |
| 3. One-frame PSRAM split; headroom check; OOM tests | **Closed.** `PushDecodedFramesWait` allocates one ≤ 60 ms `ManagedPcmBuffer` at a time, with no temporary vector-of-vectors. `InitializeSessionPool` refuses a session below 1,536 KiB of free PSRAM; it is documented as an admission check, not a reservation. Allocation-failure tests cover the inbox and decoded boundaries, and the tests confirm zero live allocations after destruction. |
| 4. Fail-closed shutdown and restart alert | **Closed, with the latent race in §3.** `SessionLifecycleGate` latches `shutdown_faulted_` on a 3 s downlink-join timeout. The route and pipeline are kept, `connect`, `startListening`, `sendAudio`, `sendText` and `abortConversation` are refused, and the user sees "Audio stuck — please restart Qubito". The destructor waits 12 s (past the 10 s HTTP timeout), then waits until both tasks exit. `requestSessionStop(true, …)` is called only from the destructor, so a normal user stop cannot latch the fault. |
| 5. Max-frame telemetry before rejection | **Closed.** `inbox_max_frame_bytes` is recorded before the oversize check, and `inbox_oversized_rejections` is counted. |
| 6. Provenance in work package and PR description | **Partly closed.** The work package records `2040e0d` and its CI run. The PR description has not been refreshed (§5.1). |
| From Feedback 1: downlink exit ends the session | **Closed.** Both the setup wait and the main session loop watch `kEventDownlinkExited`. An exit that is not caused by a stop ends the session with "Audio playback task stopped". |
| From Feedback 1: `modelTurn` opens a generation without audio | **Closed.** Any `serverContent.modelTurn` opens the generation; audio handling is nested inside. |
| From Feedback 1: stop checks during token minting | **Closed.** `mintEphemeralToken` checks for a stop before `Open`, after `Open` and after the status read, and no error alert is raised for a requested stop. |

Also checked: the AudioService lease is acquired before the downlink task starts, so the `lease == 0` pre-check in `sink_submit` cannot cause a false route failure at session start. The tracker is reset at each session start, and the AudioService cancel floor is reset when the route is released, so generation-based turn IDs stay monotonic within a session.

## 3. Position on ChatGPT PR5-R3-01 — task-exit publication order (full details)

**Agree. Fix it in PR #5 before merge. The defect is real, but the current firmware has no path that triggers it, so it does not by itself make flashing unsafe (§3.5).**

### 3.1 What the code does

Two FreeRTOS tasks run on behalf of `GeminiLiveProvider`:

- `gemini_live`: the session task. It runs `runSessionTask()` and its `cleanup()` lambda.
- `gemini_downlink`: the playback task. It runs `runDownlinkTask()`.

Each task tells the rest of the provider that it has finished in two ways:

1. through the `SessionLifecycleGate` (`lifecycle_gate_.MarkSessionExited()` / `MarkDownlinkExited()`), which waiters observe through its mutex and condition variable;
2. through the FreeRTOS event group `session_events_` (`xEventGroupSetBits(…, kEventTaskExited)` / `kEventDownlinkExited`).

Every exit path does (1) first and (2) second. The locations in `firmware/main/ai_service/providers/gemini_live_provider.cpp` at `2040e0d` are:

| Path | Lines | Code |
|---|---|---|
| Downlink task, normal exit | ~924–926 | `downlink_task_handle_ = nullptr;` → `MarkDownlinkExited();` → `xEventGroupSetBits(session_events_, kEventDownlinkExited);` |
| Session task, downlink-join timeout (fault latched) | ~1055–1057 | `session_task_handle_ = nullptr;` → `MarkSessionExited();` → `xEventGroupSetBits(session_events_, kEventTaskExited);` → `return;` |
| Session task, normal cleanup | ~1087–1089 | same order as above, at the end of `cleanup()` |
| `startListening`, session-task creation failed | ~288–289 | `MarkSessionExited();` → `xEventGroupSetBits(…, kEventTaskExited);` |
| Session task, downlink-task creation failed | ~1189–1190 | `MarkDownlinkExited();` → `xEventGroupSetBits(…, kEventDownlinkExited);` |

The destructor (~78–93) waits only on the gate, then deletes the event group:

```cpp
if (!requestSessionStop(true, kHttpTimeoutMs + 2000)) {   // gate.WaitForAllExited(12 s)
    lifecycle_gate_.WaitUntilAllExited(50);               // gate, 50 ms slices, no limit
}
if (session_events_ != nullptr) {
    vEventGroupDelete(session_events_);
    session_events_ = nullptr;
}
// ... then the members, including lifecycle_gate_ and the pipeline, are destroyed
```

### 3.2 The interleaving that goes wrong

Take the downlink task as an example. The session task is the same with `kEventTaskExited`.

| Step | `gemini_downlink` task | Thread running `~GeminiLiveProvider()` |
|---|---|---|
| 1 | | Calls `requestSessionStop(true, 12000)`, which sets stop and waits on the gate. |
| 2 | Sees stop, leaves its loop. | |
| 3 | `MarkDownlinkExited()`: sets `downlink_active_ = false`, unlocks the gate mutex, calls `cv_.notify_all()`. | |
| 4 | Is pre-empted here (higher-priority task, tick or the other core). | Wakes, sees both tasks exited, returns `true`. |
| 5 | | `vEventGroupDelete(session_events_)` frees the event group. The provider's members are destroyed and its memory freed. |
| 6 | Resumes and calls `xEventGroupSetBits(session_events_, …)`. | |

At step 6 the task uses an event group that no longer exists. It also reads the `session_events_` member from a provider object that has been freed. Both tasks run on Core 0 at priority 4, alongside other tasks of equal or higher priority, and the destructor may run on either core. A pre-emption or time-slice switch at step 4 is ordinary scheduling, not an exotic case.

**Same pattern inside the gate itself.** `MarkDownlinkExited()` and `MarkSessionExited()` release the mutex and *then* call `cv_.notify_all()`. `WaitUntilAllExited()` wakes every 50 ms on its own. It can see the flag cleared in the gap between the unlock and the notify, return, and let the destructor destroy `lifecycle_gate_`. The task then calls `notify_all()` on a destroyed condition variable. Reordering the event bit alone does not close this gap.

### 3.3 What happens on the device

`xEventGroupSetBits()` on a freed event group reads and writes freed heap memory: the bit field and the list of tasks waiting on the group. Depending on what has reused that memory, the outcome is one of:

- a `LoadProhibited` / `StoreProhibited` panic and reboot;
- a FreeRTOS assert and reboot;
- silent heap corruption that shows up later as an unrelated crash.

The condition-variable case has similar outcomes. None of these affects the flash layout or the OTA slots. The failure is a runtime crash, not a bricking risk.

### 3.4 How likely it is today

In the current firmware, the provider is destroyed in only two places:

1. In `ai_service_runtime.cpp`, `service.reset()` is called when `initialize()` or `connect()` fails. Neither call starts a session task (only `startListening()` does), so no task can be exiting then.
2. The static `std::unique_ptr` in `active_service()` is destroyed at program exit. On ESP32, a restart does not run static destructors.

So **no current path destroys the provider while its tasks are alive**, and the race cannot happen in today's flows. I overstated this in the first version of this review, where I said it was reachable on a provider switch. There is no runtime provider switch in this code.

It becomes reachable as soon as a later change stops or replaces the active service at runtime, for example switching between XiaoZhi and Gemini from Setup without a reboot. That is a natural next step for this project. Fixing it now is cheap, and it is exactly what PR5-04's fail-closed lifetime guarantee claims to provide.

### 3.5 Severity

- **Merge:** fix in PR #5. The change is a few lines, and the PR's own lifetime claim is not true without it.
- **Flash safety:** not a blocker by itself, because nothing in the current firmware triggers it. It does not change the WAIT verdict, which rests on the merge gate and the Step 2 recovery package (§8).

### 3.6 Proposed fix

1. **Publish the event bit first, and make the gate mark the task's last access to provider state.** On every path in the table in §3.1:

   ```cpp
   xEventGroupSetBits(session_events_, kEventDownlinkExited);   // or kEventTaskExited
   lifecycle_gate_.MarkDownlinkExited();                        // or MarkSessionExited(); nothing after this
   ```

   Nothing in the task may touch `this` after the mark. That already holds: after `run…Task()` returns, the FreeRTOS wrappers only free their own heap arguments and call `vTaskDelete(nullptr)`. A small private helper, for example `publishDownlinkExit()` / `publishSessionExit()`, keeps all five paths consistent.

2. **Notify while holding the gate mutex.** In `MarkDownlinkExited()` and `MarkSessionExited()`, call `cv_.notify_all()` before the `lock_guard` goes out of scope. A waiter then cannot return until the mutex is released, so the marking thread never touches the gate after a waiter has returned.

3. **Change `startListening` to wait on the gate, without latching.** After step 1, `startListening` can see both exit bits set before the gate is updated. `TryBeginSession()` then fails and logs "Previous Gemini session still shutting down" when there is no real problem. `startListening` should wait on the gate instead, with a wait that does **not** latch `shutdown_faulted_` (for example a new `WaitForIdle(timeout_ms)` that returns `false` on timeout and changes nothing else). Do not reuse `WaitForAllExited()` there, because a 1.5 s timeout during a slow token mint would wrongly latch the restart-required fault.

### 3.7 How to test it

- **Order of publication (host):** move the exit sequence into a small testable helper that takes the publish step as a function. In the test, the publish step blocks until released while another thread waits on the gate. Assert that the waiter is still waiting while publication is blocked, and returns only after it completes. With the current order, this test fails.
- **Notify under lock (host):** stress test with many iterations. A waiter thread repeatedly calls `WaitUntilAllExited(1)` and destroys a heap-allocated gate as soon as it returns, while another thread calls `Mark…Exited()`. Run it under ThreadSanitizer and AddressSanitizer: the current code can report a use-after-free on the condition variable, and the fixed code should be clean.
- **Restart wait (host):** a gate marked busy then released after 100 ms. `WaitForIdle(1500)` returns `true` and `IsShutdownFaulted()` stays `false`. A gate that never releases makes `WaitForIdle(100)` return `false` with `IsShutdownFaulted()` still `false`.
- **Device (E4, optional):** if a later change adds a runtime service switch, test switching repeatedly during and just after a reply.

## 4. Position on ChatGPT PR5-R3-02 — internal-heap allocation failures

**Agree, non-blocking. I prefer ChatGPT's second option: narrow the documented guarantee.**

`firmware/sdkconfig.defaults` sets `CONFIG_COMPILER_CXX_EXCEPTIONS=y`. A failing standard-library allocation (deque blocks, the JSON/base64 decode strings, the per-submit handoff vector) therefore throws `std::bad_alloc`. Neither task body catches it, so it ends in `std::terminate`, then `abort()` and a reboot.

That is a fail-stop, not a silent fault. The work package should say exactly that: deterministic, recoverable OOM handling covers the injected PSRAM allocations; internal-heap exhaustion reboots the device. I do not recommend adding broad `catch` blocks now, because recovering mid-task from a partial allocation would add more risk than it removes.

Rollback auto-accepts after 20 s of uptime, so a runtime out-of-memory reboot will not roll back to the factory slot. That is acceptable, but the E4 test should watch `heap_int` and its minimum so the margin is known.

## 5. Additional non-blocking observations

### 5.1 PR description is out of date

The PR #5 description still describes the `a016078` design. It mentions a `playback_turn_id_` increment that no longer exists, calls the PSRAM check a "reservation", and says "E3 CI Pending". The work package defers the final head and CI run to the PR description, so the PR description is currently the weakest link in the provenance chain. Refresh it against the final head after the §3 fix, as Feedback 2 item 6 and ChatGPT R2-06 require.

### 5.2 About 1 s of the previous reply may play after a touch stop

In the AudioService route patch, `CancelExternalPlayback(turn N)` only raises the floor when AudioService is still playing an earlier turn. It clears the queue only when the turn matches the one playing.

A touch stop names the tracker's active generation N. If AudioService is still finishing generation N-1 (its frames wait behind the turn change), the floor rises but the queue is not cleared. Up to its 0.96 s of N-1 audio can finish playing.

This needs a new reply to start while the previous one is still in the speaker queue, so it should be rare. Treat it as an E4 listening item. If it is noticeable, the abort path can also cancel the generation AudioService is currently playing.

### 5.3 Provider wiring is covered only by host-side models

The host tests model `sink_submit` and the lifecycle with test lambdas. The real provider wiring (AudioService results, event bits, task exits) can only be checked on CoreS3.

The E4 checklist should include:
- a touch stop during a reply;
- a server `interrupted` event;
- a forced route loss;
- a stop during a slow token mint.

## 6. Evidence observed

**CI:**
- `2040e0d`: run [#52353138785](https://github.com/Ele423/StackChan/actions/runs/52353138785). Host tests and the CoreS3 build both passed. Artifact `18073263941`, digest `sha256:5da1f20b…6c30`, expires 2027-01-11 18:07 UTC (checked through the API; matches the work package).
- `d28a161` (documentation-only on top of `2040e0d`): run [#52354904180](https://github.com/Ele423/StackChan/actions/runs/52354904180). Host tests and the CoreS3 build both passed. Artifact `18075288359`, digest `sha256:e977f803…efd4`, expires 2027-01-11 18:19 UTC. The ZIP digests differ, as expected for separate runs. I did not compare the binaries inside them.

**Local, on `d28a161`:**
- Host CTest: 7/7 passed.
- `gemini_downlink_pipeline_test`: passed under ThreadSanitizer and under AddressSanitizer + UndefinedBehaviorSanitizer, with no reports.
- `gemini_live_protocol_test`: passed under AddressSanitizer + UndefinedBehaviorSanitizer.
- Token issuer: 12/12 passed.

**Not done:** no CoreS3 hardware validation (E4).

ChatGPT Review 3 saw the `2040e0d` CoreS3 build still in progress. It has since passed.

## 7. Summary of positions

| Item | Claude position |
|---|---|
| ChatGPT PR5-R3-01 (exit publication order) | **Agree; fix in PR #5 before merge.** Latent today, not a flash blocker by itself. Publish the event bit before the gate mark on all five paths, notify under the gate lock, and use a non-latching gate wait in `startListening` (§3). |
| ChatGPT PR5-R3-02 (internal-heap failures) | **Agree, non-blocking.** Narrow the guarantee: internal-heap OOM aborts and reboots (§4). |
| ChatGPT R2-06 / Feedback 2 item 6 (provenance) | **Agree, still open.** Refresh the PR description against the final head (§5.1). |
| Barge-in tail (§5.2) | **New, non-blocking.** E4 listening item. |
| Device-only provider paths (§5.3) | **New, non-blocking.** Add to the E4 checklist. |
| PR #5 versus follow-up PR | **No longer applies.** Keep everything in PR #5. |

## 8. Next gate and flash conditions

Before merge:

1. Apply the §3.6 fix (event bit before gate mark on all five paths, notify under the gate lock, non-latching wait in `startListening`) and add the §3.7 tests.
2. Narrow the memory-failure wording in the work package (§4).
3. Get green host tests and a green ESP-IDF 6.1.1 CoreS3 build on the exact final commit.
4. Refresh the work package and the PR description against that commit and its CI run.
5. Return the final head for a short re-review.

Before flashing, separately from merge (Step 2 recovery package):

- Archive the B2 artifact `17872566227` before it expires on **2027-01-08 21:02 UTC**.
- Capture `otadata` read-only.
- Write the single-slot `ota_0` flash and B2 rollback runbook and get explicit owner approval.
- Verify that the full-flash backup restores.
- Never use `idf.py flash` or the generic multi-region `esptool` command printed in CI logs.

**Evidence boundary:** This document is a source, host-test and CI review only. It does not establish CoreS3 runtime behavior, authorize merging, or authorize flashing Qubito.
