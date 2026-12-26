# C1 Entry Review — C0.x Evidence Reconciliation

**Review date:** 2026-12-26  
**Review phase:** C1 entry  
**Purpose:** Reconcile available C0.x architecture, provider-feasibility, test-ledger, and recorded execution evidence before PIVF development begins.  
**Status:** Initial evidence-based review; local raw artifacts should be attached or indexed before any result is promoted to a release acceptance record.

---

## 1. Review scope and evidence standard

This review uses:
- The checked-in C0 voice architecture decision record on `qubito-c0-architecture`.
- The checked-in C0.1 voice-interface design on `qubito-c0-1-voice-design`.
- The checked-in C0.2 provider-feasibility/test ledger on `qubito-c0-2-provider-feasibility`.
- Recorded terminal outputs and user-confirmed observations from the C0.2 desktop test work on 2026-12-26.

**Evidence limitation:** The checked-in C0.2 document contains detailed T01–T14 results and the T26–T39 hardware/integration test ledger. The later T15.x and T17 work is present in the recorded conversation/terminal observations but is not yet fully incorporated into that checked-in C0.2 record. The raw local JSONL/WAV/log files were not independently reopened during this review. Therefore, the T15.x/T17 statuses below are carefully attributed to the recorded execution evidence and user confirmation; the original local artifacts should be linked or copied into the evidence archive before final release acceptance.

Status vocabulary:
- **Pass:** evidence satisfies the stated test objective at the stated environment/scope.
- **Partial:** some objective demonstrated, but one or more stated acceptance conditions remain unmet or ambiguous.
- **In progress:** implementation or test setup exists, but there is no completed execution result.
- **Not tested:** no execution evidence identified.
- **Open decision:** evidence or a decision is insufficient to lock the design.

A desktop result is never promoted to CoreS3/device proof.

## 2. Architecture baseline inherited by C1

### Accepted C0 architecture
- Native Real-Time Voice and Pipeline Voice are separate first-class, provider-independent execution modes.
- Provider/model selection and voice-mode selection are separate configuration dimensions.
- One common session/conversation contract is used across providers.
- Provider-specific transport and protocol behavior belongs behind adapters.
- StackChan's existing audio I/O layer owns physical microphone capture and speaker playback.
- XiaoZhi remains an existing service path; Direct Cloud AI must not replace or rewrite it.
- The endpoint does not become a multi-agent orchestrator. Full Qubito Gateway and multi-agent orchestration remain deferred.

### Accepted C0.1 contracts
- Common session lifecycle, states, events, cancellation, and session/turn identity.
- Exclusive AudioService PCM route lease for a voice session.
- Existing AudioService remains the sole microphone reader and speaker writer.
- Capture callbacks must be bounded/nonblocking; queues must be finite.
- Provider adapters perform format conversion outside time-critical codec operations.
- Playback is submitted through AudioService; provider tasks do not write directly to the codec.
- Cancellation invalidates queued/stale turn audio and observes the in-flight codec-write boundary.
- UI/display/servo state changes are marshalled through the Application's established context, not directly from provider callbacks.

**C1 rule:** PIVF must preserve these contracts. It may formalize them, but it must not weaken or silently reinterpret them.

## 3. C0.2 desktop test evidence

### T01–T13 — desktop/API foundation

The C0.2 ledger records the following as **Passed**:
- T01 Python test environment.
- T02 Gemini API key validation.
- T03 Gemini model discovery.
- T04 SDK connectivity.
- T05 ephemeral-token creation.
- T06 Live WebSocket connection.
- T07 Mac microphone recording.
- T08 Gemini-generated audio received.
- T09 local audio playback (user-confirmed for the earlier test).
- T10 earlier microphone-to-Gemini test.
- T11 content-specific recognition of spoken number 427.
- T12 contextual response about remembering 427.
- T13 turn completion for the D2 test.

Scope qualification:
- The first recorded round trip used a finite five-second Mac recording, paced into the Live API. Gemini returned input/output transcription, activity start/end events, turn completion, and audible spoken output confirmed by the user.
- D2 used a finite six-second Mac recording sent in paced 100 ms chunks. Gemini transcribed “Remember this number 427” and responded “Got it! I will remember the number 427.” The turn completed; audio was saved and playback was invoked, but the user did not separately confirm hearing that particular playback.
- These tests establish desktop recorded-audio → Gemini Live → response text/audio. They do not establish continuous concurrent open-microphone streaming, CoreS3, or device integration.

### T14 — concurrent live microphone capture/uplink

**Status: Partial pass (Mac desktop only).**

