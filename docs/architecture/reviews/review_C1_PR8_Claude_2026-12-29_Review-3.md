# C1 PR #8 — Claude Review 3 (final head `9aaca75`, merged as `362a394`)

**Date:** 2026-12-30  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#8 — XiaoZhi internal SRAM recovery](https://github.com/Ele423/StackChan/pull/8), squash-merged into `qubito-c1-provider-framework`  
**Final PR head:** `9aaca755c75732e0b8dac44496879ecee375a717` ("address PR #8 Review 2 allocator divisibility (R2-01) and concurrent test (R2-02)")  
**Merge commit:** `362a3940e7ef960b2f858ebed285d0ea1eb0efa7` (single parent `b055f40`)  
**Previous head reviewed:** `f2490de` ([Claude PR #8 Review 2](review_C1_PR8_Claude_2026-12-29_Review-2.md))  
**CI runs:** pre-merge [#52669596133](https://github.com/Ele423/StackChan/actions/runs/52669596133) on `9aaca75`; post-merge [#52670874657](https://github.com/Ele423/StackChan/actions/runs/52670874657) on `362a394`  
**Responds to:** [ChatGPT PR #8 Review 2](review_C1_PR8_ChatGPT_2026-12-29_Review-2.md) R2-01 and R2-02, and Gemini's merge and provenance report  
**Review type:** Read-only check of `f2490de..9aaca75`, of the merge commit's tree, of both CI runs' job logs and artifacts, and local host tests and sanitizers on `362a394`  
**Disposition:** **MERGE VERIFIED. The merged build `362a394` is ready for the owner-approved hardware run.** C1 device readiness stays WAIT until that run passes.

---

## 1. Verdict

- The last commit, `9aaca75`, changes only a host-side allocator check and a test. It does not change what the device does.
- The merge commit's tree is identical to `9aaca75`.
- Both CI runs were built from exactly the stated commits and report the same memory figures as Reviews 1 and 2.

Nothing on the source side stands between `362a394` and the XiaoZhi and Gemini hardware runs.

## 2. R2-01 and R2-02 (ChatGPT Review 2)

| Item | Result at `9aaca75` |
|---|---|
| **R2-01: size must be a multiple of alignment** | Closed. `DefaultPsramBufferAllocator::IsValidRequest()` now rejects `bytes % alignment != 0`. New negative tests cover `(65, 8)` and `(12, 8)`, alongside the existing zero, non-power-of-two and overflow cases. The production call always passes `sizeof`/`alignof` of the buffers, which the existing `static_assert` already guarantees divide evenly. So this tightens the contract without changing behavior. |
| **R2-02: concurrent test must prove consumption** | Closed. `TestConcurrentProducerConsumerAcquireRelease()` now counts accepted and rejected submissions separately. It checks that every turn-1 frame is consumed, that total consumption is bounded by accepted submissions, and that every post-cancel submission is rejected. |

`f2490de..9aaca75` touches only `external_audio_route_buffers.h` (the 3-line check) and `external_audio_route_test.cpp`. The audio-route patch and the CI workflow are unchanged since Review 2.

## 3. Merge integrity

- PR #8 is closed and merged, and `merge_commit_sha` is `362a394`.
- `362a394` has one parent, `b055f40`, as expected for a squash merge.
- **`git diff 9aaca75 362a394` is empty: the merged tree is exactly the reviewed final head.**

## 4. CI evidence (read from both job logs)

| | Pre-merge `#52669596133` | Post-merge `#52670874657` |
|---|---|---|
| Built from | `9aaca755…` (PR branch, `pull_request`) | `362a3940…` (`qubito-c1-provider-framework`, `push`) |
| Jobs | Host CTest 8/8; CoreS3 build passed | Host CTest 8/8; CoreS3 build passed |
| `sdkconfig` lines | `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, `# CONFIG_MBEDTLS_HARDWARE_AES is not set` | same three lines |
| `DRAM_DATA_BSS` | 37,032 + 40,168 = 77,200 B | 77,200 B |
| `Application::GetInstance()::instance` | 3,784 B (limit 3,900) | 3,784 B (limit 3,900) |
| DIRAM used | 209,047 / 341,760 B | 209,047 / 341,760 B |
| Image size | 3,878,864 B | 3,878,864 B |
| `stack-chan.bin` SHA-256 | `2d039955…2c5d` | **`7cef0e5e…7065`** |
| ELF SHA-256 | `7bc792c1…2e1a` | `e6386b7c…aa4c` |
| Compile time | Dec 30 2026 03:19:58 | Dec 30 2026 03:29:20 |
| Artifact | `18207354006`, `sha256:ab4fb766…baaa` | **`18207682279`, `sha256:c30a1235…d429`** (expires 2027-01-13) |

These match Gemini's report. The two binaries differ only because the build embeds its compile time; the sizes and memory figures are identical.

**For flashing, use the post-merge artifact `18207682279`, and check the downloaded `stack-chan.bin` against `7cef0e5e3ee2f7e06f4dc55f32f807c203d81d613594d4492eaaff87c0be7065` before writing.** The pre-merge binary (`2d039955…`) is a different file and should not be flashed. I read these values from the CI logs and the artifact API; I did not download the binary.

## 5. Local verification (run by Claude on `362a394`)

- **Host CTest:** 8/8 passed.
- **`external_audio_route_test`:** clean under ThreadSanitizer (5 runs) and AddressSanitizer + UndefinedBehaviorSanitizer, built with `-Wall -Wextra -Werror`.
- **`gemini_downlink_pipeline_test`:** clean under ThreadSanitizer (5 runs) and AddressSanitizer + UndefinedBehaviorSanitizer.
- **Token issuer:** 12/12 on all 5 runs.

## 6. Hardware run — what remains (Ele's decision and approval)

1. Download artifact `18207682279` and check the SHA-256 above.
2. With Ele's approval:
   - write `ota_0` only, using the approved single-slot procedure;
   - keep frozen B2 in `ota_1`, and confirm both slots by readback afterwards;
   - never use `idf.py flash` or the generic `esptool` command from CI logs.
3. **XiaoZhi, 10 turns (Work Item 3 re-run).** To pass:
   - zero `EspUdp errno=12`;
   - `free sram` during `listening` at or above ~8 KB;
   - the post-WakeNet `minimal sram` watermark logged for comparison with B2's 2,796 B;
   - zero panics, reboots, or AES/SHA errors.
4. **Gemini Live, same build.** To pass:
   - every session opens its audio route, with no "Rejected misaligned" or "Failed to allocate PSRAM external audio route buffers" lines;
   - the E4 checks pass (touch, barge-in, captions);
   - internal `min` is no lower than 7.8 KB.
5. **If XiaoZhi still shows `errno=12`:** profile the ~808 B dynamic delta next, as agreed. That outcome would not mean PR #8 failed.

## 7. Status

- **PR #8:** merged as `362a394`; merge verified.
- **Post-merge CI `#52670874657`:** green.
- **Build `362a394`:** ready for the hardware run.
- **C1 device readiness:** WAIT until the run in §6 passes.

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize flashing, OTA slot changes or NVS changes. The flash and its timing are Ele's decision.
