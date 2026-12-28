# Qubito C1 — Design Closure Record & Final PR #5 Amendments (Feedback 4)

- **Date:** 2026-12-27
- **Repository:** `Ele423/StackChan`
- **Source baseline:** `qubito-c1-provider-framework` at `54f1efa` (PR #4)
- **Responds to:**
  - `docs/architecture/reviews/review_C1_ChatGPT_2026-12-27_Review-4.md` (commit `1d31a69`)
  - `docs/architecture/reviews/review_C1_Claude_2026-12-27_Review-4.md` (commit `4f66883`)
- **Closes design review sequence:** Review 1–4 / Feedback 1–4. Implementation of **PR #5** begins immediately on `qubito-c1-provider-framework`; the next review evaluates the PR #5 code, host test results, and ESP-IDF CI build.
- **Overall C1 decision:** **WAIT** — do not flash Qubito until PR #5 passes host tests and ESP-IDF CI, the Step 2 recovery package is archived and verified, and the exact single-slot flash command is explicitly approved.

---

## 1. Final Amendments Adopted into PR #5

| Ref | Summary | Final Resolution for PR #5 |
|---|---|---|
| **R4-01** *(adjusted per Claude R4)* | Generation identity origin & ordered stream semantics | For **Native Real-Time Voice** (continuous mic uplink, automatic VAD), assign a monotonically increasing `generation_id` on the first **`serverContent.modelTurn`** of a reply (never on `inputTranscription`). For explicit text turns (`sendText` → `clientContent`), allocate `generation_id` before sending. Tag every queued frame with its `generation_id` and flush by ID on abort/cancel. Because WebSocket/TCP is a single ordered stream, do not force reconnects on ambiguity (which would wipe conversational context). Retain the tracker unit test for cancel-before-first-audio. |
| **R4-02** *(adopted per ChatGPT & Claude R4)* | Receive-side frame loss is a stream-integrity failure | If `OnData`'s 500 ms bounded wait expires (which could lose a control message such as `turnComplete`, `generationComplete`, `interrupted`, or `goAway`), share the exact same fail-session path as the 2 s stalled-speaker watchdog: record the drop counter, end the session cleanly with an explicit `"Audio stream lost"` error, flush queued audio, and return to `Idle` (never silently continuing as though the stream were intact). |
| **R4-03** *(invariants in code; provenance in docs per Claude R4)* | Capability-evidence invariants & provenance boundary | Enforce orthogonal `CapabilityEvidence` invariants directly in `firmware/main/ai_service/voice_session_types.h` (`IsConsistent()`: `device_verified` requires `implemented`; `host_tested` and `build_verified` remain independent; unit tests reject inconsistent states). Keep validation provenance (commit SHA, CI run, device, test date) in `docs/architecture/providers/gemini-live-work-package.md` and release records rather than baking stale strings into firmware. |
| **R4-04** *(adopted)* | Exact itemized memory budget & provisional stack sizing | Itemize exact provider-owned PSRAM: `524,288 B` (512 KiB raw WS inbox) + `576,000 B` (12 s × 24 kHz mono PCM16 decoded buffer) = **`1,100,288 B` (~1.05 MiB)**; plus existing `AudioService` 16 × 60 ms queue (`46,080 B`) = **`1,146,368 B` (~1.09 MiB)** total. WebSocket/TLS allocations are tracked outside the provider-owned budget via live CoreS3 internal-heap & PSRAM telemetry. `gemini_live` stays at **12 KiB**; `gemini_downlink` (**8 KiB**) is explicitly provisional until CoreS3 E4 stack high-water marks are recorded. |

---

## 2. Design Closure

Design review rounds are closed with full convergence across Gemini, ChatGPT, and Claude. Next execution steps:
1. **Implement PR #5** on `qubito-c1-provider-framework` satisfying Feedback 3 + the four Feedback 4 amendments above, with full host CTest coverage and a clean ESP-IDF 6.1.1 CoreS3 CI build.
2. **Execute Step 2 Recovery & Ops Checkpoint** (archive expiring B2 artifact `17872566227` before **2027-01-08**, update work package with Step 5A raw output and PR #4/#5 provenance, inspect live Qubito `otadata` read-only, and finalize the single-slot `ota_0` flash & `ota_1` B2 rollback runbook).
3. **Review PR #5 code & CI results** before requesting explicit owner approval for any device operation.
