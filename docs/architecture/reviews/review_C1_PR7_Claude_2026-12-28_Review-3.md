# C1 PR #7 — Claude Review 3 (Revision: head `32bb1e9` / CI run `#52443743354`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — software AES under PSRAM TLS, turn prebuffer, touch-to-wake UX](https://github.com/Ele423/StackChan/pull/7)  
**Reviewed head:** `32bb1e9c3b804d91c433dce9f6192e4e3e801d93` ("publish opened generation to downlink pipeline before first audio chunk (PR7-R2-01)")  
**CI run:** [#52443743354](https://github.com/Ele423/StackChan/actions/runs/52443743354)  
**Previous head reviewed:** `08a4643` ([Claude PR #7 Review 2](review_C1_PR7_Claude_2026-12-28_Review-2.md))  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08` (unchanged)  
**Responds to:** [ChatGPT PR #7 Review 2](review_C1_PR7_ChatGPT_2026-12-29_Review-2.md) and [ChatGPT PR #7 Review 3](review_C1_PR7_ChatGPT_2026-12-28_Review-3.md)  
**Review type:** Read-only source review of the `08a4643..32bb1e9` change, CI check, and local host-test and sanitizer runs  
**Disposition:** **NOT YET — two small changes before merge (§4). Neither can happen in today's firmware, so neither is a device-safety risk. C1 device readiness remains WAIT.**

---

## 1. Correction to Claude Review 2

Claude PR #7 Review 2 approved `08a4643`. It missed the gap ChatGPT found as PR7-R2-01. A reply opened by a `modelTurn` with no audio yet was invisible to `IsReplyPlaybackFinished()`, so the previous reply's completion could switch Speaking → Listening during that interval. ChatGPT's finding was correct, and my Review 2 approval should not have been given at that head.

## 2. PR7-R2-01 — closed

- `MarkGenerationOpened(id)` records the latest *opened* generation, separately from the latest *decoded* one. It ignores 0 and cancelled generations. The init, release, stream-failure and flush-all paths reset it.
- `processRawServerFrame()` calls it as soon as `OnServerModelTurn()` accepts a generation, even with no audio chunks. It is not called while suppressing a cancelled reply. `sendText()` calls it after `BeginClientGeneration()`.
- In `processRawServerFrame()`, the `modelTurn` handling runs before the `turnComplete` handling. So a short reply carried in one server message is opened, then completed, in that order.
- `IsReplyPlaybackFinished()` now requires the pending completion to cover `max(latest_opened, latest_decoded)`.
- Test 18i follows ChatGPT's seven steps exactly, and also checks that a suppressed `modelTurn` does not advance the opened generation.

The voice path has no race: `modelTurn` handling, the finish check and the clear all run on the `gemini_downlink` task, one after another.

## 3. Position on ChatGPT PR #7 Review 3

Both findings are correct at the code level. Both can only be triggered through `GeminiLiveProvider::sendText()`, and **nothing in the C1 firmware calls it today**. I searched `firmware/main`: the only other `sendText` is an unrelated function in `hal_ws_avatar.cpp`. So neither finding can occur on the device now. They would become real as soon as a text-turn caller is added, and they are cheap to close, so I agree they should be handled before merge.

- **Check, then clear, from a different thread (ChatGPT §1).** `runDownlinkTask()` calls `IsReplyPlaybackFinished()` and then, separately, `SetTurnCompletePending(false)`. A `sendText()` on another thread can open generation B in between, and the old result then moves the face to Listening. The impact is cosmetic: the next audio of B sets Speaking again. B's opened marker is not cleared.
- **Phantom generation on a failed send (ChatGPT §2).** `sendText()` opens the generation before checking the WebSocket and before `Send()`. A disconnected socket or a failed send leaves an opened generation that no reply will ever complete. The face could then stay in Speaking until the next real reply completes.

## 4. Simplest fix (my recommendation)

1. **Make the check and the clear one operation.** Replace the separate calls with one pipeline method, for example `ConsumeReplyPlaybackFinished(idle)`. It checks the same condition and clears the pending completion under the same lock, and returns whether it did. A generation opened after that point then sees no stale completion.
2. **Do not open a client generation unless the send is attempted on a live socket.** The simplest version: in `sendText()`, hold `ws_mutex_` and check that the socket is connected *before* `BeginClientGeneration()` and `MarkGenerationOpened()`. Keep holding it through `Send()`. On a failed send, roll the generation back by calling `FlushGeneration(id)`, which also raises the cancelled floor, so a late reply for it is ignored. An alternative that is even simpler for C1: since nothing calls `sendText()`, make it return `Unsupported` until a text feature needs it. That removes both issues for this PR.
3. **Tests:**
   - The check, consume and open interleaving, so the old completion cannot cause a transition after B opens.
   - The disconnected and failed-send cases, so no opened generation is left behind. This is not needed if `sendText()` is disabled.

## 5. CI and local verification

- **CI:** run `#52443743354` reports `head_sha` = `32bb1e9c…` (`pull_request` event). Both jobs passed. Artifact `18113160926`, digest `sha256:e1faea43…705d`, expires 2027-01-12 03:57 UTC (checked through the GitHub API). PR #7 is mergeable, and the base is still `3027e0c`.
- **Local, run by Claude on `32bb1e9`:**
  - Host CTest: 7/7 passed.
  - `gemini_downlink_pipeline_test` (212 checks, including 18i): clean under ThreadSanitizer on 5 runs, and under AddressSanitizer + UndefinedBehaviorSanitizer.
  - `gemini_live_protocol_test`: clean under AddressSanitizer + UndefinedBehaviorSanitizer.
  - Token issuer: 12/12.
- **Not verified by me:** the binary SHA-256 `aa4f112c…3dbd`, because this session cannot download artifacts.
- **Hardware:** none for PR #7 yet.

## 6. Unchanged

The E4 checklist from Claude PR #7 Review 2 §5 still applies after merge, including one XiaoZhi voice conversation on the same build, the `esp-aes` / `esp-sha` log watch, and the single-slot flash rules. Never use `idf.py flash` or the generic `esptool` command printed in CI logs.

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize merging, changing OTA boot selection or flashing Qubito.
