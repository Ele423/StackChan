# C1 PR #8 — Claude Review 1 (head `501c6ea` / CI run `#52634343695`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#8 — XiaoZhi internal SRAM recovery](https://github.com/Ele423/StackChan/pull/8) (`qubito-c1-pr8-xiaozhi-sram-recovery` → `qubito-c1-provider-framework`)  
**Reviewed head:** `501c6ead699192345b0b57f277e9e39bae71dcce`  
**Base:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a`  
**CI run:** [#52634343695](https://github.com/Ele423/StackChan/actions/runs/52634343695)  
**Checked against:** [Claude E4 XiaoZhi Review 2](review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-2.md) §4  
**Review type:** Read-only source review, with all four xiaozhi-esp32 patches applied to upstream `v2.5.2` at both `b055f40` and `501c6ea` and the resulting `audio_service.{h,cc}` compared. Also local host tests and sanitizers, and a read of the CI job log.  
**Disposition:** **ONE CHANGE, THEN APPROVE.** The design meets all four Review 2 asks, and CI shows the memory is recovered. One defect must be fixed before merge: the PSRAM allocation can return a 4-byte-aligned block, which the code's own 8-byte alignment check then rejects. That can stop Gemini Live from starting (PR8-01). C1 device readiness stays WAIT until the post-merge XiaoZhi and Gemini runs pass.

---

## 1. Verdict

PR #8 does what was agreed, and it does it carefully. The internal `.bss` is back to B2's level, XiaoZhi's playback path is unchanged, and the new code fails closed. The one problem is an allocator detail that host tests cannot catch, because host `operator new` always returns 16-byte-aligned memory.

## 2. Review 2 asks — all met

| Ask | Result at `501c6ea` |
|---|---|
| **1. Allocate once in PSRAM; don't free on release** | Met. `LazyExternalBufferSlot` allocates on the first successful `AcquireExternalAudioRoute()`, outside `audio_queue_mutex_`. It is published under the lock with a re-check, so a racing duplicate is freed. It is kept across releases (`clear()` only) and freed only in `~AudioService()` after `output_in_flight_` drains. XiaoZhi never allocates. Every access path is null-checked under `audio_queue_mutex_`, including the `AudioOutputTask` and `PopExternalCapturedPcm` wait predicates and `IsIdle()` / `IsPlaybackDrainedLocked()`. |
| **2. Contain the `AudioTask` split** | Met. `AudioTask` is back to the B2 layout. External frames use a new `ExternalPlaybackFrame`. In the applied source, XiaoZhi's branch of `AudioOutputTask` does the same as before: progress callback, then `OutputData(task.pcm)`, and the server-AEC timestamp. The external lease, generation, session and turn check was moved into `ShouldOutputExternalPlaybackFrame()` with the same conditions, and is unit-tested. |
| **3. CI size guard** | Met. The CoreS3 job reads `.dram0.data` / `.dram0.bss` and fails if `Application::GetInstance()::instance` exceeds 3,900 B. |
| **4. Set expectations** | Met. The PR description says PR #8 targets only the static gap, leaves the ~808 B dynamic delta untouched, and that hardware validation decides whether `errno=12` is fully resolved. |

**Handoff gate §8 item 3 (no access to freed or stale buffer storage):** confirmed from the applied source. The buffers are never freed while the device runs: the only free is in `~AudioService()`, which never runs on the device (§6). Every read or write of the rings happens under `audio_queue_mutex_` after a null check, and frames are moved out by value, so no pointer or reference into the rings escapes the lock. Stale frames from an earlier route are cleared on acquire (`ResetExternalRouteStateLocked()`) and are also filtered by the lease and generation check.

## 3. CI evidence (run `#52634343695`)

- `head_sha` = `501c6ead…` (`pull_request` event). Both jobs succeeded.
- Artifact `18192242887`, digest `sha256:0b677682…32d1`. `stack-chan.bin` SHA-256 is `19346f86…1689`, as printed in the CI log; I did not download the binary.
- The generated `sdkconfig` still shows:
  - `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`
  - `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`
  - `# CONFIG_MBEDTLS_HARDWARE_AES is not set`
- Memory figures:

| Measure | B2 `bce6eb1` | C1 `b055f40` | PR #8 `501c6ea` |
|---|---|---|---|
| `Application::GetInstance()::instance` | 3,712 B | 6,072 B | **3,784 B** |
| `.dram0.data` + `.dram0.bss` | 77,280 B | 79,488 B | **77,200 B** |

PR #8 recovers 2,288 B of static internal DRAM against `b055f40` and ends 80 B below B2. That is slightly better than the ~2,272 B the report expected.

