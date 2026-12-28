# Qubito C1 — Revised Review Disposition & PR #5 Specification (Feedback 2)

- **Date:** 2026-12-27
- **Repository:** `Ele423/StackChan`
- **Source baseline:** `qubito-c1-provider-framework` at `54f1efa` (PR #4)
- **Responds to:**
  - `docs/architecture/reviews/review_C1_ChatGPT_2026-12-27_Review-2.md` (commit `143321f`)
  - `docs/architecture/reviews/review_C1_Claude_2026-12-27_Review-2.md` (commit `7127bbf`)
- **Supersedes / refines:** `docs/architecture/reviews/feedback_C1_ChatGPT_Claude_2026-12-27.md` (commit `1ef902b`)
- **Document status:** Engineering disposition & PR #5 design specification (documentation only; no firmware changes or device flashing performed)
- **Overall C1 decision:** **WAIT** — do not flash Qubito until PR #5 acceptance criteria and the Step 2 recovery package are closed and explicitly approved.

---

## 1. Summary of Response to Review 2

Both Review 2 documents materially improved the PR #5 design **before** implementation began. We accept and incorporate **all six ChatGPT Review 2 refinements (`R2-01`–`R2-06`)**, ChatGPT's confidentiality framing (§4), and **all four Claude Review 2 refinements (`§3.1`–`§3.5`)** plus Claude's evidence/scan records (§4–§5).

In particular, Review 2 closed two subtle defects that would have appeared under real full-duplex voice load:
1. **Uplink starvation under downlink bursts (`R2-01` + Claude `§3.2`–`§3.3`):** waiting on speaker queue space inside the microphone uplink loop would stall capture and break voice barge-in.
2. **Silent-next-reply cancellation trap (`R2-03` + Claude `§3.1`):** arming a Boolean suppression latch when a user interrupts *after* `generationComplete` / `turnComplete` has already arrived would swallow the next turn's audio.

---

## 2. Disposition Matrix — Review 2 Refinements

| Ref | Topic | Disposition | Locked PR #5 / Ops Specification |
|---|---|---|---|
| **R2-01** + **Claude §3.2–3.3** | F3 full-duplex concurrency, PSRAM buffer arithmetic, & backpressure | **Adopted** | 3-actor pipeline (`OnData` bounded inbox → dedicated `gemini_downlink` task → independent `gemini_live` uplink task); explicit 60 ms splitting + 10–12 s PSRAM playback buffer; bounded sliced receive wait with immediate `stop_requested_` exit; full concurrency/burst host tests (§3.1). |
| **R2-02** | F4 complete endpoint & auth-header contract pinning | **Adopted** | Exact scheme/host/port/path match to `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained`; firmware hard-pins `Authorization` + `Token `; bounded token/field lengths; negative host unit tests (§3.2). |
| **R2-03** + **Claude §3.1** | F5 generation-aware cancellation state machine | **Adopted** | Explicit 3-state machine (`Idle` / `Streaming` / `SuppressingCancelled`) that arms suppression on local abort **only while a generation is open**, handles duplicate/reordered terminal events idempotently, and clears via a 5 s safety timeout if a terminal event is lost (§3.3). |
| **R2-04** + **Claude §3.4** | A1 HTTP issuer guard & owner risk acceptance | **Adopted** | Firmware permits `http://` **only** for RFC 1918 private IPv4 (`10/8`, `172.16/12`, `192.168/16`), `localhost`/`127.0.0.1`, or `.local` hosts — blocking public plain-HTTP structurally — and labels it `"Insecure LAN HTTP issuer"` in Setup. Still tracked as a temporary owner-accepted risk until Cloud Run HTTPS is active (§3.4). |
| **R2-05** + **Claude §3.5, §4** | F1/F2 recovery evidence package, honest backup wording, & optional rollback rehearsal | **Adopted** | Archive B2 artifact (`17872566227`) before **2027-01-08** immediately; record redacted Step 5A raw output and PR #4 `#52064990662` provenance in the work package; describe full-flash backup (`02808c60...`) accurately as **checksum-matched** (not restore-proven); offer Claude §3.5's B2 ↔ Factory `otadata` dry-run as an explicit owner decision (§4–§5). |
| **R2-06** + **Claude §2.2** | F8 capability evidence vocabulary & `VoiceModeRouter` | **Adopted** | Replace overloaded `Verified` code-level declarations with explicit evidence-scoped statuses (`Unknown`, `Documented`, `Implemented`, `HostTested`, `BuildVerified`, `DeviceVerified`) and update `VoiceModeRouter` + `voice_mode_router_test.cpp` in PR #5 (§3.5). |
| **ChatGPT §4** + **Claude §5** | D3 repository confidentiality & secret-scan phrasing | **Adopted** | Correct earlier wording from "zero credentials" to: *pattern-based scan of all 248 commits found no real credentials (only one fake test fixture and one upstream placeholder); a dedicated `gitleaks` scan is recommended before declaring history clean.* Treat repo visibility/privacy as an independent owner decision outside PR #5 (§5). |

---

## 3. Concrete PR #5 Implementation Specification

To keep scope tightly bounded and avoid multi-PR churn before our first controlled flash, PR #5 implements the exact specifications below. Every non-FreeRTOS policy (pipeline buffering, chunk splitting, endpoint pinning, cancellation state machine, private-LAN HTTP guard, capability routing) will live in pure C++17 modules verified by host CTest suites before CI builds CoreS3 firmware.

### 3.1 F3 — Three-Actor Full-Duplex Audio Pipeline & Explicit Buffer Budget

#### Architecture & Thread Isolation
1. **WebSocket receive callback (`OnData` inside `esp-ml307` `ssl_receive`, 4,096-byte stack, priority 1):**
   - Performs **zero** JSON parsing, **zero** base64 decoding, **zero** `AudioService` calls, and **zero** hot-path `ESP_LOG*` formatting.
   - Validates frame size (`<= kMaxWsFrameBytes = 64 KiB`) and pushes a raw byte copy into a bounded PSRAM **raw-frame inbox** (`kMaxInboxFrames = 16`, `kMaxInboxBytes = 512 KiB`).
   - **Reconciling ChatGPT R2-01 and Claude §3.3 on overload:** If the inbox is momentarily full, `OnData` waits in short **10 ms slices** up to `kInboxWaitBudgetMs = 500 ms`, checking `stop_requested_` on every slice. This lets TCP flow control slow Google's sender without dropping speech under normal bursts, while guaranteeing immediate wakeup on session stop/disconnect (so `EspSsl::Disconnect()` never stalls). If the 500 ms wait budget expires, the frame is dropped explicitly and `inbox_drops` + `inbox_waits` + `inbox_wait_ms` are recorded in telemetry.
2. **Dedicated downlink consumer task (`gemini_downlink`, Core 0, 10 KiB stack, priority 4):**
   - Owns all JSON parsing (`ParseGeminiServerMessage`), base64 PCM16 decoding, generation-aware cancellation filtering (§3.3), and 60 ms PCM chunk splitting (`1,440` samples / `2,880` bytes at 24 kHz; `960` samples / `1,920` bytes at 16 kHz).
   - Feeds a bounded PSRAM **decoded-PCM playback buffer** sized strictly by audio duration:
     - **Capacity:** `12 seconds` of 24 kHz mono PCM16 = `200` × `60 ms` frames = **`576,000` bytes (~562.5 KiB) in PSRAM**.
     - Combined with `AudioService`'s 16 × 60 ms slots (`0.96 s`), total buffered playback headroom is **~12.96 s** (comfortably absorbing multi-second bursts such as Step 5A's 2.42 s burst without drops).
   - Drains 60 ms frames to `AudioService::SubmitExternalPcm(...)`, retrying `kWouldBlock` every `15 ms` while checking `stop_requested_` and cancellation generation on every iteration.
   - Cleared immediately on local abort, server `interrupted`, or session shutdown.
