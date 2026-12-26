# Provider Integration & Validation Framework (PIVF) v1.0

**Status:** C1 framework baseline  
**Version:** 1.0  
**Branch:** `qubito-c1-provider-framework`  
**Derived from:** C0 voice architecture, C0.1 voice-interface design, C0.2 feasibility work, and the C1 entry evidence review  
**First reference implementation:** Gemini Live on Qubito StackChan  
**Protected baselines:** B2 remains frozen; Pilot remains untouched

---

## 1. Purpose

PIVF defines a repeatable way to qualify, integrate, validate, and release an AI voice provider on Qubito StackChan.

It is intended to be reused for Gemini (C1), OpenAI Realtime (C2), and a third provider (C3), without assuming that providers expose the same APIs, authentication methods, voice capabilities, transport protocols, or session behavior.

PIVF is an engineering workflow and evidence standard. It is not a provider SDK, a runtime router, a firmware implementation, or the Qubito Gateway.

### 1.1 Framework outcomes

For every provider integration, PIVF produces:

1. A provider qualification record.
2. A capability matrix tied to a specific provider, model, API surface/version, configuration, and date.
3. An adapter and integration design that conforms to the accepted Qubito architecture.
4. A staged test plan selected from the reusable catalogue.
5. Traceable results with evidence, environment, limitations, and retest rationale.
6. A release and recovery record.
7. An architecture status review identifying impacts on later providers and the Qubito roadmap.

### 1.2 Non-goals

PIVF does not:
- Require every provider to support every voice capability.
- Treat a provider's marketing or API documentation as runtime verification.
- Force every provider through the same transport or authentication implementation.
- Require a provider to implement both Native Real-Time Voice and Pipeline Voice if only one is in the intended product scope.
- Replace the accepted C0/C0.1 architecture contracts.
- Turn StackChan into a multi-agent orchestrator.
- Implement the Local AI Gateway; that remains Phase D.
- Require rerunning valid C0.x tests merely to populate a new framework.

---

## 2. Normative architecture constraints

Every provider integration must preserve these accepted C0/C0.1 decisions unless a separately reviewed architecture change explicitly supersedes them.

1. **Two first-class voice modes:** Native Real-Time Voice and Pipeline Voice remain distinct, provider-independent execution modes.
2. **Separate selection dimensions:** provider/model selection and voice-mode selection are independent configuration choices.
3. **Common session contract:** providers map their lifecycle, turns, events, errors, and cancellation behavior to the common Qubito session contract.
4. **Adapter boundary:** provider-specific transport, authentication, protocol messages, payloads, and event semantics remain behind provider adapters.
5. **AudioService ownership:** AudioService remains the sole physical microphone reader and speaker writer.
6. **Exclusive route ownership:** a voice session obtains and releases the defined audio route lease; providers must not create a competing hardware audio path.
7. **Bounded real-time path:** capture callbacks remain bounded and nonblocking; queues are finite; conversion and provider networking stay outside codec-critical operations.
8. **Playback and cancellation:** provider output is submitted through AudioService. Cancellation invalidates queued/stale turn audio and respects the in-flight codec-write boundary.
9. **Application-context UI:** display, face, servo, and application-state changes are marshalled through the established application context, not performed directly in provider callbacks.
10. **XiaoZhi preservation:** the existing XiaoZhi service remains first-class and selectable. Direct Cloud AI is added alongside it, not by replacing or rewriting it.
11. **Single active endpoint service:** StackChan runs one active AI Service/session at a time. Multi-provider and multi-agent orchestration belongs to the future Qubito Gateway.
12. **Secret handling:** long-lived provider secrets must not be embedded in firmware, committed to source, or emitted in logs.

A provider integration that cannot meet one of these constraints must stop at the relevant gate and record the deviation for architecture review. A prototype workaround is not permission to bypass the contract.

---

## 3. Classification model

Every requirement, capability, and test is assigned one primary classification.

