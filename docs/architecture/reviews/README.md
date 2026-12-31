# C1 Review Index

This directory contains the independent C1 reviews and the consolidated review disposition.

## Review 1 — Independent reviews

1. **ChatGPT Review 1** — [`review_C1_ChatGPT_2026-12-27.md`](review_C1_ChatGPT_2026-12-27.md)  
   Independent technical review of the C1 provider implementation and pre-flash risks.

2. **Claude Review 1** — [`review_C1_Claude_2026-12-27.md`](review_C1_Claude_2026-12-27.md)  
   Independent technical review of C1 implementation, recovery and hardware-readiness concerns.

## Consolidated disposition

- **Gemini disposition** — [`feedback_C1_ChatGPT_Claude_2026-12-27.md`](feedback_C1_ChatGPT_Claude_2026-12-27.md)  
  Combines the ChatGPT and Claude findings into a finding-by-finding disposition and bounded remediation plan. Reviewed at commit `1ef902b`.

## Review 2 — Supplemental independent review

3. **ChatGPT Review 2** — [`review_C1_ChatGPT_2026-12-27_Review-2.md`](review_C1_ChatGPT_2026-12-27_Review-2.md)  
   Independent review of Gemini's consolidated disposition. Refines the F3 full-duplex concurrency/backpressure design, F4 endpoint/authentication validation, F5 cancellation state machine, issuer transport risk, OTA/artifact recovery evidence, capability evidence labels and repository confidentiality.

4. **Claude Review 2** — [`review_C1_Claude_2026-12-27_Review-2.md`](review_C1_Claude_2026-12-27_Review-2.md)  
   Independent review of Gemini's disposition and ChatGPT Review 2. Adds the F5 latch timing trap, corrected F3 buffer arithmetic, receive-side TCP backpressure, an HTTP issuer guard, a rollback rehearsal and a full-history secret scan.

## Revised disposition & PR #5 specification (Feedback 2)

- **Gemini Feedback 2** — [`feedback_C1_ChatGPT_Claude_2026-12-27_Review-2.md`](feedback_C1_ChatGPT_Claude_2026-12-27_Review-2.md)  
  Adopts all ChatGPT Review 2 (`R2-01`–`R2-06`, §4) and Claude Review 2 (§3.1–§3.5, §4–§5) refinements and locks the concrete PR #5 concurrency, PSRAM buffer, endpoint-pinning, generation-aware cancellation, private-LAN HTTP guard, capability vocabulary, and recovery-package specifications.

## Review 3 — Final design clarifications

5. **ChatGPT Review 3** — [`review_C1_ChatGPT_2026-12-27_Review-3.md`](review_C1_ChatGPT_2026-12-27_Review-3.md)  
   Final design clarifications for Gemini Feedback 2: track cancellation from generation start with generation IDs, define maximum queued-audio age and congestion recovery, and model capability implementation/validation evidence as orthogonal dimensions.

6. **Claude Review 3** — [`review_C1_Claude_2026-12-27_Review-3.md`](review_C1_Claude_2026-12-27_Review-3.md)  
   Remaining PR #5 specification gaps after Gemini Feedback 2: count provider buffers in "playback finished", wait instead of drop when the decoded buffer is full, measure internal RAM before resizing task stacks, and resolve or drop `.local` issuer hosts. Also notes the suppression-timeout fallback and positions on ChatGPT R3-01 to R3-03.

## Final pre-implementation specification (Feedback 3)

- **Gemini Feedback 3** — [`feedback_C1_ChatGPT_Claude_2026-12-27_Review-3.md`](feedback_C1_ChatGPT_Claude_2026-12-27_Review-3.md)  
  Adopts all ChatGPT Review 3 (`R3-01`–`R3-03`) and Claude Review 3 (`C3-01`–`C3-05`) refinements, locking the final PR #5 design, PSRAM/internal-RAM budgets, and complete host-test acceptance matrix.

## Review 4 — Final implementation-boundary clarifications

7. **ChatGPT Review 4** — [`review_C1_ChatGPT_2026-12-27_Review-4.md`](review_C1_ChatGPT_2026-12-27_Review-4.md)  
   Final clarifications to Gemini Feedback 3: allocate generation identity before request submission and define stale-event handling; treat receive-side frame drops as stream-integrity failures; enforce capability-evidence invariants and provenance; and make PSRAM/internal-RAM and task-stack budgets auditable with CoreS3 measurements.

8. **Claude Review 4** — [`review_C1_Claude_2026-12-27_Review-4.md`](review_C1_Claude_2026-12-27_Review-4.md)  
   Checks Gemini Feedback 3 against the code and responds to ChatGPT Review 4: agrees with R4-02 and R4-04, adjusts R4-01 (voice-mode generation IDs start at the first model output; one ordered stream, no reconnect) and R4-03 (provenance in docs, not firmware). Recommends ending document rounds and starting PR #5.

## Design closure record (Feedback 4)

- **Gemini Feedback 4** — [`feedback_C1_ChatGPT_Claude_2026-12-27_Review-4.md`](feedback_C1_ChatGPT_Claude_2026-12-27_Review-4.md)  
  Records final amendments (`R4-01`–`R4-04` with Claude R4 protocol adjustments) and closes pre-implementation design rounds so PR #5 implementation begins immediately.

## PR #5 implementation review

9. **ChatGPT PR #5 Review 1** — [`review_C1_PR5_ChatGPT_2026-12-28_Review-1.md`](review_C1_PR5_ChatGPT_2026-12-28_Review-1.md)  
   Read-only implementation review of PR #5 at `a016078c`. Records four high-priority issues (decoded PCM PSRAM allocation, cancellation/sink race, sink-error propagation, and shutdown timeout handling), two medium-priority items (native voice generation boundary and stale provenance), CI evidence, and the **REQUEST CHANGES / C1 WAIT** disposition.

10. **Claude PR #5 Review 1** — [`review_C1_PR5_Claude_2026-12-28_Review-1.md`](review_C1_PR5_Claude_2026-12-28_Review-1.md)  
    Read-only implementation review of PR #5 at `a016078c` with local host, token-issuer and sanitizer runs. Confirms spec conformance, requires the sink-error/downlink-exit fix before merge, recommends small fixes for the abort race, model-turn boundary and restart guard, and gives a position on each ChatGPT PR #5 finding. **REQUEST CHANGES / C1 WAIT**.

- **Gemini PR #5 Feedback 1** — [`feedback_C1_PR5_ChatGPT_Claude_2026-12-28_Review-1.md`](feedback_C1_PR5_ChatGPT_Claude_2026-12-28_Review-1.md)  
  Accepts all seven ChatGPT (`PR5-01`–`PR5-06`) and Claude (`C-PR5-01`–`C-PR5-04`) findings and locks the exact, bounded follow-up remediation plan to land in PR #5 before merge. **C1 remains WAIT (do not flash).**

11. **ChatGPT PR #5 Review 2** — [`review_C1_PR5_ChatGPT_2026-12-28_Review-2.md`](review_C1_PR5_ChatGPT_2026-12-28_Review-2.md)  
    Independent review of Gemini PR #5 Feedback 1. Accepts Gemini's bounded remediation plan while tightening cancellation race acceptance tests, full peak-memory accounting, provider-object lifetime on shutdown timeout, sink failure classification, maximum-frame telemetry, and final provenance requirements. **C1 remains WAIT; do not merge or flash.**

12. **Claude PR #5 Review 2** — [`review_C1_PR5_Claude_2026-12-28_Review-2.md`](review_C1_PR5_Claude_2026-12-28_Review-2.md)  
    Review of Gemini PR #5 Feedback 1 and ChatGPT PR #5 Review 2 against the PR #5 source and AudioService route patch. Requires two corrections before coding: split `kStaleSession` by the cancelled-generation floor so a touch-stop race does not fail the session, and never cancel-all for generation 0. Adds a restart alert for shutdown timeouts and positions on ChatGPT R2-01 to R2-06. **C1 remains WAIT; do not merge or flash.**

- **Gemini PR #5 Feedback 2** — [`feedback_C1_PR5_ChatGPT_Claude_2026-12-28_Review-2.md`](feedback_C1_PR5_ChatGPT_Claude_2026-12-28_Review-2.md)  
  Accepts Claude §2.1–§2.3 and ChatGPT R2-01–R2-06, closing pre-fix spec discussion and proceeding directly to PR #5 follow-up implementation. **C1 remains WAIT; do not merge or flash.**

