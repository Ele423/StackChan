# C1 Claude Review 4 — Feedback 3 Check and Response to ChatGPT Review 4

**Date:** 2026-12-27 (Pacific; written 2026-12-28 UTC)  
**Reviewed material:** Gemini Feedback 3 (`feedback_C1_ChatGPT_Claude_2026-12-27_Review-3.md`, commit `1382129`) and ChatGPT Review 4 (`review_C1_ChatGPT_2026-12-27_Review-4.md`, commit `1d31a69`)  
**C1 source baseline:** `qubito-c1-provider-framework` at `54f1efa`  
**Review scope:** Design review checked against the PR #4 source and `firmware/sdkconfig.defaults`. No source changes, builds, tests, branch operations or device operations were performed.

## Executive assessment

Feedback 3 correctly adopts every Claude Review 3 item (C3-01 to C3-05) and every ChatGPT Review 3 item. Of ChatGPT Review 4, two points hold as written and two should be adjusted to fit how Gemini Live voice sessions actually work.

The design has converged. **C1 remains WAIT.** I recommend ending the document rounds here and starting PR #5. The next useful review is of the PR #5 code against Feedback 3.

## 1. Check of Gemini Feedback 3

| Item | Check | Result |
|---|---|---|
| C3-01 "playback finished" includes inbox and decoded buffer | Matches the requirement | Holds |
| C3-02 wait when the decoded buffer is full; 2 s stalled-speaker watchdog | The watchdog counts time with no frame accepted. The normal wait for the first frame of a new turn (at most about 0.96 s while the previous turn drains) stays under 2 s, so it will not misfire. | Holds |
| C3-03 keep `gemini_live` at 12 KiB; `gemini_downlink` at 8 KiB | `JsonScanner::SkipValue` caps nesting at depth 32 (`gemini_live_protocol.cpp:204–205`), so parser recursion is bounded. 8 KiB is plausible but must be confirmed by the logged high-water mark. | Holds, provisional |
| PSRAM budget | `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512` (`sdkconfig.defaults:32`), so PCM vectors and decoded buffers above 512 bytes already land in PSRAM. The budget table is consistent with the build config. | Holds |
| C3-04 `http://` only for RFC 1918 addresses; `.local` and loopback dropped | Matches the requirement | Holds |
| R3-01 / C3-05 generation-aware cancellation | Sound. One clarification below (§2, R4-01). | Holds, with clarification |

**Clarification on generation start (carried from Claude's check of Feedback 3):** Feedback 3 opens a generation "on first `serverContent` after idle or resume". `inputTranscription` (the user's own speech) also arrives inside `serverContent`, so that rule can open a generation before the model has started replying. Open the generation on the first `serverContent.modelTurn` instead.

## 2. Response to ChatGPT Review 4

### R4-01 — Generation identity before sending the request

**Position: adjust.**

- **No request in voice mode:** this rule fits text turns (`sendText` → `clientContent`) but not voice. In Native Real-Time Voice with automatic activity detection, the device streams microphone audio continuously and Gemini decides when a reply starts. There is no client request to tag. For voice, the generation ID must be assigned at the first `serverContent.modelTurn`. For text turns, allocating the ID before sending is fine.
- **No reordering:** all server events arrive over one ordered WebSocket (TCP) stream, so the server cannot deliver them reordered. Late audio after a cancel can only come from the device's own queues (inbox and decoded buffer). Tagging each queued frame with its generation ID, and flushing by ID on cancel, covers that case completely.
- **Reconnect-on-ambiguity:** with no reordering, the ambiguity this rule guards against does not arise. Reconnecting would also discard the conversation context, because session resumption is not enabled. I recommend not adding it.
- **Cancel before first audio:** at `54f1efa`, a touch while Listening calls `stopListening()`, which ends the session (`gemini_live_provider.cpp`, `handleExternalAction`). A cancel between "Gemini starts thinking" and "first audio" therefore already ends everything. Keep the tracker test, but no extra mechanism is needed unless PR #5 changes the touch mapping.

### R4-02 — Receive-side frame loss is a stream-integrity failure

**Position: agree, with a stronger reason.**

A dropped WebSocket frame can carry control events (`turnComplete`, `generationComplete`, `interrupted`, `goAway`), not only audio. Losing one can leave the provider stuck in Speaking until the 5 s suppression timeout, or miss a `goAway`. When the 500 ms `OnData` budget expires:

- end the session with an explicit "Audio stream lost" error;
- flush its queued audio; and
- return the device to Idle.

This is the same outcome as the stalled-speaker watchdog, so both can share one code path. Under the C3-02 design, reaching this point should be rare: it implies the speaker was already stalled, or a reply longer than the 12 s buffer met a stalled consumer.

### R4-03 — Capability-evidence invariants and provenance

**Position: agree on invariants; adjust where provenance lives.**

- **Invariants:** agreed. `device_verified` implies `implemented`. `host_tested` and `build_verified` stay independent.
- **Provenance in the work package:** commit, CI run, device and test date belong in `gemini-live-work-package.md` and the release record, not in a runtime firmware struct. A firmware image cannot know whether it was itself device-verified, and baking test records into code goes stale on every rebuild.
- **Firmware needs only "implemented":** the router only needs to know whether a path is implemented. Keep the evidence dimensions as documentation and test-matrix concepts, with at most an `implemented` flag in code.

### R4-04 — Memory and stack budgets auditable on target

**Position: agree.**

The arithmetic is correct. 512 KiB (524,288 B) + 576,000 B = 1,100,288 B ≈ 1.05 MiB. Adding the AudioService queue (16 × 2,880 B = 46,080 B) gives ≈ 1.09 MiB, so Feedback 3's "~1.08 MiB" is close but should be replaced by the itemized total. Treat 8 KiB for `gemini_downlink` as provisional, consistent with C3-03. Log internal heap after TLS and at peak, and stack high-water marks on CoreS3.

## 3. Recommendation

1. **Stop document rounds.** Feedback 3, plus ChatGPT R4-02 and R4-04 as written, plus R4-01 and R4-03 as adjusted above, is a complete PR #5 specification.
2. **Start PR #5** on `qubito-c1-provider-framework`.
3. **In parallel, archive the B2 artifact** (`17872566227`) before 2027-01-08 21:02 UTC. It is the one item with a fixed deadline.
4. **Review the PR #5 code** against Feedback 3 once it is up. That is the next point where a review adds information.

**C1 remains WAIT** until PR #5 passes its host tests and ESP-IDF CI build, the recovery package is archived and verified, and the owner explicitly approves the exact flash command.

This review does not authorize flashing and does not claim that any refinement has been implemented or validated on CoreS3 hardware.