| Classification | Meaning | Application rule |
|---|---|---|
| **Universal (U)** | Required for every provider integration | Must pass for every provider release, unless explicitly marked Not Applicable with rationale |
| **Capability-dependent (C)** | Required only when a provider claims/supports the capability or the selected product mode requires it | Select based on the capability matrix and intended product acceptance |
| **Provider-specific (P)** | Required because of a particular API, model, protocol, authentication, or operational behavior | Define during qualification; retain provider-specific evidence and rationale |

A test may have supporting subchecks from more than one class, but it must have one primary classification in the test plan.

### 3.1 Applicability rules

- A provider is not failed for a capability it does not offer unless that capability is an explicit product requirement.
- Unsupported capabilities must be recorded as Unsupported, not silently simulated, substituted, or described as verified.
- A capability needed by the chosen Qubito experience is mandatory even if it is not universally available across providers.
- A capability-dependent test may be marked Not Applicable only when the provider capability is genuinely absent and the product scope accepts that absence.
- Provider-specific tests are added without weakening or removing universal tests.

---

## 4. Capability model and verification states

Capability records are scoped to an exact configuration:

**Provider + model + API surface/version + SDK/protocol version + region/endpoint + authentication mode + adapter revision + test environment.**

Do not generalize a result to all models or API generations from the same provider.

### 4.1 Required capability dimensions

| Capability | What must be established |
|---|---|
| Native real-time session | Whether the provider exposes a session-oriented native audio conversation path |
| Audio input | Supported input modalities, encodings, sample rates, channels, framing, and size limits |
| Audio output | Supported output modalities, encodings, sample rates, channels, framing, and streaming behavior |
| Text input/output | Whether text can be sent/received, including mixed text/audio sessions |
| Pipeline components | Availability and compatibility of STT, conversation inference, and TTS components |
| Streaming input/output | Whether input and output can be streamed incrementally; buffering and flow-control requirements |
| VAD / turn detection | Server/client responsibility, activity events, silence handling, turn-completion semantics |
| Session continuity | Context retention, turn identity, session lifetime, and continuity constraints |
| Interruption / cancellation | Supported interruption operation, cancellation acknowledgement, and behavior of in-flight output |
| Reconnection | Session resumption or new-session behavior after transport loss |
| Transport | WebSocket, HTTPS, other transport, TLS requirements, endpoint/region constraints |
| Authentication | API key, ephemeral token, OAuth, service account, or other credential lifecycle |
| Resource/operational limits | Rate limits, quotas, concurrency, payload limits, session duration, cost, and service availability |

### 4.2 Capability verification states

Each capability receives exactly one state:

- **Unknown:** not researched or evidence is insufficient.
- **Documented:** supported by authoritative provider documentation for the exact model/API scope.
- **Configured:** credentials, endpoint, SDK/protocol, and local configuration are in place; no successful functional proof yet.
- **Verified:** demonstrated by a recorded test at a stated evidence level and environment.

A capability may have separate evidence at different levels. For example, desktop-verified does not mean device-verified. Record the level rather than creating an ambiguous global Verified flag.

### 4.3 Voice-mode readiness

**Native Real-Time Voice** is ready only when the selected configuration has verified:
- A usable native session and authentication/transport path.
- Required audio input and output.
- Compatible audio formats or a tested conversion path.
- Required turn/session behavior for the product experience.
- A conforming adapter and AudioService integration.

**Pipeline Voice** is ready only when all required stages are available and verified:
- Audio capture and STT.
- Conversation inference and context handling.
- TTS and AudioService playback.
- Compatible formats, lifecycle, errors, and cancellation behavior for the chosen composition.

Do not infer complete native voice from audio input alone, or complete pipeline voice from the existence of separate STT/LLM/TTS products.

Auto selection may choose only a complete, configured, verified path under the accepted C0 rules. Explicit mode selection must fail clearly if that mode is incomplete; no silent mode or service fallback is permitted.

---

## 5. Evidence model

Every result must identify what was actually demonstrated. Evidence levels are cumulative only when each level is independently satisfied.