3. **Session & uplink task (`gemini_live`, Core 0, 10 KiB stack, priority 4):**
   - Handles SNTP check (with 1 retry and explicit `"Clock not synced (SNTP)"` failure — **F6**), token minting, audio route acquisition, WSS connect, `setupComplete` wait, and the **100% independent microphone uplink loop** (`PopExternalCapturedPcm` → `BuildGeminiRealtimeAudioJson` → `ws->Send`).
   - **Never waits on playback queue space or downlink parsing.**
   - Supports diagnostic **half-duplex mode** (**F7**): when enabled for initial acoustic isolation, suppresses microphone uplink during `Speaking` without altering the full-duplex CoreS3 AEC default target.

#### Deterministic Shutdown Ordering
On stop, disconnect, or `goAway`:
1. Set `stop_requested_ = true` and wake inbox + downlink condition variables so `OnData` and `gemini_downlink` exit waits within ≤ 10 ms.
2. Stop microphone capture (`StopExternalCapture`).
3. Close and destroy `WebSocket` outside `ws_mutex_` (guaranteed non-stalling because `OnData` observes `stop_requested_`).
4. Join `gemini_downlink` (`kEventDownlinkExited`) before releasing `AudioService` route or deleting session resources.
5. Cancel playback (`CancelExternalPlayback`), wipe ephemeral token in RAM, release audio route, and log final telemetry (including stack high-water marks for `gemini_live` and `gemini_downlink`, free internal heap, min free heap, free PSRAM, inbox waits/drops, and playback buffer peak/drops).