## 4. Local verification (run by Claude on `501c6ea`)

- **Host CTest:** 8/8 passed, including the new `external_audio_route_test`.
- **`external_audio_route_test`:** clean under ThreadSanitizer (5 runs) and under AddressSanitizer + UndefinedBehaviorSanitizer.
- **`gemini_downlink_pipeline_test`** (229 checks): clean under ThreadSanitizer (5 runs) and under AddressSanitizer + UndefinedBehaviorSanitizer.
- **Token issuer:**
  - One run of 14 had a single failure: `test_valid_device_mints_constrained_ephemeral_token_and_never_logs_secrets` (`assertLogs` saw no INFO log).
  - The other 13 runs, on `b055f40` and `501c6ea`, passed 12/12. The service code is identical in both.
  - So this is an intermittent test, not a PR #8 problem. It's worth a separate look, since it is the test that guards against logging secrets.
- **Scope of the host test:** `external_audio_route_test` exercises the slot, ring and validity helpers through a harness. It does not compile the real `AudioService`, which only builds for the ESP-IDF target. The real integration is covered by the CI target build and, next, by hardware.

## 5. Finding PR8-01 — PSRAM allocation alignment (must fix)

**Severity:** High for Gemini Live. XiaoZhi is not affected.

`DefaultPsramBufferAllocator::Allocate()` uses `heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`. `AllocateDetached()` then rejects the block if it is not aligned to `alignof(ExternalAudioRouteBuffers)`.
- **The required alignment is 8 bytes.** Both frame types hold a `uint64_t`, which the Xtensa ABI aligns to 8.
- **The ESP-IDF heap only guarantees 4.** It is TLSF-based. In the TLSF version that ESP-IDF v6.0 pins, `ALIGN_SIZE_LOG2 = 2`, i.e. 4-byte alignment, and IDF's own heap test says "the heap component aligns to 4 bytes". I checked v6.0's sources, not v6.1.1's; I expect them to be the same.

So any PSRAM block that is 4- but not 8-aligned is rejected. `AcquireExternalAudioRoute()` then returns `false`, and the Gemini session cannot open its audio route. The check fails closed, so this is safe, but it may not be rare or transient:
- after the rejected block is freed, the next attempt may get the same block back, so the failure can repeat on every session start;
- the log says "Failed to allocate PSRAM external audio route buffers", which hides the real cause.

**Fix (small):**
- Allocate with `heap_caps_aligned_alloc(alignof(BuffersT), sizeof(BuffersT), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` and free with `heap_caps_free()`. That is valid for aligned allocations; `heap_caps_aligned_free()` is deprecated.
- Pass the alignment into `Allocator::Allocate()`.
- Keep the alignment check as a guard.
- Have the host `FaultInjectAllocator` record the requested alignment, and add one test asserting it equals `alignof(BuffersT)`.
- Optionally, log alignment failure separately from out-of-memory.

## 6. Minor notes (no change needed)

- `ExternalRouteRing::front()` uses `assert`, where upstream `FixedQueue` aborts. Every caller checks `empty()` first, so this is fine.
- `~AudioService()` never runs on the device, because `Application` is a function-local static. The new drain-then-free order is harmless and makes host and teardown paths cleaner.
- One PSRAM block of about 1.9 KB is allocated once per boot when Gemini first opens a route. That is negligible against the ~7.9 MB of free PSRAM.

## 7. After the fix, before and after merge

1. Re-run CI on the fixed head. To pass, the size guard reports `Application::GetInstance()::instance` ≤ 3,900 B, the three `sdkconfig` lines are unchanged, and the binary SHA-256 is recorded.
2. After merge, with Ele's separate approval:
   - write `ota_0` only, using the approved single-slot procedure, with B2 kept in `ota_1`;
   - never use `idf.py flash` or the generic `esptool` command from CI logs.
3. **XiaoZhi, 10 turns (Work Item 3 re-run).** To pass:
   - zero `EspUdp errno=12`;
   - `free sram` during `listening` at or above ~8 KB;
   - the post-WakeNet `minimal sram` watermark logged for comparison with B2's 2,796 B;
   - zero panics, reboots, or AES/SHA errors.
4. **Gemini Live, same build.** To pass:
   - every session start opens the audio route, with no "Failed to allocate PSRAM external audio route buffers" lines;
   - the E4 checks pass (touch, barge-in, captions);
   - internal `min` is no lower than the 7.8 KB seen on `b055f40`.

## 8. Status

- **PR #8 source:** one change (PR8-01), then approve.
- **CI `#52634343695`:** green, and the memory recovery is confirmed.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize merging, flashing, OTA slot changes or NVS changes.