| Level | Name | What it proves | What it does not prove |
|---|---|---|---|
| E0 | Documentation / design | Provider documentation, architecture, protocol and security analysis | Successful API call or runtime behavior |
| E1 | API / isolated proof | Authentication, endpoint, model/API access, or isolated protocol operation | End-to-end voice path |
| E2 | Desktop end-to-end | Functional provider interaction and audio path on a desktop test environment | Firmware integration, CoreS3 resource behavior, or device audio ownership |
| E3 | Firmware build / integration | Adapter compiles and integrates into the target firmware build with recorded build provenance | Successful physical-device operation |
| E4 | Physical device | Actual target hardware executes the tested behavior through the accepted AudioService and application paths | Long-duration/release stability unless those tests were run |
| E5 | Regression / release | Applicable device acceptance, XiaoZhi and device regression, repeatability, release artifact, recovery and provenance | Capabilities or configurations not included in the release test scope |

Rules:
- State the environment, hardware, firmware revision, provider configuration, test script/revision, date, and evidence references.
- A higher-level result does not erase lower-level scope limitations.
- Desktop success must never be described as CoreS3/device proof.
- A firmware build is not a device pass.
- A device demonstration is not automatically a release pass.
- Raw logs, audio files, traces, measurements, screenshots, and build artifacts should be retained or indexed where practical.
- If raw artifacts were not independently inspected, say so. Distinguish recorded terminal output/user observation from directly reviewed artifacts.

---

## 6. Standard provider integration workflow

A provider moves through the following gates. Work may be iterative, but gates cannot be skipped silently.

### Gate 0 — Scope and architecture fit

**Activities**
- Identify the intended user experience and voice mode(s).
- Identify the provider/model candidates and target StackChan hardware.
- Confirm fit with the common session contract, AudioService ownership, XiaoZhi preservation, and one-active-service rule.
- Identify dependencies that may require remote services or a token issuer.

**Entry:** approved provider candidate and product objective.  
**Exit evidence:** scope statement, architecture fit assessment, constraints, and open risks.  
**Stop condition:** provider requires an unapproved competing hardware path or a material architecture change.

### Gate 1 — Provider qualification

**Activities**
- Record exact provider, model, API surface/version, endpoint/region, SDK and protocol.
- Review current documentation and service status.
- Establish authentication, credential lifecycle, privacy/security requirements, rate limits, quotas, cost and operational constraints.
- Check platform/firmware feasibility and service terms relevant to the intended use.
- Separate confirmed facts from assumptions and unknowns.

**Entry:** Gate 0 passed.  
**Exit evidence:** provider qualification record and list of decision items.  
**Stop condition:** no viable secure authentication path, no usable service/API, or unresolved blocker to the selected experience.

### Gate 2 — Capability mapping

**Activities**
- Complete the capability matrix in Section 4.
- Classify each capability as Supported, Unsupported, or Unknown for the exact configuration.
- Assign verification state and evidence level.
- Select Native Real-Time Voice, Pipeline Voice, or a deliberately scoped partial capability.
- Derive applicable U/C/P tests from the catalogue.

**Entry:** Gate 1 qualification is sufficiently complete.  
**Exit evidence:** capability matrix, selected mode, applicability matrix, and test plan.  
**Stop condition:** selected mode depends on a capability that remains Unknown or merely Documented when runtime proof is required.

### Gate 3 — Adapter and integration design

**Activities**
- Map provider session lifecycle and events to the common session contract.
- Define transport, authentication/token refresh, payload conversion, format handling, turn identity, error mapping, cancellation, shutdown and resource ownership.
- Define how the adapter acquires/releases the AudioService route lease.
- Define bounded queues, backpressure behavior, task ownership and diagnostics.
- Define how UI/application updates are marshalled.
- Identify provider-specific behavior that cannot be represented directly by the common contract.

**Entry:** capability and target-mode selection are approved.  
**Exit evidence:** adapter design, sequence/state mapping, resource/ownership design, error map, and security review.  
**Stop condition:** design bypasses AudioService or changes accepted architecture contracts without review.

### Gate 4 — API and desktop proof

