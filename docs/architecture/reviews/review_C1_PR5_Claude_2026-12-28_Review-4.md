# C1 PR #5 — Claude Review 4 (Second Revision: head `c607637` / CI run `#52363467557`)

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)  
**Revision reviewed:** PR head `c607637a74ae74f63010a2cc8921ed526503d765` ("Fix task-exit publication order (PR5-R3-01), notify under lock, non-latching WaitForIdle, and OOM wording")  
**CI run:** [#52363467557](https://github.com/Ele423/StackChan/actions/runs/52363467557)  
**Previous revision reviewed:** `2040e0d` / `d28a161` ([Claude PR #5 Review 3](review_C1_PR5_Claude_2026-12-28_Review-3.md))  
**Base:** `qubito-c1-provider-framework` at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b` (unchanged)  
**Responds to:** the second revision of PR #5 and [ChatGPT PR #5 Review 4](review_C1_PR5_ChatGPT_2026-12-28_Review-4.md)  
**Review type:** Read-only source review, CI check, and local host-test and sanitizer runs  
**Disposition:** **APPROVE PR #5 FOR MERGE. FLASHING REMAINS WAIT ON THE STEP 2 RECOVERY PACKAGE (§5).**

---

## 1. Verdict

The second revision closes everything Claude PR #5 Review 3 asked for. I found no remaining source-level blocker, and I agree with ChatGPT Review 4's approval.

Before you merge, Gemini only needs to keep this exact head. Nothing in the code needs to change.

## 2. CI matches the reviewed head

- Run `#52363467557` reports `head_sha` = `c607637a74ae74f63010a2cc8921ed526503d765` (`pull_request` event). Both jobs passed: **Host unit tests (CMake / CTest)** and **Apply pinned patches and build CoreS3 firmware**.
- Artifact `qubito-c1-cores3-firmware`, ID `18078363095`, ZIP digest `sha256:969c761b…53e4d7`, expires **2027-01-11 19:05 UTC**. I checked these through the GitHub API, and they match the PR description and the work package.
- GitHub reports PR #5 as mergeable with state `clean`. The base branch has not moved since `54f1efa`, so a merge produces the same source tree that CI built.

## 3. What is closed

| Item (Review 3 reference) | Result in `c607637` |
|---|---|
| Event bit before gate mark on all five exit paths (§3.6.1) | **Closed.** All five paths go through `publishDownlinkExit()` / `publishSessionExit()`, which call `PublishAndMark…Exited()`. These publish the event bit and only then mark the gate. The paths are the downlink exit, session cleanup, the timeout exit, session-task creation failure and downlink-task creation failure. |
| Gate mark is the last access to provider state | **Closed, and improved.** The FreeRTOS task wrappers now copy `self` and `session_id` and free their argument struct *before* calling `run…Task()`, so nothing runs after the mark except `vTaskDelete`. The remaining locals destroyed after the mark (the pipeline `shared_ptr`, buffers) do not reference the provider. |
| Notify under the gate lock (§3.6.2) | **Closed.** `MarkDownlinkExited()` and `MarkSessionExited()` call `cv_.notify_all()` while holding `mutex_`. |
| Non-latching restart wait (§3.6.3) | **Closed.** `startListening()` uses the new `WaitForIdle(1500)`, which waits on the gate and never latches `shutdown_faulted_`. |
| Three host tests (§3.7) | **Closed.** Test group 16 covers waiting during publication (16a), a 200-iteration stress test that destroys the gate immediately (16b), and `WaitForIdle` success and timeout without latching (16c). |
| Internal-heap OOM boundary (ChatGPT PR5-R3-02, Review 3 §4) | **Closed.** The work package and PR description now state that recoverable OOM handling covers the injected PSRAM buffers only, and that internal-heap exhaustion ends in a `std::bad_alloc` fail-stop. |
| Provenance (Review 3 §5.1) | **Closed.** The PR description and work package name `c607637`, run `#52363467557` and artifact `18078363095`, and state that no E4 hardware validation has been done. |
| E4 watch items (Review 3 §5.2–§5.3) | **Recorded** in the work package's E4 checklist: the possible tail of the previous reply after a touch stop, plus the device-only paths (touch stop, server interrupt, route loss, slow token mint). |

## 4. Local verification on `c607637` (run by Claude, separate from CI)

- Host CTest: **7/7 passed**.
- `gemini_downlink_pipeline_test` (97 checks): clean under ThreadSanitizer on six consecutive runs, and clean under AddressSanitizer + UndefinedBehaviorSanitizer.
- `gemini_live_protocol_test`: clean under AddressSanitizer + UndefinedBehaviorSanitizer.
- Token issuer: **12/12 passed**.

**Not verified by me:** the firmware binary SHA-256 recorded in the PR description (`c16ae893…f2e89d8`). This review session could not download the artifact. Verify the binary hash yourself when the artifact is archived for flashing.

## 5. Position on ChatGPT PR #5 Review 4

**Agree with the approval and with every finding.** Two notes:

1. **Sanitizer evidence is now independent.** ChatGPT recorded the ASan/UBSan and TSan results as owner-reported. I ran them myself on `c607637` (§4), with the same results.
2. **Order of the device gates.** ChatGPT says C1 stays WAIT "pending E4 device validation and separate recovery/flash gates". E4 can only be run *after* a flash, so E4 cannot be a precondition for the first flash. The precondition is the Step 2 recovery package below. E4 is what must pass before the work package claims device-verified Gemini Live behavior or sets `device_verified = true`.

## 6. Before flashing (separate from merge)

1. Archive B2 artifact `17872566227` before it expires on **2027-01-08 21:02 UTC**.
2. Capture `otadata` read-only.
3. Write the single-slot `ota_0` flash and `ota_1` B2 rollback runbook, and get the owner's explicit approval.
4. Verify that the full-flash backup restores.

**Cautions:**

- **Build expiry:** the `c607637` artifact expires on **2027-01-11 19:05 UTC**. Flash either that build or the CI build of the merged commit, which should have the same source tree. Archive whichever you choose, with its binary SHA-256, before it expires.
- **Flash command:** never use `idf.py flash` or the generic multi-region `esptool` command printed in CI logs. Write only the approved single-slot image as the runbook specifies.

**Evidence boundary:** This document is a source, host-test and CI review. It approves PR #5 for merge as a source change. It does not establish CoreS3 runtime behavior or authorize flashing Qubito.
