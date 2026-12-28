# Qubito C1 Review Disposition and Bounded Remediation Plan

- **Date:** 2026-12-27
- **Repository:** `Ele423/StackChan`
- **Reviewed branch / baseline:** `qubito-c1-provider-framework` at `54f1efa` (through PR #4; post-merge CI run `#52064990662`, `stack-chan.bin` SHA-256 `6e8b514ccdeccc4965dca96e80d76ccc4e7534782aafc6b9fa81e89af0c62fc4`)
- **Input reviews:**
  - `docs/architecture/reviews/review_C1_ChatGPT_2026-12-27.md`
  - `docs/architecture/reviews/review_C1_Claude_2026-12-27.md`
- **Document status:** Engineering disposition and bounded execution plan (documentation only; no firmware changes or device flashing performed)
- **Flashing decision:** **WAIT** — execute the bounded 2-step remediation below before flashing Qubito.

---

## 1. Guiding Principle

The goal of C1 is not merely to get Gemini talking on a StackChan. The goal is to build a **reliable, provider-independent Qubito AI platform** while **preserving the original StackChan robot experience** (face/avatar, personalities, servo motions, Wi-Fi/UI, first-class XiaoZhi) and **preserving deterministic recovery from experimentation** (frozen B2 baseline, untouched Pilot, verified backup and rollback).

This disposition classifies every finding from both independent reviews into four strict buckets so that critical risks are closed cleanly without turning review feedback into uncontrolled scope expansion.

---

## 2. First-Hand Verification Summary

Every finding in both reviews was cross-checked directly against the current `qubito-c1-provider-framework` source (`54f1efa`), `docs/architecture/B2-completion-and-C0-handoff.md`, and live desktop Step 5A verification against `models/gemini-live-1` (`v1beta`).

### Three Highest-Impact Verified Findings
1. **OTA slot ownership (`B2-completion-and-C0-handoff.md` §3–§4):**
   - `ota_0` (`0x20000`, seq=1, VALID) holds **Factory**.
   - `ota_1` (`0x510000`, seq=2, VALID, currently active) holds **frozen B2**.
   - Flashing C1 to **`ota_0` (`0x20000`)** preserves B2 intact inside `ota_1` as an on-device fallback (Factory remains preserved in the verified full-flash backup `02808c60...`).
   - B2 CI artifact `17872566227` (`qubito-b2-esp32s3-firmware`) expires on **2027-01-08 21:02 UTC** and must be archived outside GitHub Actions first.
2. **Gemini playback chunk cap & burst overflow (`audio_service.cc:1229`, `gemini_live_provider.cpp:644`):**
   - `AudioService::SubmitExternalPcm` rejects any chunk longer than **120 ms** (`2,880` samples at 24 kHz) with `kUnsupportedFormat`.
   - Live Step 5A smoke test output (`smoke_test_gemini_live.py` against `models/gemini-live-1` `v1beta`) observed `audio_chunks=12`, `audio_bytes=116,162`, `observed_mime_types=['audio/pcm;rate=24000']` — an average of **~202 ms per chunk**. Without chunk splitting, Gemini replies would be rejected as `badfmt` on CoreS3; without bounded wait-for-space buffering, faster-than-real-time replies (> 1.9 s) would drop on `kWouldBlock`.
3. **`esp-ml307` receive-callback stack constraint (`esp_ssl.cc`):**
   - `WebSocket::OnData` runs inside `ssl_receive` (4,096-byte stack, priority 1). Running JSON/base64 decoding, `ESP_LOGx`, and `CancelExternalPlayback` inside that callback risks a stack-overflow crash on CoreS3.
   - Decoupling `OnData` into a bounded raw-frame inbox queue consumed by the 12 KiB `gemini_live` session task resolves **both** the 4 KB stack risk and playback chunk splitting / backpressure in a single small change.

### Live Cloud Verification Already Completed (Step 5A)
Before this review disposition, the minimal token issuer (`services/token-issuer/server.py`) and `smoke_test_gemini_live.py` were verified live against Google's `v1beta` endpoints:
- `POST /v1beta/auth_tokens` minted a constrained 1-use ephemeral token for `models/gemini-live-1`.
- Direct WSS to `BidiGenerateContentConstrained` with `Authorization: Token <redacted>` received `setupComplete`.
- Raw returned audio metadata was confirmed as `audio/pcm;rate=24000` (closing **G-09** at E1/E2; E4 on-device verification remains pending).

---

## 3. Finding-by-Finding Disposition

### Bucket 1 — Must Resolve Before Flashing (Hard Gates)

| ID | Finding | Review Source | Verified State | Required Resolution |
|---|---|---|---|---|
| **F1** | Flash-slot strategy, exact single-slot command, and recovery runbook | ChatGPT §5.1, Claude §5.1 | Confirmed (`ota_1` = B2, `ota_0` = Factory; generic `idf.py flash` must not be used) | Target **`ota_0` (`0x20000`)** to keep B2 intact in `ota_1`. Perform read-only USB inspection of live partition table & `otadata` backup, verify full-flash backup (`02808c60...`) exists off the development machine, and document exact single-slot write, read-back verification, boot-slot switch, and manual USB rollback-to-B2 commands before any write. |
| **F2** | Archive expiring B2 CI artifact | ChatGPT §6, Claude §5.3 | Confirmed (artifact `17872566227`, SHA-256 `1615629e...`, expires **2027-01-08 21:02 UTC**) | Download and verify SHA-256 of the B2 ZIP and archive it to durable off-CI storage (alongside the final C1 firmware artifact and checksum). |
| **F3** | Gemini playback 120 ms chunk cap, drop-on-full backpressure, and 4 KB `ssl_receive` stack | ChatGPT §5.2, §5.9; Claude §5.2, §5.6 | Confirmed (`audio_service.cc:1229`, `gemini_live_provider.cpp:644`, `esp_ssl.cc`, and ~202 ms live chunks in Step 5A) | In `OnData`, copy incoming frames into a bounded inbox queue and return immediately. In the 12 KiB `gemini_live` session task, parse frames, split decoded PCM16 into **60 ms** frames (`<= 120 ms`), and submit with bounded wait-for-space backpressure and explicit drop telemetry. Add host unit tests covering 200 ms+ chunks and multi-second burst saturation. |
| **F4** | Pin Gemini WSS endpoint and auth header in firmware | ChatGPT §5.3, Claude §5.4 | Confirmed (`gemini_live_protocol.cpp` accepts arbitrary `wss://` URL and header fields from issuer response) | Allowlist only `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained` and fix `Authorization` / `Token ` header framing in firmware. Add host unit tests rejecting unapproved hosts/paths. |

### Bucket 2 — Must Resolve Before Gemini Functional Validation

*(Small, tightly scoped items — F5–F7 are ~40 lines total and cleanly bundled into the same hardening PR #5 so we avoid extra flash cycles; F8 is doc/label hygiene.)*

| ID | Finding | Review Source | Verified State | Required Resolution |
|---|---|---|---|---|
| **F5** | Local touch interruption (`abortConversation`) allows late audio from the cancelled server generation to play | ChatGPT §5.5, Claude §5.5 | Confirmed (`gemini_live_provider.cpp:285–310` increments `playback_turn_id_` without suppressing still-arriving chunks from the old turn) | Latch a `suppress_audio_until_turn_end_` flag on local abort and discard incoming audio chunks until Gemini sends `turnComplete`, `generationComplete`, or `interrupted`. Add host unit test covering late-audio suppression and recovery on the next turn. |
| **F6** | Ignored SNTP sync failure result | ChatGPT §5.8, Claude §5.9 | Confirmed (`gemini_live_provider.cpp:764` discards `waitForSntpTimeSync()` boolean result) | Retry SNTP check once; if still unsynchronized, fail cleanly with an explicit `"Clock not synced (SNTP)"` diagnostic/alert instead of a generic TLS error. |
| **F7** | Continuous open-mic during playback vs. unmeasured CoreS3 AEC margin | ChatGPT §5.10, Claude §5.8 | Confirmed (`capture_enabled_` stays on through `Speaking`; CoreS3 acoustic margin unmeasured on hardware, `G-06`) | Keep CoreS3 AEC full-duplex as the target design, and add a clean diagnostic/config toggle for **half-duplex (mute mic while speaking)** so initial hardware testing cleanly separates playback verification (`T31–T32`) from full-duplex AEC measurement (`T29`, `T37`, `G-06`). |
| **F8** | Stale C1 docs, missing PR #4 provenance, and `Verified` capability labels in code | ChatGPT §5.6, §5.12; Claude §5.12 | Confirmed (`voiceCapabilities()` hard-codes `CapabilityStatus::Verified` prior to E4; work package/status docs lag PR #4) | Clarify code-level readiness vs. E4 hardware evidence (do not label untested hardware capabilities as device-verified), and update `gemini-live-work-package.md` and `overall-architecture-status-and-roadmap.md` with PR #4/#5 commits, CI runs, artifact SHA-256, live Step 5A results, and explicit E4-pending status. |

### Bucket 3 — Accepted Temporarily with Documented Risk (Do Not Block C1)

| ID | Finding | Review Source | Disposition Rationale & Guardrails |
|---|---|---|---|
| **A1** | Plain `http://` to Token Issuer during initial home-LAN testing | ChatGPT §5.3, Claude §5.4 | Accepted **only for initial local home-Wi-Fi testing**; issuer is already containerized (`Dockerfile`) for Google Cloud Run with automatic HTTPS when moving off LAN. Update Setup UI hint to default to `https://...`, emit a clear warning when `http://` is used, and require HTTPS for any off-LAN / production use. |
| **A2** | Plaintext NVS storage for `qubito_cred` (flash/NVS encryption disabled) | ChatGPT §5.3, Claude §5.4 | Flash encryption and Secure Boot are intentionally off on Qubito to preserve USB recovery and avoid irreversible eFuse burns. Mitigated because `qubito_cred` stores only a revocable per-device bearer token (never `GEMINI_API_KEY`; `AIza...` keys are rejected). Recorded as an accepted home-prototype risk. |
| **A3** | 20-second OTA auto-confirm (`_confirm_ota_image_if_stable`) | ChatGPT §5.11, Claude §5.7 | Boot rollback still catches early boot/crash loops; do **not** pull unmerged B1 manual-OTA branches into C1. Keep boot health separate from AI-provider health and rely on the documented manual USB switch-back to B2 (`ota_1`) if an AI-layer regression occurs after 20 s. |
| **A4** | Device Setup UI Model ID field vs. server-locked model | ChatGPT §5.7, Claude §5.11 | Preserves frozen B2 `config_v2` schema with zero storage migration. Update the Gemini Setup hint to `"Managed by issuer (gemini-live-1)"` so user expectations match runtime behavior. |

### Bucket 4 — Future Architectural Improvement (Explicitly Out of C1 Scope)

| ID | Finding | Review Source | Why Deferred & Target Phase |
|---|---|---|---|
| **D1** | Deterministic destructor / task lifetime for runtime provider destruction | ChatGPT §5.4, Claude §5.10 | Confirmed unreachable today (`GeminiLiveProvider` is a function-local static in `ai_service_runtime.cpp` only reset if `initialize()`/`connect()` fails before any session task starts). Implement shared-state lifecycle ownership before adding live provider switching without reboot (**C2 / Phase D**). |
| **D2** | Selective evaluation of unmerged B1 branches (`qubito-b1-manual-ota-acceptance`, `qubito-b1-nvs-safe-init`) | ChatGPT §6, Claude §5.7 | Keep C1 cleanly bounded; evaluate B1 infrastructure separately after C1 exit so recovery/OTA mechanics are not mixed into provider work. |
| **D3** | Public-repo privacy hygiene (neutral placeholders) | ChatGPT §6, Claude §5.13 | Confirmed zero credentials or real API keys exist in the repository. Use neutral placeholders (no personal paths, LAN IPs, or local share hostnames) in all new and updated documents going forward; no history rewrite needed. |

---

## 4. Bounded Execution Plan (Next Steps)

To prevent review remediation from sprawling into uncontrolled work, C1 moves forward in **three tightly bounded steps**:

### Step 1 — PR #5: Focused C1 Firmware Hardening (`qubito-c1-provider-framework`)
Scope strictly limited to **F3, F4, F5, F6, F7, A1/A4 UI hints, and F8 code-label clarity**:
1. Decouple `WebSocket::OnData` off `ssl_receive` (4 KB stack) into a bounded raw-frame queue drained by the 12 KiB `gemini_live` session task.
2. Add PCM chunk splitter (**60 ms** frames, `<= 120 ms` AudioService cap) + bounded wait-for-space submission buffer with explicit drop/high-water telemetry.
3. Pin Gemini WSS endpoint to the official `generativelanguage.googleapis.com` `BidiGenerateContentConstrained` URL and fix `Authorization: Token ` header in firmware.
4. Add local touch-abort late-audio suppression latch (`suppress_audio_until_turn_end_`).
5. Handle SNTP timeout with 1 retry and explicit `"Clock not synced (SNTP)"` alert.
6. Add clean half-duplex test toggle (mic mute during playback) for controlled first-run acoustic comparison.
7. Clarify Setup UI hints (`https://` default, issuer-managed model wording) and separate code readiness from E4 hardware verification labels.
8. Add host CTest unit tests covering: 200 ms+ chunk splitting, queue saturation/backpressure, WSS host pinning rejection, and local-abort late-audio suppression.
9. Verify clean ESP-IDF 6.1.1 CoreS3 CI build + record exact commit, CI run ID, image size, and `stack-chan.bin` SHA-256.

### Step 2 — Ops & Documentation Checkpoint (Zero Firmware Change)
Scope strictly limited to **F1, F2, and F8 docs**:
1. Archive expiring B2 artifact (`17872566227`, SHA-256 `1615629e...`) off GitHub Actions before **2027-01-08**, and confirm the full-flash backup (`02808c60...`) copy exists off the development machine.
2. Run the read-only USB inspection on Qubito to confirm live partition table + back up current `otadata` (`0xd000`).
3. Write and review the exact C1 flash & recovery runbook:
   - Single-slot write to **`ota_0` (`0x20000`)** only (protecting **B2** in `ota_1` at `0x510000`; never running `idf.py flash`).
   - Read-back SHA-256 verification of `ota_0`.
   - Boot-slot switch + documented manual USB switch-back-to-B2 (`ota_1`) and full-flash restore commands.
4. Update `docs/architecture/providers/gemini-live-work-package.md` and `docs/architecture/overall-architecture-status-and-roadmap.md` with PR #4/#5 provenance, Step 5A results, and this disposition.

### Step 3 — Controlled CoreS3 Hardware Validation (E4)
Only after Steps 1 and 2 are complete and the flash command is explicitly approved:
1. **XiaoZhi & original StackChan regression first (`T35`, `T39`):** Boot C1 in `ota_0` with **XiaoZhi** selected; confirm face/avatar, idle personality, servo motions, Wi-Fi, wake word, and XiaoZhi voice are 100% preserved.
2. **Gemini Live validation (`T26–T34`, `T36–T38`):** Switch to **Direct Cloud AI → Google Gemini**, test half-duplex first (verifying token minting, TLS/SNTP, continuous 24 kHz playback, heap/PSRAM/stack telemetry), then measure full-duplex CoreS3 AEC and barge-in (`T37`), disconnect/reconnect recovery (`T34`), and clean switch back to XiaoZhi.
3. **Record honest E4 evidence & C1 Exit Review** before deciding on C2 (OpenAI Realtime) or Phase D (Qubito Local AI Gateway).