**Activities**
- Verify authentication and exact API/model selection.
- Establish the transport/session.
- Verify required input/output modalities and formats.
- Exercise representative turns and session lifecycle.
- Test streaming, turn handling, errors and cancellation where applicable.
- Record measurements and raw artifacts.

**Entry:** Gate 3 design reviewed; test credentials/configuration available securely.  
**Exit evidence:** E1/E2 results mapped to catalogue IDs, including failures and limitations.  
**Stop condition:** the provider cannot meet minimum selected-mode behavior or desktop results contradict the capability assumptions.

### Gate 5 — Firmware and physical-device integration

**Activities**
- Implement the adapter behind the agreed interface.
- Integrate with AudioService and the existing application/service selection.
- Verify actual microphone capture and speaker playback through AudioService.
- Measure resource use, queues, timing, latency, task/watchdog behavior and stability on CoreS3.
- Verify credential provisioning without embedding long-lived secrets in firmware.
- Preserve XiaoZhi and original StackChan interaction behavior.

**Entry:** desktop proof is adequate for the selected path; firmware integration design and recovery route are approved.  
**Exit evidence:** reproducible E3 build plus E4 device test evidence.  
**Stop condition:** resource, security, ownership, or regression issue makes the implementation unsafe or unstable.

### Gate 6 — Validation and regression

**Activities**
- Run all applicable U tests.
- Run selected C tests for claimed/required capabilities.
- Run P tests for provider-specific behavior and known risks.
- Verify repeated sessions, failure recovery and cancellation.
- Run XiaoZhi and normal StackChan regression.
- Retest only when required by the rules in Section 9.

**Entry:** integrated device build is available.  
**Exit evidence:** completed test report with outcomes, evidence, known issues, and accepted exceptions.  
**Stop condition:** release-critical test is Fail, Partial without an accepted limitation, or Not Yet Tested.

### Gate 7 — Release and handoff

**Activities**
- Produce the release firmware artifact and checksum.
- Record source commit, build environment/toolchain, build command/configuration and artifact provenance.
- Record setup, credential provisioning, configuration, recovery/rollback and known issues.
- Confirm XiaoZhi remains selectable and protected baselines are intact.
- Complete architecture status review and next-provider recommendations.

**Entry:** Gate 6 acceptance is satisfied or exceptions are explicitly approved.  
**Exit evidence:** E5 release record and provider work-package completion.  
**Stop condition:** artifact provenance, recovery, security or required regression evidence is missing.

---

## 7. Reusable test catalogue

The catalogue is organized by test family. Each provider work package selects tests based on classification, capability claims, product requirements and evidence already available.

Test IDs are stable identifiers. Test procedures may be refined through versioned changes, but historical results must retain the procedure/version actually used.

### 7.1 Universal tests

| PIVF ID | Test | Minimum acceptance objective | Evidence |
|---|---|---|---|
| U-01 | Configuration validation | Required provider/model/endpoint settings are validated; invalid configuration fails clearly | E1+ |
| U-02 | Authentication success | Approved credential flow establishes authorized access without exposing secrets | E1+ |
| U-03 | Authentication failure | Invalid/revoked credentials produce a safe, diagnosable failure; no secret leakage | E1+ |
| U-04 | Provider/model identity | Runtime diagnostics and test record identify exact provider, model, API and configuration | E1+ |
| U-05 | Common session lifecycle | Adapter maps connect/start/active/complete/error/close to the common session contract | E2+, E4 for release |
| U-06 | Error mapping | Provider failures map to defined common errors with safe context and retry guidance | E2+, E4 for release |
| U-07 | Cancellation and cleanup | Cancellation and shutdown release provider/session resources and do not leave orphaned work | E2+, E4 for device release |
| U-08 | Audio route ownership | No competing microphone reader or speaker writer; route lease lifecycle is respected | E4 |
| U-09 | Bounded data flow | Queues/buffers are bounded; overload/backpressure is handled without unbounded growth | E4 |
| U-10 | Secret hygiene | No long-lived secrets in firmware image, source, logs, screenshots or ordinary exports | Security review + artifact inspection |
| U-11 | Diagnostics | Logs identify state, turn and safe error context without exposing credentials or sensitive payloads | E2+, E4 |
| U-12 | Service selection isolation | Direct Cloud AI selection does not replace or corrupt the XiaoZhi path | E4 |
| U-13 | Device interaction regression | Display, face, servo, Wi-Fi, wake-word and normal application behavior remain acceptable | E4 |
| U-14 | Build reproducibility/provenance | Source revision, toolchain/configuration and artifact checksum are recorded and reproducible to the agreed level | E3/E5 |
| U-15 | Recovery procedure | Documented recovery/rollback path is usable for the target device and release | E4/E5 |

