# C1 PR #7 — Claude Review 5 (Revision: head `da59212` / CI run `#52449486823`)

**Date:** 2026-12-29  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#7 — software AES under PSRAM TLS, turn prebuffer, touch-to-wake UX](https://github.com/Ele423/StackChan/pull/7)  
**Reviewed head:** `da592126c53a6e94141187817309276790ac98bd` ("disable unused sendText for voice-only Phase C1 and remove dead rollback code (PR7-R4)")  
**CI run:** [#52449486823](https://github.com/Ele423/StackChan/actions/runs/52449486823)  
**Previous head reviewed:** `40a38d1` ([Claude PR #7 Review 4](review_C1_PR7_Claude_2026-12-28_Review-4.md))  
**Base:** `qubito-c1-provider-framework` at `3027e0c7e3edfc8e3e02fa6b26f8c44f8c35ef08` (unchanged)  
**Responds to:** [ChatGPT PR #7 Review 5](review_C1_PR7_ChatGPT_2026-12-29_Review-5.md)  
**Review type:** Read-only source review of the `40a38d1..da59212` change, CI check, and local host-test and sanitizer runs  
**Disposition:** **APPROVE PR #7 FOR MERGE AS A SOURCE CHANGE. C1 device readiness remains WAIT until the E4 run (Claude PR #7 Review 2 §5) passes, including one XiaoZhi conversation.**

---

## 1. Verdict

The revision does what Claude PR #7 Review 4 recommended: `sendText()` is switched off for voice-only C1, and the rollback machinery is removed. That closes ChatGPT PR #7 Review 4's rollback race, because no client generation can be opened. I agree with ChatGPT PR #7 Review 5's approval. No merge blockers remain from either reviewer.

## 2. What changed and why it is correct

| Item | Result in `da59212` |
|---|---|
| **`sendText()` switched off** | Returns `NotInitialized` before `initialize()`, and `Unsupported` with one warning log after it. It never calls `BeginClientGeneration()` or `MarkGenerationOpened()`, and it no longer takes `ws_mutex_` or sends anything. This matches `XiaoZhiProvider::sendText()`. |
| **Capabilities** | `capabilities().text_input` is now `false`, so callers can see that text input is unsupported. The only reader in `firmware/main` is the mock provider, which uses its own flag. |
| **Dead code removed** | `ClientGenerationRollback`, `RollbackClientGeneration()`, `RollbackOpenedGeneration()` and `SendClientTextTurnSynchronized()` are gone. `MarkGenerationOpened()` is back to a single argument. `BeginClientGeneration()` stays only for protocol and unit-test coverage. |
| **Voice-path fixes kept** | Generation-aware completion (PR7-01), the opened-generation tracking (PR7-R2-01), and the atomic check, consume and state transition under `tracker_mutex_` (PR7-R3-01) are unchanged. A server `modelTurn` remains the only thing that opens a generation, and that runs on the `gemini_downlink` task. |
| **Tests** | 18j now races the atomic consume against a `modelTurn` open, 50 times. 18k now checks that the C1 text-turn path returns false and leaves tracker and pipeline state untouched, and that a prior completion still finishes normally. |

**Minor, no change needed (agrees with ChatGPT Review 5 §3):**
- `AdmitC1ClientTextTurn()` is a stub that always returns false and ignores its arguments.
- `sendText()` returns `Unsupported` on both branches after calling it.
- Either could be simplified later, when text input is designed properly.

## 3. CI and local verification

- **CI:** run `#52449486823` reports `head_sha` = `da592126…` (`pull_request` event). Both jobs passed. Artifact `18113699249`, digest `sha256:d330c547…7b4c`, expires 2027-01-12 04:42 UTC (checked through the GitHub API). PR #7 is mergeable with no conflicts, and the base is still `3027e0c`.
- **Local, run by Claude on `da59212`:**
  - Host CTest: 7/7 passed.
  - `gemini_downlink_pipeline_test` (229 checks, including 18j and 18k): clean under ThreadSanitizer on 5 runs, and under AddressSanitizer + UndefinedBehaviorSanitizer.
  - `gemini_live_protocol_test`: clean under AddressSanitizer + UndefinedBehaviorSanitizer.
  - Token issuer: 12/12.
- **Not verified by me:** the firmware binary SHA-256, because this session cannot download artifacts. Check it against the post-merge CI build when you archive that build for flashing.
- **Hardware:** none for PR #7 yet.

## 4. After merge

1. Run post-merge CI, and check the binary SHA-256 of that build when you archive it.
2. Flash only the inactive slot, using the approved single-slot procedure, and keep frozen B2 in `ota_1`. Never use `idf.py flash` or the generic `esptool` command printed in CI logs.
3. Run the E4 checklist from Claude PR #7 Review 2 §5:
   - zero `esp-aes` and `esp-sha` allocation errors;
   - prebuffer counts, plus `tx_max` and `dec_max`;
   - smooth 24 kHz playback;
   - touch during Connecting, Listening and Speaking;
   - a barge-in followed by a new reply;
   - the captions;
   - **one XiaoZhi voice conversation on the same build.**

**Evidence boundary:** This is a source, host-test and CI review. It approves PR #7 as a source change. It does not establish CoreS3 runtime behavior or authorize changing OTA boot selection or flashing Qubito.
