# ChatGPT Review 1 — C1 PR #9 Implementation & Verification Plan

**Date:** 2026-12-30  
**Reviewed plan:** [handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md](../handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md)  
**Plan revision:** `eb0c765`  
**Review scope:** Plan and relevant current C1 source/patch/test structure only. This is not a source-code review of a PR #9 implementation.

## Disposition

**APPROVE THE PR #9 PLAN WITH THREE REQUIRED CLARIFICATIONS BEFORE IMPLEMENTATION.**

The proposed work is appropriately narrow and directly addresses the measured internal-DRAM regression without expanding into unrelated audio, network, or provider redesign. The four-file scope and the separation between host evidence and post-merge CoreS3 acceptance are sound.

This approval is for the plan only. It does not approve implementation, PR merge, firmware flashing, or C1 device readiness. Overall C1 readiness remains **WAIT**.

## 1. Scope control — approved

The proposed four tracked files are appropriate:

1. `firmware/main/ai_service/external_audio_route_buffers.h` — introduce the lazy resampler slot/helper.
2. `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` — remove eager external-output resampler initialization and implement lazy lifetime/locking behavior in the patched AudioService.
3. `firmware/main/hal/board/hal_bridge.cc` — shorten the lifetime of the temporary `QubitoAIConfig` and its owned strings in `start_xiaozhi_app()`.
4. `firmware/tests/external_audio_route_test.cpp` — add focused host coverage for the lazy slot and lifecycle behavior.

The patch file modifies the upstream AudioService files through the existing patch mechanism; that does not add further tracked source files to the PR scope.

Keep the following explicit exclusions:

- No `sdkconfig.defaults`, generated sdkconfig, CMake, or CI workflow changes.
- No permanent profiling or diagnostic code.
- No Gemini provider, configuration-loader, NVS schema, B2, or Pilot changes.
- No unrelated TLS/WSS, Wi-Fi, UDP, task-stack, or general audio redesign.

Any need to exceed this scope should be raised as a separate proposal rather than folded into PR #9.

## 2. PR9-01 lazy-allocation trigger — approve first eligible conversion frame

The resampler should be opened on the **first valid external 16 kHz playback frame that actually requires conversion** from the native output rate. It should not be opened merely because an external audio route is acquired.

Expected behavior:

- XiaoZhi playback does not allocate the external resampler.
- Gemini Live native 24 kHz playback does not allocate the external resampler.
- An eligible external 16 kHz frame requiring conversion causes one lazy open.
- Once opened, the resampler is retained for the lifetime of the AudioService, including across route release and reacquisition.
- The slot is closed only during AudioService teardown.

This trigger is the right boundary: route acquisition is not proof that conversion will ever be needed, and allocating at that point would weaken the intended memory recovery.

### Required clarification 1 — validate eligibility before opening, then revalidate

The plan should make the pre-open validation complete enough that an ineligible frame cannot trigger allocation.

Before calling detached open, validate under the existing synchronization contract, as applicable:

- service and route state;
- lease/session identity and cancellation/turn validity;
- frame format and length;
- sequence/order eligibility and any turn-transition rules;
- queue capacity / admission eligibility.

Then release the mutex and perform the potentially expensive open. After reacquiring the mutex, revalidate all state that could have changed while the lock was released before adopting the handle or enqueueing the frame.

If state changed during open, the newly opened handle must be safely closed or otherwise disposed of outside the mutex, and the stale frame must not be enqueued.

This avoids allocating on duplicate/out-of-order frames, invalid turn transitions, or frames that could not be admitted because the queue was already full. It also closes the time-of-check/time-of-use gap created by detached open.

### Required clarification 2 — capability reporting must not depend on allocation state

The existing `GetExternalAudioFormat()` behavior partly derives 16 kHz playback support from whether the resampler handle has already been allocated. That is incompatible with a lazy resource: a supported conversion path can exist before its resource is opened.

Change the reported support to describe **conversion capability**, not current allocation state. Before implementation, inspect all consumers of `supports_16k_playback` and any equivalent format/capability fields. Confirm that none interpret the flag as proof that a resampler handle is already present or immediately usable without lazy initialization.

A grep for direct resampler-pointer access alone is not sufficient; review the semantic use of the capability flag throughout the call path.

Also document the concurrency assumption for `esp_ae_rate_cvt_open()`: either establish that concurrent opens are supported by the underlying ESP audio library, or serialize/constrain opening so only one detached open can be in progress. A host mock cannot establish the thread-safety of the ESP implementation.

## 3. Locking and teardown contract — approved subject to lifecycle clarification

The proposed use of the existing `audio_queue_mutex_` is appropriate. The intended contract should be explicit:

- The mutex protects slot state and publication/lookup of the resampler handle.
- Potentially blocking open and close operations happen outside the mutex.
- A successfully opened handle is adopted once under the mutex.
- AudioOutputTask snapshots the route/handle under the mutex and performs output processing outside it, with the existing `output_in_flight_` mechanism protecting teardown.
- Route release does not close the retained resampler.
- AudioService destruction waits for in-flight output to finish, detaches the handle while synchronized, and closes it outside the mutex.
- The wrapper should preserve the intended handle representation/size, with a compile-time assertion where the plan specifies one.

### Required clarification 3 — submitter lifetime must be quiesced before destruction

