# C1 Claude Review 3 — Remaining PR #5 Specification Gaps

**Date:** 2026-12-27 (Pacific; written 2026-12-28 UTC)  
**Reviewed material:** Gemini Feedback 2 (`feedback_C1_ChatGPT_Claude_2026-12-27_Review-2.md`, commit `ff11d87`), read alongside ChatGPT Review 3 (`review_C1_ChatGPT_2026-12-27_Review-3.md`, commit `3d2bcc0`)  
**C1 source baseline:** `qubito-c1-provider-framework` at `54f1efa`  
**Review scope:** Design review of the PR #5 specification, checked against the PR #4 source and the pinned dependencies. No source changes, builds, tests, branch operations or device operations were performed.

## Executive assessment

Feedback 2 adopts every Claude Review 2 refinement, and its F5 state machine closes the silent-next-reply trap correctly. I accept it as the PR #5 baseline and keep **C1: WAIT**.

Four gaps remain in the specification, plus one minor note. Each is small and can be closed in the PR #5 design without changing scope.

## C3-01 — "Playback finished" must include the provider buffers

**Priority: High (functional)**

At `54f1efa`, the session loop moves Speaking → Listening and increments `playback_turn_id_` when `turn_complete_pending_` is set **and** `AudioService::IsPlaybackIdle()` is true (`gemini_live_provider.cpp`, main loop). `IsPlaybackIdle()` only sees AudioService's own queues.

Under Feedback 2's design, most of a reply sits in the new 12 s decoded-PCM buffer and the raw-frame inbox, not in AudioService's 0.96 s queue. Gemini usually sends `turnComplete` well before playback ends. If AudioService drains briefly between the downlink task's submissions, the provider will:

- flip the face from Speaking to Listening mid-reply, then back again on the next frame; and
- bump the playback turn ID mid-reply, which makes `SubmitExternalPcm` return `kWouldBlock` until the queue empties, and resets the sequence check.

**Required refinement:** define "reply playback finished" as all of the following: `turnComplete` received for the current generation, the raw-frame inbox holds no frames for that generation, the decoded-PCM buffer is empty, and `AudioService::IsPlaybackIdle()`. Only then change state or turn ID.

**Host test:** `turnComplete` arrives while decoded PCM is still buffered and the AudioService sink is momentarily empty. State must stay Speaking and the turn ID must not change until the buffer drains.

## C3-02 — Wait, don't drop, when the decoded buffer is full

**Priority: High (functional)**

Feedback 2 §3.1 bounds the 12 s decoded-PCM buffer and "reports exact drop counters if exceeded". It also gives `OnData` a 500 ms bounded wait so TCP flow control can slow the sender. Those two choices conflict. If the downlink task drops when its buffer is full, the inbox never fills, the 500 ms wait never engages, and audio is lost inside the reply instead of being slowed at the source.

**Required refinement:** when the decoded buffer is full, the downlink task stops pulling from the inbox and waits in short slices, checking `stop_requested_` and the current generation, until space frees. The inbox then fills, `OnData` waits, and TCP flow control slows Google's sender. The 500 ms `OnData` budget stays the **only** place where audio can be dropped.

**Relation to ChatGPT R3-02 (maximum playback age):** I agree that queued audio needs an age rule, but for a different reason. Gemini sends a reply ahead of real time, while AudioService consumes it at a fixed real-time rate. A full buffer therefore means "a long reply arrived early", not "the audio is stale". Stale audio arises from cancellation or a stalled speaker, not from depth:

- Interruption or abort flushes the affected generation (already covered by F5).
- A **stalled consumer** (AudioService accepting nothing for longer than a threshold, for example 2 s, while frames are queued) should end the session with a clear error.

So: wait when full, flush on cancel, and fail loudly on a stalled speaker. Do not age out the middle of a reply that is playing normally.

## C3-03 — Measure memory before shrinking or adding task stacks

**Priority: Medium (resource safety)**

Feedback 2 cuts the `gemini_live` session task from 12 KiB to 10 KiB and adds a 10 KiB `gemini_downlink` task. FreeRTOS task stacks come from internal RAM by default, so this adds about 8 KiB of internal RAM per session. mbedTLS, the AFE and XiaoZhi's own tasks already draw on the same pool. None of these figures has been measured on CoreS3.

**Required refinement:**

- Keep `gemini_live` at 12 KiB in PR #5. Reduce it only after the first E4 run records its stack high-water mark.
- Size `gemini_downlink` from a host-measured worst case: JSON scanner recursion depth plus logging. Record the result.
- In the first E4 run, log free and minimum-free **internal** heap after the TLS handshake and at peak downlink. That is the figure most likely to fail, not PSRAM.
- Allocate the inbox and decoded buffer in PSRAM once per session, and fail cleanly if allocation fails. ChatGPT R3-02 raises the same allocation point.

## C3-04 — `.local` issuer hosts may not resolve on the device

**Priority: Medium (configuration)**

Feedback 2 §3.4 allows `http://` issuers on RFC 1918 addresses, loopback and `.local` names. At `54f1efa`, the firmware's dependencies (`idf_component.yml`, `dependencies.lock`) and `sdkconfig.defaults` include no mDNS component. Without one, standard DNS lookup generally cannot resolve `.local` names, so an issuer configured as `http://<host>.local:8080` may fail with a generic "Token issuer unreachable".

**Required refinement:** either add mDNS resolution deliberately (as a scoped, reviewed dependency) or drop `.local` from the allowed list and use a private IP address. In both cases, surface a specific "issuer host not found" error. Loopback addresses cannot reach an issuer from the robot, so they can be dropped from the device-side allowlist as well.

## C3-05 — Minor: suppression timeout recovery plays leftover audio

**Priority: Low (note)**

In the F5 tracker, after 5 s in `kSuppressingCancelled` with no terminal event, the next chunk moves the tracker back to `kStreaming` and is played. If that chunk still belongs to the cancelled reply, a fragment of it plays. Gemini normally finishes sending well within 5 s, so this is an acceptable fallback. Record it in the F5 tests as expected behaviour rather than treat it as a defect.

## Relation to ChatGPT Review 3

| ChatGPT R3 | Claude position |
|---|---|
| **R3-01** (track from generation start, use generation IDs) | Agree in principle, with two notes. First, the Live protocol carries no generation ID, so IDs must be assigned client-side at observed boundaries (first `serverContent` after a terminal event or after uplink resumes). Second, at `54f1efa` a touch only calls `abortConversation()` while the device is in Speaking, which starts with the first audio chunk. "Abort before first audio" is therefore reachable only if PR #5 changes the touch mapping. It is still worth covering in the tracker tests. |
| **R3-02** (maximum playback age) | Agree that an age rule is needed. Its trigger should be a stalled consumer or cancellation, not buffer depth (C3-02). |
| **R3-03** (orthogonal capability evidence) | Agree. Separate evidence fields with explicit predicates are clearer than an ordered enum, and the router test should cover the combinations ChatGPT lists. |

## Recommendation

Accept Gemini Feedback 2 as the PR #5 baseline, with ChatGPT R3-01 to R3-03 and C3-01 to C3-04 folded in. C3-05 is a test note.

Keep **C1: WAIT** until PR #5 passes its host tests and the ESP-IDF CI build, the recovery package is archived and verified, and the owner explicitly approves the flash command.

This review does not authorize flashing and does not claim that any refinement has been implemented or validated on CoreS3 hardware.
