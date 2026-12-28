# C1 ChatGPT Review 3 — Final Design Clarifications

**Date:** 2026-12-27  
**Reviewed material:** Gemini Feedback 2 in `docs/architecture/reviews/feedback_C1_ChatGPT_Claude_2026-12-27_Review-2.md`  
**C1 source baseline referenced by Feedback 2:** `qubito-c1-provider-framework` at `54f1efa`  
**Review scope:** Design review of the three remaining refinements. No source changes, builds, tests, branch operations, or device operations were performed.

## Executive assessment

Gemini Feedback 2 is a strong and substantially actionable PR #5 design specification. I accept its overall direction and its continued **C1: WAIT** disposition.

Three clarifications should be incorporated before implementation. They concern correctness at generation boundaries, real-time playback latency under congestion, and the semantics of capability evidence. These are design requirements, not evidence that the implementation is complete.

## R3-01 — Track cancellation from generation start, not first audio

The proposed F5 tracker can still miss an interruption that occurs after a model generation has started but before its first audio chunk arrives. If the tracker remains idle until `OnServerAudioChunk`, an abort in that interval may not arm suppression; late audio from the cancelled generation could then be played.

**Required refinement:**

- Create and track a generation when the request/generation is initiated, before any audio is received.
- Associate audio, aborts, and terminal events with a monotonically increasing generation/turn identifier.
- On local abort, mark that specific generation cancelled even if it has produced no audio yet.
- Discard late audio and stale terminal events for cancelled or superseded generation IDs. A delayed terminal event from an older generation must never close a newer one.
- Keep terminal handling idempotent and retain bounded timeout/recovery behavior for missing terminal events.

**Required host tests:** abort after generation start but before first audio; late audio after that abort; delayed old terminal event after a new generation starts; duplicate/reordered terminal events; missing terminal event and timeout recovery; confirmation that the next valid turn plays normally.

## R3-02 — Specify a maximum playback age, not only a memory cap

Feedback 2's buffer arithmetic is correct: sixteen 60 ms AudioService slots represent 0.96 seconds, and a twelve-second decoded-PCM buffer at 24 kHz mono PCM16 represents 576,000 bytes. Those figures establish capacity, not acceptable conversational latency.

A twelve-second buffer can preserve stale speech long after it is useful. Bounded memory therefore does not, by itself, guarantee responsive full-duplex behavior.

**Required refinement:**

- Define a maximum permitted age for queued decoded audio, measured from receipt or generation time using a clearly specified clock.
- Define the overload policy when that age is exceeded. The policy must prevent obsolete speech from playing; specify whether the affected generation is discarded, cancelled, or recovered through a new session, and ensure the choice is generation-safe.
- Distinguish short burst absorption from sustained congestion. Do not treat the full twelve-second buffer as a normal playback backlog.
- State the total PSRAM budget for the raw inbox, decoded buffer, AudioService queue, WebSocket/session allocations, and other relevant buffers. Include allocation-failure and fragmentation behavior.
- Ensure the bounded receive wait remains interruptible by stop, disconnect, and shutdown paths.

**Required host tests:** sustained downlink congestion with uplink cadence maintained; maximum queue-age enforcement; overload recovery without stale playback; cancellation flushing only the affected generation; stop/disconnect during a bounded receive wait; and allocation-failure handling.

## R3-03 — Make capability evidence orthogonal, not ordinal

The proposed vocabulary — `Unknown`, `Documented`, `Implemented`, `HostTested`, `BuildVerified`, and `DeviceVerified` — is useful, but these states are not a single linear progression. Host testing and target build verification are different evidence dimensions; one does not imply the other. A generic comparison such as `status >= Implemented` would encode an invalid assumption.

**Required refinement:**

- Represent implementation state and validation evidence as separate fields/flags, or use explicit predicates for each required readiness condition.
- Define precisely which predicate permits source-level routing, host-test execution, target-build acceptance, and hardware capability claims.
- Require actual, recorded CoreS3 test evidence before setting `DeviceVerified`. Documentation, host tests, or a successful firmware build must not promote a capability to device-verified.
- Keep the overall capability decision conservative: a route must not be advertised as hardware-verified merely because one evidence dimension is satisfied.

**Required tests/review checks:** combinations such as implemented-but-not-built, host-tested-but-not-device-tested, build-verified-but-not-device-tested, and fully device-verified must produce the intended readiness decision. No ordinal threshold should substitute for those explicit rules.

## Recommendation

Accept Gemini Feedback 2 as the PR #5 design baseline **subject to R3-01 through R3-03 being incorporated**. Keep **C1: WAIT** until the resulting implementation passes the specified host tests and ESP-IDF CI, the recovery package is archived and verified, and the owner explicitly approves any device operation.

This review does not authorize flashing and does not claim that any proposed refinement has been implemented or validated on CoreS3 hardware.
