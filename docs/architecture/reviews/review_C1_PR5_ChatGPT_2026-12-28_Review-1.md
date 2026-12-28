# C1 PR #5 — ChatGPT Review 1

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)  
**Reviewed head:** `a016078c6534afeef975b3ae4b541733bfd4a20b`  
**Base:** `qubito-c1-provider-framework` at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b`  
**Review type:** Read-only source, test-structure, CI-evidence, and pre-flash readiness review  
**Disposition:** **REQUEST CHANGES — C1 remains WAIT; do not flash.**

## 1. Executive assessment

PR #5 makes substantial progress toward the agreed C1 pre-flash hardening design. The separation of WebSocket receive work from decoding/playback, explicit stream-integrity handling for inbox overflow, stricter issuer URL policy, generation-aware cancellation, and orthogonal capability evidence are all directionally appropriate.

The exact reviewed commit also has positive automated evidence:

- Host CMake/CTest: **7/7 passed**.
- ESP-IDF 6.1.1 CoreS3 firmware build: **passed**.
- CI uploaded a firmware artifact.

However, the source review found four high-priority correctness/resource-lifecycle issues that should be resolved before merge or device flashing. In particular, the implementation does not yet demonstrate the stated decoded-audio PSRAM allocation guarantee; a cancellation race can allow an already-dequeued stale frame to reach playback; sink errors can terminate downlink without failing the session; and shutdown timeouts are not consistently treated as failures before resources are released.

Two additional items need closure: native voice generation tracking should open on the first model-turn event even when that event has no audio, and the work-package/provenance documentation is stale relative to PR #5 and its passing CI run.

A green host test suite and target build are valuable evidence, but they do not establish runtime memory placement, task-shutdown safety, cancellation behavior on CoreS3, or successful hardware operation.

## 2. CI and verification evidence

The PR's GitHub Actions run is:

- [Actions run #52239126527](https://github.com/Ele423/StackChan/actions/runs/52239126527)
- Host CMake/CTest: **7/7 passed**.
- ESP-IDF: **6.1.1 CoreS3 build passed**.
- Firmware binary size: **3,879,392 bytes**.
- Firmware SHA-256: `c7812a097ade757f01d4798066e8fd61ad1135be7be04cb63303aa2c187c1eac`.
- Artifact: `qubito-c1-cores3-firmware`, artifact ID `18027437982`.
- Artifact ZIP digest: `1c1136a204b7637ea81861e4df7a43ade18d9c6432ac10e6f9e4ba1d7c60871d`.
- Artifact expiry shown by CI: **2027-01-11**.
- Build output reports 25% free in the smallest app partition.

The PR description's E3 status is stale: it still says CI is pending even though the run above passed. The PR description also reports 12/12 token-issuer Python tests, but those tests are not represented by the two PR #5 CI checks reviewed here; retain that result as a separately identified local test claim unless CI evidence is added.

**Evidence boundary:** these results establish host tests and a successful target compilation for the reviewed commit. They do not establish CoreS3 device validation, runtime PSRAM placement, target stack high-water marks, audio behavior, or recovery/rollback readiness.

The CI build log prints a general multi-region flashing command. That command is not an approved single-slot update procedure: it includes bootloader, partition table, OTA metadata, application, and assets writes. **Do not use that generated command to flash the device.**

## 3. High-priority findings

### PR5-01 — Decoded PCM storage is not explicitly guaranteed to reside in PSRAM

**Severity:** High  
**Relevant code:**
- [`gemini_downlink_pipeline.cpp`](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp#L225-L256)
- [`gemini_downlink_pipeline.h`](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_downlink_pipeline.h#L128-L132)

The raw WebSocket inbox uses the PSRAM allocation path, but decoded frames contain `std::vector<int16_t>` and are held in a `std::deque` using the default C++ allocator. The decoded queue therefore has no explicit PSRAM allocator or fixed PSRAM-backed pool in this implementation.

The session-pool initialization also allocates a maximum 64 KiB probe and immediately frees it. That verifies only that a temporary allocation can succeed; it does not reserve the stated 512 KiB raw inbox plus 576,000-byte decoded-audio capacity.

Consequently, the documented approximately 1.09 MiB provider PSRAM budget is not actually guaranteed by the decoded-buffer implementation. Depending on the platform's global allocator configuration, decoded PCM may consume internal heap rather than the intended PSRAM region. The source does not make the required placement guarantee explicit.

**Required before merge:**
1. Give decoded PCM storage an explicit PSRAM-backed allocator or fixed-capacity PSRAM pool.
2. Account for transient decode buffers, container metadata, alignment, and peak simultaneous allocations in the memory budget.
3. Make allocation failure a deterministic session failure, not a partial or silently degraded stream.
4. Add tests for pool exhaustion, allocation failure, cleanup, and peak accounting.
5. Record target telemetry that distinguishes internal heap from PSRAM during a sustained downlink session.

### PR5-02 — Cancellation can race with an in-flight sink submission

**Severity:** High  
**Relevant code:**
- [`DrainDecodedToSink()`](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp#L454-L484)
- [generation abort path](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L324-L363)
- [AudioService submission callback](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L773-L780)

The drain path removes a decoded frame from the queue, releases the queue lock, and then invokes the sink. A concurrent abort can flush the remaining queued frames and advance `playback_turn_id_`, but it cannot retract the frame already removed from the queue.

If the sink callback reads the updated playback turn ID after the abort, the old frame can be submitted using the new ID. The AudioService cancellation floor accepts newer IDs, so this interleaving can allow stale audio to enter playback after cancellation.

Flushing queued frames is not sufficient when a frame is already in flight.

**Required before merge:**
1. Bind the playback/generation identity to the frame before it leaves the protected queue; never assign an old frame the current ID at submission time.
2. Synchronize abort with in-flight sink submission so cancellation has a clear completion boundary.
3. Ensure a frame from a cancelled generation cannot be accepted after abort, even if it was popped before the abort.
4. Add a deterministic concurrency test that pauses between dequeue and sink submission, triggers cancellation, resumes the sink, and proves that no stale frame is accepted.

### PR5-03 — AudioService sink errors can end downlink without failing the session

**Severity:** High  
**Relevant code:**
- [sink result handling](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp#L497-L536)
- [downlink worker](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L806-L812)

When the sink reports `kClosed` or `kError`, `DrainDecodedToSink()` returns false. That path does not set `stream_failed_`. The worker subsequently checks `HasStreamFailure()`, does not observe a failure, and can exit without notifying the session/controller that playback has stopped.

This can leave microphone uplink and the Gemini session running while the downlink worker is gone. The user-facing state may then imply that the conversation remains active even though audio output is no longer being delivered.

**Required before merge:**
1. Convert unexpected sink closure and sink errors into an explicit stream/session failure.
2. Propagate the failure to the session/controller and use the documented recovery/Idle transition.
3. Flush queued audio and release the route/resources through the normal failure path.
4. Add tests for both `kClosed` and `kError`, verifying one explicit failure notification and no apparently healthy session with a dead downlink worker.

### PR5-04 — Shutdown timeouts are ignored before resource destruction

**Severity:** High  
**Relevant code:**
- [session cleanup](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L919-L950)
- [provider destructor](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L75-L90)
- [provider stop path](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L1266-L1276)

Cleanup waits up to three seconds for the downlink task but does not consistently make successful task termination a prerequisite for releasing the route and pipeline. The destructor similarly waits for the session task and then deletes its event group even if the wait timed out.

The provider also has a synchronous HTTP operation with a ten-second timeout. A stop/destruction request while that operation is active can therefore outlast the shorter task-exit wait. Releasing synchronization objects or provider resources while a task may still be using them creates a use-after-free or invalid-lifecycle risk.

**Required before merge:**
1. Treat every task-exit timeout as a shutdown failure, not as successful cleanup.
2. Do not release pipeline/route state or delete event groups and other synchronization objects until all tasks that may access them have definitively terminated.
3. Define a fail-closed recovery behavior if a task cannot be joined within the expected bound.
4. Add deterministic tests for stop/destruction during a blocked or delayed HTTP operation and during downlink shutdown.
5. Ensure repeated Stop/destructor paths remain safe and idempotent.

## 4. Medium-priority findings

### PR5-05 — Native voice generation tracking requires audio in the first model-turn event

**Severity:** Medium  
**Relevant code:** [native voice generation condition](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/firmware/main/ai_service/providers/gemini_live_provider.cpp#L686-L694)

The agreed Feedback 4 behavior is to open native voice generation on the first `serverContent.modelTurn` event, not on `inputTranscription`. The implementation currently requires both `event.has_model_turn` and non-empty `event.audio_chunks`.

A model-turn event that arrives before its first audio chunk therefore does not open the generation tracker at the agreed boundary. The existing cancel-before-first-audio coverage for explicit text generations does not by itself prove the native continuous-microphone path.

This is a narrower implementation condition than the agreed protocol rule.

**Required before merge:**
1. Open native voice generation on the first model-turn event even when that event contains no audio chunks.
2. Add a native voice test with a model-turn event before the first audio chunk, then cancel and deliver late audio/terminal events.
3. Verify that late audio is suppressed for the cancelled generation and that the next valid generation is not accidentally suppressed.

The Feedback 4 protocol adjustment is retained: native real-time voice has continuous microphone uplink and no discrete client request ID, so the generation boundary is the first server model-turn event on the ordered WebSocket stream. This finding does not ask to revert that design.

### PR5-06 — Work-package and CI provenance documentation is stale

**Severity:** Medium  
**Relevant documents:**
- [PR #5](https://github.com/Ele423/StackChan/pull/5)
- [C1 Gemini Live work package](https://github.com/Ele423/StackChan/blob/qubito-c1-pr5-hardening/docs/architecture/gemini-live-work-package.md)

The PR description still labels E3 CI as pending even though the ESP-IDF build and host tests have passed. The C1 work-package document on the PR branch still ends at PR #3 and does not record PR #4/PR #5 implementation status or the exact PR #5 CI run and artifact provenance.

The PR description's 12/12 token-issuer test result is also not one of the PR #5 CI checks shown in the run.

**Required before merge:**
1. Update the work package with the exact PR #5 source commit, CI run URL, host-test result, ESP-IDF target-build result, artifact ID, binary SHA-256, artifact ZIP digest, and expiry.
2. State explicitly that no CoreS3 E4 device validation has been performed.
3. Distinguish the 12/12 token-issuer local test result from checks actually run by PR #5 CI.
4. Correct the PR description's stale CI status.

## 5. Flash-readiness assessment

**C1 remains WAIT. Do not flash Qubito based on this PR or its CI artifact yet.**

In addition to resolving PR5-01 through PR5-06:

- The B2/C1 recovery package and read-only device-state checks must be archived and verified.
- The exact single-slot flashing procedure must be independently reviewed and shown not to overwrite protected bootloader, partition-table, OTA metadata, NVS, or unrelated assets.
- The rollback path must be explicit and usable.
- Any device write or flash operation requires separate, explicit owner approval.
- E4 must record actual CoreS3 runtime evidence, including PSRAM/internal-heap telemetry, task stack high-water marks, sustained audio behavior, cancellation, and recovery.

The generic multi-region esptool command printed by the CI build is not the approved single-slot flash procedure and must not be used as one.

## 6. Recommended disposition

**Request changes.** Keep PR #5 open while the six findings are addressed. After the fixes, review the updated head commit and its matching CI run. Only then proceed to a separate recovery-package and flash-readiness checkpoint.

This review does not authorize merging, flashing, or any device operation.

## 7. Scope and evidence boundary

This was a read-only review of PR #5 source, its stated test coverage, PR metadata, and the available GitHub Actions evidence for head commit `a016078c6534afeef975b3ae4b541733bfd4a20b`.

No firmware or source files were changed as part of the review. No tests or builds were launched, no workflow was triggered, no PR review/comment was submitted, and no hardware/device operation was performed. The only repository write associated with publishing this report is this review document and its index entry.

A passing CI build is not CoreS3 device validation.
