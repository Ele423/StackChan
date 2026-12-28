# C1 PR #6 — Claude Review 1 (PSRAM Task Stacks: head `60fba4a` / CI run `#52394655486`)

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#6 — PSRAM task stacks, WithCaps lifecycle and diagnostics](https://github.com/Ele423/StackChan/pull/6)  
**Reviewed head:** `60fba4ae344063958760666e41df223be269f4b6`  
**CI run:** [#52394655486](https://github.com/Ele423/StackChan/actions/runs/52394655486)  
**Base:** `qubito-c1-provider-framework` at `8aa723360b4fc7509e91e80d1801a77060007c7d` (merged PR #5)  
**Responds to:** [Gemini PR #6 Review Handoff](handoff_C1_PR6_ChatGPT_Claude_2026-12-28.md) (main `663de2c`) and [ChatGPT PR #6 Review 1](review_C1_PR6_ChatGPT_2026-12-28_Review-1.md)  
**Review type:** Read-only source review against the ESP-IDF v6.1.1 and esp-sr sources, CI check, and local host-test and sanitizer runs  
**Disposition:** **APPROVE PR #6 FOR MERGE AS A SOURCE CHANGE. One small timing fix is recommended (§3.1). C1 device readiness remains WAIT until the E4 run in §5 passes.**

---

## 1. Verdict

The diagnosis in the handoff matches the run9 log and the code. PR #6 fixes it the way I recommended after run9: both Gemini task stacks move to PSRAM, the TCBs stay internal, and every task created WithCaps is deleted WithCaps. The downlink is reaped by its peer, and the ordering from PR #5 is kept. I found no merge blocker. I agree with ChatGPT PR #6 Review 1.

The four points from my post-run9 assessment are checked in §2. Two small items are in §3.

## 2. My four post-run9 points, checked

| Point | Result |
|---|---|
| **Cache-off flash work on a PSRAM stack (AFE start-up)** | **Safe with today's partition table.** On the session task, `AcquireExternalAudioRoute` → `InitializeAudioEngine` → `AfeAudioEngine::Initialize` calls `esp_srmodel_init("model")` when no model list is passed in. In esp-sr, that function memory-maps a partition labelled `model` (`esp_partition_mmap`), and ESP-IDF v6.1.1's `esp_mmu_map` stops the cache while mapping. That would be unsafe on a PSRAM stack. However, `firmware/partitions.csv` has **no `model` partition**, so `esp_partition_find_first` returns NULL and nothing is mapped. This matches run9's "detector: none". Nothing else in either task writes NVS, writes or erases flash, or touches OTA, and the credentials are read in `initialize()` on the caller's task. See §3.2 for the maintenance note. |
| **Self-delete with `vTaskDeleteWithCaps(nullptr)`** | **Understood and acceptable.** In ESP-IDF v6.1.1 (`idf_additions.c`), a self-delete creates a temporary cleanup task with an **internal** `configMINIMAL_STACK_SIZE` stack, and calls `abort()` if it cannot. PR #6 avoids this for the downlink by suspending it and having the session task reap it with a peer `vTaskDeleteWithCaps(handle)`. The session task still self-deletes, but only after the WebSocket, the downlink, the audio route and the PSRAM pool are released, and its own 12 KiB no longer sits in internal RAM. In the "Audio stuck" path, the route and pipeline are deliberately retained, so internal headroom there is lower. That self-delete should be watched on the device (§5, item 5). |
| **Internal headroom for TLS** | **Expected to improve; not yet measured.** mbedTLS already allocates in PSRAM (`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, dynamic buffers). Removing both stacks from internal RAM returns about 20 KiB plus fragmentation relief. The TLS receive task (4 KiB internal stack), the TCBs (internal) and the Wi-Fi/lwIP buffers still need internal RAM. Measurement is §5. |
| **Telemetry** | **Closed.** `largest_int` and `largest_psram` are logged at `init`, `pre_session_task`, `pre_downlink_task`, `post_tls`, `session_start`, `session_tick`, `session_end` and `session_end_timeout`. Each task logs `psram_stack` at entry, and task-create failures log the return code, caps, TCB size, heap figures and a classified cause. |

**Lifecycle detail checked:**
- `xTaskCreatePinnedToCoreWithCaps` allocates the TCB with `pvPortMalloc` (internal) and the stack with the given caps.
- `prvTaskDeleteWithCaps` suspends the target, waits until it is not running on any core, deletes it and frees both buffers.
- The downlink parks in `vTaskSuspend` only *after* `publishDownlinkExit()`. `eTaskGetState()` reports a task blocked on a mutex or event as `eBlocked`, not `eSuspended`. So `eSuspended` reliably means "parked after its last access to the provider".
- A reap timeout latches the fault without deleting, and the route and pipeline are kept.

## 3. Items

### 3.1 The 200 ms reap timeout counts loops, not milliseconds (recommended, small)

`WaitAndReapSuspendedCapsTask(…, EspSleepMs, 200, 1)` sleeps 1 ms per poll and adds 1 to its counter. `EspSleepMs(1)` is `vTaskDelay(pdMS_TO_TICKS(1))`. `firmware/sdkconfig.defaults` does not set `CONFIG_FREERTOS_HZ`, and ESP-IDF v6.1.1 defaults it to **100 Hz**, so `pdMS_TO_TICKS(1)` is 0 and each "1 ms sleep" is only a yield. The "200 ms" bound is really 200 yields.

In practice the downlink runs at the first yield (same core, same priority), so this should not trigger. But if higher-priority work holds core 0, the bound could expire in well under 200 ms. That would falsely latch "Audio stuck — please restart Qubito" at the end of a normal session.

**Fix (one line):** poll in whole ticks (for example `poll_ms = 10`), or measure the deadline with `esp_timer_get_time()`. Please confirm the effective `CONFIG_FREERTOS_HZ` in the generated `sdkconfig`. If it is 1000, the code is already correct, but the fix is still harmless.

### 3.2 Keep the "no `model` partition" assumption visible (maintenance note)

The PSRAM-stack safety of the session task depends on AFE start-up never memory-mapping flash on that task. Today that holds only because there is no `model` partition and wake word is off.

Record this in the work package next to the existing cache-disabled audit. If a `model` partition or a wake-word or VADNet model is ever added, either load the models on an internal-stack task at boot and pass the list in, or move the route acquisition off the PSRAM-stack task.

### 3.3 Agree with ChatGPT on the sdkconfig evidence

The decisive proof that the application saw `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y` is the `#error` guard compiling. The bootloader-subproject log line is not that proof.

For context, ESP-IDF v6.1.1's Kconfig already defaults this option to `y` on every target except the original ESP32. That explains why the HAL's IMU and head-touch PSRAM-stack tasks worked before this line was added. Setting it explicitly is harmless and documents the dependency.

## 4. Evidence

- **CI:** run `#52394655486` reports `head_sha` = `60fba4ae…`. Both jobs passed. Artifact `18091848559`, digest `sha256:73b9e26b…d39f`, expires 2027-01-11 22:10 UTC (checked through the GitHub API). PR #6 is mergeable into `qubito-c1-provider-framework`.
- **Local, run by Claude on `60fba4a`:** host CTest 7/7. `gemini_downlink_pipeline_test` (118 checks, including the PR6-17a to 17d groups) was clean under ThreadSanitizer on 5 runs and under AddressSanitizer + UndefinedBehaviorSanitizer. Token issuer 12/12.
- **Sources read:** ESP-IDF v6.1.1 `idf_additions.c`, `esp_mmu_map.c` and FreeRTOS Kconfig; esp-sr `model_path.c`; xiaozhi-esp32 v2.5.2 `afe_audio_engine.cc`.
- **Not verified by me:** the binary SHA-256 `b4cd1d02…8a61`. Verify it when archiving the build for flashing.
- **Hardware:** none for PR #6 yet. The host tests use `std::thread`, not FreeRTOS, so they do not exercise the real WithCaps or self-delete paths.

## 5. Next CoreS3 run (E4) — what to log and pass

1. Both entry logs show `psram_stack=1`.
2. `pre_downlink_task` shows `largest_int` comfortably above the TCB size, and both tasks are created.
3. `post_tls`, `session_start` and `session_tick` show `heap_int`, `min` and `largest_int`. The goal is an internal minimum well above run9's 4,748 B.
4. The green light, then one full voice turn with 24 kHz playback. Record `stack_live` and `stack_dl` (high-water marks).
5. A touch stop during a reply, a server interrupt, a stop during a slow token request, and 10 sessions in a row. Every teardown must complete without an `abort()` from the self-delete helper, and `largest_int` must not trend down.
6. Record the commit and binary SHA-256 of the build on the device. Write only to the inactive slot, using the approved single-slot procedure. Never use `idf.py flash` or the generic `esptool` command printed in CI logs. Keep frozen B2 in `ota_1` untouched as the rollback image.

**Evidence boundary:** This document is a source, host-test and CI review. It approves PR #6 as a source change. It does not establish CoreS3 runtime behavior or authorize changing OTA boot selection or flashing Qubito.