Recorded execution for `t14_live_mic.py`:
- Microphone remained open for approximately 24.80 seconds while newly captured PCM was transmitted.
- 249 chunks captured; 249 sent; 0 dropped.
- 0 microphone callback warnings.
- First capture-to-send delay: 2.1 ms.
- Maximum observed capture-to-send lag: 7.7 ms.
- One completed Gemini turn; 208,322 response-audio bytes; playback was invoked.
- Input transcription included two spoken sentences, including the number 427.

Why Partial rather than Pass:
- The two spoken sentences formed one combined input/one completed Gemini turn, not two distinct turns.
- Explicit VAD start/end events were not reported in this diagnostic output.
- Raw response PCM encoding/sample rate was not independently validated; the WAV writer supplied the header metadata.
- No CoreS3 or AudioService evidence.

Do not rerun the entire T14 test just to recreate its demonstrated no-drop concurrent-uplink result. A focused follow-up is needed only if separate-turn/VAD evidence is required by the final C1 acceptance criteria.

### T15.1 — VAD/silence diagnostic

**Status: Partial pass (Mac desktop only).**

Recorded execution for `t15b_vad_silence.py`:
- 439 chunks captured and sent.
- 0 dropped chunks; 0 callback warnings.
- One completed turn.
- Three VAD/activity fields observed.
- First capture-to-send delay: 1.5 ms; maximum lag: 5.4 ms.
- Event log: `t15b-events.jsonl`.
- Response audio: `t15b-gemini-response.wav`; user confirmed hearing the generic response.
- Input transcription was only “Gemini, this is the”; output was “Hello! How can I” / “help you today?”
- Recorded activity events: ACTIVITY_START at audio offset 19.480 s, ACTIVITY_END at 21.600 s, and another ACTIVITY_START at 21.920 s.
- No second completed input/turn was observed in this run; no unsolicited response was observed during silence in this particular run.

Why Partial:
- The diagnostic demonstrated activity-event visibility, low-latency capture/uplink, and one completed response.
- It did not demonstrate the full intended multi-phase speech/silence behavior or a second completed turn.
- The partial input transcription means it does not establish complete recognition of all intended speech phases.

### T15.2 — Direct Real-Time Voice Conversation

**Status: Pass for the demonstrated desktop multi-turn conversation objective, with a known limitation; not device validation.**

Recorded execution and user-confirmed observations:
- Script: `t15c_direct_voice.py`.
- Direct microphone PCM streaming to Gemini Live and streamed local audio playback.
- No local STT or translation inserted into the voice path.
- User confirmed a successful multi-turn conversation in the later run and accepted T16 as satisfied by that evidence.
- The user also observed echo/false-turn behavior and accepted it as a known limitation to document.
- An earlier run initially answered “what day is today” quickly but lasted only one round; the later multi-turn result is the more recent accepted evidence for multi-turn behavior.

Additional unresolved anomaly:
- In a subsequent baseline run, after Gemini finished answering and the user remained silent, Gemini began generating entirely new unsolicited content.
- This was not merely a replay of the previous utterance. The user explicitly clarified that it was new content after the answer had completed.
- A diagnostic queue run displayed “Gemini finished responding” multiple times, but the process had been suspended with Ctrl+Z; those messages must not be counted as multiple user turns.
- The suspended processes were terminated and the user confirmed no remaining process.
- The anomaly's cause is unresolved. It must be captured as a known issue and investigated against turn/activity signaling, session receive-loop behavior, microphone gating/echo, and response lifecycle. Do not assume a single cause without evidence.

T15.2 proves a desktop direct real-time voice path and accepted multi-turn behavior under the tested conditions. It does not prove clean silence behavior, reliable echo suppression, interruption, or CoreS3 feasibility.

### T16 — Multiple conversational turns

**Status: Pass by reuse of T15.2 evidence; not an independent test run.**

The user accepted T16 as satisfied based on the later T15.2 multi-turn conversation. The evidence reference must point to that T15.2 run. Do not claim a separate T16 execution or ask for an unnecessary duplicate run.

The T15.2 echo/false-turn limitation and unsolicited-output anomaly remain visible qualifications. They do not erase the demonstrated multi-turn conversation, but they must be considered in the relevant acceptance criteria and known-issues record.

### T17 — Barge-in / interruption

**Status: In progress; no completed acceptance result identified.**

Recorded work:
- T17 work was started.
- Playback was observed to be choppy before the interruption behavior could be accepted.
- The experimental code work included a generation counter, locking around blocking playback writes, sender/receiver cleanup, and cancellation/restart handling.
- Python syntax compilation passed for the edited script(s).

What that proves:
- The test harness/code was modified and passed a syntax check.

What it does not prove:
- Successful audible barge-in.
- Provider interruption event handling.
- Immediate/defined playback cancellation.
- Correct clearing of queued audio and rejection of stale frames.
- Stable repeated interruption behavior.

