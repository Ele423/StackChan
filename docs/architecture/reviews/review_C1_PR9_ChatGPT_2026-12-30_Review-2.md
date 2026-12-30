# ChatGPT Review 2 — C1 PR #9 Implementation

**Date:** 2026-12-30  
**Reviewed PR:** [#9 — lazy external output resampler & shorter boot config lifetime](https://github.com/Ele423/StackChan/pull/9)  
**Exact reviewed head:** `a201207624d2fde8a78d5ebeca17534e40fce230`  
**Locked plan:** [C1 PR #9 Implementation & Verification Plan, Revision 2](handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md), commit `e8e0bef`  
**Base:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7`  
**Review scope:** Exact PR diff, the four changed files, locked Plan Revision 2, and the reported exact-head CI/local evidence.

## Disposition

**APPROVE PR #9 FOR MERGE AS A SOURCE CHANGE.**

I found no blocking source-level defect in the reviewed four-file change. The implementation follows the locked Revision 2 design: it opens the external output resampler only when an eligible 16 kHz frame actually needs conversion, performs that one-time open under `audio_queue_mutex_`, resets the retained handle on active playback cancellation, and shortens the temporary startup configuration object's lifetime.

This is a source-change approval only. It is not evidence of successful PR #9 hardware behavior, does not close the post-merge XiaoZhi/Gemini acceptance gates, and does not authorize merging or flashing. **Overall C1 device readiness remains WAIT.**

## 1. Exact head, scope, and CI provenance

The comparison from `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` to the reviewed head is one commit ahead and reports exactly these four modified files:

1. `firmware/main/ai_service/external_audio_route_buffers.h`
2. `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch`
3. `firmware/main/hal/board/hal_bridge.cc`
4. `firmware/tests/external_audio_route_test.cpp`

No `sdkconfig`, CMake, or CI workflow file is changed. The patch file continues to carry the upstream AudioService modifications through the existing pinned-patch mechanism; it does not add another tracked source file.

CoreS3 CI run [#52837547438](https://github.com/Ele423/StackChan/actions/runs/52837547438) is successful for the exact PR head. Both reported jobs completed successfully:

- Host unit tests (CMake / CTest).
- Clean pinned-patch application and ESP-IDF CoreS3 firmware build.

Artifact `18277475909` is present. The PR records `DRAM_DATA_BSS = 77,200 B` and `Application::GetInstance()::instance = 3,784 B`, consistent with the PR8 post-merge baseline. These are build-time/static-memory metrics; they do not demonstrate runtime heap recovery or hardware audio behavior.

The clean four-patch application, `git diff --check`, CTest 8/8, ASan+UBSan, five TSan runs, and token-issuer 12/12 are reported by the PR author. I reviewed the source and CI metadata, but did not independently reproduce those local commands. Keep that provenance distinction in the record.

## 2. PR9-01 — lazy resampler slot and trigger

**Approved.**

The new `LazyExternalResamplerSlot<HandleT, Ops>` preserves a single handle-sized member and exposes a clear lock contract. `EnsureOpenLocked()` initializes only when empty, publishes a valid handle only on successful open, closes a non-null candidate returned with an error, and leaves the slot empty after failure. The compile-time size assertion ties the wrapper's size to the ESP handle type.

The patched `SubmitExternalPcm()` checks service state, codec/rate/length validity, nonzero identifiers, active route/lease/session, cancellation state, turn transition, sequence ordering, and queue capacity before attempting the lazy open. It mutates turn/sequence/queue state only after the open succeeds. Thus duplicate, stale, cancelled, unsupported, turn-blocked, and queue-full frames do not trigger the allocation. A failed open returns `kUnsupportedFormat` without committing the frame or playback state.

The trigger is correctly limited to the first eligible 16 kHz frame where the codec's native output rate differs from 16 kHz. Native-rate playback and XiaoZhi do not open this resampler. The slot remains allocated across route release and is detached under the mutex and closed outside it during AudioService teardown.

The provider's existing `kUnsupportedFormat` handling is fail-closed: it clears the pending sequence and reports a sink error rather than enqueueing partial or stale audio. No provider source change was needed.

## 3. Locking, output, cancellation, and teardown

**Approved.**

The selected open-under-lock design is implemented consistently with Revision 2:

- `SubmitExternalPcm()` performs eligibility checks and `EnsureOpenLocked()` in one `audio_queue_mutex_` critical section.
- `AudioOutputTask()` snapshots the handle under that mutex before marking output in flight and using the handle outside the lock.
- `CancelExternalPlayback()` clears queued frames, waits until `output_in_flight_` is false, resets the existing handle under the mutex, and retains it for later turns.
- Route release does not close the handle.
- AudioService teardown detaches the handle under the mutex and closes it after releasing the mutex.

The reset is correctly placed after the output-in-flight barrier, so it does not race the output task's resampler processing. The open and failure log messages are present and one-time success logging is controlled by the slot's `opened_now` result.

Revision 2's caller-quiescence boundary is also reflected in the code comments and host harness: the stopped flag is not represented as a substitute for C++ object-lifetime safety, and tests join worker threads before object destruction. The firmware ownership rationale is documented in the locked plan. This is a documented owner shutdown contract, not a new in-flight submitter reference-counting mechanism; future code that introduces an actual AudioService destruction path must preserve the provider-quiescence ordering.

## 4. Capability reporting

**Approved.**

`GetExternalAudioFormat()` now reports 16 kHz playback capability based on the availability of a valid codec output rate, not whether the lazy resampler has already been allocated. The Revision 2 audit identifies the only firmware caller as Gemini Live and records that it does not consume `supports_16k_playback`. The provider consumes the native playback rate instead. This removes the lazy-allocation/capability-state coupling without requiring a provider change.

## 5. PR9-02 — startup configuration lifetime

**Approved.**

`load_initial_service_mode_selection()` owns the temporary `QubitoAIConfig`, returns only the two booleans needed by startup, and returns before `app.Initialize()`. The configuration object's strings therefore leave scope before application initialization and the non-returning `app.Run()` loop. Comparing the old and new startup paths shows that the XiaoZhi/external-service selection and unreadable-settings behavior are preserved.

The expected runtime-memory benefit is not claimed from source inspection. It must be measured at the same post-merge CoreS3 checkpoints against `362a394` and Frozen B2.

## 6. Host-test evidence boundary and non-blocking observation

The six PR9 test cases cover the intended helper and modeled lifecycle: no-open native paths, first eligible conversion, reuse across leases, pre-open rejection and failure recovery, cancel reset without close, and concurrent submit/output/cancel with caller-quiesced teardown.

As the plan correctly states, `MockAudioRouteHarness` models the locking and lifecycle; it does not compile or execute the actual ESP-IDF AudioService translation unit. The CoreS3 CI build proves that the pinned patch applies and compiles, not that the actual target runtime interleavings have been exercised. This is an accepted evidence boundary, not a merge blocker, because the actual patch was separately inspected and the plan retains mandatory hardware gates.

One small test-strength note: the concurrent-submit test launches multiple submitters, but it does not deterministically hold the first `Ops::Open()` while another submitter reaches the same admission point. Therefore `max_concurrent_opens == 1` is consistent with the locking design but is not, by itself, a deterministic contention proof. The single-open property is structurally enforced by the harness mutex and production `audio_queue_mutex_`; no code change is required for this review. A future test refinement could use a controlled blocking mock open to make the contention schedule explicit.

The one-time open occurs while holding the shared audio queue mutex. That is the deliberate Revision 2 choice and avoids detached-open TOCTOU and lifetime complexity. Its actual lock-hold duration is not established by host mocks or CI. The post-merge hardware exercise should watch for any first-conversion-frame capture/playback disruption if a real 16 kHz external provider is introduced; do not add permanent profiling or broaden this PR to do so.

## 7. Required post-merge evidence remains open

PR #9 source approval does not close the planned hardware acceptance gates. After merge and only under separate owner authorization for device operations, preserve the exact firmware provenance and perform the planned same-build comparisons:

1. Cold-boot memory checkpoints against `362a394` and Frozen B2, including After board/audio init and minimum internal SRAM.
2. At least two XiaoZhi regression runs, retaining full logs and comparing UDP `errno=12`, active-session memory, minimum memory, and idle recovery.
3. Gemini Live regression with three route leases, reuse checks, zero resampler-open logs on native 24 kHz playback, voice turns, at least one verified server-side barge-in, clean teardown, and heap/stack telemetry.
4. Review the resulting evidence before PR #10 or other independent work.

Do not claim PR #9 eliminates all `EspUdp errno=12` events. Do not infer device readiness from CI or the static DRAM/BSS metric.

## Final sign-off

**PR #9: APPROVE FOR MERGE AS A SOURCE CHANGE.**  
**C1 device readiness: WAIT.**  
**No merge, OTA selection change, firmware flash, or device action is authorized by this review.**
