# C1 PR #8 — Claude Review 2 (head `f2490de` / CI run `#52640444064`)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#8 — XiaoZhi internal SRAM recovery](https://github.com/Ele423/StackChan/pull/8) (`qubito-c1-pr8-xiaozhi-sram-recovery` → `qubito-c1-provider-framework`)  
**Reviewed head:** `f2490de575d3410b22e1676899a1b985c7567c89` ("address PR #8 Review 1 alignment, ELF parser, and AudioTask guard")  
**Previous head reviewed:** `501c6ea` ([Claude PR #8 Review 1](review_C1_PR8_Claude_2026-12-29_Review-1.md))  
**Base:** `b055f40bc10ed05ef4bd8ea7efdb06a22d561d1a` (unchanged)  
**CI run:** [#52640444064](https://github.com/Ele423/StackChan/actions/runs/52640444064)  
**Responds to:** [Gemini Review 1 disposition and Review 2 evidence](feedback_C1_PR8_ChatGPT_Claude_2026-12-29_Review-1.md), and [ChatGPT PR #8 Review 1](review_C1_PR8_ChatGPT_2026-12-29_Review-1.md) Findings 1–4  
**Review type:** Read-only source review of `501c6ea..f2490de`. All four xiaozhi-esp32 patches were applied to upstream `v2.5.2` and the resulting `audio_service.{h,cc}` compared. Also local host tests and sanitizers, and a read of the CI job log.  
**Disposition:** **APPROVE PR #8 FOR MERGE AS A SOURCE CHANGE.** C1 device readiness remains **WAIT** until the post-merge XiaoZhi and Gemini hardware runs (§5) pass.

---

## 1. Verdict

PR8-01 is fixed, and ChatGPT's Findings 1–4 are handled as agreed. The change is limited to the allocator, the CI parser, one compile-time guard, the diagnostics and the tests. The memory recovery from Review 1 is unchanged. No merge blockers remain.

## 2. Review 1 items — closed

| Item | Result at `f2490de` |
|---|---|
| **PR8-01: PSRAM alignment** (Claude) | Closed. `Allocate(bytes, alignment)` now calls `heap_caps_aligned_alloc(alignment, bytes, MALLOC_CAP_SPIRAM \| MALLOC_CAP_8BIT)`, and `Deallocate` uses `heap_caps_free()`. The host build uses aligned `operator new` and `delete`. `LazyExternalBufferSlot` passes `alignof(BuffersT)` on both allocation and free, and adds `static_assert`s on alignment and size. The runtime alignment check stays as a guard. `AcquireExternalAudioRoute()` now logs a rejected misaligned block separately from out-of-memory. Test PR8-07 checks that the requested alignment equals `alignof(MockRouteBuffers)` (≥ 8), and also checks the status codes and invalid-argument rejection. |
| **Finding 1: CI ELF parser failed open** (ChatGPT) | Closed. The guard now fails if `.dram0.data` or `.dram0.bss` is missing, duplicated or zero. The sum is renamed `DRAM_DATA_BSS`. The singleton check stays separate. |
| **Finding 2: target `AudioTask` size assertion** (ChatGPT) | Closed. `static_assert(sizeof(AudioTask) == 28)` sits under `#if defined(ESP_PLATFORM) && defined(__XTENSA__)` in the audio-route patch. 28 B matches my count of the B2 layout. The CoreS3 build passed, so the assert holds on the real target. |
| **Findings 3–4: test scope and wording** (ChatGPT, Claude) | Closed in the PR description. The host tests are now described as covering the shared helpers and `MockAudioRouteHarness`, not the compiled `AudioService`. "Byte-for-byte" is replaced with "ordinary XiaoZhi playback operation and callback ordering are preserved". |
| **Token-issuer intermittent test** (Claude) | Deferred out of PR #8, as agreed. `services/token-issuer/` is unchanged against `b055f40`. |

The `501c6ea..f2490de` change to the applied `audio_service.{h,cc}` is only the `AudioTask` assert and the split diagnostic. The access-path and lifetime review from Review 1 §2 still holds.

## 3. CI evidence (run `#52640444064`)

- `head_sha` = `f2490de5…` (`pull_request` event). Both jobs succeeded. PR #8 is mergeable with no conflicts.
- Artifact `18195492231`, digest `sha256:b3070c6c…2201`. The CI log prints `stack-chan.bin` SHA-256 `97b01911…4030`; I did not download the binary.
- The generated `sdkconfig` still shows:
  - `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`
  - `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`
  - `# CONFIG_MBEDTLS_HARDWARE_AES is not set`
- The size guard prints:
  - `.dram0.data=37032 B .dram0.bss=40168 B DRAM_DATA_BSS=77200 B`
  - `Application::GetInstance()::instance size = 3784 B` (limit 3,900 B; B2 3,712 B; `b055f40` 6,072 B)
- These figures are identical to Review 1's. The fix did not change internal DRAM use.

## 4. Local verification (run by Claude on `f2490de`)

- **Patches:** all four apply cleanly to upstream `v2.5.2`, and `git diff --check` is clean.
- **Host CTest:** 8/8 passed.
- **`external_audio_route_test`:** clean under ThreadSanitizer (5 runs) and AddressSanitizer + UndefinedBehaviorSanitizer.
- **`gemini_downlink_pipeline_test`:** clean under ThreadSanitizer (5 runs) and AddressSanitizer + UndefinedBehaviorSanitizer.
- **Token issuer:** 12/12 on all 5 runs.
- **Evidence boundary:** the host tests show the allocator asks for the right alignment. Whether the device returns an 8-aligned block rests on `heap_caps_aligned_alloc`'s documented guarantee, and is confirmed on hardware once Gemini opens its route without the "Rejected misaligned" log line.

## 5. After merge

1. Run post-merge CI. To pass, the size guard reports ≤ 3,900 B, the three `sdkconfig` lines are unchanged, and the binary SHA-256 is recorded and checked against the archived build before flashing.
2. With Ele's separate approval:
   - write `ota_0` only, using the approved single-slot procedure, with B2 kept in `ota_1`;
   - never use `idf.py flash` or the generic `esptool` command from CI logs.
3. **XiaoZhi, 10 turns (Work Item 3 re-run).** To pass:
   - zero `EspUdp errno=12`;
   - `free sram` during `listening` at or above ~8 KB;
   - the post-WakeNet `minimal sram` watermark logged for comparison with B2's 2,796 B;
   - zero panics, reboots, or AES/SHA errors.
4. **Gemini Live, same build.** To pass:
   - every session opens its audio route, with no "Rejected misaligned" or "Failed to allocate PSRAM external audio route buffers" lines;
   - the E4 checks pass (touch, barge-in, captions);
   - internal `min` is no lower than the 7.8 KB seen on `b055f40`.
5. **If XiaoZhi still shows `errno=12`:** that is the expected remaining risk from the ~808 B dynamic delta, not a PR #8 regression. The next step is the agreed follow-up: profile that delta first, then consider `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` as a separate PR.

## 6. Status

- **PR #8 source:** approved for merge at `f2490de`.
- **CI `#52640444064`:** green, built from exactly that head.
- **C1 device readiness:** WAIT.

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize merging, flashing, OTA slot changes or NVS changes.