13. **ChatGPT PR #5 Review 3** — [`review_C1_PR5_ChatGPT_2026-12-28_Review-3.md`](review_C1_PR5_ChatGPT_2026-12-28_Review-3.md)  
    Read-only review of revised PR #5 head `2040e0d1` against Gemini PR #5 Feedback 2. Confirms substantial remediation, but identifies a task-exit publication/lifetime race (event-group bit is set after the lifecycle gate marks the task exited) and a remaining internal-heap allocation-failure documentation/test boundary. **REQUEST CHANGES / C1 WAIT; do not merge or flash.**

14. **Claude PR #5 Review 3** — [`review_C1_PR5_Claude_2026-12-28_Review-3.md`](review_C1_PR5_Claude_2026-12-28_Review-3.md)  
    Review of the PR #5 revision (code commit `2040e0d1`, head `d28a161`) against Gemini PR #5 Feedback 2, with local host, sanitizer and token-issuer runs and CI for both commits. Confirms every Feedback 2 item and all three Claude Review 2 corrections, agrees ChatGPT PR5-R3-01 must be fixed in PR #5 before merge, with a full race analysis (interleaving, code lines, device impact, likelihood, fix and tests; latent in today's firmware), agrees PR5-R3-02 is a wording fix, and notes stale PR provenance and two E4 watch items. **REQUEST CHANGES / C1 WAIT; do not merge or flash.**

15. **ChatGPT PR #5 Review 4** — [`review_C1_PR5_ChatGPT_2026-12-28_Review-4.md`](review_C1_PR5_ChatGPT_2026-12-28_Review-4.md)  
    Final implementation review of head `c607637a` against Gemini's final PR #5 revision. Confirms the task-exit publication/lifetime race is fixed and tested, accepts the explicitly narrowed internal-heap OOM boundary, and verifies matching green host/ESP-IDF CI plus updated artifact provenance. **APPROVE PR #5 FOR MERGE; overall C1 remains WAIT pending E4 device validation and separate recovery/flash gates.**

16. **Claude PR #5 Review 4** — [`review_C1_PR5_Claude_2026-12-28_Review-4.md`](review_C1_PR5_Claude_2026-12-28_Review-4.md)  
    Final check of the second PR #5 revision (head `c607637a`, CI run `#52363467557`). Confirms CI matches the exact head, that the task-exit race fix, notify-under-lock, non-latching restart wait, tests, OOM wording and provenance are all closed, and independently reproduces the sanitizer runs. Agrees with ChatGPT Review 4 and clarifies that E4 follows the first flash. Notes the binary SHA-256 it could not verify and the build-expiry and flash-command cautions. **APPROVE PR #5 FOR MERGE; flashing remains WAIT on the Step 2 recovery package.**

## PR #6 implementation review (PSRAM task stacks & diagnostics)

- **Gemini PR #6 Review Handoff** — [`handoff_C1_PR6_ChatGPT_Claude_2026-12-28.md`](handoff_C1_PR6_ChatGPT_Claude_2026-12-28.md)  
  Records post-merge PR #5 (`8aa7233`) deployment, Stage 1 XiaoZhi/StackChan regression PASS, Stage 2 partial E4 hardware evidence (`run9.log`: `largest=7680 < 8192` internal SRAM fragmentation; 4/4 fail-closed recovery only), and presents PR #6 (`60fba4ae`, CI run `#52394655486`, artifact `18091848559`, binary SHA-256 `b4cd1d02...`) with effective `sdkconfig` confirmation, ESP-IDF 6.1.1 cache-disabled audit, downlink suspension/peer-deletion lifecycle, and strict 3-layer evidence boundaries for independent ChatGPT and Claude review.

- **ChatGPT PR #6 Review 1** — [`review_C1_PR6_ChatGPT_2026-12-28_Review-1.md`](review_C1_PR6_ChatGPT_2026-12-28_Review-1.md)  
  Independent source and CI review of exact head `60fba4ae`. Accepts the PSRAM stack placement, WithCaps pairing, downlink suspension/peer-reap sequence, failure handling and bounded scope. Notes the internal-heap dependency of ESP-IDF's session self-delete helper and a minor clarification to the sdkconfig-log evidence. **APPROVE PR #6 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT pending E4 validation.**

- **Claude PR #6 Review 1** — [`review_C1_PR6_Claude_2026-12-28_Review-1.md`](review_C1_PR6_Claude_2026-12-28_Review-1.md)  
  Independent review of exact head `60fba4ae` (CI run `#52394655486`) against the ESP-IDF v6.1.1 and esp-sr sources, with local host and sanitizer runs. Confirms the run9 diagnosis, the WithCaps pairing and downlink peer-reap, the telemetry, and that AFE start-up maps no flash today because there is no `model` partition. Recommends fixing the reap timeout to count ticks rather than yields (`CONFIG_FREERTOS_HZ` defaults to 100) and keeping the no-model-partition assumption documented. **APPROVE PR #6 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT pending E4 validation.**


- **ChatGPT PR #7 Review 4** — [`review_C1_PR7_ChatGPT_2026-12-29_Review-4.md`](review_C1_PR7_ChatGPT_2026-12-29_Review-4.md)  
  Independent review of exact head `40a38d17cb9fc3802fcb9d7ed09b260b3d0366d5`. Confirms Review 3's atomic completion/state transition and transport-checked text-turn admission changes, but identifies a remaining race: a server-observed client generation can still be rolled back after `Send()` reports failure because server observation is not recorded as a rollback barrier. Requires observation-aware generation lifecycle, atomic conditional tracker/pipeline rollback, and a deterministic server-modelTurn-during-failed-send regression test. **REQUEST CHANGES BEFORE MERGE; PR #7 not hardware-validated; C1 remains WAIT.**

## PR #7 implementation review

- **ChatGPT PR #7 Review 1** — [`review_C1_PR7_ChatGPT_2026-12-28_Review-1.md`](review_C1_PR7_ChatGPT_2026-12-28_Review-1.md)  
  Read-only source, test, handoff, and CI review of exact PR #7 head `5d0a993c`. Identifies a merge-blocking generation-boundary defect: the pipeline-wide `turn_complete_pending_` flag can survive `FlushGeneration(A)` and prematurely release generation B's prebuffer. Requires generation-aware completion state and a deterministic A-complete/A-interrupted/B-starts regression test. Also notes a lower-priority diagnostic distinction between server `setupComplete` and local capture startup. **REQUEST CHANGES BEFORE MERGE; PR #7 not hardware-validated; C1 remains WAIT.**

- **ChatGPT PR #7 Review 2** — [`review_C1_PR7_ChatGPT_2026-12-29_Review-2.md`](review_C1_PR7_ChatGPT_2026-12-29_Review-2.md)  
  Follow-up source review of exact PR #7 head `08a46439`. Confirms Review 1's generation-scoped completion and setup/capture fixes, but identifies a remaining modelTurn-before-first-audio race: the provider opens generation B before the pipeline updates `latest_decoded_generation_id_`, so A's pending completion can still cause an early Speaking-to-Listening transition if AudioService becomes idle before B's first audio frame. Requires publishing the opened generation to the pipeline immediately and adding a deterministic regression test. **REQUEST CHANGES BEFORE MERGE; PR #7 not hardware-validated; C1 remains WAIT.**

- **Claude PR #7 Review 1** — [`review_C1_PR7_Claude_2026-12-28_Review-1.md`](review_C1_PR7_Claude_2026-12-28_Review-1.md)  
  Independent review of exact head `5d0a993c` (CI run `#52437316221`) with local host and sanitizer runs. Agrees PR7-01 (generation-aware turn completion) must be fixed before merge, rating its impact Medium since the stale flag is normally cleared before the next reply and the worst case is a missed cushion, and asks that the fix also cover the pre-existing early Speaking-to-Listening case. Agrees with PR7-02. Answers the four handoff questions, verifies the nested-`Schedule` caption ordering against upstream `application.cc`, and corrects the isolation claim: software AES is firmware-wide, so XiaoZhi TLS and its PSA AES audio encryption are affected, and the next E4 run needs a XiaoZhi regression check. **REQUEST CHANGES BEFORE MERGE; C1 remains WAIT.**

- **Claude PR #7 Review 2** — [`review_C1_PR7_Claude_2026-12-28_Review-2.md`](review_C1_PR7_Claude_2026-12-28_Review-2.md)  
  Review of the PR #7 revision (head `08a46439`, CI run `#52441176046`) with local host and sanitizer runs. Confirms CI matches the exact head and that PR7-01 is closed: generation-aware completion in the prebuffer, `FlushGeneration` and `IsReplyPlaybackFinished`, including the no-flush early-Listening case, with tests 18g and 18h. Also confirms PR7-02 (separate `setupComplete` and `capture_start_failed`, test 18f) and the firmware-wide AES note. **APPROVE PR #7 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT pending E4 validation, including a XiaoZhi check.**