Do not mark T17 passed based on code changes or `py_compile`. Preserve the current experiment and diagnose the unsolicited post-turn output and playback behavior before making further speculative changes.

### T18–T20 — desktop reliability

| Test | C1 entry status | Evidence gap |
|---|---|---|
| T18 Session reconnect | Not tested | No completed network interruption/reconnect result identified |
| T19 Extended session | Not tested | No accepted 10–15 minute stability run identified |
| T20 Repeatability | Not tested | No accepted multi-run repeatability record identified |

### T21–T25 — authentication and API behavior

| Test | C1 entry status | Evidence gap |
|---|---|---|
| T21 Ephemeral-token constraints | Partial | One-use/model/audio constraints were used in desktop proof; full constraints not independently verified |
| T22 Token expiration | Not tested | No clean expired-token/replacement result identified |
| T23 Session lifetime | Not tested | Longer session/token lifecycle not established |
| T24 Failure handling | Not tested | Invalid credentials, rejected session, and server-error behavior not fully exercised |
| T25 API surface comparison | Open decision | Desktop-tested candidate is Gemini Developer API `gemini-3.8-live`, legacy `BidiGenerateContent` Live WebSocket, SDK/token flow configured for `v1alpha`; newer `gemini-live-1` was researched but not used in the successful round trip. Do not conflate the API generations or lock the provider surface without an explicit decision. |

The desktop-tested model/API combination is a demonstrated candidate, not yet a final production provider lock. The SDK emitted experimental warnings for token creation/ephemeral-token support. Raw output PCM encoding/sample rate also remains to be independently verified.

## 4. CoreS3 / StackChan evidence status

The C0.2 ledger identifies T26–T34 as not tested:

| ID | Area | C1 entry status |
|---|---|---|
| T26 | CoreS3 WSS/TLS connection | Not tested |
| T27 | TLS certificate and device time handling | Not tested |
| T28 | Secure device authentication/enrollment | Not tested; method not selected |
| T29 | AudioService microphone PCM capture | Not tested |
| T30 | Continuous CoreS3 microphone uplink / bounded queues | Not tested |
| T31 | Gemini audio downlink parsing | Not tested |
| T32 | AudioService speaker playback / conversion | Not tested |
| T33 | Heap, PSRAM, task stack, watchdog/resource stability | Not tested |
| T34 | Hardware recovery, token expiry, reconnect | Not tested |

The C0.2 document also states no firmware was modified, built, or flashed during the desktop feasibility work. Therefore:
- Desktop evidence must not be described as CoreS3 feasibility.
- No C0.2 desktop test proves the C1 device implementation.
- The credential issuer/device enrollment design remains an open security decision.
- A long-lived Gemini key must not be embedded in firmware.
- A minimal token issuer is distinct from the Phase D Local AI Gateway and must not proxy media by default.

## 5. Integration/regression evidence status

The C0.2 ledger identifies T35–T39 as not tested in C0.2:

| ID | Area | C1 entry status |
|---|---|---|
| T35 | XiaoZhi coexistence/selectability | Not tested in C0.2 |
| T36 | AudioService route ownership | Not tested in C0.2 |
| T37 | Session cancellation/stale audio rejection | Not tested in C0.2 |
| T38 | Long-run device stability | Not tested in C0.2 |
| T39 | Existing StackChan behavior regression | Not tested in C0.2 |

The architecture contracts exist, but implementation/device proof is still required. B2 remains frozen and Pilot remains untouched.

## 6. C1 entry status matrix

| Area | Evidence-based status | C1 implication |
|---|---|---|
| C0 dual-mode voice architecture | Accepted design | Carry forward; do not redesign without a recorded decision |
| C0.1 session/capability/audio contracts | Design baseline established | Convert into PIVF normative integration requirements |
| Gemini desktop API connection | Demonstrated | Reuse as desktop qualification evidence |
| Gemini finite recorded-audio round trips | Passed | Reuse; not a substitute for continuous live capture |
| Gemini concurrent live desktop uplink | Partial pass | Preserve T14 metrics; follow up only on acceptance gaps |
| Gemini VAD/silence diagnostic | Partial pass | Preserve T15.1 evidence and incomplete phases |
| Gemini direct live multi-turn conversation | Demonstrated and user-accepted | Reuse T15.2 evidence for T16; record echo/false-turn limitation |
| Gemini silence/unsolicited output behavior | Known unresolved anomaly | Track and investigate; do not conceal under the multi-turn Pass |
| Gemini interruption/barge-in | In progress | T17 not passed |
| Desktop reconnect/long-run/repeatability | Not tested | Plan only if required by C1 acceptance |
| Token constraints/expiry/error lifecycle | Partial / not tested | Close security/API gaps |
| Final Gemini API/model lock | Open | Explicit architecture decision required |
| CoreS3 WSS/TLS and credentials | Not tested / open | Device feasibility and security gate before full integration |
| AudioService capture/playback integration | Not tested | Must be validated on Qubito |
| XiaoZhi coexistence and regression | Not tested in C0.2 | Must be validated without changing B2 |
| PIVF | Not yet developed | C1 framework work |
| Working Gemini Direct Cloud AI on Qubito | Not yet demonstrated | Core C1 delivery outcome |

