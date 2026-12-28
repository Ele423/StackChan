# C1 PR #6 — ChatGPT Review 1 (Independent Implementation Review)

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#6 — PSRAM task stacks, WithCaps lifecycle and diagnostics](https://github.com/Ele423/StackChan/pull/6)  
**Reviewed head:** `60fba4ae344063958760666e41df223be269f4b6`  
**Base:** `qubito-c1-provider-framework` at `8aa723360b4fc7509e91e80d1801a77060007c7d`  
**Handoff:** [Gemini PR #6 Review Handoff](handoff_C1_PR6_ChatGPT_Claude_2026-12-28.md), published on main at `663de2c1c1ad3ed9abfa9920b554e1b5118bf6bb`.

**Technical disposition: APPROVE PR #6 FOR MERGE AS A SOURCE CHANGE. C1 DEVICE READINESS REMAINS WAIT. DO NOT FLASH.**

This review covers the exact PR #6 head and all seven changed files. It is an independent source/build review, not a physical-device validation. No source files, PR branch, workflow, firmware, OTA selection, or device state were changed by this review.

---

## 1. Executive assessment

PR #6 addresses the concrete failure observed on the first CoreS3 E4 attempt: after AFE initialization, the largest contiguous internal block was 7,680 bytes, below the 8,192-byte internal stack request for `gemini_downlink`. The proposed change moves only the `gemini_live` (12 KiB) and `gemini_downlink` (8 KiB) stacks to PSRAM while retaining their TCBs in internal RAM.

I reviewed the implementation in:

- `firmware/main/ai_service/providers/gemini_live_provider.cpp`
- `firmware/main/ai_service/providers/gemini_live_provider.h`
- `firmware/main/ai_service/providers/gemini_downlink_pipeline.cpp`
- `firmware/main/ai_service/providers/gemini_downlink_pipeline.h`
- `firmware/sdkconfig.defaults`
- `firmware/tests/gemini_downlink_pipeline_test.cpp`
- `docs/architecture/providers/gemini-live-work-package.md`

I found no source-level blocker to merging this bounded change. The task-creation API and deletion pairing are correct for ESP-IDF, the downlink peer-reap sequence is materially safer than an uncoordinated self-delete, failure paths preserve the existing fail-closed policy, and the change does not touch display, motion, personality, Setup UI, HAL, or pinned XiaoZhi patches.

The approval is deliberately limited to the source change. PR #6 has not been exercised on CoreS3 silicon. The fix is not yet proven to create both tasks successfully after AFE initialization, nor to sustain a Gemini Live session.

## 2. Task-stack allocation and API pairing

**Result: ACCEPTED.**

Both task creations use:

- `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`
- Explicit stack sizes in bytes: 12,288 for `gemini_live` and 8,192 for `gemini_downlink`.
- `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, with compile-time guards for both `CONFIG_SPIRAM` and `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM`.

The ESP-IDF 6.1.1 implementation allocates the TCB through the internal-memory allocator and allocates the stack with the requested memory capabilities. The code therefore reclaims the large contiguous internal stack blocks while preserving the required internal TCB allocation. The use of the pinned WithCaps API is consistent with the ESP-IDF implementation and API contract.

The runtime `esp_ptr_external_ram(&stack_probe)` check is a useful device-side confirmation that each running task's stack is actually in external RAM. It is not a substitute for the first hardware run, but it is the right diagnostic to retain.

## 3. Downlink exit, suspension, and peer deletion

**Result: ACCEPTED.**

The revised downlink lifecycle has the required ordering:

1. `runDownlinkTask()` returns, destroying its function-local objects.
2. The task publishes its exit event and marks the lifecycle gate exited.
3. The task suspends itself and remains suspended.
4. `gemini_live` waits for the lifecycle notification, then separately polls until FreeRTOS reports `eSuspended`.
5. Only then does the session task call peer-context `vTaskDeleteWithCaps(downlink_handle)`.
6. The AudioService route and provider PSRAM pool are released only after the downlink task has been reaped.

This distinction between “the worker published exit” and “the worker is now safe to delete” is important. The second state check closes the race between exit publication and the actual suspend operation. If the task does not reach the suspended state within the bounded wait, the code does not delete it speculatively; it latches the shutdown fault and retains the route/pipeline rather than risking use-after-free.

The local ownership of `downlink_handle` in `runSessionTask()` also avoids reintroducing shared cross-task handle state.

## 4. Session-task self-deletion: understood residual dependency

**Result: ACCEPTED WITH A DEVICE-VALIDATION REQUIREMENT.**

The session task ends with `vTaskDeleteWithCaps(nullptr)`. I checked the ESP-IDF 6.1.1 implementation, not just the API declaration: the self-delete path creates a temporary cleanup task using ordinary `xTaskCreatePinnedToCore()` and `configMINIMAL_STACK_SIZE`; if that helper task cannot be created, ESP-IDF aborts. This is why peer deletion is preferable where a suitable owner task exists.

The PR correctly avoids this self-delete path for `gemini_downlink`. For `gemini_live`, the implementation first closes the WebSocket, reaps the downlink task, releases the AudioService route and provider buffers, and only then reaches the self-delete path. Moving the 12 KiB session stack to PSRAM should further improve internal-heap headroom. The prior `run9.log` cleanup evidence also showed internal SRAM recovering after route teardown, but that is evidence from the pre-PR #6 firmware, not a measurement of the new lifecycle.

This is not a merge blocker: the code makes the required cleanup ordering explicit, and the available pre-PR #6 memory evidence suggests adequate headroom. However, the first PR #6 hardware run must capture the `session_end` `heap_int` and `largest_int` values and demonstrate repeated session teardown without an abort. Do not treat the host `std::thread` simulation as proof of the ESP-IDF helper-task allocation path.

## 5. PSRAM cache-disabled safety

**Result: ACCEPTED FOR THE DOCUMENTED C1 SCOPE; KEEP THE AUDIT AS A MAINTENANCE REQUIREMENT.**

ESP-IDF 6.1.1 documents the key restriction: external RAM is inaccessible while the flash cache is disabled, so a PSRAM-backed task stack must not be accessed during that interval. The provider audit records that neither `gemini_live` nor `gemini_downlink` performs NVS writes, flash writes/erases, or OTA operations, and that the identified flash-writing paths are outside these task call paths. The audit also records the existing Wi-Fi NVS configuration and the boot-time-only OTA-validity call.

That reasoning is consistent with the documented restriction, provided the two PSRAM-stack tasks themselves never enter a flash/cache-disabled operation. The documented residual interaction involving other firmware NVS writers and `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` is appropriately kept visible and out of the C1 claim. This audit must be revisited if future provider callbacks or task call paths add NVS, OTA, flash, or sleep-transition operations.

References:
- [ESP-IDF 6.1.1 ESP32-S3 external RAM restrictions](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-guides/external-ram.html)
- [ESP-IDF v6.1.1 WithCaps task implementation](https://github.com/espressif/esp-idf/blob/v6.1.1/components/freertos/esp_additions/idf_additions.c)

## 6. Diagnostics and failure behavior

**Result: ACCEPTED.**

The PR adds useful observability for the exact failure being addressed:

- `largest_int` and `largest_psram` alongside free/minimum heap measurements.
- Task-creation failure classification, raw FreeRTOS return code, requested stack size, caps, TCB size, and `args_ok`.
- Runtime `psram_stack` verification at task entry.
- Downlink stack high-water tracking.
- A bounded suspend wait with a fail-closed fault path.

The task-create classifier is diagnostic rather than authoritative: heap snapshots cannot prove the allocator's exact failure cause in every fragmentation/interleaving case. The raw return code and complete heap metrics are therefore important and should remain in the logs.

The added host tests cover classification, injected PSRAM allocation failures, suspended-before-delete ordering, timeout behavior, and repeated simulated lifecycle cycles. The report correctly distinguishes those tests from actual FreeRTOS runtime behavior.

One evidence wording clarification: the only explicit `TASK_CREATE_ALLOW_EXT_MEM` Kconfig note I found in the captured CI log is emitted during the bootloader subproject configure and says the option is “not visible (disabled dependency)” there. That bootloader note is not positive proof of the application configuration. The stronger proof is that the application translation unit containing the explicit `#error` guard compiled successfully, which establishes that the application compile saw the option enabled. The handoff should describe the compile-time guard as the decisive evidence rather than presenting the bootloader note as an application-config confirmation.

## 7. CI and provenance

### GitHub Actions — exact reviewed head

- **Head:** `60fba4ae344063958760666e41df223be269f4b6`
- **CI run:** [#52394655486](https://github.com/Ele423/StackChan/actions/runs/52394655486)
- Host CMake/CTest: **PASS, 7/7**
- ESP-IDF 6.1.1 CoreS3 target build: **PASS**
- Firmware artifact upload: **PASS**
- Firmware binary: **3,886,400 bytes**
- Firmware SHA-256: `b4cd1d0281dd2680f7ff8dc05a2734da2b57b71d0b3e04152be7005ec1968a61`
- Artifact: `qubito-c1-cores3-firmware`, ID `18091848559`
- Artifact ZIP size: `2,339,484` bytes
- Artifact ZIP SHA-256: `73b9e26b15c521b5b1588f50eca30e6f4b24dab08f195594da652385ab88d39f`
- Artifact expiry: `2027-01-11T22:10:13Z`

The host and target-build jobs both completed successfully for the exact reviewed head. The build log prints a generic multi-region flash command; it is build output only and is **not** an approved device-writing command.

### Separately reported local verification

The handoff records owner-executed Ubuntu 24.04 results:

- Standard CTest: 7/7.
- ASan + UBSan CTest: 7/7.
- TSan stress: 5/5.
- Token-issuer Python tests: 12/12.

These are recorded as owner-reported results. I did not independently execute those local test suites.

## 8. Required CoreS3 E4 validation after merge

PR #6 has **zero hardware validation**. The following remain required before claiming that the memory fix works on Qubito:

1. Confirm both task-entry logs report `psram_stack=1`.
2. Confirm the post-AFE `largest_int` headroom supports the internal TCB allocations and that neither task creation fails.
3. Reach TLS/WSS `setupComplete` and `LISTENING`, then verify real microphone uplink and 24 kHz playback.
4. Record `stack_live` and `stack_dl` high-water marks under sustained audio, with adequate margin. The 8 KiB downlink stack remains provisional until this measurement exists.
5. Exercise repeated start/stop and the existing interruption, route-loss, network-loss, and slow-token-mint stop cases.
6. Verify normal teardown restores the AudioService route and heap, and that no task, stack, or pipeline allocation is leaked.
7. Verify the fail-closed timeout path does not free resources while a downlink task may still be using them.

These are E4 device gates, not evidence supplied by a successful target build.

## 9. Final recommendation

**PR #6: APPROVE FOR MERGE AS A SOURCE CHANGE.**

The implementation is bounded, the task-stack API use and lifecycle pairing are correct, the fail-closed cleanup behavior is preserved, the exact reviewed head has passing host and ESP-IDF CI, and the remaining concerns are explicitly identifiable device-validation requirements rather than unresolved source blockers.

**Overall C1 device readiness: WAIT. Do not flash Qubito based on this review.**

Merging PR #6 does not establish E4 success or authorize OTA boot-selection changes or firmware writes. Keep the frozen B2 recovery slot untouched and follow a separately reviewed, owner-approved device runbook before any subsequent flash operation.