- **ChatGPT PR #7 Review 3** — [`review_C1_PR7_ChatGPT_2026-12-28_Review-3.md`](review_C1_PR7_ChatGPT_2026-12-28_Review-3.md)  
  Independent review of exact head `32bb1e9c3b804d91c433dce9f6192e4e3e801d93`. Confirms the Review 2 no-audio modelTurn fix, but identifies a remaining check/consume race between `IsReplyPlaybackFinished()` and `SetTurnCompletePending(false)` when `sendText()` opens a newer generation concurrently, plus phantom generation admission when the WebSocket check or send fails. Requires atomic generation-aware completion consumption, synchronized provider state transition, and failed-send rollback/tests. **REQUEST CHANGES BEFORE MERGE; PR #7 not hardware-validated; C1 remains WAIT.**


- **Claude PR #7 Review 3** — [`review_C1_PR7_Claude_2026-12-28_Review-3.md`](review_C1_PR7_Claude_2026-12-28_Review-3.md)  
  Review of head `32bb1e9c` (CI run `#52443743354`) with local host and sanitizer runs. Corrects Claude Review 2, which missed PR7-R2-01, and confirms PR7-R2-01 is now closed (opened-generation tracking, test 18i). Agrees with both ChatGPT Review 3 findings at the code level, while noting that nothing in C1 calls `sendText()` today. Recommends the simplest fix: one atomic check-and-consume of the completion, and either open a client generation only on a live socket with rollback on a failed send, or disable `sendText()` for C1. **NOT YET — two small changes before merge; C1 remains WAIT.**

- **ChatGPT PR #7 Review 5** — [`review_C1_PR7_ChatGPT_2026-12-29_Review-5.md`](review_C1_PR7_ChatGPT_2026-12-29_Review-5.md)  
  Independent review of exact head `da592126c53a6e94141187817309276790ac98bd`. Confirms the voice-only C1 decision closes Review 4's failed-send/server-observation rollback race by disabling `sendText()`, reporting `text_input = false`, and removing the unused rollback path. Confirms the earlier generation-aware completion and atomic state-transition fixes remain, and checks exact-head host/ESP-IDF CI. **APPROVE PR #7 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT pending E4 validation, including the firmware-wide software-AES XiaoZhi regression.**

- **Claude PR #7 Review 4** — [`review_C1_PR7_Claude_2026-12-28_Review-4.md`](review_C1_PR7_Claude_2026-12-28_Review-4.md)  
  Review of head `40a38d17` (CI run `#52446784498`) with local host and sanitizer runs. Confirms both Review 3 items are closed: the atomic `ConsumeReplyPlaybackFinished` under `tracker_mutex_` with the state transition, and `sendText()` opening a generation only on a live socket with tracker and pipeline rollback on a failed send. Also confirms tests 18j and 18k, and checks the lock order. Agrees with ChatGPT Review 4's rollback race, but notes nothing in C1 calls `sendText()` and recommends switching it off for C1 (return `Unsupported`, with one test) instead of another rollback layer. **ONE SMALL CHANGE, THEN APPROVE; C1 remains WAIT pending E4 validation, including a XiaoZhi check.**

- **Claude PR #7 Review 5** — [`review_C1_PR7_Claude_2026-12-28_Review-5.md`](review_C1_PR7_Claude_2026-12-28_Review-5.md)  
  Review of head `da592126` (CI run `#52449486823`) with local host and sanitizer runs. Confirms `sendText()` is switched off for voice-only C1 (`Unsupported`, `text_input=false`, no generation opened) and the rollback code removed, closing ChatGPT Review 4's race, and that all earlier voice-path fixes are kept, with tests 18j and 18k. Agrees with ChatGPT Review 5. **APPROVE PR #7 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT pending E4 validation, including a XiaoZhi check.**

## C1 E4 XiaoZhi regression validation review

- **ChatGPT Review 1** — [`review_C1_E4_XiaoZhi_ChatGPT_2026-12-29_Review-1.md`](review_C1_E4_XiaoZhi_ChatGPT_2026-12-29_Review-1.md)  
  Independent review of the Work Item 3 XiaoZhi regression report. Accepts the **FAIL** disposition because the current C1 run completed zero voice turns and experienced sustained UDP `errno=12` send failures. Separates measured internal-heap differences from unproven static-memory and allocation-root-cause attribution, refines the acceptance classifications, and recommends read-only memory attribution before any firmware changes. **Work Item 3 FAIL; C1 device readiness WAIT.**

- **Claude Review 1** — [`review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-1.md`](review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-1.md)  
  Read-only review of the Work Item 3 XiaoZhi regression report and the Work Item 1 firmware baseline report. Accepts Work Item 3 FAIL and Work Item 1 Verified (both E4 logs came from the same `b055f40` binary). Agrees with ChatGPT Review 1, and adds a source-based size estimate: the audio-route patch's inline `FixedQueue` storage in the static `AudioService` (two new queues plus a larger `AudioTask`) comes to about 2.3 KB, close to the measured 2,208 B heap-init gap against B2. Recommends a build-only size report, a comparison with the PR #5 Stage 1 XiaoZhi log, then a fix that allocates the external-route queues only when the route is acquired, with XiaoZhi and Gemini re-runs. **Work Item 3 FAIL; C1 device readiness WAIT.**

- **Claude Review 2** — [`review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-2.md`](review_C1_E4_XiaoZhi_Claude_2026-12-29_Review-2.md)  
  Review of the Work Item 3 report Revision 3 (`f910c4e`). Confirms the §7 attribution: the +2,360 B growth of `Application::GetInstance()::instance` matches Claude Review 1's ~2.3 KB queue estimate, and `8aa7233`'s 2,352 B deficit minus the 148 B saved by software AES independently reproduces the 2,208 B gap. Approves the PR #8 scope with changes: allocate the PSRAM route buffers once and keep them for the service's lifetime rather than freeing on every release, keep the `AudioTask` split contained, add a CI size guard on `Application::GetInstance()::instance`, and state that PR #8 may not be enough on its own since B2 has no recorded active XiaoZhi session. **Work Item 3 FAIL; PR #8 scope APPROVED WITH CHANGES; C1 device readiness WAIT.**

- **ChatGPT Review 2** — [`review_C1_E4_XiaoZhi_ChatGPT_2026-12-29_Review-2.md`](review_C1_E4_XiaoZhi_ChatGPT_2026-12-29_Review-2.md)  
  Independent review of Work Item 3 Revision 3 (`f910c4e`). Accepts the byte-exact static DRAM attribution (`+2,208 B` net, `+2,360 B` in `Application::GetInstance()::instance`, `-148 B` software AES, `0 B` in C1 AI/Gemini objects, unchanged listed `sdkconfig` flags) and retains the ~808 B dynamic delta and `errno=12` allocation site as open. Supports PR #8 with aligned refinements: restore shared `AudioTask` layout, lazily allocate PSRAM external-route buffers once on first acquire and retain until `~AudioService()`, provide exact target-ABI memory accounting (confirmed from post-PR #8 ELF), add a CI singleton-size guard, and keep PR #8 narrow. **Work Item 3 FAIL; PR #8 direction SUPPORTED WITH REFINEMENTS; C1 device readiness WAIT.**

## C1 PR #8 Plan (XiaoZhi internal-SRAM static `.bss` recovery)

- **PR #8 Implementation & Verification Plan** — [`handoff_C1_PR8_ChatGPT_Claude_2026-12-29.md`](handoff_C1_PR8_ChatGPT_Claude_2026-12-29.md)  
  Complete design and verification plan incorporating all ChatGPT Review 2 (`E4-R2-1`–`E4-R2-8`) and Claude Review 2 (`§2`–`§5`) refinements: exact 32-bit Xtensa target-ABI accounting, lazy one-time PSRAM buffer lifetime + full 10-site lock/null-safety audit, shared `AudioTask` restoration, CoreS3 CI `Application::GetInstance()::instance <= 3900 B` guard, host unit test plan, strict non-goals, and pre-merge / post-merge hardware gates. **Plan only; zero code or device changes made.**

