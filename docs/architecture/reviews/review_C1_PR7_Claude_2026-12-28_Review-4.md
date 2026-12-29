# C1 PR #7 — Claude Review 4 (Revision: head `40a38d1` / CI run `#52446784498`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — software AES under PSRAM TLS, turn prebuffer, touch-to-wake UX](https://github.com/Ele423/StackChan/pull/7)  
**Reviewed head:** `40a38d17cb9fc3802fcb9d7ed09b260b3d0366d5` ("atomic completion consume and sendText rollback on disconnect/send failure (PR7-R3)")  
**CI run:** [#52446784498](https://github.com/Ele423/StackChan/actions/runs/52446784498)  
**Previous head reviewed:** `32bb1e9` ([Claude PR #7 Review 3](review_C1_PR7_Claude_2026-12-28_Review-3.md))  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08` (unchanged)  
**Responds to:** [ChatGPT PR #7 Review 4](review_C1_PR7_ChatGPT_2026-12-29_Review-4.md)  
**Review type:** Read-only source review of the `32bb1e9..40a38d1` change, CI check, and local host-test and sanitizer runs  
**Disposition:** **ONE SMALL CHANGE, THEN APPROVE: switch `sendText()` off for C1 (§3). Everything on the voice path is approved as a source change. C1 device readiness remains WAIT until the E4 run (Claude PR #7 Review 2 §5) passes, including one XiaoZhi conversation.**

---

## 1. Verdict

Both items from Claude PR #7 Review 3, which are also ChatGPT PR #7 Review 3 §1 and §2, are closed. The voice path is now in good shape. The one remaining issue, found by ChatGPT PR #7 Review 4, lives only in `sendText()`, which nothing in C1 calls. The simplest way to end this chain is to switch `sendText()` off for C1 (§3), rather than adding another layer of rollback logic.

## 2. What is closed

| Item | Result in `40a38d1` |
|---|---|
| **Check and clear as one step (Review 3 §4.1)** | **Closed.** `ConsumeReplyPlaybackFinished()` checks the finish condition (pending completion covers `max(opened, decoded)`, inbox and decoded queue empty, AudioService idle) and clears the completion under one pipeline lock. `TryConsumeReplyPlaybackFinished()` also holds `tracker_mutex_` around the consume *and* the Speaking → Listening transition. `sendText()` opens its generation under that same lock, so it cannot open a generation in the gap. The old separate `IsReplyPlaybackFinished()` plus `SetTurnCompletePending(false)` sequence is gone from `runDownlinkTask()`. |
| **No phantom client generation (Review 3 §4.2)** | **Closed.** `sendText()` holds `ws_mutex_` throughout and checks that the socket is connected *before* allocating a generation. It opens the generation in both the tracker and the pipeline under `tracker_mutex_` before `Send()`, so a reply can never arrive before its generation is known. On a failed `Send()`, it rolls both back. The tracker restores its previous active generation and state only if nothing has moved it since. The pipeline restores its previous opened ID only if no audio or completion has arrived for the generation. Generation IDs stay monotonic. |
| **Tests** | **Closed.** 18j covers the interleaving (A complete and idle, B opened, A's consume refused, no transition) plus a 50-iteration concurrent consume-versus-`sendText` run. 18k-1 covers the disconnected socket: `Send()` is never called and no generation is left behind. 18k-2 covers a failed send: rollback happens, A's completion is kept and finishes, and the next send gets generation 3. |

**Lock order checked:**
- The order is `ws_mutex_` → `tracker_mutex_` → pipeline mutex → `mutex_`.
- Nothing takes these in the reverse order. Every other `tracker_mutex_` use is a short, non-nested scope.
- The callback run under `tracker_mutex_` only calls `setState()` and `scheduleDeviceState()`. Both just post work to the main loop with `app_->Schedule()`, so no provider code re-enters under the lock.
- `Send()` runs under `ws_mutex_` only. The downlink task never takes `ws_mutex_`, so a slow TLS write cannot block the finish check.

## 3. Position on ChatGPT PR #7 Review 4

**Agree with the finding.** It is the residual I had noted in the first draft of this review. While a text turn's `Send()` is in flight, the tracker is open on client generation B, so a server `modelTurn` is accepted as B. If `Send()` then fails, the rollback can revert B even though the server has been seen to use it.

**Not reachable today.** As noted in Claude PR #7 Review 3 §3, nothing in the C1 firmware calls `GeminiLiveProvider::sendText()`. The only other `sendText` in `firmware/main` is an unrelated function in `hal_ws_avatar.cpp`. The voice path never allocates client generations, so the race cannot occur on the device.

**Recommendation: switch `sendText()` off for C1 instead of another rollback layer.** This was the alternative in Claude PR #7 Review 3 §4.2. Each round on this unused path has added state (rollback tokens, conditional rollbacks) and found a new edge. The simplest correct C1 behavior is:

1. `GeminiLiveProvider::sendText()` returns `AIServiceResult::Unsupported` with a one-line log, and does not allocate or publish a generation.
2. Keep or remove the rollback helpers. If kept, mark them as not used in C1, so they are not mistaken for a validated path.
3. Add one host test: `sendText()` (or the C1 admission helper) does not change tracker or pipeline state.
4. When a text-turn feature is actually needed, design client-generation admission properly at that point, with the "observed by the server" commit state that ChatGPT describes and the interleaving test ChatGPT lists.

With that change I would approve PR #7 without needing another full round.

## 4. CI and local verification

- **CI:** run `#52446784498` reports `head_sha` = `40a38d17…`. Both jobs passed. Artifact `18114441832`, digest `sha256:51702ca2…3e90`, expires 2027-01-12 04:19 UTC (checked through the GitHub API, and it matches the PR description). PR #7 is mergeable, and the base is still `3027e0c`.
- **Local, run by Claude on `40a38d1`:**
  - Host CTest: 7/7 passed.
  - `gemini_downlink_pipeline_test` (234 checks, including 18j and 18k): clean under ThreadSanitizer on 5 runs, and under AddressSanitizer + UndefinedBehaviorSanitizer.
  - `gemini_live_protocol_test`: clean under AddressSanitizer + UndefinedBehaviorSanitizer.
  - Token issuer: 12/12.
- **Not verified by me:** the binary SHA-256 `13b28093…c76b`, because this session cannot download artifacts. Check it when you archive the post-merge build.
- **Hardware:** none for PR #7 yet.

## 5. After merge

Run post-merge CI and flash only the inactive slot, using the approved single-slot procedure. Keep frozen B2 in `ota_1`. Never use `idf.py flash` or the generic `esptool` command printed in CI logs. Then run the E4 checklist from Claude PR #7 Review 2 §5:
- no `esp-aes` or `esp-sha` allocation errors;
- prebuffer counts, plus `tx_max` and `dec_max`;
- touch during Connecting, Listening and Speaking;
- a barge-in followed by a new reply;
- the captions;
- **one XiaoZhi voice conversation on the same build.**

**Evidence boundary:** This is a source, host-test and CI review. It does not establish CoreS3 runtime behavior or authorize changing OTA boot selection or flashing Qubito.
