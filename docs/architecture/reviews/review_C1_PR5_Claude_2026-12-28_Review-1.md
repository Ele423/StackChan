# C1 PR #5 — Claude Review 1

**Date:** 2026-12-28  
**Repository:** `Ele423/StackChan`  
**Pull request:** [#5 — C1 Pre-Flash Hardening](https://github.com/Ele423/StackChan/pull/5)  
**Reviewed head:** `a016078c6534afeef975b3ae4b541733bfd4a20b`  
**Base:** `qubito-c1-provider-framework` at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b`  
**Companion review:** `review_C1_PR5_ChatGPT_2026-12-28_Review-1.md`  
**Review type:** Read-only source review against Feedback 3 and Feedback 4, plus local test and sanitizer runs  
**Disposition:** **REQUEST CHANGES (one required fix, small follow-ups) — C1 remains WAIT; do not flash.**

## 1. Executive assessment

PR #5 implements the agreed design faithfully. Every item settled in Feedback 3 and Feedback 4 is present in the code (§3), and it is well covered by host tests. The decoupled downlink pipeline is clean and has clear wait, stop and failure semantics.

One defect should be fixed before merge: a sink error can end the downlink task without failing the session (§4, C-PR5-01, matching ChatGPT PR5-03). The remaining findings are small. I rate several of ChatGPT's High findings lower than ChatGPT does, because the failure they describe is either bounded to one 60 ms frame or not reachable in the current lifecycle. They are still worth fixing, and §5 gives the reasoning for each.

Flashing remains blocked mainly by the Step 2 recovery package, not by the code:

- archive the B2 artifact (`17872566227`) before 2027-01-08 21:02 UTC;
- capture the boot-slot (`otadata`) state read-only; and
- review the single-slot runbook.

## 2. Verification evidence

| Check | Result | Source |
|---|---|---|
| CI run [#52239126527](https://github.com/Ele423/StackChan/actions/runs/52239126527): host CMake/CTest | Success | GitHub check runs for `a016078` |
| CI run #52239126527: patches + ESP-IDF CoreS3 build | Success | GitHub check runs for `a016078` |
| CI artifact `qubito-c1-cores3-firmware` | ID `18027437982`, ZIP digest `sha256:1c1136a2…871d`, expires 2027-01-11 06:31 UTC | GitHub artifacts API (matches ChatGPT's record) |
| Host CTest, local rebuild | 7/7 passed | Claude local run |
| Token-issuer unit tests, local | 12/12 passed | Claude local run (not part of PR #5 CI, agreeing with ChatGPT PR5-06) |
| `gemini_downlink_pipeline_test` under ThreadSanitizer | Passed, no reports | Claude local run |
| `gemini_downlink_pipeline_test` under AddressSanitizer + UBSan | Passed, no reports | Claude local run |
| `gemini_live_protocol_test` under AddressSanitizer + UBSan | Passed, no reports | Claude local run |

I did not independently compute the firmware binary SHA-256 that ChatGPT records (`c7812a09…`). Record it in the work package from the artifact itself. No hardware was accessed.

As ChatGPT notes, the multi-region esptool command printed in the CI log is **not** the approved single-slot procedure and must not be used.

## 3. Spec conformance (Feedback 3 + Feedback 4)

| Requirement | Implementation | Status |
|---|---|---|
| Touch-abort latch only while a reply is arriving (Claude §3.1) | `OnLocalAbort` arms suppression only in `kOpen`; in `kIdle` it cancels local playback only | Met; tested |
| Generation opens at first model output, not input transcription (R4-01 as adjusted) | `OnServerModelTurn` called from `serverContent.modelTurn`; transcripts never open a generation | Met, but only when audio is present (see PR5-05) |
| Leftover frames cleared by generation ID | `DecodedPcmFrame.generation_id` + `FlushGeneration` + cancelled-generation floor | Met; tested |
| "Playback finished" includes provider buffers (C3-01) | `IsReplyPlaybackFinished`: turnComplete && inbox empty && decoded empty && `IsPlaybackIdle()` | Met; tested |
| Wait, not drop, when decoded buffer is full (C3-02) | `PushDecodedFramesWait` waits in slices, draining the sink in single-consumer mode | Met; tested |
| 500 ms `OnData` wait is the only drop point; loss = stream failure (R4-02) | `PushRawFrame` sets `"Audio stream lost"`, flushes, signals `kEventStreamFailure` | Met; tested |
| Inbox: timeout, stop check, PSRAM | 10 ms slices, checks stop on each, `heap_caps_malloc(MALLOC_CAP_SPIRAM)` per frame | Met |
| Stall watchdog on stalled speaker, not full buffer (C3-02) | Fires only after 2 s with no accepted frame while frames are queued | Met; tested |
| Session stack 12 KiB; downlink 8 KiB provisional (C3-03, R4-04) | `kSessionTaskStackBytes = 12288`, `kDownlinkTaskStackBytes = 8192`, both high-water marks logged | Met |
| `.local` / loopback rejected; `http://` only for RFC 1918 (C3-04) | `IsPrivateRfc1918Ipv4Host`; `.local` rejected for https too | Met; tested |
| Exact endpoint and auth-header pinning (R2-02) | Exact string match; pinned header name and prefix override issuer values | Met; tested |
| Memory budget ~1.05 MiB itemized (R4-04) | Header documents 1,100,288 B provider-owned, 1,146,368 B with AudioService | Documented; not reserved (see PR5-01) |
| Orthogonal capability evidence (R3-03, R4-03) | `CapabilityEvidence` + `IsConsistent()`; Gemini reports `device_verified = false` | Met; tested |
| SNTP gate with one retry (F6); half-duplex toggle (F7) | Present | Met |

## 4. Claude findings

### C-PR5-01 — Sink error silently ends the downlink task

**Severity: Medium-High. Fix before merge.** Same defect as ChatGPT PR5-03.

`runDownlinkTask` breaks out of its loop whenever `DrainDecodedToSink()` returns false. That includes a sink `kError` (an AudioService `kStaleSession` or `kUnsupportedFormat`) or `kClosed`, without a stream failure being recorded. The session loop does not watch `kEventDownlinkExited`. The result is that the microphone keeps streaming and the device shows Listening, but nothing plays. A few seconds into the next reply the inbox fills, and the session ends with a misleading `"Audio stream lost"`.

**Fix:**

- On `kError`, drop that one frame, count it, and continue.
- On `kClosed` while not stopping, record a stream failure.
- In the session loop, treat `kEventDownlinkExited` before stop as a session failure with its own message, for example `"Audio playback task stopped"`.
- Add host tests for `kError` (session continues) and unexpected `kClosed` (one explicit failure).

### C-PR5-02 — One in-flight frame can play after a local abort

**Severity: Low-Medium.** Same mechanism as ChatGPT PR5-02.

`DrainDecodedToSink` pops a frame before calling the sink. A concurrent `abortConversation()` flushes the queue and bumps `playback_turn_id_`. The sink then submits the popped frame under the new turn ID. AudioService first returns `kWouldBlock` (turn change with a non-empty queue), then accepts the frame once `CancelExternalPlayback` clears the queue. The effect is bounded to **one ≤60 ms frame**.

**Fix:** inside `sink_submit`, drop the frame if `frame.generation_id <= cancelled_generation_floor_`. Read the floor under the same lock that `FlushGeneration` writes it, and set the floor before `playback_turn_id_` is bumped in the abort path. That gives cancellation a clear boundary without heavier synchronisation. Add the paused-sink test ChatGPT describes.

### C-PR5-03 — 64 KiB maximum WebSocket frame ends the session

**Severity: Low.** Not raised by ChatGPT.

`kMaxWsFrameBytes = 64 KiB` treats any larger server message as stream loss. That is about 1 s of 24 kHz audio after base64. The only measured chunks averaged about 202 ms (Step 5A), so the margin is probably fine, but it has not been measured.

**Fix:** log the largest raw frame seen (`inbox_peak_bytes` tracks the total, not a single frame) in session telemetry. Revisit the limit after E4. The WebSocket library itself accepts up to 256 KiB.

### C-PR5-04 — Issuer configuration note

**Severity: Note.**

With C3-04 in place, a plain-`http://` issuer on a home machine must be entered as a private IP address, not a host name. Alternatively, use `https://`. Record this in the work package setup steps so the first E4 run does not fail at the Setup screen.

## 5. Position on ChatGPT PR #5 Review 1

| ChatGPT | Claude position |
|---|---|
| **PR5-01 Decoded PCM not guaranteed in PSRAM (High)** | **Agree in substance, rate Medium.** `sdkconfig.defaults` enables PSRAM with `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`, so under ESP-IDF's default malloc integration each 60 ms frame (2,880 B) and each decoded chunk is placed in PSRAM. The placement holds, but implicitly through config rather than explicitly in code. `std::deque` node blocks (≤512 B) and transient strings stay internal, so they belong in the budget. Agree that the 64 KiB probe is not a reservation and the PR text overstates it. Either make the decoded pool explicit (simplest: a PSRAM `std::allocator` adaptor for the frame vectors) or document the config dependency and verify it in E4 telemetry. |
| **PR5-02 Cancellation / sink race (High)** | **Agree, rate Low-Medium** (C-PR5-02). The exposure is one ≤60 ms frame, and the fix is a generation-floor check at submit time. |
| **PR5-03 Sink error ends downlink without failing session (High)** | **Agree** (C-PR5-01). This is the one finding I would block merge on. |
| **PR5-04 Shutdown timeouts ignored (High)** | **Agree with the principle, rate Medium.** Today the provider is a function-local static (D1), so the event-group deletion in the destructor is unreachable. The downlink task holds its own `shared_ptr` to the pipeline, so releasing it is safe. A route released early makes late submits return `kClosed`. The real residual risk is narrower: if a downlink task outlives the 3 s join, a quick restart can start a second downlink task while the first is still running on shared members such as `stop_requested_`. A 10 s token-issuer HTTP call during stop is already handled fail-closed, because `startListening()` refuses while `kEventTaskExited` is clear. **Fix:** if the join times out, keep `session_running_` set and refuse new sessions until both tasks have exited. |
| **PR5-05 Generation opens only when the model turn has audio (Medium)** | **Agree, rate Low.** The condition `has_model_turn && !audio_chunks.empty()` is narrower than agreed. In voice mode, though, a touch only aborts while Speaking, which begins with the first submitted audio frame, so the window is not reachable from touch today. Easy to fix: open the generation on any `modelTurn`. |
| **PR5-06 Stale provenance / PR description** | **Agree.** Also correct the PR text's "upfront PSRAM reservation" claim (PR5-01). |
| **CI flash command warning** | **Agree.** Never use the generated multi-region command. |

## 6. Recommendation

1. **In PR #5 (recommended):** fix C-PR5-01. I also recommend including C-PR5-02, PR5-05 and the PR5-04 restart guard there, since each is a few lines plus a test. Keeping them in PR #5 means the first flash uses one reviewed build. The owner may choose a follow-up PR for anything other than C-PR5-01 instead.
2. **Docs:** update the work package and PR description (PR5-06, PR5-01 wording, C-PR5-04 setup note).
3. **Re-review** the updated head and its CI run.
4. **Step 2 recovery package** in parallel. The B2 archive deadline is 2027-01-08.
5. **First flash** only after owner approval of the exact single-slot command: XiaoZhi regression first, then Gemini half-duplex with full telemetry.

**C1 remains WAIT.** This review does not authorize merging, flashing or any device operation.

## 7. Scope and evidence boundary

Read-only review of the PR #5 head `a016078` source, tests and CI metadata. Local host tests, token-issuer tests and sanitizer runs were executed in an isolated container. No firmware was built for the target, no workflow was triggered, no PR review or comment was posted, and no hardware was accessed. The only repository change associated with this report is this document and its index entry.
