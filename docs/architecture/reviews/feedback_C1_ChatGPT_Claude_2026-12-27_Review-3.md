# Qubito C1 — Final Pre-Implementation PR #5 Spec Lock (Feedback 3)

- **Date:** 2026-12-27
- **Repository:** `Ele423/StackChan`
- **Source baseline:** `qubito-c1-provider-framework` at `54f1efa` (PR #4)
- **Responds to:**
  - `docs/architecture/reviews/review_C1_ChatGPT_2026-12-27_Review-3.md` (commit `3d2bcc0`)
  - `docs/architecture/reviews/review_C1_Claude_2026-12-27_Review-3.md` (commit `95ffb63`)
- **Refines:** `docs/architecture/reviews/feedback_C1_ChatGPT_Claude_2026-12-27_Review-2.md` (commit `ff11d87`)
- **Document status:** Final locked PR #5 design specification (documentation only; no firmware changes, builds, or device operations performed)
- **Overall C1 decision:** **WAIT** — design is now converged across all three reviews and ready for PR #5 implementation. Do not flash Qubito until PR #5 passes host tests and ESP-IDF CI, the Step 2 recovery package is archived and verified, and the exact single-slot flash command is explicitly approved.

---

## 1. Convergence Summary

Both ChatGPT Review 3 and Claude Review 3 accepted Feedback 2 as the PR #5 design baseline subject to six small, well-scoped refinements (`R3-01`–`R3-03` and `C3-01`–`C3-04`, plus test note `C3-05`). We adopt **every single refinement** below and lock the PR #5 specification for implementation.

---

## 2. Disposition of Review 3 Refinements

| Ref | Requirement | Disposition | Locked PR #5 Implementation Spec |
|---|---|---|---|
| **C3-01** *(Claude)* | "Playback finished" must include provider buffers | **Adopted** | Transition `Speaking → Listening` and advance `playback_turn_id_` **only when all four conditions hold**: (1) `turnComplete` received for the active generation, (2) raw-frame inbox holds no frames for that generation, (3) decoded-PCM PSRAM buffer is empty, and (4) `AudioService::IsPlaybackIdle()` is true. |
| **C3-02 + R3-02** *(Claude & ChatGPT)* | Wait (don't drop) when decoded buffer is full; enforce stalled-consumer age limit & clean PSRAM allocation failure | **Adopted** | When the 12 s decoded-PCM PSRAM buffer is full, `gemini_downlink` stops pulling from the raw-frame inbox and waits in **10 ms slices** (checking `stop_requested_` and cancellation on every slice) so backpressure propagates cleanly to `OnData`'s 500 ms wait → TCP flow control. **Do not** age out healthy early-arrived audio mid-reply; instead enforce a **stalled-speaker consumer watchdog** (`kPlaybackStallTimeoutMs = 2000 ms`): if `AudioService::SubmitExternalPcm` fails to accept any frame for > 2 s while decoded frames are queued, fail the session cleanly with `"Audio playback stalled"` and flush the buffer. Allocate inbox and decoded buffer once per session in PSRAM and fail cleanly (`"Low PSRAM"`) if allocation fails. |
| **C3-03** *(Claude)* | Preserve internal RAM headroom; measure before shrinking stacks | **Adopted** | Keep `gemini_live` at **12 KiB** (do not shrink before E4 stack high-water measurement). Size `gemini_downlink` cleanly at **8 KiB** (justified by shallow JSON scanner recursion and no NVS/TLS calls). Log free & minimum-free **internal** heap and stack high-water marks for **both** `gemini_live` and `gemini_downlink` after TLS handshake, periodically, and at session end. |
| **R3-01 + C3-05** *(ChatGPT & Claude)* | Generation-ID cancellation tracking from generation start (including before first audio) + stale terminal event rejection | **Adopted** | Assign monotonically increasing client-side `generation_id`s at generation start (on `OnGenerationStart` / first `serverContent` after idle or resume). Track `active_generation_id`, `cancelled_generation_id`, and explicit generation state (`kIdle`, `kOpen`, `kSuppressingCancelled`). On local abort, cancel the specific `active_generation_id` even before its first audio chunk arrives; discard late audio and ignore delayed/stale terminal events whose generation ID is older than the current generation. Retain the 5 s suppression safety timeout and document `C3-05` (post-timeout leftover audio fallback) as expected behavior in the host test suite. |
| **R3-03** *(ChatGPT)* | Orthogonal capability evidence (not an ordinal enum) | **Adopted** | Replace the linear `CapabilityStatus` enum in `firmware/main/ai_service/voice_session_types.h` with an orthogonal `CapabilityEvidence` struct (`documented`, `implemented`, `host_tested`, `build_verified`, `device_verified`) and explicit readiness predicates (`IsImplemented`, `IsHostValidated`, `IsBuildVerified`, `IsDeviceVerified`), updating `ResolveVoiceMode` and `voice_mode_router_test.cpp` to test all combinations (`implemented-not-built`, `host-tested-not-device`, `build-verified-not-device`, `fully-device-verified`). |
| **C3-04** *(Claude)* | Drop `.local` and loopback from device-side HTTP issuer allowlist | **Adopted** | CoreS3 has no mDNS component and loopback points to the robot itself. Restrict `http://` in `IsValidIssuerUrl` strictly to **RFC 1918 private IPv4 addresses only** (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`). `https://` remains allowed for any valid host and is the default Setup UI placeholder. Surface an explicit `"Issuer host not found"` error when DNS lookup fails. |

---

## 3. Explicit PSRAM & Internal-RAM Session Budget (R3-02 / C3-03)

| Buffer / Resource | Memory Pool | Size / Cap | Allocation Policy |
|---|---|---|---|
| `gemini_live` task stack (uplink + TLS/HTTP) | Internal RAM | 12 KiB | Created on session start; stack HWM logged |
| `gemini_downlink` task stack (parse + split + submit) | Internal RAM | 8 KiB | Created on session start; stack HWM logged |
| Raw WebSocket frame inbox | PSRAM | ≤ 16 frames / 512 KiB max | Single bounded pool allocated at session start; fails cleanly on OOM |
| Decoded 24 kHz PCM16 playback buffer | PSRAM | 12 s = 200 × 60 ms frames = 576,000 B (~562.5 KiB) | Single bounded ring/queue allocated at session start; fails cleanly on OOM |
| `AudioService` external playback queue | Internal / PSRAM (existing PR #2) | 16 × 60 ms frames = 0.96 s (~46 KiB) | Pre-existing bounded `FixedQueue` |
| **Total provider PSRAM budget** | **PSRAM** | **~1.08 MiB worst-case** | Well within CoreS3 PSRAM; exact free internal & PSRAM logged at session start, tick, and end |

---

## 4. Complete Host Test Acceptance Matrix for PR #5

PR #5 will not be marked ready for review until **all** of the following host CTest cases pass locally and in GitHub Actions, alongside a clean ESP-IDF 6.1.1 CoreS3 firmware build:

1. **F3 Downlink Pipeline & Concurrency (`gemini_downlink_pipeline_test`):**
   - 202 ms and 500 ms PCM16 chunks split cleanly into `<= 60 ms` frames with exact sample fidelity.
   - Full decoded buffer causes `gemini_downlink` to wait (not drop) until space frees, propagating backpressure to the raw inbox without losing speech.
   - Multi-second burst (> 12 s) stays within strict PSRAM byte/frame bounds; `OnData` 500 ms wait is the sole drop point and records `inbox_waits`, `inbox_wait_ms`, and `inbox_drops`.
   - `OnData` inbox wait exits immediately when `stop_requested_` is set during shutdown/disconnect.
   - Uplink cadence remains completely unblocked while the mock `AudioService` sink returns `kWouldBlock`.
   - **C3-01:** `turnComplete` arriving while decoded PCM is still buffered and `AudioService::IsPlaybackIdle()` is momentarily true keeps state in `Speaking` and does **not** advance `playback_turn_id_` until both inbox and decoded buffer drain completely.
   - **R3-02 / C3-02:** Stalled mock `AudioService` sink (> 2 s with queued frames and zero accepted frames) triggers a clean `"Audio playback stalled"` session error instead of playing obsolete speech.
   - PSRAM allocation failure fails cleanly without crashing or leaking state.
2. **F4 Endpoint & Auth-Header Pinning (`gemini_live_protocol_test`):**
   - Accepts only exact `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained`.
   - Rejects alternate host, alternate port, wrong path, `@` userinfo, `?` query string, `#` fragment, mismatched header name/prefix, empty/short/overlong token, and oversized issuer JSON.
3. **F5 Generation-Aware Cancellation (`gemini_live_protocol_test` / `gemini_downlink_pipeline_test`):**
   - Abort after generation start but **before** first audio chunk (`R3-01`) discards subsequent late audio from that generation.
   - Abort before `generationComplete`, between `generationComplete` and `turnComplete`, and **after** both (proving the next reply plays cleanly without being swallowed).
   - Delayed terminal event from an older generation ID never closes a newer generation (`R3-01`).
   - Duplicate/reordered terminal events handled idempotently; missing terminal event recovers after 5 s timeout (`C3-05` expected fallback documented).
   - Server-initiated `interrupted` flushes local playback immediately and resets cleanly.
4. **A1 Private-LAN HTTP Guard (`ai_service_credentials_nvs_test`):**
   - Allows `https://` to any valid host.
   - Allows `http://` **only** for RFC 1918 private IPv4 (`10.x`, `172.16–31.x`, `192.168.x`).
   - Rejects `http://` to public domains, public IPs, `.local` (`C3-04`), and loopback (`127.0.0.1` / `localhost`, `C3-04`).
5. **F8 Orthogonal Capability Evidence (`voice_mode_router_test`):**
   - Covers `implemented-not-built`, `host-tested-not-device`, `build-verified-not-device`, and `fully-device-verified` without any ordinal threshold.

---

## 5. Next Execution Gate

With design converged across all three review rounds, the next actions proceed in strict order:
1. **Implement PR #5** on `qubito-c1-provider-framework` against this locked specification (zero changes to frozen B2, Pilot, XiaoZhi, or original StackChan personalities/motions).
2. **Complete Step 2 Recovery & Ops Checkpoint** (archive expiring B2 artifact `17872566227` before **2027-01-08**, record redacted Step 5A raw output and PR #4/#5 provenance in the work package, perform fresh read-only USB inspection of Qubito's live `otadata`, and finalize the single-slot `ota_0` flash & `ota_1` B2 rollback runbook).
3. **Request explicit owner approval** for any device write (optional B2 ↔ Factory rollback rehearsal and single-slot C1 flash to `ota_0`).
