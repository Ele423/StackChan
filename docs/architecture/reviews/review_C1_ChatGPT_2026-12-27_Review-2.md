# Qubito C1 — Independent Review 2 of Gemini's Review Disposition

- **Date:** 2026-12-27
- **Review number:** 2 (supplemental independent review)
- **Repository:** `Ele423/StackChan`
- **Disposition reviewed:** `docs/architecture/reviews/feedback_C1_ChatGPT_Claude_2026-12-27.md` at commit `1ef902b`
- **C1 source baseline examined:** `qubito-c1-provider-framework` at `54f1efa`
- **Related reviews:** ChatGPT Review 1; Claude Review 1; Gemini's combined review disposition
- **Review type:** Static source/document review. This document does not claim new hardware validation, a new build, or a new live Gemini test.
- **Decision:** **WAIT — do not flash C1 until the hard gates below are closed and independently verified.**

---

## 1. Executive assessment

Gemini's disposition is a useful and generally well-structured synthesis of the ChatGPT and Claude reviews. Its decision to keep C1 in **WAIT** is correct. It identifies the major pre-flash concerns and attempts to bound remediation rather than expanding C1 into a redesign.

I agree with the overall direction, but I do **not** recommend treating the current three-step plan as implementation-ready without several refinements.

The most important issue is the proposed F3 architecture. Moving WebSocket receive processing away from the constrained `ssl_receive` callback is the right direction, but draining, parsing, splitting and submitting downlink audio in the same task that must keep microphone uplink moving can create a new full-duplex starvation problem. The solution needs an explicit concurrency and buffering design, not just a queue.

I also recommend correcting the confidence language around repository secrets, making the public-repository confidentiality issue an owner-level decision rather than a documentation hygiene item, and strengthening the OTA/artifact acceptance criteria.

This is a supplemental review of Gemini's disposition. It does not replace the original ChatGPT or Claude reports and does not authorize firmware implementation or device operations.

## 2. Findings accepted from Gemini

The following parts of Gemini's disposition are directionally correct and should remain in the plan:

1. **F1 — OTA slot protection:** Preserve frozen B2 in `ota_1` and target only the intended inactive slot for C1, subject to a fresh read-only inspection of the actual device state. Never infer the current boot/OTA state solely from an earlier completion record.
2. **F2 — Artifact preservation:** Archive the expiring B2 artifact and retain the final approved C1 artifact with checksums and source/CI provenance.
3. **F3 — Receive callback decoupling:** Do not perform expensive JSON parsing, base64 decoding, PCM splitting or blocking audio submission in the constrained WebSocket receive callback.
4. **F4 — Endpoint and authorization pinning:** Do not trust the issuer response to choose arbitrary WebSocket endpoints or authorization-header framing.
5. **F5 — Cancellation correctness:** Local playback cancellation must prevent audio from an earlier generation from leaking into a later turn.
6. **F6 — SNTP handling:** A failed clock synchronization check must produce a deliberate, diagnosable outcome before TLS setup.
7. **F7 — Acoustic validation:** Separate initial playback verification from full-duplex AEC and barge-in validation. A controlled half-duplex mode is useful as a diagnostic, not as a substitute for the intended full-duplex design.
8. **F8 — Evidence labels:** Keep implementation/configuration readiness distinct from actual CoreS3 hardware verification.

## 3. Required refinements before PR #5 is implementation-ready

### R2-01 — F3 must preserve microphone uplink under downlink backpressure

**Priority: Critical / pre-flash hard gate**

Gemini proposes copying WebSocket frames into a bounded raw-frame inbox, then having the 12 KiB `gemini_live` session task parse them, split decoded PCM and submit the pieces with bounded wait-for-space backpressure.

The first half is sound: the receive callback should copy the frame into bounded storage and return promptly. The second half is incomplete.

The session task also services the microphone uplink and WebSocket send path. If it waits for AudioService queue capacity, or spends too long parsing/decoding a burst of downlink audio, it can delay microphone capture processing and uplink transmission. That can degrade the very full-duplex behavior C1 is intended to deliver.

**Required design correction:**

- Keep the WebSocket receive callback short and nonblocking. It should validate basic frame size, copy into a bounded inbox, record overflow, and return.
- Keep microphone capture/uplink progress independent of playback queue congestion.
- Prefer a dedicated bounded downlink consumer/worker for JSON parsing, base64 decoding, PCM splitting and AudioService submission, or demonstrate an equivalent nonblocking state machine with a measured scheduling budget.
- Do not wait indefinitely for playback capacity in the task responsible for uplink.
- Define queue ownership, shutdown behavior, maximum frame size, overflow policy, and what happens when the consumer falls behind.
- Measure stack high-water marks for the receive callback, session task and any new worker on the actual CoreS3 build/device.

