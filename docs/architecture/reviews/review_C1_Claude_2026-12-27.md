# Qubito C1 Independent Review — Claude

**Review date:** 2026-12-27 (Pacific; written up 2026-12-28 UTC)  
**Repository:** `Ele423/StackChan`  
**Reviewed implementation:** `qubito-c1-provider-framework` branch at `54f1efa2328b5e3e57b396d8b0d5a9d196b74a9b` (PR #4, Gemini Live provider adapter)  
**Companion review:** `docs/architecture/reviews/review_C1_ChatGPT_2026-12-27.md`  
**Document status:** Independent engineering review; recommendations only. No repository changes were made.  
**Decision:** **WAIT — do not flash Qubito with C1 until the blocking items in §5.1–§5.3 are resolved or explicitly accepted with a written, tested recovery plan.**

---

## 1. Purpose and scope

This document records Claude's independent review of the Qubito/StackChan project, with emphasis on whether C1 is ready for a controlled flash to the physical Qubito StackChan (M5Stack CoreS3).

The review covered:

- The C1 plan, PIVF v1.0, the Gemini Live work package, the overall architecture status record, and the B2 completion record.
- The Gemini Live provider (`gemini_live_provider.cpp/.h`), protocol module (`gemini_live_protocol.cpp/.h`), credential store, runtime/factory wiring, and the Setup UI worker.
- The two Qubito XiaoZhi patches (`xiaozhi-esp32-qubito-service-mode.patch`, `xiaozhi-esp32-qubito-audio-route.patch`), with focus on the external playback/capture route.
- The token issuer (`services/token-issuer/`).
- OTA/rollback handling, partition layout, CI workflows, and branch ancestry.
- The pinned `78/esp-ml307` networking component (commit `39638f2`), to check WebSocket framing, TLS and task behaviour that the Gemini adapter depends on.

This is a targeted review of the files above, not a line-by-line audit of the whole repository. The upstream M5Stack app, server and remote-control code on `main` was surveyed but not reviewed in depth.

### Evidence labels used in this document

- **Claude source review:** observed directly in the source or documentation at the reviewed commit. File and line references are given where useful.
- **Claude local test run:** executed by Claude in a cloud container against a read-only clone.
- **Claude web check:** checked against a dated public web page; see §9.
- **ChatGPT-reported; checked by Claude:** raised in the companion ChatGPT review and checked against source by Claude for this document.
- **Recommendation:** a proposed engineering action, not an existing project decision.

**What was and was not done:**

- Ran the host CTest suite from `firmware/tests`: **6/6 suites passed** (Claude local test run).
- Ran the token issuer unit tests: **12/12 passed** (Claude local test run).
- Did **not** build the CoreS3 firmware (no ESP-IDF toolchain in the review environment).
- Did **not** check GitHub Actions results for PR #4. The docs record CI only up to PR #2 (run `#52057954928`).
- Did **not** access the device, the full-flash backup, or any CI artifact.

---

## 2. Executive assessment

C1 is solid, careful engineering. The provider boundary, AudioService route lease, fail-closed service selection, and server-side token issuer are all the right shape. Bricking risk is low: flashing only one app slot leaves the bootloader, partition table and eFuses untouched, and the ESP32-S3 ROM download mode stays available over USB.

The case for waiting is about three things:

1. **Recovery assets.** Both OTA slots on Qubito are occupied by images worth keeping. There is no written C1 flash command yet, and the README's default command would overwrite more than intended.
2. **Playback path.** As written, Gemini's spoken replies are likely to be silent or choppy on the device. That would make the first hardware session test a known bug rather than the integration.
3. **Expiring evidence.** The B2 release artifact expires on 2027-01-08.

None of these needs a redesign. Each is a small, well-bounded fix or document.

### Review decision

**WAIT before flashing C1.** Flash once §5.1–§5.3 are done. On the first flash, keep XiaoZhi selected and run the XiaoZhi/StackChan regression (T35, T39) before switching to Direct Cloud AI.

---

## 3. Architecture alignment

C1 stays inside the agreed architecture. Claude source review confirms:

- **B2 frozen:** the B2 release commit `bce6eb1` is an ancestor of C1 and was not rewritten. The partition table is unchanged from B2.
- **XiaoZhi first-class:** `start_xiaozhi_app()` sets external service mode only when a non-XiaoZhi service is persisted. XiaoZhi's path is otherwise unchanged.
- **Fail-closed selection:** if Direct Cloud AI is selected without issuer credentials, the device shows an alert ("Set Token Issuer URL & Device Token in Setup") and stays usable. The user can switch back to XiaoZhi in Setup.
- **Single audio owner:** the provider uses `AcquireExternalAudioRoute` / `SubmitExternalPcm` / `PopExternalCapturedPcm`. It does not open the codec.
- **No long-lived key on device:** the credential store keeps only the issuer URL and a per-device bearer token, in its own NVS namespace (`qubito_cred`), and rejects `AIza…` keys.
- **Local AI Gateway kept separate:** the token issuer mints tokens only and never proxies audio.
- **Rollback compatibility:** C1 does not change the `config_v2` schema. If the device falls back to B2, B2 reads the same settings and shows its "not yet enabled" alert for Direct Cloud AI.

---

## 4. Positive findings

### 4.1 Clean provider boundary
Gemini-specific transport, JSON, base64 and event mapping live behind `GeminiLiveProvider` and the protocol module. Provider and voice-mode selection stay separate (`ResolveVoiceMode`).

### 4.2 Careful AudioService hardening
The route lease checks lease, session, turn and sequence IDs, and has a monotonic cancelled-turn floor. The three lifecycle findings from the handoff (§12 of the work package) are addressed in the patch. Task pinning matches the upstream fix from PR #145.

### 4.3 Sound token-issuer design
The issuer uses only the standard library. It compares device tokens in constant time, rate-limits per device, rejects unknown request fields, locks model and modality server-side in `bidiGenerateContentSetup`, defaults to `uses: 1`, logs safely, and runs as non-root in Docker. Its defaults match Google's ephemeral-token page: 30-minute expiry, 1-minute new-session window, one use (Claude web check).

### 4.4 Correct API choice
`models/gemini-live-1` exists. The ephemeral token docs show the v1beta `auth_tokens` flow and the `Authorization: Token <token>` header (Claude web check). The firmware sends `realtimeInput.audio` rather than the deprecated `mediaChunks`.

### 4.5 Networking dependency is adequate
At the pinned commit, `esp-ml307` reassembles WebSocket messages up to 256 KB and verifies TLS with the ESP-IDF certificate bundle. The adapter's `SetReceiveBufferSize(8192)` is stored but not used by the library, so large Gemini audio messages are not truncated (Claude source review).

### 4.6 Evidence discipline
The E0–E5 evidence levels and the "desktop is never a device pass" rule are applied consistently in the work package.

---

## 5. Findings requiring attention before device validation

### 5.1 Flash-slot strategy, recovery path and artifact provenance

**Severity: Critical operational blocker**  
**Evidence: Claude source review** (`firmware/partitions.csv`, `firmware/README.md:33`, B2 completion record §3–§4, `.github/workflows/qubito-c1-audio-service-build.yml:94`)

- The B2 record shows factory firmware in `ota_0` (`0x20000`) and B2 in `ota_1` (`0x510000`), both VALID. C1 must overwrite one of them.
- `firmware/README.md` documents `idf.py flash`. That writes the bootloader, partition table and initial OTA data, and writes the app to `ota_0`. It would replace the factory image and reset boot selection.
- The work package release record still points to commit `8f7608e` and records no SHA-256. No checksum exists for the PR #4 build.
- The C1 CI artifact is kept for 14 days. The B2 artifact (`17872566227`) expires on **2027-01-08 21:02 UTC**.

**Recommendation:**

- Decide which slot C1 replaces. Replacing `ota_0` (factory) keeps B2 as the in-device fallback. The factory image then exists only in the full-flash backup.
- Write the exact command: a single-partition write to that slot's offset, plus an explicit boot-slot switch. Record how B2 was switched in December; the B2 record does not say.
- Do not use `idf.py flash` for Qubito.
- Record the C1 source commit, CI run, artifact name and SHA-256 before the write. Read the slot back afterwards and compare.
- Archive the B2 and C1 artifacts outside CI storage.
- Confirm that the full-flash backup checksum matches and that a copy exists off the Mac. Restoring it to another CoreS3 is the strongest proof, if one is available.
- Write down the USB recovery steps: enter download mode, switch back to the B2 slot, and the full restore command.

### 5.2 Gemini playback: 120 ms chunk cap and drop-on-full

**Severity: Critical functional blocker**  
**Evidence: Claude source review** (audio-route patch line 664 and `MAX_EXTERNAL_PLAYBACK_FRAMES 16`; `gemini_live_provider.cpp:644–655`)

- `SubmitExternalPcm` rejects any frame longer than 120 ms as `kUnsupportedFormat` (2,880 samples at 24 kHz).
- The provider passes each decoded Gemini `inlineData` chunk through whole and never splits it. Per-chunk sizes from Gemini were not measured in C0.2. Any chunk over 120 ms is silently discarded and only counted as `badfmt` in telemetry.
- When the 16-slot queue (about 1.9 s at most) is full, `SubmitExternalPcm` returns `kWouldBlock`. The first chunk of a new turn also returns `kWouldBlock` while the previous turn is still draining. In both cases the provider counts a drop and moves on. There is no retry and no backpressure.
- Gemini typically sends a reply faster than real time. C0.2 desktop replies were about 2.2 s and 3.7 s of audio. Longer replies will overflow the queue and lose audio.

**Recommendation:**

- Split each decoded chunk into frames of 120 ms or less (for example 60 ms) before submission.
- Add a provider-side bounded buffer that waits for space instead of dropping. Feed it from the session task, not the receive callback.
- Keep a hard upper bound and an explicit counter.
- Add a host test that pushes a 1–2 s chunk burst through the splitting and buffering logic.

### 5.3 Expiring B2 artifact

**Severity: High (time-bound)**  
**Evidence: Claude source review** (B2 completion record §2)

Folded into §5.1, and listed separately because it has a fixed date: archive the B2 ZIP and its SHA-256 (`1615629e…`) before 2027-01-08.

### 5.4 Endpoint trust and plain-HTTP issuer

**Severity: High security concern (home LAN: Medium likelihood, High impact)**  
**Evidence: Claude source review** (`gemini_live_protocol.cpp:722`, `ai_service_credentials.cpp:73`, `ai_service_settings.cpp:120`)

- The device accepts `wsUrl`, `authHeaderName` and `authHeaderPrefix` from the issuer response. The only check is that `wsUrl` starts with `wss://`.
- The issuer URL may be `http://`, and the Setup hint suggests it (`http(s)://issuer:8080`).
- On plain HTTP, anyone able to modify LAN traffic can read the device bearer token and the ephemeral token. They can also point the robot at their own WSS host and receive live microphone audio.

**Recommendation:**

- Pin the Gemini host in firmware: accept only `wss://generativelanguage.googleapis.com/ws/…BidiGenerateContentConstrained`. A short allowlist works too.
- Fix the auth header name and prefix in firmware.
- Default to HTTPS for the issuer. If HTTP stays for LAN development, make it a visible opt-in with a warning.
- Note that the device token is stored in plain NVS. Flash and NVS encryption are off, per the B2 record. That is acceptable for a home robot if recorded as an accepted risk.

### 5.5 Touch interruption does not stop the server reply

**Severity: Medium-High functional concern**  
**Evidence: Claude source review** (`gemini_live_provider.cpp:285–310`, `CancelExternalPlayback` in the audio-route patch)

- `abortConversation()` cancels the local playback turn and increments `playback_turn_id_`, but sends nothing to Gemini.
- Gemini keeps streaming the old reply. Those chunks are tagged with the new turn ID, pass the cancelled-turn check, and play.
- Server-detected voice interruption (`serverContent.interrupted`) is handled correctly, because the server stops sending.

**Recommendation:** after a local abort, drop incoming audio until the server sends `turnComplete`, `generationComplete` or `interrupted` for the cancelled generation. Optionally signal the server as well, for example with activity markers if manual VAD is adopted later.

### 5.6 Receive-callback stack and priority

**Severity: Medium resource-safety concern**  
**Evidence: Claude source review** (`esp-ml307/src/esp/esp_ssl.cc:100–105`)

- `handleIncomingWsData` runs inside the `ssl_receive` task, which has a **4,096-byte stack at priority 1**.
- That callback runs a recursive JSON scanner built on `std::function`, base64 decoding, `ESP_LOGx` formatting, and `CancelExternalPlayback`, which can block until in-flight output finishes.
- The receive task's low priority can also slow down audio delivery.

**Recommendation:** in the callback, copy the frame into a bounded queue and return. Parse and submit in the provider's session task (12 KB stack) or a dedicated task. On the first device run, log the receive task's stack high-water mark.

### 5.7 Rollback auto-accepts after 20 seconds

**Severity: Medium recovery-design concern**  
**Evidence: Claude source review** (`firmware/main/hal/hal.cpp:92–114`; branch ancestry)

- `_confirm_ota_image_if_stable()` marks the running image valid after 20 s of uptime, whatever the AI service state.
- The bootloader rollback therefore only protects against a crash loop in the first 20 s. A C1 image that boots but has broken Gemini audio becomes permanent until a manual USB switch.
- The B1 branches `qubito-b1-manual-ota-acceptance` and `qubito-b1-nvs-safe-init`, which add user-confirmed OTA acceptance and fail-closed NVS init, are **not** ancestors of B2 or C1.

**Recommendation:** either accept this and document the manual switch-back (§5.1), or bring in the manual-acceptance change in a separate, reviewed C1 checkpoint. Do not mix it into the Gemini fix.

### 5.8 Microphone open during playback

**Severity: Medium interaction-quality concern**  
**Evidence: Claude source review** (capture stays enabled through Speaking; G-06 in the work package)

Capture runs through the AFE echo-cancellation tap the whole time the robot speaks. On CoreS3 the speaker is close to the microphones. Residual echo can trigger Gemini's server-side interruption, and the robot cuts itself off.

**Recommendation:** add a setting to mute the microphone during playback (half-duplex) for the first device session. Then compare full-duplex as a separate, measured step.

### 5.9 SNTP result ignored

**Severity: Low-Medium**  
**Evidence: ChatGPT-reported; checked by Claude** (`gemini_live_provider.cpp:764`)

Confirmed. The return value of `waitForSntpTimeSync()` is discarded, and the session continues after 5 s even if the clock is still 1970. TLS will then fail with a generic "TLS/WSS connect failed" alert. **Recommendation:** if time is not valid, show a specific "clock not synced" message, or retry once.

### 5.10 Destructor timeout and task lifetime

**Severity: Low today (Medium if the provider becomes restartable)**  
**Evidence: ChatGPT-reported; checked by Claude** (`gemini_live_provider.cpp:46–59, 964`; `ai_service_runtime.cpp:16`)

Confirmed in principle. The destructor waits at most 3 s for the session task, then deletes the event group, so a slow task could touch freed memory. In practice the provider is a function-local static. It is only reset when `initialize()` or `connect()` fails, which happens before any session task exists, so this path cannot be reached today. **Recommendation:** fix it before adding provider switching without a reboot. For example, never delete while `kEventTaskExited` is clear.

### 5.11 Device model field has no effect

**Severity: Low-Medium configuration clarity**  
**Evidence: ChatGPT-reported; checked by Claude** (`ai_service_runtime.cpp`, `gemini_live_provider.cpp:855`)

Confirmed. The model entered in Setup goes into `config_.model` and is only logged. The session uses `grant.model` from the issuer. **Recommendation:** for Gemini, show the model as "set by token issuer" (read-only), or have the issuer return the model and display that.

### 5.12 Capability labels and stale documents

**Severity: Medium documentation integrity**  
**Evidence: Claude source review** (`gemini_live_provider.cpp:64–75`; status and work-package docs)

- `voiceCapabilities()` hard-codes `Verified` for session, audio input/output, formats, transport/auth and streaming, before any E4 test. `ResolveVoiceMode` depends on these values, so the labels describe what the code needs, not evidence.
- The architecture status record (§10) and the work package (§5.1, §9–§11, §14) still say PR #4 is next or not implemented. The release record references `8f7608e`.

**Recommendation:** rename the code-level states (for example `Implemented` or `Required`) or document that they are not evidence. Add a short C1 checkpoint entry for PR #4 covering commit, CI run, artifact SHA-256 and the open E4 gates.

### 5.13 Personal environment details in a public repository

**Severity: Low privacy concern**  
**Evidence: Claude source review** (B2 completion record, work package)

The repository is public. Some documents include a home file-share host name, a local user path and LAN device names. No credentials or real API keys were found on any branch; the only `AIza…` string is a fake value in a unit test. **Recommendation:** in future records, replace those details with neutral placeholders.

---

## 6. Comparison with the ChatGPT review

The two reviews reach the same decision (**WAIT**) and the same top two blockers.

| Topic | ChatGPT | Claude | Note |
|---|---|---|---|
| Flash slot and recovery | Critical; verify | Critical; confirmed from partition table, README and B2 record | Agreed |
| 120 ms cap and drop-on-full | Critical; verify | Critical; confirmed in patch and provider | Agreed |
| B2 artifact expiry | Listed to verify | High, time-bound | Confirmed from B2 record |
| Issuer over HTTP | High (source review) | High | Agreed |
| Trusting issuer-supplied `wsUrl` | Listed to verify | High; confirmed, including the header name/prefix | Agreed; Claude adds header fields |
| Touch interruption | High; verify | Medium-High; confirmed. Voice interruption is fine | Severity differs slightly |
| Destructor timeout | High (source review) | Low today; confirmed but unreachable at present | Severity differs. Agree it must be fixed before provider switching |
| SNTP result ignored | Medium (source review) | Low-Medium; confirmed | Agreed |
| Device model field | Medium (source review) | Low-Medium; confirmed | Agreed |
| 4 KB receive stack | Medium; verify | Medium; confirmed in `esp-ml307`. Also priority 1 | Agreed; Claude adds the priority point and a concrete fix |
| Mic open during playback | Medium; verify | Medium; confirmed | Agreed |
| 20 s auto-accept | Medium; verify | Medium; confirmed, B1 branches not merged | Agreed |
| Capability labels / stale docs | Medium | Medium | Agreed |
| Large WebSocket frames | Not covered | Positive: library reassembles up to 256 KB; receive-buffer setting is unused | Claude only |
| Public repo personal details | Listed to verify | Low; confirmed, no secrets found | Agreed |

**Verification status of the items ChatGPT marked "Claude-reported; verify":** each is confirmed against source at `54f1efa`, with file references in §5. The exception is host test results tied to a CI run, which Claude ran locally only.

---

## 7. Flash-readiness checklist

### A. Baseline and artifact protection
- [ ] B2 ZIP and SHA-256 archived outside CI before 2027-01-08.
- [ ] Full-flash backup checksum confirmed, with a copy off the Mac.
- [ ] C1 commit, CI run, artifact name and SHA-256 recorded.

### B. Flash and recovery plan
- [ ] Target slot chosen (recommended: `ota_0`, keeping B2 in `ota_1`).
- [ ] Exact single-slot write command and boot-switch command written and reviewed. No `idf.py flash`.
- [ ] Read-back comparison step included.
- [ ] USB switch-back-to-B2 and full-restore steps written.

### C. Firmware fixes before the Gemini session test
- [ ] Downlink chunks split to 120 ms or less, with wait-for-space buffering (§5.2).
- [ ] `wsUrl` host and auth header pinned in firmware (§5.4).
- [ ] Issuer reachable over HTTPS, or HTTP accepted as a recorded LAN-only risk.
- [ ] Optional for the first run: half-duplex microphone setting (§5.8).

### D. First-boot sequence
- [ ] Boot with XiaoZhi selected. Run T35/T39: face, motion, servo, Wi-Fi, wake word, XiaoZhi conversation.
- [ ] Switch to Direct Cloud AI. Run T26–T32 with telemetry (heap, stack high-water marks, drops).
- [ ] Record results in the work package as E4 evidence.

---

## 8. Recommended remediation and validation sequence

1. **Protect recovery assets** (§5.1, §5.3): archive, checksum, write the runbook. Documentation only; no firmware change.
2. **Fix the playback path** (§5.2) and move parsing out of the receive callback (§5.6). One small PR with a host test.
3. **Pin the endpoint** (§5.4). One small PR.
4. **Flash with XiaoZhi selected** and run the regression.
5. **Run the first Gemini session** with telemetry, half-duplex first.
6. **Then address** touch interruption (§5.5), SNTP messaging (§5.9), model field (§5.11), capability labels and docs (§5.12), and the OTA acceptance decision (§5.7).

The simplest route to a meaningful first hardware result is steps 1–3, each small and reviewable, then one controlled flash.

---

## 9. Sources checked (Claude web check)

- Google AI for Developers, *Ephemeral tokens*: https://ai.google.dev/gemini-api/docs/live-api/ephemeral-tokens (stored copy dated 2026-11-02)
- Google AI for Developers, *Live API — WebSockets API reference*: https://ai.google.dev/api/live.md (stored copy dated 2026-11-01)
- Google blog, *Gemini Live 1 and Gemini Live Duplex 1*: https://blog.google/innovation-and-ai/models-and-research/gemini-models/gemini-live-duplex-1/
- `78/esp-ml307` at commit `39638f2a4e514e12ef5d8afc7241db5b9b394086`: `src/web_socket.cc`, `include/web_socket.h`, `src/esp/esp_ssl.cc`

Provider API behaviour should still be confirmed by a dated device integration test, as the work package requires.