### 7.2 Capability-dependent tests

#### Native Real-Time Voice

| PIVF ID | Test | Minimum acceptance objective | Applicability |
|---|---|---|---|
| RT-01 | Native session establishment | Establish a native voice session using the selected model/API | Native claimed/required |
| RT-02 | Live audio uplink | Stream microphone audio incrementally without unbounded buffering or unacceptable loss | Streaming input |
| RT-03 | Audio downlink | Receive provider audio and validate actual encoding, sample rate, channels and framing | Audio output |
| RT-04 | Audio playback | Play provider audio through AudioService on target device | Device native voice |
| RT-05 | Turn detection | Correctly identify activity/turn boundaries under the selected VAD ownership model | Turn-based conversation |
| RT-06 | Silence/end-of-turn | Silence and end-of-turn behavior does not create unintended turns or truncate expected input | Turn-based conversation |
| RT-07 | Multi-turn continuity | Consecutive turns retain expected conversation context and session identity | Multi-turn experience |
| RT-08 | Interruption/barge-in | User interruption cancels or supersedes current output as specified; stale audio is not played after cancellation acknowledgement | Barge-in claimed/required |
| RT-09 | Echo/false-turn behavior | Echo and environmental audio do not cause unacceptable false turns for the product acceptance target | Open-mic experience |
| RT-10 | Reconnect/session recovery | Transport loss and reconnect behavior is bounded and does not silently corrupt context | Reconnect claimed/required |
| RT-11 | Session lifetime | Session duration, expiry and renewal behavior meet the intended usage | Long-lived session |
| RT-12 | Extended stability | Sustained/repeated sessions remain within memory, queue, timing and watchdog limits | Device release |
| RT-13 | Output timing/latency | Capture-to-send and response/playback measurements meet project-defined limits | Streaming voice |
| RT-14 | Resource profile | Heap, PSRAM, task stack, CPU, queue occupancy and watchdog behavior are measured on target hardware | Device release |

#### Pipeline Voice

| PIVF ID | Test | Minimum acceptance objective | Applicability |
|---|---|---|---|
| PV-01 | STT input | Captured audio is transcribed with supported language/format and documented partial/final behavior | Pipeline STT |
| PV-02 | Conversation/context | Transcript is passed to the conversation model with expected context and turn identity | Pipeline LLM |
| PV-03 | TTS output | Response text produces audio in a format accepted by AudioService | Pipeline TTS |
| PV-04 | End-to-end pipeline | STT → conversation → TTS completes a user-visible turn | Pipeline mode |
| PV-05 | Stage failure handling | STT, LLM and TTS failures are distinguishable and recover safely | Pipeline mode |
| PV-06 | Streaming/partial results | Partial transcript or streamed TTS is handled correctly when claimed/required | Streaming pipeline |
| PV-07 | Cross-provider composition | Different STT/LLM/TTS providers interoperate with explicit format and lifecycle contracts | Multi-provider pipeline |
| PV-08 | Pipeline cancellation | Cancellation stops downstream work and prevents stale TTS playback | Pipeline cancellation |

#### Common voice behavior (when relevant to the selected mode)

| PIVF ID | Test | Minimum acceptance objective | Applicability |
|---|---|---|---|
| VO-01 | Text/audio modality consistency | Text and audio responses correspond as expected when both are exposed | Both modalities |
| VO-02 | Language/voice configuration | Configured language and voice are honored or unsupported settings are rejected clearly | Configurable language/voice |
| VO-03 | Conversation reset | Explicit new conversation/reset clears context as specified | Reset supported |
| VO-04 | Duplicate/late events | Duplicate, delayed or out-of-order provider events do not corrupt turn/session state | Event-driven/streaming |
| VO-05 | Backpressure recovery | Slow network/provider response does not deadlock audio capture/playback or grow queues without bound | Streaming |