**Buffer arithmetic must be explicit:**

At 24 kHz, mono PCM16:
- 60 ms is 1,440 samples / 2,880 bytes.
- 120 ms is 2,880 samples / 5,760 bytes.
- Sixteen 60 ms playback slots represent 960 ms of audio, not 1.92 seconds.
- Sixteen 120 ms slots would represent 1.92 seconds.

The current AudioService limit of 120 ms per submitted frame means a 60 ms splitter is a reasonable conservative choice, but it does not by itself solve burst handling. The raw WebSocket inbox, decoded-audio queue and AudioService queue need a combined bounded memory/time budget. Document the maximum buffered audio duration and the explicit overload behavior.

**Required tests:**

1. 200 ms and larger PCM chunks are split into valid frames without loss or format rejection.
2. A multi-second downlink burst saturates the bounded queues without unbounded memory growth.
3. Microphone uplink continues at its expected cadence while the playback queue is full or congested.
4. Receive callback execution remains bounded and does not perform PCM decoding or wait for audio capacity.
5. Queue shutdown/session cancellation cannot leave a worker blocked or access released session state.

A host test that only proves PCM splitting is insufficient. The concurrency/backpressure test is a release gate.

### R2-02 — F4 should pin the complete endpoint and authorization contract

**Priority: High / pre-flash hard gate**

The protocol parser currently accepts a `wss://` URL prefix and takes the authorization header name/prefix from the issuer response. That is weaker than an endpoint allowlist.

The firmware should enforce the expected Gemini endpoint contract itself:

- Exact approved scheme, host, port and path.
- No user-info component, unexpected query string, fragment or alternate host.
- Fixed authorization header name and token prefix in firmware.
- Strict validation of issuer response fields and bounded lengths before use.
- No logging of token material or complete credential-bearing URLs.

Tests should reject an unapproved host, an approved host with an unapproved path, malformed URL forms, unexpected header names/prefixes, empty tokens and oversized response fields.

The issuer is trusted to mint a constrained token, but its response should not be allowed to redirect the device's long-lived credential or ephemeral token to an arbitrary WSS endpoint.

### R2-03 — F5 needs a generation-aware cancellation state machine

**Priority: High / before Gemini functional validation**

The proposed `suppress_audio_until_turn_end_` latch is a useful starting point, but the terminal condition and recovery semantics need to be defined precisely.

A simple Boolean can become stuck if the expected completion event is lost, or clear too early if events arrive in an unexpected order. The implementation should use explicit generation/turn identity and a documented state transition model.

Required behavior:

- On local abort, invalidate the current playback generation immediately.
- Discard all subsequent audio associated with that cancelled generation.
- Handle server `interrupted`, `turnComplete` and `generationComplete` events idempotently and in the order actually observed.
- Define a bounded timeout/recovery path if a terminal event never arrives.
- Ensure a subsequent legitimate user turn can play normally.
- Where supported by the Gemini Live protocol, use the appropriate remote cancellation mechanism; do not assume local queue cancellation stops server generation.

Required tests should cover late audio after abort, duplicate terminal events, reordered terminal events, missing terminal events, interruption during playback, and successful playback of the next turn.

### R2-04 — A1's HTTP issuer exception must be treated as a credential-risk decision

**Priority: High / explicit owner acceptance required**

Gemini's disposition permits plain HTTP for initial home-LAN testing with a warning and a requirement for HTTPS off-LAN.

That is a conscious tradeoff, not a technical mitigation. The device bearer token is sent to the issuer over that connection. A warning does not protect it against interception by another party with access to the network.

Preferred disposition: use HTTPS for the issuer even during home-network testing.

If HTTP is retained temporarily, document all of the following as explicit constraints:
- It is temporary and restricted to a trusted, isolated test network.
- The device token is individually revocable and can be rotated immediately.
- The device must not use this configuration on guest, public or otherwise untrusted networks.
- The Setup UI clearly identifies the insecure transport.
- A tracked removal criterion and owner are recorded.

Do not describe HTTP as safe merely because the device and issuer are on the same LAN.

### R2-05 — F1/F2 need a reproducible recovery evidence package

**Priority: High / pre-flash hard gate**

The historical B2 record is useful, but the actual device's current OTA state must be inspected immediately before any write.

Before approving a C1 flash, retain a recovery package containing:

1. Read-only capture of the live partition table and current OTA metadata.
2. Verified full-flash backup stored off the development machine.
3. Archived B2 artifact and checksum.
4. Final C1 artifact and checksum, tied to the exact source commit and successful CI run.
5. Exact single-slot write command and target partition/offset.
6. Read-back verification procedure and expected hash.
7. Exact boot selection and manual rollback procedure to B2.
8. Evidence that the rollback procedure is usable without relying on the C1 firmware.