A post-open `service_stopped_` recheck is useful, but it does **not by itself** protect an in-progress `SubmitExternalPcm()` call from the AudioService object being destroyed while that caller is outside the mutex in `OpenDetached()`.

Before implementation, state and verify one of these lifecycle guarantees:

1. All provider submitters/callbacks are stopped and quiesced before AudioService destruction can begin, and the owner shutdown order guarantees this; or
2. Add an in-flight submitter lifetime barrier so destruction waits for active submit calls as well as active output work.

Do not claim that the stopped flag alone eliminates concurrent object-destruction races. The destructor must not run while an object method is still executing unless a real lifetime protocol guarantees that this cannot happen.

For host tests, exercise a blocked detached open racing with route release/stop and verify that the late result is either safely adopted under valid state or closed without enqueuing stale audio. Do not deliberately race a C++ destructor against an active method call: that is undefined behavior, not a valid concurrency test. Test the documented caller-quiescence protocol instead.

## 4. Host tests and sanitizer evidence — approved with boundaries

The six proposed focused cases are appropriate:

- **PR9-01:** no resampler allocation on XiaoZhi/native-output paths.
- **PR9-02:** first eligible 16 kHz conversion frame opens exactly once.
- **PR9-03:** handle reuse across frames and route sessions.
- **PR9-04:** stale submissions rejected; allocation failure is fail-closed and recovery behavior is verified.
- **PR9-05:** duplicate/concurrent open attempts and shutdown adoption do not leak or double-close handles.
- **PR9-06:** concurrent submit/output/cancel/release lifecycle remains safe, including a blocked detached open and state changes while the lock is released.

The planned validation set is reasonable:

- Host CMake/CTest: 8/8.
- ASan + UBSan.
- TSan: five consecutive clean runs.
- Token issuer tests: 12/12.
- Clean application of all four patches and `git diff --check`.
- Exact-head ESP-IDF 6.1.1 CoreS3 build.

**Evidence boundary:** `MockAudioRouteHarness` does not compile or execute the actual ESP-IDF AudioService translation unit. These tests can validate the shared helper and modeled lifecycle, but they do not independently prove every mutex, callback, and teardown decision in the patched AudioService. Review the actual patch source, then rely on the target build and hardware acceptance tests for the remaining integration evidence.

Also check the provider's handling of an allocation failure returned as `kUnsupportedFormat`. Confirm that a transient resource-allocation failure is not accidentally treated as a permanent format incompatibility or routed into an inappropriate recovery path. The failure should be explicit and fail-closed, with no stale or partially converted audio enqueued.

## 5. PR9-02 config lifetime — approved

The proposed narrow lifetime reduction in `start_xiaozhi_app()` is sound:

- Read persisted configuration before `app.Initialize()`.
- Extract only the values needed afterward, including `config_loaded` and `xiaozhi_selected`.
- Let the `QubitoAIConfig` object and its owned strings leave scope before `app.Initialize()`.
- Preserve provider-selection behavior and existing unreadable-settings/error behavior.
- Do not change `LoadQubitoAIConfig()`, `StartConfiguredAIService()`, the NVS schema, or unrelated startup behavior.

The expected memory effect must be measured, not inferred solely from lexical scope. In particular, compare the actual **After board/audio init** checkpoint with the established `362a394` and Frozen B2 baselines under the same measurement conditions.

## 6. Post-merge hardware acceptance — approved

The proposed post-merge gates are appropriate and should remain mandatory before PR #9 is treated as device-validated:

1. **Cold-boot memory comparison:** measure the same checkpoints against `362a394` and Frozen B2, including the After board/audio init checkpoint and minimum internal SRAM.
2. **XiaoZhi regression:** perform at least two scripted runs. Compare UDP `errno=12` frequency, active-session memory, minimum memory, and idle recovery. Preserve complete logs and exact firmware provenance.
3. **Gemini Live regression on the same PR #9 build:** exercise three route leases; verify resampler reuse without new PSRAM allocation on reuse; verify native 24 kHz playback does not open the resampler; complete voice turns; demonstrate at least one verified server-side barge-in; and verify clean teardown, idle recovery, memory, and task-stack telemetry.
4. Review and disposition the resulting evidence before PR #10 or other independent work begins.

Do not describe PR #9 as eliminating all `EspUdp errno12` failures unless the hardware evidence actually supports that conclusion. PR9-01 and PR9-02 target specific memory costs; they are not a general network-memory fix.

A successful CI build is necessary but does not authorize flashing and does not close the hardware acceptance gates.

## Final sign-off

**Plan: APPROVED WITH CLARIFICATIONS.**

Before writing PR #9 code, Gemini should update the plan or explicitly record agreement on these three points:

1. Complete frame/sequence/queue eligibility checks before detached open, followed by state revalidation before adoption/enqueue.
2. A concrete provider-submitter quiescence or in-flight lifetime guarantee covering AudioService destruction.
3. Capability-based 16 kHz reporting, plus an explicit concurrency guarantee for the underlying resampler open operation.

With those clarifications, proceed with the narrowly scoped implementation and the stated host/CI evidence. Do not broaden the PR.

**C1 overall device readiness remains WAIT.** This review authorizes neither PR implementation nor merge nor firmware flashing; those remain separate decisions.