### 7.3 Provider-specific tests

Provider-specific tests use IDs in the form `P-<PROVIDER>-nn` (for example, `P-GEM-01`). They cover behavior not represented adequately by the universal/capability tests, including:
- Exact API surface/version and model compatibility.
- SDK-specific lifecycle and experimental features.
- Ephemeral-token creation, scope, expiry, renewal and issuer trust.
- Provider-specific WebSocket/HTTPS handshake and message schema.
- Model-specific audio formats, event semantics and turn-completion behavior.
- Provider quota, rate-limit, concurrency and session-duration behavior.
- Provider-specific error codes and retry semantics.
- Regional availability, pricing or service constraints that affect operation.

Provider-specific tests supplement, never replace, U and applicable C tests.

### 7.4 Test case record

Every executed test record contains:

| Field | Required content |
|---|---|
| Test ID / title | Stable catalogue ID and test name |
| Classification | U, C, or P |
| Procedure version | Exact procedure revision |
| Applicability | Applicable / Not Applicable with reason |
| Configuration | Provider, model, API, SDK/protocol, adapter and firmware revision |
| Environment | Desktop OS or device/hardware identity, network and relevant setup |
| Preconditions | Credentials/configuration, device state and setup |
| Steps | Reproducible execution steps |
| Expected result | Observable acceptance conditions |
| Actual result | What occurred, including measurements |
| Outcome | Pass / Fail / Partial / Blocked / Not Applicable / Not Yet Tested |
| Evidence level | E0–E5, with environment-specific scope |
| Evidence references | Logs, audio, traces, screenshots, artifacts, commit/build references |
| Limitations | Missing checks, ambiguity, known anomalies |
| Retest rationale | Why retest is or is not needed |
| Date / reviewer | Execution date and review/confirmation source |

---

## 8. Result vocabulary and acceptance rules

Use exactly these outcomes:

- **Pass:** all stated acceptance conditions were demonstrated at the stated evidence level.
- **Fail:** execution contradicted an acceptance condition.
- **Partial:** some objective was demonstrated, but at least one acceptance condition remains unmet, ambiguous or unverified.
- **Blocked:** execution could not proceed because of an external or prerequisite blocker.
- **Not Applicable:** the test/capability does not apply, with a recorded reason.
- **Not Yet Tested:** no valid execution evidence is available.

Do not use “mostly pass”, “works”, or an unqualified check mark as a substitute for an outcome.

### 8.1 Partial results

A Partial result must state:
- What passed.
- What did not pass or was not demonstrated.
- Whether the gap blocks the current product acceptance.
- The smallest targeted follow-up needed, if any.

A Partial result must not be silently promoted to Pass because a related test succeeded.

### 8.2 Release acceptance

A provider release requires:
- All applicable U tests to Pass.
- All C tests required by the selected product experience to Pass.
- All release-critical P tests to Pass.
- Any remaining Partial, Blocked or Not Yet Tested result to have an explicit documented disposition and approval; a release-critical gap cannot be waived by omission.
- E4 evidence for actual target-device behavior and E5 evidence for regression/release.
- XiaoZhi selection/regression and recovery evidence.
- Security, artifact provenance and known-issues records.

Not Applicable requires rationale. It is not a way to hide a failed or untested requirement.

---

## 9. Evidence reuse and retest policy

PIVF is designed to prevent both unsupported claims and wasteful repetition.

### 9.1 Reuse existing evidence when

- The test objective and acceptance conditions are materially equivalent.
- Provider, model, API surface/version, configuration and relevant implementation are unchanged.
- The environment/evidence level is adequate for the current claim.
- The evidence is traceable to a date, procedure, and source.
- No subsequent change invalidates the result.

### 9.2 Retest when