The runbook must explicitly prohibit generic full-flash commands for this operation. No flash should occur until the actual live state and all recovery materials have been checked.

### R2-06 — F8 must distinguish capability declaration from hardware evidence

**Priority: Medium / before E4 claims**

A capability marked `Verified` in code can be read as verified product behavior, even if the value currently means only that the implementation path is present or the protocol is configured.

Use a status vocabulary that makes the evidence boundary explicit, for example:

- `Implemented`: code path exists.
- `Host-tested`: automated host tests pass.
- `Build-verified`: target firmware builds.
- `Device-verified`: behavior was exercised on CoreS3 with recorded evidence.

Do not mark audio input, output, format, transport authentication or streaming as device-verified until the corresponding E4 tests have actually passed on Qubito. Record test ID, firmware commit, device, test conditions and result.

## 4. Repository confidentiality: D3 needs a separate disposition

**Priority: Owner decision; independent of C1 firmware scope**

Gemini's D3 statement says that zero credentials or real API keys exist in the repository and proposes neutral placeholders in future documents, with no history rewrite needed.

That conclusion is too strong for the audit evidence available. The defensible statement is:

> No actual credentials were identified in the files and history material inspected so far. A complete historical secret scan has not been completed.

There are two different risks:

1. **Credential exposure:** API keys, passwords, private keys, device tokens or other authentication material.
2. **Project confidentiality:** proprietary architecture, source code, operational details, local environment information, test results and implementation decisions being publicly readable.

Even if no credential is found, the second risk remains. The repository is public, and the project owner has stated that Qubito is not intended to be open source. The earlier read-only exposure audit also identified personal-environment details in project documentation. Future review documents should not repeat those details.

I recommend:
- Treat repository visibility as an explicit owner-level security decision, not merely a future documentation cleanup.
- Avoid adding further sensitive environment details while the repository remains public.
- Complete a full-history secret scan before declaring the repository free of credentials.
- If the decision is to make the project private, plan the fork-network detachment and metadata implications separately; do not silently rewrite history or change visibility as part of PR #5.

This review does not make any repository visibility, fork-network or history changes.

## 5. Revised bounded execution sequence

The three-step plan remains appropriate, with the following acceptance criteria.

### Step 1 — PR #5: C1 firmware hardening

Keep the PR limited to:
- F3 receive-callback decoupling and an uplink-safe downlink consumer.
- PCM splitting, bounded buffering and explicit overload telemetry.
- F4 endpoint and authorization contract pinning.
- F5 generation-aware cancellation and recovery.
- F6 explicit SNTP failure handling.
- F7 diagnostic half-duplex mode, without weakening full-duplex as the target.
- F8 evidence/status label corrections.
- Focused host tests for all the above.

**PR #5 acceptance:** host tests pass; clean ESP-IDF 6.1.1 CoreS3 build passes; queue and task budgets are documented; no source changes are made to the frozen B2 baseline or Pilot firmware.

### Step 2 — Operations and recovery checkpoint

- Archive and checksum B2 and final C1 artifacts.
- Verify the off-machine full-flash backup.
- Perform read-only inspection of Qubito's live OTA metadata.
- Review the exact single-slot flash and rollback runbook.
- Update architecture status and work-package documents with commit/CI/artifact provenance and honest E4-pending status.
- Handle repository confidentiality as a separate owner decision.

**Step 2 acceptance:** a reviewer can identify the exact firmware images, source commits, checksums, device slot state and recovery commands without relying on memory or an expiring CI artifact.

### Step 3 — Controlled CoreS3 validation

Only after Steps 1 and 2 pass and the flash command is explicitly approved:

1. Verify original XiaoZhi behavior and StackChan UI/servo/Wi-Fi regression first.
2. Validate Gemini token minting, TLS, setup and continuous playback in half-duplex mode.
3. Validate full-duplex AEC, barge-in and uplink continuity under downlink load.
4. Validate cancellation, disconnect/reconnect and recovery.
5. Switch back to XiaoZhi and confirm its original behavior remains intact.
6. Record E4 evidence before declaring C1 complete or beginning C2/Phase D.

## 6. Final disposition

**C1 remains WAIT.**

Gemini's disposition is a strong synthesis and should remain the planning baseline, but it needs the refinements in R2-01 through R2-06 before PR #5 is considered implementation-ready.

The release-critical issue is not merely whether Gemini audio can be split into 60 ms frames. It is whether the entire receive/decode/playback path can absorb bursts while preserving microphone uplink, bounded memory, bounded task execution and deterministic cancellation.

No firmware changes, builds, tests, device operations, flashing, branch changes or other implementation actions were performed as part of this review.