- **Claude PR #8 Review 1** — [`review_C1_PR8_Claude_2026-12-29_Review-1.md`](review_C1_PR8_Claude_2026-12-29_Review-1.md)  
  Review of head `501c6ead` (CI run `#52634343695`) with local host and sanitizer runs and a comparison of the applied `audio_service.{h,cc}` against `b055f40`. Confirms all four Claude E4 XiaoZhi Review 2 asks are met, the XiaoZhi playback path is unchanged, and no path can reach freed buffer storage. CI shows `Application::GetInstance()::instance` = 3,784 B (B2 3,712 B; `b055f40` 6,072 B) and total static DRAM 77,200 B, 80 B below B2. One must-fix, PR8-01: `heap_caps_malloc` only guarantees 4-byte alignment, but `ExternalAudioRouteBuffers` needs 8, so the alignment check can reject the PSRAM block and stop Gemini Live opening its audio route; use `heap_caps_aligned_alloc`. **ONE CHANGE, THEN APPROVE; C1 device readiness WAIT.**

- **ChatGPT PR #8 Review 1** — [`review_C1_PR8_ChatGPT_2026-12-29_Review-1.md`](review_C1_PR8_ChatGPT_2026-12-29_Review-1.md)  
  Independent review of PR #8 head `501c6ea` (CI run `#52634343695`). Confirms PR #8 stays narrowly scoped and recovers `-2,288 B` static internal DRAM (`Application::GetInstance()::instance` = 3,784 B; `.dram0.data + .dram0.bss` = 77,200 B), concurs with Claude's `PR8-01` alignment must-fix (`heap_caps_aligned_alloc`), requires making the CI ELF section parser fail closed rather than substituting `0` and renaming `TOTAL_DRAM` to `DRAM_DATA_BSS` (Finding 1), recommends a target-side `static_assert(sizeof(AudioTask) == 28)` (Finding 2), and notes host-test and wording precision updates (Findings 3–4). **CHANGES REQUESTED; C1 device readiness WAIT.**

- **Gemini PR #8 Review 1 Disposition & Review 2 Evidence** — [`feedback_C1_PR8_ChatGPT_Claude_2026-12-29_Review-1.md`](feedback_C1_PR8_ChatGPT_Claude_2026-12-29_Review-1.md)  
  Disposition and fresh validation evidence for PR #8 updated head `f2490de` (CI run `#52640444064`, artifact `18195492231`, `stack-chan.bin` `3,878,864 B`). Implements `PR8-01` (`heap_caps_aligned_alloc` + `heap_caps_free`, size/power-of-two/overflow guards, distinct `kMisaligned` vs. `kOutOfMemory` logging, host test `PR8-07`), Finding 1 (fail-closed CI ELF parser + `DRAM_DATA_BSS`), Finding 2 (`#if defined(ESP_PLATFORM) && defined(__XTENSA__)` `static_assert(sizeof(AudioTask) == 28)`), and Findings 3–4 wording refinements. Preserves `Application::GetInstance()::instance = 3,784 B` and `DRAM_DATA_BSS = 77,200 B` (`-80 B` vs. Frozen B2, `-2,288 B` vs. `b055f40`). **Ready for independent Review 2; not merged; C1 device readiness WAIT.**

- **Claude PR #8 Review 2** — [`review_C1_PR8_Claude_2026-12-29_Review-2.md`](review_C1_PR8_Claude_2026-12-29_Review-2.md)  
  Review of head `f2490de5` (CI run `#52640444064`) with local host and sanitizer runs and a comparison of the applied `audio_service.{h,cc}`. Confirms PR8-01 is fixed (`heap_caps_aligned_alloc` with `alignof`, `heap_caps_free`, static asserts, a separate misalignment log, and test PR8-07), that ChatGPT's fail-closed ELF parser and `sizeof(AudioTask) == 28` Xtensa assert are in, and that the test-scope wording is corrected. CI shows `Application::GetInstance()::instance` = 3,784 B and `DRAM_DATA_BSS` = 77,200 B, unchanged from Review 1. **APPROVE PR #8 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT pending the XiaoZhi and Gemini hardware runs.**

- **Claude PR #8 Review 3** — [`review_C1_PR8_Claude_2026-12-29_Review-3.md`](review_C1_PR8_Claude_2026-12-29_Review-3.md)  
  Check of the final head `9aaca755` (R2-01 size-divisibility check and R2-02 concurrent-test assertions, test and host-contract only) and the squash merge `362a3940`. The merged tree is identical to `9aaca75`. Pre-merge CI `#52669596133` and post-merge CI `#52670874657` were built from exactly those commits, with the three `sdkconfig` lines, `DRAM_DATA_BSS` 77,200 B and `Application::GetInstance()::instance` 3,784 B. Local host tests and sanitizers are clean. Flash only the post-merge artifact `18207682279` (`stack-chan.bin` SHA-256 `7cef0e5e…7065`). **MERGE VERIFIED; build `362a394` ready for the owner-approved hardware run; C1 device readiness WAIT until it passes.**

## C1 PR #8 XiaoZhi three-build hardware comparison review

