# Gemini Live Provider Work Package

> C1 reference-provider work package, based on `docs/architecture/provider-work-package-template.md`. This package preserves historical C0.x outcomes and distinguishes desktop evidence from target-device qualification. PIVF v1.0 is applied incrementally; this is an engineering implementation package, not a separate documentation prerequisite.

## 1. Package identity

- **Provider:** Google Gemini Developer API
- **Locked C1 target model (T25, 2026-12-27):** `models/gemini-live-1` (GA, Free & Paid tiers)
- **Locked C1 API surface & endpoints (T25, 2026-12-27):**
  - Ephemeral token minting (server-side only): `POST https://generativelanguage.googleapis.com/v1beta/auth_tokens`
  - Device Live WebSocket: `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained` with `Authorization: Token <ephemeral-token>`
  - Audio formats: 16 kHz mono PCM16 input (`audio/pcm;rate=16000`), 24 kHz mono PCM16 output (`audio/pcm;rate=24000`, matching CoreS3 native codec output rate)
- **Historical desktop-tested model candidate:** `gemini-3.8-live` over legacy `v1alpha` `BidiGenerateContent` (`google-genai` 3.9.0); preserved as historical C0.2 desktop evidence only and superseded for C1 firmware by `models/gemini-live-1`
- **PIVF version:** 1.0
- **Provider package revision:** C1 PR #3 (AudioService hardened in PR #2; T25 & T28 locked)
- **Target device:** M5Stack CoreS3 / StackChan
- **Target firmware branch:** `qubito-c1-provider-framework`
- **Handoff baseline:** `8f7608e2759eb54eaadf434ea0d80c4456fac5a4` (CI run `#52031159831`)
- **Current hardened C1 build baseline:** `9761cc3` (PR #2 merged, CI run `#52057954928`, 3,824,224 bytes, 26% app partition free, 4/4 host tests passing)
- **Owner/reviewer:** Qubito project
- **Status:** T25 API/model locked; T28 minimal auth-only token issuer implemented and unit-tested (`services/token-issuer/`); CoreS3 AudioService/Application route hardened and CI-verified (E3); Gemini Live firmware adapter (PR #4) next; CoreS3 device validation (E4) not started

**Source-of-truth note:** `C0.2-provider-feasibility.md` contains the historical C0.2 research and execution record. Its appended T15–T17 execution section is the later evidence record; earlier planning tables are preserved as historical snapshots. `C1-entry-C0x-evidence-review.md` records the C1 entry assessment. The C0.1 voice interface design and C0 architecture ADR remain authoritative for architecture contracts.

## 2. Intended scope and product experience

- **User-visible service label:** Direct Cloud AI
- **Intended voice mode:** Native Real-Time Voice (first Gemini implementation)
- **Required modalities:** live microphone audio input and provider audio output; text/transcription events may be exposed as supported diagnostics/UI
- **Required behaviors:** continuous audio streaming, multi-turn context, automatic or explicitly selected VAD behavior, clean silence handling, interruption/cancellation, safe reconnect/expiry handling, bounded queues, and AudioService-owned playback/capture
- **Out of scope for this package:** full Local AI Gateway, multi-agent orchestration, provider marketplace, and full Pipeline Voice implementation. The architecture must not preclude Pipeline Voice as a separate first-class mode.
- **Known product constraints:**
  - Provider/model selection and voice-mode selection are separate dimensions.
  - Native Real-Time Voice and Pipeline Voice remain distinct first-class modes.
  - AudioService is the sole physical microphone reader and speaker writer. Provider code must not access codecs directly or create a second audio lifecycle.
  - The existing XiaoZhi path remains first-class, selectable and behaviorally preserved. Do not replace the existing Application or create a second Application/AudioService.
  - Preserve StackChan face/avatar, servo, display, Wi-Fi, wake/listen behavior, status UI and hardware abstractions.
  - The Direct Cloud AI implementation must use the common session/turn contracts and explicit AudioService route lease.
  - No long-lived provider key, service-account key, OAuth refresh credential or equivalent secret may be embedded in firmware, NVS, logs, crash output, screenshots or ordinary exports.
  - The minimal token issuer is a narrow credential service, not a media proxy and not the future Local AI Gateway.
  - No changes to frozen B2 or Pilot. No flashing until build, recovery and release checks are explicitly satisfied.
  - Apply PIVF incrementally while implementing the provider; do not turn PIVF review into a prerequisite project that delays firmware engineering.

## 3. Provider qualification

| Topic | Finding | Evidence/source | State | Risk/action |
|---|---|---|---|---|
| API/model availability | Desktop model enumeration returned `gemini-3.8-live` with `bidiGenerateContent` in supported generation methods. Gemini Live 1 (`gemini-live-1`) is a separate documented stable candidate. | C0.2 research and desktop test record | Verified for desktop enumeration; production selection open | Close T25; do not conflate API generations |
| API surface/version | Successful direct voice tests used `BidiGenerateContent` with API version `v1alpha`; token creation also used `v1alpha`. | T15.2 / C0.2 | Verified for tested desktop configuration | Confirm supported lifecycle and production status before lock |
| SDK/protocol | `google-genai` 3.9.0; Live WebSocket connection and audio event flow worked on macOS. SDK emitted experimental warnings for token creation/ephemeral-token support. | T05, T06, T15.x | Verified desktop; experimental warnings observed | Decide whether SDK is suitable for firmware/backend roles; firmware likely needs native ESP-IDF transport |
| Authentication/token | Desktop ephemeral token issuance worked; one-use constraint and model/audio configuration were supplied. | T05, T21, T15.x | Configured/partially verified desktop | Full token scope, expiry, renewal and device-issuer trust remain open |
| Credential lifecycle | Long-lived Gemini key was used only in the desktop development environment; it is not to be placed in firmware. | C0.2 security record | Documented | Build and secure a minimal issuer; verify no secret leakage |
| Privacy/security | Provider audio goes directly from device to Gemini after token issuance; issuer must not proxy media. Session resumption is an explicit privacy decision and must not be enabled implicitly. | C0.2 research and agreed architecture | Documented | Device identity/enrollment and session retention decision remain open |
| Rate limits/quotas | No meaningful device or production quota qualification recorded. | No qualifying test evidence | Unknown | Check selected model/API quotas and failure semantics |
| Cost/session limits | Desktop test was small; token/session lifetime and production limits not established. | C0.2 research | Documented/unknown | Verify model-specific cost, duration and expiry limits before release |
| Endpoint/region/TLS | macOS secure Live WebSocket connected. | T06, T15.x | Verified desktop only | CoreS3 TLS, certificate trust and device-time behavior untested |
| Device feasibility | No Gemini provider firmware runtime test on CoreS3. C1 AudioService route integration patch applies and compiles. | C1 CI run #52031159831 | Build evidence only (E3); device capability unknown | Complete AudioService semantic fixes, Gemini adapter, then device validation |

### 3.1 API/model candidates — do not conflate

| Candidate | API/protocol/authentication | Evidence | Decision |
|---|---|---|---|
| Gemini Developer API `gemini-live-1` | `v1beta` `POST /v1beta/auth_tokens` + `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained` with `Authorization: Token <ephemeral-token>` | GA (Dec 2026), Free & Paid tiers, official AI Studio API reference verified; 16 kHz PCM16 in / 24 kHz PCM16 out (native CoreS3 output rate) | **LOCKED (T25, 2026-12-27)** — authoritative C1 firmware & token issuer target |
| Gemini Developer API `gemini-3.8-live` | Legacy `BidiGenerateContent` Live WebSocket; SDK and ephemeral-token calls configured for `v1alpha` | Historical C0.2 desktop live microphone conversation and multi-turn proof | Superseded by `gemini-live-1` for C1 firmware; historical desktop evidence preserved |
| Backup A historical experiment | `gemini-2.5-flash-native-audio-preview-12-2025`, `v1beta` `BidiGenerateContent`, direct API key in WSS URL | Historical device firmware image inspection only; not a current C1 validation | Rejected; long-lived-key URL approach and StackChan personality modifications must not be ported |

The SDK warned that token creation/ephemeral-token support was experimental. Do not infer that `gemini-live-1`, `gemini-3.8-live`, Gemini Live Duplex 1, and the older preview model share endpoint, message schema, model IDs or credential rules.

## 4. Capability matrix

Evidence levels: E0 documentation/research; E1 API-level; E2 desktop execution; E3 firmware build/artifact; E4 target-device execution; E5 release/regression proof. A desktop result is never a device pass.

| Capability | Support | Verification state | Highest evidence | Desktop-verified facts | Device status / limitation |
|---|---|---|---|---|---|
| Native real-time session | Supported by tested candidate | Verified on desktop | E2 | Live session established using `gemini-3.8-live` / `BidiGenerateContent` | CoreS3 session not tested |
| Audio input | Supported | Verified on desktop | E2 | Mac mic PCM16 mono at 16 kHz; T14 and T15.2 used concurrent live capture | CoreS3 AudioService PCM route not runtime tested |
| Audio output | Supported | Partially verified | E2 | Provider returned audio; local playback worked | Raw response payload encoding/rate was not independently validated from provider metadata; device playback not tested |
| Text input/output | Supported | Verified on desktop | E2 | Input/output transcription and response text observed | Device UI/event mapping not implemented/verified |
| STT | Supported as Live input transcription | Partially verified | E2 | D2 recognized “Remember this number 427”; T15.1 recognized only “Gemini, this is the” | Recognition robustness/language behavior on CoreS3 unknown |
| Conversation inference | Supported | Verified on desktop | E2 | Contextual response about 427 and multi-turn conversation confirmed | Device session/context lifecycle untested |
| TTS / generated audio | Supported | Verified on desktop for audible output | E2 | Spoken response heard in successful desktop tests | CoreS3 playback path untested |
| Streaming input | Supported | Verified on desktop | E2 | T14: 249 captured/sent chunks, zero drops/warnings; T15.2 direct open-mic stream | No CoreS3 continuous uplink or queue evidence |
| Streaming output | Supported | Partially verified | E2 | Live audio response streamed to Mac playback | Playback quality/latency on CoreS3 unknown |
| VAD / turn detection | Supported by automatic activity detection | Partially verified | E2 | T15.1 observed activity start at 19.480 s, activity end at 21.600 s, second activity start at 21.920 s | Silence/false-turn behavior unresolved; device VAD ownership not decided |
| Session continuity / multi-turn | Supported | Verified for desktop objective with limitations | E2 | User confirmed successful T15.2 multi-turn conversation; T16 reuses this evidence | Echo/false-turn and unsolicited post-turn generation remain; device continuity untested |
| Interruption / cancellation | API may support interruption; client experiment incomplete | Not verified | E2 implementation/syntax only | T17 added generation/lock/cancellation lifecycle code; no completed acceptance run | No audible barge-in, provider event, stale-frame rejection or device cancellation proof |
| Reconnect / resumption | Unknown for selected configuration | Unknown | E0 | No qualifying desktop test | Not tested on CoreS3 |
| Audio formats / framing | Candidate input 16 kHz mono PCM16; output test path declared 24 kHz mono PCM16 | Partially verified | E2 | Desktop capture and local playback used these configured formats | Raw provider output format must be independently validated; device conversion/framing untested |
| Authentication / transport | Ephemeral token + WSS supported in tested configuration | Partially verified | E2 | Token issuance and desktop Live WSS session succeeded | CoreS3 TLS, certificate validation, time sync, enrollment and token delivery untested |
| Resource / operational limits | Unknown | Unknown | E0 | No relevant desktop metrics establish device resource limits | Heap, PSRAM, task stacks, CPU, queue occupancy, watchdog and long-run stability untested |
| Echo cancellation / AEC | Unknown | Unknown | E0 | T15.2 echo/false-turn behavior observed; user had no headphones | No verified AEC behavior or device acoustic-path measurement; resolve CoreS3 microphone/speaker/AEC design |

### 4.1 Mode readiness decision

- **Selected mode:** Native Real-Time Voice for the first Gemini implementation.
- **Readiness:** Conditional for desktop qualification; **Not Ready** for CoreS3 integration/release.
- **Required verified capabilities still missing:** device session establishment, CoreS3 WSS/TLS, trusted token delivery, AudioService route operation, correct audio formats, stable silence/turn behavior, interruption/cancellation, reconnect/expiry, device resource profile, and XiaoZhi regression.
- **Accepted desktop limitation:** T15.2 establishes the desktop multi-turn objective only. It does not clear echo/false-turn or unsolicited post-turn generation.
- **Pipeline Voice:** remains a separate first-class architecture mode but is not implemented or qualified by this package.

## 5. Architecture and adapter design

- **Common session lifecycle/event mapping:** use the C0.1 common VoiceSession/session contract; provider-specific events map to common session/turn events. Include stable session, turn, sequence and timestamp identity.
- **Provider transport/protocol boundary:** isolate Gemini message schema, WebSocket handshake, setup-complete, audio framing, VAD/interruption events, turn-complete, goAway/close and reconnect handling inside the Gemini adapter.
- **Authentication/token lifecycle:** use a minimal trusted issuer. Long-lived provider secret remains server-side. Device receives a short-lived, constrained, preferably one-use ephemeral token; token exists in RAM only and is never logged or persisted.
- **Audio format conversion:** provider adapter consumes/produces the C0.1 agreed PCM format through AudioService APIs. Conversion/resampling belongs outside time-critical codec operations; do not duplicate codec hardware conversion in the provider.
- **AudioService route lease and ownership:** AudioService remains sole physical mic reader/speaker writer. Acquire an exclusive route lease before capture/playback; release on close/failure. No provider codec task or second AudioService.
- **Queue/backpressure strategy:** bounded queues; nonblocking capture callback; explicit drop/backpressure counters; no unbounded task queues. Preserve frame sequence and monotonic timestamps.
- **Turn identity, event ordering and cancellation:** stale frames must be rejected by session/turn/generation identity. Cancellation invalidates queued output and waits for the in-flight codec-write boundary before acknowledgement. Provider turn completion must not be confused with session completion.
- **Error mapping/retry behavior:** map authentication, expiry, transport, protocol, quota, setup and provider errors into common errors; retries must not silently create a new logical turn or replay cancelled audio.
- **Shutdown and cleanup ordering:** stop capture; stop/await sender; cancel/await receiver; drain/cancel playback; invalidate session/turn; release route lease; leave XiaoZhi route selectable and clean.
- **UI/application-context updates:** marshal UI, display, face and servo updates through the existing Application/app context, not provider callbacks.
- **Security/logging controls:** redact token, authorization headers, key-bearing URLs, raw token responses and sensitive audio/transcript payloads. Safe diagnostics may include state, error class, session/turn IDs and queue counts.
- **Deviations from C0/C0.1:** none approved. Any change to route ownership, Native/Pipeline separation, session identity or XiaoZhi coexistence requires a separate architecture decision.

### 5.1 Current C1 source/integration state

- The existing C1 startup retains the existing Application and event loop. Qubito runtime attaches in `hal_bridge::start_xiaozhi_app()` after persisted service selection is loaded and before `app.Initialize()`; do not introduce a second Application.
- **PR #2 (`9761cc3`, merged into `qubito-c1-provider-framework`, CI run `#52057954928`):**
  - Hardened `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` against pinned `78/xiaozhi-esp32` `v2.5.2`: CoreS3 AEC capture tap via shared `AfeAudioEngine` (16 kHz mono 60 ms frames with raw fallback, restoring XiaoZhi `device_aec_enabled_` on release), native 24 kHz zero-resampling playback matching Gemini Live output (plus 16 kHz resampling path), dedicated 16-slot bounded `external_playback_queue_` with typed `ExternalAudioWriteResult`, decoupled capture/playback turn APIs (`StartExternalCapture`, `StopExternalCapture`, `CancelExternalPlayback`, `GetExternalAudioFormat`, `PopExternalCapturedPcm`), full closure of all three §12 lifecycle findings, and Core-1 task pinning (`opus_codec`, `audio_afe`).
  - Hardened `firmware/patches/xiaozhi-esp32-qubito-service-mode.patch`: added `Application::AcquireExternalAudioRoute`, `ReleaseExternalAudioRoute`, `IsExternalServiceMode`, and `SetExternalActionHandler`, while guarding `Idle`/`Listening`/`Speaking` and button/wake events in `external_service_mode_` so original StackChan avatar/face/emotions/motions work untouched without dereferencing XiaoZhi `protocol_`.
  - Added C0.1 `VoiceModeRouter` (`firmware/main/ai_service/voice_session_types.h`) and host CTest suite (`4/4` passing locally and in CI).
- **PR #3 (T25 & T28 lock):**
  - Locked T25 to `models/gemini-live-1` on `v1beta` (`POST /v1beta/auth_tokens` + `BidiGenerateContentConstrained`).
  - Implemented minimal auth-only token issuer (`services/token-issuer/server.py`, zero third-party deps, `Dockerfile`, unit tests, and desktop smoke test) supporting both local LAN (Mac / `superPi`) and Google Cloud Run without proxying audio.
- Persisted AI Service configuration is read by `StartConfiguredAIService()`. Direct Cloud AI firmware adapter (`GeminiLiveAdapter`, PR #4) is the immediate next step; until PR #4 lands, Direct Cloud AI fails closed with a non-intrusive on-screen alert.
- `XiaoZhiProvider` remains untouched and first-class. Original StackChan personalities, face/avatar, and servo motions remain untouched.
- Current evidence is E3 (CI build + unit tests). No runtime behavior has been validated on CoreS3 hardware yet.

## 6. Test applicability plan and complete historical mapping

The table below maps every historical T01–T39 identifier to PIVF v1.0. Historical status is preserved. Desktop evidence is explicitly scoped to desktop and is never presented as an E4 device pass.

| Historical ID | Historical test | PIVF mapping | Historical status at handoff | Evidence scope / required action |
|---|---|---|---|---|
| T01 | Python test environment | U-01, U-14 | Pass | Desktop environment only; record versions |
| T02 | Gemini API key validation | U-02, U-03, P-GEM-01 | Pass | Desktop REST/SDK key validation; does not validate device auth |
| T03 | Gemini model discovery | U-04, P-GEM-01 | Pass | Desktop/API enumeration; T25 remains open |
| T04 | SDK connectivity | U-02, P-GEM-02 | Pass | Desktop SDK connectivity only |
| T05 | Ephemeral token creation | U-02, P-GEM-03 | Pass for issuance | Desktop issuance demonstrated; token constraints not fully verified |
| T06 | Live WebSocket connection | RT-01, P-GEM-04 | Pass | Desktop WSS only |
| T07 | Mac microphone recording | RT-02 | Pass | Desktop capture setup only |
| T08 | Gemini-generated audio received | RT-03, VO-01 | Pass | Desktop payload received; raw payload format not independently validated |
| T09 | Local audio playback | RT-04, VO-01 | Pass | Desktop playback confirmed in earlier test; not device playback |
| T10 | Earlier microphone-to-Gemini test | RT-02, RT-05 | Pass | Finite pre-recorded mic capture sent in paced chunks; not continuous live capture |
| T11 | D2 recognition of 427 | RT-05, VO-01 | Pass | Desktop content-specific recognition |
| T12 | D2 contextual response about 427 | RT-07, VO-01 | Pass | Desktop contextual response |
| T13 | D2 turn completion | RT-05, RT-06 | Pass | Desktop recorded-audio turn |
| T14 | Concurrent live microphone streaming | RT-02, VO-05, RT-13 | Partial | Mac desktop: 24.80 s, 249 captured/sent, zero drops/warnings, one completed turn; distinct turns and explicit VAD evidence incomplete |
| T15.1 | VAD/silence diagnostic | RT-05, RT-06, RT-09 | Partial | Mac desktop: 439 captured/sent, zero drops/warnings, one turn, three activity fields; incomplete transcription and no second turn |
| T15.2 | Direct Real-Time Voice Conversation | RT-01, RT-02, RT-03, RT-07, VO-01, RT-09 | Pass for desktop multi-turn objective, with limitations | User-confirmed desktop multi-turn; echo/false-turn and unsolicited new generation after completed response remain unresolved |
| T16 | Multiple conversational turns | RT-07 | Pass by accepted reuse of T15.2; not independent | No separate run; do not repeat solely for a new test ID |
| T17 | Barge-in/interruption | RT-08, U-07, VO-04 | In Progress; no acceptance result | Syntax and implementation experiment only; no confirmed interruption event, audible barge-in or stale-frame acceptance |
| T18 | Session reconnect | RT-10, U-06 | Not Yet Tested | Desktop and device reconnect behavior required |
| T19 | Extended session (10–15 minutes) | RT-12, RT-14 | Not Yet Tested | No sustained-session evidence |
| T20 | Repeatability | RT-12, U-14 | Not Yet Tested | No repeatability series |
| T21 | Ephemeral-token constraints | U-02, U-10, P-GEM-03 | Partial | Desktop issuance/configuration; full scope and issuer/device trust not verified |
| T22 | Token expiration | U-03, P-GEM-03 | Not Yet Tested | Expiry/replacement behavior required |
| T23 | Session lifetime | RT-11, P-GEM-05 | Not Yet Tested | Model/API session duration and renewal behavior unknown |
| T24 | Failure handling | U-06, U-03, P-GEM-06 | Not Yet Tested | Invalid credentials, rejected setup, quota and server errors need coverage |
| T25 | API surface/model comparison and lock | U-04, P-GEM-01 | **Locked (2026-12-27)** | Locked to `models/gemini-live-1` (`v1beta` `POST /v1beta/auth_tokens` + `BidiGenerateContentConstrained`, `Authorization: Token <token>`, 16 kHz in / 24 kHz out); historical `gemini-3.8-live` desktop evidence preserved |
| T26 | CoreS3 WSS/TLS connection | RT-01, U-08, P-GEM-04 | Not Yet Tested | No CoreS3 Gemini connection yet (PR #4) |
| T27 | TLS certificate and device time | U-08, U-15, P-GEM-04 | Not Yet Tested | CoreS3 uses SNTP + `esp_crt_bundle_attach` (`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE`); live Gemini TLS validation pending (PR #4) |
| T28 | Secure device authentication | U-02, U-10, P-GEM-03 | **Issuer implemented & unit-tested; CoreS3 E4 pending** | Minimal auth-only `services/token-issuer/` (local LAN + Cloud Run `Dockerfile`, constant-time per-device bearer tokens, per-device rate limit, 12/12 unit tests); CoreS3 NVS credential boundary & E4 fetch pending in PR #4 |
| T29 | Microphone PCM capture through AudioService | U-08, RT-02 | Not Yet Tested | PR #2 (`9761cc3`) hardened CoreS3 AEC capture route (E3 build only); runtime capture proof pending |
| T30 | Continuous CoreS3 microphone uplink | U-09, RT-02, RT-13 | Not Yet Tested | Bounded queue, drop/latency and sustained device uplink evidence required |
| T31 | Gemini audio downlink parsing | RT-03, U-09, P-GEM-04 | Not Yet Tested | Device protocol parsing and raw format validation required |
| T32 | Speaker playback through AudioService | U-08, RT-04 | Not Yet Tested | PR #2 added native 24 kHz playback path + 16-slot external queue (E3 build only); audible CoreS3 playback required |
| T33 | Resource stability | U-09, U-14, RT-14 | Not Yet Tested | Heap, PSRAM, stack, CPU, queues and watchdog on CoreS3 |
| T34 | Hardware recovery | U-06, U-07, RT-10, RT-11 | Not Yet Tested | Disconnect, token expiry, reconnect and cleanup without reboot |
| T35 | XiaoZhi coexistence/selectability | U-12, U-13 | Not Yet Tested | PR #2 preserved XiaoZhi & StackChan avatar/motions in `external_service_mode_`; device runtime regression pending |
| T36 | Audio ownership | U-08, U-09 | Not Yet Tested | Route lease and sole-reader/writer behavior hardened in PR #2; device validation pending |
| T37 | Session cancellation/stale audio | U-07, RT-08, VO-04 | Not Yet Tested | Per-turn cancellation and output-task turn-ID validation implemented in PR #2; device proof pending |
| T38 | Long-run device stability | RT-12, RT-14, U-14 | Not Yet Tested | Repeated/extended CoreS3 sessions required |
| T39 | Existing StackChan regression | U-12, U-13, U-15 | Not Yet Tested | Display/face/servo/Wi-Fi/wake-word/XiaoZhi and recovery regression required |

### 6.1 Provider-specific test additions

| ID | Objective | Current status |
|---|---|---|
| P-GEM-01 | Lock exact Developer API model, API version, endpoint and compatibility matrix | **Locked (2026-12-27)** — `models/gemini-live-1` / `v1beta` `BidiGenerateContentConstrained` |
| P-GEM-02 | Verify SDK/native transport setup-complete and message schema | Desktop pass for historical SDK; `v1beta` smoke test added (`smoke_test_gemini_live.py`); CoreS3 firmware transport in PR #4 |
| P-GEM-03 | Verify ephemeral-token scope, single-use, expiry, issuer authorization, revocation/rotation and no-secret-leak behavior | **Issuer unit-tested (12/12)** in `services/token-issuer/test_server.py`; live expiry & CoreS3 RAM-only E4 verification pending |
| P-GEM-04 | Verify Gemini Live WebSocket handshake, TLS, protocol framing, setup-complete, close/goAway and reconnect | Desktop connection pass; CoreS3 not tested |
| P-GEM-05 | Verify model-specific session duration, session resumption and token renewal | Not Yet Tested |
| P-GEM-06 | Verify provider-specific errors, quota/rate-limit and retry behavior | Not Yet Tested |
| P-GEM-07 | Verify exact audio input/output payload formats and event ordering against protocol metadata | Partial; raw response payload format still needs independent validation |
| P-GEM-08 | Investigate echo/false-turn and unsolicited post-turn generation under controlled acoustic conditions | Open; T15.2 observations |

## 7. Test results and evidence index

| Test | Outcome | Evidence level | Evidence reference | Limitations |
|---|---|---|---|---|
| T01–T13 | Pass (historical desktop/API scope) | E1–E2 | `C0.2-provider-feasibility.md` original C0.2-A, D2 and ledger records | See per-test mapping above; not device evidence |
| T14 | Partial | E2 | `t14_live_mic.py`, `t14-gemini-response.wav` | 249 chunks, zero drops/warnings, 24.80 s, one combined turn; no explicit VAD start/end in output |
| T15.1 | Partial | E2 | `t15b_vad_silence.py`, `t15b-events.jsonl`, `t15b-gemini-response.wav` | 439 chunks, one turn, incomplete transcription; no second turn |
| T15.2 | Pass for desktop multi-turn objective, with limitations | E2 | `t15c_direct_voice.py`; later diagnostic `t15c_queue_diag.py` | User confirmed multi-turn; no durable T15.2 log/WAV filename or complete numeric summary recorded; echo/false-turn and unsolicited post-turn generation unresolved |
| T16 | Pass by reuse | E2 | T15.2 user-confirmed outcome | Not an independent run |
| T17 | In Progress | E2 implementation/syntax only | `t17_barge_in.py`; `python -m py_compile t17_barge_in.py` | No completed runtime acceptance or interruption metrics |
| T18–T25 | Not Yet Tested / partial / open as mapped | E0–E2 | C0.2 research and ledger | Desktop API success does not close expiry, lifetime, failure or API-lock decisions |
| T26–T39 | Not Yet Tested as device behavior | E3 build only for C1 AudioService patch | C1 CI run #52031159831 | A successful firmware build is not a CoreS3 runtime test |

**Evidence handling:** raw T15.x/T17 logs and WAV artifacts were not independently reopened during the C1 entry review. The exact files known from the terminal record are listed above. Where no output filename or numeric metric was recorded, the package says so explicitly rather than inventing one.

## 8. Known issues and risk disposition

| ID | Issue/risk | Impact | Evidence | Mitigation / next action | Release disposition |
|---|---|---|---|---|---|
| G-01 | T25 API/model/protocol generation not locked | Wrong endpoint/model/auth combination could make implementation incompatible | Official AI Studio `v1beta` docs verified; user-approved T25 lock (2026-12-27) | Locked to `models/gemini-live-1`, `v1beta` `/v1beta/auth_tokens`, `BidiGenerateContentConstrained`, `Authorization: Token <token>` | **Closed (T25 locked)** |
| G-02 | Ephemeral-token constraints not fully verified | Token could be over-scoped, reusable or expire unexpectedly | `services/token-issuer/test_server.py` (12/12 unit tests) verifies server-locked setup & `uses=1`; live expiry/rejection not yet run | Run live expiry & CoreS3 RAM-only verification (T22, T28 E4) | Open — live E1/E4 verification pending |
| G-03 | Device enrollment/auth method not selected | Unauthenticated issuer could mint usable provider tokens | `services/token-issuer/server.py` implements constant-time per-device bearer auth + per-device rate limit (local LAN & Cloud Run) | Implement dedicated CoreS3 NVS device-credential boundary (separate from `config_v2`) in PR #4 & verify E4 | Mitigated server-side; CoreS3 NVS & E4 pending |
| G-04 | CoreS3 WSS/TLS/time/certificate behavior unknown | Connection may fail or trust may be unsafe | CoreS3 SNTP & `esp_crt_bundle_attach` confirmed in firmware source; no live device WSS run | Verify TLS handshake, SNTP, cert trust and reconnect on CoreS3 (T26–T27, PR #4) | Blocker |
| G-05 | AudioService capture/playback route semantics need hardening | Competing paths, stale capture or playback, task spin or route leak | PR #2 (`9761cc3`, CI `#52057954928`) closed all three §12 findings + added CoreS3 AEC tap, 24 kHz native out, 16-slot external queue | Validate hardened route on physical CoreS3 hardware (T29–T32, T36–T37) | Mitigated at E3; E4 device validation pending |
| G-06 | Echo/false turns in open-mic desktop use | Unwanted turns and repeated prompts | T15.2 desktop (no headphones); PR #2 routed CoreS3 capture through shared `AfeAudioEngine` AEC tap | Validate CoreS3 AEC/acoustic path on physical device (T29, P-GEM-08) | Open product-quality issue |
| G-07 | Unsolicited new content generated after completed response during silence | Unprompted speech may be unacceptable | T15.2 observation on `gemini-3.8-live` | Re-check on locked `gemini-live-1` with CoreS3 AEC & event trace | Open product-quality issue |
| G-08 | T17 barge-in not accepted | User cannot rely on interruption/cancellation | PR #2 added output-task turn-ID & monotonic cancel generation checks; no device run yet | Complete controlled interruption & stale-frame E4 proof (T37) | Blocker if barge-in is claimed |
| G-09 | Raw output PCM format not independently validated | Wrong resampling/playback assumptions | `services/token-issuer/smoke_test_gemini_live.py` added to inspect raw `inlineData.mimeType` | Run desktop smoke test and verify raw MIME metadata in PR #4 CoreS3 downlink parser | Blocker for device audio integration |
| G-10 | Device resource/reconnect/long-run evidence absent | Runtime instability/watchdog or memory pressure | No E4 evidence | Measure heap, PSRAM, stacks, queues, CPU and watchdog on CoreS3 (T33–T34, T38) | Blocker |
| G-11 | XiaoZhi/device regression not tested | Existing StackChan behavior could regress | PR #2 guarded `external_service_mode_` without touching XiaoZhi or StackChan avatar/servos; E3 only | Run XiaoZhi & StackChan regression matrix on device (T35, T39) | Blocker |

## 9. Device and regression record

- **Latest hardened C1 firmware build commit:** `9761cc3` (PR #2 merged into `qubito-c1-provider-framework`; supersedes initial handoff baseline `8f7608e2`).
- **Latest CI:** run `#52057954928` — `Host unit tests (CMake / CTest)` **PASSED (4/4)** and `Apply pinned patches and build CoreS3 firmware` (clean ESP-IDF 6.1.1 CoreS3 build) **PASSED**.
- **Image size:** **3,824,224 bytes** (`0x3a5a60`).
- **Application partition:** `0x4f0000`; **26% free** (`0x14a5a0` bytes remaining) reported by build validation.
- **Project version:** 1.6.2.
- **Historical handoff build baseline:** `8f7608e2759eb54eaadf434ea0d80c4456fac5a4` (CI run `#52031159831`, 3,821,600 bytes, 26% free).
- **Build environment:** ESP-IDF 6.1.1 container; clean `esp32s3` build; all four pinned XiaoZhi patches applied in order.
- **Artifact SHA-256:** retrieve from the release CI artifact before release provenance is claimed.
- **CoreS3 device/hardware revision:** target is StackChan/CoreS3; no runtime device test has been performed for this C1 integration.
- **AudioService capture/playback evidence:** source inspection and clean compile only; no device capture/playback run.
- **Heap/PSRAM/task stack/CPU/queue/watchdog:** not measured on device.
- **Multi-turn and silence behavior:** desktop evidence only; known T15.2 anomalies remain.
- **Cancellation/interruption:** T17 desktop experiment not accepted; device not tested.
- **Reconnect/failure recovery:** not tested.
- **XiaoZhi selectable and regression results:** source scaffold preserves existing XiaoZhi adapter/path, but device selection/regression not tested.
- **Display/face/servo/Wi-Fi/wake-word regression:** not tested in this C1 build.
- **Flashing:** none. No C1 firmware has been flashed to Qubito.

## 10. Release record

- **Firmware artifact:** CI artifact from run #52031159831; retrieve and checksum before any release.
- **SHA-256:** not recorded in this handoff.
- **Source commit:** `8f7608e2759eb54eaadf434ea0d80c4456fac5a4`.
- **Build command/configuration:** clean ESP-IDF 6.1.1 CoreS3 build via `.github/workflows/qubito-c1-audio-service-build.yml`.
- **Build provenance:** successful CI run #52031159831; image size and partition margin recorded above.
- **Credential provisioning:** not yet implemented; no secrets belong in this repository or firmware artifact.
- **Setup/configuration:** Direct Cloud AI runtime provider is not yet implemented.
- **Recovery/rollback:** must be explicitly reviewed and verified before flashing.
- **Known limitations:** see §8 and §12.
- **Release acceptance exceptions:** none approved.

## 11. Completion decision

- **PIVF gates completed:** qualification and desktop/API evidence are partially established; device integration and release gates remain open.
- **Universal tests:** T01–T13 desktop/API results as mapped; device-level U-08–U-15 remain open.
- **Required capability tests:** desktop Native Real-Time Voice and multi-turn objective demonstrated with limitations; CoreS3, interruption, silence robustness, reconnect, resource and regression tests remain open.
- **Provider-specific tests:** API/model lock, issuer/token lifecycle, session lifetime, errors, raw audio format and device transport remain open or partial.
- **Release readiness:** **Not Ready**.
- **Open blockers:** T25 decision; T28 issuer/device auth; CoreS3 WSS/TLS; AudioService lifecycle hardening; verified CoreS3 audio/AEC path; Gemini adapter; cancellation; device resource/reconnect; XiaoZhi regression and recovery.
- **Accepted limitations:** desktop evidence can be reused only for its demonstrated scope. T15.2 multi-turn pass does not clear echo/false-turn or unsolicited generation anomalies.
- **Reviewer decision:** hand off to C1 implementation engineer; continue implementation on `qubito-c1-provider-framework`, preserve frozen baselines, and validate incrementally.

## 12. C1 Implementation Handoff Notes

### Green build baseline

The current known-green C1 build baseline is commit **`8f7608e2`** (`8f7608e2759eb54eaadf434ea0d80c4456fac5a4`), CI run **#52031159831**. All four pinned XiaoZhi patches applied, the clean ESP-IDF 6.1.1 CoreS3 build succeeded, and a firmware image was generated and validated:
- Image size: **3,821,600 bytes**.
- App partition: `0x4f0000`.
- Remaining partition space: **26%**.
- Project version: **1.6.2**.

This is a green compile/image baseline, not device-ready release evidence. Do not change or overwrite the baseline commit or claim runtime success from CI.

### AudioService lifecycle findings to fold into the next clean pass

The latest semantic review of `firmware/patches/xiaozhi-esp32-qubito-audio-route.patch` identified three required follow-ups. These are handoff findings, not edits made in this documentation update:

1. **Start/Stop capture-running event cleanup:** `Stop()` invalidates the external route but does not clear `AS_EVENT_EXTERNAL_AUDIO_CAPTURE_RUNNING`; `Start()` also does not guarantee that the bit is cleared. A stop/restart during an external capture turn can leave the input task waking repeatedly without a valid route. Clear/reset this event bit and external turn state consistently in both lifecycle transitions.
2. **Explicit capture-turn stop API:** the route API starts a capture turn but has no explicit operation to end that capture turn. `CancelExternalPlayback()` cancels speaker output only; it does not stop microphone capture or clear queued capture frames. Add a lease/session/turn-validated capture-turn end/cancel API that clears the running bit and queued capture data, with defined ordering for turn completion and barge-in.
3. **Output-task turn validation:** `AudioOutputTask` should validate the task's `turn_id` against the currently active external turn and cancellation state, in addition to route lease/session/playback generation, so stale-turn audio is rejected explicitly.

The next agent should inspect the exact current patch and pinned upstream v2.5.2 source, implement these changes in a clean, reviewable AudioService pass, then rerun the same clean CoreS3 CI. Do not assume these findings have already been fixed.

### Baseline preservation and flashing status

- **B2:** untouched; remains frozen as the validated known-good baseline.
- **Pilot:** untouched.
- **Backup A0:** untouched.
- **Backup A:** untouched; historical Gemini experiment image remains preserved and sensitive.
- **Device flashing:** none occurred. Qubito was not flashed as part of this work.
- The old Backup A direct API-key-in-WSS-URL approach and any old credential storage/logging behavior must not be reused.
- Continue only on `qubito-c1-provider-framework`. This work package does not authorize changes to B2, Pilot, Backup A0 or Backup A.

## 13. Next engineering sequence

1. Review the green build baseline and exact pinned AudioService patch/source.
2. Fix the three lifecycle findings in a new clean AudioService patch revision; build-check before further work.
3. Reconcile persisted Direct Cloud AI selection with actual provider runtime startup while retaining the existing Application and XiaoZhi lifecycle.
4. Complete common VoiceSession/VoiceMode and AudioService PCM route contracts required by C0.1.
5. Close T25 and T28 decisions: exact Gemini API/model/protocol and minimal trusted token issuer/device authentication.
6. Implement the Gemini Live provider adapter using the selected API and secure token flow.
7. Validate the CoreS3 audio path, including actual capture format, AEC/echo behavior, playback conversion, queue bounds and cancellation.
8. Execute only the missing/invalidated PIVF tests; do not repeat already accepted desktop tests without a specific reason.
9. Complete CoreS3 device, XiaoZhi regression, recovery and release evidence before any flash.

**Handoff principle:** the framework and desktop feasibility are sufficient to begin engineering. Keep PIVF as the verification discipline that accompanies implementation, not a reason to postpone the Gemini provider.

## 14. C1 Execution Log (Post-Handoff Updates)

### 2026-12-27 — PR #2 merged (`9761cc3`): AudioService & Application Hardening
- Closed all three §12 AudioService lifecycle findings (`Stop()`/`Start()` capture-running bit cleanup, explicit `StopExternalCapture()` turn-end API, and `AudioOutputTask` turn-ID + monotonic `external_cancelled_turn_id_` validation).
- Added CoreS3 AEC capture tap via shared `AfeAudioEngine` (16 kHz mono 60 ms frames, raw fallback, restoring XiaoZhi `device_aec_enabled_` on route release), native 24 kHz zero-resampling playback path, dedicated 16-slot `external_playback_queue_`, and Core-1 task pinning (`opus_codec`, `audio_afe`).
- Guarded `Application` `external_service_mode_` so original StackChan avatar/face/emotions/motions work untouched without dereferencing null XiaoZhi `protocol_`.
- Added C0.1 `VoiceModeRouter` + host CTest suite (`4/4` passing) and verified clean CoreS3 ESP-IDF 6.1.1 CI build (run `#52057954928`, 3,824,224 bytes, 26% free).

### 2026-12-27 — PR #3 merged (`79444dc`): T25 & T28 Lock + Minimal Auth-Only Token Issuer
- **T25 locked:** `models/gemini-live-1` on `v1beta` (`POST https://generativelanguage.googleapis.com/v1beta/auth_tokens` + `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained`, `Authorization: Token <ephemeral-token>`, 16 kHz PCM16 in / 24 kHz PCM16 out).
- **T28 locked & issuer implemented:** `services/token-issuer/` provides a stdlib-only Python 3.12 auth-only issuer (`server.py`), non-root `Dockerfile` (runs identically on local LAN host and Google Cloud Run), constant-time per-device bearer authentication, per-device sliding-window rate limiting, strict redaction-safe logging, `12/12` unit/HTTP tests (`test_server.py`), optional live desktop smoke test (`smoke_test_gemini_live.py`), and CI workflow (`.github/workflows/qubito-c1-token-issuer-test.yml`).

### 2026-12-27 — PR #4 merged (`54f1efa`): Initial CoreS3 Gemini Live Adapter & Isolated Credentials
- Added `firmware/main/ai_service/ai_service_credentials.{h,cpp}` (`qubito_cred` NVS namespace, completely separate from `config_v2`, rejecting `AIza*` long-lived Google API keys).
- Added zero-AST-alloc `gemini_live_protocol.{h,cpp}` and CoreS3 `GeminiLiveProvider` wired to the hardened `AudioService` PCM route and legal `Starting -> Activating -> Idle` service-mode transitions.
- Added password-masked device-token field in Setup UI (`ai_service_settings.cpp`).
- Post-merge CoreS3 CI run [#52064990662](https://github.com/Ele423/StackChan/actions/runs/52064990662) passed (`stack-chan.bin` SHA-256 `6e8b514ccdeccc4965dca96e80d76ccc4e7534782aafc6b9fa81e89af0c62fc4`, `25%` free in `0x4f0000`).

### 2026-12-27 — Step 5A Live Cloud Smoke Test (Desktop Workstation — Not a CI Job)
- **Execution environment:** Owner's local macOS workstation running `services/token-issuer/server.py` and `services/token-issuer/smoke_test_gemini_live.py` against live Google `v1beta` endpoints (2026-12-27; separate from GitHub Actions CI).
- **Observed raw results:**
  - `POST /v1beta/auth_tokens` minted a real 76-byte 1-use ephemeral token for `models/gemini-live-1` (`apiVersion=v1beta`, `uses=1`).
  - Direct WSS handshake to `BidiGenerateContentConstrained` using `Authorization: Token <redacted>` received `setupComplete`.
  - Live voice turn completed with `audio_chunks=12`, `audio_bytes=116162` (average ~202 ms per chunk at 24 kHz mono PCM16), `observed_mime_types=['audio/pcm;rate=24000']`, and verified output transcription.
- **Evidence boundary:** Closes raw output MIME/rate/chunking verification at desktop scope (E2). Does **not** constitute CoreS3 hardware validation (E4).

### 2026-12-28 — PR #5 (`qubito-c1-pr5-hardening`): Pre-Flash Hardening (Reviews 1–4 + PR #5 Reviews 1–3)
- **Implemented hardening:**
  - **Decoupled 3-actor downlink pipeline (`gemini_downlink_pipeline.{h,cpp}`):** `WebSocket::OnData` (4 KB `ssl_receive` stack) performs only a bounded PSRAM copy (`ManagedByteBuffer`, `512 KiB` / `16` frames / `64 KiB` max frame, 500 ms interruptible 10 ms-sliced wait -> explicit `"Audio stream lost"` stream-integrity failure + flush on overflow). Records `inbox_max_frame_bytes` **before** oversize rejection alongside `inbox_oversized_rejections`. Dedicated `gemini_downlink` task (Core 0, `8 KiB` provisional stack pending E4 HWM logs) streams one `<= 60 ms` PSRAM `ManagedPcmBuffer` at a time (no temporary vector-of-vectors split peak) into a bounded 12 s (`576,000 B`) PSRAM queue, waits (never drops) when full while keeping `AudioService` fed, and enforces a 2 s stalled-speaker watchdog (`"Audio playback stalled"`). `gemini_live` (`12 KiB` stack) remains dedicated to independent microphone uplink.
  - **Explicit PSRAM allocation & narrowed OOM failure boundary (`PR5-01`, `R2-02`, `PR5-R3-02`):** Raw inbox (`524,288 B`) and decoded PCM queue (`576,000 B`) use explicit `heap_caps_malloc(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` (`1,100,288 B` ~1.05 MiB provider-owned PSRAM) with deterministic, recoverable OOM stream failure on allocation failure. Upfront session check enforces a `1,536 KiB` free-PSRAM **admission headroom check** plus single-frame probe (not a static reservation). Single transient `<= 60 ms` (`<= 2,880 B`) handoff vector and `AudioService`'s 16-slot queue (`46,080 B`) rely on `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512` (`1,146,368 B` ~1.09 MiB combined audio path). **Narrowed OOM boundary (`PR5-R3-02`):** deterministic recoverable OOM handling covers the explicitly injected PSRAM allocations (`ManagedByteBuffer` raw inbox + `ManagedPcmBuffer` decoded queue). Standard-library and internal-heap allocations (`std::deque` control blocks `<= 512 B`, transient JSON/base64 decode strings, per-submit `std::vector<int16_t>` handoff, and WebSocket/TLS buffers) remain outside that recoverable guarantee; under `CONFIG_COMPILER_CXX_EXCEPTIONS=y`, internal-heap exhaustion throws `std::bad_alloc` -> `std::terminate` -> fail-stop abort/reboot (not silent corruption). Live E4 telemetry logs `heap_int`, `min_free_internal`, `psram`, `stack_live`, `stack_dl`, `maxf`, `ovf`, `cnd`, and `sinkf`.
  - **Cancellation & sink error precision:** 3-state `GeminiTurnCancellationTracker` opens native voice generation on **any** `serverContent.modelTurn` (even without audio chunks), never on `inputTranscription`; binds `AudioService` `turn_id` to immutable `frame.generation_id`; skips `CancelExternalPlayback` when `cancelled_gen == 0` (never latching `external_cancel_all_` mid-session); splits `kStaleSession` by `IsGenerationCancelled(frame.generation_id)` (quiet drop if cancelled, explicit `"Audio playback route closed"` failure if lease/session lost); converts `kUnsupportedFormat` to explicit `"Audio playback sink error"`; monitors `kEventDownlinkExited` in `runSessionTask` (`"Audio playback task stopped"`); and requires all 4 conditions (`turnComplete && inbox_empty && decoded_empty && AudioService::IsPlaybackIdle()`) before transitioning `Speaking -> Listening`.
  - **Fail-closed shutdown & task-exit publication order (`PR5-04`, `R2-03`, `PR5-R3-01`, `Claude §3.6`):** `SessionLifecycleGate` tracks both tasks; on downlink join timeout in `cleanup()`, latches `shutdown_faulted_`, retains route/pipeline, refuses restarts, and displays `"Audio stuck — please restart Qubito"`. Destructor fails closed by waiting until both tasks exit before destroying `session_events_` or member state. Across all five task-exit paths (`publishDownlinkExit` / `publishSessionExit`), the FreeRTOS event-group bit is published strictly **before** marking the lifecycle gate exited as the task's final access to provider state; `Mark*Exited()` calls `cv_.notify_all()` while holding `mutex_`; and `startListening()` uses a non-latching `WaitForIdle(1500)` wait on the gate.
  - **Transport/URL policy, SNTP gate, half-duplex toggle & orthogonal evidence:** Hard-pinned `v1beta` `BidiGenerateContentConstrained` WSS URL and `Authorization: Token ` header; plain `http://` issuer restricted strictly to RFC 1918 private IPv4 (rejecting public HTTP, `.local`, and loopback) with Setup UI warning; SNTP clock gate with 1 retry before TLS; runtime `setHalfDuplexMicMute(bool)` diagnostic toggle (default `false`); orthogonal `CapabilityEvidence` (`device_verified = false` until E4).
- **LAN Issuer Setup Note (`C-PR5-04`):** Because CoreS3 has no mDNS component and rejects hostnames/`.local`/loopback over plain HTTP, a local LAN `http://` token issuer must be entered in Setup UI as an RFC 1918 private IPv4 address (`10.x.y.z`, `172.16-31.x.y`, or `192.168.x.y`), or served over `https://`.
- **E4 Hardware Validation Checklist (Device-Only Wiring & Listening Notes — Claude Review 3 §5.2–§5.3):**
  - Verify live internal heap (`heap_int`, `min_free_internal`), PSRAM, `stack_live` (12 KiB), `stack_dl` (8 KiB provisional), and `maxf`/`ovf` single-frame size peaks during sustained replies.
  - Exercise device-only provider wiring paths not directly runnable on host: touch stop during an active reply, server `interrupted` barge-in, forced audio route loss, and user stop during a slow token-issuer HTTP call.
  - Listening note (§5.2): if a new model generation starts while ≤ 0.96 s of the previous generation is still queued in `AudioService`, a touch stop cancels the newer generation floor without clearing the older queued turn; evaluate on hardware whether audible tail occurs and whether cancelling the currently playing AudioService turn is warranted in a follow-up.
- **Provenance policy (avoiding self-referential commit/hash loops):**
  - To guarantee that no earlier commit's CI artifact or SHA-256 is carried forward into a newer head commit, the exact **final PR #5 head commit SHA**, matching **GitHub Actions CI run URL**, **Host CTest (7/7)** and **ESP-IDF 6.1.1 CoreS3 build** results, **`stack-chan.bin` binary SHA-256**, **artifact ID**, **ZIP digest**, and **expiry**, along with separately executed **local verification** (Ubuntu 24.04 dev container: standard CTest 7/7, ASan+UBSan 7/7, TSan on pipeline/protocol tests including notify-under-lock stress test, and `services/token-issuer` 12/12 Python unit tests), were recorded on the **PR #5 GitHub description** upon CI completion.

### 2026-12-28 — PR #5 Merged (`8aa7233`) & Recovery Checkpoint Completed
- **Merge & post-merge CI:** Squash-merged PR #5 (independently reviewed at `c607637a74ae74f63010a2cc8921ed526503d765`, approved in Review 4) into `qubito-c1-provider-framework` at commit **`8aa723360b4fc7509e91e80d1801a77060007c7d`**. Post-merge CI run [#52369685884](https://github.com/Ele423/StackChan/actions/runs/52369685884) passed: Host CTest `7/7`, ESP-IDF 6.1.1 CoreS3 build PASS, artifact `qubito-c1-cores3-firmware` ID `18082895262`, `stack-chan.bin` `3,883,632` bytes (`25%` free in `0x4f0000`), binary SHA-256 `63d2cb7a9cbaa839ef252f92c3e7fc81118f86cc822fa9e79ced07e3f2ac060a`, ELF SHA-256 `b3485585408282cae486a55780d67f0438c14136c8b071ba4dc399a0eb52fa19`.
- **Ops & recovery checkpoint (completed prior to first write):**
  - Permanently archived expiring B2 CI artifact ZIP (`17872566227`, SHA-256 `1615629edbd375f91ab24a81e731ee533ce92367568a0e98241158db947eff83`) and extracted frozen B2 `stack-chan.bin` (`3,817,536` bytes, SHA-256 `10aa7140fd7c93f2516d75c0cb6f5981b3e0cdc110811e8626e221ff8b7cc6df`) offline before `2027-01-08 21:02:30 UTC` expiry.
  - Verified checksum of existing pre-B2 full-flash backup (`02808c60960935e0ce249073097a4299a24bcaeeba2e6efdb3e11989fd18ef1c`). *Evidence boundary:* backup file presence and SHA-256 are **verified**; full-flash restore on physical hardware is **not verified** by design (to avoid wiping a known-good unit).
  - Read-only USB inspection verified the live CoreS3 partition table (`otadata` `0xd000` 8 KiB, `ota_0` `0x20000` `0x4f0000`, `ota_1` `0x510000` `0x4f0000`) and confirmed byte-exact readback match of `ota_1` against frozen B2 (`10aa7140...`).
  - Executed owner-approved phased single-slot deployment:
    - **Phase 1 (live rollback proof):** switched `otadata` to `ota_1` (`seq=2`, CRC `0x55f63774`) via ESP-IDF v6.1.1 `otatool.py` v2.0 and verified live frozen B2 boot from `0x510000` (`Compile time: Dec 25 2026 20:56:19`, ELF `757eec46e...`). Note: `otatool.py` does not set `ESP_OTA_IMG_PENDING_VERIFY`, so recovery relies strictly on explicit manual USB rollback (`otatool.py switch_ota_partition --slot 1`), not ESP-IDF automatic application rollback.
    - **Phase 2 (single-slot write + dual readback):** wrote C1 `8aa7233` exclusively to inactive `ota_0` (`0x20000..0x3d4fff`) and read-back verified both `ota_0` (`63d2cb7a...`) and untouched frozen B2 in `ota_1` (`10aa7140...`). *(Note: upstream ESP-IDF v6.1.1 `otatool.py write_ota_partition` raises a Python `TypeError` on `--input` before writing; single-address `esptool write-flash 0x20000` was used after explicit owner approval.)*
    - **Phase 3 (activate & boot C1):** switched `otadata` to `ota_0` (`seq=3`, CRC `0xed4a5011`) and verified live boot from `0x20000` (`Compile time: Dec 28 2026 19:37:05`, ELF `b34855854...`).

### 2026-12-28 — First CoreS3 E4 Hardware Validation of `8aa7233` (Partial — Blocked Before Gemini Live Session)
- **Stage 1 — Existing XiaoZhi & Original StackChan Regression: PASS**
  - Verified on physical CoreS3: face/avatar rendering, idle personality and servo motion behavior, Wi-Fi connectivity, Setup UI (including password-masked Device Auth Token field, `https://issuer-host` placeholder, `Managed by issuer (gemini-live-1)` hint, and RFC 1918 LAN HTTP warning on save), and existing XiaoZhi voice conversation.
- **Stage 2 — Gemini Live E4 Partial Findings (4 Consecutive Sessions):**
  - **What the four hardware sessions establish (supporting subsystems & fail-closed recovery ONLY):**
    1. **LAN Token Issuer security & minting:** Private-LAN-bound `services/token-issuer/server.py` returned `HTTP 200` on `/healthz`, `HTTP 401` on missing/wrong bearer tokens with zero credentials in logs, and `HTTP 200 outcome=issued` (`models/gemini-live-1`, `v1beta`, `in=16000Hz`, `out=24000Hz`) for 4/4 authenticated CoreS3 requests.
    2. **Device touch activation & lifecycle state transitions:** Touching the avatar triggered `State: idle -> connecting`, Wi-Fi power-save switch (`PERFORMANCE` -> `LOW_POWER` on cleanup), SNTP time synchronization, and clean return `connecting -> idle`.
    3. **CoreS3 AFE/AEC & AudioService route lease:** `AfeAudioEngine` initialized full-duplex `AEC(FD_LOW_COST, NLP_VERY_AGGRESSIVE) + VAD(WebRTC)` and `AudioService` acquired and cleanly released exclusive routes (`lease=1..4`, `cap=16000Hz/60ms/aec=1, out_native=24000Hz, half_duplex=0`).
    4. **PSRAM admission headroom:** Observed **`7,965,236` bytes (~7.60 MiB) free PSRAM** post-AFE.
    5. **Fail-closed recovery on task-creation failure (4/4):** Each attempt failed gracefully at `E GeminiLive: Failed to create gemini_downlink task` (`Alert [warning] Gemini Live: Low memory starting audio`), released its audio route lease and PSRAM pool, and returned cleanly to `idle` (`free sram` restored to `~27–28.8 KiB`) with zero crash, zero hang, and zero memory leak.
  - **Immediate root cause identified from live telemetry:**
    - `AfeAudioEngine: After AFE create: free=10843 min=4748 largest=7680`
    - With `gemini_live` (`12,288 B` internal-SRAM stack; measured `stack_live` HWM `8,724–9,204 B` free) already allocated in internal SRAM, the largest contiguous internal SRAM block post-AFE was **`7,680 B`** — smaller than `gemini_downlink`'s `8,192 B` internal-SRAM stack request (`xTaskCreatePinnedToCore` failed).
  - **What is NOT established (remains open / unverified on CoreS3 hardware):**
    - The four sessions do **not** establish a successful Gemini Live session. Direct Gemini TLS/WSS handshake (`post_tls`), `setupComplete`, `LISTENING` state, microphone uplink streaming, 24 kHz audio playback, `stack_dl` HWM, touch-stop during playback, server `interrupted` barge-in, forced mid-session route/network loss, slow token-mint stop, and sustained audio queue telemetry all remain **unverified on CoreS3 hardware**.
    - **Release readiness remains `Not Ready`**; all `VoiceCapabilityMatrix` `device_verified` flags remain `false`.

### 2026-12-28 — PR #6 (`qubito-c1-pr6-psram-task-stacks`, Pending Review — Do Not Flash)
- **Surgical fix:** Moves **only** the `gemini_live` (`12 KiB`) and `gemini_downlink` (`8 KiB`) task stacks to external PSRAM using `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` paired strictly with `vTaskDeleteWithCaps(...)`. Explicitly enables `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM=y` in `firmware/sdkconfig.defaults` and enforces compile-time `#if` guards for `CONFIG_SPIRAM` and `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM` in `gemini_live_provider.cpp` (the decisive compile-time proof that the application target saw both options enabled, independent of any bootloader subproject Kconfig notices). Display, motion, personality, Setup UI, and XiaoZhi code remain completely untouched.
- **ESP-IDF 6.1.1 Cache-Disabled Audit (Direct, Transitive, and Concurrent Operations):**
  - *Direct & transitive calls inside `gemini_live` and `gemini_downlink`:* Audited all call paths; neither task invokes `nvs_set_*`, `nvs_commit`, `nvs_erase_*`, `Settings(..., true)`, `esp_partition_write`, `esp_partition_erase`, `esp_ota_*`, or `spi_flash_*`. Device credentials are read once from NVS during `initialize()` on the main task. `Board::SetPowerSaveLevel()` calls `esp_wifi_set_ps()` (Wi-Fi NVS storage is disabled). mbedTLS reads the embedded root CA bundle via standard cached flash reads (cache remains enabled).
  - *Maintenance assumption — AFE start-up & no `model` partition (Claude Review 1 §3.2):* On `gemini_live`, `AcquireExternalAudioRoute()` → `AfeAudioEngine::Initialize()` calls `esp_srmodel_init("model")` when no model list is passed in. In `esp-sr`, that function calls `esp_partition_mmap()` → cache-disabling `esp_mmu_map()` **only** if a partition labeled `model` exists. Today `firmware/partitions.csv` has **no `model` partition** and wake word is disabled (`detector: none` in `run9.log`), so `esp_partition_find_first()` returns `NULL` and nothing is mapped. **Maintenance requirement:** if a `model` partition or any WakeNet/VADNet flash-mapped model is ever added, models must be loaded on an internal-stack task at boot and passed in, or `AcquireExternalAudioRoute()` must be moved off the PSRAM-stack task.
  - *Concurrent system operations that disable flash cache:* On ESP32-S3 under ESP-IDF 6.1.1, `spi_flash_disable_interrupts_caches_and_other_cpu()` stalls the peer core inside an IRAM-resident IPC handler running on an **internal-RAM stack** before disabling cache (flushing Xtensa register windows while cache is still enabled), so neither PSRAM-stack task executes while flash cache is disabled. Potential concurrent NVS writers elsewhere in firmware (`hal_ble.cpp`, `hal_ws_avatar.cpp`, `stackchan.cc` MCP brightness/volume) are inactive during standard Direct Cloud AI voice sessions; Setup UI / servo calibration cannot run concurrently with an active voice session; `esp_ota_mark_app_valid_cancel_rollback()` runs once at boot prior to `start_xiaozhi_app()`; and SNTP sync writes only the external PCF8563 RTC over I2C, not NVS. StackChan's own HAL (`hal_imu.cpp`, `hal_head_touch.cpp`) already runs two permanent PSRAM-stack tasks (`xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM)`) under the same runtime. *Residual ESP32-S3 note:* overlapping flash writes with hardware-accelerated mbedTLS DMA (`esp_cache_msync`) under `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` is a known platform-level constraint independent of task stack placement; concurrent BLE/local-WS NVS writes during active TLS sessions remain out of scope for C1.
- **API Pairing, ESP-IDF #19559 Mitigation & Wall-Clock Reap Timing (Claude Review 1 §3.1):**
  - `gemini_downlink` exits `runDownlinkTask()` (destroying all stack locals), runs `publishDownlinkExit()`, and parks in `vTaskSuspend(nullptr)`. `gemini_live` joins the gate and synchronously reaps `gemini_downlink` via `WaitAndReapSuspendedCapsTask(..., EspSleepMs, 200, 10, EspNowMs)` → peer `vTaskDeleteWithCaps(downlink_handle)` strictly after `eTaskGetState(downlink_handle) == eSuspended` (using whole-tick `10 ms` polling safe at default `CONFIG_FREERTOS_HZ=100` plus wall-clock `EspNowMs` deadline tracking, and avoiding ESP-IDF #19559's self-delete helper-task allocation under low internal SRAM; if suspend wait times out, latches `shutdown_faulted_` fail-closed without unsafe deletion).
  - `gemini_live` exits `runSessionTask()` (after downlink, WebSocket/TLS, audio route, and PSRAM pool are freed and ~27 KiB internal SRAM is restored), calls `publishSessionExit()` as final access to `this`, and calls `vTaskDeleteWithCaps(nullptr)`.
- **Diagnostics & Telemetry:**
  - Adds `largest_int` and `largest_psram` to `init`, `pre_session_task`, `pre_downlink_task`, `post_tls`, `session_start`, `session_tick`, `session_end`, and `session_end_timeout` logs.
  - Verifies stack placement at runtime via `esp_ptr_external_ram(&stack_probe)` at entry of both `gemini_live` and `gemini_downlink`.
  - Classifies failed task creations (`ClassifyTaskCreateFailure`: `psram_stack_exhausted`, `internal_stack_exhausted`, `internal_tcb_exhausted`, `unknown_or_fragmentation`) alongside raw FreeRTOS `BaseType_t` return code and `sizeof(StaticTask_t)`.
- **Authorization & Flash Status:** PR #6 was reviewed independently (Reviews 1–2) and approved for merge prior to hardware validation below.

### 2026-12-28 — PR #6 Merged (`3027e0c`) & Second CoreS3 E4 Hardware Validation (First Live Two-Turn Voice Session + 4 Hardware Findings)
- **Merge, post-merge CI & single-slot deployment:**
  - Squash-merged PR #6 into `qubito-c1-provider-framework` at commit **`3027e0c`** (`stack-chan.bin` `3,886,512` bytes, SHA-256 `a6ae90f4ffb991112b473ff312798dc4f405462458e885741686395a45b2b157`).
  - Deployed exclusively to inactive `ota_0` (`0x20000`) after parking on frozen B2 (`ota_1`, `seq=4`, CRC `0x709d68a8`) and confirming live B2 boot, dual-readback verifying both `ota_0` (`a6ae90f4...`) and untouched frozen B2 in `ota_1` (`10aa7140...`), and activating `ota_0` (`seq=5`, CRC `0xc8210fcd`).
- **What `3027e0c` CoreS3 E4 Hardware Validation Established:**
  1. **PSRAM task stacks proven on hardware (`psram_stack=1`):** Both `gemini_live` (`12 KiB`, HWM **`8,244 B` free** / `4,044 B` peak used) and `gemini_downlink` (`8 KiB`, HWM **`6,024 B` free** / `2,168 B` peak used) allocated cleanly in external PSRAM, clearing the `8aa7233` internal SRAM fragmentation blocker.
  2. **Direct CoreS3 TLS/WSS handshake & `setupComplete`:** Connected directly to pinned `v1beta` `BidiGenerateContentConstrained` (`models/gemini-live-1`) using a 1-use ephemeral token minted by the local LAN issuer; `post_tls` internal SRAM measured `15,819 B (min=14,852, largest=7,680)`.
  3. **First live two-turn Gemini voice conversation on CoreS3 (~30 s):**
     - Observed raw provider output audio metadata on hardware (**closes G-09 on CoreS3**): `mimeType=audio/pcm;rate=24000`, `rate=24000Hz`, first chunk `samples=1920` (80 ms).
     - Sustained 2 live voice turns with zero drops, zero overflows, and zero playback stalls: `up=500(mute=0,fail=0)`, `cap_drop=0`, `dn_rx=30(sub=113,sup=0,cnd=0,badfmt=0)`, `inbox_pk=86,062 B (maxf=28,391 B, ovf=0, drop=0)`, `dec_pk=115,200 B (retry=4, stall=0, loss=0, sinkf=0)`, `turns=2`.
     - Active conversation memory remained steady: internal SRAM `21,411–23,163 B (min=12,168, largest=7,680)`, PSRAM `~7.49 MiB` (`7,850,720 B`) free.
  4. **Clean `WithCaps` lifecycle across repeated sessions:** Zero panics and zero `vTaskDeleteWithCaps(nullptr)` aborts across 10+ consecutive sessions; idle internal SRAM held steady at `27.8–28.2 KiB` for 3 minutes post-session.
- **4 Concrete Hardware Issues Discovered on `3027e0c` (Blocking Release Readiness):**
  1. **Mid-session `esp-aes` DMA internal SRAM exhaustion:** Observed `E esp-aes: Failed to allocate memory` -> `esp-tls-mbedtls: write error :-0x0084` -> `EspSsl: SSL send failed: ret=-132, errno=11`. With `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` (TLS buffers in PSRAM), ESP32-S3 hardware AES DMA allocates temporary internal `MALLOC_CAP_DMA` bounce buffers that fail under CoreS3's `7,680 B` largest contiguous internal SRAM block.
  2. **Touch-to-wake handshake self-cancellation (`bits=0x8`/`0x28` = `kEventStopRequested`):** Cold token+TLS+setup connect takes ~3–4 s (> StackChan's 2 s touch debounce), and `kToggleChat` previously invoked `stopListening()` even while `connecting` (or immediately after entering `listening`), silently cancelling the handshake on retry taps.
  3. **Silent drops to `idle` & weak ready cues:** `Application::HandleStateChangedEvent()` cleared `"Connecting..."` immediately via `SetChatMessage("system", "")`; unexpected remote disconnects returned to `idle` with zero user-facing explanation.
  4. **Intermittent voice breaking during 24 kHz playback:** Zero turn-start jitter prebuffer (80 ms first chunk ahead of bursty ~28 KB frames) and `gemini_live`/`gemini_downlink` running at FreeRTOS priority `4` (tied with unpinned `audio_output` priority `4`).
- **What Remains Unverified on CoreS3 Hardware:** Sustained multi-minute stability without `esp-aes` DMA failures, smooth prebuffered playback under priority tuning, deterministic touch-to-wake & idle notices, audible barge-in/interruption (`T37`), forced mid-session route/network loss (`T34`), and post-PR #7 XiaoZhi regression (`T35`/`T39`). **Release readiness remains `Not Ready`**; all `VoiceCapabilityMatrix` `device_verified` flags remain `false`.

### 2026-12-28 — PR #7 (`qubito-c1-pr7-stability-ux`, Pending Review — Do Not Flash)
- **Scope (4 surgical hardware-driven fixes; source edits isolated to Gemini provider/pipeline/tests/CI with zero edits to `application.cc`, `stackchan_display.cc`, `audio_service.cc`, or XiaoZhi/StackChan personality code):**
  1. **Disable hardware AES/GCM DMA under PSRAM mbedTLS (firmware-wide `sdkconfig`):** Sets `CONFIG_MBEDTLS_HARDWARE_AES=n` and `CONFIG_MBEDTLS_HARDWARE_GCM=n` in `firmware/sdkconfig.defaults`, adds a compile-time `#error` guard in `gemini_live_provider.cpp`, and asserts `# CONFIG_MBEDTLS_HARDWARE_AES is not set` in the generated CoreS3 CI `sdkconfig` so TLS uses software AES directly on PSRAM buffers without allocating internal `MALLOC_CAP_DMA` bounce buffers. *Firmware-wide scope note (Claude Review 1 §4 Q4):* Because `sdkconfig.defaults` applies firmware-wide, XiaoZhi mode's TLS and MQTT+UDP audio AES encryption also run in software; the post-merge E4 run must include a live XiaoZhi voice regression check and verify zero `esp-aes` / `esp-sha` allocation errors.
  2. **Smooth 24 kHz playback & generation-aware completion (`PR7-01`):** Adds a turn-start jitter prebuffer (`4 x 60 ms = 240 ms`, `300 ms` max hold cap, immediate flush on same-generation `turnComplete`, newer generation, capacity pressure, or barge-in) in `GeminiDownlinkPipeline`; makes `SetTurnCompletePending(bool, generation_id)` generation-scoped across `ShouldHoldForPrebufferLocked`, `FlushGeneration`, and `IsReplyPlaybackFinished` (closing both the cancelled-generation prebuffer leak and the cross-generation C3-01 early `Speaking -> Listening` variant); lowers `gemini_live` and `gemini_downlink` task priorities from `4 -> 3` so untouched `AudioService` `audio_output` (priority `4`) can always preempt network/decode work; and adds `tx_max` (max uplink send ms), `dec_max` (max downlink JSON/base64 parse us), and `prebuf` release counters to session telemetry.
  3. **Deterministic touch-to-wake & explicit ready/ended feedback (`PR7-02`):** Extracts host-testable `EvaluateToggleChatAction` (ignores `kToggleChat` while `connecting` and during a `1200 ms` post-`listening` grace window, while keeping `Speaking -> kAbortSpeaking` immediate) and `ClassifySessionEndReason` (tracks server `setupComplete` distinctly from local `StartExternalCapture` failure `phase=post-setup, cause=capture_start_failed`, logs explicit `phase`/`cause`, and shows plain-ASCII idle notices for unexpected remote disconnects, `goAway`, Wi-Fi loss, capture failure, or stream failures while leaving intentional user stops clean). Uses nested `app_->Schedule` (`scheduleDeviceStateWithCaption`) so `"Connecting..."`, `"Listening..."`, and unexpected-disconnect idle notices render strictly after `HandleStateChangedEvent()` without modifying `application.cc` or `stackchan_display.cc`.
  4. **Verification boundary:** Host unit tests (Section 18 `18a`-`18h` in `gemini_downlink_pipeline_test.cpp` under CTest, ASan+UBSan, and 5x TSan), token-issuer unit tests (`12/12`), and ESP-IDF v6.1.1 CoreS3 CI build validate logic, concurrency, and target compilation only. Physical CoreS3 E4 re-validation of PR #7 (including live XiaoZhi regression) remains pending independent review and explicit flashing approval; frozen B2 remains preserved in `ota_1` (`0x510000`).