## 7. What this means for PIVF development

C1 should not begin by writing a generic framework from scratch. It should first extract reusable practices from the C0 evidence:

1. **Provider qualification pattern:** model/API discovery, API-generation distinction, SDK/version capture, authentication, ephemeral token, and billing/availability checks.
2. **Capability pattern:** distinguish documented capabilities from desktop-configured, desktop-verified, and device-verified capabilities.
3. **Test evidence pattern:** retain test IDs, scripts, environment, exact output metrics, limitations, and evidence links.
4. **Execution-layer distinction:** finite recorded-audio test, concurrent live microphone streaming, full direct real-time conversation, and device audio integration are different levels and must not be conflated.
5. **Test disposition discipline:** Pass, Partial, In progress, Not tested, and Open decision must remain distinct.
6. **Hardware readiness gate:** desktop/API success is not a substitute for CoreS3 transport, security, audio ownership, resource, and recovery tests.
7. **Known-issue handling:** echo/false turns and unsolicited post-turn output must be captured as provider/session behavior to investigate, not silently converted into a test Pass or an assumed root cause.
8. **Provider-neutrality:** universal requirements, capability-dependent tests, and provider-specific behavior must be separately classified.

## 8. Recommended C1 entry decisions and actions

### Entry decisions
- Accept C0 and C0.1 architecture contracts as the inherited design baseline.
- Accept T01–T13 as desktop/API tests passed at their documented scope.
- Accept T14 and T15.1 as Partial, with their actual measurements retained.
- Accept T15.2 as demonstrating desktop direct real-time multi-turn conversation under the later user-accepted run; record echo/false-turn and unsolicited-output limitations.
- Accept T16 as satisfied by the T15.2 evidence, not as an independent execution.
- Keep T17 In progress; syntax checks are not behavioral acceptance.
- Keep T18–T20 Not tested.
- Keep T21 Partial, T22–T24 Not tested, and T25 Open.
- Keep T26–T39 Not tested unless newer, separately traceable hardware/integration evidence is produced.
- Keep Gemini model/API/authentication selection provisional until T25 and the security decision are resolved.

### Actions before or during early C1
1. Preserve and index the local C0.2 scripts, `t15b-events.jsonl`, WAV outputs, T14 output, T15.2 logs, and T17 experiment files. Redact secrets; never archive API keys or bearer tokens.
2. Add T15.1, T15.2, T16, and T17 outcomes to the authoritative C0.2 test record without rewriting prior historical results.
3. Create the PIVF test-result schema using the exact evidence distinctions above.
4. Define C1 acceptance so it does not require needless reruns of T01–T13 or the already-demonstrated portions of T14/T15.1/T15.2.
5. Investigate the unsolicited post-turn output before treating silence/turn-boundary behavior as stable.
6. Resolve the Gemini API/model/version and secure device credential design before committing to a firmware provider implementation.
7. Establish an explicit CoreS3 feasibility/integration gate and only then proceed to the full device path.

## 9. C1 entry recommendation

**Recommendation: Proceed with C1 framework development, with evidence reconciliation and technical gates.**

C0.x has produced enough real engineering experience to build PIVF: desktop API/authentication, finite audio round trips, concurrent live microphone streaming, VAD diagnostics, and direct multi-turn voice behavior have all been explored.

However, C0.x has not demonstrated a working Gemini Live Direct Cloud AI provider on Qubito hardware. CoreS3 transport/security, AudioService integration, hardware audio, resource stability, recovery, and XiaoZhi regression remain unproven in the reviewed C0.2 ledger.

Therefore C1 should:
- formalize PIVF from the actual C0.x evidence;
- carry forward successful desktop results without repeating them unnecessarily;
- preserve partial results and known anomalies honestly;
- use the framework to close the remaining Gemini API/security/device gaps;
- deliver and validate the working Gemini Live Direct Cloud AI provider on Qubito as the C1 outcome.

**Entry decision:** C1 may begin PIVF development. Gemini firmware/device implementation must pass the explicit API/security and CoreS3 feasibility gates; do not treat desktop success as proof that those gates have passed.