- Provider/model/API/SDK/protocol or authentication behavior changes materially.
- Adapter, session mapping, audio conversion, queueing, cancellation or AudioService integration changes in a way that affects the test.
- Firmware/toolchain/hardware changes affect the tested behavior.
- The prior result was Partial, Fail, Blocked or ambiguous and the missing condition is now required.
- Evidence is unavailable, stale for a time-sensitive provider behavior, or cannot support the current evidence-level claim.
- A release acceptance requirement has not yet been demonstrated at the required level.

### 9.3 Do not retest merely because

- A new framework ID has been assigned to an already demonstrated objective.
- A historical test is being mapped into PIVF.
- A desktop test passed and is now being documented.
- A test ledger is being reorganized.

### 9.4 Targeted retest principle

When only one acceptance condition is missing, run the smallest test that proves that condition. Do not repeat a broad test suite unless the underlying change invalidates the broader evidence.

---

## 10. C0.x evidence mapping for the Gemini reference provider

This mapping preserves historical C0 test IDs and their original status. It is a traceability index, not a reclassification of the historical tests as device passes.

| Historical C0.x evidence | PIVF mapping | Existing result at C1 entry | Reuse / follow-up |
|---|---|---|---|
| T01 environment | U-01 / provider test setup | Pass, desktop | Reuse; record environment |
| T02 API key validation | U-02, U-03 | Pass for key validation | Reuse success; ensure failure/security tests separately covered |
| T03 model discovery | U-04 / P-GEM | Pass, desktop/API | Reuse for recorded model/API scope; revalidate if API/model changes |
| T04 SDK connectivity | U-02 / P-GEM transport | Pass, desktop/API | Reuse for same SDK/configuration |
| T05 ephemeral token | U-02 / P-GEM credential lifecycle | Pass for creation; constraints not fully verified | Targeted token scope/expiry/issuer validation |
| T06 Live WebSocket | RT-01 / P-GEM transport | Pass, desktop/API | Reuse for same API generation and configuration |
| T07 Mac mic recording | RT-02 setup | Pass, desktop | Reuse as desktop capture setup only |
| T08 Gemini audio received | RT-03 | Pass, desktop | Reuse; independently verify format metadata for device integration |
| T09 local playback | RT-04 desktop analogue | Pass in earlier test; later D2 playback not separately confirmed audible | Reuse only within stated desktop evidence |
| T10 mic-to-Gemini | RT-02 / RT-05 | Pass for earlier finite recorded-audio path | Does not prove continuous live mic |
| T11 recognition of 427 | RT-05 / RT-07 | Pass, desktop | Reuse content-specific recognition result |
| T12 contextual response about 427 | RT-07 / VO-01 | Pass, desktop | Reuse for that finite round trip |
| T13 turn completion | RT-05 / RT-06 | Pass, desktop | Reuse for the recorded D2 turn |
| T14 concurrent live mic/uplink | RT-02 / VO-05 | Partial | Do not repeat no-drop measurement without reason; targeted separate-turn/VAD test if required |
| T15.1 VAD/silence diagnostic | RT-05 / RT-06 / RT-09 | Partial | Targeted follow-up for complete speech, silence and distinct turn behavior |
| T15.2 direct live voice | RT-01 / RT-02 / RT-03 / RT-07 | Pass for demonstrated desktop multi-turn objective, with limitations | Reuse; echo/false-turn and unsolicited post-turn generation remain unresolved |
| T16 multiple turns | RT-07 | Pass by accepted evidence reuse of T15.2; not an independent run | Reuse; do not request duplicate run |
| T17 interruption/barge-in | RT-08 / U-07 | In progress; no completed acceptance result | Must complete for a product experience that claims interruption/barge-in |
| T18–T20 reconnect, extended session, repeatability | RT-10 / RT-11 / RT-12 | Not tested | Plan targeted device validation |
| T21 ephemeral-token constraints | U-02 / P-GEM | Partial | Close credential constraints and provisioning design |
| T22 token expiration | P-GEM credential lifecycle | Not tested | Test if ephemeral-token flow is selected |
| T23 session lifetime | RT-11 / P-GEM | Not tested | Test selected model/API limits and renewal behavior |
| T24 failure handling | U-06 / RT-10 / P-GEM | Not tested | Build common and provider-specific failure coverage |
| T25 API surface/model choice | U-04 / P-GEM | Open decision | Resolve exact API/model/protocol before implementation is locked |
| T26–T39 CoreS3/device integration | U-08–U-15 and applicable RT tests | Not tested | Required device work; desktop evidence cannot substitute |