#### Required F3 Host Unit Tests
1. Oversized 200 ms+ (e.g., 202 ms and 500 ms) PCM chunks split cleanly into valid `<= 60 ms` frames with exact sample preservation and zero format errors.
2. Multi-second downlink burst (e.g., 15 s burst) respects the hard PSRAM byte/duration bound without unbounded memory growth and reports exact drop counters if exceeded.
3. Simulated uplink loop maintains cadence while the mock `AudioService` sink returns `kWouldBlock` (playback congested).
4. `OnData` inbox push performs zero JSON/base64 decoding and exits immediately when `stop_requested_` is set while full.
5. Clean shutdown/cancellation unblocks a waiting downlink consumer and leaves zero active references to released state.

### 3.2 F4 — Exact Endpoint & Auth-Header Pinning

- Firmware hard-pins the single approved Gemini Live endpoint:
  ```text
  wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained
  ```
- `ParseTokenIssuerResponse` rejects any `wsUrl` that does not match that exact string (blocking alternate hosts, non-default ports, alternate paths, user-info `@`, query strings `?`, and fragments `#`).
- Firmware hard-pins `Authorization` and `"Token "` when attaching the ephemeral token to the WebSocket handshake; issuer-supplied `authHeaderName` / `authHeaderPrefix`, if present, are validated to match or ignored.
- Strict bounds enforced on `token` (`16..1024` printable non-space ASCII chars), `model` (`<= 128` chars), and response body size (`<= 4 KiB`).
- **Required F4 host unit tests:** reject unapproved host, approved host with wrong path, alternate port, URL with `@`/query/fragment, mismatched header name/prefix, empty/short/overlong token, and oversized issuer JSON.

### 3.3 F5 — Generation-Aware Cancellation State Machine

Implemented as a standalone pure C++17 `GeminiTurnCancellationTracker` class:
- **States:** `kIdle`, `kStreaming`, `kSuppressingCancelled`.
- **Transitions:**
  - `OnServerAudioChunk(now_ms)`:
    - If `kIdle` → transition to `kStreaming`, accept audio.
    - If `kStreaming` → accept audio.
    - If `kSuppressingCancelled` → if `now_ms - suppress_started_ms_ >= kSuppressTimeoutMs (5000 ms)`, recover to `kStreaming` and accept; otherwise **discard** audio.
  - `OnLocalAbort(now_ms)`:
    - Always returns `cancel_local_playback = true` and increments `playback_turn_id`.
    - Transitions to `kSuppressingCancelled` (recording `suppress_started_ms_ = now_ms`) **ONLY IF currently in `kStreaming`**. If already `kIdle` (i.e. `generationComplete` / `turnComplete` already arrived while local audio was still playing), stays `kIdle` so the next reply is never swallowed.
  - `OnServerTerminalEvent(kind)` (`generationComplete`, `turnComplete`, `interrupted`):
    - Idempotent: transitions `kStreaming` or `kSuppressingCancelled` → `kIdle`. (On `interrupted`, also requests immediate local playback cancellation.)