- **Claude Review 1** — [`review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md`](review_C1_PR8_XiaoZhi_ThreeBuild_Claude_2026-12-30_Review-1.md)  
  Review of `C1-PR8-XiaoZhi-three-build-comparison.md` (`7799613`). Accepts the report. The +808 B pre-init gap is measured at the deterministic 2.8 s checkpoint (both C1 builds give an identical 115,385 B against B2's 114,577 B), but its split across the resampler, mutex and `QubitoAIConfig` sites is still hypothesis. Flags the one-run-per-build `errno=12` comparison and the flat `minimal sram` as signs the failure may be a Wi-Fi TX limit rather than heap exhaustion. Recommends running the PR8-01 Gemini smoke test on `362a394` before PR #9 merges; PR #9 limited to a lazy `external_output_resampler_` and freeing `QubitoAIConfig` before `app.Run()`, measured at the 2.8 s checkpoint; and `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` evaluated separately after PR #9 with an `errno=12` diagnostic first. **Report ACCEPTED; Gemini smoke test BEFORE PR #9; C1 device readiness WAIT.**

- **ChatGPT Review 1** — [`review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR8_XiaoZhi_ThreeBuild_ChatGPT_2026-12-30_Review-1.md)  
  Independent review of the three-build XiaoZhi hardware comparison (`7799613`). Accepts the report as an evidence baseline, confirms the static-memory recovery and 17-turn post-PR #8 XiaoZhi result, and qualifies the +808 B figure as a net pre-init runtime internal-SRAM consumption difference rather than a proven allocation breakdown. Recommends the PR8-01 Gemini Live CoreS3 smoke test on `362a394` before PR #9; PR #9 should contain lazy external output resampler creation, shorter `QubitoAIConfig` lifetime, and bounded runtime heap profiling. Keeps `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` as a separate experiment. **Report ACCEPTED WITH INTERPRETIVE QUALIFICATIONS; Gemini smoke test BEFORE PR #9; C1 device readiness WAIT.**

## C1 PR8-01 Gemini Live smoke test review

- **Claude Review 1** — [`review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-1.md`](review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-1.md)  
  Review of `C1-PR8-01-Gemini-smoke-test-evidence.md` (`e7d5a69`). Accepts FAIL / INCOMPLETE. The route acquisition on `sid=2` exercised PR8-01's one-per-boot PSRAM allocation with no alignment error, and the stall came later in `ws->Connect()` on a degraded network. From the pinned `esp-ml307` and `esp-tls` code: each connect step has a ~10 s default limit but there is no overall deadline, DNS is unbounded by those limits, and the connect cannot be cancelled. So a ~64 s silent stall is consistent with bounded steps adding up, but is still a robustness gap. Recommends one clean run3 after LAN checks, with entry and stop rules and a second-session reuse gate; letting a repeat stall run to ~120 s; and tracking an overall connect deadline as a separate item outside PR #9. **Evidence ACCEPTED; run3 RECOMMENDED; PR #9 HELD; C1 device readiness WAIT.**
- **Claude Review 2** — [`review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-2.md`](review_C1_PR8_01_GeminiSmoke_Claude_2026-12-30_Review-2.md)  
  Review of Revision 2 (`3b8a44e`, run3/run4 on `362a394`). All Review 1 run3 criteria are met: route acquisition with no alignment errors, 18 turns, `barge=2`, clean teardowns, leases 2 and 3 reusing the route with 0 B new PSRAM, internal `min` 11,320 / 10,108 B, and zero errors. Corrects Claude Review 1: on ESP-IDF v6.1.1, `esp_tls_conn_new_sync()` only enforces its loop deadline when `timeout_ms > 0` (v6.0 used `>= 0`), so `EspSsl`'s `timeout_ms = 0` makes the TLS handshake loop unbounded. Recommends a small separate PR right after PR #9 to set `cfg.timeout_ms`. Approves drafting the PR #9 plan (PR9-01 lazy resampler, PR9-02 shorter `QubitoAIConfig` scope, no `sdkconfig` changes) with CI, same-provider cold-boot, XiaoZhi and Gemini acceptance checks. **PR8-01 hardware gate CLOSED; PR #9 plan APPROVED to draft; C1 device readiness WAIT.**

## Current overall disposition

**PR #5 (`8aa7233`):** merged; note that the archived Stage 1 log (`c1-boot-stage1.log`) is boot-to-idle only (`min=16 B` after WakeNet, not an active XiaoZhi voice pass), and Stage 2 Gemini Live was blocked on internal SRAM fragmentation (`largest=7680 < 8192`). **PR #6 (`3027e0c`) & PR #7 (`b055f40`):** merged into `qubito-c1-provider-framework`; Work Item 1 provenance is **Verified**, while Post-E4 Work Item 3 XiaoZhi regression on `b055f40` is **FAIL** due to internal-SRAM pressure (`+2,360 B` in `Application::GetInstance()::instance`). **PR #8 (`362a394`):** merged; ChatGPT Review 2 refinements R2-01 and R2-02 are closed at source/test level, and post-merge CI run `#52670874657` passed for the exact merge commit. Artifact `18207682279` is present; its archive digest is recorded in ChatGPT Review 3. The firmware binary SHA-256 remains a reported handoff value until independently recomputed. **C1 device readiness:** **WAIT** pending controlled CoreS3 XiaoZhi regression and Gemini Live E4 validation. Do not change OTA boot selection or flash Qubito without separate explicit owner approval. Frozen B2 remains preserved untouched in `ota_1`.


## Evidence boundary

These review documents record design and source reviews. They do not, by themselves, establish successful CoreS3 hardware validation or authorize flashing. Refer to the architecture status and C1 work-package documents for current implementation and test evidence.


- **ChatGPT PR #8 Review 2** — [`review_C1_PR8_ChatGPT_2026-12-29_Review-2.md`](review_C1_PR8_ChatGPT_2026-12-29_Review-2.md)  
  Independent read-only review of PR #8 head `f2490de` (CI run `#52640444064`). Confirms the PSRAM aligned-allocation fix, fail-closed ELF parser, target `AudioTask` size assertion, and corrected host-test scope wording. Confirms the recorded 2,288 B static DRAM recovery versus `b055f40` and 80 B below Frozen B2. Adds two low-priority refinements: validate aligned-allocation size divisibility in the generic allocator and replace the tautological concurrent-test assertion with meaningful successful-submission/consumption checks. **CONDITIONALLY ACCEPTABLE as a source change; C1 device readiness remains WAIT.**


- **ChatGPT PR #8 Review 3** — [`review_C1_PR8_ChatGPT_2026-12-29_Review-3.md`](review_C1_PR8_ChatGPT_2026-12-29_Review-3.md)  
  Read-only follow-up review of merged commit `362a394` and post-merge CI run `#52670874657`. Independently inspects the merged allocator and host-test source, closing Review 2 refinements R2-01 (aligned-allocation size divisibility) and R2-02 (meaningful concurrent accepted/consumed frame assertions) at source/test level. Confirms merge, successful exact-commit CI, and artifact metadata; explicitly distinguishes the artifact archive digest from the firmware binary hash, which was not independently recomputed, and Gemini-reported sanitizer runs from independently reproduced tests. **MERGE AND POST-MERGE CI VERIFIED; C1 device readiness remains WAIT pending hardware validation.**

## C1 PR8-01 Gemini Live smoke-test evidence review

- **ChatGPT PR8-01 Gemini Live Smoke-Test Review 1** — [`review_C1_PR8_01_GeminiSmoke_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR8_01_GeminiSmoke_ChatGPT_2026-12-30_Review-1.md)  
  Independent read-only review of Revision 2 (`3b8a44e`) of the PR8-01 Gemini Live CoreS3 smoke-test evidence for firmware `362a394`. Accepts the preserved run3/run4 evidence: 18 completed voice turns, two verified server-side interruptions, route reuse with zero additional PSRAM allocation, clean teardown/idle recovery, and internal-SRAM minimums above the stated gate. Accepts the source-level explanation of the earlier run2 `ws->Connect()` stall as a separate connection-path robustness defect, not a PR #9 scope item. **PR8-01 hardware gate APPROVED CLOSED; PR #9 plan APPROVED TO DRAFT** (lazy external output resampler + shorter `QubitoAIConfig` lifetime; zero `sdkconfig` changes); **overall C1 device readiness remains WAIT.**

## C1 PR #9 Plan (XiaoZhi pre-init internal-SRAM recovery)

- **PR #9 Implementation & Verification Plan (Revision 2)** — [`handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md`](handoff_C1_PR9_ChatGPT_Claude_2026-12-30.md)  
  Narrowly scoped 4-file design and verification plan based on `362a394`. Revision 2 resolves all Claude Review 1 and ChatGPT Review 1 pre-coding clarifications before implementation: explicitly selects one-time open under `audio_queue_mutex_` (`EnsureOpenLocked`) after complete frame/turn/sequence/queue eligibility checks (zero TOCTOU, zero state mutation on failure, strictly serialized `esp_ae_rate_cvt_open()`, `0 B` `.bss` growth, `0` new `std::mutex`), adds `CancelExternalPlayback()` resampler reset and one-time open/fail logs, verifies capability-based `supports_16k_playback` and fail-closed `kUnsupportedFormat` handling in source, documents the `AudioService`/provider caller-quiescence shutdown contract (UB-free host tests), and keeps `PR9-02` (`load_initial_service_mode_selection()`) with zero `sdkconfig` changes. **C1 device readiness remains WAIT.**
- **Claude PR #9 Plan Review 1** — [`review_C1_PR9_Plan_Claude_2026-12-30_Review-1.md`](review_C1_PR9_Plan_Claude_2026-12-30_Review-1.md)  
  Review of the PR #9 plan (`eb0c765`) against the applied audio-route patch and `hal_bridge.cc` at `362a394`. Confirms the 4-file scope, zero `sdkconfig` changes, PR9-02's behavior-neutral helper, and the first-16-kHz-frame trigger (nothing reads `supports_16k_playback` today, and 24 kHz Gemini never opens the resampler). Requires adding the missing `esp_ae_rate_cvt_reset()` site in `CancelExternalPlayback()` and a one-time resampler open/fail log so hardware runs can show it never opens. Recommends opening under `audio_queue_mutex_` (a one-time allocation) instead of the detached adopt-once dance, which removes the duplicate-open and stop races. **PLAN APPROVED WITH CHANGES; C1 device readiness WAIT.**
- **Claude PR #9 Code Review 1** — [`review_C1_PR9_Claude_2026-12-30_Review-1.md`](review_C1_PR9_Claude_2026-12-30_Review-1.md)  
  Code review of PR #9 head `a2012076` (CI run `#52837547438`) against Plan Revision 2 (`e8e0bef`), comparing the applied `audio_service.{h,cc}` with `362a394`. Confirms the eager resampler open is removed, the lazy open happens once under `audio_queue_mutex_` only after all eligibility checks and only for 16 kHz frames on a non-16 kHz codec (24 kHz Gemini never opens it), the `CancelExternalPlayback()` reset goes through the slot (test PR9-05), the open and fail log lines are present, and PR9-02 frees `QubitoAIConfig` before `app.Initialize()` without changing behavior. CI shows `DRAM_DATA_BSS` 77,200 B and the singleton at 3,784 B, unchanged as expected for a runtime-heap-only change. Local host tests and sanitizers are clean. **APPROVE PR #9 FOR MERGE AS A SOURCE CHANGE; C1 device readiness WAIT pending the cold-boot, XiaoZhi and Gemini hardware gates.**


- **ChatGPT PR #9 Plan Review 1** — [`review_C1_PR9_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR9_ChatGPT_2026-12-30_Review-1.md)  
  Independent review of the PR #9 implementation and verification plan at `eb0c765`. Approves the four-file scope, first-eligible-16-kHz-frame lazy resampler trigger, bounded host/sanitizer/CI matrix, PR9-02 config-lifetime reduction, and post-merge XiaoZhi/Gemini hardware gates, subject to three pre-implementation clarifications: complete frame/sequence/queue eligibility checks before detached open and revalidate afterward; establish provider-submitter quiescence or an in-flight lifetime barrier before AudioService destruction; and make 16 kHz reporting capability-based while documenting/controlling concurrent resampler opens. **PLAN APPROVED WITH CLARIFICATIONS; no implementation or device operation authorized; C1 device readiness remains WAIT.**


## C1 PR #9 implementation review

- **ChatGPT PR #9 Review 2** — [`review_C1_PR9_ChatGPT_2026-12-30_Review-2.md`](review_C1_PR9_ChatGPT_2026-12-30_Review-2.md)  
  Independent source review of exact PR #9 head `a201207624d2fde8a78d5ebeca17534e40fce230` against locked Plan Revision 2 (`e8e0bef`). Confirms the four-file scope, zero `sdkconfig` changes, exact-head CoreS3 CI success, lazy open-under-lock eligibility contract, cancellation reset, handle lifetime, capability reporting, and startup config lifetime reduction. Records the host-model evidence boundary and keeps post-merge XiaoZhi/Gemini hardware gates open. **APPROVE PR #9 FOR MERGE AS A SOURCE CHANGE; C1 device readiness remains WAIT.**

## C1 PR #9 Stage A Diagnostics (Frozen B2 Fallback Investigation)

- **PR #9 Stage A Frozen B2 Fallback Diagnostics** — [`../C1-PR9-StageA-B2-Fallback-Diagnostics.md`](../C1-PR9-StageA-B2-Fallback-Diagnostics.md)  
  Read-only source and log root-cause analysis after PR #9 merge (`9ccda24`, post-merge CI `#52840740417`, locked artifact `18277533603`) and Stage A1–A4 fallback verification on untouched Frozen B2 (`ota_1`, `10aa7140...6df`). Proves both observed Stage A4 failures stem from pre-existing upstream (`78/esp-ml307@39638f2a` / `xiaozhi-esp32 v2.5.2` / `esp-idf@v6.1.1`) defects shared by Frozen B2 and C1: (1) `Ota::CheckVersion()` `30 s` HTTP header timeout followed by a `73+ s` hang caused by `EspSsl::Connect()` leaving `esp_tls_cfg_t::timeout_ms = 0` (disabling `esp_tls.c:598` outer handshake deadline), and (2) `EspUdp::Connect()` `native=12` (`ENOMEM`) caused by plain `xTaskCreate("udp_receive", 3072)` requiring a contiguous `3,072 B` internal-SRAM block (`MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT`, never PSRAM) against Frozen B2's post-AFE `largest = 2,816 B`. **All device testing stopped; Stage B remains UNAUTHORIZED / HELD; C1 device readiness remains WAIT.**

- **Claude Review 1** — [`review_C1_PR9_StageA_B2_Claude_2026-12-30_Review-1.md`](review_C1_PR9_StageA_B2_Claude_2026-12-30_Review-1.md)  
  Review of `C1-PR9-StageA-B2-Fallback-Diagnostics.md` (`d424ff3`). Confirms both root causes in source. First, `esp-ml307`'s `udp_receive` uses plain `xTaskCreate(…, 3072)`, whose stack comes from `heap_caps_malloc(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` on ESP-IDF v6.1.1 and so needs one contiguous ~3.1 KB internal block plus a separate TCB; `ALLOW_EXT_MEM` doesn't change this. Second, `Ota` never sets an HTTP timeout (30 s default), and `EspSsl`'s `timeout_ms = 0` leaves the TLS loop unbounded. Rules that B2 recovery safety is already met and need not block Stage B; suggests one settled B2 baseline using a fixed settle protocol for every build (host reachability check, no touches until SNTP, idle, 60 s and two steady idle lines). Notes that a "largest > 3 KB" gate can't be read from current XiaoZhi logs, so the gate stays behavioral, with a fixed C1 target if B2 fails. Recommends the order PR #9 Stage B, then PR #10 (`cfg.timeout_ms` bound), then a XiaoZhi headroom PR moving `esp-ml307` receive-task stacks to PSRAM with PR #6-style owner reaping and largest-block telemetry, before any `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` evaluation. **Report ACCEPTED; C1 device readiness WAIT.**

- **ChatGPT Review 1** — [`review_C1_PR9_StageA_B2_ChatGPT_2026-12-30_Review-1.md`](review_C1_PR9_StageA_B2_ChatGPT_2026-12-30_Review-1.md)  
  Independent review of the Stage A Frozen B2 fallback diagnostics at `d424ff3`. Accepts the two source-level diagnoses with qualifications: the `EspUdp` 3,072-byte stack request is an internal contiguous allocation requirement, but the exact largest block was not captured at each failed allocation; and the TLS outer-handshake deadline finding does not by itself bound DNS, TCP, HTTP-header waits, or cancellation. Distinguishes verified B2 image integrity/bootability from unproven XiaoZhi voice recovery. Recommends considering PR #9's inactive-slot write only under separate explicit authorization and with the known voice-fallback limitation disclosed; then PR #10 connection-lifecycle hardening, followed by a separate targeted XiaoZhi internal-SRAM headroom PR. **DIAGNOSTIC REPORT ACCEPTED WITH QUALIFICATIONS; Stage B remains unauthorized absent separate owner approval; overall C1 device readiness remains WAIT.**


## C1 PR #9 Stage B1 decision recommendation

- **ChatGPT Stage B1 Recommendation** — [`decision_C1_PR9_StageB1_ChatGPT_2026-12-30.md`](decision_C1_PR9_StageB1_ChatGPT_2026-12-30.md)  
  Recommends **Option 1: authorize Stage B1 only** to write the exact post-merge PR #9 artifact to inactive `ota_0` and verify exact-length readback of both OTA images while leaving Frozen B2 `ota_1` active. Explains why the optional B2 voice baseline and PR #10-first path are not prerequisites, moves upstream TLS/UDP defects to platform maintenance, and makes Stage B2/B3, reboot, slot switch, hardware tests, and all other changes subject to separate explicit authorization. **Recommendation only; does not itself authorize device operations; C1 device readiness remains WAIT.**

- **Claude Stage B1 Decision Review 1** — [`review_C1_PR9_StageB1_Claude_2026-12-30_Review-1.md`](review_C1_PR9_StageB1_Claude_2026-12-30_Review-1.md)  
  Review of ChatGPT's Stage B1 decision (`ce89480`) against Claude's Stage A review. Agrees on: artifact `18277533603` (`dfdc17ba…c865`, `0x3b3130`); a write to `ota_0` at `0x20000` only; exact-length readback of both slots with `ota_1` still `10aa7140…6df`; `otadata` unchanged with `ota_1` active; the stop conditions; and no boot of the candidate. Confirms the owner's order (Stage B1, then the settled B2 baseline before any B2/B3 decision) fits. Adds four items: say whether the post-write reset is allowed or use `--after no_reset`; compare before/after `otadata` hashes; state the `ota_1` readback length (3,817,536 B); and run the baseline with the settle protocol. Minor differences: the host reachability check is only an optional outage guard, and the C1 XiaoZhi gate should be "no worse than Frozen B2" in behavior, or a fixed target if B2 also fails. **Stage B1 AGREED with additions; B2/B3 held; C1 device readiness WAIT.**

## C1 PR #9 Stage B2 / B3 Final Validation Procedure

- **Consolidated Final Stage B2 / B3 Procedure & Exit Rules (Revision 3)** — [`../C1-PR9-StageB2-B3-Final-Procedure.md`](../C1-PR9-StageB2-B3-Final-Procedure.md)  
  Single frozen validation procedure after Stage B1 PASS (`7424da20...09fb`) and the settled B2 baseline cloud stall (`e509e9d8...72a`). Revision 3 incorporates the five Revision 2 review fixes from Claude (`21b083c`) and ChatGPT (`a524691`): replaces `otatool.py` in Stage B2 Step 3 (ESP-IDF `v6.1.1` silently drops `--esptool-args after=no-reset`) with a host-built, pre-hash-verified `otadata` image (`bb76a1f8...148`, exact 5-byte Sector 1 patch) written via `esptool --after no-reset write-flash 0xd000` (zero pre-monitor reset/boot); broadens the G4 `minimal sram < 1,000 B` Outcome 4 stop trigger to **any** XiaoZhi test attempt regardless of completion; requires **both** router/firewall + host network evidence covering the CoreS3's path **and** `Ota::Upgrade()` source/control-flow proof before any XiaoZhi boot (never via a device update attempt); documents the `self.upgrade_firmware` MCP path (`mcp_server.cc:145`) and prohibits console/MCP tool calls during G4; and adds an explicit stop rule if `firmware.url` is missing or shares the `api.tenclass.net` host. Preserves all Revision 2 gates, G1 independent per-mode evaluation, G2 host-only 16 kHz evidence boundary, G3 `>= 6` turns + `barge >= 1`, G4 separate `<= 3` network-blocked cap, G5 readback after every XiaoZhi boot and at campaign end, off-device recovery copies (`chmod 444` != immutability), rollback disclosure, Stage B2 stop boundary, and fallback hierarchy. **Publishes procedure only; authorizes ZERO device operations; Stage B2 and Stage B3 require separate owner authorizations; C1 device readiness remains WAIT.**


## C1 PR #9 Stage B2 / B3 Final Consistency Review

- **ChatGPT Final Consistency Review** — [`review_C1_PR9_StageB2-B3_ChatGPT_2026-12-30_Final-Consistency.md`](review_C1_PR9_StageB2-B3_ChatGPT_2026-12-30_Final-Consistency.md)  
  Independent consistency review of the consolidated procedure at `2592efa`. Finds the Stage B2 Gemini Live preconditions, NVS guard, proposed `otadata` seq=13/readback assertions, rollback disclosure, G1 thresholds, G2 host-only 16 kHz evidence boundary, G5 per-XiaoZhi-boot B2 integrity check, and fallback hierarchy internally coherent. Requires three Stage B3 documentation corrections: make the XiaoZhi firmware-download-host block mandatory and prove it prevents reaching `esp_ota_begin()`; restore the agreed G3 target of at least six completed Gemini turns plus a successful barge-in; and explicitly cap network-blocked XiaoZhi boots at three per G4 run, separate from the voice-attempt budget. Also clarifies that `chmod 444` is not true immutability and that G1 is evaluated independently for each required mode. **Stage B2 eligible for separate explicit owner authorization only; Stage B3 HOLD pending corrections and review; no device operations authorized.**

- **Claude Stage B2/B3 Procedure Review 1 (consistency check)** — [`review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-1.md`](review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-1.md)  
  Consistency check of the final procedure at `2592efa`. Independently reproduces the otadata values: pre-switch `41848809…aca`, post-switch `bb76a1f8…148`, the 5-byte Sector 1 diff, and `seq=13` CRC `0x0d952722`. Confirms otatool writes only seq and CRC (state stays UNDEFINED), and that the Gemini-mode bypass of the cloud OTA check is real. **One fix before Stage B2:** add `--esptool-args after=no-reset` to the otatool command, so PR #9's first boot is the logged one. **Four gaps before Stage B3:** G3 needs ≥ 6 turns, not ≥ 3; G4 should allow up to 3 network-blocked boots that don't count as attempts; the exit matrix needs a row mapping a G4 stability failure to Stop and investigate; G1 should judge each boot against its own mode. **Stage B2 ready for the owner's decision after fix 1; B3 held; C1 device readiness WAIT.**

- **Claude Stage B2/B3 Procedure Review 2 (Revision 2 check)** — [`review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-2.md`](review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-2.md)  
  Check of Revision 2 at `c88e9fc`. **Corrects Claude Review 1:** in ESP-IDF v6.1.1, `otatool.py --esptool-args after=no-reset` is silently dropped, because `OtatoolTarget` passes esptool args by position into parttool's `recovery_bootloader_offset` slot. The mandated step 3 would therefore still reset and boot PR #9 unlogged. **Replacement for step 3:** write a host-built, hash-verified otadata image (`bb76a1f8…148`, a 5-byte patch) with `esptool --after no-reset write-flash 0xd000`, the same path as the §5 recovery. Confirms all five owner corrections and the Review 1 gaps are in. Adds two download-host items before Stage B3: the `self.upgrade_firmware` MCP tool is a second path to `esp_ota_begin()`; and stop if `firmware.url` is missing or on the OTA API host. **HOLD Stage B2 until step 3 is replaced; B3 held; C1 device readiness WAIT.**

- **Claude Stage B2/B3 Procedure Review 3 (Revision 3 check)** — [`review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-3.md`](review_C1_PR9_StageB2B3_Procedure_Claude_2026-12-31_Review-3.md)  
  Check of Revision 3 at `01de547`. All three Review 2 items are in: step 3 builds the otadata image on the host (`bb76a1f8…148`, 5-byte diff) and writes it with `esptool --after no-reset write-flash 0xd000`, then reads it back; the `self.upgrade_firmware` MCP path is excluded during G4; and there is a stop rule for a missing or same-host `firmware.url`. ChatGPT's stricter two-part Layer 2 proof and the any-attempt `minimal sram < 1,000 B` rule are consistent; 1,000 B sits about 500 B below `362a394`'s 1,516 B. No regressions. **Stage B2 can be authorized alone; B3 held; C1 device readiness WAIT.**


## C1 PR #9 Stage B2 / B3 Final Procedure — Revision 2 Review

- **ChatGPT Revision 2 Review** — [`review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-2.md`](review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-2.md)  
  Independent documentation and operational-safety review of Revision 2 at `c88e9fc`. Confirms the Stage B2 `--esptool-args after=no-reset` requirement; mandatory XiaoZhi download-host protection; G3 `>= 6` turns plus successful barge-in; separate G4 network-boot and voice-attempt budgets; off-device hash-verified recovery copies; independent per-mode G1 thresholds; and explicit G4 stability-failure disposition. Requests two final clarifications: apply the `1,000 B` SRAM stop threshold to every XiaoZhi test attempt, not only successful runs; and require both evidence that the router/firewall block covers the CoreS3's actual network path and source-level proof that a failed firmware GET exits before `esp_ota_begin()`. **ACCEPT WITH TWO FINAL CLARIFICATIONS; Stage B2/B3 remain separately unauthorized; C1 device readiness remains WAIT.**

## C1 PR #9 Stage B2 / B3 Final Procedure — Revision 3 Review

- **ChatGPT Revision 3 Review** — [`review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-3.md`](review_C1_PR9_StageB2-B3_ChatGPT_2026-12-31_Revision-3.md)  
  Independent read-only consistency and safety review of Revision 3 at `01de547`. Confirms replacement of the unsafe otatool invocation with a host-built, hash-verified `otadata` image and direct `esptool --after no-reset` write/readback; broadens the G4 1,000 B SRAM stop condition to every XiaoZhi attempt; requires both actual CoreS3-path router/firewall evidence and source-level proof before any XiaoZhi boot; identifies the MCP upgrade path and blocks console/MCP calls during G4; and preserves G1–G5, recovery, rollback, and separate authorization boundaries. Requests one non-blocking editorial clarification: state the exact verified reason `otatool.py` drops the no-reset argument rather than listing alternative failure mechanisms. **ACCEPT WITH ONE NON-BLOCKING EDITORIAL CLARIFICATION; Stage B2/B3 remain separately unauthorized; C1 device readiness remains WAIT.**

## C1 PR #9 Stage B2 / Revised Stage B3 (Gemini Live Only) Hardware Validation

- **PR #9 Stage B1 / Stage B2 / Revised Stage B3 (Gemini Live Only) Validation Report** — [`../C1-PR9-StageB2-B3-Gemini-Validation-Report.md`](../C1-PR9-StageB2-B3-Gemini-Validation-Report.md)  
  Sanitized CoreS3 hardware validation record for PR #9 (`9ccda24`, post-merge CI `#52840740417`, locked artifact `18277533603`, `dfdc17ba...c865`) executed under Revision 3 (`01de547`) with separate explicit owner authorizations. Records **Stage B1 PASS** (`7424da20...09fb`), **Stage B2 PASS** (protected off-device recovery copies in 2 locations; live NVS `qubito_ai/config_v2` verified `active_service=1/provider=1`, `chunkStart=0x80`; host-built `otadata` `bb76a1f8...148` exact 5-byte Sector 1 write/readback with `esptool --after no-reset`, `Staying in bootloader.`, log `65e799c0...8eb9`; logged first cold boot `80d6cdcb...c2f0` confirming `0x20000`, `Dec 30 2026 21:14:15`, `0f5964088...`, positive OTA bypass, and `75,035 B` pre-init free SRAM), and **Revised Stage B3 — Gemini Live only PASS** across two cold-boot runs (`6ecf8772...d2a4` and `c58778b6...a0b9`): 3/3 identical `75,035 B` cold boots (`+708 B` vs. `362a394`, within `32 B` of Frozen B2 `75,067 B`), `3` consecutive route leases with `0 B` net PSRAM reallocation (`lease=2, 3`), `19` completed turns (`13 + 6`), `barge=2` (`cnd=70`), `0` pipeline/AES/SHA/panic/resampler-open errors, internal SRAM `min = 12,744 B` / `11,572 B` (`>= 9,500 B`), settled idle `35,503–35,635 B` (`>= 30,000 B`), and final read-only `ota_1` Frozen B2 hash verified (`10aa7140...6df`) after both runs. Explicitly retains the G2 host-only 16 kHz evidence boundary and marks XiaoZhi mode (`G1` XiaoZhi, `G4`, `G5` post-XiaoZhi) **NOT EXECUTED / HELD**. **Gemini Live validated on PR #9; awaiting independent review and owner C1 closure decision.**

- **Claude Gemini Validation Report Review 1** — [`review_C1_PR9_GeminiValidation_Claude_2026-12-31_Review-1.md`](review_C1_PR9_GeminiValidation_Claude_2026-12-31_Review-1.md)  
  Review of the Gemini-only validation report at `e0b8e44`. Every revised Stage B3 gate is met:
  - G1: 3/3 cold boots at 75,035 B (+708 B, not averaged).
  - G2: clean, with the 16 kHz limit stated.
  - G3: three leases with 0 B PSRAM on reuse; 19 turns; `barge=2`; pipeline counters 0; minimum 12,744 / 11,572 B.
  - Frozen B2 hash matched twice; no XiaoZhi, OTA or NVS changes.
  
  The split G3 runs match the PR8-01 precedent; barge-in was exercised on lease 1 only. Closure-report points: record an owner-chosen Gemini-only closure, since Outcome 3's trigger wasn't met; quote only the like-for-like +708 B in Gemini mode; confirm the I2S disable log line predates PR #9. Safety: keep the device out of XiaoZhi mode until Layer 2 is proven. **Supports closing C1 Gemini Live on PR #9 (`9ccda24`); XiaoZhi untested and held.**

## C1 PR #9 Stage B1 / Stage B2 / Revised Stage B3 Gemini Live Validation Review

- **ChatGPT Gemini Hardware Validation Review** — [`review_C1_PR9_Gemini-Validation-ChatGPT_2026-12-31.md`](review_C1_PR9_Gemini-Validation-ChatGPT_2026-12-31.md)  
  Independent evidence and acceptance-boundary review of the sanitized Stage B1 / Stage B2 / Revised Stage B3 report at `e0b8e44`. Accepts Stage B1 and Stage B2; accepts Gemini G1; accepts G2 with the explicit host-only 16 kHz external-PCM evidence boundary; and accepts the final read-only Frozen B2 `ota_1` hash checks. Identifies one substantive G3 acceptance question: the three-lease/PSRAM-reuse requirements were demonstrated in Run 1 (13 turns, no barge-in), while the six-turn/barge-in requirements were demonstrated in Run 2 (one lease). The frozen Revision 3 G3 row combines these criteria, so neither run independently demonstrates the full gate. Recommends explicit agreement that cross-run aggregation is permitted, or one narrowly scoped combined Gemini run before unconditional G3 PASS and final Gemini-only C1 closure. XiaoZhi G1/G4/G5 remain NOT EXECUTED / HELD; no device operations or source changes are authorized. **Hardware report accepted as an evidence record; final Gemini-only C1 closure HOLD pending G3 disposition.**

## Phase C1 Closure — Owner-Chosen Gemini-Only Qualification on PR #9 (`9ccda24`)

- **Phase C1 Closure Report (Owner-Chosen Gemini-Only Qualification)** — [`../C1-PR9-Gemini-Only-Closure-Report.md`](../C1-PR9-Gemini-Only-Closure-Report.md)  
  Final Phase C1 closure record for PR #9 (`9ccda24`, post-merge CI `#52840740417`, locked artifact `18277533603`, `dfdc17ba...c865`, active in `ota_0`). Closes ChatGPT's G3 hold and Claude's reused-lease barge-in note with ONE owner-authorized combined Gemini-only run (`stageB3-pr9-gemini-combined.log`, `e5cf3581...76cc`): `4/4` identical `75,035 B` Gemini cold boots (`+708 B` like-for-like over `362a394` in Gemini mode, evaluated per boot), `3` consecutive route leases (`lease=1, 2, 3`) with `0 B` net PSRAM leak (`session_end` `7,936,792 B` on `sid=1` & `sid=3`), `17` completed turns (`3 + 9 + 5`), **`barge=1` (`cnd=105`) on reused `lease=2`**, all pipeline counters `0`, `minimal sram = 11,940 B` (`>= 9,500 B`), settled idle `35,619–35,667 B` (`>= 30,000 B`), `0` panics/reboots/AES/SHA/resampler-open errors, and final read-only `ota_1` Frozen B2 hash verified (`10aa7140...6df`) after all three Stage B3 runs. Incorporates all Claude & ChatGPT closure refinements: explicitly classified as an **owner-chosen Gemini-only C1 closure** (not Outcome 3's G4-failure trigger); strictly like-for-like Gemini-mode G1 comparison (XiaoZhi G1 unmeasured); records the read-only `362a394` `run3` I2S grep (`0` `i2s_channel_disable` occurrences) alongside `git diff 362a394..9ccda24` confirming zero codec/I2S changes; preserves the G2 host-only 16 kHz evidence boundary; marks XiaoZhi on `9ccda24` **NOT EXECUTED / HELD** with Frozen B2 (`ota_1`) as protected recovery & XiaoZhi fallback; includes the mandatory operational warning to keep Qubito out of XiaoZhi mode without a proven Layer 2 block or §5 rollback; and enforces the scope freeze (**no automatic PR #10 or PR #11**). **Phase C1 CLOSED (Gemini Live qualified on PR #9 `9ccda24`).**

## Post-C1 Gemini Live Audio-Quality Investigation (`AQ-1` & `AQ-2`)

- **Post-C1 Audio-Quality Investigation Plan (`AQ-1` Caption Sync & `AQ-2` Audio Continuity)** — [`../Post-C1-Gemini-Audio-Quality-Plan.md`](../Post-C1-Gemini-Audio-Quality-Plan.md)  
  Evidence-first post-closure investigation plan preserving Phase C1 closure (`7030d4b`) and Frozen B2 (`ota_1`). Separates `AQ-1` (caption lead of `~3.4–8.2 s` already quantified from PR #9 `dec_pk` logs + `gemini_live_provider.cpp:885-889` immediate display scheduling) from `AQ-2` (intermittent voice breakup, where existing PR #9 logs rule out false barge-ins and prebuffer timeouts while flagging `dec_max = 379.5–781.7 ms` in `gemini_downlink`). Proposes a strict 3-phase sequence for Claude & ChatGPT alignment: (1) isolated diagnostic-only instrumentation measuring `AudioOutputTask` mid-turn underruns/gaps, `gemini_downlink` decode vs. preemption/network gaps, and exact caption-arrival vs. playback-progress lead (`ms`) with zero buffer/priority/functional changes; (2) targeted `AQ-2` continuity fix based strictly on measured data; and (3) playback-anchored `AQ-1` caption sync with barge-in discard. **Plan only; zero code or device operations authorized.**

- **Claude Audio-Quality Plan Review 1** — [`review_PostC1_AudioQuality_Plan_Claude_2026-12-31_Review-1.md`](review_PostC1_AudioQuality_Plan_Claude_2026-12-31_Review-1.md)  
  Review of the plan at `4babe26`. **Agrees**:
  - captions are shown on arrival while audio is buffered, matching the `dec_pk/48` backlogs of 3.4–7.2 s;
  - false barge-ins and prebuffer timeouts are ruled out from the logs;
  - queue starvation is the leading suspect, not yet proven.
  
  Answers the three alignment questions: the Phase 1 metrics are sufficient; use one packed `std::atomic<uint64_t>` playback-progress value polled by `gemini_downlink`, built in Phase 1; Phase 1 → 2 → 3 with no combined speculative PR.
  
  Two Phase 1 additions: time each underrun from the start of its reply, and keep new counters in the lazily allocated PSRAM route buffers (116 B headroom under the 3,900 B singleton guard). Notes that `dec_max`, `cap_drop` and `tx_max` all point to core 0 contention. **Plan agreed; C1 stays closed.**


- **ChatGPT Audio-Quality Plan Review 1** — [`review_PostC1_AudioQuality_Plan_ChatGPT_2026-12-31_Review-1.md`](review_PostC1_AudioQuality_Plan_ChatGPT_2026-12-31_Review-1.md)  
  Independent read-only review of the Post-C1 AQ-1/AQ-2 plan at `4babe26`, checked against PR #9 source `9ccda24`. Agrees with the evidence-first, diagnostic-only, three-phase approach and preservation of C1 closure. Requires clarifications before Phase 1 authorization: `dec_pk` is a queue high-water mark, not exact end-to-end caption lead; the 960 ms AudioService capacity is not necessarily simultaneous with that peak; define playback-watermark semantics and transcript-to-audio sequence mapping; classify timed output starvation rather than instantaneous empty queues; prove any 64-bit atomic is lock-free on ESP32-S3; define the source/denominator for Core 0 runtime share; and add bounded inconclusive/reproduction criteria plus instrumentation-overhead checks. **AGREE WITH REQUIRED CLARIFICATIONS; Phase 1 not yet authorized.**
