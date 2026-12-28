# C1 Review 4 — Final implementation-boundary clarifications

**Date:** 2026-12-27  
**Repository:** `Ele423/StackChan`  
**Review baseline:** C1 provider framework at `54f1efa` (PR #4)  
**Reviewed document:** Gemini Feedback 3, following ChatGPT Review 3 and Claude Review 3  
**Review type:** Design/specification review only

## Executive assessment

Gemini Feedback 3 is a substantial and generally sound convergence document. I agree with its decision to keep C1 at **WAIT** until PR #5 is implemented, host-tested, built by ESP-IDF CI, and the recovery/flash gate is satisfied.

I recommend treating Feedback 3 as the PR #5 implementation baseline, subject to the four clarifications below. These are not reasons to redesign the architecture; they close implementation and evidence ambiguities that could otherwise produce unsafe or misleading behavior.

## R4-01 — Establish generation identity before sending the request

Feedback 3 proposes client-side generation IDs, but the exact origin and association rule must be deterministic.

- Allocate a monotonically increasing client generation ID **before** sending each request that can start a model generation.
- Bind the request/session lifecycle to that ID. Do not use the first received `serverContent` event as the generation's origin: it may arrive after the user has already interrupted, and the protocol does not itself carry the proposed client ID.
- Define how incoming audio, `interrupted`, `generationComplete`, and `turnComplete` are associated with the active request when events are delayed or reordered.
- If the protocol cannot unambiguously distinguish a late event from an earlier generation after a timeout, reset/reconnect the session before accepting audio for a new generation. Do not silently treat ambiguous late audio as belonging to the next turn.
- Confirm that the touch/cancel path can cancel a generation after request submission but before its first audio frame.

**Required host tests:** cancel immediately after request submission and before first audio; deliver late audio and terminal events; deliver an old terminal event after a new request; duplicate/reorder terminal events; verify the next valid turn is neither suppressed nor contaminated.

## R4-02 — Treat receive-side frame loss as a stream-integrity failure

Feedback 3 identifies the 500 ms bounded wait in `OnData` as the final drop point. A bounded wait is reasonable, but a dropped audio frame means the generation is no longer a complete audio stream.

- Incrementing a drop counter alone is insufficient.
- If the raw inbox cannot accept a frame before the bounded wait expires, mark the affected generation as failed/incomplete and propagate an explicit error to the session/controller.
- Stop or reset the affected generation/session and flush its associated queued audio according to one documented policy. Do not continue playback as though the stream were intact.
- Keep the drop counter for diagnosis, but make the user-visible/session outcome deterministic.
- Verify that shutdown and cancellation can interrupt the bounded wait without deadlock.

**Required host tests:** force inbox saturation through the 500 ms limit; assert one explicit stream failure, no silent continuation, correct queue flush/reset, accurate counters, and continued mic-uplink behavior until the defined failure transition.

## R4-03 — Define capability-evidence invariants and provenance

The proposed orthogonal `CapabilityEvidence` structure is preferable to a single ordinal status. Add consistency rules so contradictory states cannot be represented as valid evidence.

- `device_verified` must imply that the capability is implemented and that a recorded CoreS3 test actually exercised it.
- `host_tested` and `build_verified` remain independent evidence dimensions; neither should imply the other.
- Each positive evidence claim should record its provenance: source commit, test/CI run or build identifier, target/device, and validation date.
- Routing predicates must state exactly which dimensions they require. A capability being implemented or host-tested must never be presented as device-verified.

**Required host tests:** cover valid and invalid combinations, including device-verified without implementation, host-tested without build verification, and build-verified without host tests. Reject or flag inconsistent evidence.

## R4-04 — Make memory and stack budgets auditable on target

Feedback 3's buffer arithmetic is directionally useful, but the total must be itemized and the 8 KiB downlink stack remains a hypothesis until measured on CoreS3.

- The two stated PSRAM buffers alone total 512 KiB + 576,000 bytes = 1,100,288 bytes (about 1.05 MiB), before any other provider/session allocations.
- If the stated provider budget is approximately 1.08 MiB, list every included allocation and its size, including alignment/metadata where material. Separately account for WebSocket/TLS and other session allocations, or explicitly identify them as outside the provider-owned budget.
- Preserve the 12 KiB `gemini_live` stack unless target measurements justify a change.
- Treat the 8 KiB `gemini_downlink` stack as provisional until its high-water mark is measured under worst-case parsing, sustained downlink, cancellation, and shutdown on CoreS3, with a documented safety margin.
- Host measurements can inform sizing but cannot establish target stack or internal-heap safety.

**Required evidence:** allocation-failure handling; PSRAM peak accounting; internal heap before/after TLS and at session peak; task stack high-water marks on CoreS3 under the stated stress cases.

## Recommended disposition

Accept **Gemini Feedback 3** as the PR #5 design baseline, incorporating R4-01 through R4-04 into implementation notes and acceptance criteria.

Keep the overall decision at **C1: WAIT** until:

1. PR #5 implements the agreed design and passes its host-test acceptance matrix.
2. ESP-IDF CI builds the exact reviewed commit.
3. The B2/C1 recovery package and read-only device-state checks are archived and verified.
4. The exact single-slot flash procedure and rollback path are reviewed; any device write requires explicit owner approval.

This review does not authorize flashing or any device operation.

## Scope and evidence boundary

This is a review of the written design disposition and its stated acceptance criteria. No firmware changes, repository implementation changes, builds, tests, token-issuer operations, or hardware/device operations were performed as part of this review. Nothing here establishes CoreS3 device validation.