- **Remote cancellation note (per Claude §3.1):** C1 retains Gemini Live's default automatic activity detection (which has no explicit client cancel-generation message); switching to manual activity detection (`activityStart`/`activityEnd`) would alter C0.1 contracts and remains a separate future decision.
- **Required F5 host unit tests:** abort before `generationComplete`; abort between `generationComplete` and `turnComplete`; abort *after* both (proving next reply plays cleanly); duplicate/reordered terminal events; missing terminal event recovery after 5 s timeout; server-initiated `interrupted` during playback.

### 3.4 A1 & A4 — Private-LAN HTTP Guard & Setup UI Clarity

- `IsValidIssuerUrl`:
  - `https://` allowed for any valid host (default placeholder in Setup UI).
  - `http://` allowed **only** when host is RFC 1918 private IPv4 (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`), loopback (`127.0.0.1` / `localhost`), or `.local` mDNS hostname — rejecting `http://` to any public domain or public IP with unit test coverage.
- Setup UI displays an explicit `"Insecure LAN HTTP issuer"` notice whenever an `http://` issuer is saved/loaded, and updates the Gemini model placeholder to `"Managed by issuer (gemini-live-1)"` without modifying the frozen B2 `config_v2` schema.

### 3.5 F8 — Explicit Evidence-Scoped Capability Vocabulary

- Update `CapabilityStatus` in `firmware/main/ai_service/voice_session_types.h`:
  - `Unknown`, `Documented`, `Implemented`, `HostTested`, `BuildVerified`, `DeviceVerified`.
- Update `VoiceModeRouter` (`ResolveVoiceMode`) and `firmware/tests/voice_mode_router_test.cpp` to distinguish code-integration readiness (`>= Implemented` / `HostTested` when explicitly requested for pre-E4 device validation) from `DeviceVerified` (E4 hardware acceptance), ensuring `GeminiLiveProvider::voiceCapabilities()` never labels untested CoreS3 hardware paths as `DeviceVerified`.

---

## 4. Immediate Non-Firmware Actions (Can Run in Parallel with PR #5)

1. **Archive B2 CI artifact (`17872566227`, SHA-256 `1615629edbd375f91ab24a81e731ee533ce92367568a0e98241158db947eff83`)** off GitHub Actions before **2027-01-08 21:02 UTC**, and confirm the off-machine copy of the full-flash backup (`02808c60...`) with verified checksum.
2. **Record evidence in `docs/architecture/providers/gemini-live-work-package.md`:**
   - Attach the redacted Step 5A raw console output (`12 chunks`, `116,162 bytes`, `audio/pcm;rate=24000`, `setupComplete`).
   - Record PR #4 post-merge CI run `#52064990662` (`54f1efa`, `stack-chan.bin` SHA-256 `6e8b514c...`) as historical pre-PR #5 provenance.
   - Keep E4 device validation explicitly marked **Not Yet Performed**.
3. **Prepare the 8-item Recovery Evidence Package (`R2-05`)** before any C1 flash command is approved:
   - Fresh read-only capture of live Qubito partition table (`0x8000`) and `otadata` (`0xd000`).
   - Checksum-verified off-machine full-flash backup + archived B2 ZIP + final PR #5 C1 binary & SHA-256.
   - Exact single-slot `esptool` write command targeting `ota_0` (`0x20000`) only (explicitly prohibiting `idf.py flash`), read-back SHA-256 check, boot-slot switch, and manual USB rollback-to-B2 (`ota_1`) commands.

---

## 5. Pending Owner Decisions (Separate from PR #5 Code)

1. **Pre-C1 Rollback Rehearsal (`Claude §3.5`):** Approve or skip a 2-minute `otadata`-only dry-run switching between the two already-valid slots on Qubito (**B2 `ota_1` ↔ Factory `ota_0`**) before writing C1. If skipped, the recovery package will explicitly record rollback as untested.
2. **Repository Visibility & Dedicated Secret Scan (`ChatGPT §4`, `Claude §5`):** Decide separately from PR #5 whether/when to transition `Ele423/StackChan` to a private repository (accounting for fork-network implications) and run a dedicated `gitleaks` scan over full history.