### 10.1 Important C0.x limitations carried forward

- T15.x and T17 raw JSONL/WAV artifacts were not independently reopened during the C1 entry review; statuses are based on recorded terminal observations and user-confirmed outcomes. Index/attach raw artifacts before using them as final release evidence.
- T15.2 demonstrated desktop multi-turn voice, but echo/false-turn behavior and unsolicited new generation after a completed response while the user was silent remain unresolved.
- T17 did not establish successful audible barge-in, playback cancellation, stale-frame rejection or repeatable interruption.
- T14/T15.1 do not establish clean separate-turn behavior under all silence/VAD conditions.
- The successful desktop candidate used a Gemini Live WebSocket/API generation and model recorded in the C0.x work. A newer API generation was researched but not used for the successful round trip. Do not conflate these surfaces; resolve and record the exact target before implementation.
- Response PCM encoding/sample rate and ephemeral-token constraints were not fully independently verified.
- T26–T39 device integration, AudioService ownership, CoreS3 resource profile, XiaoZhi coexistence and device regression remain untested.

The detailed source of truth for this mapping is `C1-entry-C0x-evidence-review.md`. The original C0.x records remain authoritative for their historical test procedures and results.

---

## 11. Standard provider work package

Each provider gets a separate work package based on `provider-work-package-template.md`. The package contains:
- Provider qualification and scope.
- Capability matrix.
- Architecture/adapter design.
- Applicable test selection and historical evidence mapping.
- Test results and evidence index.
- Known issues and risk dispositions.
- Firmware/release and recovery record.
- Completion and architecture review.

Gemini is the first reference package. It must demonstrate how to apply PIVF without treating Gemini's particular API, token mechanism, or event model as universal.

---

## 12. PIVF governance and versioning

- PIVF v1.0 is the initial reusable baseline derived from C0.x.
- Provider packages record the PIVF version used.
- A change to the catalogue, result definitions, evidence levels, or gate criteria requires a versioned framework change note.
- Provider-specific findings may add tests to that provider package without changing the universal catalogue.
- A change that benefits all providers may be proposed for a later PIVF revision.
- Do not alter historical test results to fit a newer catalogue.
- Any change to accepted C0/C0.1 architecture contracts requires a separate architecture decision with rationale, impact and approval.
- At each phase entry, major mid-phase checkpoint and phase exit, review overall architecture status and record roadmap changes with evidence and rationale.

### 12.1 PIVF v1.0 limitations

PIVF v1.0 establishes the workflow and test catalogue. It does not yet claim that the framework has been proven reusable across multiple providers. That claim is a planned outcome of C2 and C3.

The catalogue's quantitative performance thresholds (latency, memory, CPU, queue occupancy, stability duration) must be defined for the actual target hardware and product acceptance before release testing; PIVF does not invent universal numeric limits.

---

## 13. C1 use of PIVF

For C1, apply the workflow in this order:

1. Treat the C1 entry evidence review as the historical evidence baseline.
2. Resolve the exact Gemini API/model/protocol and credential design.
3. Complete the Gemini capability matrix and select the intended Native Real-Time Voice configuration.
4. Create the Gemini provider work package and map T01–T39 to PIVF.
5. Complete only the missing or invalidated desktop tests.
6. Design and implement the firmware adapter within the accepted C0.1 contracts.
7. Execute CoreS3 integration and applicable device tests, including the currently untested T26–T39 areas.
8. Complete regression, release, recovery and architecture status reviews.

**PIVF principle:** qualify the provider, verify the capabilities, integrate behind the common contracts, and make every acceptance claim traceable to evidence at the correct level.
